#pragma once
// ppg – driver MAX30102 tối giản (đọc thanh ghi trực tiếp) + tìm nhịp từ tín hiệu IR.
#include <Arduino.h>

struct PpgResult {
    bool  ok;           // đủ dữ liệu và có ngón tay
    bool  finger;
    int   n_beats;
    float hr_bpm;
    float ibi_cv;       // hệ số biến thiên khoảng nhịp (nhạy nhiễu – chỉ ghi nhật ký)
    float art_s;        // số giây bị bỏ vì cử động
    int   by_slope;     // 1 = tìm nhịp theo sườn lên
    float ibi_rcv;      // CV bền (MAD/trung vị) – dùng để cảnh báo nhịp không đều
    float amp;          // biên độ AC (phân vị 90) – ghi nhật ký để đánh giá chất lượng đeo
    uint32_t ir_mean;   // mức IR trung bình (tiếp xúc da)
};

bool ppg_init();               // kiểm tra PART_ID, đặt chế độ shutdown
void ppg_shutdown();           // tắt LED, tiêu thụ ~0.7 µA
// Đo PPG trong seconds giây (chặn), gọi cb(ir) mỗi mẫu nếu khác null (để vẽ). Tự shutdown sau đo.
PpgResult ppg_measure(int seconds, void (*cb)(uint32_t ir) = nullptr);
// Dữ liệu IR thô của lần đo gần nhất (để xuất qua Serial lệnh PPGRAW, chỉnh thuật toán)
const float *ppg_last_raw(int *n);
