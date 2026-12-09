/* ecg_filter.c – lọc thông dải 0.5–40 Hz + notch 50 Hz bằng các tầng biquad */
#include "ecg_dsp.h"
#include "ecg_filter_coeffs.h"

/* Một tầng biquad dạng Direct Form II transposed:
 *   y  = b0*x + z1
 *   z1 = b1*x - a1*y + z2
 *   z2 = b2*x - a2*y
 * Dạng này ổn định số học tốt với float. */
static float biquad(ecg_biquad_state_t *s, const float c[5], float x)
{
    float y = c[0] * x + s->z1;
    s->z1 = c[1] * x - c[3] * y + s->z2;
    s->z2 = c[2] * x - c[4] * y;
    return y;
}

void ecg_filter_init(ecg_filter_t *f, float x0)
{
    for (int i = 0; i < ECG_BP_SOS_N; i++) f->bp[i].z1 = f->bp[i].z2 = 0.0f;
    for (int i = 0; i < ECG_NOTCH_SOS_N; i++) f->notch[i].z1 = f->notch[i].z2 = 0.0f;
    /* Trừ mức DC ban đầu: nếu không, bước nhảy từ 0 lên ~1650 mV sẽ gây quá độ vài giây */
    f->x0 = x0;
}

float ecg_filter_step(ecg_filter_t *f, float x)
{
    float y = x - f->x0;
    for (int i = 0; i < ECG_BP_SOS_N; i++) y = biquad(&f->bp[i], ECG_BP_SOS[i], y);
    for (int i = 0; i < ECG_NOTCH_SOS_N; i++) y = biquad(&f->notch[i], ECG_NOTCH_SOS[i], y);
    return y;
}

/* Lọc nhánh QRS 5–15 Hz cho cả mảng (dùng nội bộ trong Pan–Tompkins) */
void ecg_qrs_bandpass(const float *y, int n, float *out)
{
    ecg_biquad_state_t s[ECG_QRS_SOS_N];
    for (int i = 0; i < ECG_QRS_SOS_N; i++) s[i].z1 = s[i].z2 = 0.0f;
    for (int k = 0; k < n; k++) {
        float v = y[k];
        for (int i = 0; i < ECG_QRS_SOS_N; i++) v = biquad(&s[i], ECG_QRS_SOS[i], v);
        out[k] = v;
    }
}
