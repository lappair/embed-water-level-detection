#include <Arduino.h>
#include "esp_timer.h"
#include "config.h"
#include "power_manager.h"
#include "ultrasonic.h"
#include "telemetry.h"

RTC_DATA_ATTR static uint32_t s_cycleCount        = 0;
RTC_DATA_ATTR static float    s_lastValidDistCm   = -1.0f;

#if POWER_BENCHMARK_MODE != 0
static void runPowerBenchmarkMode() {
#if POWER_BENCHMARK_MODE == 1
    Serial.printf("[BENCH] ACTIVE hold (%llu s loop, CPU %lu MHz, pinging HC-SR04)\n",
                  BENCH_HOLD_SEC, static_cast<unsigned long>(CPU_FREQ_MHZ));
    Serial.flush();
    powerSensorOn();
    ultrasonicInit();
    while (true) {
        const float d = ultrasonicPingCm();
        // Busy-wait active 60 ms so multimeter reads steady active + sensor current.
        const int64_t until = esp_timer_get_time() + (LIGHT_SLEEP_MS * 1000LL);
        while (esp_timer_get_time() < until) {
            __asm__ __volatile__("nop");
        }
        (void)d;
    }
#elif POWER_BENCHMARK_MODE == 2
    Serial.printf("[BENCH] LIGHT SLEEP hold (%llu s per window)\n", BENCH_HOLD_SEC);
    powerSensorOn();
    while (true) {
        powerEnterLightSleepMs(BENCH_HOLD_SEC * 1000ULL);
    }
#elif POWER_BENCHMARK_MODE == 3
    Serial.printf("[BENCH] DEEP SLEEP hold (%llu s)\n", BENCH_HOLD_SEC);
    powerEnterDeepSleepSec(BENCH_HOLD_SEC);
#endif
}
#endif

void setup() {
    const int64_t cycleStartUs = esp_timer_get_time();

    powerInit();
    Serial.begin(115200);

#if POWER_BENCHMARK_MODE != 0
    runPowerBenchmarkMode();
    return;
#endif

    s_cycleCount++;
    const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
    Serial.printf("\n[CYCLE #%lu] Wake=%s | CPU=%lu MHz\n",
                  static_cast<unsigned long>(s_cycleCount),
                  powerWakeupReasonStr(wakeCause),
                  static_cast<unsigned long>(CPU_FREQ_MHZ));

    powerSensorOn();
    ultrasonicInit();
    const TankMeasurement reading = ultrasonicMeasureBurst(PING_COUNT, LIGHT_SLEEP_MS);
    ultrasonicDeinit();
    powerSensorOff();

    if (reading.ok) {
        s_lastValidDistCm = reading.distanceCm;
        Serial.printf("[DATA] Distance=%.2f cm | Water=%.2f cm (%.1f%%) | Valid=%u/%u\n",
                      reading.distanceCm,
                      reading.waterHeightCm,
                      reading.levelPercent,
                      reading.validSamples,
                      reading.totalSamples);
        telemetrySendReading(s_cycleCount, reading);
    } else {
        Serial.printf("[DATA] Sensor timeout/anomaly (0/%u valid). Last=%.2f cm\n",
                      reading.totalSamples, s_lastValidDistCm);
    }

    const int64_t totalAwakeWindowUs = esp_timer_get_time() - cycleStartUs;
    const int64_t activeUs = (totalAwakeWindowUs > static_cast<int64_t>(reading.lightSleepUs))
                                 ? (totalAwakeWindowUs - static_cast<int64_t>(reading.lightSleepUs))
                                 : 0LL;

    Serial.printf("[TIME] t_active=%.2f ms | t_light=%.2f ms | t_deep=%llu ms\n",
                  activeUs / 1000.0,
                  reading.lightSleepUs / 1000.0,
                  DEEP_SLEEP_SEC * 1000ULL);

    powerEnterDeepSleepSec(DEEP_SLEEP_SEC);
}

void loop() {
    // Unused: ESP32 resets cleanly into setup() after every deep-sleep wake-up.
}
