/* =====================================================================
 *  ecg_qrs.c – Tìm đỉnh R theo thuật toán Pan–Tompkins (1985), bản xử lý
 *  theo khối (cả cửa sổ 30 s đã có trong bộ nhớ).
 *
 *  Các bước:
 *   1. Lọc thông dải 5–15 Hz: giữ năng lượng phức bộ QRS, bỏ sóng P/T và trôi nền.
 *   2. Đạo hàm 5 điểm: QRS dốc nhất nên đạo hàm lớn nhất.
 *   3. Bình phương: mọi giá trị thành dương, khuếch đại độ dốc lớn.
 *   4. Tích phân cửa sổ trượt 150 ms (MWI): gom năng lượng một QRS thành một "bướu".
 *   5. Ngưỡng thích nghi: SPKI (mức đỉnh tín hiệu), NPKI (mức đỉnh nhiễu),
 *      THR1 = NPKI + 0.25(SPKI − NPKI); THR2 = THR1/2 dùng khi tìm lại (searchback).
 *   6. Luật sinh lý: chu kỳ trơ 200 ms; trong 200–360 ms nếu độ dốc < 1/2 QRS trước
 *      thì là sóng T. Quá 166% RR trung bình mà chưa thấy QRS -> tìm lại với THR2.
 *   7. Vị trí R thật = cực trị của tín hiệu đã lọc trong 250 ms trước đỉnh MWI,
 *      theo cực tính chiếm đa số (R dương hay R âm).
 * ===================================================================== */
#include <math.h>
#include "ecg_dsp.h"

void ecg_qrs_bandpass(const float *y, int n, float *out); /* trong ecg_filter.c */

#define MS2N(ms) ((int)((ms) * ECG_FS_HZ / 1000))
#define MWI_N    MS2N(PT_MWI_MS)

/* Bước 1–4: tạo tín hiệu MWI vào work[] (làm tại chỗ, chỉ dùng thêm bộ đệm nhỏ trên stack) */
static void build_mwi(const float *y, int n, float *work)
{
    ecg_qrs_bandpass(y, n, work);

    /* Đạo hàm 5 điểm: d[k] = (2x[k] + x[k-1] - x[k-3] - 2x[k-4]) / 8 (bỏ hệ số fs, không ảnh hưởng ngưỡng tương đối).
     * Làm tại chỗ nên giữ 4 giá trị cũ trong h[]. Sau đó bình phương. */
    float h[4] = {0, 0, 0, 0};  /* h[0]=x[k-1], h[1]=x[k-2], h[2]=x[k-3], h[3]=x[k-4] */
    for (int k = 0; k < n; k++) {
        float x = work[k];
        float d = (2.0f * x + h[0] - h[2] - 2.0f * h[3]) * 0.125f;
        h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = x;
        work[k] = d * d;
    }

    /* Tích phân cửa sổ trượt: tổng chạy của MWI_N giá trị bình phương gần nhất */
    float ring[MWI_N];
    for (int i = 0; i < MWI_N; i++) ring[i] = 0.0f;
    double sum = 0.0;  /* double để tổng chạy không tích luỹ sai số */
    int pos = 0;
    for (int k = 0; k < n; k++) {
        float sq = work[k];
        sum += (double)sq - (double)ring[pos];
        ring[pos] = sq;
        pos = (pos + 1) % MWI_N;
        if (sum < 0.0) sum = 0.0;
        work[k] = (float)(sum / MWI_N);
    }
}

static int is_local_max(const float *m, int n, int k)
{
    if (k <= 0 || k > n - 1) return 0;
    /* Mẫu cuối cửa sổ: nếu MWI còn đang đi lên thì coi là đỉnh (QRS sát cuối cửa sổ) */
    if (k == n - 1) return m[k] > m[k - 1];
    return m[k] > m[k - 1] && m[k] >= m[k + 1];
}

/* Độ dốc lớn nhất của tín hiệu lọc trong 75 ms trước vị trí k (để phân biệt sóng T) */
static float max_slope(const float *y, int k)
{
    int w = MS2N(75);
    float s = 0.0f;
    for (int i = (k - w > 1 ? k - w : 1); i <= k; i++) {
        float d = fabsf(y[i] - y[i - 1]);
        if (d > s) s = d;
    }
    return s;
}

