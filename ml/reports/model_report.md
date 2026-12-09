# Bao cao mo hinh phat hien rung nhi (Phase 2)

- Du lieu: PhysioNet/CinC 2017, chia theo ban ghi 80/20 (seed 42): train 6822, test 1706 ban ghi.
- Dac trung: 12 dac trung RR tinh bang `lib/ecg_dsp` (cung ma C voi firmware), cua so 30 s.
- Mo hinh chon qua 5-fold CV: `{'model': 'rf', 'n_estimators': 30, 'max_depth': 10, 'min_samples_leaf': 5}`, class_weight='balanced'.
- Xuat C: emlearn inline, soft voting (xac suat la 8 bit). Moi so lieu ben duoi tinh bang model C nay.
- Nguong AF = **0.20**. Nguong lon nhat-F1 trong cac nguong dat Se AF >= 90% tren OOF: Se 0.903, Sp 0.904, F1 CinC 0.680.
- He thong = nhu tren dong ho: tin hieu khong dat chat luong -> "Do lai" (tinh la lop Nhieu).

## Ket qua tren tap test 20%

> Luu y trung thuc: tap test da duoc danh gia 2 lan. Lan 1 (RF 30 cay, sau 10, leaf 1: Se 91.4%, Sp 90.4%) bi loai **chi vi kich thuoc** (~184 KB > 150 KB tren ESP32), khong vi ket qua test. Lan 2 la mo hinh nay, chon bang CV + ngan sach kich thuoc, khong dung so lieu test de chon.

| Chi so | He thong (co cong chat luong) | Chi model |
|---|---|---|
| **Do nhay AF (Se)** | **0.901** | 0.901 |
| **Do dac hieu AF (Sp)** | **0.916** | 0.914 |
| F1 Binh thuong | 0.844 | 0.844 |
| F1 AF | 0.652 | 0.649 |
| F1 Nhip khac | 0.571 | 0.570 |
| F1 Nhieu | 0.457 | 0.481 |
| **F1 trung binh kieu CinC 2017** (N, AF, Khac) | **0.689** | 0.688 |
| Ti le bi "Do lai" do cong chat luong | 2.5% | - |

**Tieu chi Se/Sp AF >= 90%: DAT** (Se 90.1%, Sp 91.6%).

![](confusion_matrix.png) ![](confusion_matrix_model_only.png)

## Do quan trong dac trung

| Dac trung | Do quan trong |
|---|---|
| sqi | 0.244 |
| drr_rel | 0.141 |
| pnn50 | 0.105 |
| cv | 0.082 |
| rmssd | 0.067 |
| sampen | 0.067 |
| mean_rr | 0.058 |
| mad | 0.057 |
| hr | 0.055 |
| sdnn | 0.045 |
| n_beats | 0.045 |
| shannon | 0.034 |

![](feature_importance.png)

## Kich thuoc va toc do

- File header: 1427.1 KB; bien dich gcc -Os x86-64: 181.9 KB. Tren ESP32 uoc tinh **126 KB** (13430 nut x 9.6 B). **Do that trong firmware.elf (xtensa-nm): 140167 B = 136.9 KB** (code 30 cay + bang la 9.1 KB). Ngan sach 150 KB.
- Suy luan qua wrapper Python cua emlearn: 190226 µs/lan (gom chi phi Python, KHONG dai dien cho C). Thoi gian tren ESP32-S3 se do o Phase 4 (ngan sach < 100 ms).

## Chon nguong

![](threshold_sweep.png)

## Top cau hinh CV (ngan sach model 140 KB tren ESP32)

| F1 CinC (mean ± sd) | Flash uoc tinh | Cau hinh |
|---|---|---|
| 0.7418 ± 0.0122 | 184 KB (vuot) | `{'model': 'rf', 'n_estimators': 30, 'max_depth': 10, 'min_samples_leaf': 1}` |
| 0.7383 ± 0.0109 | 126 KB | `{'model': 'rf', 'n_estimators': 30, 'max_depth': 10, 'min_samples_leaf': 5}` |
| 0.7348 ± 0.0112 | 124 KB | `{'model': 'rf', 'n_estimators': 20, 'max_depth': 10, 'min_samples_leaf': 1}` |
| 0.7338 ± 0.0098 | 86 KB | `{'model': 'rf', 'n_estimators': 20, 'max_depth': 10, 'min_samples_leaf': 5}` |
| 0.7316 ± 0.0147 | 72 KB | `{'model': 'rf', 'n_estimators': 30, 'max_depth': 8, 'min_samples_leaf': 5}` |
| 0.7293 ± 0.0107 | 44 KB | `{'model': 'rf', 'n_estimators': 10, 'max_depth': 10, 'min_samples_leaf': 5}` |
| 0.7273 ± 0.0137 | 93 KB | `{'model': 'rf', 'n_estimators': 30, 'max_depth': 8, 'min_samples_leaf': 1}` |
| 0.7261 ± 0.0082 | 63 KB | `{'model': 'rf', 'n_estimators': 10, 'max_depth': 10, 'min_samples_leaf': 1}` |
