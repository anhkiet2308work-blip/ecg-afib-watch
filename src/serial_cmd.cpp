// serial_cmd.cpp – xem mô tả giao thức trong serial_cmd.h
#include "serial_cmd.h"
#include "dlog.h"
#include "power.h"
#include "store.h"
#include "sim_signals.h"
#include <sys/time.h>
#include "config.h"
#include "model_meta.h"
#include "ppg.h"

static float *s_buf = nullptr, *s_work = nullptr;
static SerialHooks s_hooks;
static bool s_stream = false;
static char s_line[64];
static int s_len = 0;
static AnalysisResult s_res;   // tĩnh: ~1.2 KB, không đặt trên stack

void serial_cmd_init(float *buf, float *work, const SerialHooks &hooks)
{
    s_buf = buf; s_work = work; s_hooks = hooks;
}

bool serial_stream_enabled() { return s_stream; }

void serial_print_result(const char *source, const AnalysisResult &r, float fs, uint32_t missed,
                         float lof, float sat)
{
    // %.9g: đủ chữ số để so khớp từng bit float với Python
    Serial.printf("{\"type\":\"result\",\"source\":\"%s\",\"label\":\"%s\",\"proba\":[%.9g,%.9g,%.9g,%.9g],",
                  source, analysis_label_name(r.label), r.proba[0], r.proba[1], r.proba[2], r.proba[3]);
    Serial.printf("\"features\":[");
    for (int i = 0; i < ECG_N_FEATURES; i++) Serial.printf("%s%.9g", i ? "," : "", r.dsp.features[i]);
    Serial.printf("],\"quality\":%lu,\"n_r\":%d,\"polarity\":%d,\"t_dsp_us\":%lu,\"t_model_us\":%lu,"
                  "\"fs\":%.3f,\"missed\":%lu,\"lead_off\":%.4f,\"sat\":%.4f}\n",
                  (unsigned long)r.dsp.quality, r.dsp.n_r, r.dsp.polarity, (unsigned long)r.t_dsp_us,
                  (unsigned long)r.t_model_us, fs, (unsigned long)missed, lof, sat);
}

// Đọc đúng len byte với timeout
static bool read_exact(uint8_t *dst, size_t len, uint32_t timeout_ms)
{
    size_t got = 0;
    uint32_t t = millis();
    while (got < len) {
        int a = Serial.available();
        if (a > 0) {
            got += Serial.readBytes(dst + got, min((size_t)a, len - got));
            t = millis();
        } else if (millis() - t > timeout_ms) {
            return false;
        } else {
            delay(1);
        }
    }
    return true;
}

static void cmd_replay(int n)
{
    if (n <= 0 || n > ECG_N_SAMPLES) {
        Serial.printf("{\"type\":\"error\",\"msg\":\"n phai trong 1..%d\"}\n", ECG_N_SAMPLES);
        return;
    }
    // Nhận int16 vào nửa sau của work (36 KB đủ chứa 2n byte), đổi sang float vào buf
    int16_t *tmp = (int16_t *)s_work;
    if (!read_exact((uint8_t *)tmp, (size_t)n * 2, REPLAY_TIMEOUT_MS)) {
        Serial.println("{\"type\":\"error\",\"msg\":\"het thoi gian nhan du lieu\"}");
        return;
    }
    for (int i = 0; i < n; i++) s_buf[i] = (float)tmp[i];
    analysis_run(s_buf, n, 0.0f, 0.0f, s_work, &s_res);
    serial_print_result("replay", s_res, 0, 0, 0, 0);
}

