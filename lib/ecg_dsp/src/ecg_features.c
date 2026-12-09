/* =====================================================================
 *  ecg_features.c – 12 đặc trưng biến thiên nhịp (RR) trên 1 cửa sổ.
 *  Rung nhĩ (AF) = nhịp "không đều một cách hoàn toàn": RR dao động lớn
 *  (SDNN, RMSSD, pNN50, CV cao) và không có quy luật (entropy cao).
 * ===================================================================== */
#include <math.h>
#include <string.h>
#include "ecg_dsp.h"

/* Sắp xếp chèn (mảng nhỏ, không cần malloc) */
static void sort_f(float *a, int n)
{
    for (int i = 1; i < n; i++) {
        float v = a[i]; int j = i - 1;
        while (j >= 0 && a[j] > v) { a[j + 1] = a[j]; j--; }
        a[j + 1] = v;
    }
}

static float median_f(const float *src, int n, float *tmp)
{
    memcpy(tmp, src, (size_t)n * sizeof(float));
    sort_f(tmp, n);
    return (n % 2) ? tmp[n / 2] : 0.5f * (tmp[n / 2 - 1] + tmp[n / 2]);
}

/* Sample entropy (Richman & Moorman 2000):
 *   B = số cặp chuỗi con dài m giống nhau (khoảng cách Chebyshev <= r)
 *   A = số cặp chuỗi con dài m+1 giống nhau
 *   SampEn = -ln(A/B). Nhịp đều -> nhiều chuỗi lặp lại -> SampEn thấp; AF -> cao.
 * Khi A hoặc B = 0 (quá ít dữ liệu) trả về giới hạn trên ln(số cặp). */
static float sample_entropy(const float *x, int n, int m, float r)
{
    if (n <= m + 1) return 0.0f;
    long A = 0, B = 0;
    int nt = n - m;  /* số chuỗi con dùng cho cả m và m+1 */
    for (int i = 0; i < nt; i++) {
        for (int j = i + 1; j < nt; j++) {
            int match = 1;
            for (int k = 0; k < m; k++)
                if (fabsf(x[i + k] - x[j + k]) > r) { match = 0; break; }
            if (!match) continue;
            B++;
            if (fabsf(x[i + m] - x[j + m]) <= r) A++;
        }
    }
    float cap = logf((float)nt * (float)(nt - 1) * 0.5f);
    if (A == 0 || B == 0) return cap;
    return 0.0f - logf((float)A / (float)B) + 0.0f;  /* + 0.0f: tránh "-0" khi A == B */
}

void ecg_compute_features(const int *r_idx, int n_r, float sqi, float *feat)
{
    for (int i = 0; i < ECG_N_FEATURES; i++) feat[i] = 0.0f;
    feat[F_N_BEATS] = (float)n_r;
    feat[F_SQI] = sqi;
    int n = n_r - 1;                     /* số khoảng RR */
    if (n < Q_MIN_RR_COUNT) return;
    if (n > ECG_MAX_BEATS - 1) n = ECG_MAX_BEATS - 1;

    float rr[ECG_MAX_BEATS], tmp[ECG_MAX_BEATS];
    const float inv_fs = 1.0f / (float)ECG_FS_HZ;
    for (int i = 0; i < n; i++) rr[i] = (float)(r_idx[i + 1] - r_idx[i]) * inv_fs;

    /* Trung bình, SDNN (độ lệch chuẩn tổng thể, chia n) */
    double s = 0.0;
    for (int i = 0; i < n; i++) s += rr[i];
    float mean = (float)(s / n);
    double v = 0.0;
    for (int i = 0; i < n; i++) v += (double)(rr[i] - mean) * (rr[i] - mean);
    float sdnn = (float)sqrt(v / n);

    /* Các đại lượng trên ΔRR liên tiếp */
    double sq = 0.0; int nn50 = 0, nrel = 0;
    for (int i = 0; i < n - 1; i++) {
        float d = rr[i + 1] - rr[i];
        sq += (double)d * d;
        if (fabsf(d) > FEAT_NN50_S) nn50++;
        if (fabsf(d) > FEAT_DRR_REL * mean) nrel++;
    }

    /* Shannon entropy: histogram 16 bin trên dải cố định [0.2, 2.0] s */
    int hist[FEAT_SHANNON_BINS] = {0};
    const float bw = (FEAT_SHANNON_MAX_S - FEAT_SHANNON_MIN_S) / FEAT_SHANNON_BINS;
    for (int i = 0; i < n; i++) {
        int b = (int)floorf((rr[i] - FEAT_SHANNON_MIN_S) / bw);
        if (b < 0) b = 0;
        if (b >= FEAT_SHANNON_BINS) b = FEAT_SHANNON_BINS - 1;
        hist[b]++;
    }
    float H = 0.0f;
    for (int b = 0; b < FEAT_SHANNON_BINS; b++) {
        if (!hist[b]) continue;
        float p = (float)hist[b] / (float)n;
        H -= p * log2f(p);
    }

    /* MAD = median(|RR − median(RR)|) */
    float med = median_f(rr, n, tmp);
    float dev[ECG_MAX_BEATS];
    for (int i = 0; i < n; i++) dev[i] = fabsf(rr[i] - med);
    float mad = median_f(dev, n, tmp);

    feat[F_HR]      = 60.0f / mean;
    feat[F_MEAN_RR] = mean;
    feat[F_SDNN]    = sdnn;
    feat[F_RMSSD]   = (n > 1) ? (float)sqrt(sq / (n - 1)) : 0.0f;
    feat[F_PNN50]   = (n > 1) ? (float)nn50 / (float)(n - 1) : 0.0f;
    feat[F_CV]      = sdnn / mean;
    feat[F_SHANNON] = H;
    feat[F_SAMPEN]  = sample_entropy(rr, n, FEAT_SAMPEN_M, FEAT_SAMPEN_R * sdnn);
    feat[F_MAD]     = mad;
    feat[F_DRR_REL] = (n > 1) ? (float)nrel / (float)(n - 1) : 0.0f;
}
