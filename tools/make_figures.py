"""make_figures.py - Ve hinh cho thuyet trinh: ECG binh thuong vs rung nhi + cac buoc trich xuat dac trung.
Du lieu: PhysioNet/CinC 2017 (A07916 binh thuong, A04697 rung nhi), chay qua dung ma C lib/ecg_dsp.
Chay: ml\.venv\Scripts\python tools\make_figures.py   -> docs/figures/*.png
"""
import sys, os, numpy as np, warnings; warnings.filterwarnings("ignore")
sys.path.insert(0, "ml"); import ecg_dsp_py as dsp, wfdb
import matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch
OUT = "docs/figures"; FS = 300
BLUE, ORANGE, INK, INK2, GRID = "#257de0", "#f47230", "#191919", "#666666", "#e6e6e6"
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 13, "axes.edgecolor": "#bbbbbb",
                     "axes.labelcolor": INK2, "xtick.color": INK2, "ytick.color": INK2,
                     "axes.spines.top": False, "axes.spines.right": False, "figure.facecolor": "white"})
REC = {"N": ("A07916", "Nhịp xoang bình thường", BLUE), "A": ("A04697", "Rung nhĩ (AF)", ORANGE)}
D = {}
for k, (rec, name, col) in REC.items():
    raw = wfdb.rdrecord("ml/data/cinc2017/training2017/" + rec, physical=False).d_signal[:, 0].astype(np.float32)[:9000]
    a = dsp.analyze(raw)
    r = a["r_idx"]; rr = np.diff(r) / FS
    D[k] = dict(rec=rec, name=name, col=col, filt=a["filt"] / 1000.0, r=r, rr=rr,
                f=dict(zip(dsp.FEATURE_NAMES, a["features"])), q=a["quality"])
    print(k, rec, "q", a["quality"], "beats", len(r), {n: round(float(v), 3) for n, v in D[k]["f"].items()})

def strip(ax, d, t0=5, dur=8, show_rr=True):
    s0, s1 = int(t0 * FS), int((t0 + dur) * FS)
    t = np.arange(s0, s1) / FS - t0; y = d["filt"][s0:s1]
    ax.plot(t, y, color=INK, lw=1.1)
    rs = d["r"][(d["r"] >= s0) & (d["r"] < s1)]
    ax.plot(rs / FS - t0, d["filt"][rs], "o", ms=8, color=d["col"], mec="white", mew=1.5, zorder=3)
    lo, hi = np.percentile(y, 0.5), np.percentile(y, 99.8); span = hi - lo
    if show_rr:
        for a_, b_ in zip(rs[:-1], rs[1:]):
            yy = hi + 0.12 * span
            ax.annotate("", xy=(b_ / FS - t0, yy), xytext=(a_ / FS - t0, yy),
                        arrowprops=dict(arrowstyle="<->", color=d["col"], lw=1.4))
            ax.text((a_ + b_) / 2 / FS - t0, yy + 0.05 * span, f"{(b_ - a_) / FS:.2f}", ha="center",
                    fontsize=10, color=INK)
    ax.set_ylim(lo - 0.08 * span, hi + 0.32 * span); ax.set_xlim(0, dur)
    ax.set_xlabel("Thời gian (s)"); ax.set_yticks([])
    ax.spines["left"].set_visible(False); ax.grid(axis="x", color=GRID, lw=0.8)

# ---------- Hình 1: ECG so sánh ----------
fig, axs = plt.subplots(1, 2, figsize=(16, 4.6))
for ax, k in zip(axs, "NA"):
    d = D[k]; strip(ax, d)
    ax.set_title(f"{d['name']}", loc="left", fontsize=17, color=d["col"], fontweight="bold")
axs[0].text(0, -0.30, "Khoảng R–R gần như bằng nhau → nhịp ĐỀU", transform=axs[0].transAxes, fontsize=13, color=INK)
axs[1].text(0, -0.30, "Khoảng R–R thay đổi lộn xộn → nhịp KHÔNG ĐỀU", transform=axs[1].transAxes, fontsize=13, color=INK)
fig.text(0.01, 0.005, "Chấm tròn = đỉnh R do thuật toán tìm (Pan–Tompkins). Số trên mũi tên = khoảng R–R (giây). "
         "Dữ liệu thật: PhysioNet/CinC 2017, bản ghi A07916 và A04697, 8 s.", fontsize=10.5, color=INK2)
