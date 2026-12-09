/* ppg_beats.c – xem ppg_beats.h
 * Các bước:
 *  1. Bỏ thành phần chậm: trừ trung bình trượt 1 s (tổng tích luỹ, O(n)), đảo dấu (máu nhiều -> IR giảm).
 *  2. Làm mượt 3 điểm (lọc thông thấp nhẹ, giữ được nhịp tới 180 bpm ở 25 mẫu/s).
 *  3. Ngưỡng = 0.35 × phân vị 90 (KHÔNG dùng đỉnh lớn nhất: 1 cú cử động sẽ đẩy ngưỡng lên và bỏ sót nhịp).
 *  4. Đỉnh = cực đại cục bộ vượt ngưỡng; trong khoảng trơ 0.33 s giữ đỉnh cao hơn.
 *  5. Nhịp tim = 60 / TRUNG VỊ khoảng nhịp (bền khi sót/thừa vài nhịp).
 */
#include "ppg_beats.h"
#include <math.h>
#include <string.h>

/* Phần tử thứ k (0-based) theo thứ tự tăng – quickselect, sửa mảng a */
static float kth(float *a, int n, int k)
{
    int lo = 0, hi = n - 1;
    while (lo < hi) {
        float p = a[(lo + hi) / 2];
        int i = lo, j = hi;
        while (i <= j) {
            while (a[i] < p) i++;
            while (a[j] > p) j--;
            if (i <= j) { float t = a[i]; a[i] = a[j]; a[j] = t; i++; j--; }
        }
        if (k <= j) hi = j;
        else if (k >= i) lo = i;
        else break;
    }
    return a[k];
}

int ppg_beats_analyze(const float *ir, int n, int fs, float *work, ppg_beats_t *out)
{
    memset(out, 0, sizeof(*out));
    if (n > PPG_MAX_SAMPLES) n = PPG_MAX_SAMPLES;
    if (n < 5 * fs || fs <= 0) return 0;
    float *ac = work, *tmp = work + n;

    /* 1. trừ trung bình trượt 1 s (tmp = tổng tích luỹ, dạng double qua float cẩn thận: trừ mẫu đầu) */
    const int h = fs / 2;
    double acc = 0.0;
    float base = ir[0];
    for (int i = 0; i < n; i++) { acc += (double)(ir[i] - base); tmp[i] = (float)acc; }
    for (int i = 0; i < n; i++) {
        int a = i - h < 0 ? 0 : i - h, b = i + h >= n ? n - 1 : i + h;
        float s = tmp[b] - (a > 0 ? tmp[a - 1] : 0.0f);
        ac[i] = -((ir[i] - base) - s / (float)(b - a + 1));
    }
    /* 2. làm mượt 3 điểm */
    float prev = ac[0];
    for (int i = 1; i < n - 1; i++) { float c = ac[i]; ac[i] = (prev + c + ac[i + 1]) / 3.0f; prev = c; }

    /* 3. ngưỡng theo phân vị 90 (bỏ 1 s đầu/cuối: mép bộ lọc) */
    int a0 = fs, a1 = n - fs, m = a1 - a0;
    if (m < 3 * fs) return 0;
    for (int i = 0; i < m; i++) tmp[i] = ac[a0 + i];
    float p90 = kth(tmp, m, (int)(0.9f * (m - 1)));
    out->amp = p90;
    if (!(p90 > 0.0f)) return 0;
    float thr = PPG_THR_FRAC * p90;

    /* 4. tìm đỉnh (lưu chỉ số vào tmp, dạng float) */
    int refr = (int)(PPG_REFRACTORY_S * fs + 0.5f), nb = 0, last = -100000;
    for (int i = a0; i < a1; i++) {
        if (!(ac[i] > thr && ac[i] >= ac[i - 1] && ac[i] > ac[i + 1])) continue;
        if (nb > 0 && i - last < refr) {
            if (ac[i] > ac[last]) { tmp[nb - 1] = (float)i; last = i; }   /* giữ đỉnh cao hơn */
            continue;
        }
        tmp[nb++] = (float)i; last = i;
    }
    out->n_beats = nb;

    /* 5. khoảng nhịp hợp lệ -> trung vị, CV */
    int ni = 0;
    for (int k = 1; k < nb; k++) {
        float ibi = (tmp[k] - tmp[k - 1]) / (float)fs;
        if (ibi >= PPG_IBI_MIN_S && ibi <= PPG_IBI_MAX_S) ac[ni++] = ibi;   /* ac không còn dùng: tái sử dụng */
    }
    out->n_ibi = ni;
    if (ni < 5) return 0;
    double s = 0, s2 = 0;
    for (int k = 0; k < ni; k++) { s += ac[k]; s2 += (double)ac[k] * ac[k]; }
    double mean = s / ni, var = s2 / ni - mean * mean;
    out->ibi_cv = (float)(sqrt(var > 0 ? var : 0) / mean);
    float med = kth(ac, ni, ni / 2);
    out->hr_bpm = 60.0f / med;
    out->ok = 1;
    return 1;
}
