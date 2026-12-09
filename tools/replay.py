"""
replay.py - Gui ban ghi PhysioNet (test vector) qua USB serial vao firmware (che do replay, bo qua ADC),
nhan ket qua va so voi Python. Chay hang loat 100 vector, in ti le trung khop + thoi gian suy luan.

  python tools/replay.py                    # 100 vector trong test/vectors/
  python tools/replay.py --limit 5 -v       # 5 vector, in chi tiet
  python tools/replay.py --python-only      # chi kiem tra lai Python (khong can board)

Tieu chi Phase 4: nhan trung >= 99%.
Khong tu phat xung DTR/RTS (bai hoc test phan cung: lam USB-JTAG ket).
"""
import argparse
import json
import os
import sys
import time

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VEC = os.path.join(ROOT, "test", "vectors")


def find_port():
    import serial.tools.list_ports
    for p in serial.tools.list_ports.comports():
        if p.vid == 0x303A:
            return p.device
    return None


def open_port():
    import serial
    dev = find_port()
    if not dev:
        sys.exit("Khong thay board (VID 303A). Cam USB / bam RST.")
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = dev, 115200, 0.2
    s.dtr = False
    s.rts = False
    s.open()
    return s


def read_json(s, want_type, timeout=10.0):
    t = time.time()
    buf = b""
    while time.time() - t < timeout:
        buf += s.read(4096)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.strip()
            if line.startswith(b"{"):
                try:
                    j = json.loads(line)
                except json.JSONDecodeError:
                    continue
                if j.get("type") == want_type or j.get("type") == "error":
                    return j
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--python-only", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args()
    man = json.load(open(os.path.join(VEC, "manifest.json"), encoding="utf-8"))
    vecs = man["vectors"][: a.limit or None]

    if a.python_only:
        sys.path.insert(0, os.path.join(ROOT, "ml"))
        import ecg_dsp_py as dsp
        ok = 0
        for v in vecs:
            x = np.fromfile(os.path.join(VEC, v["file"]), "<i2").astype(np.float32)
            f = dsp.analyze(x)["features"]
            ok += np.array_equal(f, np.array(v["expected"]["features"], np.float32))
        print(f"Python tai tao dac trung giong het manifest: {ok}/{len(vecs)}")
        return

    s = open_port()
    time.sleep(0.3)
    s.reset_input_buffer()
    s.write(b"PING\n")
    time.sleep(0.3)
    if b"PONG" not in s.read(200):
        print("Canh bao: khong nhan PONG (board dang ban hoac chua chay firmware)")
    lab_ok = feat_ok = feat_close = 0
    t_model, t_dsp, rows = [], [], []
    for i, v in enumerate(vecs):
        x = np.fromfile(os.path.join(VEC, v["file"]), "<i2")
        s.reset_input_buffer()
        s.write(f"REPLAY {len(x)}\n".encode())
        s.write(x.astype("<i2").tobytes())
        r = read_json(s, "result", timeout=15)
        if not r or r.get("type") != "result":
            print(f"[{i + 1}] {v['record']}: LOI {r}")
            rows.append((v["record"], "LOI", v["expected"]["label"]))
            continue
        exp = v["expected"]
        fdev = np.array(r["features"], np.float32)
        fexp = np.array(exp["features"], np.float32)
        same_lab = r["label"] == exp["label"]
        lab_ok += same_lab
        feat_ok += np.array_equal(fdev, fexp)
        feat_close += np.allclose(fdev, fexp, rtol=1e-4, atol=1e-5)
        t_model.append(r["t_model_us"]); t_dsp.append(r["t_dsp_us"])
        rows.append((v["record"], r["label"], exp["label"]))
        if a.verbose or not same_lab:
            print(f"[{i + 1:3d}] {v['record']} that={v['true_label']} py={exp['label']:5s} dev={r['label']:5s} "
                  f"{'OK' if same_lab else 'KHAC'}  dsp {r['t_dsp_us'] / 1000:.1f} ms  model {r['t_model_us']} us")
    n = len(vecs)
    print("=" * 60)
    print(f"Nhan trung Python:               {lab_ok}/{n} = {100 * lab_ok / n:.1f}%  (tieu chi >= 99%)")
    print(f"Dac trung trung tung bit:        {feat_ok}/{n}")
    print(f"Dac trung trung (rtol 1e-4):     {feat_close}/{n}")
    if t_model:
        print(f"Thoi gian DSP:   TB {np.mean(t_dsp) / 1000:.1f} ms, max {np.max(t_dsp) / 1000:.1f} ms")
        print(f"Thoi gian model: TB {np.mean(t_model):.0f} us, max {np.max(t_model)} us (ngan sach < 100 ms)")
    out = os.path.join(ROOT, "test", "replay_result.json")
    with open(out, "w") as f:
        json.dump({"label_match": lab_ok / n, "feat_exact": feat_ok / n, "feat_close": feat_close / n,
                   "t_dsp_ms_mean": float(np.mean(t_dsp) / 1000) if t_dsp else None,
                   "t_model_us_mean": float(np.mean(t_model)) if t_model else None,
                   "t_model_us_max": int(np.max(t_model)) if t_model else None, "rows": rows}, f, indent=1)
    print("Da ghi", os.path.relpath(out, ROOT))
    s.close()


if __name__ == "__main__":
    main()