fig.tight_layout(rect=(0, 0.05, 1, 1)); fig.savefig(f"{OUT}/hinh1_ecg_binh_thuong_vs_rung_nhi.png", dpi=170); plt.close(fig)

# ---------- Hình 2: các bước trích xuất (3 hàng x 2 cột) ----------
fig, axs = plt.subplots(3, 2, figsize=(16, 13), gridspec_kw=dict(height_ratios=[1.1, 1, 1.25]))
rmax = max(D["N"]["rr"].max(), D["A"]["rr"].max()) * 1.08
rmin = min(D["N"]["rr"].min(), D["A"]["rr"].min()) * 0.9
for j, k in enumerate("NA"):
    d = D[k]
    strip(axs[0, j], d, t0=5, dur=6)
    ax = axs[1, j]; rr = d["rr"]
    ax.plot(np.arange(1, len(rr) + 1), rr, "-", color=d["col"], lw=2)
    ax.plot(np.arange(1, len(rr) + 1), rr, "o", color=d["col"], ms=8, mec="white", mew=1.5)
    ax.axhline(rr.mean(), color=INK2, lw=1, ls="--"); ax.text(len(rr) + 0.5, rr.mean(), " TB", va="center", color=INK2, fontsize=11)
    ax.set_ylim(rmin, rmax); ax.set_xlabel("Nhịp thứ n"); ax.set_ylabel("Khoảng R–R (s)"); ax.grid(axis="y", color=GRID)
    ax = axs[2, j]
    ax.plot([rmin, rmax], [rmin, rmax], color=GRID, lw=1.2, zorder=0)
    ax.plot(rr[:-1], rr[1:], "o", color=d["col"], ms=9, mec="white", mew=1.5, alpha=0.9)
    ax.set_xlim(rmin, rmax); ax.set_ylim(rmin, rmax)
    ax.set_xlabel("R–R thứ n (s)"); ax.set_ylabel("R–R thứ n+1 (s)"); ax.grid(color=GRID)
for i, (lab, txt) in enumerate([("Bước 1", "Tìm đỉnh R trên ECG đã lọc"),
                                 ("Bước 2", "Chuỗi khoảng R–R: đường thẳng (đều) hay răng cưa (không đều)?"),
                                 ("Bước 3", "Biểu đồ Poincaré: R–R sau so với R–R trước — cụm gọn hay tản ra")]):
    axs[i, 0].text(-0.06, 1.10, f"{lab}: {txt}", transform=axs[i, 0].transAxes, fontsize=14.5,
                   fontweight="bold", color=INK, ha="left")
fig.tight_layout(h_pad=4.5, w_pad=4); fig.subplots_adjust(top=0.90)
for j, k in enumerate("NA"):
    bb = axs[0, j].get_position()
    fig.text((bb.x0 + bb.x1) / 2, 0.965, D[k]["name"], ha="center", fontsize=20, fontweight="bold", color=D[k]["col"])
fig.savefig(f"{OUT}/hinh2_cac_buoc_trich_xuat_dac_trung.png", dpi=160); plt.close(fig)

# ---------- Hình 3: bảng 12 đặc trưng ----------
VI = [("hr", "Nhịp tim", "nhịp/phút", "{:.0f}"), ("mean_rr", "R–R trung bình", "giây", "{:.3f}"),
      ("sdnn", "SDNN – độ lệch chuẩn R–R", "giây", "{:.3f}"), ("rmssd", "RMSSD – chênh lệch R–R liên tiếp", "giây", "{:.3f}"),
      ("pnn50", "pNN50 – % cặp R–R lệch > 50 ms", "tỉ lệ", "{:.0%}"), ("cv", "CV – hệ số biến thiên R–R", "tỉ lệ", "{:.3f}"),
      ("shannon", "Entropy Shannon – độ hỗn loạn", "bit", "{:.2f}"), ("sampen", "Sample entropy – độ khó đoán", "", "{:.2f}"),
      ("mad", "MAD – độ lệch trung vị R–R", "giây", "{:.3f}"), ("drr_rel", "% cặp R–R lệch > 15%", "tỉ lệ", "{:.0%}"),
      ("n_beats", "Số nhịp trong 30 s", "nhịp", "{:.0f}"), ("sqi", "SQI – chất lượng tín hiệu", "0–1", "{:.2f}")]
IMP = dict(sqi=0.244, drr_rel=0.141, pnn50=0.105, cv=0.082, rmssd=0.067, sampen=0.067, mean_rr=0.058, mad=0.057,
           hr=0.055, sdnn=0.045, n_beats=0.045, shannon=0.034)
