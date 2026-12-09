/* =====================================================================
 *  ecg_dsp.c – ghép chuỗi xử lý: lọc → Pan–Tompkins → chất lượng → đặc trưng
 * ===================================================================== */
#include <math.h>
#include <string.h>
#include "ecg_dsp.h"

#define MS2N(ms) ((int)((ms) * ECG_FS_HZ / 1000))

/* Tương quan Pearson trung bình giữa từng nhịp và "nhịp mẫu" (trung bình các nhịp).
 * Tín hiệu sạch: các QRS gần giống nhau -> ~0.9–1.0. Nhiễu/cử động: thấp.
 * Lưu ý: AF vẫn có QRS giống nhau (chỉ RR không đều) nên chỉ số này không phạt AF. */
static float template_correlation(const float *y, int n, const int *r, int nr, int pol)
{
    enum { HALF = MS2N(Q_TEMPLATE_HALF_MS), W = 2 * MS2N(Q_TEMPLATE_HALF_MS) + 1 };
    float tpl[W];
    memset(tpl, 0, sizeof(tpl));
    int used = 0;
    for (int i = 0; i < nr; i++) {
        if (r[i] - HALF < 0 || r[i] + HALF >= n) continue;
        for (int k = 0; k < W; k++) tpl[k] += pol * y[r[i] - HALF + k];
        used++;
    }
    if (used < 2) return 0.0f;
    float tm = 0.0f;
    for (int k = 0; k < W; k++) { tpl[k] /= used; tm += tpl[k]; }
    tm /= W;

    double csum = 0.0; int cnt = 0;
    for (int i = 0; i < nr; i++) {
        if (r[i] - HALF < 0 || r[i] + HALF >= n) continue;
        const float *b = &y[r[i] - HALF];
        float bm = 0.0f;
        for (int k = 0; k < W; k++) bm += pol * b[k];
        bm /= W;
        double sxy = 0, sxx = 0, syy = 0;
        for (int k = 0; k < W; k++) {
            double a = pol * b[k] - bm, t = tpl[k] - tm;
            sxy += a * t; sxx += a * a; syy += t * t;
        }
        double c = (sxx > 0 && syy > 0) ? sxy / sqrt(sxx * syy) : 0.0;
        csum += c; cnt++;
    }
    float c = cnt ? (float)(csum / cnt) : 0.0f;
    return c < 0.0f ? 0.0f : c;
}

void ecg_analyze(const float *x, int n, float lead_off_frac, float sat_frac,
                 float *filt, float *work, ecg_result_t *out)
{
    memset(out, 0, sizeof(*out));
    out->polarity = 1;
    if (n <= 0) { out->quality = ECG_Q_TOO_FEW_BEATS; return; }

    /* 1) Lọc (cho phép filt == x: lọc tại chỗ) */
    ecg_filter_t f;
    ecg_filter_init(&f, x[0]);
    for (int k = 0; k < n; k++) filt[k] = ecg_filter_step(&f, x[k]);

    /* 2) Tìm đỉnh R */
    out->n_r = ecg_detect_r(filt, n, work, out->r_idx, ECG_MAX_BEATS, &out->polarity);

    /* 3) Chất lượng tín hiệu */
    uint32_t q = 0;
    float dur_s = (float)n / ECG_FS_HZ;
    float bpm = (dur_s > 0) ? out->n_r * 60.0f / dur_s : 0.0f;
    if (lead_off_frac > Q_MAX_LEAD_OFF_FRAC) q |= ECG_Q_LEAD_OFF;
    if (sat_frac > Q_MAX_SAT_FRAC) q |= ECG_Q_SATURATED;
    if (bpm < Q_MIN_BPM || out->n_r - 1 < Q_MIN_RR_COUNT) q |= ECG_Q_TOO_FEW_BEATS;
    if (bpm > Q_MAX_BPM) q |= ECG_Q_TOO_MANY_BEATS;

    int nrr = out->n_r - 1, rr_out = 0;
    for (int i = 0; i < nrr; i++) {
        float rr = (float)(out->r_idx[i + 1] - out->r_idx[i]) / ECG_FS_HZ;
        if (rr < Q_RR_MIN_S || rr > Q_RR_MAX_S) rr_out++;
    }
    float rr_out_frac = nrr > 0 ? (float)rr_out / nrr : 1.0f;
    if (rr_out_frac > Q_MAX_RR_OUT_FRAC) q |= ECG_Q_RR_OUTLIERS;

    out->template_corr = template_correlation(filt, n, out->r_idx, out->n_r, out->polarity);
    /* SQI 0–1: hình dạng QRS nhất quán × tỉ lệ RR hợp lý × không hở điện cực × không bão hoà */
    float sqi = out->template_corr * (1.0f - rr_out_frac)
              * (1.0f - fminf(lead_off_frac, 1.0f)) * (1.0f - fminf(sat_frac, 1.0f));
    if (sqi < Q_MIN_SQI) q |= ECG_Q_LOW_SQI;
    out->quality = q;

    /* 4) Đặc trưng (tính cả khi chất lượng kém, để Python có dữ liệu cho lớp "nhiễu") */
    ecg_compute_features(out->r_idx, out->n_r, sqi, out->features);
}

int ecg_analyze_flat(const float *x, int n, float lead_off_frac, float sat_frac,
                     float *filt_out, float *work, int *r_idx_out, int max_r,
                     float *feat_out, uint32_t *quality_out)
{
    static ecg_result_t res;  /* tĩnh: struct ~1 KB, tránh tràn stack */
    ecg_analyze(x, n, lead_off_frac, sat_frac, filt_out, work, &res);
    int m = res.n_r < max_r ? res.n_r : max_r;
    for (int i = 0; i < m; i++) r_idx_out[i] = res.r_idx[i];
    for (int i = 0; i < ECG_N_FEATURES; i++) feat_out[i] = res.features[i];
    if (quality_out) *quality_out = res.quality;
    return res.n_r;
}
