#pragma once
// =====================================================================
//  config.h – MỌI hằng số của firmware đồng hồ ECG/AFib đặt tại đây.
//  (Hằng số thuật toán DSP: lib/ecg_dsp/src/ecg_dsp_config.h;
//   luật an toàn: lib/watch_logic/src/watch_logic.h; model: lib/model/model_meta.h)
// =====================================================================

#define FW_VERSION      "0.4.0"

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
#define I2C_FREQ_HZ     400000  // OLED + MAX30102 đều hỗ trợ 400 kHz (test phần cứng dùng 100 kHz; hạ nếu lỗi bus)
#define ADDR_OLED       0x3C
#define ADDR_MAX30102   0x57

// ---------- ECG ----------
#define ECG_FS_HZ_FW    300     // phải bằng ECG_FS_HZ trong ecg_dsp_config.h (kiểm tra bằng static_assert)
#define ECG_TIMER_HZ    1000000 // timer 1 MHz
#define ECG_TIMER_TICKS 3333    // 1e6/3333 = 300.03 Hz (sai 0.01%, đã đo trên board)
#define ECG_OVERSAMPLE  4       // đọc ADC 4 lần mỗi tick rồi lấy trung bình (giảm nhiễu ADC)
#define ECG_RECORD_S    30
#define ECG_SETTLE_MS   3000    // AD8232 cần ~3 s hồi phục sau khi bật SDN (đã đo)
#define ECG_N_SAMPLES   (ECG_FS_HZ_FW * ECG_RECORD_S)
#define ECG_RAIL_LOW_MV 50      // ngưỡng bão hoà ADC (đã đo: ray trên ~3153 mV)
#define ECG_RAIL_HIGH_MV 3100
#define ECG_LEAD_OFF_ABORT_MS 4000 // hở điện cực liên tục quá lâu khi đang ghi -> huỷ, báo "Đặt ngón tay lên núm"
#define ECG_SAMPLE_TASK_PRIO  10
#define ECG_SAMPLE_TASK_CORE  1

// ---------- Pin / USB ----------
#define BAT_DIVIDER     2.0f
#define BAT_SAMPLES     32

// ---------- Nút ----------
#define BTN_DEBOUNCE_MS 30
#define BTN_LONG_MS     1500

// ---------- Giao diện ----------
#define UI_RESULT_MS    10000   // màn hình kết quả tự tắt sau 10 s
#define UI_IDLE_MS      10000   // màn hình chờ tự tắt sau 10 s
#define UI_FPS          20

// ---------- PPG (MAX30102) ----------
#define PPG_MEASURE_S   30
#define PPG_SPS         25      // 100 sps, trung bình 4 -> 25 mẫu/s
#define PPG_LED_MA_REG  0x24    // ~7 mA
#define PPG_FINGER_IR   50000UL // IR > ngưỡng = có ngón tay (đã đo: ~95000 có / ~1100 không)

// ---------- Ngủ sâu / theo dõi ----------
#define MONITOR_PERIOD_S 600    // thức dậy mỗi 10 phút đo PPG
#define MONITOR_ENABLED  1

// ---------- Tính năng ----------
#ifndef FEATURE_BLE
#define FEATURE_BLE      0      // bật ở Phase 5
#endif
#ifndef DEV_ALLOW_USB_MEASURE
#define DEV_ALLOW_USB_MEASURE 0 // CHỈ env supermini_dev; bản chính thức luôn = 0
#endif

// ---------- Serial ----------
#define SERIAL_BAUD     115200
#define REPLAY_TIMEOUT_MS 5000
