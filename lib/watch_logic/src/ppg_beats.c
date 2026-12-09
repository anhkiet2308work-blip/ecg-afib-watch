/* ppg_beats.c – xem ppg_beats.h
 * Các bước:
 *  1. Bỏ thành phần chậm: trừ trung bình trượt 1 s (tổng tích luỹ, O(n)), đảo dấu (máu nhiều -> IR giảm).
 *  2. Làm mượt 3 điểm (lọc thông thấp nhẹ, giữ được nhịp tới 180 bpm ở 25 mẫu/s).
 *  3. Ngưỡng = 0.35 × phân vị 90 (KHÔNG dùng đỉnh lớn nhất: 1 cú cử động sẽ đẩy ngưỡng lên và bỏ sót nhịp).
 *  4. Đỉnh = cực đại cục bộ vượt ngưỡng; trong khoảng trơ 0.33 s giữ đỉnh cao hơn.
 *  5. Nhịp tim = 60 / TRUNG VỊ khoảng nhịp (bền khi sót/thừa vài nhịp).
 *  6. Lượt 2: tìm đỉnh lại với khoảng trơ = 0.5 × trung vị (đo thật 09/12: mạch yếu -> sóng dội thứ 2
 *     của mỗi nhịp bị đếm thành nhịp -> khoảng 0.4 s xen 0.7 s -> CV cao giả).
 *  3c. Tìm nhịp theo SƯỜN LÊN (đạo hàm) thay vì đỉnh.
 *  3a. Bỏ đoạn cử động (khối 1 s biên độ > 3 × trung vị).
 *  7. Độ không đều: CV bền = 1.4826·MAD/trung vị (CV thường vẫn tính để ghi nhật ký).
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

/* Tìm nhịp trên tín hiệu sig (đỉnh = cực đại cục bộ > 0.35 × phân vị 90 phần sạch), 2 lượt khoảng trơ,
 * bỏ đoạn cử động. Điền n_beats, n_ibi, hr_bpm, ibi_cv, ibi_rcv. tmp: >= n float nháp. Trả về ok. */
