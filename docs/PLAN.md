# Kế hoạch chi tiết – Đồng hồ ECG phát hiện rung nhĩ

> Phase 0 – bản đề xuất chờ duyệt. Các mục **[CẦN DUYỆT]** là chỗ cần anh quyết.

## Kiến trúc tổng thể

```
 AD8232 ──ADC 300 Hz──► [ecg_dsp (C thuần)] ──► đặc trưng ──► [model (emlearn C)] ──► nhãn + xác suất
                          lọc → Pan-Tompkins                                         │
                          → chất lượng → RR                                          ▼
                                                                          OLED / BLE / Serial
 Python (ml/) ──ctypes──► CÙNG mã ecg_dsp (.dll) ──► đặc trưng huấn luyện ──► train ──► export header
```

Một mã C duy nhất cho DSP + đặc trưng, biên dịch 2 lần: cho ESP32 (firmware) và cho PC (shared
library Python gọi qua ctypes + unit test `pio test -e native`). Nhờ vậy số liệu trùng tuyệt đối.

## Quyết định kỹ thuật chính

### 1. Lấy mẫu 300 Hz: timer phần cứng + task (không dùng ADC continuous/DMA)
- Timer 1 MHz, alarm 3333 tick → **300.03 Hz (sai 0.01%)**; ISR chỉ `vTaskNotifyGiveFromISR`, task ưu tiên
  cao trên core 1 đọc ADC (oneshot, `analogReadMilliVolts`) và đẩy vào ring buffer tĩnh.
- Đã kiểm chứng trên chính board này ở test phần cứng: 3000/3000 mẫu, **0 mẫu lỡ**.
- Mỗi tick đọc 4 lần liên tiếp rồi lấy trung bình (oversampling) để giảm nhiễu ADC (~4×25 µs).
- Lý do không dùng ADC continuous: tần số DMA trên S3 suy ra từ chia clock nên cũng không ra đúng 300 Hz,
  cần thêm decimation/bộ lọc chống chồng phổ, code phức tạp hơn, khó debug cho học sinh. Timer+task đơn giản,
  tất định, đạt yêu cầu < 1%.
- 80 MHz/300 không chia hết nên không có cấu hình timer cho đúng tuyệt đối 300.000 Hz; nếu cần có thể
  xen kẽ alarm 3333/3334 (bộ tích luỹ phân số) → sai < 0.001%. Đề xuất: giữ 300.03 Hz.

### 2. Chuỗi DSP (`lib/ecg_dsp`, C99, float, không malloc)
| Khối | Chi tiết |
|---|---|
| Lọc | Butterworth thông dải 0.5–40 Hz, biquad IIR dạng SOS (hệ số do `tools/make_filters.py` sinh) |
| **Notch 50 Hz** **[CẦN DUYỆT]** | Thêm 1 biquad notch 50 Hz (Q≈30). Lý do: test phần cứng cho thấy điện cực khô bị nhiễu 50 Hz lấn át; lọc thông thấp 40 Hz bậc 2 chỉ giảm ~3 dB ở 50 Hz. Dữ liệu CinC (AliveCor) không có nhiễu này nên notch vô hại cho huấn luyện. |
| Pan–Tompkins | đạo hàm 5 điểm → bình phương → cửa sổ trượt 150 ms → ngưỡng thích nghi (SPKI/NPKI), searchback khi RR > 166% RR trung bình, chu kỳ trơ 200 ms, tinh chỉnh vị trí R trên tín hiệu đã lọc (±50 ms). Tự xử lý cực tính (đỉnh R âm) |
| Chất lượng | LO± (tỉ lệ mẫu hở), tỉ lệ mẫu bão hoà, số đỉnh R ngoài [ 15, 110 ]/30 s (30–220 bpm), tỉ lệ RR ngoài [0.27, 2.0] s, độ tương quan mẫu QRS trung bình (template matching) → SQI 0–1 |
| Lọc nhân quả | Firmware lọc theo thời gian thực (nhân quả). Python dùng đúng hàm C này → cùng độ trễ, cùng kết quả |

