#pragma once
#include <Arduino.h>

void  power_init();
bool  power_usb_present();          // điện áp GPIO10 >= USB_DET_MV_THRESH = đang cắm USB/sạc
int   power_usb_mv();               // điện áp đo được ở GPIO10 (mV) – ghi vào nhật ký để hiệu chỉnh
float power_battery_v();            // V_bat (chỉ đúng khi KHÔNG cắm USB – lúc cắm là điện áp mạch sạc)
int   power_battery_pct(float v);   // ước lượng % theo đường cong LiPo
// Ngủ sâu: đánh thức bởi nút (GPIO11 LOW) và/hoặc timer (giây; 0 = không dùng timer)
void  power_deep_sleep(uint32_t timer_s);
enum WakeReason : uint8_t { WAKE_POWER_ON, WAKE_BUTTON, WAKE_TIMER, WAKE_OTHER };
WakeReason power_wake_reason();
