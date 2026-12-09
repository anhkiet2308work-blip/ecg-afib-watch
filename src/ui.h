#pragma once
// ui – màn hình OLED SSD1306 128x64 (U8g2, tiếng Việt có dấu)
#include <Arduino.h>

bool ui_init();
void ui_power(bool on);                        // bật/tắt màn hình (tắt = ~10 µA)
void ui_idle(const char *time_str, int bat_pct, bool charging, bool ble);
void ui_message(const char *line1, const char *line2 = nullptr);
// wave: tín hiệu đã lọc; settle = đang chờ ổn định; secs_left: đếm ngược
void ui_measure(const float *wave, int n, int secs_left, bool settle, bool lead_off);
void ui_result(int label, float hr_bpm, float p_af);
void ui_ppg_alert(float hr_bpm);
void ui_progress(const char *title, int pct);
void ui_set_sim(bool on);                      // bật nhãn "GIA LAP" trên màn đo + kết quả
void ui_portal(const char *ssid, const char *pass);
void ui_ppg_measure(int secs_left, int pct, bool finger);   // đếm ngược khi đo PPG
