#pragma once
/* =====================================================================
 *  watch_logic.h – luật quyết định & an toàn của đồng hồ (C thuần, có unit test).
 *  Python (ml/train.py: system_predict) dùng ĐÚNG luật này khi đánh giá.
 * ===================================================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Ngưỡng an toàn ---- */
#define WL_VBAT_MIN_V          3.40f   /* dưới mức này: pin yếu, không đo */
#define WL_PPG_ALERT_BPM       120.0f  /* nhịp nghỉ > 120 bpm -> nhắc đo ECG */
#define WL_PPG_ALERT_CV        0.09f   /* CV BỀN (MAD/trung vị) khoảng nhịp PPG > 0.09 -> nhịp không đều.
                                          09/12: ~430 bản ghi CinC giả lập PPG (sạch/mạch yếu+sóng dội/cử động):
                                          báo nhầm 9.4%, phát hiện rung nhĩ 84.4% (thuật toán cũ: 10–80% / 80–99%).
                                          Người dùng duyệt mức ~10% / ~81%; 0.09 tốt hơn cả 2. */
#define WL_PPG_MIN_BEATS       10      /* ít hơn -> PPG không tin cậy, không cảnh báo */

typedef enum {
    WL_START_OK = 0,
    WL_START_REFUSE_USB,     /* đang cắm sạc: dòng rò từ USB/laptop + nhiễu -> "Rút sạc để đo" */
    WL_START_LOW_BATTERY,    /* V_bat < 3.4 V -> "Pin yếu" */
} wl_start_t;

typedef enum {
    WL_LABEL_NORMAL = 0,     /* "Bình thường" */
    WL_LABEL_AF     = 1,     /* "Nghi rung nhĩ – nên đi khám" */
    WL_LABEL_OTHER  = 2,     /* "Nhịp bất thường khác" */
    WL_LABEL_RETRY  = 3,     /* tín hiệu nhiễu / điện cực hở -> chỉ "Đo lại", KHÔNG đoán nhãn */
} wl_label_t;

/* Được phép bắt đầu đo ECG không? usb_present: GPIO10 HIGH. */
wl_start_t wl_check_start(int usb_present, float vbat_v);

/* Quyết định nhãn cuối:
 *   1) quality & gate_mask != 0  -> RETRY (không bao giờ đoán bừa khi tín hiệu xấu)
 *   2) proba[AF] >= af_threshold -> AF
 *   3) ngược lại: lớp có xác suất lớn nhất trong {N, Khác, Nhiễu}; Nhiễu -> RETRY */
wl_label_t wl_decide(const float proba[4], uint32_t quality, uint32_t gate_mask, float af_threshold);

/* Cảnh báo từ PPG khi theo dõi nền: 1 = nên bật màn hình nhắc đo ECG */
int wl_ppg_alert(float hr_bpm, float ibi_cv, int n_beats);

#ifdef __cplusplus
}
#endif
