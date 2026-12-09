# Đồng hồ ECG phát hiện rung nhĩ (dự án KHKT)

> **KHÔNG phải thiết bị y tế.** Dự án nghiên cứu khoa học kỹ thuật của học sinh. Kết quả chỉ để tham khảo;
> khi đồng hồ báo "Nghi rung nhĩ – nên đi khám", người dùng cần gặp bác sĩ.

Đồng hồ đeo tay đo ECG 1 đạo trình (30 giây) và chạy mô hình AI **ngay trên chip ESP32-S3** để nhận biết nghi ngờ
rung nhĩ (AF). Có theo dõi nhịp tim PPG nền, app Android, cập nhật firmware qua WiFi có chữ ký số.

## Phần cứng
ESP32-S3 SuperMini · AD8232 (ECG) · MAX30102 (PPG) · OLED SSD1306 0.96" · pin LiPo. Chi tiết chân: `hardware/wiring.md`.

## Cấu trúc
| Thư mục | Nội dung |
|---|---|
| `src/` | Firmware (PlatformIO, Arduino-ESP32 3.x): lấy mẫu 300 Hz, giao diện, BLE, WiFi/OTA, nhật ký |
| `lib/ecg_dsp/` | Xử lý tín hiệu C99 thuần (lọc, Pan–Tompkins, 12 đặc trưng RR) – dùng chung firmware và Python |
| `lib/model/` | Random Forest xuất sang C (emlearn), sinh tự động bởi `ml/train.py` |
| `ml/` | Tải dữ liệu, trích đặc trưng, huấn luyện, báo cáo (`ml/reports/model_report.md`) |
| `app/` | App Android (Flutter) |
| `tools/` | Replay so khớp firmware–Python, logger, ký bản phát hành OTA, sinh dữ liệu giả lập |
| `docs/` | Kế hoạch, nạp firmware, quy trình test T1–T16, OTA, nhật ký, điện năng |

## Kết quả (tập test 20 % PhysioNet/CinC 2017)
Độ nhạy AF 90.1 %, độ đặc hiệu AF 91.6 %, F1 kiểu CinC 0.689. Model 137 KB flash, suy luận ~0.7 ms trên ESP32-S3.
Chi tiết và giới hạn: `ml/reports/model_report.md`.

## Build nhanh
```bash
pio run -e supermini -t upload         # firmware (xem docs/flashing.md)
pio test -e native                     # unit test DSP + logic
cd app && flutter build apk --release  # app Android
```

## Dữ liệu và giấy phép bên thứ ba
- Huấn luyện/giả lập dùng **PhysioNet/Computing in Cardiology Challenge 2017** (ODC-By 1.0):
  Clifford G. et al., "AF Classification from a Short Single Lead ECG Recording: the PhysioNet/Computing in
  Cardiology Challenge 2017", CinC 2017. `test/vectors/` và `src/sim_signals.cpp` chứa đoạn trích từ bộ dữ liệu này.
- Kiểm định R-peak: MIT-BIH Arrhythmia Database (PhysioNet).
- Font Be Vietnam Pro (SIL OFL 1.1, `app/assets/fonts/OFL.txt`).
