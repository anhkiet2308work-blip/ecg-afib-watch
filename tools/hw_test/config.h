#pragma once
// =====================================================================
//  config.h – Gán chân & hằng số cho firmware TEST PHẦN CỨNG
//  Board: ESP32-S3 SuperMini (ESP32S3FH4R2, flash 4MB QSPI, PSRAM 2MB QSPI)
//  KHÔNG tự đổi gán chân. Không dùng GPIO0/3/45/46 (strapping), 19/20 (USB), ADC2.
// =====================================================================

// ---------- Gán chân ----------
#define PIN_ECG_OUT     4   // AD8232 OUTPUT  (ADC1)
#define PIN_BAT_ADC     5   // Cầu phân áp pin 100k/100k (ADC1), V_bat = 2 × V_đo
#define PIN_ECG_SDN     6   // AD8232 SDN: LOW = tắt AD8232
#define PIN_MAX_INT     7   // MAX30102 INT (active LOW, open-drain)
#define PIN_I2C_SDA     8   // I2C SDA (OLED 0x3C + MAX30102 0x57)
#define PIN_I2C_SCL     9   // I2C SCL
#define PIN_USB_DET     10  // 5V → 100k → GPIO10 → 100k → GND. HIGH = đang cắm USB
#define PIN_BUTTON      11  // Nút bấm nối GND, INPUT_PULLUP
#define PIN_LO_PLUS     12  // AD8232 LO+ : HIGH = điện cực hở (chỉ đúng khi SDN=HIGH)
#define PIN_LO_MINUS    13  // AD8232 LO− : HIGH = điện cực hở

// ---------- I2C ----------
#define I2C_FREQ_HZ     100000
#define ADDR_OLED       0x3C
#define ADDR_MAX30102   0x57
#define MAX30102_PART_ID 0x15

// ---------- OLED ----------
#define OLED_W          128
#define OLED_H          64
#define OLED_TEST_MS    15000

// ---------- MAX30102 ----------
#define MAX_TEST_MS     5000
#define MAX_FINGER_IR   50000UL   // IR > ngưỡng này coi như có ngón tay

// ---------- AD8232 / ECG ----------
#define ECG_FS_HZ       300
#define ECG_TEST_MS     10000
#define ECG_SETTLE_MS   3000      // chờ bộ lọc thông cao AD8232 hồi phục (~3 s, đã đo)
#define ECG_RAIL_LOW_MV 50        // dưới mức này = chạm ray dưới (bão hoà)
#define ECG_RAIL_HIGH_MV 3150     // trên mức này = chạm ray trên
#define ECG_MIN_P2P_MV  100       // biên độ đỉnh-đỉnh tối thiểu để coi là có tín hiệu

// ---------- Pin ----------
#define BAT_DIVIDER     2.0f
#define BAT_SAMPLES     32
#define BAT_MIN_OK_V    3.30f
#define BAT_MAX_OK_V    4.25f
#define BAT_ABSENT_V    1.00f

// ---------- Nút bấm ----------
#define BTN_DEBOUNCE_MS 30
#define BTN_TEST_MS     10000

// ---------- Serial ----------
#define SERIAL_BAUD     115200
