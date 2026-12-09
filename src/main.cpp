// =====================================================================
//  main.cpp – Đồng hồ ECG phát hiện rung nhĩ (dự án KHKT, KHÔNG phải thiết bị y tế)
//
//  State machine:
//    IDLE ──bấm──► (kiểm tra USB, pin) ──► SETTLE (3 s) ──► RECORD (30 s) ──► RESULT (10 s) ──► SLEEP
//      │                 │ USB: "Rút sạc để đo"   │ hở điện cực lâu: "Đặt ngón tay lên núm"
//      │                 └ pin yếu: "Pin yếu"     └ bấm: huỷ
//      ├ giữ 5 s ──► PORTAL (phát WiFi cài đặt; bấm để thoát, tự tắt sau 5 phút)
//      └ hết 10 s ──► SLEEP (deep sleep, thức bởi nút hoặc timer 10 phút để đo PPG)
//    Thức bởi timer ──► PPG 30 s ──► bất thường? ALERT (bật màn hình nhắc đo ECG) : SLEEP
//    GIẢ LẬP (app/Serial): phát lại bản ghi mẫu như đang đo, màn hình ghi "GIA LAP", không lưu lịch sử.
//    OTA (app/Serial/trang cài đặt): chạy chặn trong loop(), xong thì khởi động lại.
//  Khi đang cắm USB: không ngủ sâu (để giữ cổng Serial cho replay/logger), chỉ tắt màn hình.
// =====================================================================
#include <Arduino.h>
#include <Wire.h>
#include <time.h>
#include <esp_ota_ops.h>
#include "config.h"
#include "ecg_acq.h"
#include "ppg.h"
#include "ui.h"
#include "power.h"
#include "analysis.h"
#include "serial_cmd.h"
#include "watch_logic.h"
#include "store.h"
#include "net.h"
#include "dlog.h"
#include "sim_signals.h"
#if FEATURE_BLE
#include "ble_srv.h"
#endif

// Bộ đệm tĩnh (không cấp phát động): 9000 mẫu × 4 B = 36 KB mỗi bộ đệm
static float g_buf[ECG_N_SAMPLES];
static float g_work[ECG_N_SAMPLES];
static AnalysisResult g_res;

enum State : uint8_t { ST_IDLE, ST_MEASURE, ST_RESULT, ST_MESSAGE, ST_ALERT, ST_SCREEN_OFF, ST_PORTAL };
static State g_state = ST_IDLE;
static uint32_t g_state_t = 0;      // thời điểm vào trạng thái
static uint32_t g_msg_ms = 0;       // thời gian hiện thông báo
static bool g_screen_on = false;
static bool g_ui_ok = false;
static uint32_t g_stream_idx = 0;
static int g_sim = -1;              // >= 0: đang giả lập bản ghi số g_sim
static char g_ap_ssid[24], g_ap_pass[12];

RTC_DATA_ATTR static uint32_t g_boot_count = 0;
RTC_DATA_ATTR static uint8_t g_ppg_abnormal_run = 0;   // số lần PPG nền bất thường liên tiếp (giữ qua ngủ sâu)

// Firmware tự xác nhận sau khi khởi động ổn (xem confirm_firmware); OTA lỗi -> bootloader quay về bản cũ
extern "C" bool verifyRollbackLater() { return true; }

static void enter(State s)
{
    static const char *names[] = {"cho", "do ECG", "ket qua", "thong bao", "canh bao", "tat man", "phat WiFi"};
    g_state = s; g_state_t = millis();
    char c[32]; snprintf(c, sizeof(c), "trang thai %s", names[s]);
    dlog_crumb(c);
}

static void start_measure();
static void open_portal();
static void do_ota(bool install);
static void ppg_now();
static void wifi_saved();
static void simulate(int idx);

static bool g_radio_used = false;   // đã bật BLE/WiFi trong lần thức này -> ngủ phải qua khởi động lại

static void screen(bool on)
{
    if (g_ui_ok && on != g_screen_on) ui_power(on);
    g_screen_on = on;
#if FEATURE_BLE
    if (on) {
        if (getCpuFrequencyMhz() < 160) setCpuFrequencyMhz(240);
        g_radio_used = true;
        ble_init(BleHooks{start_measure, open_portal, do_ota, ppg_now, wifi_saved, simulate}, g_buf, g_work);
    }
#endif
}

