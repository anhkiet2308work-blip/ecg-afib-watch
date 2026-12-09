// =====================================================================
//  net.cpp – WiFi cài đặt + OTA từ GitHub Releases
//
//  An toàn OTA (3 lớp):
//   1. HTTPS với bộ chứng chỉ gốc có sẵn trong core (chống giả mạo máy chủ).
//   2. manifest.json có chữ ký ECDSA P-256 trên "ecgwatch-fw|version|size|sha256":
//      chỉ file do khoá riêng của nhóm ký mới được nạp (khoá công khai trong ota_key.h).
//   3. Ghi vào ô app còn lại, kiểm SHA256 trước khi chuyển; firmware mới chỉ được
//      "xác nhận" sau khi khởi động ổn (main.cpp) -> lỗi thì bootloader tự quay về bản cũ.
//  Không bao giờ hạ phiên bản (chỉ nạp khi version mới hơn FW_VERSION).
// =====================================================================
#include "net.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Update.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/platform.h>
#include <esp_heap_caps.h>
#include "config.h"
#include "store.h"
#include "power.h"
#include "ota_key.h"
#include "dlog.h"

extern const uint8_t x509_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t x509_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

static net_status_fn s_cb = nullptr;
void net_set_status_cb(net_status_fn cb) { s_cb = cb; }
static void status(const char *stage, int pct = -1, const char *detail = "")
{
    if (s_cb) s_cb(stage, pct, detail);
}

// =====================================================================
//  Điểm phát cài đặt (captive portal)
// =====================================================================
static WebServer *s_web = nullptr;
static DNSServer *s_dns = nullptr;
static bool s_portal = false;
static uint32_t s_portal_last = 0;
static volatile PortalEvent s_portal_evt = PORTAL_NONE;
static String s_scan_html;

static const char PAGE_HEAD[] PROGMEM =
    "<!doctype html><html lang=vi><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'><title>Cài đặt đồng hồ ECG</title>"
    "<style>body{font-family:sans-serif;max-width:420px;margin:auto;padding:16px;background:#f4f6f8;color:#111}"
    "h2{margin:.2em 0}.c{background:#fff;border-radius:10px;padding:14px;margin:12px 0}"
    "input,select,button{width:100%;padding:10px;margin:6px 0;box-sizing:border-box;font-size:16px}"
    "button{background:#c62828;color:#fff;border:0;border-radius:8px}small{color:#666}</style></head><body>";

static void scan_networks()
{
    int n = WiFi.scanNetworks();
    s_scan_html = "";
    for (int i = 0; i < n && i < 15; i++) {
        String s = WiFi.SSID(i);
        if (!s.length()) continue;
        s.replace("&", "&amp;"); s.replace("<", "&lt;"); s.replace("'", "&#39;");
        s_scan_html += "<option value='" + s + "'>" + s + " (" + String(WiFi.RSSI(i)) + " dBm)</option>";
    }
    WiFi.scanDelete();
}

static void page_root()
{
    s_portal_last = millis();
    char cur[33] = "", pw[65];
    bool has = store_wifi_get(cur, sizeof(cur), pw, sizeof(pw));
    String h = FPSTR(PAGE_HEAD);
    h += "<h2>Đồng hồ ECG</h2><small>Firmware " FW_VERSION " · Dự án KHKT, không phải thiết bị y tế</small>";
    h += "<div class=c><b>WiFi nhà</b><br><small>Đang lưu: ";
    h += has ? cur : "(chưa có)";
    h += "</small><form method=post action=/save><select name=s onchange=\"document.getElementById('m').value=this.value\">"
         "<option value=''>-- Chọn mạng --</option>" + s_scan_html + "</select>"
         "<input id=m name=ssid placeholder='Tên WiFi (SSID)' maxlength=32 required>"
         "<input name=pass type=password placeholder='Mật khẩu' maxlength=64>"
         "<button>Lưu WiFi</button></form><a href=/rescan>Quét lại</a></div>";
    h += "<div class=c><b>Cập nhật firmware</b><br><small>Cần WiFi nhà đã lưu và có Internet.</small>"
         "<form method=post action=/ota><button>Kiểm tra &amp; cập nhật</button></form></div>"
         "<div class=c><b>Nhật ký sửa lỗi</b><br><a href=/log>Xem nhật ký</a> · "
         "<a href=/log download=ecg_watch_log.txt>Tải về</a></div></body></html>";
    s_web->send(200, "text/html; charset=utf-8", h);
}

