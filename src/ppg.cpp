// =====================================================================
//  ppg.cpp – MAX30102 (I2C 0x57). Chế độ SpO2 (RED + IR), 100 sps, trung bình 4
//  -> 25 mẫu/s. Tìm nhịp: lọc thông dải đơn giản (trừ trung bình trượt) rồi tìm
//  đỉnh với chu kỳ trơ 300 ms. Chỉ dùng để SÀNG LỌC, không thay ECG.
// =====================================================================
#include "ppg.h"
#include <Wire.h>
#include <math.h>
#include "config.h"
#include "ppg_beats.h"

static_assert(PPG_SPS * 40 <= PPG_MAX_SAMPLES, "bo dem PPG");

static bool wr(uint8_t reg, uint8_t v)
{
    Wire.beginTransmission(ADDR_MAX30102);
    Wire.write(reg); Wire.write(v);
    return Wire.endTransmission() == 0;
}

static bool rd(uint8_t reg, uint8_t *v)
{
    Wire.beginTransmission(ADDR_MAX30102);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)ADDR_MAX30102, (uint8_t)1) != 1) return false;
    *v = Wire.read();
    return true;
}

static bool rd_sample(uint32_t *red, uint32_t *ir)
{
    Wire.beginTransmission(ADDR_MAX30102);
    Wire.write(0x07);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)ADDR_MAX30102, (uint8_t)6) != 6) return false;
    uint8_t b[6];
    for (int i = 0; i < 6; i++) b[i] = Wire.read();
    *red = (((uint32_t)b[0] << 16) | ((uint32_t)b[1] << 8) | b[2]) & 0x3FFFF;
    *ir  = (((uint32_t)b[3] << 16) | ((uint32_t)b[4] << 8) | b[5]) & 0x3FFFF;
    return true;
}

bool ppg_init()
{
    uint8_t id = 0;
    if (!rd(0xFF, &id) || id != 0x15) return false;
    ppg_shutdown();
    return true;
}

void ppg_shutdown() { wr(0x09, 0x80); }

static bool ppg_start()
{
    if (!wr(0x09, 0x40)) return false;       // reset mềm
    uint8_t m = 0x40; uint32_t t = millis();
    while ((m & 0x40) && millis() - t < 100) { rd(0x09, &m); delay(1); }
    uint8_t d;
    rd(0x00, &d); rd(0x01, &d);
    wr(0x02, 0x40);            // ngắt PPG_RDY
    wr(0x03, 0x00);
    wr(0x08, 0x50);            // SMP_AVE=4, FIFO rollover
    wr(0x0A, 0x27);            // ADC 4096 nA, 100 sps, PW 411 µs
    wr(0x0C, PPG_LED_MA_REG);  // LED đỏ
    wr(0x0D, PPG_LED_MA_REG);  // LED IR
    wr(0x04, 0); wr(0x05, 0); wr(0x06, 0);
    return wr(0x09, 0x03);     // SpO2 mode
}

#define PPG_MAX_N (PPG_SPS * 40)
static float s_ir[PPG_MAX_N];
static int s_ir_n = 0;

const float *ppg_last_raw(int *n) { *n = s_ir_n; return s_ir; }

PpgResult ppg_measure(int seconds, void (*cb)(uint32_t ir))
{
    PpgResult r = {};
    if (!ppg_start()) { ppg_shutdown(); return r; }
    int n = 0, target = seconds * PPG_SPS;
    if (target > PPG_MAX_N) target = PPG_MAX_N;
    uint32_t t0 = millis(), ir_sum = 0;
    while (n < target && millis() - t0 < (uint32_t)(seconds + 3) * 1000) {
        uint8_t w = 0, rp = 0;
        if (!rd(0x04, &w) || !rd(0x06, &rp)) break;
        uint8_t cnt = (w - rp) & 0x1F;
        for (uint8_t k = 0; k < cnt && n < target; k++) {
            uint32_t red, ir;
            if (!rd_sample(&red, &ir)) break;
            s_ir[n++] = (float)ir;
            ir_sum += ir / 1000;
            if (cb) cb(ir);
        }
        delay(20);
    }
    ppg_shutdown();
    s_ir_n = n;
    if (n < 5 * PPG_SPS) return r;
    r.ir_mean = (uint32_t)(ir_sum * 1000.0f / n);
    r.finger = r.ir_mean > PPG_FINGER_IR;
    if (!r.finger) return r;

    // Tìm nhịp: lib/watch_logic/src/ppg_beats.c (C thuần, có unit test native)
    static float work[2 * PPG_MAX_N];
    ppg_beats_t b;
    ppg_beats_analyze(s_ir, n, PPG_SPS, work, &b);
    r.n_beats = b.n_beats;
    r.hr_bpm = b.hr_bpm;
    r.ibi_cv = b.ibi_cv;
    r.ibi_rcv = b.ibi_rcv;
    r.art_s = b.art_s;
    r.by_slope = b.by_slope;
    r.amp = b.amp;
    r.ok = b.ok;
    return r;
}
