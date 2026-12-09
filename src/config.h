#pragma once
// =====================================================================
//  config.h – MỌI hằng số của firmware đồng hồ ECG/AFib đặt tại đây.
//  (Hằng số thuật toán DSP: lib/ecg_dsp/src/ecg_dsp_config.h;
//   luật an toàn: lib/watch_logic/src/watch_logic.h; model: lib/model/model_meta.h)
// =====================================================================

#define FW_VERSION      "0.5.0"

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
#define ECG_SETTLE_RESET_MS 300    // pha ổn định: hở liên tục >= 0.3 s -> đếm lại 3 s từ đầu
#define ECG_WAIT_FINGER_MS 30000   // chờ ngón tay tối đa 30 s rồi huỷ
#define ECG_LEAD_OFF_ABORT_MS 4000 // hở điện cực liên tục quá lâu khi đang ghi -> huỷ, báo "Đặt ngón tay lên núm"
#define ECG_SAMPLE_TASK_PRIO  10
#define ECG_SAMPLE_TASK_CORE  1

// ---------- Pin / USB ----------
#define BAT_DIVIDER     2.0f
#define BAT_SAMPLES     32
// Ngưỡng phát hiện USB bằng ADC ở GPIO10. Đã đo: cắm USB ~2480 mV. TẠM 2300 mV – hiệu chỉnh lại
// từ nhật ký (dòng "THUC ... usb_mv=" và "DO tu choi: USB ... usb_mv=") khi chạy pin.
#define USB_DET_MV_THRESH 2150   // hiệu chỉnh 09/12 từ nhật ký: cắm USB 2468–2480 mV, chạy pin 1833–1845 mV
                                 // (pin cấp ngược ra chân 5V qua mạch sạc) -> ngưỡng ở giữa

// ---------- Nút ----------
#define BTN_DEBOUNCE_MS 30
#define BTN_LONG_MS     1500

// ---------- Giao diện ----------
#define UI_RESULT_MS    30000   // màn hình kết quả tự tắt sau 30 s (người dùng xin lâu hơn)
#define UI_IDLE_MS      20000   // màn hình chờ tự tắt sau 20 s
#define UI_FPS          20

// ---------- PPG (MAX30102) ----------
#define PPG_MEASURE_S   30
#define PPG_SPS         25      // 100 sps, trung bình 4 -> 25 mẫu/s
#define PPG_LED_MA_REG  0x32    // ~10 mA (0.2 mA/bước). 09/12: 0x24 (~7 mA) ở cổ tay chỉ cho biên độ AC ~52 trên IR ~109k
#define PPG_ALERT_CONSECUTIVE 2 // theo dõi nền: chỉ bật cảnh báo khi 2 lần đo liên tiếp đều bất thường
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
#define SERIAL_RX_BUF   20480   // > 2 × 9000 B: chứa trọn 1 khối replay (đã đo: 256 B mặc định -> mất dữ liệu)

// ---------- WiFi / cài đặt / OTA (Phase 8) ----------
#define BTN_PORTAL_HOLD_MS   5000    // giữ nút 5 s ở màn hình chờ -> phát WiFi cài đặt
#define PORTAL_SSID_PREFIX   "ECG-Watch-"   // + 4 ký tự cuối MAC
#define PORTAL_TIMEOUT_MS    300000  // tự tắt điểm phát sau 5 phút không ai dùng
#define PORTAL_IP            192, 168, 4, 1
#define WIFI_CONNECT_TIMEOUT_MS 15000
#ifndef OTA_GH_REPO
#define OTA_GH_REPO          "anhkiet2308work-blip/ecg-afib-watch"   // repo GitHub công khai chứa bản phát hành
#endif
#define OTA_MANIFEST_URL     "https://github.com/" OTA_GH_REPO "/releases/latest/download/manifest.json"
#define OTA_MANIFEST_MAX     1024    // byte
#define OTA_MIN_VBAT_V       3.70f   // không cập nhật khi pin yếu (trừ khi cắm USB)
#define OTA_HTTP_TIMEOUT_MS  15000
#define OTA_SIGN_PREFIX      "ecgwatch-fw|"          // chuỗi ký = prefix + version|size|sha256

// ---------- Lịch sử (NVS) ----------
#define HIST_ECG_N           30      // 30 lần đo ECG gần nhất
#define HIST_PPG_N           144     // 144 lần đo PPG nền (= 1 ngày với chu kỳ 10 phút)

// ---------- Nhật ký sửa lỗi (dlog) ----------
#define DLOG_RAM_BYTES   4096
#define DLOG_LINE_MAX    200
#define DLOG_FILE        "/log.txt"
#define DLOG_FILE_OLD    "/log.old"
#define DLOG_FILE_MAX    40000     // byte; vượt thì xoay vòng (giữ 1 file cũ) -> tối đa ~80 KB
#define DLOG_FLUSH_MS    60000     // xả RAM xuống flash mỗi 60 s khi đang thức
