"""
validate_rpeaks.py - Kiem chung bo tim dinh R (lib/ecg_dsp, Pan-Tompkins) - tieu chi Phase 1.

1) MIT-BIH Arrhythmia (20 ban ghi, chu thich tung nhip do bac si = "dap an that"):
   360 Hz -> resample 300 Hz, chia cua so 30 s lien tiep (dung nhu tren dong ho).
2) CinC 2017 (20 ban ghi: 10 Normal + 10 AF): khong co chu thich nhip -> so voi neurokit2.

Dung sai ghep: 150 ms (chuan ANSI/AAMI EC57) va 50 ms. Ket qua: Se, PPV.
Ghi bao cao: ml/reports/rpeak_validation.md
"""
import os
import sys
import warnings

import numpy as np
import wfdb
from scipy.signal import resample_poly

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ecg_dsp_py as dsp  # noqa: E402
from download_data import MITDB_RECORDS, MITDB_DIR, CINC_DIR  # noqa: E402

FS = dsp.FS
WIN = 30 * FS
EDGE = int(0.3 * FS)   # bo qua 0.3 s o 2 dau cua so (qua do bo loc; tham chieu cung khong danh dau sat mep)
BEAT_SYMBOLS = set("NLRBAaJSVrFejnE/fQ?")
REPORT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "reports", "rpeak_validation.md")


def match(ref, det, tol, n=WIN):
    """Ghep tham lam: moi nhip tham chieu ghep voi 1 phat hien gan nhat trong dung sai.
    Chi tinh trong vung [EDGE, n - EDGE) cua cua so (ap dung nhu nhau cho ref va det)."""
    ref = np.sort(np.asarray(ref)); det = np.sort(np.asarray(det))
    used = np.zeros(len(det), bool)
    ref_ok = np.zeros(len(ref), bool)
    for k, r in enumerate(ref):
        if len(det) == 0:
            break
        i = np.searchsorted(det, r)
        best, bd = -1, tol + 1
        for j in (i - 1, i):
            if 0 <= j < len(det) and not used[j] and abs(det[j] - r) <= tol and abs(det[j] - r) < bd:
                best, bd = j, abs(det[j] - r)
        if best >= 0:
            used[best] = True
            ref_ok[k] = True
    # Ghep tren toan bo; chi DEM nhung nhip nam trong vung giua [EDGE, n - EDGE)
    rin = (ref >= EDGE) & (ref < n - EDGE)
    din = (det >= EDGE) & (det < n - EDGE)
    tp = int(np.sum(ref_ok & rin))
    fn = int(np.sum(~ref_ok & rin))
    fp = int(np.sum(~used & din))
    return tp, fn, fp  # TP, FN, FP


def eval_windows(sig, ref, tols):
    """Chay detector tren tung cua so 30 s, cong don TP/FN/FP cho moi dung sai."""
    acc = {t: np.zeros(3, int) for t in tols}
    for a in range(0, len(sig) - WIN + 1, WIN):
        r = dsp.analyze(sig[a:a + WIN])["r_idx"]
        rr = ref[(ref >= a) & (ref < a + WIN)] - a
        for t in tols:
            acc[t] += match(rr, r, t)
    return acc


def se_ppv(c):
    tp, fn, fp = c
    return 100.0 * tp / max(tp + fn, 1), 100.0 * tp / max(tp + fp, 1)


def run_mitdb(tols):
    rows, tot = [], {t: np.zeros(3, int) for t in tols}
    for rec in MITDB_RECORDS:
        p = os.path.join(MITDB_DIR, rec)
        r = wfdb.rdrecord(p, channels=[0])
        ann = wfdb.rdann(p, "atr")
        sig = resample_poly(r.p_signal[:, 0], 5, 6)  # 360 -> 300 Hz
        beats = np.array([s for s, sym in zip(ann.sample, ann.symbol) if sym in BEAT_SYMBOLS])
        ref = np.round(beats * 300 / 360).astype(int)
        acc = eval_windows(sig, ref, tols)
        for t in tols:
            tot[t] += acc[t]
        rows.append((rec, acc))
        se, ppv = se_ppv(acc[tols[0]])
        print(f"  mitdb {rec}: Se {se:6.2f}%  PPV {ppv:6.2f}%  (nhip {acc[tols[0]][0] + acc[tols[0]][1]})")
    return rows, tot


def cinc_pick(n_each=10):
    base = os.path.join(CINC_DIR, "training2017")
    labels = dict(l.strip().split(",") for l in open(os.path.join(CINC_DIR, "REFERENCE-v3.csv")))
    pick = [k for k, v in labels.items() if v == "N"][:n_each] + [k for k, v in labels.items() if v == "A"][:n_each]
    return base, labels, pick


