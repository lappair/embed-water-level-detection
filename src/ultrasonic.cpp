#include "ultrasonic.h"
#include "config.h"
#include "power_manager.h"
#include "driver/gpio.h"
#include "esp_timer.h"

namespace {
volatile int64_t s_echoStartUs  = 0;
volatile int64_t s_echoEndUs    = 0;
volatile bool    s_echoCaptured = false;

void IRAM_ATTR onEchoChange() {
    const int64_t now = esp_timer_get_time();
    if (gpio_get_level(static_cast<gpio_num_t>(PIN_ECHO)) == 1) {
        s_echoStartUs = now;
    } else if (s_echoStartUs > 0 && !s_echoCaptured) {
        s_echoEndUs    = now;
        s_echoCaptured = true;
    }
}
}  // namespace

void ultrasonicInit() {
    pinMode(PIN_TRIG, OUTPUT);
    digitalWrite(PIN_TRIG, LOW);
    pinMode(PIN_ECHO, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_ECHO), onEchoChange, CHANGE);
}

void ultrasonicDeinit() {
    detachInterrupt(digitalPinToInterrupt(PIN_ECHO));
    digitalWrite(PIN_TRIG, LOW);
}

float ultrasonicPingCm() {
    // Wait briefly if ECHO is still high from a stray pulse.
    const int64_t guardStart = esp_timer_get_time();
    while (gpio_get_level(static_cast<gpio_num_t>(PIN_ECHO)) == 1) {
        if ((esp_timer_get_time() - guardStart) > 5000LL) {
            return -1.0f;
        }
    }

    s_echoStartUs  = 0;
    s_echoEndUs    = 0;
    s_echoCaptured = false;

    digitalWrite(PIN_TRIG, LOW);
    delayMicroseconds(2);
    digitalWrite(PIN_TRIG, HIGH);
    delayMicroseconds(10);
    digitalWrite(PIN_TRIG, LOW);

    // Allow ~5 ms for HC-SR04 8-cycle 40 kHz burst before ECHO rises, plus max echo window.
    const int64_t deadlineUs = esp_timer_get_time() + static_cast<int64_t>(ECHO_TIMEOUT_US) + 5000LL;
    while (!s_echoCaptured) {
        if (esp_timer_get_time() > deadlineUs) {
            return -1.0f;
        }
    }

    const int64_t pulseUs = s_echoEndUs - s_echoStartUs;
    if (pulseUs <= 0 || pulseUs > static_cast<int64_t>(ECHO_TIMEOUT_US)) {
        return -1.0f;
    }

    const float distCm = (static_cast<float>(pulseUs) * 0.0343f) * 0.5f;
    if (distCm < PING_MIN_CM || distCm > PING_MAX_CM) {
        return -1.0f;
    }
    return distCm;
}

float ultrasonicComputeMedian(const float* samples, uint8_t count) {
    if (count == 0 || samples == nullptr) {
        return -1.0f;
    }

    float sorted[16];
    const uint8_t n = (count > 16) ? 16 : count;
    for (uint8_t i = 0; i < n; ++i) {
        sorted[i] = samples[i];
    }

    for (uint8_t i = 1; i < n; ++i) {
        const float key = sorted[i];
        int8_t j = static_cast<int8_t>(i) - 1;
        while (j >= 0 && sorted[j] > key) {
            sorted[j + 1] = sorted[j];
            --j;
        }
        sorted[j + 1] = key;
    }

    if (n % 2 == 1) {
        return sorted[n / 2];
    }
    return 0.5f * (sorted[(n / 2) - 1] + sorted[n / 2]);
}

void ultrasonicComputeTankLevel(float distanceCm, float tankHeightCm, float deadzoneCm,
                                float& waterHeightCm, float& levelPercent) {
    const float effectiveSpan = tankHeightCm - deadzoneCm;
    float height = tankHeightCm - distanceCm;
    if (height < 0.0f) {
        height = 0.0f;
    } else if (height > effectiveSpan && effectiveSpan > 0.0f) {
        height = effectiveSpan;
    }

    waterHeightCm = height;
    levelPercent  = (effectiveSpan > 0.0f) ? (height / effectiveSpan) * 100.0f : 0.0f;
}

TankMeasurement ultrasonicMeasureBurst(uint8_t pingCount, uint64_t lightSleepMs) {
    TankMeasurement result = {};
    result.totalSamples = pingCount;

    float valid[16];
    const uint8_t n = (pingCount > 16) ? 16 : pingCount;

    for (uint8_t i = 0; i < n; ++i) {
        const float d = ultrasonicPingCm();
        if (d > 0.0f) {
            valid[result.validSamples++] = d;
        }

        // Mandatory >=60 ms acoustic echo settling gap handled in Light Sleep instead of delay().
        if (i + 1 < n && lightSleepMs > 0) {
            result.lightSleepUs += powerEnterLightSleepMs(lightSleepMs);
        }
    }

    if (result.validSamples > 0) {
        result.distanceCm = ultrasonicComputeMedian(valid, result.validSamples);
        ultrasonicComputeTankLevel(result.distanceCm, TANK_HEIGHT_CM, SENSOR_DEADZONE_CM,
                                   result.waterHeightCm, result.levelPercent);
        result.ok = true;
    }
    return result;
}
