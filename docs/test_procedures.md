# Quy trình test T1–T10 (cần anh chạy trên phần cứng thật)

Ghi kết quả vào cột "Kết quả" (PASS/FAIL + số đo). Mọi test dùng firmware `env:supermini` trừ khi ghi khác.
Cửa sổ Serial: `pio device monitor` (115200). Chuẩn bị: pin đã sạc, đã gỡ LED nguồn (nếu được).

| # | Mục | Các bước | Kết quả mong đợi | Kết quả |
|---|---|---|---|---|
| T1 | Khởi động | Rút USB, gạt công tắc ON | OLED hiện màn chờ + % pin + "Bấm nút để đo" trong < 2 s. Sau 10 s tự tắt (ngủ sâu) | |
| T2 | Từ chối khi cắm sạc | Cắm USB, bấm nút | OLED "Rút sạc để đo", **không** đo. Serial: `{"type":"message","text":"Rút sạc để đo"}` | |
| T3 | Pin yếu | Cấp nguồn bàn (thay pin) 3.30 V vào B+, bấm nút | "Pin yếu / Hãy sạc pin", không đo. (Ở 3.50 V: đo bình thường) | |
| T4 | Điện cực hở | Rút USB, bấm nút, **không** chạm núm | Trong lúc chờ: "Đặt ngón tay lên núm". Hở > 4 s khi đang ghi → huỷ, báo "Đặt ngón tay lên núm" | |
| T5 | Đo ECG bình thường | Đeo đồng hồ tay trái (long đền chạm da), bấm nút, ngón trỏ phải chạm núm, ngồi yên 33 s | 3 s "On dinh" → 30 s sóng chạy + đếm ngược → kết quả "Bình thường" + nhịp tim lệch ≤ 5 bpm so với PPG/đồng hồ khác. Tự tắt sau 10 s | **PASS** 09/12 (anh đo, đã làm ẩm da): Bình thường 90 bpm, 45 nhịp, q=0, bão hoà 0%, chờ ngón tay 4 s. Da khô: bão hoà 100% → "Đo lại" (đúng) |
| T6 | Tín hiệu nhiễu | Như T5 nhưng cử động tay/cọ ngón trên núm liên tục | Kết quả **"Đo lại – Tín hiệu nhiễu"**, không hiện nhãn bệnh | |
| T7 | Replay 100 vector | Cắm USB. `ml/.venv/Scripts/python tools/replay.py` | "Nhãn trùng Python ≥ 99%", thời gian model < 100 ms (thực tế ~ vài trăm µs) | **PASS** 09/12 (Claude chạy trên board qua COM3): 100/100 nhãn trùng, model TB 0.70 ms, DSP TB 58 ms |
| T8 | BLE | Rút USB, bấm nút (màn hình sáng). `ml/.venv/Scripts/python tools/logger.py --ble --plot` | Kết nối được, thấy sóng ECG chạy trên máy tính, nhận kết quả; CSV trong `logs/` | |
| T9 | Theo dõi PPG nền | Để đồng hồ ngủ, đeo trên tay 10–20 phút. (Thử nhanh: đặt `MONITOR_PERIOD_S` = 60 rồi nạp) | Mỗi chu kỳ thức ~30 s (màn tắt). Nếu giả lập nhịp nhanh (vận động mạnh > 120 bpm) → màn hình "Nhịp bất thường – Hãy đo ECG" | |
| T10 | Dòng tiêu thụ | Theo `docs/power.md` mục "Quy trình đo dòng" | Ngủ sâu ≤ 100 µA (đã gỡ LED nguồn); đo ECG ~40–70 mA | |
| T11 | Giả lập | App → Đồng hồ → chip "Rung nhĩ (A04697)" (hoặc Serial `SIM 1`) | OLED "GIA LAP" + sóng chạy 30 s → "Nghi rung nhĩ – nên đi khám", dòng cuối "GIA LAP - du lieu mau". App hiện thẻ GIẢ LẬP. Lặp với 5 bản ghi: nhãn đúng như tên | |
| T12 | App Android | Cài `app-release.apk`, mở app, bấm nút đồng hồ cho sáng màn hình, "Tìm đồng hồ" | Kết nối được, thấy % pin + firmware 0.5.0; đo thật → sóng chạy trên điện thoại, kết quả lưu ở Lịch sử, xuất PDF có dấu tiếng Việt | |
| T13 | WiFi qua BLE | App → Cài đặt → nhập WiFi → Lưu | Điện thoại hỏi ghép đôi (chọn Ghép nối); đồng hồ báo "WiFi OK" | |
| T14 | WiFi qua điểm phát | Giữ nút 5 s ở màn hình chờ | OLED hiện tên WiFi + mật khẩu; điện thoại vào được, tự bật trang cài đặt (hoặc mở 192.168.4.1) | |
| T15 | OTA | Theo `docs/ota_release.md` (cần repo GitHub) | Tải xong, khởi động lại, firmware mới; nhật ký có "da xac nhan". Thử ký sai/manifest sửa tay → "Sai chữ ký", không cài | |
| T16 | Nhật ký | App → Cài đặt → Tải nhật ký → Chia sẻ | Thấy dòng BOOT, DO, PPG...; rút pin đột ngột rồi bật lại → nhật ký vẫn còn | |

## Ghi chú
- **Không phải thiết bị y tế.** Kết quả AF chỉ là "Nghi rung nhĩ – nên đi khám".
- T5 cần đạo trình I: tay trái (LA + RL ở mặt lưng) và ngón tay phải (RA ở núm). Nếu đỉnh R âm (tay đảo), firmware
  tự xử lý cực tính.
- Nếu T5 thường xuyên ra "Đo lại": xem `logs/` bằng `logger.py`, kiểm tra nhiễu 50 Hz (rút sạc laptop khi dùng
  logger qua dây), tiếp xúc long đền với da (làm ẩm nhẹ).
- Nếu bất kỳ test nào làm đồng hồ treo khi bật/tắt nguồn: xem `docs/flashing.md` mục 4 (tụ EN).
