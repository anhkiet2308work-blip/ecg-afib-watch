"""Sinh src/sim_signals.h: các bản ghi ECG THẬT (PhysioNet/CinC 2017, tập test) để chế độ giả lập trên đồng hồ.
Chỉ chọn bản ghi mà hệ thống nhận ĐÚNG nhãn thật, ưu tiên độ tin cậy cao -> demo ổn định.
Dữ liệu CinC 2017: giấy phép ODC-By, ghi nguồn trong docs.
"""
import json, os, sys
import numpy as np
sys.stdout.reconfigure(encoding="utf-8")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VEC = os.path.join(ROOT, "test", "vectors")
m = json.load(open(os.path.join(VEC, "manifest.json")))
LBL = {"N": 0, "A": 1, "O": 2, "RETRY": 3}
# (nhãn thật, tên hiển thị trên OLED, số bản ghi)
PLAN = [("N", "Bình thường", 1), ("A", "Rung nhĩ", 2), ("O", "Nhịp khác", 1), ("~", "Nhiễu", 1)]
picked = []
for true, name, k in PLAN:
    cands = []
    for v in m["vectors"]:
        e = v["expected"]
        if v["true_label"] != true or v["n"] != 9000:   # chỉ lấy bản ghi đủ 30 s
            continue
        want = "RETRY" if true == "~" else true
        if e["label"] != want:
            continue
        conf = 1.0 if want == "RETRY" else e["proba"][LBL[want]]
        cands.append((conf, v))
    cands.sort(key=lambda c: -c[0])
    for conf, v in cands[:k]:
        picked.append((name, v, conf))
        print(f"{name:12s} {v['record']}  nhan he thong {v['expected']['label']}  tin cay {conf:.2f}")
HDR = ["#pragma once", "// SINH TỰ ĐỘNG bởi tools/make_sim.py – KHÔNG sửa tay.",
       "// Bản ghi ECG THẬT từ PhysioNet/CinC Challenge 2017 (ODC-By), 300 Hz, 30 s, int16 (đơn vị gốc của dataset).",
       "// Dùng cho chế độ GIẢ LẬP (demo): đồng hồ phát lại như đang đo, AI phân tích như thường.",
       "#include <stdint.h>", "", f"#define SIM_N_SIGNALS {len(picked)}", "#define SIM_N_SAMPLES 9000", "",
       "struct SimSignal { const char *name; const char *record; uint8_t expected; const int16_t *data; };",
       "extern const SimSignal SIM_SIGNALS[SIM_N_SIGNALS];", ""]
L = ["// SINH TỰ ĐỘNG bởi tools/make_sim.py – KHÔNG sửa tay. Dữ liệu: PhysioNet/CinC 2017 (ODC-By).",
     '#include "sim_signals.h"', ""]
for i, (name, v, _) in enumerate(picked):
    x = np.fromfile(os.path.join(VEC, v["file"]), dtype="<i2")
    assert len(x) == 9000
    rows = [", ".join(str(int(a)) for a in x[j:j + 20]) for j in range(0, len(x), 20)]
    L.append(f"static const int16_t SIM_SIG_{i}[SIM_N_SAMPLES] = {{  // {v['record']}")
    L.append(",\n".join("    " + r for r in rows))
    L.append("};")
L.append("")
L.append("const SimSignal SIM_SIGNALS[SIM_N_SIGNALS] = {")
for i, (name, v, _) in enumerate(picked):
    L.append(f'    {{"{name}", "{v["record"]}", {LBL[v["expected"]["label"]]}, SIM_SIG_{i}}},')
L.append("};")
NL = "\n"
open(os.path.join(ROOT, "src", "sim_signals.h"), "w", encoding="utf-8", newline=NL).write(NL.join(HDR) + NL)
open(os.path.join(ROOT, "src", "sim_signals.cpp"), "w", encoding="utf-8", newline=NL).write(NL.join(L) + NL)
print("Da ghi src/sim_signals.h + src/sim_signals.cpp")
