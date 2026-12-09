# CLAUDE.md – Quy tắc dự án Đồng hồ ECG phát hiện rung nhĩ

Dự án nghiên cứu KHKT học sinh, **KHÔNG phải thiết bị y tế**. Giao diện chỉ được ghi
"Nghi rung nhĩ – nên đi khám", tuyệt đối không dùng chữ "chẩn đoán".

## Phần cứng (đã chốt – không tự đổi; muốn đổi phải hỏi)
- MCU: ESP32-S3 SuperMini, ESP32S3FH4R2 (flash 4MB QSPI, PSRAM 2MB QSPI), LED RGB GPIO48.
- Chân: ECG OUT=4, BAT=5 (×2), SDN=6, MAX INT=7, SDA=8, SCL=9, USB_DET=10, NÚT=11, LO+=12, LO−=13.
- Cấm dùng: GPIO0/3/45/46 (strapping), 19/20 (USB), ADC2. GPIO1/2 để trống.
- I2C (test phần cứng 100 kHz, firmware 400 kHz – `I2C_FREQ_HZ`): OLED SSD1306 0x3C, MAX30102 0x57 (PART_ID 0x15).

## Build – RẤT QUAN TRỌNG
- Flash **QIO, 4MB, PSRAM QSPI** (không bao giờ OPI/Octal), USB CDC On Boot.
- FQBN đã kiểm chứng: `esp32:esp32:esp32s3:FlashMode=qio,FlashSize=4M,PSRAM=enabled,CDCOnBoot=cdc,PartitionScheme=default`
- PlatformIO: xem `platformio.ini` (env `supermini`, `native`). Phiên bản platform/thư viện phải ghim.
- Cổng COM: tìm theo VID 303A, không đoán số COM.

## Bài học từ test phần cứng (PROMPT_1, 12/2026)
- **HWCDC:** gọi `Serial.setTxTimeoutMs(0)` trước `Serial.begin`, KHÔNG `while(!Serial)`.
  Firmware cũ có chờ Serial → cắm điện lại thì USB kẹt (Windows báo lỗi 31).
- **Không tự phát xung RTS/DTR** bằng pyserial để reset chip (làm USB kẹt). Muốn reset: dùng
  `esptool --before default-reset --after hard-reset chip-id` hoặc bấm RST.
- **Lỗi khởi động khi vừa cấp điện / gạt công tắc pin** (chip treo, reset thì chạy): cần hàn tụ
  1–10 µF giữa EN và GND. Chưa sửa thì nhớ điều này khi debug "board không chạy".
- **AD8232:** sau khi SDN=HIGH cần ~3 s để bộ lọc thông cao hồi phục (đã đo). LO± chỉ hợp lệ khi SDN=HIGH.
  Điện cực khô/ngón tay → nhiễu 50 Hz rất lớn, bão hoà ~30% thời gian; sau lọc vẫn thấy đỉnh R.
- **Pin:** khi cắm USB, mạch sạc on-board đẩy ~4.1 V ra B+ ⇒ đo pin lúc cắm USB không phản ánh pin thật.
- Timer 1 MHz, alarm 3333 → 300.03 Hz (sai 0.01%), ISR chỉ `vTaskNotifyGiveFromISR`, đọc ADC trong task: 0 mẫu lỡ.

## Quy tắc code
- Mọi hằng số (tần số, ngưỡng, thời gian, chân) ở **một** file `src/config.h`
  (riêng `lib/ecg_dsp` có `ecg_dsp_config.h` thuần C, không phụ thuộc Arduino).
- `lib/ecg_dsp`: C99 thuần, `float`, không malloc, không phụ thuộc Arduino. Python gọi đúng mã này qua ctypes.
- Không cấp phát động trong vòng lấy mẫu; ISR ngắn, không gọi hàm chậm trong ISR.
- Comment tiếng Việt ở các đoạn thuật toán chính.
- `lib/model/` sinh tự động từ `ml/train.py` – không sửa tay.
- Không commit dữ liệu thô (`ml/data/`), venv, `.pio/`.

## Cách làm việc
- Mỗi phase: kế hoạch ngắn → làm → build/test → tóm tắt bằng số liệu → commit. Không gộp phase.
- Không nói "đã test trên phần cứng" khi người dùng chưa chạy thật; ghi "cần anh kiểm tra" + bước + kết quả mong đợi.
- Hỏi trước khi: đổi chân GPIO, đổi linh kiện, thêm thư viện lớn, đổi tần số lấy mẫu, hạ tiêu chí đánh giá.
