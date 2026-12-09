#ifndef PPG_BEATS_H
#define PPG_BEATS_H
/* Tìm nhịp tim từ tín hiệu IR của MAX30102 (C99 thuần, không malloc) – kiểm thử được trên máy tính.
 * Chỉ dùng để SÀNG LỌC (nhắc đo ECG), không thay ECG. */
#ifdef __cplusplus
extern "C" {
#endif

#define PPG_MAX_SAMPLES   1000    /* đủ 40 s ở 25 mẫu/s */
#define PPG_THR_FRAC      0.35f   /* ngưỡng đỉnh = 0.35 × phân vị 90 của tín hiệu AC */
#define PPG_REFRACTORY_S  0.33f   /* 2 nhịp cách nhau ít nhất 0.33 s (<= 180 bpm) */
#define PPG_IBI_MIN_S     0.33f
#define PPG_IBI_MAX_S     2.0f    /* >= 30 bpm */
#define PPG_ART_FACTOR    3.0f    /* khối 1 s có biên độ > 3 × trung vị = cử động */
#define PPG_MAX_BLOCKS    64
#define PPG_REFR2_FRAC    0.5f    /* lượt 2: khoảng trơ = 0.5 × trung vị khoảng nhịp (bỏ sóng dội/dicrotic) */

typedef struct {
    int   n_beats;    /* số đỉnh tìm được */
    int   n_ibi;      /* số khoảng nhịp hợp lệ */
    float hr_bpm;     /* 60 / trung vị khoảng nhịp */
    float ibi_cv;     /* độ lệch chuẩn / trung bình khoảng nhịp hợp lệ (nhạy với nhiễu – chỉ ghi nhật ký) */
    float ibi_rcv;    /* CV "bền": 1.4826 × MAD / trung vị – vài khoảng nhịp sai (cử động, sóng dội)
                         hầu như không đổi; rung nhĩ (khoảng nhịp tản đều) vẫn cao. DÙNG ĐỂ CẢNH BÁO. */
    float amp;        /* biên độ AC (phân vị 90 phần sạch) – để ghi nhật ký */
    float art_s;      /* số giây bị bỏ vì cử động */
    int   by_slope;   /* 1 = kết quả từ cách tìm theo sườn lên, 0 = theo đỉnh */
    int   ok;         /* >= 5 khoảng nhịp hợp lệ */
} ppg_beats_t;

/* ir: n mẫu thô; fs: mẫu/giây; work: bộ đệm >= 2*n float. Trả về ok. */
int ppg_beats_analyze(const float *ir, int n, int fs, float *work, ppg_beats_t *out);

#ifdef __cplusplus
}
#endif
#endif
