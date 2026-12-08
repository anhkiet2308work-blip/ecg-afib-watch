#pragma once
// =====================================================================
//  config.h – MỌI hằng số của firmware đồng hồ ECG/AFib đặt tại đây.
//  (Phase 0: mới có gán chân; các hằng số khác bổ sung ở Phase 3–6.)
// =====================================================================

// ---------- Gán chân (đã chốt, KHÔNG tự đổi) ----------
#define PIN_ECG_OUT     4   // AD8232 OUTPUT (ADC1)
#define PIN_BAT_ADC     5   // Cầu phân áp pin 100k/100k (ADC1), V_bat = 2 × V_đo
#define PIN_ECG_SDN     6   // AD8232 SDN: LOW = tắt
#define PIN_MAX_INT     7   // MAX30102 INT (active LOW)
#define PIN_I2C_SDA     8
#define PIN_I2C_SCL     9
#define PIN_USB_DET     10  // HIGH = đang cắm USB/sạc
#define PIN_BUTTON      11  // Nút nối GND, INPUT_PULLUP, nguồn đánh thức deep sleep
#define PIN_LO_PLUS     12  // AD8232 LO+ (HIGH = hở, chỉ hợp lệ khi SDN=HIGH)
#define PIN_LO_MINUS    13  // AD8232 LO−

// ---------- I2C ----------
#define I2C_FREQ_HZ     100000
#define ADDR_OLED       0x3C
#define ADDR_MAX30102   0x57

// ---------- ECG ----------
#define ECG_FS_HZ       300     // = tần số dataset PhysioNet CinC 2017
#define ECG_RECORD_S    30
#define ECG_SETTLE_MS   3000    // AD8232 cần ~3 s hồi phục sau khi bật (đã đo ở test phần cứng)
