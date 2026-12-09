"""
export_vectors.py - Xuat 100 test vector tu TAP TEST (khong dung de train): 25 ban ghi moi lop.

Moi vector: test/vectors/<rec>.i16 (int16 little-endian, 300 Hz, cua so 30 s giua)
manifest.json: nhan that, dac trung/quality/xac suat/nhan he thong ky vong (tinh bang ma C qua ctypes
+ model emlearn y het firmware).
"""
import json
import os
import pickle
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import ecg_dsp_py as dsp  # noqa: E402
from download_data import CINC_DIR  # noqa: E402
from extract_features import WIN, load_int16, CLASSES  # noqa: E402
from train import to_c, system_predict  # noqa: E402

OUT = os.path.join(ROOT, "test", "vectors")
LABEL_NAMES = ["N", "A", "O", "RETRY"]   # nhan he thong (giong analysis_label_name trong firmware)


def main():
    with open(os.path.join(HERE, "cache", "model.pkl"), "rb") as f:
        m = pickle.load(f)
    cmodel = to_c(m["sk"])
    thr, gate = m["meta"]["af_threshold"], m["meta"]["gate_mask"]
    labels = dict(l.strip().split(",") for l in open(os.path.join(CINC_DIR, "REFERENCE-v3.csv")) if l.strip())
    rng = np.random.default_rng(2017)
    test = sorted(m["test_recs"])
    pick = []
    for c in CLASSES:
        cand = [r for r in test if labels[r] == c]
        pick += list(rng.choice(cand, size=min(25, len(cand)), replace=False))
    os.makedirs(OUT, exist_ok=True)
    manifest = []
    for rec in sorted(pick):
        sig = load_int16(os.path.join(CINC_DIR, "training2017", rec))
        a = max(0, (len(sig) - WIN) // 2)
        seg = sig[a:a + WIN].astype("<i2")
        seg.tofile(os.path.join(OUT, f"{rec}.i16"))
        res = dsp.analyze(seg.astype(np.float32))
        proba = cmodel.predict_proba(res["features"][None, :].astype(np.float32))[0]
        lab = int(system_predict(proba[None, :], np.array([res["quality"]], np.uint32), thr)[0])
        manifest.append({
            "record": rec, "file": f"{rec}.i16", "n": int(len(seg)), "true_label": labels[rec],
            "expected": {"label": LABEL_NAMES[lab], "quality": res["quality"], "n_r": int(len(res["r_idx"])),
                         "features": [float(v) for v in res["features"]], "proba": [float(v) for v in proba]},
        })
    with open(os.path.join(OUT, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump({"fs": 300, "af_threshold": thr, "gate_mask": gate, "feature_names": dsp.FEATURE_NAMES,
                   "vectors": manifest}, f, indent=1)
    agree = np.mean([v["expected"]["label"] == (v["true_label"] if v["true_label"] != "~" else "RETRY")
                     for v in manifest])
    print(f"Da xuat {len(manifest)} vector vao test/vectors/ (nhan he thong trung nhan that: {agree:.0%})")


if __name__ == "__main__":
    main()
