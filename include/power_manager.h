#pragma once

#include <Arduino.h>
#include "esp_sleep.h"

void powerInit();
void powerSensorOn();
void powerSensorOff();

// Enters light sleep for durationMs and returns actual elapsed microseconds.
uint64_t powerEnterLightSleepMs(uint64_t durationMs);

// Flushes serial, cuts sensor power (if gated), and enters deep sleep (does not return).
[[noreturn]] void powerEnterDeepSleepSec(uint64_t durationSec);

const char* powerWakeupReasonStr(esp_sleep_wakeup_cause_t cause);
