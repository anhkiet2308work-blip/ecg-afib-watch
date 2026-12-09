#pragma once
// net – WiFi: điểm phát cài đặt (captive portal), kết nối WiFi nhà, cập nhật firmware OTA.
// WiFi CHỈ bật khi người dùng yêu cầu (tốn ~100 mA), tắt hẳn ngay sau khi xong.
#include <Arduino.h>

// Báo trạng thái (chuỗi JSON ngắn) cho BLE/Serial; pct < 0 = không có tiến độ
typedef void (*net_status_fn)(const char *stage, int pct, const char *detail);
void net_set_status_cb(net_status_fn cb);

// ---------- Điểm phát cài đặt ----------
// Trả về tên + mật khẩu điểm phát (mật khẩu ngẫu nhiên 8 số mỗi lần mở) để hiện lên OLED
bool net_portal_start(char *ap_ssid, size_t ssid_len, char *ap_pass, size_t pass_len);
enum PortalEvent : uint8_t { PORTAL_NONE, PORTAL_SAVED, PORTAL_OTA_REQ, PORTAL_TIMEOUT };
PortalEvent net_portal_poll();
void net_portal_stop();
bool net_portal_active();

// ---------- WiFi nhà ----------
bool net_wifi_configured();
bool net_wifi_connect(uint32_t timeout_ms);     // dùng SSID/mật khẩu đã lưu
void net_wifi_off();
bool net_wifi_test(uint32_t timeout_ms);        // thử kết nối rồi ngắt (giữ điểm phát nếu đang mở)

// ---------- OTA ----------
enum OtaResult : int8_t {
    OTA_UP_TO_DATE = 0, OTA_AVAILABLE = 1, OTA_INSTALLED = 2,   // INSTALLED: cần khởi động lại
    OTA_ERR_NO_WIFI = -1, OTA_ERR_HTTP = -2, OTA_ERR_MANIFEST = -3, OTA_ERR_SIGNATURE = -4,
    OTA_ERR_DOWNLOAD = -5, OTA_ERR_HASH = -6, OTA_ERR_FLASH = -7, OTA_ERR_BATTERY = -8,
};
// Kết nối WiFi (nếu chưa), tải manifest, kiểm chữ ký; install=true thì tải + ghi + kiểm SHA256.
// Chặn (blocking) tới khi xong. new_version nhận phiên bản mới (nếu có).
OtaResult net_ota_run(bool install, char *new_version, size_t nv_len);
const char *net_ota_err_text(OtaResult r);
int net_version_cmp(const char *a, const char *b);   // <0 a cũ hơn b, 0 bằng, >0 mới hơn