static void page_msg(const char *msg)
{
    String h = FPSTR(PAGE_HEAD);
    h += "<div class=c>"; h += msg; h += "</div><a href=/>Quay lại</a></body></html>";
    s_web->send(200, "text/html; charset=utf-8", h);
}

static void page_save()
{
    s_portal_last = millis();
    String ssid = s_web->arg("ssid"), pass = s_web->arg("pass");
    ssid.trim();
    if (ssid.length() == 0 || ssid.length() > 32 || pass.length() > 64 || (pass.length() > 0 && pass.length() < 8)) {
        page_msg("Tên WiFi 1–32 ký tự, mật khẩu để trống hoặc 8–64 ký tự.");
        return;
    }
    store_wifi_set(ssid.c_str(), pass.c_str());
    page_msg("Đã lưu. Đồng hồ sẽ thử kết nối – xem kết quả trên màn hình đồng hồ.");
    s_portal_evt = PORTAL_SAVED;
}

static void page_ota()
{
    s_portal_last = millis();
    if (!net_wifi_configured()) { page_msg("Chưa lưu WiFi nhà."); return; }
    page_msg("Đồng hồ sẽ tắt điểm phát, kết nối WiFi nhà và kiểm tra bản cập nhật. Xem tiến độ trên màn hình đồng hồ.");
    s_portal_evt = PORTAL_OTA_REQ;
}

static void redirect_root()
{
    s_web->sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
    s_web->send(302, "text/plain", "");
}

bool net_portal_start(char *ap_ssid, size_t ssid_len, char *ap_pass, size_t pass_len)
{
    if (s_portal) return true;
    uint8_t mac[6]; WiFi.macAddress(mac);
    snprintf(ap_ssid, ssid_len, PORTAL_SSID_PREFIX "%02X%02X", mac[4], mac[5]);
    snprintf(ap_pass, pass_len, "%08lu", (unsigned long)(esp_random() % 100000000UL));

    WiFi.persistent(false);
    WiFi.mode(WIFI_AP_STA);
    scan_networks();
    IPAddress ip(PORTAL_IP);
    WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0));
    if (!WiFi.softAP(ap_ssid, ap_pass)) { net_wifi_off(); return false; }

    s_dns = new DNSServer();
    s_dns->start(53, "*", ip);
    s_web = new WebServer(80);
    s_web->on("/", HTTP_GET, page_root);
    s_web->on("/save", HTTP_POST, page_save);
    s_web->on("/ota", HTTP_POST, page_ota);
    s_web->on("/rescan", HTTP_GET, []() { scan_networks(); redirect_root(); });
    s_web->on("/log", HTTP_GET, []() {
        s_portal_last = millis();
        s_web->setContentLength(CONTENT_LENGTH_UNKNOWN);
        s_web->send(200, "text/plain; charset=utf-8", "");
        dlog_dump([](const uint8_t *d, size_t n, void *) { s_web->sendContent((const char *)d, n); }, nullptr);
        s_web->sendContent("");
    });
    s_web->onNotFound(redirect_root);          // mọi URL (kể cả kiểm tra captive của Android) -> trang cài đặt
    s_web->begin();
    s_portal = true;
    s_portal_last = millis();
    s_portal_evt = PORTAL_NONE;
    status("portal", -1, ap_ssid);
    return true;
}

PortalEvent net_portal_poll()
{
    if (!s_portal) return PORTAL_NONE;
    s_dns->processNextRequest();
    s_web->handleClient();
    if (WiFi.softAPgetStationNum() > 0) s_portal_last = millis();
    PortalEvent e = s_portal_evt;
    s_portal_evt = PORTAL_NONE;
    if (e == PORTAL_NONE && millis() - s_portal_last > PORTAL_TIMEOUT_MS) e = PORTAL_TIMEOUT;
    return e;
}

void net_portal_stop()
{
    if (!s_portal) return;
    s_web->stop(); delete s_web; s_web = nullptr;
    s_dns->stop(); delete s_dns; s_dns = nullptr;
    s_scan_html = "";
    s_portal = false;
    net_wifi_off();
}