static void handle(char *line)
{
    if (!strcmp(line, "PING")) { Serial.println("PONG"); return; }
    if (!strcmp(line, "INFO")) {
        Serial.printf("{\"type\":\"info\",\"fw\":\"%s\",\"fs\":%d,\"n\":%d,\"af_threshold\":%.2f,\"features\":%d,"
                      "\"usb_mv\":%d,\"usb_thr\":%d,\"vbat\":%.2f}\n",
                      FW_VERSION, ECG_FS_HZ_FW, ECG_N_SAMPLES, AFIB_AF_THRESHOLD, ECG_N_FEATURES, power_usb_mv(),
                      USB_DET_MV_THRESH, power_battery_v());
        return;
    }
    if (!strncmp(line, "REPLAY ", 7)) { cmd_replay(atoi(line + 7)); return; }
    if (!strcmp(line, "MEASURE")) { if (s_hooks.start_measure) s_hooks.start_measure(); return; }
    if (!strncmp(line, "STREAM ", 7)) { s_stream = atoi(line + 7) != 0; Serial.println("OK"); return; }
    if (!strncmp(line, "TIME ", 5)) {
        struct timeval tv = {(time_t)atoll(line + 5), 0};
        settimeofday(&tv, nullptr);
        Serial.println("OK");
        return;
    }
    if (!strcmp(line, "PPG")) { if (s_hooks.run_ppg) s_hooks.run_ppg(); return; }
    if (!strcmp(line, "PPGRAW")) {   // dữ liệu IR thô lần đo PPG gần nhất, 25 mẫu/s
        int n = 0; const float *ir = ppg_last_raw(&n);
        Serial.printf("#PPGRAW n=%d fs=%d\n", n, PPG_SPS);
        for (int i = 0; i < n; i++) Serial.printf("%.0f\n", ir[i]);
        Serial.println("#END PPGRAW");
        return;
    }
    if (!strcmp(line, "CRASH")) {    // thử cơ chế ghi crash (dấu vết + core dump)
        dlog("THU CRASH theo lenh Serial");
        dlog_crumb("thu crash (lenh CRASH)");
        abort();
    }
    if (!strcmp(line, "SLEEPTEST")) { if (s_hooks.sleep_test) s_hooks.sleep_test(); return; }
    if (!strcmp(line, "SLEEP")) { if (s_hooks.sleep_now) s_hooks.sleep_now(); return; }
    if (!strcmp(line, "LOG")) {
        // HWCDC đặt TxTimeout=0 (không kẹt khi rút cáp) -> đầy bộ đệm là RỚT byte. Gửi khối lớn phải tự chờ chỗ trống.
        dlog_dump([](const uint8_t *d, size_t n, void *) {
            uint32_t t0 = millis();
            while (n) {
                int room = Serial.availableForWrite();
                if (room <= 0) { if (millis() - t0 > 2000) return; delay(1); continue; }
                size_t k = n < (size_t)room ? n : (size_t)room;
                Serial.write(d, k); d += k; n -= k; t0 = millis();
            }
        }, nullptr);
        Serial.printf("\n#END LOG %u\n", (unsigned)dlog_size());
        return;
    }
    if (!strcmp(line, "LOGCLR")) { dlog_clear(); Serial.println("OK"); return; }
    if (!strcmp(line, "SIM ?")) {
        for (int i = 0; i < SIM_N_SIGNALS; i++)
            Serial.printf("{\"type\":\"sim\",\"i\":%d,\"name\":\"%s\",\"record\":\"%s\",\"expected\":%d}\n", i,
                          SIM_SIGNALS[i].name, SIM_SIGNALS[i].record, SIM_SIGNALS[i].expected);
        return;
    }
    if (!strncmp(line, "SIM ", 4)) { if (s_hooks.simulate) s_hooks.simulate(atoi(line + 4)); return; }
    if (!strncmp(line, "OTA ", 4)) { if (s_hooks.ota) s_hooks.ota(atoi(line + 4) != 0); return; }
    if (!strncmp(line, "WIFI ", 5)) {
        char *tab = strchr(line + 5, '\t');
        if (!tab) { Serial.println("ERR WIFI <ssid><TAB><pass>"); return; }
        *tab = 0;
        store_wifi_set(line + 5, tab + 1);
        dlog("WIFI luu qua Serial ssid=%s", line + 5);
        Serial.println("OK");
        return;
    }
    Serial.printf("{\"type\":\"error\",\"msg\":\"lenh khong hop le: %s\"}\n", line);
}

void serial_cmd_poll()
{
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\r') continue;
        if (c == '\n') {
            s_line[s_len] = 0;
            if (s_len) handle(s_line);
            s_len = 0;
            return;   // REPLAY có thể đã đọc khối nhị phân; xử lý từng lệnh một
        }
        if (s_len < (int)sizeof(s_line) - 1) s_line[s_len++] = c;
    }
}
