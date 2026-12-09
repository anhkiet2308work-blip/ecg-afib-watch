#pragma once
// ble_srv – BLE (NimBLE): Battery 0x180F, Heart Rate 0x180D, service riêng ECG.
//
// Service riêng  8d1c0001-6b0e-4f4a-9a3c-2a6e5f7c1e01
//   8d1c0002 ECG stream (NOTIFY): [u16 seq][i16 mV × k]   (k tự chọn theo MTU, tối đa 60)
//   8d1c0003 Kết quả  (NOTIFY + READ): gói nhị phân little-endian (xem BleResultPacket)
//   8d1c0004 Lệnh     (WRITE): 0x01 bắt đầu đo | 0x02 <u16 n> bắt đầu replay | 0x03 <i16 × m> dữ liệu replay
//                              | 0x04 <u32 epoch> đặt giờ
#include <Arduino.h>
#include "analysis.h"

#define BLE_DEVICE_NAME   "ECG-AFib-Watch"
#define BLE_SVC_UUID      "8d1c0001-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_ECG_UUID      "8d1c0002-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_RESULT_UUID   "8d1c0003-6b0e-4f4a-9a3c-2a6e5f7c1e01"
#define BLE_CMD_UUID      "8d1c0004-6b0e-4f4a-9a3c-2a6e5f7c1e01"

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

void ble_init(void (*start_measure)(), float *buf, float *work);
void ble_poll();                                   // gọi trong loop(): xử lý lệnh, replay
bool ble_connected();
void ble_publish_result(const AnalysisResult &r);
void ble_publish_hr(float bpm);
void ble_set_battery(int pct);
void ble_stream_samples(const float *buf, uint32_t n_available);  // gửi các mẫu mới
void ble_stream_reset();
