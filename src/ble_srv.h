#pragma once
// ble_srv – BLE (NimBLE): Battery 0x180F, Heart Rate 0x180D, service riêng ECG.
//
// Service riêng  8d1c0001-6b0e-4f4a-9a3c-2a6e5f7c1e01
//   8d1c0002 ECG stream (NOTIFY): [u16 seq][i16 mV × k]   (k tự chọn theo MTU, tối đa 60)
//   8d1c0003 Kết quả  (NOTIFY + READ): gói nhị phân little-endian (xem BleResultPacket)
//   8d1c0004 Lệnh     (WRITE): 0x01 bắt đầu đo | 0x02 <u16 n> bắt đầu replay | 0x03 <i16 × m> dữ liệu replay
//                              | 0x04 <u32 epoch> đặt giờ | 0x05 mở điểm phát WiFi cài đặt
//                              | 0x07 <u8 install> kiểm tra (0) / cài (1) bản cập nhật OTA
//                              | 0x08 gửi lịch sử qua 0006 | 0x09 xoá lịch sử | 0x0A đo PPG ngay | 0x0B quên WiFi
//                              | 0x0C gửi nhật ký qua 0008 | 0x0D xoá nhật ký
//                              | 0x0E <u8 i> GIẢ LẬP: phát lại bản ghi mẫu i (0..SIM_N_SIGNALS-1) như đang đo
//   8d1c0005 Trạng thái (READ + NOTIFY): JSON UTF-8 {"fw","wifi","stage","pct","detail"}
//   8d1c0006 Lịch sử   (NOTIFY): [u8 loại][u16 chỉ số][dữ liệu]; loại 1 = HistEcg 16 B, 2 = HistPpg 8 B,
//                                0xFF = kết thúc [u16 số ECG][u16 số PPG]
//   8d1c0007 WiFi      (WRITE, BẮT BUỘC MÃ HOÁ – ghép đôi LE Secure Connections):
//                                [u8 len][SSID][u8 len][mật khẩu]
//   8d1c0008 Nhật ký   (NOTIFY): [u16 seq][văn bản UTF-8]; gói seq = 0xFFFF là kết thúc ([u32 tổng byte])
#include <Arduino.h>
#include "analysis.h"

#define BLE_DEVICE_NAME   "ECG-AFib-Watch"
#define BLE_SVC_UUID      "8d1c0001-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_ECG_UUID      "8d1c0002-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_RESULT_UUID   "8d1c0003-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_CMD_UUID      "8d1c0004-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_STATUS_UUID   "8d1c0005-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_HIST_UUID     "8d1c0006-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_WIFI_UUID     "8d1c0007-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_LOG_UUID      "8d1c0008-6b0e-4f4a-9a3c-2a6e5f7c1e01"

#pragma pack(push, 1)
struct BleResultPacket {
    uint8_t  version;        // = 1
    uint8_t  label;          // 0 N, 1 AF, 2 Khác, 3 Đo lại
    uint16_t n_r;
    uint32_t quality;
    float    proba[4];
    float    features[12];
    uint32_t t_model_us;
};
#pragma pack(pop)

// Các việc nặng (đo, WiFi, OTA) chạy trong loop() của main qua các hook này
struct BleHooks {
    void (*start_measure)();
    void (*open_portal)();
    void (*ota)(bool install);
    void (*ppg_now)();
    void (*wifi_saved)();          // vừa nhận SSID/mật khẩu mới -> thử kết nối
    void (*simulate)(int idx);     // chế độ giả lập
};
void ble_init(const BleHooks &hooks, float *buf, float *work);
void ble_status(const char *json);                 // cập nhật + notify đặc tính trạng thái
void ble_poll();                                   // gọi trong loop(): xử lý lệnh, replay
bool ble_connected();
void ble_shutdown();                               // gọi trước khi ngủ sâu
void ble_publish_result(const AnalysisResult &r);
void ble_publish_hr(float bpm);
void ble_set_battery(int pct);
void ble_stream_samples(const float *buf, uint32_t n_available);  // gửi các mẫu mới
void ble_stream_reset();
