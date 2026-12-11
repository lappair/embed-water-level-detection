#pragma once

#include <Arduino.h>
#include "ultrasonic.h"

// Sends reading to server.py when ENABLE_WIFI_POST == 1; no-op otherwise.
bool telemetrySendReading(uint32_t cycle, const TankMeasurement& reading);