bool net_portal_active() { return s_portal; }

// =====================================================================
//  WiFi nhà
// =====================================================================
bool net_wifi_configured()
{
    char s[33], p[65];
    return store_wifi_get(s, sizeof(s), p, sizeof(p));
}

bool net_wifi_connect(uint32_t timeout_ms)
{
    if (WiFi.status() == WL_CONNECTED) return true;
    char ssid[33], pass[65];
    if (!store_wifi_get(ssid, sizeof(ssid), pass, sizeof(pass))) return false;
    status("wifi", -1, ssid);
    WiFi.persistent(false);
    if (!s_portal) WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, pass);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeout_ms) delay(100);
    bool ok = WiFi.status() == WL_CONNECTED;
    status(ok ? "wifi_ok" : "wifi_fail", -1, ok ? WiFi.localIP().toString().c_str() : ssid);
    return ok;
}

void net_wifi_off()
{
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
}

bool net_wifi_test(uint32_t timeout_ms)
{
    bool ok = net_wifi_connect(timeout_ms);
    if (s_portal) WiFi.disconnect(false, false);   // chỉ ngắt STA, giữ điểm phát
    else net_wifi_off();
    return ok;
}

// =====================================================================
//  OTA
// =====================================================================
int net_version_cmp(const char *a, const char *b)
{
    int x[3] = {0}, y[3] = {0};
    sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]);
    sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}

// Lấy giá trị chuỗi/số của "key" trong JSON phẳng (manifest do tools/release.py sinh, cấu trúc cố định)
static bool json_get(const String &js, const char *key, char *out, size_t len)
{
    String k = String("\"") + key + "\"";
    int i = js.indexOf(k);
    if (i < 0) return false;
    i = js.indexOf(':', i + k.length());
    if (i < 0) return false;
    i++;
    while (i < (int)js.length() && js[i] == ' ') i++;
    bool quoted = i < (int)js.length() && js[i] == '"';
    if (quoted) i++;
    size_t n = 0;
    while (i < (int)js.length() && n + 1 < len) {
        char c = js[i++];
        if (quoted ? c == '"' : (c == ',' || c == '}' || c == ' ' || c == '\n')) break;
        out[n++] = c;
    }
    out[n] = 0;
    return n > 0;
}

static bool hex_to_bytes(const char *hex, uint8_t *out, size_t n)
{
    if (strlen(hex) != 2 * n) return false;
    for (size_t i = 0; i < n; i++) {
        char b[3] = {hex[2 * i], hex[2 * i + 1], 0};
        char *e; long v = strtol(b, &e, 16);
        if (*e) return false;
        out[i] = (uint8_t)v;
    }
    return true;
}

static void sha256(const uint8_t *d, size_t n, uint8_t out[32])
{
    mbedtls_sha256_context c; mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0); mbedtls_sha256_update(&c, d, n); mbedtls_sha256_finish(&c, out);
    mbedtls_sha256_free(&c);
}

// Kiểm chữ ký ECDSA P-256 (r||s 64 byte) trên hash 32 byte bằng khoá công khai trong ota_key.h
static bool ecdsa_ok(const uint8_t hash[32], const uint8_t sig[64])
{
    mbedtls_ecp_group grp; mbedtls_ecp_point q; mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&grp); mbedtls_ecp_point_init(&q); mbedtls_mpi_init(&r); mbedtls_mpi_init(&s);
    int ret = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
    if (!ret) ret = mbedtls_ecp_point_read_binary(&grp, &q, OTA_PUBKEY, sizeof(OTA_PUBKEY));
    if (!ret) ret = mbedtls_mpi_read_binary(&r, sig, 32);
    if (!ret) ret = mbedtls_mpi_read_binary(&s, sig + 32, 32);
    if (!ret) ret = mbedtls_ecdsa_verify(&grp, hash, 32, &q, &r, &s);
    mbedtls_ecp_group_free(&grp); mbedtls_ecp_point_free(&q); mbedtls_mpi_free(&r); mbedtls_mpi_free(&s);
    return ret == 0;
}

