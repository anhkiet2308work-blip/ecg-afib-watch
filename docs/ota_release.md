# Cập nhật firmware từ xa (OTA) – cách phát hành bản mới

## Cơ chế an toàn
1. Đồng hồ tải `manifest.json` từ `https://github.com/<repo>/releases/latest/download/manifest.json` qua **HTTPS**
   (kiểm chứng chỉ bằng bộ CA gốc có sẵn trong core).
2. `manifest.json` có **chữ ký ECDSA P-256** trên chuỗi `ecgwatch-fw|<version>|<size>|<sha256>`.
   Đồng hồ chỉ nhận bản ký bằng khoá riêng của nhóm (khoá công khai nằm trong `src/ota_key.h`).
3. Chỉ cài khi `version` **mới hơn** bản đang chạy (không hạ cấp).
4. Ghi vào ô app còn lại (phân vùng `min_spiffs`: 2 × 1.9 MB), băm **SHA256** khi tải, sai là huỷ.
5. Khởi động bản mới ở trạng thái "chờ xác nhận": nếu OLED không khởi tạo được hoặc chip crash trước khi xác nhận,
   bootloader **tự quay về bản cũ**.
6. Không cập nhật khi pin < 3.7 V (trừ khi cắm sạc).

## Khoá ký
- Khoá riêng: `keys/ota_private.pem` trong thư mục dự án (đã `.gitignore` – repo công khai nên **không bao giờ
  commit**; khi nén/gửi thư mục dự án cho người khác phải bỏ `keys/`). Bản sao: `%USERPROFILE%\.ecg_watch\`.
  **SAO LƯU** thêm ra USB/ổ đám mây cá nhân, không gửi cho ai. Mất khoá ⇒ phải tạo khoá mới (`release.py keygen --force`) và nạp lại mọi đồng hồ bằng USB.
- Khoá công khai: `src/ota_key.h` (commit bình thường).

## Lần đầu: gắn repo GitHub
1. Tạo repo GitHub **công khai** (đồng hồ tải không cần đăng nhập).
2. Trong `platformio.ini`, mục `[esp32s3_common]` → `build_flags`, thêm: `-DOTA_GH_REPO=\"owner/ten-repo\"`
3. Build + nạp USB 1 lần để đồng hồ biết địa chỉ repo.

## Mỗi lần phát hành
```powershell
# 1. Tăng FW_VERSION trong src/config.h (vd 0.5.0 -> 0.5.1)
pio run -e supermini
ml\.venv\Scripts\python tools\release.py sign --repo owner/ten-repo
gh release create v0.5.1 release/firmware.bin release/manifest.json --repo owner/ten-repo --title v0.5.1
```
4. Trên app: Cài đặt → Cập nhật firmware → **Kiểm tra** → **Cập nhật** (đồng hồ cần WiFi nhà đã lưu).
   Hoặc trang cài đặt của đồng hồ (giữ nút 5 s) → "Kiểm tra & cập nhật".

## Kiểm tra trước khi phát hành (bắt buộc)
- `pio test -e native` pass, `tools/replay.py` trên board ≥ 99 % nhãn trùng.
- Nạp thử bản mới qua USB lên 1 đồng hồ, chạy T1–T5 (`docs/test_procedures.md`).
- Sau khi OTA: xem nhật ký có dòng `OTA firmware x.y.z khoi dong on -> da xac nhan`.

## Bài học (09/12/2026, đo trên đồng hồ thật)
- **Không thay (`--clobber`) file của bản đã phát hành.** GitHub đệm `releases/latest/download/manifest.json`
  vài phút ⇒ đồng hồ đọc manifest cũ + firmware mới ⇒ "Lỗi tải firmware" (sai kích thước). Sửa gì thì tăng
  phiên bản và tạo release mới.
- Sau khi tạo release mới, `latest` có thể vẫn trỏ bản trước vài phút ⇒ đồng hồ báo "Đã là bản mới nhất".
- TLS phải cấp phát ở PSRAM (`mbedtls_platform_set_calloc_free` trong `net.cpp`): bật BLE + WiFi chỉ còn ~53 KB RAM
  trong ⇒ "SSL - Memory allocation failed".
- Nhật ký ghi từng bước tải: `OTA manifest buocN <host> -> <mã HTTP> <ms> heap=...`.
