// =====================================================================
//  ble_srv.cpp – NimBLE-Arduino 2.x
//  Callback BLE chạy trong task của NimBLE -> chỉ ghi cờ/dữ liệu; phân tích làm trong loop().
// =====================================================================
#include "ble_srv.h"
#include <NimBLEDevice.h>
#include <sys/time.h>
#include "config.h"

static NimBLEServer *s_srv = nullptr;
static NimBLECharacteristic *c_bat, *c_hr, *c_ecg, *c_res, *c_cmd;
static volatile bool s_connected = false;
static volatile uint16_t s_conn = 0xFFFF;
static void (*s_start_measure)() = nullptr;
static float *s_buf = nullptr, *s_work = nullptr;

static volatile bool s_req_measure = false;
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
        }
    }
};

void ble_init(void (*start_measure)(), float *buf, float *work)
{
    if (s_inited) return;
    s_start_measure = start_measure; s_buf = buf; s_work = work;
    NimBLEDevice::init(BLE_DEVICE_NAME);
    NimBLEDevice::setMTU(247);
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

    bat->start(); hr->start(); svc->start();
    NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
    adv->setName(BLE_DEVICE_NAME);
    adv->addServiceUUID(NimBLEUUID((uint16_t)0x180D));
    adv->addServiceUUID(BLE_SVC_UUID);
    adv->start();
    s_inited = true;
}

bool ble_connected() { return s_connected; }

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
    if (s_req_measure) { s_req_measure = false; ble_stream_reset(); if (s_start_measure) s_start_measure(); }
    if (s_replay_ready) {
        s_replay_ready = false;
        int n = s_replay_got;
        s_replay_n = 0;
        analysis_run(s_buf, n, 0.0f, 0.0f, s_work, &s_res);
        ble_publish_result(s_res);
    }
}
