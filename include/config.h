#pragma once

#include <Arduino.h>

// --- Operating Mode ---
// 0 = Normal cycle (wake -> 5x ping + light sleep -> output -> deep sleep)
// 1 = Benchmark Active current (hold active measuring for multimeter/PPK2)
// 2 = Benchmark Light-Sleep current (hold esp_light_sleep_start)
// 3 = Benchmark Deep-Sleep current (hold esp_deep_sleep_start)
#ifndef POWER_BENCHMARK_MODE
#define POWER_BENCHMARK_MODE    0
#endif
#define BENCH_HOLD_SEC          10ULL

// --- Pin Mapping (ESP32-S3-DevKitC-1) ---
// ECHO MUST pass through a 5V -> 3.3V voltage divider (e.g. 1k + 2k ohm)
static constexpr uint8_t PIN_TRIG        = 4;
static constexpr uint8_t PIN_ECHO        = 5;

// Optional high-side / low-side switch to cut HC-SR04 quiescent current in deep sleep
#ifndef ENABLE_SENSOR_POWER_GATE
#define ENABLE_SENSOR_POWER_GATE 0
#endif
static constexpr uint8_t PIN_SENSOR_PWR       = 6;
static constexpr bool    SENSOR_PWR_ACTIVE_HI = true;
static constexpr uint32_t SENSOR_STABILIZE_MS = 20;

// --- Sensor & Filtering ---
static constexpr uint8_t  PING_COUNT         = 5;
static constexpr uint32_t ECHO_TIMEOUT_US    = 25000UL;  // ~4.2 m max round-trip
static constexpr float    PING_MIN_CM        = 2.0f;
static constexpr float    PING_MAX_CM        = 400.0f;

// --- Water Tank Geometry (calibrate to actual container) ---
static constexpr float TANK_HEIGHT_CM        = 100.0f;   // Sensor to tank bottom
static constexpr float SENSOR_DEADZONE_CM    = 2.0f;     // Min sensor clearance at 100% full

// --- Power Management Timings ---
static constexpr uint32_t CPU_FREQ_MHZ       = 80;       // Lowest freq that still supports Wi-Fi
static constexpr uint64_t LIGHT_SLEEP_MS     = 60ULL;    // HC-SR04 datasheet min inter-ping gap
static constexpr uint64_t DEEP_SLEEP_SEC     = 120ULL;   // 2 minutes between cycles

// --- Optional Wi-Fi HTTP POST (compatible with server.py) ---
// Keep 0 for pure ultra-low-power node & baseline current measurements.
#ifndef ENABLE_WIFI_POST
#define ENABLE_WIFI_POST        0
#endif
#define WIFI_SSID               "ITS-WIFI-TW2"
#define WIFI_PASS               "itssurabaya"
#define SERVER_URL              "http://10.4.71.225:8000/sensor"
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 8000;
