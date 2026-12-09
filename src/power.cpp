// power.cpp – pin, USB, ngủ sâu
#include "power.h"
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#include "config.h"

void power_init()
{
    pinMode(PIN_USB_DET, INPUT);
    pinMode(PIN_BUTTON, INPUT_PULLUP);
    analogRead(PIN_BAT_ADC);                           // core 3.x: chân phải là kênh ADC trước khi đặt suy giảm
    analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);
}

bool power_usb_present()
{
    int highs = 0;
    for (int i = 0; i < 5; i++) highs += digitalRead(PIN_USB_DET);
    return highs >= 3;
}

float power_battery_v()
{
    analogReadMilliVolts(PIN_BAT_ADC);                 // bỏ mẫu đầu
    uint32_t s = 0;
    for (int i = 0; i < BAT_SAMPLES; i++) { s += analogReadMilliVolts(PIN_BAT_ADC); delayMicroseconds(200); }
    return s / (float)BAT_SAMPLES / 1000.0f * BAT_DIVIDER;
}

int power_battery_pct(float v)
{
    // Đường cong xả LiPo gần đúng (V -> %)
    static const float V[] = {3.30f, 3.50f, 3.60f, 3.70f, 3.75f, 3.80f, 3.90f, 4.00f, 4.10f, 4.20f};
    static const int   P[] = {0,     5,     10,    25,    35,    45,    60,    75,    90,    100};
    if (v <= V[0]) return 0;
    for (int i = 1; i < 10; i++)
        if (v < V[i]) return P[i - 1] + (int)((v - V[i - 1]) / (V[i] - V[i - 1]) * (P[i] - P[i - 1]));
    return 100;
}

void power_deep_sleep(uint32_t timer_s)
{
    digitalWrite(PIN_ECG_SDN, LOW);                    // AD8232 tắt
    // Nút GPIO11 (RTC GPIO) kéo LOW -> đánh thức. Giữ pull-up trong lúc ngủ.
    rtc_gpio_pullup_en((gpio_num_t)PIN_BUTTON);
    rtc_gpio_pulldown_dis((gpio_num_t)PIN_BUTTON);
    esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BUTTON, 0);
    if (timer_s) esp_sleep_enable_timer_wakeup((uint64_t)timer_s * 1000000ULL);
    esp_deep_sleep_start();
}

WakeReason power_wake_reason()
{
    switch (esp_sleep_get_wakeup_cause()) {
        case ESP_SLEEP_WAKEUP_EXT0:      return WAKE_BUTTON;
        case ESP_SLEEP_WAKEUP_TIMER:     return WAKE_TIMER;
        case ESP_SLEEP_WAKEUP_UNDEFINED: return WAKE_POWER_ON;
        default:                         return WAKE_OTHER;
    }
}
