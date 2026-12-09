#pragma once
// ecg_acq – thu tín hiệu AD8232 ở 300 Hz bằng timer phần cứng + task ưu tiên cao.
#include <Arduino.h>
#include "config.h"

enum EcgAcqPhase : uint8_t { ACQ_IDLE, ACQ_SETTLE, ACQ_RECORD, ACQ_DONE };

struct EcgAcqStatus {
    EcgAcqPhase phase;
    uint32_t n;              // số mẫu đã ghi (pha RECORD)
    uint32_t lead_off;       // số mẫu có LO+/LO− = 1
    uint32_t saturated;      // số mẫu chạm ray ADC
    uint32_t missed;         // số tick bị lỡ (phải = 0)
    uint32_t lead_off_run_ms;// thời gian hở điện cực liên tục hiện tại
    float    fs_measured;    // tần số lấy mẫu đo được
    bool     lead_off_now;
    uint32_t lo_plus, lo_minus;   // số mẫu LO+ / LO− = 1 trong pha ghi (chẩn đoán điện cực)
    uint32_t settle_wait_ms;      // đã chờ bao lâu trong pha ổn định (chờ ngón tay)
    uint32_t settle_left_ms;      // còn bao lâu nữa (chỉ giảm khi đang tiếp xúc)
};

void  ecg_acq_init();
// Bật AD8232, chờ ổn định ECG_SETTLE_MS rồi ghi ECG_RECORD_S giây vào buf (mV, float).
void  ecg_acq_start(float *buf);
// GIẢ LẬP (demo): phát lại bản ghi int16 ở đúng 300 Hz thay cho ADC; bỏ pha ổn định, không bật AD8232.
void  ecg_acq_start_sim(float *buf, const int16_t *sig, uint32_t n);
bool  ecg_acq_is_sim();
void  ecg_acq_stop();                 // dừng sớm (huỷ), tắt AD8232
EcgAcqStatus ecg_acq_status();
// Lấy mẫu đã lọc mới nhất cho hiển thị (vòng đệm). Trả về số mẫu chép.
int   ecg_acq_display(float *out, int max_n);
bool  ecg_lead_off();                 // đọc LO± hiện tại (chỉ hợp lệ khi SDN=HIGH)
