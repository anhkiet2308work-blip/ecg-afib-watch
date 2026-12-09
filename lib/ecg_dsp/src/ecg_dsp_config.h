#pragma once
/* =====================================================================
 *  ecg_dsp_config.h – hằng số của thư viện DSP (C thuần, dùng chung
 *  cho firmware ESP32 và Python/ctypes). Đổi ở đây là đổi cả hai phía.
 * ===================================================================== */

#define ECG_FS_HZ               300     /* tần số lấy mẫu (bằng dataset CinC 2017) */
#define ECG_MAX_BEATS           256     /* số đỉnh R tối đa xử lý trong 1 cửa sổ */

/* ---------- Pan–Tompkins ---------- */
#define PT_MWI_MS               150     /* cửa sổ tích phân trượt */
#define PT_REFRACTORY_MS        200     /* chu kỳ trơ: 2 QRS không thể gần hơn */
#define PT_TWAVE_MS             360     /* trong 200–360 ms sau QRS: kiểm tra có phải sóng T */
#define PT_LEARN_MS             2000    /* 2 s đầu: học ngưỡng ban đầu */
#define PT_SEARCHBACK_RATIO     1.66f   /* quá 166% RR trung bình mà chưa có QRS -> tìm lại */
#define PT_R_SEARCH_MS          250     /* tìm vị trí R thật trong 250 ms trước đỉnh MWI */

/* ---------- Đặc trưng ---------- */
#define FEAT_SHANNON_BINS       16
#define FEAT_SHANNON_MIN_S      0.2f
#define FEAT_SHANNON_MAX_S      2.0f
#define FEAT_SAMPEN_M           2
#define FEAT_SAMPEN_R           0.2f    /* r = 0.2 × SD(RR) */
#define FEAT_NN50_S             0.05f
#define FEAT_DRR_REL            0.15f   /* |ΔRR| > 15% meanRR */

/* ---------- Chất lượng tín hiệu ---------- */
#define Q_MIN_BPM               30.0f
#define Q_MAX_BPM               220.0f
#define Q_RR_MIN_S              0.27f
#define Q_RR_MAX_S              2.0f
#define Q_TEMPLATE_HALF_MS      100     /* mẫu QRS: ±100 ms quanh R */
#define Q_MAX_LEAD_OFF_FRAC     0.10f
#define Q_MAX_SAT_FRAC          0.10f
#define Q_MAX_RR_OUT_FRAC       0.20f
#define Q_MIN_SQI               0.50f
#define Q_MIN_RR_COUNT          5       /* ít hơn 5 khoảng RR thì không tính đặc trưng được */
