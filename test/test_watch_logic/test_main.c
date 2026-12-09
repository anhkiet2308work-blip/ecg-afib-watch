/* Unit test luật an toàn (yêu cầu bắt buộc 7) – pio test -e native */
#include <math.h>
#include <unity.h>
#include "watch_logic.h"
#include "ppg_beats.h"

void setUp(void) {}
void tearDown(void) {}

#define GATE 0x2Fu

/* --- 7a. Cắm USB -> từ chối đo --- */
void test_refuse_when_usb_present(void)
{
    TEST_ASSERT_EQUAL(WL_START_REFUSE_USB, wl_check_start(1, 4.0f));
    TEST_ASSERT_EQUAL(WL_START_REFUSE_USB, wl_check_start(1, 3.0f));  /* USB ưu tiên hơn pin yếu */
}

/* --- 7b. Pin < 3.4 V -> không đo --- */
void test_low_battery(void)
{
    TEST_ASSERT_EQUAL(WL_START_LOW_BATTERY, wl_check_start(0, 3.39f));
    TEST_ASSERT_EQUAL(WL_START_LOW_BATTERY, wl_check_start(0, 0.0f));
    TEST_ASSERT_EQUAL(WL_START_LOW_BATTERY, wl_check_start(0, NAN));
    TEST_ASSERT_EQUAL(WL_START_OK, wl_check_start(0, 3.40f));
    TEST_ASSERT_EQUAL(WL_START_OK, wl_check_start(0, 4.10f));
}

/* --- 7c. Tín hiệu xấu / điện cực hở -> chỉ "Đo lại", kể cả khi model rất chắc AF --- */
void test_bad_quality_never_labels(void)
{
    const float sure_af[4] = {0.0f, 1.0f, 0.0f, 0.0f};
    const uint32_t flags[] = {1u, 2u, 4u, 8u, 32u};   /* lead_off, saturated, few, many, low_sqi */
    for (unsigned i = 0; i < sizeof(flags) / sizeof(flags[0]); i++)
        TEST_ASSERT_EQUAL(WL_LABEL_RETRY, wl_decide(sure_af, flags[i], GATE, 0.3f));
}

void test_noise_class_gives_retry(void)
{
    const float p[4] = {0.1f, 0.1f, 0.1f, 0.7f};
    TEST_ASSERT_EQUAL(WL_LABEL_RETRY, wl_decide(p, 0, GATE, 0.5f));
}

void test_af_threshold(void)
{
    const float p[4] = {0.55f, 0.35f, 0.10f, 0.0f};
    TEST_ASSERT_EQUAL(WL_LABEL_AF, wl_decide(p, 0, GATE, 0.35f));      /* đạt ngưỡng (>=) */
    TEST_ASSERT_EQUAL(WL_LABEL_NORMAL, wl_decide(p, 0, GATE, 0.36f));
}

void test_other_and_normal(void)
{
    const float o[4] = {0.3f, 0.1f, 0.6f, 0.0f};
    const float n[4] = {0.8f, 0.1f, 0.1f, 0.0f};
    TEST_ASSERT_EQUAL(WL_LABEL_OTHER, wl_decide(o, 0, GATE, 0.5f));
    TEST_ASSERT_EQUAL(WL_LABEL_NORMAL, wl_decide(n, 0, GATE, 0.5f));
}

void test_rr_outlier_flag_not_gated(void)
{
    /* Cờ RR_OUTLIERS (16) không nằm trong cổng: AF có thể có RR rất ngắn */
    const float p[4] = {0.0f, 0.9f, 0.1f, 0.0f};
    TEST_ASSERT_EQUAL(WL_LABEL_AF, wl_decide(p, 16u, GATE, 0.5f));
}

/* --- Cảnh báo PPG --- */
void test_ppg_alert(void)
{
    TEST_ASSERT_EQUAL(1, wl_ppg_alert(130.0f, 0.05f, 40));   /* nhanh */
    TEST_ASSERT_EQUAL(1, wl_ppg_alert(80.0f, 0.25f, 30));    /* không đều */
    TEST_ASSERT_EQUAL(0, wl_ppg_alert(75.0f, 0.05f, 30));    /* bình thường */
    TEST_ASSERT_EQUAL(0, wl_ppg_alert(150.0f, 0.5f, 5));     /* quá ít nhịp: không tin cậy */
}

/* --- PPG: tín hiệu giả lập 25 mẫu/s --- */
#define FS 25
static float g_ir[PPG_MAX_SAMPLES], g_work[2 * PPG_MAX_SAMPLES];
static unsigned g_rng = 12345u;
static float rnd(void) { g_rng = g_rng * 1103515245u + 12345u; return ((g_rng >> 8) & 0xFFFF) / 65535.0f - 0.5f; }

/* Tạo n mẫu IR: mỗi nhịp là xung hẹp (IR giảm khi máu tới), có trôi nền + nhiễu.
 * ibi_fn trả về khoảng nhịp kế tiếp (giây). */