int ecg_detect_r(const float *y, int n, float *work, int *r_idx, int max_r, int *polarity_out)
{
    if (polarity_out) *polarity_out = 1;
    if (n < MS2N(PT_LEARN_MS)) return 0;
    build_mwi(y, n, work);
    const float *m = work;

    /* Bước 5: học ngưỡng ban đầu từ 2 s đầu */
    int learn = MS2N(PT_LEARN_MS);
    float mx = 0.0f; double mean = 0.0;
    for (int k = 0; k < learn; k++) { if (m[k] > mx) mx = m[k]; mean += m[k]; }
    mean /= learn;
    float spki = mx / 3.0f, npki = (float)mean / 2.0f;
    float thr1 = npki + 0.25f * (spki - npki), thr2 = 0.5f * thr1;

    const int refr = MS2N(PT_REFRACTORY_MS), twave = MS2N(PT_TWAVE_MS);
    int nq = 0;              /* số QRS đã nhận (vị trí theo chỉ số MWI) */
    int last = -100000;      /* vị trí QRS cuối */
    float last_slope = 0.0f;
    float rr_hist[8]; int rr_cnt = 0;

    for (int k = 1; k < n; k++) {
        if (!is_local_max(m, n, k)) continue;
        float pk = m[k];

        /* Bước 6c: searchback – đã quá lâu không có QRS thì tìm đỉnh lớn nhất > THR2 */
        if (nq >= 2 && rr_cnt > 0) {
            float rr_avg = 0.0f;
            int c = rr_cnt < 8 ? rr_cnt : 8;
            for (int i = 0; i < c; i++) rr_avg += rr_hist[i];
            rr_avg /= c;
            if (k - last > PT_SEARCHBACK_RATIO * rr_avg) {
                int best = -1; float bv = thr2;
                for (int j = last + refr; j < k - refr / 2; j++)
                    if (is_local_max(m, n, j) && m[j] > bv) { bv = m[j]; best = j; }
                if (best >= 0 && nq < max_r) {
                    r_idx[nq++] = best;
                    rr_hist[rr_cnt % 8] = (float)(best - last); rr_cnt++;
                    last = best; last_slope = max_slope(y, best);
                    spki = 0.25f * bv + 0.75f * spki;
                    thr1 = npki + 0.25f * (spki - npki); thr2 = 0.5f * thr1;
                }
            }
        }

        int is_qrs = 0;
        if (k - last < refr) {
            is_qrs = 0;                          /* chu kỳ trơ */
        } else if (pk > thr1) {
            float sl = max_slope(y, k);
            if (k - last < twave && sl < 0.5f * last_slope) is_qrs = 0;   /* sóng T */
            else { is_qrs = 1; last_slope = sl; }
        }

        if (is_qrs) {
            if (nq >= max_r) break;
            if (nq > 0) { rr_hist[rr_cnt % 8] = (float)(k - last); rr_cnt++; }
            r_idx[nq++] = k;
            last = k;
            spki = 0.125f * pk + 0.875f * spki;
        } else {
            npki = 0.125f * pk + 0.875f * npki;
        }
        thr1 = npki + 0.25f * (spki - npki);
        thr2 = 0.5f * thr1;
    }

    /* Searchback lại có thể chèn đỉnh trễ hơn -> sắp xếp tăng dần (insertion sort, n nhỏ) */
    for (int i = 1; i < nq; i++) {
        int v = r_idx[i], j = i - 1;
        while (j >= 0 && r_idx[j] > v) { r_idx[j + 1] = r_idx[j]; j--; }
        r_idx[j + 1] = v;
    }

    /* Bước 7: chọn cực tính theo đa số rồi định vị R trên tín hiệu lọc */
    const int sw = MS2N(PT_R_SEARCH_MS);
    int vote = 0;
    for (int i = 0; i < nq; i++) {
        int a = r_idx[i] - sw < 0 ? 0 : r_idx[i] - sw, b = r_idx[i];
        float hi = y[a], lo = y[a];
        for (int j = a; j <= b; j++) { if (y[j] > hi) hi = y[j]; if (y[j] < lo) lo = y[j]; }
        vote += (hi >= -lo) ? 1 : -1;
    }
    int pol = vote >= 0 ? 1 : -1;
    if (polarity_out) *polarity_out = pol;

    int out = 0;
    for (int i = 0; i < nq; i++) {
        int a = r_idx[i] - sw < 0 ? 0 : r_idx[i] - sw, b = r_idx[i];
        int best = a; float bv = pol * y[a];
        for (int j = a; j <= b; j++) if (pol * y[j] > bv) { bv = pol * y[j]; best = j; }
        /* Hai QRS định vị trùng/sát nhau (< chu kỳ trơ) -> giữ đỉnh cao hơn */
        if (out > 0 && best - r_idx[out - 1] < refr) {
            if (bv > pol * y[r_idx[out - 1]]) r_idx[out - 1] = best;
            continue;
        }
        r_idx[out++] = best;
    }
    return out;
}
