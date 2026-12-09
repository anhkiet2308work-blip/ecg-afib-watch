#pragma once
// SINH TỰ ĐỘNG bởi tools/make_sim.py – KHÔNG sửa tay.
// Bản ghi ECG THẬT từ PhysioNet/CinC Challenge 2017 (ODC-By), 300 Hz, 30 s, int16 (đơn vị gốc của dataset).
// Dùng cho chế độ GIẢ LẬP (demo): đồng hồ phát lại như đang đo, AI phân tích như thường.
#include <stdint.h>

#define SIM_N_SIGNALS 5
#define SIM_N_SAMPLES 9000

struct SimSignal { const char *name; const char *record; uint8_t expected; const int16_t *data; };
extern const SimSignal SIM_SIGNALS[SIM_N_SIGNALS];