static int make_ppg(int n, float (*ibi_fn)(int), float artifact_at_s)
{
    float t_beat = 0.5f; int k = 0;
    for (int i = 0; i < n; i++) g_ir[i] = 100000.0f + 3000.0f * sinf(2.0f * 3.14159f * 0.1f * i / FS) + 30.0f * rnd();
    while (t_beat < (float)n / FS) {
        for (int i = 0; i < n; i++) {
            float d = (float)i / FS - t_beat;
            if (d > -0.3f && d < 0.6f) g_ir[i] -= 400.0f * expf(-(d * d) / (2 * 0.06f * 0.06f));
        }
        t_beat += ibi_fn(k++);
    }
    if (artifact_at_s > 0) {   /* cú cử động: đỉnh lớn gấp ~20 lần */
        int c = (int)(artifact_at_s * FS);
        for (int i = c - 5; i < c + 5; i++) g_ir[i] -= 8000.0f;
    }
    return k;
}
static float ibi_72(int k) { (void)k; return 60.0f / 72.0f; }
static float ibi_110(int k) { (void)k; return 60.0f / 110.0f; }
static float ibi_af(int k) { (void)k; return 0.75f + 0.5f * rnd(); }   /* 0.5–1.0 s ngẫu nhiên */

void test_ppg_72bpm_with_motion_artifact(void)
{
    make_ppg(30 * FS, ibi_72, 10.0f);
    ppg_beats_t r;
    TEST_ASSERT_EQUAL(1, ppg_beats_analyze(g_ir, 30 * FS, FS, g_work, &r));
    TEST_ASSERT_FLOAT_WITHIN(3.0f, 72.0f, r.hr_bpm);   /* cú cử động không được làm lệch nhịp tim */
    TEST_ASSERT_TRUE(r.art_s >= 1.0f && r.art_s <= 4.0f);   /* đoạn cử động bị bỏ, không bỏ quá nhiều */
    TEST_ASSERT_TRUE(r.n_beats >= 22);                       /* ~28 s × 1.2 nhịp/s trừ phần bị bỏ */
    TEST_ASSERT_TRUE(r.ibi_rcv < WL_PPG_ALERT_CV);
    TEST_ASSERT_EQUAL(0, wl_ppg_alert(r.hr_bpm, r.ibi_rcv, r.n_beats));
}

void test_ppg_fast_110bpm_alerts(void)
{
    make_ppg(30 * FS, ibi_110, 0);
    ppg_beats_t r;
    TEST_ASSERT_EQUAL(1, ppg_beats_analyze(g_ir, 30 * FS, FS, g_work, &r));
    TEST_ASSERT_FLOAT_WITHIN(4.0f, 110.0f, r.hr_bpm);
}

void test_ppg_irregular_alerts(void)
{
    make_ppg(30 * FS, ibi_af, 0);
    ppg_beats_t r;
    TEST_ASSERT_EQUAL(1, ppg_beats_analyze(g_ir, 30 * FS, FS, g_work, &r));
    TEST_ASSERT_TRUE(r.ibi_rcv > WL_PPG_ALERT_CV);
    TEST_ASSERT_EQUAL(1, wl_ppg_alert(r.hr_bpm, r.ibi_rcv, r.n_beats));
}

/* Đo thật 09/12: mạch yếu, sóng dội (dicrotic) rõ -> thuật toán cũ đếm sóng dội thành nhịp, CV 0.28 -> báo nhầm */
void test_ppg_weak_dicrotic_no_false_alert(void)
{
    const int n = 30 * FS;
    for (int i = 0; i < n; i++) g_ir[i] = 147000.0f + 30.0f * sinf(2.0f * 3.14159f * 0.25f * i / FS) + 8.0f * rnd();
    for (float tb = 0.5f; tb < 30.0f; tb += 0.70f) {
        for (int i = 0; i < n; i++) {
            float d = (float)i / FS - tb;
            g_ir[i] -= 50.0f * expf(-(d * d) / (2 * 0.05f * 0.05f));
            float d2 = d - 0.30f;
            g_ir[i] -= 35.0f * expf(-(d2 * d2) / (2 * 0.06f * 0.06f));   /* sóng dội ~70% */
        }
    }
    for (int i = 12 * FS; i < n; i++) g_ir[i] -= 450.0f;   /* cú cử động: nền tụt 1 bậc */
    ppg_beats_t r;
    TEST_ASSERT_EQUAL(1, ppg_beats_analyze(g_ir, n, FS, g_work, &r));
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 60.0f / 0.70f, r.hr_bpm);
    TEST_ASSERT_TRUE(r.ibi_rcv < WL_PPG_ALERT_CV);
    TEST_ASSERT_EQUAL(0, wl_ppg_alert(r.hr_bpm, r.ibi_rcv, r.n_beats));
}

void test_ppg_flat_signal_not_ok(void)
{
    for (int i = 0; i < 30 * FS; i++) g_ir[i] = 100000.0f + 20.0f * rnd();
    ppg_beats_t r;
    ppg_beats_analyze(g_ir, 30 * FS, FS, g_work, &r);
    TEST_ASSERT_EQUAL(0, wl_ppg_alert(r.hr_bpm, r.ibi_rcv, r.n_beats) && r.ok && r.hr_bpm > 120.0f);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_refuse_when_usb_present);
    RUN_TEST(test_low_battery);
    RUN_TEST(test_bad_quality_never_labels);
    RUN_TEST(test_noise_class_gives_retry);
    RUN_TEST(test_af_threshold);
    RUN_TEST(test_other_and_normal);
    RUN_TEST(test_rr_outlier_flag_not_gated);
    RUN_TEST(test_ppg_alert);
    RUN_TEST(test_ppg_72bpm_with_motion_artifact);
    RUN_TEST(test_ppg_fast_110bpm_alerts);
    RUN_TEST(test_ppg_irregular_alerts);
    RUN_TEST(test_ppg_weak_dicrotic_no_false_alert);
    RUN_TEST(test_ppg_flat_signal_not_ok);
    return UNITY_END();
}
