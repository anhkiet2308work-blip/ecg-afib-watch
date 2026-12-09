"""
extract_features.py - Trich 12 dac trung cho 8.528 ban ghi CinC 2017 bang DUNG ma C (ctypes).

Moi ban ghi:
  - cua so "center": 30 s o giua (ban ghi < 30 s dung toan bo)  -> dung cho danh gia/CV/test
  - cua so tang cuong (augmentation) "start"/"end": 30 s dau/cuoi neu ban ghi >= 40 s -> chi dung de train
Tin hieu dung gia tri ADC int16 goc (d_signal), giong het test vector va du lieu gui vao firmware.

Ket qua: ml/cache/features.npz
"""
import os
import sys
import time

import numpy as np
import wfdb

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ecg_dsp_py as dsp  # noqa: E402
from download_data import CINC_DIR  # noqa: E402

FS = dsp.FS
WIN = 30 * FS
CLASSES = ["N", "A", "O", "~"]          # 0 Binh thuong, 1 Rung nhi, 2 Nhip khac, 3 Nhieu
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cache", "features.npz")


def windows(n):
    """Tra ve danh sach (loai, start). center luon co; start/end chi khi ban ghi du dai."""
    c = max(0, (n - WIN) // 2)
    out = [("center", c)]
    if n >= WIN + 10 * FS:
        out += [("start", 0), ("end", n - WIN)]
    return out


def load_int16(rec_path):
    r = wfdb.rdrecord(rec_path, physical=False)
    return r.d_signal[:, 0].astype(np.int16)


def main():
    base = os.path.join(CINC_DIR, "training2017")
    labels = [l.strip().split(",") for l in open(os.path.join(CINC_DIR, "REFERENCE-v3.csv")) if l.strip()]
    feats, y, rec_ids, kinds, quals, lens = [], [], [], [], [], []
    t0 = time.time()
    for i, (rec, lab) in enumerate(labels):
        sig = load_int16(os.path.join(base, rec))
        for kind, a in windows(len(sig)):
            seg = sig[a:a + WIN].astype(np.float32)
            res = dsp.analyze(seg)
            feats.append(res["features"])
            quals.append(res["quality"])
            y.append(CLASSES.index(lab))
            rec_ids.append(rec)
            kinds.append(kind)
            lens.append(len(sig))
        if (i + 1) % 1000 == 0:
            print(f"  {i + 1}/{len(labels)} ban ghi, {time.time() - t0:.0f} s")
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    np.savez_compressed(OUT, X=np.array(feats, np.float32), y=np.array(y), rec=np.array(rec_ids),
                        kind=np.array(kinds), quality=np.array(quals, np.uint32), rec_len=np.array(lens),
                        feature_names=np.array(dsp.FEATURE_NAMES), classes=np.array(CLASSES))
    yc = np.array(y)[np.array(kinds) == "center"]
    print(f"Xong {len(labels)} ban ghi -> {len(feats)} cua so ({time.time() - t0:.0f} s)")
    print("Phan bo nhan (center):", {c: int((yc == k).sum()) for k, c in enumerate(CLASSES)})
    print("Da ghi", os.path.relpath(OUT))


if __name__ == "__main__":
    main()
