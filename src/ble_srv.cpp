// =====================================================================
//  ble_srv.cpp – NimBLE-Arduino 2.x
//  Callback BLE chạy trong task của NimBLE -> chỉ ghi cờ/dữ liệu; phân tích làm trong loop().
// =====================================================================
#include "ble_srv.h"
#include <NimBLEDevice.h>
#include <sys/time.h>
#include "config.h"
#include "store.h"
#include "dlog.h"

static NimBLEServer *s_srv = nullptr;
static NimBLECharacteristic *c_bat, *c_hr, *c_ecg, *c_res, *c_cmd, *c_status, *c_hist, *c_wifi, *c_log;
static volatile bool s_connected = false;
static volatile uint16_t s_conn = 0xFFFF;
static BleHooks s_hooks = {};
static float *s_buf = nullptr, *s_work = nullptr;

static volatile bool s_req_measure = false;
static volatile bool s_req_portal = false, s_req_hist = false, s_req_hist_clear = false;
static volatile bool s_req_ppg = false, s_req_wifi_forget = false, s_req_log = false, s_req_log_clear = false;
static volatile int s_req_sim = -1;
static volatile int8_t s_req_ota = -1;      // -1 không, 0 kiểm tra, 1 cài
static volatile bool s_wifi_pending = false;
static char s_wifi_ssid[33], s_wifi_pass[65];
static volatile int  s_replay_n = 0;        // số mẫu replay mong đợi
static volatile int  s_replay_got = 0;
static volatile bool s_replay_ready = false;
static uint32_t s_stream_sent = 0;
static uint16_t s_seq = 0;
static AnalysisResult s_res;
static bool s_inited = false;   // BLE chỉ bật khi màn hình sáng (không bật khi thức dậy đo PPG nền)

class SrvCb : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer *, NimBLEConnInfo &info) override {
        s_connected = true; s_conn = info.getConnHandle();
    }
    void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int) override {
        s_connected = false; s_conn = 0xFFFF;
        NimBLEDevice::startAdvertising();
    }
};

class CmdCb : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
        NimBLEAttValue v = c->getValue();
        const uint8_t *d = v.data();
        size_t len = v.size();
        if (len < 1) return;
        switch (d[0]) {
            case 0x01: s_req_measure = true; break;
            case 0x02:   // bắt đầu replay: u16 n
                if (len >= 3) {
                    int n = d[1] | (d[2] << 8);
                    s_replay_n = (n > 0 && n <= ECG_N_SAMPLES) ? n : 0;
                    s_replay_got = 0; s_replay_ready = false;
                }
                break;
            case 0x03:   // dữ liệu replay: i16 × m
                for (size_t i = 1; i + 1 < len && s_replay_got < s_replay_n; i += 2)
                    s_buf[s_replay_got++] = (float)(int16_t)(d[i] | (d[i + 1] << 8));
                if (s_replay_n && s_replay_got >= s_replay_n) s_replay_ready = true;
                break;
            case 0x04:   // đặt giờ
                if (len >= 5) {
                    struct timeval tv = {(time_t)(d[1] | (d[2] << 8) | (d[3] << 16) | ((uint32_t)d[4] << 24)), 0};
                    settimeofday(&tv, nullptr);
                }
                break;
            case 0x05: s_req_portal = true; break;
            case 0x07: s_req_ota = (len >= 2 && d[1]) ? 1 : 0; break;
            case 0x08: s_req_hist = true; break;
            case 0x09: s_req_hist_clear = true; break;
            case 0x0A: s_req_ppg = true; break;
            case 0x0B: s_req_wifi_forget = true; break;
            case 0x0C: s_req_log = true; break;
            case 0x0D: s_req_log_clear = true; break;
            case 0x0E: if (len >= 2) s_req_sim = d[1]; break;
        }
    }
};

// Ghi WiFi: chỉ nhận khi liên kết đã mã hoá (WRITE_ENC); kiểm độ dài rồi giao cho loop()
class WifiCb : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
        NimBLEAttValue v = c->getValue();
        const uint8_t *d = v.data();
        size_t len = v.size();
        if (len < 2) return;
        size_t ls = d[0];
        if (ls < 1 || ls > 32 || 1 + ls + 1 > len) return;
        size_t lp = d[1 + ls];
        if (lp > 64 || (lp > 0 && lp < 8) || 2 + ls + lp != len) return;
        memcpy(s_wifi_ssid, d + 1, ls); s_wifi_ssid[ls] = 0;
        memcpy(s_wifi_pass, d + 2 + ls, lp); s_wifi_pass[lp] = 0;
        s_wifi_pending = true;
    }
};