// GET qua HTTPS, tự đi theo chuyển hướng (GitHub: github.com -> .../download/vX -> release-assets...).
// Mỗi bước dùng kết nối TLS mới và ghi nhật ký mã HTTP + thời gian để debug từ xa.
// Trả về mã HTTP cuối (200 = luồng dữ liệu sẵn sàng trong http).
static int https_get(HTTPClient &http, NetworkClientSecure &cli, const char *url0, const char *what)
{
    static const char *hdrs[] = {"Location"};
    String url = url0;
    int code = -1;
    for (int hop = 0; hop < 5; hop++) {
        http.end(); cli.stop();
        cli.setCACertBundle(x509_crt_bundle_start, x509_crt_bundle_end - x509_crt_bundle_start);
        cli.setHandshakeTimeout(OTA_HTTP_TIMEOUT_MS / 1000);
        http.setReuse(false);
        http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
        http.setTimeout(OTA_HTTP_TIMEOUT_MS);
        http.setConnectTimeout(OTA_HTTP_TIMEOUT_MS);
        http.setUserAgent("ecg-afib-watch/" FW_VERSION);
        http.collectHeaders(hdrs, 1);
        uint32_t t0 = millis();
        if (!http.begin(cli, url)) { dlog("OTA %s buoc%d begin loi", what, hop); return -1; }
        code = http.GET();
        const char *host_end = strchr(url.c_str() + 8, '/');
        int host_len = host_end ? (int)(host_end - url.c_str() - 8) : 40;
        dlog("OTA %s buoc%d %.*s -> %d (%s) %lums heap=%u", what, hop, host_len, url.c_str() + 8, code,
             code < 0 ? http.errorToString(code).c_str() : "", (unsigned long)(millis() - t0),
             (unsigned)ESP.getFreeHeap());
        if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
            String loc = http.header("Location");
            if (!loc.startsWith("https://")) { dlog("OTA %s chuyen huong la", what); return -1; }
            url = loc;
            continue;
        }
        return code;
    }
    return code;
}

const char *net_ota_err_text(OtaResult r)
{
    switch (r) {
        case OTA_UP_TO_DATE:    return "Đã là bản mới nhất";
        case OTA_AVAILABLE:     return "Có bản mới";
        case OTA_INSTALLED:     return "Cập nhật xong";
        case OTA_ERR_NO_WIFI:   return "Không vào được WiFi";
        case OTA_ERR_HTTP:      return "Lỗi tải manifest";
        case OTA_ERR_MANIFEST:  return "Manifest sai";
        case OTA_ERR_SIGNATURE: return "Sai chữ ký";
        case OTA_ERR_DOWNLOAD:  return "Lỗi tải firmware";
        case OTA_ERR_HASH:      return "Sai SHA256";
        case OTA_ERR_FLASH:     return "Lỗi ghi flash";
        case OTA_ERR_BATTERY:   return "Pin yếu";
    }
    return "Lỗi";
}

