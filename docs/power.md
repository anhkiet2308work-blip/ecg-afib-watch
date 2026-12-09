# Điện năng & thời lượng pin (Phase 6)

> Số liệu dưới đây là **ƯỚC TÍNH từ datasheet**, chưa đo trên mạch thật.
> Cột "Đo thật" để anh điền theo quy trình ở cuối trang (**cần anh kiểm tra**).

## Các trạng thái

| Trạng thái | Thành phần đang chạy | Dòng ước tính | Thời gian / ngày (giả định) | mAh / ngày | Đo thật |
|---|---|---|---|---|---|
| Ngủ sâu | ESP32-S3 deep sleep (RTC timer + ext0) ~8 µA, LDO tĩnh 1–60 µA (tuỳ IC trên SuperMini), cầu phân áp pin 4.0 V / 200 kΩ = **20 µA**, OLED sleep ~10 µA, MAX30102 shutdown 0.7 µA, AD8232 SDN 0.04 µA | **40–100 µA** (nếu đã gỡ LED nguồn) | ~23.7 h | 1.0–2.4 | |
| LED nguồn SuperMini (nếu chưa gỡ) | LED đỏ luôn sáng | **1–3 mA** | 24 h | 24–72 (!) | |
| Theo dõi PPG (thức mỗi 10 phút, 31 s) | CPU 80 MHz ~20 mA, MAX30102 2 LED 7 mA × độ rộng xung 411 µs × 100 Hz ≈ 0.6 mA + 0.6 mA lõi, không BLE, OLED tắt | **~22 mA** | 144 × 31 s = 74 phút | ~27 | |
| Đo ECG (33 s + 10 s kết quả) | CPU 240 MHz ~40 mA, BLE quảng bá ~3–8 mA, OLED ~10–15 mA, AD8232 0.17 mA | **~60 mA** | 5 lần × 45 s ≈ 4 phút | ~3.8 | |
| Màn hình chờ (10 s mỗi lần bấm) | CPU + OLED + BLE | ~55 mA | 10 lần × 10 s | ~1.5 | |
| **Tổng** | | | | **~34–36 mAh/ngày** | |

**Thời lượng ước tính với pin 300 mAh:** ~8 ngày (đã gỡ LED nguồn), chỉ ~3 ngày nếu còn LED nguồn.

### Nhận xét
- Theo dõi PPG mỗi 10 phút chiếm ~75% năng lượng. Có thể tăng chu kỳ (`MONITOR_PERIOD_S` trong `src/config.h`)
  hoặc rút ngắn thời gian đo PPG (`PPG_MEASURE_S`) nếu cần pin lâu hơn.
- Cầu phân áp đo pin 100k/100k nằm sau công tắc nên luôn tiêu 20 µA khi bật. Có thể tăng lên 1M/1M (2 µA)
  kèm tụ 100 nF ở GPIO5 (thay đổi phần cứng – cần anh quyết).
- **Gỡ LED nguồn trên SuperMini** là việc có lợi nhất.
- Phải **sửa lỗi khởi động (tụ 1–10 µF giữa EN và GND)** trước khi dùng pin, nếu không đồng hồ có thể treo khi gạt công tắc.

## Firmware đã làm gì để tiết kiệm
| Biện pháp | Ở đâu |
|---|---|
| AD8232 `SDN = LOW` khi không đo | `ecg_acq_init()`, `ecg_acq_stop()`, `power_deep_sleep()` |
| MAX30102 shutdown (`MODE = 0x80`) ngay khi khởi động và sau mỗi lần đo | `ppg_init()`, `ppg_measure()` |
| OLED `setPowerSave(1)` khi không dùng | `screen(false)` |
| Deep sleep, đánh thức bằng nút GPIO11 (ext0) + timer 10 phút | `power_deep_sleep()` |
| Thức dậy theo timer: CPU 80 MHz, **không** bật BLE, OLED tắt (chỉ bật nếu bất thường) | `setup()` |
| BLE chỉ bật khi màn hình sáng | `screen(true)` → `ble_init()` |
| Đang cắm USB: không ngủ sâu (giữ cổng Serial), chỉ tắt màn hình | `go_sleep()` |

## Quy trình đo dòng (cần anh kiểm tra)
1. Rút USB. Ngắt dây B+ sau công tắc, mắc **đồng hồ vạn năng (thang mA rồi µA)** nối tiếp giữa pin và B+.
2. Bật công tắc. Màn hình chờ sáng → ghi dòng "màn hình chờ".
3. Chờ 10 s cho đồng hồ ngủ sâu → chuyển thang µA → ghi dòng "ngủ sâu".
   (Lưu ý: khi chuyển thang µA, điện trở shunt lớn có thể làm sụt áp khiến board treo lúc thức dậy – dùng
   thang mA khi đo các trạng thái hoạt động.)
4. Bấm nút → đo ECG → ghi dòng trung bình lúc đo.
5. Để yên 10 phút → khi đồng hồ thức đo PPG (30 s), ghi dòng.
6. Điền cột "Đo thật", tính lại mAh/ngày.
