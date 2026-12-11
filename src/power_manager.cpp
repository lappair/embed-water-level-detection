#include "power_manager.h"
#include "config.h"
#include "driver/gpio.h"
#include "esp_timer.h"

void powerInit() {
    setCpuFrequencyMhz(CPU_FREQ_MHZ);

#if ENABLE_SENSOR_POWER_GATE
    // Release deep-sleep hold before driving the power-gate pin again.
    gpio_hold_dis(static_cast<gpio_num_t>(PIN_SENSOR_PWR));
    pinMode(PIN_SENSOR_PWR, OUTPUT);
    digitalWrite(PIN_SENSOR_PWR, SENSOR_PWR_ACTIVE_HI ? LOW : HIGH);
#endif
}

void powerSensorOn() {
#if ENABLE_SENSOR_POWER_GATE
    digitalWrite(PIN_SENSOR_PWR, SENSOR_PWR_ACTIVE_HI ? HIGH : LOW);
    delay(SENSOR_STABILIZE_MS);
#endif
}

void powerSensorOff() {
#if ENABLE_SENSOR_POWER_GATE
    digitalWrite(PIN_SENSOR_PWR, SENSOR_PWR_ACTIVE_HI ? LOW : HIGH);
    gpio_hold_en(static_cast<gpio_num_t>(PIN_SENSOR_PWR));
    gpio_deep_sleep_hold_en();
#endif
}

uint64_t powerEnterLightSleepMs(uint64_t durationMs) {
    Serial.flush();
    delay(2);  // Ensure final UART stop bits shift out before clock gating.

    const int64_t tStart = esp_timer_get_time();
    esp_sleep_enable_timer_wakeup(durationMs * 1000ULL);
    esp_light_sleep_start();
    const int64_t tEnd = esp_timer_get_time();

    return (tEnd > tStart) ? static_cast<uint64_t>(tEnd - tStart) : 0ULL;
}

[[noreturn]] void powerEnterDeepSleepSec(uint64_t durationSec) {
    powerSensorOff();
    Serial.flush();
    delay(2);

    esp_sleep_enable_timer_wakeup(durationSec * 1000000ULL);
    esp_deep_sleep_start();
    while (true) {}  // Unreachable; satisfies [[noreturn]].
}

const char* powerWakeupReasonStr(esp_sleep_wakeup_cause_t cause) {
    switch (cause) {
        case ESP_SLEEP_WAKEUP_TIMER: return "TIMER";
        case ESP_SLEEP_WAKEUP_EXT0:  return "EXT0";
        case ESP_SLEEP_WAKEUP_EXT1:  return "EXT1";
        default:                     return "COLD_BOOT";
    }
}
