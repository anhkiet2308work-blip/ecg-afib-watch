// =====================================================================
//  main.cpp – Đồng hồ ECG phát hiện rung nhĩ (dự án KHKT, KHÔNG phải thiết bị y tế)
//
//  State machine:
//    IDLE ──nút──► (kiểm tra USB, pin) ──► SETTLE (3 s) ──► RECORD (30 s) ──► RESULT (10 s) ──► SLEEP
//      │                 │ USB: "Rút sạc để đo"   │ hở điện cực lâu: "Đặt ngón tay lên núm"
//      │                 └ pin yếu: "Pin yếu"     └ nút: huỷ
//      └ hết 10 s ──► SLEEP (deep sleep, thức bởi nút hoặc timer 10 phút để đo PPG)
//    Thức bởi timer ──► PPG 30 s ──► bất thường? ALERT (bật màn hình nhắc đo ECG) : SLEEP
//  Khi đang cắm USB: không ngủ sâu (để giữ cổng Serial cho replay/logger), chỉ tắt màn hình.
// =====================================================================
#include <Arduino.h>
#include <Wire.h>
#include <time.h>
#include "config.h"
#include "ecg_acq.h"
#include "ppg.h"
#include "ui.h"
#include "power.h"
#include "analysis.h"
#include "serial_cmd.h"
#include "watch_logic.h"
#if FEATURE_BLE
#include "ble_srv.h"
#endif

// Bộ đệm tĩnh (không cấp phát động): 9000 mẫu × 4 B = 36 KB mỗi bộ đệm
static float g_buf[ECG_N_SAMPLES];
static float g_work[ECG_N_SAMPLES];
static AnalysisResult g_res;

enum State : uint8_t { ST_IDLE, ST_MEASURE, ST_RESULT, ST_MESSAGE, ST_ALERT, ST_SCREEN_OFF };
static State g_state = ST_IDLE;
static uint32_t g_state_t = 0;      // thời điểm vào trạng thái
static uint32_t g_msg_ms = 0;       // thời gian hiện thông báo
static bool g_screen_on = false;
static bool g_ui_ok = false;
static uint32_t g_stream_idx = 0;

RTC_DATA_ATTR static uint32_t g_boot_count = 0;

static void enter(State s) { g_state = s; g_state_t = millis(); }

static void start_measure();