def run_cinc(tols, ref_name):
    """So ecg_dsp voi 1 bo do tham chieu ('xqrs' = wfdb.processing, 'neurokit2', hoac 'nk_vs_xqrs'
    = so 2 thu vien tham chieu voi nhau de biet do tin cay cua chinh 'dap an')."""
    import logging
    import neurokit2 as nk
    from wfdb import processing
    logging.disable(logging.CRITICAL)
    base, labels, pick = cinc_pick()
    rows, tot = [], {t: np.zeros(3, int) for t in tols}
    for rec in pick:
        sig = wfdb.rdrecord(os.path.join(base, rec)).p_signal[:, 0]
        # CinC: cua so 30 s o giua (giong khi huan luyen); ban ghi < 30 s dung toan bo
        a = max(0, (len(sig) - WIN) // 2)
        seg = sig[a:a + WIN]
        n = len(seg)

        def cut(p):
            p = np.asarray(p, int)
            return p[(p >= a) & (p < a + n)] - a

        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            nkp = cut(nk.ecg_peaks(nk.ecg_clean(sig, sampling_rate=FS), sampling_rate=FS)[1]["ECG_R_Peaks"])
            xq = cut(processing.xqrs_detect(sig, fs=FS, verbose=False))
        if ref_name == "xqrs":
            ref, det = xq, dsp.analyze(seg)["r_idx"]
        elif ref_name == "neurokit2":
            ref, det = nkp, dsp.analyze(seg)["r_idx"]
        else:
            ref, det = xq, nkp
        acc = {t: np.array(match(ref, det, t, n)) for t in tols}
        for t in tols:
            tot[t] += acc[t]
        rows.append((f"{rec} ({labels[rec]})", acc))
    return rows, tot


def table(title, rows, tot, tols):
    out = [f"### {title}", "", "| Ban ghi | Nhip | " + " | ".join(f"Se/PPV ±{int(t * 1000 / FS)} ms" for t in tols) + " |",
           "|---|---|" + "---|" * len(tols)]
    for name, acc in rows:
        c0 = acc[tols[0]]
        out.append(f"| {name} | {c0[0] + c0[1]} | " + " | ".join("%.2f / %.2f" % se_ppv(acc[t]) for t in tols) + " |")
    c0 = tot[tols[0]]
    out.append(f"| **Tong** | **{c0[0] + c0[1]}** | " + " | ".join("**%.2f / %.2f**" % se_ppv(tot[t]) for t in tols) + " |")
    return "\n".join(out)


def main():
    tols = [int(0.150 * FS), int(0.050 * FS)]
    print("MIT-BIH (dap an bac si):")
    mrows, mtot = run_mitdb(tols)
    res = {"MIT-BIH (dap an bac si)": mtot}
    sections = [table("MIT-BIH Arrhythmia - 20 ban ghi, resample 360->300 Hz, cac cua so 30 s lien tiep, "
                      "tham chieu = chu thich bac si", mrows, mtot, tols)]
    for ref, title in (("xqrs", "CinC 2017 - ecg_dsp so voi wfdb.processing.xqrs"),
                       ("neurokit2", "CinC 2017 - ecg_dsp so voi neurokit2"),
                       ("nk_vs_xqrs", "CinC 2017 - neurokit2 so voi xqrs (2 thu vien tham chieu so voi nhau)")):
        print(title)
        rows, tot = run_cinc(tols, ref)
        res[title] = tot
        sections.append(table(title + " - 10 N + 10 AF, cua so 30 s giua", rows, tot, tols))
    md = ["# Kiem chung tim dinh R (Phase 1)", "",
          "Detector: Pan-Tompkins trong `lib/ecg_dsp` (goi qua ctypes, dung ma C cua firmware), cua so 30 s.",
          "Tieu chi: Se va PPV >= 99% (dung sai ±150 ms theo ANSI/AAMI EC57; ±50 ms chi de tham khao).",
          "Bo qua 0.3 s o hai dau moi cua so (qua do bo loc), ap dung nhu nhau cho tham chieu va phat hien.", ""]
    md += ["## Tong hop", "", "| So sanh | Se/PPV ±150 ms | Se/PPV ±50 ms |", "|---|---|---|"]
    for k, tot in res.items():
        md.append(f"| {k} | " + " | ".join("%.2f / %.2f" % se_ppv(tot[t]) for t in tols) + " |")
    md += ["", "Luu y: ±50 ms thap tren CinC chu yeu do QRS hai pha - ecg_dsp chon dinh co bien do lon nhat",
           "(co the la song am), thu vien khac chon song duong; khoang RR khong doi nen khong anh huong dac trung.", ""]
    md += sum(([s, ""] for s in sections), [])
    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w", encoding="utf-8") as f:
        f.write(chr(10).join(md))
    for k, tot in res.items():
        print(f"TONG {k}: " + "  ".join("±%d ms Se %.2f%% PPV %.2f%%" % ((int(t * 1000 / FS),) + se_ppv(tot[t])) for t in tols))
    print("Da ghi", os.path.relpath(REPORT))


if __name__ == "__main__":
    main()
