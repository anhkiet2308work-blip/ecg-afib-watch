#pragma once
// store – lưu bền trong NVS (flash): thông tin WiFi + lịch sử đo (ECG, PPG nền)
#include <Arduino.h>

#pragma pack(push, 1)
struct HistEcg {             // 16 B
    uint32_t t;              // epoch (s); < 1.7e9 = chưa đồng bộ giờ
    uint8_t  label;          // 0 N, 1 AF, 2 Khác, 3 Đo lại
    uint8_t  hr;             // bpm (0 = không có)
    uint16_t n_r;
    float    p_af;
    uint32_t quality;
};
struct HistPpg {             // 8 B
    uint32_t t;
    uint8_t  hr;             // bpm (0 = không đo được)
    uint8_t  flags;          // bit0 ok, bit1 có ngón tay, bit2 cảnh báo
    uint16_t cv_milli;       // CV khoảng nhịp × 1000
};
#pragma pack(pop)

void store_init();

bool store_wifi_get(char *ssid, size_t ssid_len, char *pass, size_t pass_len);
void store_wifi_set(const char *ssid, const char *pass);
void store_wifi_clear();

void store_add_ecg(const HistEcg &e);
void store_add_ppg(const HistPpg &p);
// Đọc theo thứ tự cũ -> mới; trả về số bản ghi
int store_get_ecg(HistEcg *out, int max);
int store_get_ppg(HistPpg *out, int max);
void store_clear_history();