// Core build sẵn với CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC: TLS cần ~40 KB RAM trong chip, nhưng khi bật
// BLE + WiFi chỉ còn ~53 KB -> "SSL - Memory allocation failed" (đo 09/12). Cho mbedTLS cấp phát ở
// PSRAM (2 MB), hết PSRAM mới dùng RAM trong.
static void *tls_calloc(size_t n, size_t size)
{
    return heap_caps_calloc_prefer(n, size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                                   MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

static OtaResult ota_inner(bool install, char *new_version, size_t nv_len)
{
    static bool tls_psram = false;
    if (!tls_psram && psramFound()) { mbedtls_platform_set_calloc_free(tls_calloc, heap_caps_free); tls_psram = true; }
    if (!power_usb_present() && power_battery_v() < OTA_MIN_VBAT_V) return OTA_ERR_BATTERY;
    if (!net_wifi_connect(WIFI_CONNECT_TIMEOUT_MS)) return OTA_ERR_NO_WIFI;

    // ---- 1. manifest ----
    status("ota_check");
    String js;
    {
        NetworkClientSecure cli; HTTPClient http;
        int code = https_get(http, cli, OTA_MANIFEST_URL, "manifest");
        if (code != 200 || http.getSize() > OTA_MANIFEST_MAX) { http.end(); return OTA_ERR_HTTP; }
        js = http.getString();
        http.end();
    }
    char ver[16], size_s[12], sha_hex[65], sig_hex[129], url[256];
    if (!json_get(js, "version", ver, sizeof(ver)) || !json_get(js, "size", size_s, sizeof(size_s)) ||
        !json_get(js, "sha256", sha_hex, sizeof(sha_hex)) || !json_get(js, "sig", sig_hex, sizeof(sig_hex)) ||
        !json_get(js, "url", url, sizeof(url)) || strncmp(url, "https://", 8) != 0)
        return OTA_ERR_MANIFEST;
    uint8_t sha[32], sig[64];
    if (!hex_to_bytes(sha_hex, sha, 32) || !hex_to_bytes(sig_hex, sig, 64)) return OTA_ERR_MANIFEST;
    long size = atol(size_s);
    if (size < 65536 || size > 0x1E0000) return OTA_ERR_MANIFEST;

    // Chữ ký phủ version + size + sha256 -> không thể sửa bất kỳ trường nào
    char msg[128];
    snprintf(msg, sizeof(msg), OTA_SIGN_PREFIX "%s|%ld|%s", ver, size, sha_hex);
    uint8_t h[32]; sha256((const uint8_t *)msg, strlen(msg), h);
    if (!ecdsa_ok(h, sig)) return OTA_ERR_SIGNATURE;

    if (new_version) snprintf(new_version, nv_len, "%s", ver);
    if (net_version_cmp(ver, FW_VERSION) <= 0) return OTA_UP_TO_DATE;
    status("ota_available", -1, ver);
    if (!install) return OTA_AVAILABLE;

    // ---- 2. tải + ghi vào ô app còn lại, băm SHA256 song song ----
    NetworkClientSecure cli; HTTPClient http;
    int code = https_get(http, cli, url, "firmware");
    if (code != 200 || http.getSize() != size) {
        dlog("OTA firmware code=%d size=%d mong=%ld", code, http.getSize(), size);
        http.end(); return OTA_ERR_DOWNLOAD;
    }
    if (!Update.begin(size, U_FLASH)) { http.end(); return OTA_ERR_FLASH; }

    mbedtls_sha256_context c; mbedtls_sha256_init(&c); mbedtls_sha256_starts(&c, 0);
    static uint8_t buf[4096];
    NetworkClient *st = http.getStreamPtr();
    long got = 0; uint32_t t_data = millis(); int last_pct = -1;
    OtaResult res = OTA_INSTALLED;
    while (got < size) {
        size_t av = st->available();
        if (!av) {
            if (!http.connected() || millis() - t_data > OTA_HTTP_TIMEOUT_MS) { res = OTA_ERR_DOWNLOAD; break; }
            delay(5);
            continue;
        }
        int n = st->readBytes(buf, min((size_t)sizeof(buf), min(av, (size_t)(size - got))));
        if (n <= 0) continue;
        t_data = millis();
        mbedtls_sha256_update(&c, buf, n);
        if (Update.write(buf, n) != (size_t)n) { res = OTA_ERR_FLASH; break; }
        got += n;
        int pct = (int)(got * 100 / size);
        if (pct != last_pct) { last_pct = pct; status("ota_download", pct, ver); }
    }
    http.end();
    uint8_t dig[32]; mbedtls_sha256_finish(&c, dig); mbedtls_sha256_free(&c);
    if (res == OTA_INSTALLED && memcmp(dig, sha, 32) != 0) res = OTA_ERR_HASH;
    if (res != OTA_INSTALLED) { Update.abort(); return res; }
    if (!Update.end(true)) return OTA_ERR_FLASH;      // đặt ô mới làm ô khởi động
    status("ota_done", 100, ver);
    return OTA_INSTALLED;
}

OtaResult net_ota_run(bool install, char *new_version, size_t nv_len)
{
    if (new_version && nv_len) new_version[0] = 0;
    bool was_portal = s_portal;
    if (was_portal) net_portal_stop();
    OtaResult r = ota_inner(install, new_version, nv_len);
    if (r < 0) status("ota_error", -1, net_ota_err_text(r));
    else if (r == OTA_UP_TO_DATE) status("ota_uptodate", -1, FW_VERSION);
    net_wifi_off();
    return r;
}