static void show_message(const char *l1, const char *l2, uint32_t ms)
{
    screen(true);
    if (g_ui_ok) ui_message(l1, l2);
    Serial.printf("{\"type\":\"message\",\"text\":\"%s %s\"}\n", l1, l2 ? l2 : "");
    g_msg_ms = ms;
    enter(ST_MESSAGE);
}

static bool busy() { return g_state == ST_MEASURE; }

// ---------- Trạng thái mạng/OTA -> BLE + Serial + nhật ký + màn hình ----------
static void net_status(const char *stage, int pct, const char *detail)
{
    g_radio_used = true;
    char js[160];
    snprintf(js, sizeof(js), "{\"fw\":\"%s\",\"wifi\":%d,\"stage\":\"%s\",\"pct\":%d,\"detail\":\"%s\"}",
             FW_VERSION, net_wifi_configured(), stage, pct, detail);
#if FEATURE_BLE
    ble_status(js);
#endif
    Serial.printf("{\"type\":\"net\",%s\n", js + 1);
    if (strcmp(stage, "ota_download") == 0) {
        if (g_ui_ok) ui_progress("Đang cập nhật", pct);
        if (pct % 25 == 0) dlog("OTA tai %d%%", pct);
    } else {
        dlog("NET %s %s", stage, detail);
    }
}

// ---------- Nút bấm: sự kiện NHẢ (bấm ngắn) và GIỮ LÂU ----------
enum BtnEvt : uint8_t { BTN_NONE, BTN_SHORT, BTN_LONG };
static bool g_btn_ignore = false;   // bỏ qua lần bấm dùng để đánh thức máy

static BtnEvt button_event()
{
    static int stable = HIGH, last_raw = HIGH;
    static uint32_t t_change = 0, t_down = 0;
    static bool long_fired = false;
    int raw = digitalRead(PIN_BUTTON);
    if (raw != last_raw) { last_raw = raw; t_change = millis(); }
    if (millis() - t_change >= BTN_DEBOUNCE_MS && raw != stable) {
        stable = raw;
        if (stable == LOW) { t_down = millis(); long_fired = false; }
        else {
            if (g_btn_ignore) { g_btn_ignore = false; return BTN_NONE; }
            if (!long_fired) return BTN_SHORT;
        }
    }
    if (stable == LOW && !long_fired && !g_btn_ignore && millis() - t_down >= BTN_PORTAL_HOLD_MS) {
        long_fired = true;
        return BTN_LONG;
    }
    return BTN_NONE;
}

// ---------- Đo ECG ----------
static void start_measure()
{
    if (busy()) return;
    bool usb = power_usb_present();
    float vbat = power_battery_v();
#if DEV_ALLOW_USB_MEASURE
    // CHỈ bản dev (env supermini_dev): cho đo qua cáp để logger.py ghi qua Serial.
    // Bắt buộc laptop chạy PIN, rút sạc laptop. Bản chính thức luôn từ chối khi cắm USB.
    usb = false;
    if (vbat < WL_VBAT_MIN_V) vbat = WL_VBAT_MIN_V;
#endif
    switch (wl_check_start(usb, vbat)) {
        case WL_START_REFUSE_USB:
            dlog("DO tu choi: USB (usb_mv=%d nguong=%d, vbat=%.2f)", power_usb_mv(), USB_DET_MV_THRESH, vbat);
            show_message("Rút sạc để đo", nullptr, 3000);
            return;
        case WL_START_LOW_BATTERY:
            dlog("DO tu choi: pin yeu %.2f V", vbat);
            show_message("Pin yếu", "Hãy sạc pin", 3000);
            return;
        default: break;
    }
    if (net_portal_active()) net_portal_stop();
    g_sim = -1;
    ui_set_sim(false);
    screen(true);
    g_stream_idx = 0;
    ecg_acq_start(g_buf);
#if FEATURE_BLE
    ble_stream_reset();
#endif
    dlog("DO bat dau vbat=%.2f", vbat);
    Serial.println("{\"type\":\"measure\",\"state\":\"start\"}");
    enter(ST_MEASURE);
}

