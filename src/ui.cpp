// =====================================================================
//  ui.cpp – các màn hình. Quy tắc: KHÔNG BAO GIỜ dùng chữ "chẩn đoán".
//  Kết quả AF chỉ ghi "Nghi rung nhĩ – nên đi khám".
// =====================================================================
#include "ui.h"
#include <U8g2lib.h>
#include <Wire.h>
#include "config.h"
#include "watch_logic.h"

static U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
static const uint8_t *FONT_VI = u8g2_font_unifont_t_vietnamese2;   // 16 px, có dấu tiếng Việt
static const uint8_t *FONT_SMALL = u8g2_font_6x10_tf;
static const uint8_t *FONT_BIG = u8g2_font_logisoso24_tn;
static bool s_sim = false;   // đang GIẢ LẬP -> luôn ghi rõ trên màn hình

void ui_set_sim(bool on) { s_sim = on; }

bool ui_init()
{
    u8g2.setBusClock(I2C_FREQ_HZ);
    bool ok = u8g2.begin();
    u8g2.enableUTF8Print();
    return ok;
}

void ui_power(bool on) { u8g2.setPowerSave(on ? 0 : 1); }

static void center_utf8(int y, const char *s)
{
    int w = u8g2.getUTF8Width(s);
    u8g2.drawUTF8((128 - w) / 2, y, s);
}

static void battery_icon(int x, int y, int pct, bool charging)
{
    u8g2.drawFrame(x, y, 20, 9);
    u8g2.drawBox(x + 20, y + 3, 2, 3);
    int w = pct * 16 / 100;
    if (w > 0) u8g2.drawBox(x + 2, y + 2, w, 5);
    if (charging) { u8g2.setFont(FONT_SMALL); u8g2.drawStr(x - 8, y + 8, "+"); }
}

void ui_idle(const char *time_str, int bat_pct, bool charging, bool ble)
{
    u8g2.clearBuffer();
    battery_icon(104, 0, bat_pct, charging);
    u8g2.setFont(FONT_SMALL);
    char b[12]; snprintf(b, sizeof(b), "%d%%", bat_pct);
    u8g2.drawStr(76, 8, b);
    if (ble) u8g2.drawStr(0, 8, "BLE");
    if (time_str) {
        u8g2.setFont(FONT_BIG);
        int w = u8g2.getStrWidth(time_str);
        u8g2.drawStr((128 - w) / 2, 42, time_str);
    } else {
        // Chưa đồng bộ giờ: biểu tượng trái tim
        u8g2.drawDisc(56, 26, 8); u8g2.drawDisc(72, 26, 8); u8g2.drawTriangle(48, 29, 80, 29, 64, 46);
    }
    u8g2.setFont(FONT_VI);
    center_utf8(62, "Bấm nút để đo");
    u8g2.sendBuffer();
}

void ui_message(const char *l1, const char *l2)
{
    u8g2.clearBuffer();
    u8g2.setFont(FONT_VI);
    center_utf8(l2 ? 28 : 38, l1);
    if (l2) center_utf8(50, l2);
    u8g2.sendBuffer();
}

void ui_measure(const float *wave, int n, int secs_left, bool settle, bool lead_off)
{
    u8g2.clearBuffer();
    u8g2.setFont(FONT_SMALL);
    char b[24];
    if (settle) snprintf(b, sizeof(b), "On dinh... %ds", secs_left);
    else if (s_sim) snprintf(b, sizeof(b), "GIA LAP  %2ds", secs_left);
    else snprintf(b, sizeof(b), "Dang do  %2ds", secs_left);
    u8g2.drawStr(0, 8, b);
    if (lead_off) {
        u8g2.setFont(FONT_VI);
        center_utf8(34, "Đặt ngón tay");
        center_utf8(52, "lên núm");
    } else if (n > 1) {
        // Sóng chạy: tự co giãn theo min/max trong cửa sổ hiển thị
        float mn = wave[0], mx = wave[0];
        for (int i = 1; i < n; i++) { if (wave[i] < mn) mn = wave[i]; if (wave[i] > mx) mx = wave[i]; }
        float span = (mx - mn) < 1e-3f ? 1.0f : (mx - mn);
        int prev_y = -1;
        for (int x = 0; x < 128; x++) {
            int i = x * (n - 1) / 127;
            int yv = 62 - (int)((wave[i] - mn) / span * 50.0f);
            if (prev_y >= 0) u8g2.drawLine(x - 1, prev_y, x, yv);
            prev_y = yv;
        }
    }
    u8g2.sendBuffer();
}

