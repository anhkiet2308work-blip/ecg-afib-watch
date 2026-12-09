#pragma once
// analysis – chạy trọn pipeline trên 1 cửa sổ: ecg_dsp -> model emlearn -> luật quyết định
#include <Arduino.h>
#include "ecg_dsp.h"

struct AnalysisResult {
    ecg_result_t dsp;        // đỉnh R, 12 đặc trưng, cờ chất lượng
    float    proba[4];       // xác suất N, AF, Khác, Nhiễu (model C)
    int      label;          // wl_label_t
    uint32_t t_dsp_us;       // thời gian DSP
    uint32_t t_model_us;     // thời gian suy luận model
};

// x: tín hiệu (bị ghi đè bằng tín hiệu đã lọc), work: n float tạm
void analysis_run(float *x, int n, float lead_off_frac, float sat_frac, float *work, AnalysisResult *out);
const char *analysis_label_name(int label);