// GIẢ LẬP: phát lại bản ghi ECG thật có sẵn (rung nhĩ, bình thường...) để demo khả năng phát hiện.
// Cho phép cả khi cắm USB vì không có điện cực nào nối với người.
static void simulate(int idx)
{
    if (busy()) return;
    if (idx < 0 || idx >= SIM_N_SIGNALS) { Serial.println("{\"type\":\"error\",\"msg\":\"SIM sai chi so\"}"); return; }
    if (net_portal_active()) net_portal_stop();
    g_sim = idx;
    ui_set_sim(true);
    screen(true);
    g_stream_idx = 0;
    ecg_acq_start_sim(g_buf, SIM_SIGNALS[idx].data, SIM_N_SAMPLES);
#if FEATURE_BLE
    ble_stream_reset();
#endif
    dlog("SIM bat dau %d %s (%s)", idx, SIM_SIGNALS[idx].record, SIM_SIGNALS[idx].name);
    Serial.printf("{\"type\":\"measure\",\"state\":\"start\",\"sim\":%d,\"record\":\"%s\"}\n", idx,
                  SIM_SIGNALS[idx].record);
    enter(ST_MEASURE);
}

static void serial_measure() { start_measure(); }

static void finish_measure()
{
    EcgAcqStatus st = ecg_acq_status();
    ecg_acq_stop();
    float lof = st.n ? (float)st.lead_off / st.n : 1.0f;
    float sat = st.n ? (float)st.saturated / st.n : 1.0f;
    if (g_ui_ok) ui_message("Đang phân tích...");
    analysis_run(g_buf, (int)st.n, lof, sat, g_work, &g_res);
    serial_print_result(g_sim >= 0 ? "sim" : "device", g_res, st.fs_measured, st.missed, lof, sat);
#if FEATURE_BLE
    ble_publish_result(g_res);
#endif
    float hr = g_res.dsp.features[F_HR];
    if (g_sim >= 0) {
        dlog("SIM ket qua %s: nhan=%d (mong doi %d) pAF=%.2f hr=%.0f q=0x%lx", SIM_SIGNALS[g_sim].record,
             g_res.label, SIM_SIGNALS[g_sim].expected, g_res.proba[1], hr, (unsigned long)g_res.dsp.quality);
    } else {
        HistEcg e = {(uint32_t)time(nullptr), (uint8_t)g_res.label,
                     (uint8_t)(g_res.label != WL_LABEL_RETRY && hr > 0 && hr < 255 ? hr + 0.5f : 0),
                     (uint16_t)g_res.dsp.n_r, g_res.proba[1], g_res.dsp.quality};
        store_add_ecg(e);
        dlog("DO ket qua nhan=%d pAF=%.2f hr=%.0f nR=%d q=0x%lx lo=%.2f (LO+=%lu LO-=%lu) sat=%.2f fs=%.2f "
             "miss=%lu cho=%lu ms",
             g_res.label, g_res.proba[1], hr, g_res.dsp.n_r, (unsigned long)g_res.dsp.quality, lof,
             (unsigned long)st.lo_plus, (unsigned long)st.lo_minus, sat, st.fs_measured, (unsigned long)st.missed,
             (unsigned long)st.settle_wait_ms);
    }
    dlog_flush();
    if (g_ui_ok) ui_result(g_res.label, hr, g_res.proba[1]);
    enter(ST_RESULT);
}

