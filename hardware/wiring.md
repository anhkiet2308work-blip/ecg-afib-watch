# Sơ đồ nối dây & kết quả test phần cứng

| GPIO | Nối với | Ghi chú |
|---|---|---|
| 4 | AD8232 OUTPUT | ADC1 |
| 5 | Cầu phân áp 100k/100k từ B+ (sau công tắc) | V_bat = 2 × V_đo |
| 6 | AD8232 SDN | LOW = tắt |
| 7 | MAX30102 INT | active LOW, open-drain |
| 8 / 9 | I2C SDA / SCL | OLED 0x3C + MAX30102 0x57, pull-up ngoài 3.3V |
| 10 | 5V → 100k → GPIO10 → 100k → GND | HIGH = cắm USB (~2.5 V) |
| 11 | Nút → GND | INPUT_PULLUP |
| 12 / 13 | AD8232 LO+ / LO− | HIGH = điện cực hở |

Điện cực (đạo trình I): LA + RL = long đền inox mặt lưng (cổ tay trái), RA = núm vít cạnh 3 giờ (ngón tay phải).

## Kết quả test phần cứng (firmware `tools/hw_test`, 12/2026)

| Module | Kết quả | Số liệu |
|---|---|---|
| I2C | PASS | thấy 0x3C, 0x57; pull-up ngoài có |
| OLED | PASS (người dùng xác nhận) | |
| MAX30102 | PASS (người dùng xác nhận) | PART_ID 0x15, 25 sps, IR ~95000 có ngón / ~1100 không |
| AD8232 | PASS (người dùng chấp nhận) | chập điện cực: 1.70 V ±3 mV, LO=0; ngón tay: thấy đỉnh R ~88 bpm sau lọc notch 50 Hz |
| Pin | PASS | 3.98 V (khớp đồng hồ vạn năng 2.0 V tại GPIO5) |
| USB detect | PASS | HIGH, ~2.48 V |
| Nút | PASS (người dùng xác nhận) | 13 lần/10 s, chống dội 30 ms |
| Lấy mẫu 300 Hz | PASS | 300.03 Hz, 0 mẫu lỡ |

## Vấn đề còn mở
- **Khởi động khi vừa cấp điện / gạt công tắc pin:** chip đôi khi treo, reset thì chạy.
  Đề xuất hàn tụ 1–10 µF giữa EN và GND. *Chưa sửa.*
- `build_watch.py` (vỏ 3D) chưa được chép vào thư mục này.
