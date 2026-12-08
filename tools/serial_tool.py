"""
serial_tool.py - Doc/ghi Serial cho firmware test phan cung (ESP32-S3, VID 0x303A).

- Tu tim cong COM theo VID 303A (khong doan so COM).
- Tu mo lai neu cong bi mat; neu board reset lien tuc -> dung lai va canh bao.
- Gui lenh (vd: i, o, m, e...), doc den khi thay "#DONE <lenh>" hoac het thoi gian.
- Dong du lieu Plotter (ecg:/red:) duoc ghi ra CSV thay vi in ra man hinh; co the ve PNG.

Vi du:
  python tools/serial_tool.py --cmd i
  python tools/serial_tool.py --cmd e --timeout 30 --csv logs/ecg.csv --png logs/ecg.png
  python tools/serial_tool.py --listen 5          # chi doc 5 s (xem banner sau khi nap)
"""
import argparse
import os
import re
import sys
import time

import serial
import serial.tools.list_ports

VID = 0x303A
BOOT_LOOP_PATTERNS = ("invalid header", "rst:0x", "ets_main.c", "waiting for download")


def find_port():
    for p in serial.tools.list_ports.comports():
        if p.vid == VID:
            return p.device
    return None


def open_port(wait_s):
    """Mo cong (khong bat DTR/RTS de tranh reset chip)."""
    deadline = time.time() + wait_s
    while time.time() < deadline:
        dev = find_port()
        if dev:
            try:
                s = serial.Serial()
                s.port = dev
                s.baudrate = 115200
                s.timeout = 0.1
                s.dtr = False
                s.rts = False
                s.open()
                return s
            except serial.SerialException as e:
                if time.time() + 0.3 >= deadline:
                    print(f"!! Thay {dev} nhung KHONG MO DUOC: {e}")
        time.sleep(0.3)
    return None


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser()
    ap.add_argument("--cmd", default="", help="chuoi lenh gui (moi ky tu la 1 lenh, chay tuan tu)")
    ap.add_argument("--timeout", type=float, default=40, help="thoi gian toi da moi lenh (s)")
    ap.add_argument("--listen", type=float, default=0, help="chi doc trong N giay, khong gui lenh")
    ap.add_argument("--csv", default="", help="file CSV luu dong ecg:/red:/ir:")
    ap.add_argument("--png", default="", help="ve do thi du lieu Plotter ra PNG (can matplotlib)")
    ap.add_argument("--show-plot", action="store_true", help="in ca dong du lieu Plotter ra man hinh")
    ap.add_argument("--log", default="", help="ghi toan bo log ra file")
    args = ap.parse_args()

    s = open_port(10)
    if not s:
        print("!! Khong tim thay cong COM co VID 303A. Board mat cong?\n"
              "!! DUNG LAI: giu nut BOOT khi cam USB de vao che do nap, roi bao lai.")
        return 2
    print(f">> Da mo {s.port}")

    plot_rows = []      # danh sach dict {ten: gia tri}
    log_f = open(args.log, "a", encoding="utf-8") if args.log else None
    reconnects = 0
    buf = b""

    def read_lines():
        nonlocal s, buf, reconnects
        try:
            data = s.read(4096)
        except (serial.SerialException, OSError):
            reconnects += 1
            print(f"!! Mat cong COM (lan {reconnects}), dang mo lai...")
            try:
                s.close()
            except Exception:
                pass
            if reconnects > 3:
                raise RuntimeError("bootloop")
            s = open_port(10)
            if not s:
                raise RuntimeError("lost")
            print(f">> Da mo lai {s.port}")
            return []
        buf += data
        out = []
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            out.append(line.decode("utf-8", errors="replace").rstrip("\r"))
        return out

    plot_re = re.compile(r"^([a-z]+:-?\d+)(,[a-z]+:-?\d+)*$")

    def handle(line):
        low = line.lower()
        if any(p in low for p in BOOT_LOOP_PATTERNS):
            print("!! CANH BAO: thay dong cua ROM bootloader:", line)
        if log_f:
            log_f.write(line + "\n")
        if plot_re.match(line):
            row = {}
            for kv in line.split(","):
                k, v = kv.split(":")
                row[k] = int(v)
            plot_rows.append(row)
            if args.show_plot:
                print(line)
            return
        print(line)

    try:
        if args.listen > 0:
            t_end = time.time() + args.listen
            while time.time() < t_end:
                for ln in read_lines():
                    handle(ln)
        for cmd in args.cmd:
            # xa bo dem cu
            for ln in read_lines():
                handle(ln)
            print(f"\n>> Gui lenh '{cmd}'")
            s.write(cmd.encode())
            s.flush()
            t_end = time.time() + args.timeout
            done = False
            while time.time() < t_end and not done:
                for ln in read_lines():
                    handle(ln)
                    if ln.strip() == f"#DONE {cmd}":
                        done = True
            if not done:
                print(f"!! Het {args.timeout:.0f} s ma khong thay '#DONE {cmd}'")
    except RuntimeError as e:
        if str(e) == "bootloop":
            print("!! Cong COM mat/xuat hien lien tuc -> board co the dang reset lien tuc.\n"
                  "!! DUNG LAI, khong nap mu quang. Giu BOOT khi cam USB roi bao lai.")
        else:
            print("!! Mat cong COM va khong mo lai duoc.")
        return 3
    finally:
        try:
            s.close()
        except Exception:
            pass
        if log_f:
            log_f.close()

    if plot_rows:
        keys = list(plot_rows[0].keys())
        print(f">> {len(plot_rows)} dong du lieu Plotter ({', '.join(keys)})")
        if args.csv:
            os.makedirs(os.path.dirname(args.csv) or ".", exist_ok=True)
            with open(args.csv, "w", encoding="utf-8") as f:
                f.write(",".join(keys) + "\n")
                for r in plot_rows:
                    f.write(",".join(str(r.get(k, "")) for k in keys) + "\n")
            print(f">> Da luu {args.csv}")
        if args.png:
            try:
                import matplotlib
                matplotlib.use("Agg")
                import matplotlib.pyplot as plt
            except ImportError:
                print("!! Chua co matplotlib, bo qua ve PNG")
                return 0
            os.makedirs(os.path.dirname(args.png) or ".", exist_ok=True)
            fig, axes = plt.subplots(len(keys), 1, figsize=(14, 3 * len(keys)), squeeze=False)
            for ax, k in zip(axes[:, 0], keys):
                ax.plot([r.get(k) for r in plot_rows], lw=0.8)
                ax.set_ylabel(k)
                ax.grid(alpha=0.3)
            fig.tight_layout()
            fig.savefig(args.png, dpi=90)
            print(f">> Da ve {args.png}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