static void tick_measure()
{
    EcgAcqStatus st = ecg_acq_status();
    // In mẫu mới cho logger (Serial)
    if (serial_stream_enabled() && st.phase >= ACQ_RECORD) {
        while (g_stream_idx < st.n) Serial.printf("ecg:%.0f\n", g_buf[g_stream_idx++]);
    }
#if FEATURE_BLE
    if (st.phase >= ACQ_RECORD) ble_stream_samples(g_buf, st.n);
#endif
    if (st.phase == ACQ_DONE) { finish_measure(); return; }

    // Chờ ngón tay quá lâu ở pha ổn định -> huỷ
    if (st.phase == ACQ_SETTLE && st.settle_wait_ms > ECG_WAIT_FINGER_MS) {
        ecg_acq_stop();
        dlog("DO huy: khong thay ngon tay sau %lu ms (LO+=%d LO-=%d)", (unsigned long)st.settle_wait_ms,
             digitalRead(PIN_LO_PLUS), digitalRead(PIN_LO_MINUS));
        show_message("Đặt ngón tay", "lên núm", 4000);
        return;
    }
    // Hở điện cực quá lâu khi đang ghi -> huỷ (không đoán bừa)
    if (st.phase == ACQ_RECORD && st.lead_off_run_ms > ECG_LEAD_OFF_ABORT_MS) {
        ecg_acq_stop();
        dlog("DO huy: ho dien cuc > %d ms (n=%lu, ho=%lu, LO+=%lu LO-=%lu, cho=%lu ms)", ECG_LEAD_OFF_ABORT_MS,
             (unsigned long)st.n, (unsigned long)st.lead_off, (unsigned long)st.lo_plus, (unsigned long)st.lo_minus,
             (unsigned long)st.settle_wait_ms);
        show_message("Đặt ngón tay", "lên núm", 4000);
        return;
    }
    static uint32_t last_draw = 0;
    if (g_ui_ok && millis() - last_draw >= 1000 / UI_FPS) {
        last_draw = millis();
        static float wave[256];
        int n = ecg_acq_display(wave, 256);
        bool settle = st.phase == ACQ_SETTLE;
        int left = settle ? (int)(st.settle_left_ms / 1000 + 1) : (int)(ECG_N_SAMPLES - st.n) / ECG_FS_HZ_FW;
        ui_measure(wave, n, left, settle, st.lead_off_now);
    }
}

// ---------- PPG theo dõi ----------
// Tiến độ đo PPG -> BLE (app hiện thanh tiến trình). Không ghi nhật ký mỗi giây.
static void ppg_status(const char *stage, int pct, const char *detail)
{
#if FEATURE_BLE
    char js[160];
    snprintf(js, sizeof(js), "{\"fw\":\"%s\",\"wifi\":%d,\"stage\":\"%s\",\"pct\":%d,\"detail\":\"%s\"}",
             FW_VERSION, net_wifi_configured(), stage, pct, detail);
    ble_status(js);
#else
    (void)stage; (void)pct; (void)detail;
#endif
}

// Gọi mỗi mẫu PPG (25 mẫu/s) khi người dùng chủ động đo: mỗi giây cập nhật đếm ngược.
static int g_ppg_cb_n = 0;
static void ppg_progress_cb(uint32_t ir)
{
    int n = ++g_ppg_cb_n;
    if (n % PPG_SPS != 0) return;
    int done_s = n / PPG_SPS;
    int left = PPG_MEASURE_S - done_s; if (left < 0) left = 0;
    int pct = done_s * 100 / PPG_MEASURE_S; if (pct > 100) pct = 100;
    bool finger = ir > PPG_FINGER_IR;
    if (g_ui_ok) ui_ppg_measure(left, pct, finger);
    char d[24]; snprintf(d, sizeof(d), "%d%s", left, finger ? "" : " notouch");
    ppg_status("ppg", pct, d);
}

