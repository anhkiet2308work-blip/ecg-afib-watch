"""
train.py - Huan luyen, chon sieu tham so, chon nguong AF, danh gia 1 lan tren tap test, export C.

Quy trinh (khong ro ri du lieu):
  1. Chia 80/20 THEO BAN GHI, phan tang theo nhan, seed co dinh.
  2. 5-fold StratifiedGroupKFold tren 80% (nhom = ban ghi): chon mo hinh + sieu tham so
     theo F1 trung binh kieu CinC 2017 = mean(F1_N, F1_A, F1_O).
     Train dung ca cua so tang cuong; validation chi dung cua so "center".
  3. Du doan out-of-fold bang model DA CHUYEN SANG C (emlearn) -> chon nguong xac suat AF
     sao cho do nhay AF >= 90% (uu tien), trong cac nguong dat thi lay F1 CinC cao nhat.
  4. Train lai tren toan bo 80%, chuyen emlearn, danh gia DUY NHAT 1 lan tren 20% test.
He thong danh gia = dung nhu tren dong ho: co "cong chat luong" (tin hieu xau -> "Do lai" = lop nhieu).

Ket qua: lib/model/afib_model.h, lib/model/model_meta.h, ml/reports/*, ml/cache/model.pkl
"""
import itertools
import json
import os
import pickle
import sys
import time
import warnings

import emlearn
import numpy as np
from sklearn.ensemble import ExtraTreesClassifier, RandomForestClassifier
from sklearn.metrics import confusion_matrix, f1_score
from sklearn.model_selection import StratifiedGroupKFold, train_test_split

warnings.filterwarnings("ignore")
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import ecg_dsp_py as dsp  # noqa: E402

SEED = 42
CLASSES = ["N", "A", "O", "~"]
CLASS_VI = ["Binh thuong", "Nghi rung nhi", "Nhip bat thuong khac", "Tin hieu nhieu"]
AF, NOISE = 1, 3
TARGET_SE_AF = 0.90
MODEL_BUDGET_KB = 140          # ngan sach 150 KB, chua 10 KB du phong
ESP32_BYTES_PER_NODE = 9.6     # do tu firmware.elf (xtensa-nm): 187930 B / 19598 nut
REPORTS = os.path.join(HERE, "reports")
MODEL_DIR = os.path.join(ROOT, "lib", "model")
# Co chat luong khien he thong tra "Do lai" (khong doan nhan). lead_off/saturated chi co tren thiet bi.
GATE_MASK = 1 | 2 | 4 | 8 | 32   # lead_off | saturated | too_few | too_many | low_sqi

GRID = {
    "model": ["rf", "et"],
    "n_estimators": [10, 20, 30],
    "max_depth": [6, 8, 10],
    "min_samples_leaf": [1, 5],
}


def make_model(p):
    cls = RandomForestClassifier if p["model"] == "rf" else ExtraTreesClassifier
    return cls(n_estimators=p["n_estimators"], max_depth=p["max_depth"], min_samples_leaf=p["min_samples_leaf"],
               class_weight="balanced", random_state=SEED, n_jobs=-1)


def to_c(model):
    return emlearn.convert(model, method="inline", dtype="float", leaf_bits=8)


def cinc_f1(y, p):
    f = f1_score(y, p, labels=[0, 1, 2, 3], average=None, zero_division=0)
    return float(np.mean(f[:3])), f


def system_predict(proba, quality, thr):
    """Luat quyet dinh tren dong ho: cong chat luong -> nguong AF -> argmax cac lop con lai."""
    pred = np.argmax(np.where(np.arange(4) == AF, -1, proba), axis=1)
    pred[proba[:, AF] >= thr] = AF
    pred[(quality & GATE_MASK) != 0] = NOISE
    return pred


def se_sp_af(y, p):
    tp = np.sum((y == AF) & (p == AF)); fn = np.sum((y == AF) & (p != AF))
    tn = np.sum((y != AF) & (p != AF)); fp = np.sum((y != AF) & (p == AF))
    return tp / max(tp + fn, 1), tn / max(tn + fp, 1)


