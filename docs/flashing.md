# Hướng dẫn nạp firmware

## 1. Cài một lần
| Công cụ | Cách cài | Kiểm tra |
|---|---|---|
| PlatformIO Core | đã có (`pio --version` ≥ 6.1) | `pio --version` |
| gcc cho PC (unit test + Python) | `winget install BrechtSanders.WinLibs.POSIX.UCRT` | mở terminal MỚI: `gcc --version` |
| Python venv | `python -m venv ml/.venv` rồi `ml/.venv/Scripts/python -m pip install -r ml/requirements.txt` | `ml/.venv/Scripts/python -c "import sklearn, emlearn"` |

## 2. Nạp firmware
```powershell
cd ecg-afib-watch
pio run -e supermini -t upload          # bản chính thức
```
- Cấu hình flash đã ghim trong `platformio.ini`: **QIO, 4MB, PSRAM QSPI**. Không đổi sang OPI/Octal.
- PlatformIO tự tìm cổng. Nếu có nhiều cổng: thêm `--upload-port COMx` (tìm COM theo VID **303A**:
  `Get-CimInstance Win32_PnPEntity | ? PNPDeviceID -match 'VID_303A'`).
- Bản thử trên bàn cho phép đo khi cắm USB (để `logger.py --serial`): `pio run -e supermini_dev -t upload`.
  **Laptop phải chạy pin (rút sạc laptop).** Không đưa bản dev cho người dùng.

## 3. Kiểm tra sau khi nạp
```powershell
pio device monitor        # thấy dòng {"type":"boot","fw":"0.4.0",...,"oled":1,"ppg":1}
```
Gõ `INFO` rồi Enter → thấy JSON có `af_threshold`. Màn hình OLED hiện màn chờ + "Bấm nút để đo".

## 4. Khi board không lên / mất cổng COM (đã gặp khi test phần cứng)
| Triệu chứng | Cách xử lý |
|---|---|
| Cắm USB, đèn RGB không nháy, Windows báo lỗi 31 khi mở cổng | Bấm **RST** một lần. Nếu vẫn vậy: giữ **BOOT**, cắm USB, thả BOOT rồi nạp lại |
| Gạt công tắc pin lúc đang cắm USB → treo | Như trên. Nguyên nhân phần cứng: hàn **tụ 1–10 µF giữa EN và GND** |
| `invalid header: 0xffffffff`, reset liên tục | Nạp sai cấu hình flash. Giữ BOOT + cắm USB, nạp lại bằng `pio run -e supermini -t upload` |
| Monitor không ra chữ | Firmware không chờ Serial (cố ý). Gõ `INFO` để hỏi |

Đừng dùng script tự bật/tắt DTR/RTS để reset chip: cách đó làm USB-JTAG bị kẹt. Muốn reset bằng máy:
`esptool --port COMx --before default-reset --after hard-reset chip-id`.

## 5. Tái tạo model (khi đổi DSP/đặc trưng)
```powershell
ml/.venv/Scripts/python ml/download_data.py      # tải dữ liệu (cache)
ml/.venv/Scripts/python tools/make_filters.py     # nếu đổi bộ lọc
ml/.venv/Scripts/python ml/extract_features.py   # ~6 phút
ml/.venv/Scripts/python ml/train.py              # ~15 phút -> lib/model/*.h, ml/reports/
ml/.venv/Scripts/python ml/export_vectors.py     # 100 test vector
pio test -e native                                # unit test
pio run -e supermini -t upload
ml/.venv/Scripts/python tools/replay.py           # so khớp thiết bị với Python
```
