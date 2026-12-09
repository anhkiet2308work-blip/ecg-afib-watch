/* Unit test cho lib/ecg_dsp – chạy trên máy tính: pio test -e native */
#include <math.h>
#include <string.h>
#include <unity.h>
#include "ecg_dsp.h"

#define FS ECG_FS_HZ
#define N  (30 * FS)
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float x[N], filt[N], work[N];
static ecg_result_t res;

void setUp(void) {}
void tearDown(void) {}

/* ECG giả lập: mỗi nhịp là một xung Gauss hẹp (QRS ~ 20 ms) + sóng T rộng, cộng mức DC */
static void synth(const float *beat_t, int nb, float dc, float noise50)
{
    for (int k = 0; k < N; k++) {
        float t = (float)k / FS, v = dc;
        for (int b = 0; b < nb; b++) {
            float d = t - beat_t[b];
            v += expf(-d * d / (2 * 0.010f * 0.010f));                   /* QRS */
            float dt = d - 0.25f;
            v += 0.25f * expf(-dt * dt / (2 * 0.040f * 0.040f));         /* sóng T */
        }
        v += noise50 * sinf(2.0f * (float)M_PI * 50.0f * t);
        x[k] = v;
    }
}

static int regular_beats(float *bt, float rr)
{
    int n = 0;
    for (float t = 0.5f; t < 29.6f && n < ECG_MAX_BEATS; t += rr) bt[n++] = t;
    return n;
}

/* --- Bộ lọc --- */
void test_filter_removes_dc(void)
{
    ecg_filter_t f;
    ecg_filter_init(&f, 1650.0f);
    float y = 0;
    for (int k = 0; k < 5 * FS; k++) y = ecg_filter_step(&f, 1650.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.0f, y);   /* mức DC 1650 mV bị loại hoàn toàn */
}

void test_filter_notch_50hz(void)
{
    ecg_filter_t f;
    ecg_filter_init(&f, 0.0f);
    float peak = 0;
    for (int k = 0; k < 10 * FS; k++) {
        float y = ecg_filter_step(&f, sinf(2.0f * (float)M_PI * 50.0f * k / FS));
        if (k > 5 * FS && fabsf(y) > peak) peak = fabsf(y);
    }
    TEST_ASSERT_LESS_THAN_FLOAT(0.01f, peak);    /* 50 Hz giảm > 40 dB */
}

void test_filter_passes_10hz(void)
{
    ecg_filter_t f;
    ecg_filter_init(&f, 0.0f);
    float peak = 0;
    for (int k = 0; k < 10 * FS; k++) {
        float y = ecg_filter_step(&f, sinf(2.0f * (float)M_PI * 10.0f * k / FS));
        if (k > 5 * FS && fabsf(y) > peak) peak = fabsf(y);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.0f, peak); /* dải thông giữ nguyên biên độ */
}

/* --- Pan–Tompkins --- */
void test_detect_regular_75bpm(void)
{
    float bt[ECG_MAX_BEATS];
    int nb = regular_beats(bt, 0.8f);
    synth(bt, nb, 1650.0f, 0.0f);
    ecg_analyze(x, N, 0, 0, filt, work, &res);
    TEST_ASSERT_EQUAL_INT(nb, res.n_r);
    for (int i = 0; i < nb; i++)
        TEST_ASSERT_INT_WITHIN(6, (int)(bt[i] * FS + 0.5f), res.r_idx[i]);   /* ±20 ms */
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 75.0f, res.features[F_HR]);
    TEST_ASSERT_EQUAL_UINT32(ECG_Q_OK, res.quality);
}

void test_detect_negative_polarity(void)
{
    float bt[ECG_MAX_BEATS];
    int nb = regular_beats(bt, 1.0f);
    synth(bt, nb, 0.0f, 0.0f);
    for (int k = 0; k < N; k++) x[k] = -x[k];   /* đảo cực (tay bắt chéo) */
    ecg_analyze(x, N, 0, 0, filt, work, &res);
    TEST_ASSERT_EQUAL_INT(nb, res.n_r);
    TEST_ASSERT_EQUAL_INT(-1, res.polarity);
}

void test_detect_with_50hz_noise(void)
{
    float bt[ECG_MAX_BEATS];
    int nb = regular_beats(bt, 0.75f);
    synth(bt, nb, 0.0f, 0.5f);                  /* nhiễu 50 Hz = 50% biên độ QRS */
    ecg_analyze(x, N, 0, 0, filt, work, &res);
    TEST_ASSERT_EQUAL_INT(nb, res.n_r);
}