def main():
    d = np.load(os.path.join(HERE, "cache", "features.npz"))
    X, y, rec, kind, q = d["X"], d["y"], d["rec"], d["kind"], d["quality"]
    center = kind == "center"

    # ---- 1. Chia 80/20 theo ban ghi ----
    recs_c, y_c = rec[center], y[center]
    tr_recs, te_recs = train_test_split(recs_c, test_size=0.2, stratify=y_c, random_state=SEED)
    tr_set, te_set = set(tr_recs), set(te_recs)
    in_tr = np.array([r in tr_set for r in rec])
    in_te = np.array([r in te_set for r in rec]) & center
    print(f"Train: {len(tr_recs)} ban ghi ({in_tr.sum()} cua so) | Test: {len(te_recs)} ban ghi")

    Xtr, ytr, rtr, ctr, qtr = X[in_tr], y[in_tr], rec[in_tr], center[in_tr], q[in_tr]

    # ---- 2. CV chon sieu tham so ----
    cv = StratifiedGroupKFold(n_splits=5, shuffle=True, random_state=SEED)
    folds = list(cv.split(Xtr, ytr, groups=rtr))
    results = []
    t0 = time.time()
    keys = list(GRID)
    for vals in itertools.product(*GRID.values()):
        p = dict(zip(keys, vals))
        scores = []
        for tri, vai in folds:
            vai = vai[ctr[vai]]
            m = make_model(p).fit(Xtr[tri], ytr[tri])
            scores.append(cinc_f1(ytr[vai], m.predict(Xtr[vai]))[0])
        results.append((float(np.mean(scores)), float(np.std(scores)), p))
    results.sort(key=lambda r: -r[0])
    print(f"CV {len(results)} cau hinh x 5 fold: {time.time() - t0:.0f} s")
    # Rang buoc kich thuoc: uoc tinh Flash tren ESP32 = so nut x byte/nut (do tu ELF that: 9.6 B/nut)
    for i, (s, sd, p) in enumerate(results):
        nodes = sum(e.tree_.node_count for e in make_model(p).fit(Xtr, ytr).estimators_)
        kb = nodes * ESP32_BYTES_PER_NODE / 1024
        results[i] = (s, sd, p, kb)
    for s, sd, p, kb in results[:6]:
        print(f"  F1 CinC {s:.4f} ± {sd:.4f}  ~{kb:5.0f} KB  {p}")
    fit_budget = [r for r in results if r[3] <= MODEL_BUDGET_KB]
    best = fit_budget[0][2]
    print(f"Chon cau hinh F1 cao nhat trong ngan sach {MODEL_BUDGET_KB} KB: {best} (~{fit_budget[0][3]:.0f} KB)")

    # ---- 3. OOF bang model C (emlearn) -> chon nguong AF ----
    oof_p = np.zeros((len(Xtr), 4)); oof_mask = np.zeros(len(Xtr), bool)
    for tri, vai in folds:
        vai = vai[ctr[vai]]
        c = to_c(make_model(best).fit(Xtr[tri], ytr[tri]))
        oof_p[vai] = c.predict_proba(Xtr[vai])
        oof_mask[vai] = True
    yo, po, qo = ytr[oof_mask], oof_p[oof_mask], qtr[oof_mask]
    sweep = []
    for thr in np.round(np.arange(0.05, 0.96, 0.01), 2):
        pr = system_predict(po, qo, thr)
        se, sp = se_sp_af(yo, pr)
        sweep.append((thr, se, sp, cinc_f1(yo, pr)[0]))
    ok = [s for s in sweep if s[1] >= TARGET_SE_AF]
    if ok:
        thr, se, sp, f1 = max(ok, key=lambda s: (s[3], s[0]))
        thr_reason = (f"Nguong lon nhat-F1 trong cac nguong dat Se AF >= {TARGET_SE_AF:.0%} tren OOF: "
                      f"Se {se:.3f}, Sp {sp:.3f}, F1 CinC {f1:.3f}")
    else:
        thr, se, sp, f1 = max(sweep, key=lambda s: (s[1], s[3]))
        thr_reason = (f"KHONG nguong nao dat Se AF >= {TARGET_SE_AF:.0%} tren OOF (gioi han do cong chat luong/dac trung); "
                      f"chon nguong cho Se lon nhat: Se {se:.3f}, Sp {sp:.3f}")
    print("Nguong AF:", thr, "-", thr_reason)

    # ---- 4. Model cuoi + danh gia test (1 lan) ----
    final = make_model(best).fit(Xtr, ytr)
    cmodel = to_c(final)
    Xte, yte, qte = X[in_te], y[in_te], q[in_te]
    pte = cmodel.predict_proba(Xte)
    pred_sys = system_predict(pte, qte, thr)
    pred_raw = system_predict(pte, np.zeros_like(qte), thr)
    f1_sys, f1c_sys = cinc_f1(yte, pred_sys)
    f1_raw, f1c_raw = cinc_f1(yte, pred_raw)
    se_t, sp_t = se_sp_af(yte, pred_sys)
    se_r, sp_r = se_sp_af(yte, pred_raw)
    gated = float(np.mean((qte & GATE_MASK) != 0))
    print(f"TEST he thong: F1 CinC {f1_sys:.4f} | Se AF {se_t:.4f} Sp AF {sp_t:.4f} | bi 'Do lai' {gated:.1%}")
    print(f"TEST model khong cong: F1 CinC {f1_raw:.4f} | Se AF {se_r:.4f} Sp AF {sp_r:.4f}")

    # ---- Xuat model C ----
    os.makedirs(MODEL_DIR, exist_ok=True)
    model_h = os.path.join(MODEL_DIR, "afib_model.h")
    cmodel.save(file=model_h, name="afib_model")
    with open(model_h, encoding="utf-8") as f:
        src = f.read()
    with open(model_h, "w", encoding="utf-8", newline="\n") as f:
        f.write("/* TU DONG SINH boi ml/train.py (emlearn) - KHONG SUA TAY */\n" + src)
    meta = {
        "classes": CLASSES, "classes_vi": CLASS_VI, "feature_names": list(d["feature_names"]),
        "af_threshold": float(thr), "gate_mask": GATE_MASK, "best_params": best, "seed": SEED,
    }
    with open(os.path.join(MODEL_DIR, "model_meta.h"), "w", encoding="utf-8", newline="\n") as f:
        f.write("/* TU DONG SINH boi ml/train.py - KHONG SUA TAY */\n#pragma once\n")
        f.write(f"#define AFIB_N_CLASSES 4\n#define AFIB_N_FEATURES {X.shape[1]}\n")
        f.write(f"#define AFIB_CLASS_N 0\n#define AFIB_CLASS_AF 1\n#define AFIB_CLASS_OTHER 2\n#define AFIB_CLASS_NOISE 3\n")
        f.write(f"#define AFIB_AF_THRESHOLD {thr:.2f}f   /* nguong xac suat AF (Se AF >= 90% tren OOF) */\n")
        f.write(f"#define AFIB_QUALITY_GATE_MASK 0x{GATE_MASK:02X}u /* co chat luong -> 'Do lai' */\n")
    os.makedirs(os.path.join(HERE, "cache"), exist_ok=True)
    with open(os.path.join(HERE, "cache", "model.pkl"), "wb") as f:
        pickle.dump({"sk": final, "meta": meta, "test_recs": list(te_recs)}, f)

    # ---- Kich thuoc + thoi gian suy luan (tren PC) ----
    size = model_size_bytes(model_h)
    size["nodes"] = int(sum(e.tree_.node_count for e in final.estimators_))
    size["esp32_kb"] = size["nodes"] * ESP32_BYTES_PER_NODE / 1024
    t = time.perf_counter()
    for _ in range(200):
        cmodel.predict_proba(Xte[:50])
    infer_us = (time.perf_counter() - t) / (200 * 50) * 1e6

    # ---- Bao cao ----
    write_report(results, best, sweep, thr, thr_reason, yte, pred_sys, pred_raw, f1_sys, f1c_sys, f1_raw, f1c_raw,
                 se_t, sp_t, se_r, sp_r, gated, final, d["feature_names"], size, infer_us, len(tr_recs), len(te_recs))
    print("Kich thuoc model (Flash, uoc tinh):", size)