void ui_result(int label, float hr, float p_af)
{
    (void)p_af;
    u8g2.clearBuffer();
    u8g2.setFont(FONT_VI);
    switch (label) {
        case WL_LABEL_NORMAL: center_utf8(16, "Bình thường"); break;
        case WL_LABEL_AF:     center_utf8(16, "Nghi rung nhĩ"); center_utf8(33, "– nên đi khám"); break;
        case WL_LABEL_OTHER:  center_utf8(16, "Nhịp bất"); center_utf8(33, "thường khác"); break;
        // Đã kiểm chứng 09/12: da khô -> nhiễu, làm ẩm da chỗ tiếp xúc -> đo được
        default:              center_utf8(16, "Tín hiệu nhiễu"); center_utf8(33, "Làm ẩm da"); center_utf8(50, "rồi đo lại"); break;
    }
    if (label != WL_LABEL_RETRY && hr > 0) {
        u8g2.setFont(FONT_SMALL);
        char b[24]; snprintf(b, sizeof(b), "Nhip tim: %.0f bpm", hr);
        int w = u8g2.getStrWidth(b);
        u8g2.drawStr((128 - w) / 2, 50, b);
    }
    u8g2.setFont(FONT_SMALL);
    u8g2.drawStr(4, 63, s_sim ? "GIA LAP - du lieu mau" : "Khong phai thiet bi y te");
    u8g2.sendBuffer();
}

void ui_ppg_measure(int secs_left, int pct, bool finger)
{
    u8g2.clearBuffer();
    u8g2.setFont(FONT_VI);
    center_utf8(14, "Đo nhịp tim PPG");
    char b[8]; snprintf(b, sizeof(b), "%d", secs_left);
    u8g2.setFont(FONT_BIG);
    int w = u8g2.getStrWidth(b);
    u8g2.drawStr((128 - w) / 2, 44, b);
    u8g2.drawFrame(14, 48, 100, 5);
    u8g2.drawBox(14, 48, pct > 100 ? 100 : (pct < 0 ? 0 : pct), 5);
    u8g2.setFont(FONT_SMALL);
    const char *hint = finger ? "Giu yen tay" : "Chua thay tay - deo sat";
    w = u8g2.getStrWidth(hint);
    u8g2.drawStr((128 - w) / 2, 63, hint);
    u8g2.sendBuffer();
}

void ui_portal(const char *ssid, const char *pass)
{
    u8g2.clearBuffer();
    u8g2.setFont(FONT_VI);
    center_utf8(14, "Phát WiFi cài đặt");
    u8g2.setFont(FONT_SMALL);
    char b[40];
    snprintf(b, sizeof(b), "WiFi: %s", ssid);  u8g2.drawStr(0, 30, b);
    snprintf(b, sizeof(b), "MK:   %s", pass);  u8g2.drawStr(0, 42, b);
    u8g2.drawStr(0, 54, "Vao 192.168.4.1");
    u8g2.drawStr(0, 64, "Bam nut de thoat");
    u8g2.sendBuffer();
}

void ui_ppg_alert(float hr)
{
    u8g2.clearBuffer();
    u8g2.setFont(FONT_VI);
    center_utf8(16, "Nhịp bất thường");
    center_utf8(33, "Hãy đo ECG");
    u8g2.setFont(FONT_SMALL);
    char b[24]; snprintf(b, sizeof(b), "PPG: %.0f bpm", hr);
    int w = u8g2.getStrWidth(b);
    u8g2.drawStr((128 - w) / 2, 50, b);
    u8g2.drawStr(10, 63, "Bam nut de do ECG");
    u8g2.sendBuffer();
}

void ui_progress(const char *title, int pct)
{
    u8g2.clearBuffer();
    u8g2.setFont(FONT_VI);
    center_utf8(28, title);
    u8g2.drawFrame(14, 40, 100, 10);
    u8g2.drawBox(14, 40, pct, 10);
    u8g2.sendBuffer();
}
