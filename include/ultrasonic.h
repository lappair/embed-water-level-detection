#pragma once

#include <Arduino.h>

struct TankMeasurement {
    float    distanceCm;
    float    waterHeightCm;
    float    levelPercent;
    uint8_t  validSamples;
    uint8_t  totalSamples;
    uint64_t lightSleepUs;
    bool     ok;
};

void ultrasonicInit();
void ultrasonicDeinit();

// Single HC-SR04 ping via ECHO interrupt + esp_timer. Returns -1.0f on timeout/anomaly.
float ultrasonicPingCm();

// Pure median filter over valid samples (returns -1.0f if count == 0).
float ultrasonicComputeMedian(const float* samples, uint8_t count);

// Pure conversion from measured air gap to water height & fill percentage.
void ultrasonicComputeTankLevel(float distanceCm, float tankHeightCm, float deadzoneCm,
                                float& waterHeightCm, float& levelPercent);

// Runs pingCount pings with lightSleepMs (esp_light_sleep_start) between consecutive pings.
TankMeasurement ultrasonicMeasureBurst(uint8_t pingCount, uint64_t lightSleepMs);
