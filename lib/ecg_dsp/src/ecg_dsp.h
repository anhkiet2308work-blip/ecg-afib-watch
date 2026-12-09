#pragma once
/* =====================================================================
 *  ecg_dsp.h – API thư viện xử lý ECG một đạo trình (C99 thuần, float,
 *  không cấp phát động). Dùng chung cho firmware và Python (ctypes).
 *
 *  Chuỗi xử lý:  tín hiệu thô ─► lọc 0.5–40 Hz + notch 50 Hz
 *                ─► Pan–Tompkins tìm đỉnh R ─► chất lượng ─► 12 đặc trưng RR
 * ===================================================================== */
#include <stdint.h>
#include "ecg_dsp_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------- Bộ lọc biquad (dùng được theo thời gian thực, từng mẫu) ---------- */
typedef struct {
    float z1, z2;   /* trạng thái Direct Form II transposed */
} ecg_biquad_state_t;

typedef struct {
    ecg_biquad_state_t bp[2];     /* thông dải 0.5–40 Hz */
    ecg_biquad_state_t notch[1];  /* notch 50 Hz */
    float x0;                     /* mức DC ban đầu được trừ đi (tránh quá độ lúc khởi động) */
} ecg_filter_t;

/* Khởi tạo bộ lọc; x0 = mẫu đầu tiên (để trừ mức DC, ví dụ ~1650 mV của AD8232) */
void  ecg_filter_init(ecg_filter_t *f, float x0);
/* Lọc 1 mẫu: trả về tín hiệu đã lọc 0.5–40 Hz + notch 50 Hz */
float ecg_filter_step(ecg_filter_t *f, float x);

/* ---------- Đặc trưng ---------- */
enum {
    F_HR = 0,        /* nhịp tim trung bình (bpm) */
    F_MEAN_RR,       /* RR trung bình (s) */
    F_SDNN,          /* độ lệch chuẩn RR (s) */
    F_RMSSD,         /* căn trung bình bình phương ΔRR (s) */
    F_PNN50,         /* tỉ lệ |ΔRR| > 50 ms */
    F_CV,            /* SDNN / meanRR */
    F_SHANNON,       /* entropy Shannon của histogram RR (bit) */
    F_SAMPEN,        /* sample entropy của RR */
    F_MAD,           /* median absolute deviation của RR (s) */
    F_DRR_REL,       /* tỉ lệ |ΔRR| > 15% meanRR */
    F_N_BEATS,       /* số đỉnh R */
    F_SQI,           /* chỉ số chất lượng 0–1 */
    ECG_N_FEATURES
};

/* ---------- Cờ chất lượng (bitmask) ---------- */
enum {
    ECG_Q_OK             = 0,
    ECG_Q_LEAD_OFF       = 1 << 0,  /* điện cực hở */
    ECG_Q_SATURATED      = 1 << 1,  /* tín hiệu chạm ray */
    ECG_Q_TOO_FEW_BEATS  = 1 << 2,  /* < 30 bpm hoặc quá ít RR */
    ECG_Q_TOO_MANY_BEATS = 1 << 3,  /* > 220 bpm */
    ECG_Q_RR_OUTLIERS    = 1 << 4,  /* nhiều RR phi sinh lý */
    ECG_Q_LOW_SQI        = 1 << 5,  /* hình dạng QRS không nhất quán (nhiễu) */
};

typedef struct {
    int      n_r;                       /* số đỉnh R tìm được */
    int      r_idx[ECG_MAX_BEATS];      /* vị trí đỉnh R (chỉ số mẫu) */
    int      polarity;                  /* +1: R dương, -1: R âm */
    float    features[ECG_N_FEATURES];
    uint32_t quality;                   /* bitmask ECG_Q_* (0 = tốt) */
    float    template_corr;             /* tương quan trung bình với mẫu QRS */
} ecg_result_t;

/* Tìm đỉnh R bằng Pan–Tompkins trên tín hiệu ĐÃ lọc y[n].
 * work: bộ nhớ tạm >= n float. Trả về số đỉnh R (ghi vào r_idx, tối đa max_r). */
int ecg_detect_r(const float *y, int n, float *work, int *r_idx, int max_r, int *polarity_out);

/* Tính 12 đặc trưng từ vị trí đỉnh R. sqi được ghi vào F_SQI. */
void ecg_compute_features(const int *r_idx, int n_r, float sqi, float *feat);

/* Phân tích trọn gói 1 cửa sổ:
 *   x              : tín hiệu thô (đơn vị bất kỳ, ví dụ mV), n mẫu ở ECG_FS_HZ
 *   lead_off_frac  : tỉ lệ mẫu có LO+/LO− = 1 (firmware đo; Python truyền 0)
 *   sat_frac       : tỉ lệ mẫu chạm ray ADC (firmware đo; Python truyền 0)
 *   filt           : buffer n float nhận tín hiệu đã lọc (được phép trùng x)
 *   work           : buffer tạm n float
 */
void ecg_analyze(const float *x, int n, float lead_off_frac, float sat_frac,
                 float *filt, float *work, ecg_result_t *out);

/* Hàm "phẳng" cho Python ctypes (không cần khai báo struct). Trả về n_r. */
int ecg_analyze_flat(const float *x, int n, float lead_off_frac, float sat_frac,
                     float *filt_out, float *work, int *r_idx_out, int max_r,
                     float *feat_out, uint32_t *quality_out);

#ifdef __cplusplus
}
#endif
