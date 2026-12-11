#include "telemetry.h"
#include "config.h"

#if ENABLE_WIFI_POST
#include <WiFi.h>
#include <HTTPClient.h>

bool telemetrySendReading(uint32_t cycle, const TankMeasurement& reading) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    const uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < WIFI_CONNECT_TIMEOUT_MS) {
        delay(50);
    }

    bool sent = false;
    if (WiFi.status() == WL_CONNECTED) {
        HTTPClient http;
        http.setTimeout(2500);
        if (http.begin(SERVER_URL)) {
            http.addHeader("Content-Type", "application/json");
            char payload[96];
            snprintf(payload, sizeof(payload),
                     "{\"siklus\":%lu,\"jarak_cm\":%.2f,\"tinggi_cm\":%.2f,\"level_pct\":%.1f}",
                     static_cast<unsigned long>(cycle),
                     reading.distanceCm,
                     reading.waterHeightCm,
                     reading.levelPercent);
            const int code = http.POST(payload);
            sent = (code >= 200 && code < 300);
            Serial.printf("[WIFI] HTTP %d -> %s\n", code, payload);
            http.end();
        }
    } else {
        Serial.println("[WIFI] Connect timeout, skip POST");
    }

    WiFi.disconnect(true, true);
    WiFi.mode(WIFI_OFF);
    return sent;
}
#else
bool telemetrySendReading(uint32_t, const TankMeasurement&) {
    return false;
}
#endif