### 3. Đặc trưng (12, trên cửa sổ 30 s)
| # | Đặc trưng | Ghi chú |
|---|---|---|
| 1 | HR trung bình (bpm) | 60 / mean RR |
| 2 | mean RR (s) | |
| 3 | SDNN (s) | |
| 4 | RMSSD (s) | |
| 5 | pNN50 | tỉ lệ \|ΔRR\| > 50 ms |
| 6 | CV = SDNN / meanRR | |
| 7 | Shannon entropy RR | histogram 16 bin, dải cố định [0.2, 2.0] s (cố định để C và Python giống hệt) |
| 8 | Sample entropy RR | m = 2, r = 0.2·SD |
| 9 | MAD của RR (s) | median absolute deviation |
| 10 | Tỉ lệ \|ΔRR\| > 0.15·meanRR | bổ sung, nhạy với AF ở nhịp nhanh (khác pNN50) |
| 11 | Số đỉnh R | |
| 12 | SQI | chỉ số chất lượng 0–1 |

(Yêu cầu có "tỉ lệ \|ΔRR\| > 50 ms" và pNN50 – hai cái này là một, nên mình thay bằng #10.)
Tuỳ chọn thêm nếu F1 chưa đạt: COSEn (coefficient of sample entropy, chuyên cho AF), tỉ lệ RR ngắn-dài.

### 4. Dữ liệu & mô hình (`ml/`)
- CinC 2017: 8.528 bản ghi 9–61 s, 300 Hz. Tải bằng `wfdb` có cache ở `ml/data/` (git-ignore).
- Mỗi bản ghi → **cửa sổ 30 s ở giữa** (bản ghi < 30 s dùng toàn bộ). Huấn luyện có thể thêm các cửa sổ
  trượt (augmentation) cho tập train; tập test luôn 1 cửa sổ/bản ghi.
- Chia 80/20 stratified, seed cố định; 5-fold CV trên 80% để chọn siêu tham số; 20% chỉ chạy 1 lần cuối.
- ExtraTrees/RandomForest ≤ 30 cây, max_depth ≤ 10, `class_weight='balanced'` → `emlearn` → `lib/model/model.h`.
  Ước tính: 30 cây × ~300 nút × ~8 byte ≈ 72 KB < 150 KB; suy luận ~1 ms.
- Ngưỡng xác suất AF chọn trên dự đoán out-of-fold để **Se AF ≥ 90%**, báo cả Sp tương ứng.
- **Kỳ vọng trung thực:** chỉ dùng đặc trưng RR, AF thường tách tốt (F1 AF ~0.75–0.85), lớp "Khác" khó
  (F1 ~0.5–0.6) ⇒ F1 trung bình kiểu CinC có thể ~0.65–0.75. Se AF ≥ 90% đạt được bằng hạ ngưỡng, đổi lại
  Sp giảm. Mình sẽ báo đúng số, không hạ tiêu chí khi chưa hỏi anh.
- Báo cáo: confusion matrix PNG, Se/Sp AF, F1 từng lớp + F1 CinC, độ quan trọng đặc trưng, kích thước model.
- Xuất 100 test vector (tín hiệu int16 + nhãn + đặc trưng kỳ vọng) vào `test/vectors/`.

### 5. Kiểm chứng tìm đỉnh R (tiêu chí Phase 1: khớp ≥ 99%)
CinC 2017 **không có chú thích từng nhịp**, nên "khớp" là so với một bộ dò tham chiếu (`neurokit2`,
`wfdb.processing.xqrs`) – đo Se & PPV với dung sai ±50 ms trên 20 bản ghi nhịp bình thường + AF.
**[CẦN DUYỆT]** Đề xuất thêm kiểm tra trên **MIT-BIH Arrhythmia** (có chú thích nhịp do bác sĩ, resample
360→300 Hz) để có "đáp án thật", vì so hai thuật toán với nhau không chứng minh cái nào đúng.

### 6. Firmware (`src/`)
- **State machine:** `SLEEP` → (nút) `IDLE_SCREEN` → (nút) `CHECK` (USB? pin? ) → `SETTLE` (3 s, AD8232 hồi
  phục, hiện "Giữ ngón tay trên núm") → `RECORD` (30 s, sóng chạy + đếm ngược) → `ANALYZE` → `RESULT` (10 s)
  → `SLEEP`. Nhánh: `REFUSE_USB` ("Rút sạc để đo"), `LOW_BAT` (< 3.4 V), `LEAD_OFF` ("Đặt ngón tay lên núm"),
  `RETRY` ("Đo lại"), `PPG_MONITOR` (thức bởi timer), `REPLAY`.
- **[CẦN DUYỆT] Thời gian đo:** 3 s ổn định + 30 s ghi = **33 s** người dùng phải giữ tay. Nếu muốn đúng 30 s
  tổng thì chỉ còn 27 s dữ liệu (khác dataset huấn luyện). Đề xuất 33 s.
- Bộ nhớ: 30 s × 300 = 9.000 mẫu float = 36 KB (SRAM tĩnh), không malloc.
- OLED: **U8g2** (ghim bản). PPG: **driver tự viết ~150 dòng** (đã chạy ở test phần cứng) thay vì SparkFun
  MAX3010x – bớt phụ thuộc **[CẦN DUYỆT]**. BLE: **NimBLE-Arduino** (ghim 2.x).
- Giờ trên màn chờ: board không có RTC/Wi-Fi ⇒ đồng bộ giờ qua lệnh BLE; chưa đồng bộ thì chỉ hiện biểu tượng.
- An toàn (có unit test logic + test trên máy): USB HIGH → từ chối; V_bat < 3.4 V → từ chối;
  SQI thấp/LO → chỉ "Đo lại", không xuất nhãn.
- Đo pin chỉ có nghĩa khi **không** cắm USB (bài học test phần cứng).
- HWCDC: `setTxTimeoutMs(0)`, không chờ Serial (bài học test phần cứng).

### 7. PPG theo dõi & tiết kiệm pin (Phase 6)
- Deep sleep: ext0 wake GPIO11 (LOW) + timer 10 phút. MAX30102 shutdown, SDN LOW, OLED off.
- Thức → MAX30102 30 s @ 100 sps (avg 4 → 25 sps), tìm đỉnh PPG, nhịp > 120 bpm hoặc CV RR-PPG > ngưỡng ⇒
  bật OLED nhắc đo ECG.
- Bảng dòng: ước tính theo datasheet + hướng dẫn anh đo bằng đồng hồ (nối tiếp ở dây B+).
- Ghi chú: gỡ LED nguồn SuperMini; **sửa lỗi khởi động bằng tụ EN** trước khi dùng deep sleep bằng pin.

### 8. Replay & công cụ
- Giao thức serial (nhị phân có khung + CRC): `REPLAY n` → n mẫu int16 → firmware bỏ ADC, chạy cùng
  pipeline → trả 1 dòng JSON (nhãn, xác suất, HR, 12 đặc trưng, thời gian suy luận µs).
- `tools/replay.py` chạy 100 vector, so với Python, in tỉ lệ trùng (tiêu chí ≥ 99%).
- `tools/logger.py`: serial hoặc BLE (`bleak`) → CSV + đồ thị trực tiếp.
- `tools/make_filters.py`: scipy → `lib/ecg_dsp/src/filter_coeffs.h`.

## Môi trường cần cài **[CẦN DUYỆT]**
| Thứ | Lý do | Đề xuất |
|---|---|---|
| **Trình biên dịch C cho PC** | máy chưa có gcc/clang/MSVC; cần cho `pio test -e native` và `.dll` cho ctypes | **WinLibs GCC (MinGW-w64)** qua `winget install BrechtSanders.WinLibs.POSIX.UCRT` (~250 MB) |
| Python venv `ml/.venv` | scikit-learn, wfdb, neurokit2, emlearn, bleak (chưa có) | ghim phiên bản trong `ml/requirements.txt` |
| Dữ liệu CinC 2017 | ~ vài trăm MB | tải 1 lần vào `ml/data/` |
| pioarduino 53.03.13 | Arduino-ESP32 3.1.3, đã có sẵn trong máy | ghim URL trong `platformio.ini` |

## Lịch trình các phase
| Phase | Việc | Tiêu chí xong |
|---|---|---|
| 0 | Khung repo, CLAUDE.md, platformio.ini, kế hoạch này | **anh duyệt** |
| 1 | `lib/ecg_dsp` + make_filters + unit test native + so khớp R-peak | test pass; R-peak Se/PPV ≥ 99% trên 20 bản ghi |
| 2 | tải data, trích đặc trưng qua ctypes, train/CV/test, export emlearn, báo cáo, 100 vector | báo cáo đủ, nêu đạt/chưa đạt Se/Sp AF ≥ 90% |
| 3 | driver ADC/AD8232/MAX30102/OLED/nút/pin/USB + state machine + replay | build sạch, replay chạy (*cần anh kiểm tra trên board*) |
| 4 | suy luận trên thiết bị + replay.py | 100 vector trùng ≥ 99%, thời gian suy luận |
| 5 | BLE + logger.py | nhận sóng ECG + kết quả trên máy tính (*cần anh kiểm tra*) |
| 6 | deep sleep, PPG 10 phút, bảng dòng | bảng ước tính/đo trong docs/ |
| 7 | docs: hướng dẫn nạp, test T1–T10 | anh làm theo được không cần hỏi |

Mỗi phase: commit riêng, tóm tắt bằng số liệu, dừng báo cáo.