static void screen(bool on)
{
    if (g_ui_ok && on != g_screen_on) ui_power(on);
    g_screen_on = on;
#if FEATURE_BLE
    if (on) {
        if (getCpuFrequencyMhz() < 160) setCpuFrequencyMhz(240);
        ble_init(start_measure, g_buf, g_work);   // chỉ khởi tạo 1 lần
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

// ---------- Nút bấm (chống dội) ----------
static bool button_pressed()
{
    static int stable = HIGH, last_raw = HIGH;
    static uint32_t t_change = 0;
    int raw = digitalRead(PIN_BUTTON);
    if (raw != last_raw) { last_raw = raw; t_change = millis(); }
    if (millis() - t_change >= BTN_DEBOUNCE_MS && raw != stable) {
        stable = raw;
        if (stable == LOW) return true;
    }
    return false;
}

// ---------- Đo ECG ----------
static void start_measure()
{
    bool usb = power_usb_present();
    float vbat = power_battery_v();
#if DEV_ALLOW_USB_MEASURE
    // CHỈ bản dev (env supermini_dev): cho đo qua cáp để logger.py ghi qua Serial.
    // Bắt buộc laptop chạy PIN, rút sạc laptop. Bản chính thức luôn từ chối khi cắm USB.
    usb = false;
    if (vbat < WL_VBAT_MIN_V) vbat = WL_VBAT_MIN_V;
#endif
    switch (wl_check_start(usb, vbat)) {
        case WL_START_REFUSE_USB:   show_message("Rút sạc để đo", nullptr, 3000); return;
        case WL_START_LOW_BATTERY:  show_message("Pin yếu", "Hãy sạc pin", 3000); return;
        default: break;
    }
    screen(true);
    g_stream_idx = 0;
    ecg_acq_start(g_buf);
#if FEATURE_BLE
    ble_stream_reset();
#endif
    Serial.println("{\"type\":\"measure\",\"state\":\"start\"}");
    enter(ST_MEASURE);
}

// Lệnh MEASURE qua Serial đi qua đúng kiểm tra an toàn như nút bấm
static void serial_measure() { start_measure(); }

static void finish_measure()
{
    EcgAcqStatus st = ecg_acq_status();
    ecg_acq_stop();
    float lof = st.n ? (float)st.lead_off / st.n : 1.0f;
    float sat = st.n ? (float)st.saturated / st.n : 1.0f;
    if (g_ui_ok) ui_message("Đang phân tích...");
    analysis_run(g_buf, (int)st.n, lof, sat, g_work, &g_res);
    serial_print_result("device", g_res, st.fs_measured, st.missed, lof, sat);
#if FEATURE_BLE
    ble_publish_result(g_res);
#endif
    if (g_ui_ok) ui_result(g_res.label, g_res.dsp.features[F_HR], g_res.proba[1]);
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

    // Hở điện cực quá lâu khi đang ghi -> huỷ (không đoán bừa)
    if (st.phase == ACQ_RECORD && st.lead_off_run_ms > ECG_LEAD_OFF_ABORT_MS) {
        ecg_acq_stop();
        show_message("Đặt ngón tay", "lên núm", 4000);
        return;
    }
    static uint32_t last_draw = 0;
    if (g_ui_ok && millis() - last_draw >= 1000 / UI_FPS) {
        last_draw = millis();
        static float wave[256];
        int n = ecg_acq_display(wave, 256);
        bool settle = st.phase == ACQ_SETTLE;
        uint32_t el = millis() - g_state_t;
        int left = settle ? (int)((ECG_SETTLE_MS - (int)min(el, (uint32_t)ECG_SETTLE_MS)) / 1000 + 1)
                          : (int)(ECG_N_SAMPLES - st.n) / ECG_FS_HZ_FW;
        ui_measure(wave, n, left, settle, st.lead_off_now);
    }
}

// ---------- PPG theo dõi ----------
static void run_ppg_check(bool interactive)
{
    if (interactive) { screen(true); if (g_ui_ok) ui_message("Đo PPG 30 s", "Giữ yên tay"); }
    PpgResult r = ppg_measure(PPG_MEASURE_S);
    Serial.printf("{\"type\":\"ppg\",\"ok\":%d,\"finger\":%d,\"beats\":%d,\"hr\":%.1f,\"cv\":%.3f}\n",
                  r.ok, r.finger, r.n_beats, r.hr_bpm, r.ibi_cv);
#if FEATURE_BLE
    if (r.ok) ble_publish_hr(r.hr_bpm);
#endif
    if (r.ok && wl_ppg_alert(r.hr_bpm, r.ibi_cv, r.n_beats)) {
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

static void go_sleep()
{
    screen(false);
    ppg_shutdown();
    ecg_acq_stop();
    if (power_usb_present()) { enter(ST_SCREEN_OFF); return; }   // giữ USB cho máy tính
    Serial.flush();
    power_deep_sleep(MONITOR_ENABLED ? MONITOR_PERIOD_S : 0);
}

static void show_idle()
{
    screen(true);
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

void setup()
{
    Serial.setTxTimeoutMs(0);       // bài học test phần cứng: không chặn khi chưa có máy tính
    Serial.begin(SERIAL_BAUD);
    g_boot_count++;

    power_init();
    ecg_acq_init();
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ_HZ);
    g_ui_ok = ui_init();
    bool ppg_ok = ppg_init();       // đặt MAX30102 về shutdown ngay
    serial_cmd_init(g_buf, g_work, SerialHooks{serial_measure, serial_ppg, go_sleep});
    Serial.printf("{\"type\":\"boot\",\"fw\":\"%s\",\"boot\":%lu,\"oled\":%d,\"ppg\":%d,\"wake\":%d}\n",
                  FW_VERSION, (unsigned long)g_boot_count, g_ui_ok, ppg_ok, power_wake_reason());

    if (power_wake_reason() == WAKE_TIMER) {
        // Theo dõi nền: CPU 80 MHz, không bật BLE, màn hình chỉ bật nếu bất thường
        setCpuFrequencyMhz(80);
        screen(false);
        run_ppg_check(false);
    } else {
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
    bool pressed = button_pressed();
    uint32_t el = millis() - g_state_t;

    switch (g_state) {
        case ST_IDLE:
            if (pressed) start_measure();
            else if (el > UI_IDLE_MS) go_sleep();
            else { static uint32_t t = 0; if (millis() - t > 1000) { t = millis(); show_idle(); } }
            break;
        case ST_MEASURE:
            if (pressed) { ecg_acq_stop(); show_message("Đã huỷ đo", nullptr, 2000); break; }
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
    }
    delay(2);
}
