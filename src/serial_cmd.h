#pragma once
// serial_cmd – giao thức USB serial (dòng lệnh văn bản + khối nhị phân cho replay)
//
//  Lệnh (kết thúc bằng '\n'):
//    PING                 -> PONG
//    INFO                 -> JSON thông tin firmware/model
//    REPLAY <n>           -> sau dòng lệnh gửi n mẫu int16 little-endian (300 Hz, n <= 9000).
//                            Firmware BỎ QUA ADC, chạy đúng pipeline, trả 1 dòng JSON {"type":"result",...}
//    MEASURE              -> bắt đầu đo ECG (như bấm nút)
//    STREAM <0|1>         -> bật/tắt in "ecg:<mV>" từng mẫu trong lúc đo (cho logger.py)
//    TIME <unix_epoch>    -> đặt giờ (giờ địa phương, đã cộng múi giờ)
//    PPG                  -> đo PPG 30 s, in JSON
//    SLEEP                -> ngủ sâu ngay
#include <Arduino.h>
#include "analysis.h"

struct SerialHooks {
    void (*start_measure)();
    void (*run_ppg)();
    void (*sleep_now)();
};

void serial_cmd_init(float *buf, float *work, const SerialHooks &hooks);
void serial_cmd_poll();                     // gọi trong loop()
bool serial_stream_enabled();
void serial_print_result(const char *source, const AnalysisResult &r, float fs_measured,
                         uint32_t missed, float lead_off_frac, float sat_frac);