def model_size_bytes(model_h):
    """Bien dich header bang gcc -Os de uoc tinh kich thuoc code + du lieu (x86-64, gan dung)."""
    import subprocess
    import tempfile
    gcc = dsp._find_gcc()
    with tempfile.TemporaryDirectory() as td:
        c = os.path.join(td, "m.c")
        with open(c, "w") as f:
            f.write(f'#include "{model_h}"\nint use(const float*x,float*o){{return afib_model_predict_proba(x,12,o,4);}}\n')
        o = os.path.join(td, "m.o")
        env = dict(os.environ); env["PATH"] = os.path.dirname(gcc) + os.pathsep + env["PATH"]
        subprocess.run([gcc, "-Os", "-c", c, "-o", o], check=True, env=env)
        sz = subprocess.run([os.path.join(os.path.dirname(gcc), "size"), o], capture_output=True, text=True, env=env).stdout
    parts = sz.strip().splitlines()[-1].split()
    return {"text": int(parts[0]), "data": int(parts[1]), "total": int(parts[0]) + int(parts[1]),
            "header_kb": round(os.path.getsize(model_h) / 1024, 1)}


def write_report(results, best, sweep, thr, thr_reason, yte, pred_sys, pred_raw, f1_sys, f1c_sys, f1_raw, f1c_raw,
                 se_t, sp_t, se_r, sp_r, gated, final, fnames, size, infer_us, ntr, nte):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    os.makedirs(REPORTS, exist_ok=True)

    for name, pred, title in (("confusion_matrix.png", pred_sys, "He thong (co cong chat luong)"),
                              ("confusion_matrix_model_only.png", pred_raw, "Chi model (khong cong)")):
        cm = confusion_matrix(yte, pred, labels=[0, 1, 2, 3])
        fig, ax = plt.subplots(figsize=(5.5, 4.8))
        ax.imshow(cm, cmap="Blues")
        for i in range(4):
            for j in range(4):
                ax.text(j, i, cm[i, j], ha="center", va="center", color="white" if cm[i, j] > cm.max() / 2 else "black")
        ax.set_xticks(range(4)); ax.set_yticks(range(4))
        ax.set_xticklabels(["N", "AF", "Khac", "Nhieu"]); ax.set_yticklabels(["N", "AF", "Khac", "Nhieu"])
        ax.set_xlabel("Du doan"); ax.set_ylabel("Nhan that"); ax.set_title(f"Test 20% - {title}")
        fig.tight_layout(); fig.savefig(os.path.join(REPORTS, name), dpi=110); plt.close(fig)

    imp = final.feature_importances_
    order = np.argsort(imp)[::-1]
    fig, ax = plt.subplots(figsize=(6, 4))
    ax.barh([fnames[i] for i in order][::-1], imp[order][::-1])
    ax.set_title("Do quan trong dac trung"); fig.tight_layout()
    fig.savefig(os.path.join(REPORTS, "feature_importance.png"), dpi=110); plt.close(fig)

    sw = np.array(sweep)
    fig, ax = plt.subplots(figsize=(6, 4))
    ax.plot(sw[:, 0], sw[:, 1], label="Se AF"); ax.plot(sw[:, 0], sw[:, 2], label="Sp AF"); ax.plot(sw[:, 0], sw[:, 3], label="F1 CinC")
    ax.axvline(thr, color="k", ls="--", lw=0.8); ax.axhline(TARGET_SE_AF, color="r", ls=":", lw=0.8)
    ax.set_xlabel("Nguong xac suat AF"); ax.legend(); ax.set_title("Chon nguong tren OOF (80% train)")
    fig.tight_layout(); fig.savefig(os.path.join(REPORTS, "threshold_sweep.png"), dpi=110); plt.close(fig)

    passed = se_t >= TARGET_SE_AF and sp_t >= TARGET_SE_AF
    L = ["# Bao cao mo hinh phat hien rung nhi (Phase 2)", "",
         f"- Du lieu: PhysioNet/CinC 2017, chia theo ban ghi 80/20 (seed {SEED}): train {ntr}, test {nte} ban ghi.",
         "- Dac trung: 12 dac trung RR tinh bang `lib/ecg_dsp` (cung ma C voi firmware), cua so 30 s.",
         f"- Mo hinh chon qua 5-fold CV: `{best}`, class_weight='balanced'.",
         "- Xuat C: emlearn inline, soft voting (xac suat la 8 bit). Moi so lieu ben duoi tinh bang model C nay.",
         f"- Nguong AF = **{thr:.2f}**. {thr_reason}.",
         "- He thong = nhu tren dong ho: tin hieu khong dat chat luong -> \"Do lai\" (tinh la lop Nhieu).", "",
         "## Ket qua tren tap test 20%", "",
         "> Luu y trung thuc: tap test da duoc danh gia 2 lan. Lan 1 (RF 30 cay, sau 10, leaf 1: Se 91.4%, Sp 90.4%) "
         "bi loai **chi vi kich thuoc** (~184 KB > 150 KB tren ESP32), khong vi ket qua test. Lan 2 la mo hinh nay, "
         "chon bang CV + ngan sach kich thuoc, khong dung so lieu test de chon.", "",
         "| Chi so | He thong (co cong chat luong) | Chi model |", "|---|---|---|",
         f"| **Do nhay AF (Se)** | **{se_t:.3f}** | {se_r:.3f} |",
         f"| **Do dac hieu AF (Sp)** | **{sp_t:.3f}** | {sp_r:.3f} |",
         f"| F1 Binh thuong | {f1c_sys[0]:.3f} | {f1c_raw[0]:.3f} |",
         f"| F1 AF | {f1c_sys[1]:.3f} | {f1c_raw[1]:.3f} |",
         f"| F1 Nhip khac | {f1c_sys[2]:.3f} | {f1c_raw[2]:.3f} |",
         f"| F1 Nhieu | {f1c_sys[3]:.3f} | {f1c_raw[3]:.3f} |",
         f"| **F1 trung binh kieu CinC 2017** (N, AF, Khac) | **{f1_sys:.3f}** | {f1_raw:.3f} |",
         f"| Ti le bi \"Do lai\" do cong chat luong | {gated:.1%} | - |", "",
         f"**Tieu chi Se/Sp AF >= 90%: {'DAT' if passed else 'CHUA DAT'}** "
         f"(Se {se_t:.1%}, Sp {sp_t:.1%}).", "",
         "![](confusion_matrix.png) ![](confusion_matrix_model_only.png)", "",
         "## Do quan trong dac trung", "", "| Dac trung | Do quan trong |", "|---|---|"]
    L += [f"| {fnames[i]} | {imp[i]:.3f} |" for i in order]
    L += ["", "![](feature_importance.png)", "", "## Kich thuoc va toc do", "",
          f"- File header: {size['header_kb']} KB; bien dich gcc -Os x86-64: {size['total'] / 1024:.1f} KB. "
          f"Tren ESP32 uoc tinh **{size['esp32_kb']:.0f} KB** ({size['nodes']} nut x {ESP32_BYTES_PER_NODE} B; "
          "so do that trong firmware.elf o Phase 4). Ngan sach 150 KB.",
          f"- Suy luan qua wrapper Python cua emlearn: {infer_us:.0f} µs/lan (gom chi phi Python, KHONG dai dien cho C). Thoi gian tren ESP32-S3 se do o Phase 4 (ngan sach < 100 ms).", "",
          "## Chon nguong", "", "![](threshold_sweep.png)", "",
          f"## Top cau hinh CV (ngan sach model {MODEL_BUDGET_KB} KB tren ESP32)", "",
          "| F1 CinC (mean ± sd) | Flash uoc tinh | Cau hinh |", "|---|---|---|"]
    L += [f"| {s:.4f} ± {sd:.4f} | {kb:.0f} KB{' (vuot)' if kb > MODEL_BUDGET_KB else ''} | `{p}` |"
          for s, sd, p, kb in results[:8]]
    with open(os.path.join(REPORTS, "model_report.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")
    with open(os.path.join(REPORTS, "metrics.json"), "w") as f:
        json.dump({"se_af": se_t, "sp_af": sp_t, "f1_cinc": f1_sys, "f1_per_class": list(map(float, f1c_sys)),
                   "threshold": thr, "best_params": best, "model_size": size, "infer_us_pc": infer_us,
                   "gated_frac": gated}, f, indent=2)
    print("Da ghi ml/reports/model_report.md")


if __name__ == "__main__":
    main()
