/* Unit test luật an toàn (yêu cầu bắt buộc 7) – pio test -e native */
#include <math.h>
#include <unity.h>
#include "watch_logic.h"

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
    return UNITY_END();
}