static void run_ppg_check(bool interactive)
{
    if (interactive) {
        screen(true);
        if (g_ui_ok) ui_ppg_measure(PPG_MEASURE_S, 0, true);
        char d[8]; snprintf(d, sizeof(d), "%d", PPG_MEASURE_S);
        ppg_status("ppg", 0, d);
        g_ppg_cb_n = 0;
    }
    PpgResult r = ppg_measure(PPG_MEASURE_S, interactive ? ppg_progress_cb : nullptr);
    if (interactive) {
        char d[24];
        if (r.ok) snprintf(d, sizeof(d), "%.0f bpm", r.hr_bpm);
        else snprintf(d, sizeof(d), "%s", r.finger ? "khong do duoc" : "khong thay tay");
        ppg_status("ppg_done", 100, d);
    }
    Serial.printf("{\"type\":\"ppg\",\"ok\":%d,\"finger\":%d,\"beats\":%d,\"hr\":%.1f,\"cv\":%.3f,\"rcv\":%.3f}\n",
                  r.ok, r.finger, r.n_beats, r.hr_bpm, r.ibi_cv, r.ibi_rcv);
    bool abnormal = r.ok && wl_ppg_alert(r.hr_bpm, r.ibi_rcv, r.n_beats);
    // Theo dõi nền: 1 lần bất thường có thể do cử động -> cần PPG_ALERT_CONSECUTIVE lần liên tiếp.
    // Người dùng chủ động đo thì báo ngay.
    g_ppg_abnormal_run = abnormal ? g_ppg_abnormal_run + 1 : 0;
    bool alert = abnormal && (interactive || g_ppg_abnormal_run >= PPG_ALERT_CONSECUTIVE);
    HistPpg h = {(uint32_t)time(nullptr), (uint8_t)(r.ok && r.hr_bpm < 255 ? r.hr_bpm + 0.5f : 0),
                 (uint8_t)((r.ok ? 1 : 0) | (r.finger ? 2 : 0) | (alert ? 4 : 0)),
                 (uint16_t)(r.ibi_rcv * 1000 > 65535 ? 65535 : r.ibi_rcv * 1000)};
    store_add_ppg(h);
    dlog("PPG ok=%d ngon=%d ir=%lu bien_do=%.0f nhip=%d hr=%.0f cv=%.3f rcv=%.3f bo=%.0fs cach=%s batthuong=%d(x%d) canhbao=%d usb_mv=%d vbat=%.2f", r.ok,
         r.finger, (unsigned long)r.ir_mean, r.amp, r.n_beats, r.hr_bpm, r.ibi_cv, r.ibi_rcv, r.art_s, r.by_slope ? "suon" : "dinh", abnormal, g_ppg_abnormal_run, alert, power_usb_mv(),
         power_battery_v());
#if FEATURE_BLE
    if (r.ok) ble_publish_hr(r.hr_bpm);
#endif
    if (alert) {
        screen(true);
        if (g_ui_ok) ui_ppg_alert(r.hr_bpm);
        enter(ST_ALERT);
    } else if (interactive) {
        char b[24];
        snprintf(b, sizeof(b), r.ok ? "%.0f bpm" : "Không đo được", r.hr_bpm);
        show_message("Nhịp PPG", b, 4000);
    } else {
        enter(ST_SCREEN_OFF);
    }
}

static void serial_ppg() { run_ppg_check(true); }
static void ppg_now() { if (!busy()) run_ppg_check(true); }

// Vào ngủ sâu qua 1 lần khởi động lại: đặt cờ trong RAM RTC -> esp_restart() -> đầu setup() thấy cờ thì ngủ
// ngay, TRƯỚC khi bật BLE/WiFi. Lý do (đo thật 09/12): ngủ sâu thẳng khi BLE đang chạy -> treo (task watchdog);
// tắt NimBLE (deinit) rồi ghi flash -> crash (panic). Khởi động lại là cách sạch nhất để tắt mọi thứ.
#define SLEEP_REQ_MAGIC 0x534C5050u
static RTC_NOINIT_ATTR uint32_t g_sleep_req;        // = SLEEP_REQ_MAGIC: lần khởi động tới phải ngủ ngay
static RTC_NOINIT_ATTR uint32_t g_sleep_timer_s;

static void sleep_via_restart(uint32_t timer_s)
{
    dlog_crumb("ngu sau (qua khoi dong lai)");
    dlog_flush();
    g_sleep_timer_s = timer_s;
    g_sleep_req = SLEEP_REQ_MAGIC;
    esp_restart();
}

// Gọi ĐẦU TIÊN trong setup(): nếu có yêu cầu ngủ thì ngủ luôn (chưa bật gì cả).
static void sleep_if_requested()
{
    if (esp_reset_reason() != ESP_RST_SW || g_sleep_req != SLEEP_REQ_MAGIC) { g_sleep_req = 0; return; }
    g_sleep_req = 0;
    pinMode(PIN_ECG_SDN, OUTPUT);
    power_deep_sleep(g_sleep_timer_s);
}

