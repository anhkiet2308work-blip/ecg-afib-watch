"""
logger.py - Ghi ECG + ket qua tu dong ho ra CSV, ve do thi truc tiep.

  python tools/logger.py --ble                  # qua BLE (bleak), dong ho chay PIN, KHONG cam USB
  python tools/logger.py --serial               # qua USB serial (can firmware env supermini_dev,
                                                #   laptop chay PIN vi ban chinh thuc tu choi do khi cam USB)
  them --plot de ve truc tiep; --out logs/ten.csv

Ket qua: <out>.csv (t_s, ecg_mV) + <out>_result.json
"""
import argparse
import asyncio
import json
import os
import struct
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FS = 300
SVC = "8d1c0001-6b0e-4f4a-9a3c-2a6e5f7c1e01"
ECG = "8d1c0002-6b0e-4f4a-9a3c-2a6e5f7c1e01"
RES = "8d1c0003-6b0e-4f4a-9a3c-2a6e5f7c1e01"
CMD = "8d1c0004-6b0e-4f4a-9a3c-2a6e5f7c1e01"
LABELS = ["Binh thuong", "Nghi rung nhi - nen di kham", "Nhip bat thuong khac", "Do lai"]
FEATS = ["hr", "mean_rr", "sdnn", "rmssd", "pnn50", "cv", "shannon", "sampen", "mad", "drr_rel", "n_beats", "sqi"]


class LivePlot:
    def __init__(self, enabled):
        self.enabled = enabled
        if not enabled:
            return
        import matplotlib.pyplot as plt
        self.plt = plt
        plt.ion()
        self.fig, self.ax = plt.subplots(figsize=(10, 3))
        (self.line,) = self.ax.plot([], [], lw=0.8)
        self.ax.set_xlabel("s"); self.ax.set_ylabel("mV (ADC)")
        self.last = 0

    def update(self, data):
        if not self.enabled or time.time() - self.last < 0.2 or not data:
            return
        self.last = time.time()
        y = data[-5 * FS:]
        x = [(len(data) - len(y) + i) / FS for i in range(len(y))]
        self.line.set_data(x, y)
        self.ax.set_xlim(x[0], x[0] + 5)
        self.ax.set_ylim(min(y) - 20, max(y) + 20)
        self.fig.canvas.draw_idle()
        self.plt.pause(0.001)


def save(out, data, result):
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    with open(out, "w") as f:
        f.write("t_s,ecg_mV\n")
        for i, v in enumerate(data):
            f.write(f"{i / FS:.4f},{v}\n")
    with open(out.replace(".csv", "_result.json"), "w", encoding="utf-8") as f:
        json.dump(result, f, indent=1, ensure_ascii=False)
    print(f"Da luu {len(data)} mau -> {out}")


def run_serial(out, plot):
    import serial
    import serial.tools.list_ports
    dev = next((p.device for p in serial.tools.list_ports.comports() if p.vid == 0x303A), None)
    if not dev:
        sys.exit("Khong thay board (VID 303A)")
    s = serial.Serial()
    s.port, s.baudrate, s.timeout, s.dtr, s.rts = dev, 115200, 0.1, False, False
    s.open()
    s.write(b"STREAM 1\nMEASURE\n")
    lp, data, result, buf = LivePlot(plot), [], None, b""
    t0 = time.time()
    while time.time() - t0 < 60 and result is None:
        buf += s.read(4096)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.decode(errors="replace").strip()
            if line.startswith("ecg:"):
                data.append(int(float(line[4:])))
            elif line.startswith("{"):
                j = json.loads(line)
                if j.get("type") == "result":
                    result = j
                elif j.get("type") == "message":
                    print("Dong ho:", j["text"])
                    if "Rút sạc" in j["text"]:
                        sys.exit("Firmware chinh thuc tu choi do khi cam USB. Dung --ble hoac nap env supermini_dev.")
        lp.update(data)
    s.write(b"STREAM 0\n")
    s.close()
    if result:
        print("Ket qua:", result["label"], "| HR %.0f bpm" % result["features"][0], "| p_AF %.2f" % result["proba"][1])
    save(out, data, result or {})


async def run_ble(out, plot):
    from bleak import BleakClient, BleakScanner
    print("Dang tim ECG-AFib-Watch...")
    dev = await BleakScanner.find_device_by_name("ECG-AFib-Watch", timeout=15)
    if not dev:
        sys.exit("Khong tim thay dong ho (bam nut de danh thuc, man hinh phai dang sang)")
    lp, data, done = LivePlot(plot), [], asyncio.Event()
    result = {}

    def on_ecg(_, b: bytearray):
        k = (len(b) - 2) // 2
        data.extend(struct.unpack(f"<{k}h", bytes(b[2:2 + 2 * k])))

    def parse_result(b):
        v = struct.unpack("<BBHI4f12fI", bytes(b[:struct.calcsize('<BBHI4f12fI')]))
        return {"label": LABELS[v[1]], "n_r": v[2], "quality": v[3], "proba": list(v[4:8]),
                "features": dict(zip(FEATS, v[8:20])), "t_model_us": v[20]}

    async with BleakClient(dev) as c:
        print("Da ket noi. MTU:", c.mtu_size)

        def on_res(_, b):
            done.set()

        await c.start_notify(ECG, on_ecg)
        await c.start_notify(RES, on_res)
        await c.write_gatt_char(CMD, b"\x01", response=True)
        print("Da gui lenh do. Dat ngon tay len num...")
        t0 = time.time()
        while not done.is_set() and time.time() - t0 < 60:
            lp.update(data)
            await asyncio.sleep(0.1)
        if done.is_set():
            result = parse_result(await c.read_gatt_char(RES))   # doc lai du goi (khong phu thuoc MTU)
            print("Ket qua:", result["label"], "| HR %.0f bpm" % result["features"]["hr"],
                  "| p_AF %.2f" % result["proba"][1])
        else:
            print("Het 60 s khong co ket qua (bi tu choi do? xem man hinh dong ho)")
    save(out, data, result)


def main():
    ap = argparse.ArgumentParser()
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--ble", action="store_true")
    g.add_argument("--serial", action="store_true")
    ap.add_argument("--plot", action="store_true")
    ap.add_argument("--out", default=os.path.join(ROOT, "logs", time.strftime("ecg_%Y%m%d_%H%M%S.csv")))
    a = ap.parse_args()
    if a.serial:
        run_serial(a.out, a.plot)
    else:
        asyncio.run(run_ble(a.out, a.plot))


if __name__ == "__main__":
    main()