/* --- Đặc trưng --- */
void test_features_known_rr(void)
{
    /* RR xen kẽ 0.8 / 1.0 s: biết trước đáp án */
    int r[41];
    r[0] = 100;
    for (int i = 1; i < 41; i++) r[i] = r[i - 1] + ((i % 2) ? 240 : 300);
    float f[ECG_N_FEATURES];
    ecg_compute_features(r, 41, 1.0f, f);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.9f, f[F_MEAN_RR]);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.1f, f[F_SDNN]);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.2f, f[F_RMSSD]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.0f, f[F_PNN50]);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.1f / 0.9f, f[F_CV]);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, f[F_SHANNON]);   /* 2 bin bằng nhau = 1 bit */
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.1f, f[F_MAD]);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 60.0f / 0.9f, f[F_HR]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.0f, f[F_DRR_REL]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, f[F_SAMPEN]);    /* chuỗi tuần hoàn hoàn hảo */
    TEST_ASSERT_EQUAL_FLOAT(41.0f, f[F_N_BEATS]);
}

void test_features_irregular_higher_than_regular(void)
{
    /* RR ngẫu nhiên (giả AF) phải có SDNN, RMSSD, entropy cao hơn nhịp đều */
    int reg[40], irr[40];
    unsigned s = 12345;
    reg[0] = irr[0] = 50;
    for (int i = 1; i < 40; i++) {
        s = s * 1103515245u + 12345u;
        reg[i] = reg[i - 1] + 240 + (int)((s >> 16) % 3);          /* đều: ±1 mẫu */
        irr[i] = irr[i - 1] + 150 + (int)((s >> 16) % 200);        /* 0.5–1.17 s */
    }
    float fr[ECG_N_FEATURES], fi[ECG_N_FEATURES];
    ecg_compute_features(reg, 40, 1.0f, fr);
    ecg_compute_features(irr, 40, 1.0f, fi);
    TEST_ASSERT_GREATER_THAN_FLOAT(fr[F_SDNN] * 5, fi[F_SDNN]);
    TEST_ASSERT_GREATER_THAN_FLOAT(fr[F_RMSSD] * 5, fi[F_RMSSD]);
    TEST_ASSERT_GREATER_THAN_FLOAT(fr[F_SHANNON], fi[F_SHANNON]);
    TEST_ASSERT_GREATER_THAN_FLOAT(0.5f, fi[F_PNN50]);
}

void test_features_too_few_beats(void)
{
    int r[4] = {0, 300, 600, 900};
    float f[ECG_N_FEATURES];
    ecg_compute_features(r, 4, 1.0f, f);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, f[F_HR]);       /* < 5 RR: không tính, trả 0 */
    TEST_ASSERT_EQUAL_FLOAT(4.0f, f[F_N_BEATS]);
}

/* --- Chất lượng --- */
void test_quality_flat_signal(void)
{
    for (int k = 0; k < N; k++) x[k] = 1650.0f;
    ecg_analyze(x, N, 0, 0, filt, work, &res);
    TEST_ASSERT_TRUE(res.quality & ECG_Q_TOO_FEW_BEATS);
}

void test_quality_lead_off_and_saturation(void)
{
    float bt[ECG_MAX_BEATS];
    int nb = regular_beats(bt, 0.8f);
    synth(bt, nb, 0.0f, 0.0f);
    ecg_analyze(x, N, 0.5f, 0.3f, filt, work, &res);
    TEST_ASSERT_TRUE(res.quality & ECG_Q_LEAD_OFF);
    TEST_ASSERT_TRUE(res.quality & ECG_Q_SATURATED);
}

void test_quality_noise_low_sqi(void)
{
    unsigned s = 1;
    for (int k = 0; k < N; k++) { s = s * 1103515245u + 12345u; x[k] = (float)((s >> 16) & 0x7FFF) / 32768.0f; }
    ecg_analyze(x, N, 0, 0, filt, work, &res);
    TEST_ASSERT_TRUE(res.quality != ECG_Q_OK);   /* nhiễu trắng không được coi là tín hiệu tốt */
}

void test_in_place_filter(void)
{
    float bt[ECG_MAX_BEATS];
    int nb = regular_beats(bt, 0.8f);
    synth(bt, nb, 1650.0f, 0.0f);
    ecg_analyze(x, N, 0, 0, x, work, &res);     /* filt trùng x */
    TEST_ASSERT_EQUAL_INT(nb, res.n_r);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_filter_removes_dc);
    RUN_TEST(test_filter_notch_50hz);
    RUN_TEST(test_filter_passes_10hz);
    RUN_TEST(test_detect_regular_75bpm);
    RUN_TEST(test_detect_negative_polarity);
    RUN_TEST(test_detect_with_50hz_noise);
    RUN_TEST(test_features_known_rr);
    RUN_TEST(test_features_irregular_higher_than_regular);
    RUN_TEST(test_features_too_few_beats);
    RUN_TEST(test_quality_flat_signal);
    RUN_TEST(test_quality_lead_off_and_saturation);
    RUN_TEST(test_quality_noise_low_sqi);
    RUN_TEST(test_in_place_filter);
    return UNITY_END();
}