fig, ax = plt.subplots(figsize=(16, 9)); ax.axis("off")
cols = [0.0, 0.47, 0.64, 0.81]
ax.text(cols[0], 0.97, "Đặc trưng (máy tính từ chuỗi R–R)", fontsize=15, fontweight="bold", color=INK, transform=ax.transAxes)
ax.text(cols[1], 0.97, "Bình thường", fontsize=15, fontweight="bold", color=BLUE, transform=ax.transAxes)
ax.text(cols[2], 0.97, "Rung nhĩ", fontsize=15, fontweight="bold", color=ORANGE, transform=ax.transAxes)
ax.text(cols[3], 0.97, "Mức quan trọng\ntrong mô hình", fontsize=13, fontweight="bold", color=INK, transform=ax.transAxes, va="center")
for i, (key, name, unit, fmt) in enumerate(VI):
    y = 0.89 - i * 0.073
    if i % 2 == 0: ax.add_patch(plt.Rectangle((-0.01, y - 0.03), 1.02, 0.07, transform=ax.transAxes, color="#f5f5f5", zorder=0))
    ax.text(cols[0], y, name + (f"  ({unit})" if unit else ""), fontsize=13.5, color=INK, transform=ax.transAxes, va="center")
    for c, k in ((cols[1], "N"), (cols[2], "A")):
        ax.text(c, y, fmt.format(D[k]["f"][key]), fontsize=14, color=INK, transform=ax.transAxes, va="center")
    w = IMP[key] / 0.244 * 0.16
    ax.add_patch(FancyBboxPatch((cols[3], y - 0.017), w, 0.034, boxstyle="round,pad=0,rounding_size=0.006",
                                transform=ax.transAxes, color="#8a8a8a"))
    ax.text(cols[3] + w + 0.008, y, f"{IMP[key]:.0%}", fontsize=11.5, color=INK2, transform=ax.transAxes, va="center")
ax.text(0, 0.0, "12 đặc trưng tính trên 30 s ECG bằng đúng mã C chạy trong đồng hồ (lib/ecg_dsp). Mức quan trọng: Random Forest 30 cây, "
        "huấn luyện trên PhysioNet/CinC 2017.", fontsize=10.5, color=INK2, transform=ax.transAxes)
fig.tight_layout(); fig.savefig(f"{OUT}/hinh3_bang_12_dac_trung.png", dpi=160); plt.close(fig)

# ---------- Hình 4: sơ đồ quy trình ----------
fig, ax = plt.subplots(figsize=(16, 4.2)); ax.axis("off"); ax.set_xlim(0, 16); ax.set_ylim(0, 4.2)
steps = [("ECG 30 s", "300 mẫu/giây\nAD8232"), ("Lọc nhiễu", "0.5–40 Hz\nbỏ trôi nền, 50 Hz"),
         ("Tìm đỉnh R", "Pan–Tompkins"), ("Khoảng R–R", "chuỗi ~30–60\nkhoảng"),
         ("12 đặc trưng", "HR, CV, RMSSD,\npNN50, entropy…"), ("Random Forest", "30 cây quyết định\nbỏ phiếu"),
         ("Kết quả", "P(AF) ≥ 0.20 →\n\"Nghi rung nhĩ –\nnên đi khám\"")]
w, gap = 1.95, 0.27
for i, (h, s) in enumerate(steps):
    x = 0.1 + i * (w + gap); hl = i in (4, 5)
    ax.add_patch(FancyBboxPatch((x, 0.9), w, 2.5, boxstyle="round,pad=0.02,rounding_size=0.15",
                                fc="#eaf2fc" if hl else "#f5f5f5", ec=BLUE if hl else "#cccccc", lw=2 if hl else 1))
    ax.text(x + w / 2, 2.85, h, ha="center", va="center", fontsize=14, fontweight="bold", color=INK)
    ax.text(x + w / 2, 1.75, s, ha="center", va="center", fontsize=11, color=INK2)
    if i < len(steps) - 1:
        ax.annotate("", xy=(x + w + gap - 0.02, 2.15), xytext=(x + w + 0.02, 2.15), arrowprops=dict(arrowstyle="-|>", color=INK2, lw=1.5))
ax.text(0.1 + 4 * (w + gap), 0.45, "Trích xuất đặc trưng  →  Mô hình AI", fontsize=12, color=BLUE, fontweight="bold")
fig.tight_layout(); fig.savefig(f"{OUT}/hinh4_quy_trinh_ai.png", dpi=160); plt.close(fig)
print("xong")