static void sleep_test()
{
    screen(true);                    // bật BLE như khi dùng thật
    dlog("SLEEPTEST: ngu 10 s qua khoi dong lai (ble=%d)", ble_connected());
    screen(false);
    sleep_via_restart(10);
}

static void go_sleep()
{
    if (net_portal_active()) net_portal_stop();
    screen(false);
    ppg_shutdown();
    ecg_acq_stop();
    g_sim = -1;
    ui_set_sim(false);
    dlog_flush();
    if (power_usb_present()) { enter(ST_SCREEN_OFF); return; }   // giữ USB cho máy tính
    uint32_t timer_s = MONITOR_ENABLED ? MONITOR_PERIOD_S : 0;
    if (g_radio_used) sleep_via_restart(timer_s);
    dlog_crumb("ngu sau");
    power_deep_sleep(timer_s);       // thức nền (đo PPG) không bật BLE/WiFi: ngủ thẳng
}

static void show_idle()
{
    screen(true);
    g_sim = -1;
    ui_set_sim(false);
    if (!g_ui_ok) return;
    char tbuf[8]; const char *ts = nullptr;
    time_t now = time(nullptr);
    if (now > 1700000000) {   // đã đồng bộ giờ
        struct tm tmv; localtime_r(&now, &tmv);
        strftime(tbuf, sizeof(tbuf), "%H:%M", &tmv);
        ts = tbuf;
    }
    bool usb = power_usb_present();
    int pct = usb ? 100 : power_battery_pct(power_battery_v());
#if FEATURE_BLE
    bool ble = ble_connected();
#else
    bool ble = false;
#endif
    ui_idle(ts, pct, usb, ble);
#if FEATURE_BLE
    ble_set_battery(pct);
#endif
}

// ---------- WiFi cài đặt / OTA ----------
static void open_portal()
{
    if (busy()) return;
    screen(true);
    if (!net_portal_start(g_ap_ssid, sizeof(g_ap_ssid), g_ap_pass, sizeof(g_ap_pass))) {
        show_message("Lỗi phát WiFi", nullptr, 3000);
        return;
    }
    if (g_ui_ok) ui_portal(g_ap_ssid, g_ap_pass);
    enter(ST_PORTAL);
}

static void wifi_saved()
{
    if (busy()) return;
    screen(true);
    if (g_ui_ok) ui_message("Đang thử WiFi...");
    bool ok = net_wifi_test(WIFI_CONNECT_TIMEOUT_MS);
    if (net_portal_active()) {
        if (g_ui_ok) { ui_message(ok ? "WiFi OK" : "Không vào được", ok ? "Đã lưu" : "Kiểm tra mật khẩu"); delay(2500);
                       ui_portal(g_ap_ssid, g_ap_pass); }
        g_state_t = millis();
    } else {
        show_message(ok ? "WiFi OK" : "Không vào được", ok ? "Đã lưu" : "Kiểm tra mật khẩu", 3000);
    }
}

static void do_ota(bool install)
{
    if (busy()) { net_status("ota_error", -1, "dang do"); return; }
    screen(true);
    if (g_ui_ok) ui_message(install ? "Đang cập nhật" : "Kiểm tra", install ? "Đừng tắt máy" : "bản cập nhật");
    char nv[16];
    OtaResult r = net_ota_run(install, nv, sizeof(nv));
    dlog("OTA ket qua=%d (%s) ban=%s", r, net_ota_err_text(r), nv);
    dlog_flush();
    if (r == OTA_INSTALLED) {
        if (g_ui_ok) ui_message("Cập nhật xong", "Khởi động lại...");
        delay(1500);
        ESP.restart();
    }
    char b[32];
    if (r == OTA_AVAILABLE) snprintf(b, sizeof(b), "Có bản %s", nv);
    show_message(net_ota_err_text(r), r == OTA_AVAILABLE ? b : nullptr, 4000);
}

static void serial_ota(bool install) { do_ota(install); }

