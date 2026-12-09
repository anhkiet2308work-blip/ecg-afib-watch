#pragma once
// dlog – nhật ký hệ thống lưu trong flash (LittleFS trên phân vùng "spiffs" 128 KB) để sửa lỗi từ xa.
//  - Ghi vào bộ đệm RAM (nhanh, an toàn từ mọi task), xả xuống flash ở các điểm cố định
//    (trước khi ngủ, sau khi đo, khi lỗi, mỗi DLOG_FLUSH_MS).
//  - Lúc khởi động tự ghi: phiên bản, lý do reset (panic/WDT/sụt áp...), tóm tắt core dump nếu vừa crash.
//  - Bắt cả log lỗi của ESP-IDF/Arduino (esp_log).
//  - Xem từ xa: app (BLE, nút Chia sẻ), trang web /log khi phát WiFi, lệnh Serial LOG.
#include <Arduino.h>

void dlog_init();                                  // gọi sớm trong setup()
void dlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void dlog_flush();                                 // ghi bộ đệm RAM xuống flash
void dlog_poll();                                  // gọi trong loop(): xả định kỳ
void dlog_clear();
// Đọc toàn bộ log (cũ -> mới, gồm phần chưa xả) theo từng khúc
void dlog_dump(void (*sink)(const uint8_t *data, size_t len, void *ctx), void *ctx);
size_t dlog_size();
// Ghi "dấu vết" việc đang làm (RAM không bị xoá khi crash). Lúc khởi động sau crash in ra "CRASH dang lam: ...".
void dlog_crumb(const char *what);
