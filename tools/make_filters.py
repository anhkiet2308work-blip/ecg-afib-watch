"""
make_filters.py - Thiet ke bo loc bang scipy.signal va sinh header he so cho C.

Sinh: lib/ecg_dsp/src/ecg_filter_coeffs.h
  - ECG_BP_SOS    : Butterworth thong dai 0.5-40 Hz (bac 2 -> 2 biquad)  -> tin hieu hien thi/phan tich
  - ECG_NOTCH_SOS : notch 50 Hz, Q=30 (1 biquad)                          -> khu nhieu dien luoi
  - ECG_QRS_SOS   : Butterworth thong dai 5-15 Hz (bac 2 -> 2 biquad)    -> nhanh do QRS (Pan-Tompkins)

Moi biquad: [b0, b1, b2, a1, a2] (a0 = 1), dang Direct Form II transposed.
Chay:  python tools/make_filters.py
"""
import os

import numpy as np
from scipy import signal

FS = 300.0
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "lib", "ecg_dsp", "src", "ecg_filter_coeffs.h")


def sos_rows(sos):
    rows = []
    for s in sos:
        b0, b1, b2, a0, a1, a2 = s
        assert abs(a0 - 1.0) < 1e-12
        rows.append((b0, b1, b2, a1, a2))
    return rows


def fmt(name, rows, comment):
    lines = [f"/* {comment} */", f"#define {name}_N {len(rows)}",
             f"static const float {name}[{name}_N][5] = {{"]
    for r in rows:
        lines.append("    {" + ", ".join(f"{v:.9e}f" for v in r) + "},")
    lines.append("};")
    return "\n".join(lines)


def main():
    bp = signal.butter(2, [0.5, 40.0], btype="bandpass", fs=FS, output="sos")
    b, a = signal.iirnotch(50.0, 30.0, fs=FS)
    notch = np.array([[b[0], b[1], b[2], 1.0, a[1] / a[0], a[2] / a[0]]])
    notch[0, :3] /= a[0]
    qrs = signal.butter(2, [5.0, 15.0], btype="bandpass", fs=FS, output="sos")

    # In dap ung de kiem tra
    for name, sos in (("BP 0.5-40", bp), ("NOTCH 50", notch), ("QRS 5-15", qrs)):
        w, h = signal.sosfreqz(sos, worN=[0.5, 1, 5, 10, 15, 40, 50], fs=FS)
        print(f"{name:10s}", "  ".join(f"{f:g}Hz:{20*np.log10(abs(x)+1e-12):6.1f}dB" for f, x in zip(w, h)))

    txt = "\n".join([
        "/* TU DONG SINH boi tools/make_filters.py - KHONG SUA TAY */",
        "#pragma once",
        f"/* fs = {FS:g} Hz; moi hang: b0, b1, b2, a1, a2 (a0 = 1) */",
        "",
        fmt("ECG_BP_SOS", sos_rows(bp), "Butterworth thong dai 0.5-40 Hz, bac 2"),
        "",
        fmt("ECG_NOTCH_SOS", sos_rows(notch), "Notch 50 Hz, Q = 30"),
        "",
        fmt("ECG_QRS_SOS", sos_rows(qrs), "Butterworth thong dai 5-15 Hz, bac 2 (Pan-Tompkins)"),
        "",
    ])
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(txt)
    print("Da ghi", os.path.relpath(OUT, ROOT))


if __name__ == "__main__":
    main()
