/* watch_logic.c – luật an toàn và quyết định nhãn (xem watch_logic.h) */
#include "watch_logic.h"

wl_start_t wl_check_start(int usb_present, float vbat_v)
{
    /* Ưu tiên USB: khi cắm sạc, điện áp B+ là điện áp mạch sạc chứ không phải pin
     * (đã đo ở test phần cứng), và đo ECG khi đang nối nguồn lưới là không an toàn. */
    if (usb_present) return WL_START_REFUSE_USB;
    if (!(vbat_v >= WL_VBAT_MIN_V)) return WL_START_LOW_BATTERY;   /* bắt cả NaN */
    return WL_START_OK;
}

wl_label_t wl_decide(const float proba[4], uint32_t quality, uint32_t gate_mask, float af_threshold)
{
    if (quality & gate_mask) return WL_LABEL_RETRY;
    if (proba[1] >= af_threshold) return WL_LABEL_AF;
    /* argmax trên N(0), Khác(2), Nhiễu(3); hoà thì ưu tiên chỉ số nhỏ hơn (giống numpy.argmax) */
    int best = 0;
    if (proba[2] > proba[best]) best = 2;
    if (proba[3] > proba[best]) best = 3;
    if (best == 3) return WL_LABEL_RETRY;
    return best == 2 ? WL_LABEL_OTHER : WL_LABEL_NORMAL;
}

int wl_ppg_alert(float hr_bpm, float ibi_cv, int n_beats)
{
    if (n_beats < WL_PPG_MIN_BEATS) return 0;
    return (hr_bpm > WL_PPG_ALERT_BPM) || (ibi_cv > WL_PPG_ALERT_CV);
}