void ble_init(const BleHooks &hooks, float *buf, float *work)
{
    if (s_inited) return;
    s_hooks = hooks; s_buf = buf; s_work = work;
    NimBLEDevice::init(BLE_DEVICE_NAME);
    NimBLEDevice::setMTU(247);
    // Ghép đôi "Just Works" + LE Secure Connections + lưu khoá (bond): đủ chống nghe lén mật khẩu WiFi
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
    s_srv = NimBLEDevice::createServer();
    s_srv->setCallbacks(new SrvCb());

    NimBLEService *bat = s_srv->createService(NimBLEUUID((uint16_t)0x180F));
    c_bat = bat->createCharacteristic(NimBLEUUID((uint16_t)0x2A19), NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    uint8_t p = 100; c_bat->setValue(&p, 1);

    NimBLEService *hr = s_srv->createService(NimBLEUUID((uint16_t)0x180D));
    c_hr = hr->createCharacteristic(NimBLEUUID((uint16_t)0x2A37), NIMBLE_PROPERTY::NOTIFY);

    NimBLEService *svc = s_srv->createService(BLE_SVC_UUID);
    c_ecg = svc->createCharacteristic(BLE_ECG_UUID, NIMBLE_PROPERTY::NOTIFY);
    c_res = svc->createCharacteristic(BLE_RESULT_UUID, NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ);
    c_cmd = svc->createCharacteristic(BLE_CMD_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    c_cmd->setCallbacks(new CmdCb());
    c_status = svc->createCharacteristic(BLE_STATUS_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    c_status->setValue("{\"fw\":\"" FW_VERSION "\"}");
    c_hist = svc->createCharacteristic(BLE_HIST_UUID, NIMBLE_PROPERTY::NOTIFY);
    c_wifi = svc->createCharacteristic(BLE_WIFI_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC);
    c_wifi->setCallbacks(new WifiCb());
    c_log = svc->createCharacteristic(BLE_LOG_UUID, NIMBLE_PROPERTY::NOTIFY);

    // NimBLE 2.x: dịch vụ tự chạy khi server bắt đầu quảng bá (không cần start())
    NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
    adv->setName(BLE_DEVICE_NAME);
    adv->addServiceUUID(NimBLEUUID((uint16_t)0x180D));
    adv->addServiceUUID(BLE_SVC_UUID);
    adv->start();
    s_inited = true;
}

bool ble_connected() { return s_connected; }

// Tắt BLE sạch sẽ trước khi ngủ sâu: ngủ sâu khi điện thoại còn kết nối có thể làm treo (nghi
// nguyên nhân CRASH task watchdog 09/12 12:16). Ngắt kết nối, dừng quảng bá, tắt stack + controller.
void ble_shutdown()
{
    if (!s_inited) return;
    dlog_crumb("ble_shutdown: ngat ket noi");
    if (s_srv) for (uint16_t h : s_srv->getPeerDevices()) s_srv->disconnect(h);
    NimBLEDevice::getAdvertising()->stop();
    uint32_t t0 = millis();
    while (s_connected && millis() - t0 < 500) delay(10);
    dlog_crumb("ble_shutdown: deinit");
    NimBLEDevice::deinit(true);
    s_inited = false; s_connected = false; s_srv = nullptr;
    dlog_crumb("ble_shutdown: xong");
}

void ble_status(const char *json)
{
    if (!s_inited) return;
    c_status->setValue((const uint8_t *)json, strlen(json));
    if (s_connected) c_status->notify();
}

// Gửi nhật ký: cắt thành gói vừa MTU, mỗi gói [u16 seq][văn bản]
struct LogTx { uint16_t seq; uint32_t total; uint8_t pk[244]; size_t fill; size_t cap; };
static void log_send_pk(LogTx *t)
{
    if (!t->fill) return;
    t->pk[0] = t->seq & 0xFF; t->pk[1] = t->seq >> 8; t->seq++;
    c_log->setValue(t->pk, 2 + t->fill); c_log->notify();
    t->fill = 0;
    delay(8);
}
static void log_sink(const uint8_t *d, size_t n, void *ctx)
{
    LogTx *t = (LogTx *)ctx;
    while (n && s_connected) {
        size_t k = min(n, t->cap - t->fill);
        memcpy(t->pk + 2 + t->fill, d, k);
        t->fill += k; d += k; n -= k; t->total += k;
        if (t->fill == t->cap) log_send_pk(t);
    }
}
static void send_log()
{
    static LogTx t;
    uint16_t mtu = s_srv->getPeerMTU(s_conn);
    t.seq = 0; t.total = 0; t.fill = 0;
    t.cap = (mtu > 10 ? mtu - 3 - 2 : 18);
    if (t.cap > sizeof(t.pk) - 2) t.cap = sizeof(t.pk) - 2;
    dlog_dump(log_sink, &t);
    log_send_pk(&t);
    uint8_t end[6] = {0xFF, 0xFF, (uint8_t)t.total, (uint8_t)(t.total >> 8), (uint8_t)(t.total >> 16),
                      (uint8_t)(t.total >> 24)};
    c_log->setValue(end, 6); c_log->notify();
}

// Gửi lịch sử: mỗi bản ghi 1 notify; nghỉ ngắn để không tràn hàng đợi của NimBLE
static void send_history()
{
    static HistEcg e[HIST_ECG_N];
    static HistPpg p[HIST_PPG_N];
    int ne = store_get_ecg(e, HIST_ECG_N), np = store_get_ppg(p, HIST_PPG_N);
    uint8_t pk[3 + sizeof(HistEcg)];
    for (int i = 0; i < ne && s_connected; i++) {
        pk[0] = 1; pk[1] = i & 0xFF; pk[2] = i >> 8;
        memcpy(pk + 3, &e[i], sizeof(HistEcg));
        c_hist->setValue(pk, 3 + sizeof(HistEcg)); c_hist->notify(); delay(8);
    }
    for (int i = 0; i < np && s_connected; i++) {
        pk[0] = 2; pk[1] = i & 0xFF; pk[2] = i >> 8;
        memcpy(pk + 3, &p[i], sizeof(HistPpg));
        c_hist->setValue(pk, 3 + sizeof(HistPpg)); c_hist->notify(); delay(8);
    }
    uint8_t end[5] = {0xFF, (uint8_t)(ne & 0xFF), (uint8_t)(ne >> 8), (uint8_t)(np & 0xFF), (uint8_t)(np >> 8)};
    c_hist->setValue(end, 5); c_hist->notify();
}

void ble_set_battery(int pct)
{
    if (!s_inited) return;
    uint8_t p = (uint8_t)constrain(pct, 0, 100);
    c_bat->setValue(&p, 1);
    if (s_connected) c_bat->notify();
}

void ble_publish_hr(float bpm)
{
    if (!s_inited) return;
    uint8_t v[2] = {0x00, (uint8_t)constrain((int)(bpm + 0.5f), 0, 255)};   // flags: uint8 bpm
    c_hr->setValue(v, 2);
    if (s_connected) c_hr->notify();
}

void ble_publish_result(const AnalysisResult &r)
{
    if (!s_inited) return;
    BleResultPacket pk;
    pk.version = 1;
    pk.label = (uint8_t)r.label;
    pk.n_r = (uint16_t)r.dsp.n_r;
    pk.quality = r.dsp.quality;
    for (int i = 0; i < 4; i++) pk.proba[i] = r.proba[i];
    for (int i = 0; i < 12; i++) pk.features[i] = r.dsp.features[i];
    pk.t_model_us = r.t_model_us;
    c_res->setValue((uint8_t *)&pk, sizeof(pk));
    if (s_connected) c_res->notify();
    if (r.label != 3 && r.dsp.features[F_HR] > 0) ble_publish_hr(r.dsp.features[F_HR]);
}

void ble_stream_reset() { s_stream_sent = 0; s_seq = 0; }

void ble_stream_samples(const float *buf, uint32_t n)
{
    if (!s_inited || !s_connected) { s_stream_sent = n; return; }
    if (n < s_stream_sent) s_stream_sent = 0;
    uint16_t mtu = s_srv->getPeerMTU(s_conn);
    int k = (mtu > 5 ? (mtu - 3 - 2) / 2 : 9);
    if (k > 60) k = 60;
    if (k < 1) k = 1;
    uint8_t pkt[2 + 2 * 60];
    while (n - s_stream_sent >= (uint32_t)k) {
        pkt[0] = s_seq & 0xFF; pkt[1] = s_seq >> 8; s_seq++;
        for (int i = 0; i < k; i++) {
            int16_t v = (int16_t)buf[s_stream_sent + i];
            pkt[2 + 2 * i] = v & 0xFF; pkt[3 + 2 * i] = (uint16_t)v >> 8;
        }
        c_ecg->setValue(pkt, 2 + 2 * k);
        c_ecg->notify();
        s_stream_sent += k;
    }
}

void ble_poll()
{
    if (!s_inited) return;
    if (s_req_measure) { s_req_measure = false; ble_stream_reset(); if (s_hooks.start_measure) s_hooks.start_measure(); }
    if (s_wifi_pending) {
        s_wifi_pending = false;
        store_wifi_set(s_wifi_ssid, s_wifi_pass);
        memset(s_wifi_pass, 0, sizeof(s_wifi_pass));
        if (s_hooks.wifi_saved) s_hooks.wifi_saved();
    }
    if (s_req_wifi_forget) { s_req_wifi_forget = false; store_wifi_clear(); ble_status("{\"stage\":\"wifi_forgot\"}"); }
    if (s_req_portal) { s_req_portal = false; if (s_hooks.open_portal) s_hooks.open_portal(); }
    if (s_req_ota >= 0) { bool inst = s_req_ota == 1; s_req_ota = -1; if (s_hooks.ota) s_hooks.ota(inst); }
    if (s_req_ppg) { s_req_ppg = false; if (s_hooks.ppg_now) s_hooks.ppg_now(); }
    if (s_req_hist_clear) { s_req_hist_clear = false; store_clear_history(); }
    if (s_req_hist) { s_req_hist = false; send_history(); }
    if (s_req_log_clear) { s_req_log_clear = false; dlog_clear(); }
    if (s_req_log) { s_req_log = false; send_log(); }
    if (s_req_sim >= 0) { int i = s_req_sim; s_req_sim = -1; if (s_hooks.simulate) s_hooks.simulate(i); }
    if (s_replay_ready) {
        s_replay_ready = false;
        int n = s_replay_got;
        s_replay_n = 0;
        analysis_run(s_buf, n, 0.0f, 0.0f, s_work, &s_res);
        ble_publish_result(s_res);
    }
}