static int detect(const float *sig, int a0, int a1, int fs, const unsigned char *bad, float *tmp, ppg_beats_t *o)
{
    memset(o, 0, sizeof(*o));
    int mc = 0;
    for (int i = a0; i < a1; i++) if (!bad[(i - a0) / fs]) tmp[mc++] = sig[i];
    if (mc < 3 * fs) return 0;
    float q90 = kth(tmp, mc, (int)(0.9f * (mc - 1)));
    if (!(q90 > 0.0f)) return 0;
    float thr = PPG_THR_FRAC * q90;

    int refr = (int)(PPG_REFRACTORY_S * fs + 0.5f);
    int nb = 0, ni = 0;
    for (int pass = 0; pass < 2; pass++) {
        nb = 0;
        int last = -100000;
        for (int i = a0; i < a1; i++) {
            if (bad[(i - a0) / fs]) { last = -100000; continue; }   /* đoạn cử động: bỏ, ngắt chuỗi */
            if (!(sig[i] > thr && sig[i] >= sig[i - 1] && sig[i] > sig[i + 1])) continue;
            if (nb > 0 && i - last < refr) {
                if (sig[i] > sig[last]) { tmp[nb - 1] = (float)i; last = i; }   /* giữ đỉnh cao hơn */
                continue;
            }
            tmp[nb++] = (float)i; last = i;
        }
        /* khoảng nhịp hợp lệ -> tmp[nb ...] */
        float *ibi = tmp + nb;
        ni = 0;
        for (int k = 1; k < nb; k++) {
            float v = (tmp[k] - tmp[k - 1]) / (float)fs;
            int b0 = ((int)tmp[k - 1] - a0) / fs, b1 = ((int)tmp[k] - a0) / fs, cross = 0;
            for (int b = b0; b <= b1; b++) cross |= bad[b];      /* khoảng nhịp vắt qua đoạn cử động: bỏ */
            if (!cross && v >= PPG_IBI_MIN_S && v <= PPG_IBI_MAX_S) ibi[ni++] = v;
        }
        if (ni < 5) break;
        if (pass == 0) {
            float *cp = ibi + ni;                 /* kth sửa mảng -> dùng bản sao */
            for (int k = 0; k < ni; k++) cp[k] = ibi[k];
            float med = kth(cp, ni, ni / 2);
            int r2 = (int)(PPG_REFR2_FRAC * med * fs + 0.5f);
            if (r2 <= refr) break;                /* không chặt hơn lượt 1 -> giữ kết quả */
            refr = r2;
        }
    }
    o->n_beats = nb;
    o->n_ibi = ni;
    if (ni < 5) return 0;
    float *ibi = tmp + nb, *cp = ibi + ni;
    double s = 0, s2 = 0;
    for (int k = 0; k < ni; k++) { s += ibi[k]; s2 += (double)ibi[k] * ibi[k]; }
    double mean = s / ni, var = s2 / ni - mean * mean;
    o->ibi_cv = (float)(sqrt(var > 0 ? var : 0) / mean);
    for (int k = 0; k < ni; k++) cp[k] = ibi[k];
    float med = kth(cp, ni, ni / 2);
    for (int k = 0; k < ni; k++) cp[k] = fabsf(ibi[k] - med);
    float mad = kth(cp, ni, ni / 2);
    o->ibi_rcv = 1.4826f * mad / med;
    o->hr_bpm = 60.0f / med;
    o->ok = 1;
    return 1;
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

    /* 3a. đoạn cử động: chia khối 1 s, biên độ đỉnh-đỉnh > PPG_ART_FACTOR × trung vị khối -> bỏ khối đó
     *     và 1 khối mỗi bên (bộ trừ trung bình 1 s làm nhoè mép). Đo thật 09/12: cổ tay cử động 3.5 s,
     *     nền tụt ~2500 (gấp ~20 lần mạch) -> đỉnh giả -> cảnh báo giả. */
    int a0 = fs, a1 = n - fs, m = a1 - a0;
    if (m < 3 * fs) return 0;
    unsigned char bad[PPG_MAX_BLOCKS];
    int nblk = m / fs;
    if (nblk > PPG_MAX_BLOCKS) nblk = PPG_MAX_BLOCKS;
    a1 = a0 + nblk * fs; m = a1 - a0;
    for (int b = 0; b < nblk; b++) {
        float lo = ac[a0 + b * fs], hi = lo;
        for (int i = a0 + b * fs; i < a0 + (b + 1) * fs; i++) { if (ac[i] < lo) lo = ac[i]; if (ac[i] > hi) hi = ac[i]; }
        tmp[b] = hi - lo; tmp[nblk + b] = hi - lo;
    }
    float med_p2p = kth(tmp, nblk, nblk / 2);
    for (int b = 0; b < nblk; b++) bad[b] = 0;
    for (int b = 0; b < nblk; b++) {
        if (tmp[nblk + b] > PPG_ART_FACTOR * med_p2p) {
            for (int d = -1; d <= 1; d++) if (b + d >= 0 && b + d < nblk) bad[b + d] = 1;
        }
    }
    int nbad = 0;
    for (int b = 0; b < nblk; b++) nbad += bad[b];
    out->art_s = (float)nbad;
    if (nbad * 2 > nblk) return 0;          /* hơn nửa là cử động: không đo được */

    /* 3b. ngưỡng theo phân vị 90 của phần SẠCH */
    int mc = 0;
    for (int i = a0; i < a1; i++) if (!bad[(i - a0) / fs]) tmp[mc++] = ac[i];
    float p90 = kth(tmp, mc, (int)(0.9f * (mc - 1)));
    out->amp = p90;
    if (!(p90 > 0.0f)) return 0;

    /* 4. Tìm nhịp 2 cách, giữ cách cho nhịp ĐỀU hơn (CV bền nhỏ hơn):
     *    a) theo ĐỈNH sóng;
     *    b) theo SƯỜN LÊN (đạo hàm ac[i+1]-ac[i-1]): sườn lên tâm thu là phần dốc nhất, sóng dội / gợn phụ
     *       dốc ít hơn -> đỡ đếm thừa khi sóng nhiều bướu. Đo thật 09/12 bản 2: theo đỉnh CV bền 0.174
     *       (cảnh báo giả), theo sườn lên ~0.0. Nhưng đạo hàm khuếch đại nhiễu -> mạch yếu + nhiễu thì (a) tốt hơn.
     *    Nhịp xoang: ít nhất 1 cách thấy đều. Rung nhĩ: khoảng nhịp thật sự tản -> cả 2 cách đều cao. */
    ppg_beats_t pk;
    int ok_pk = detect(ac, a0, a1, fs, bad, tmp, &pk);
    float prev2 = ac[0];
    for (int i = 1; i < n - 1; i++) { float c = ac[i]; ac[i] = ac[i + 1] - prev2; prev2 = c; }
    ac[0] = 0.0f; ac[n - 1] = 0.0f;
    ppg_beats_t sl;
    int ok_sl = detect(ac, a0, a1, fs, bad, tmp, &sl);
    const ppg_beats_t *best = 0;
    if (ok_pk && ok_sl) best = (sl.ibi_rcv < pk.ibi_rcv) ? &sl : &pk;
    else if (ok_pk) best = &pk;
    else if (ok_sl) best = &sl;
    if (!best) { out->n_beats = pk.n_beats; out->n_ibi = pk.n_ibi; return 0; }
    out->n_beats = best->n_beats; out->n_ibi = best->n_ibi; out->hr_bpm = best->hr_bpm;
    out->ibi_cv = best->ibi_cv; out->ibi_rcv = best->ibi_rcv; out->by_slope = (best == &sl);
    out->ok = 1;
    return 1;
}
