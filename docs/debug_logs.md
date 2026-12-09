# Xem nhật ký đồng hồ từ xa để sửa lỗi

Đồng hồ ghi nhật ký vào flash (LittleFS, tối đa ~80 KB, tự xoay vòng). Mất điện không mất nhật ký đã xả.

## Nhật ký có gì
| Dòng | Ý nghĩa |
|---|---|
| `BOOT fw=0.5.0 reset=...` | Mỗi lần khởi động (trừ thức định kỳ). `reset=CRASH (...)` / `SUT AP (brownout)` = có sự cố |
| `COREDUMP task=... pc=0x... bt: 0x... 0x...` | Chip vừa crash: task, địa chỉ lệnh và chuỗi gọi hàm |
| `THUC usb=... vbat=...` | Thức bằng nút: có USB không, điện áp pin |
| `DO bat dau` / `DO ket qua nhan=... pAF=... q=0x.. lo=.. sat=.. fs=.. miss=..` | Một lần đo ECG + chất lượng tín hiệu |
| `DO tu choi: USB (usb_det=1 ...)` | Từ chối đo vì phát hiện sạc (lỗi "rút sạc rồi vẫn báo" sẽ hiện ở đây) |
| `SIM ...` | Giả lập |
| `PPG ok=.. hr=.. cv=.. canhbao=..` | Đo PPG nền |
| `NET wifi_fail ...` / `OTA ket qua=-4 (Sai chu ky)` | Lỗi WiFi / cập nhật |
| `[sys] E (...) ...` | Lỗi từ ESP-IDF/Arduino |
| Giờ dạng `12-09 14:03:11` | Đã đồng bộ giờ (app tự đặt khi kết nối); dạng `+12.345s` = chưa có giờ |

## Cách lấy nhật ký
1. **App Android** (từ xa, người dùng tự làm): Cài đặt → Nhật ký sửa lỗi → **Tải nhật ký** → **Chia sẻ**
   (Zalo, Gmail, Drive...). File có ghi kèm phiên bản firmware.
2. **WiFi**: giữ nút 5 s → nối điện thoại/laptop vào WiFi `ECG-Watch-XXXX` → mở `http://192.168.4.1/log`.
3. **USB**: `pio device monitor`, gõ `LOG` (kết thúc bằng `#END LOG <byte>`). `LOGCLR` để xoá.

## Giải mã core dump
Cần đúng file `firmware.elf` của phiên bản trong nhật ký (`.pio/build/supermini/firmware.elf` – giữ lại ELF của
mỗi bản phát hành, ví dụ đính kèm vào GitHub Release):
```bash
~/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-addr2line -pfiaC \
  -e .pio/build/supermini/firmware.elf 0x42001234 0x42005678 ...
```