// Firmware mới (sau OTA) đang chờ xác nhận: chỉ xác nhận khi phần cứng chính khởi động được.
static void confirm_firmware()
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(run, &st) != ESP_OK || st != ESP_OTA_IMG_PENDING_VERIFY) return;
    if (g_ui_ok) {
        esp_ota_mark_app_valid_cancel_rollback();
        dlog("OTA firmware %s khoi dong on -> da xac nhan", FW_VERSION);
    } else {
        dlog("OTA firmware %s loi OLED -> quay ve ban cu", FW_VERSION);
        dlog_flush();
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
    dlog_flush();
}

void setup()
{
    sleep_if_requested();           // xem sleep_via_restart()
    Serial.setTxTimeoutMs(0);       // bài học test phần cứng: không chặn khi chưa có máy tính
    Serial.setRxBufferSize(SERIAL_RX_BUF);   // mặc định 256 B -> rớt byte khi nhận khối replay 18 KB
    Serial.begin(SERIAL_BAUD);
    g_boot_count++;

    dlog_init();
    store_init();
    power_init();
    g_btn_ignore = digitalRead(PIN_BUTTON) == LOW;   // nút đang giữ = lần bấm đánh thức, bỏ qua
    ecg_acq_init();
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ_HZ);
    g_ui_ok = ui_init();
    bool ppg_ok = ppg_init();       // đặt MAX30102 về shutdown ngay
    net_set_status_cb(net_status);
    serial_cmd_init(g_buf, g_work, SerialHooks{serial_measure, serial_ppg, go_sleep, simulate, serial_ota, sleep_test});
    Serial.printf("{\"type\":\"boot\",\"fw\":\"%s\",\"boot\":%lu,\"oled\":%d,\"ppg\":%d,\"wake\":%d}\n",
                  FW_VERSION, (unsigned long)g_boot_count, g_ui_ok, ppg_ok, power_wake_reason());
    if (!g_ui_ok || !ppg_ok) dlog("LOI phan cung: oled=%d ppg=%d", g_ui_ok, ppg_ok);
    confirm_firmware();

    if (power_wake_reason() == WAKE_TIMER) {
        // Theo dõi nền: CPU 80 MHz, không bật BLE, màn hình chỉ bật nếu bất thường
        setCpuFrequencyMhz(80);
        screen(false);
        run_ppg_check(false);
    } else {
        dlog("THUC usb=%d usb_mv=%d vbat=%.2f", power_usb_present(), power_usb_mv(), power_battery_v());
        show_idle();
        enter(ST_IDLE);
    }
}

void loop()
{
    serial_cmd_poll();
#if FEATURE_BLE
    ble_poll();
#endif
    dlog_poll();
    BtnEvt btn = button_event();
    bool pressed = btn == BTN_SHORT;
    uint32_t el = millis() - g_state_t;

    switch (g_state) {
        case ST_IDLE:
            if (btn == BTN_LONG) open_portal();
            else if (pressed) start_measure();
            else if (el > UI_IDLE_MS) go_sleep();
            else { static uint32_t t = 0; if (millis() - t > 1000) { t = millis(); show_idle(); } }
            break;
        case ST_MEASURE:
            if (pressed) {
                ecg_acq_stop();
                dlog("DO huy bang nut");
                g_sim = -1; ui_set_sim(false);
                show_message("Đã huỷ đo", nullptr, 2000);
                break;
            }
            tick_measure();
            break;
        case ST_RESULT:
            if (pressed || el > UI_RESULT_MS) go_sleep();
            break;
        case ST_MESSAGE:
            if (pressed || el > g_msg_ms) { show_idle(); enter(ST_IDLE); }
            break;
        case ST_ALERT:
            if (pressed) start_measure();
            else if (el > UI_RESULT_MS) go_sleep();
            break;
        case ST_SCREEN_OFF:
            if (pressed) { show_idle(); enter(ST_IDLE); }
            else if (!power_usb_present()) go_sleep();
            break;
        case ST_PORTAL: {
            PortalEvent e = net_portal_poll();
            if (e == PORTAL_SAVED) wifi_saved();
            else if (e == PORTAL_OTA_REQ) do_ota(true);
            else if (e == PORTAL_TIMEOUT || pressed) {
                net_portal_stop();
                dlog("PORTAL dong (%s)", pressed ? "nut" : "het gio");
                show_idle(); enter(ST_IDLE);
            }
            break;
        }
    }
    delay(2);
}
