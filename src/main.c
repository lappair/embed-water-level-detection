#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "nvs_flash.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_client.h"
#include "lwip/ip4_addr.h"

// ============================================================================
// KONFIGURASI UTAMA
// ============================================================================
// 1 = Mode Ukur Arus (tiap fase ditahan 5 detik agar stabil terbaca multimeter)
// 0 = Mode Final     (5x ping + light-sleep 60 ms antar-ping + deep-sleep 120 s)
#ifndef MEASURE_MODE
#define MEASURE_MODE            1
#endif

#define WIFI_SSID               "ITS-WIFI-TW2"
#define WIFI_PASS               "itssurabaya"
#define SERVER_URL              "http://10.4.71.225:8000/sensor"
#define USE_STATIC_IP           0

#define TRIG_PIN                GPIO_NUM_4
#define ECHO_PIN                GPIO_NUM_5
#define TIMEOUT_US              25000
#define PING_MIN_CM             2.0f
#define PING_MAX_CM             400.0f
#define PING_COUNT              5

#if MEASURE_MODE
  #define DEEP_SLEEP_SECONDS    5       // Deep-sleep 5 detik untuk pengujian arus
  #define LIGHT_SLEEP_MS        5000    // Light-sleep 5 detik agar terbaca di multimeter
  #define SENSOR_ACTIVE_HOLD_MS 5000    // Fase kirim & terima HC-SR04 ditahan 5 detik
  #define TX_HOLD_MS            5000    // Fase kirim Wi-Fi/HTTP ditahan 5 detik
#else
  #define DEEP_SLEEP_SECONDS    120     // Final: jeda 2 menit
  #define LIGHT_SLEEP_MS        60      // Final: jeda wajib datasheet >= 60 ms antar-ping
  #define SENSOR_ACTIVE_HOLD_MS 0
  #define TX_HOLD_MS            0
#endif

#define WIFI_CONNECTED_BIT      BIT0
#define WIFI_FAIL_BIT           BIT1

static const char *TAG = "WATER_NODE";
static EventGroupHandle_t s_wifi_event_group;
static int s_retry_num = 0;

// Bertahan selama deep-sleep di RTC slow memory
RTC_DATA_ATTR static int boot_count = 0;
RTC_DATA_ATTR static float last_t_wifi_ms = -1.0f;

static void flush_uart_before_sleep(void)
{
    fflush(stdout);
    // Pastikan sisa byte di TX FIFO selesai keluar sebelum clock UART dimatikan
    esp_rom_delay_us(5000);
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retry_num < 5) {
            esp_wifi_connect();
            s_retry_num++;
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        s_retry_num = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static bool wifi_init_sta(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    s_wifi_event_group = xEventGroupCreate();
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();

#if USE_STATIC_IP
    esp_netif_dhcpc_stop(sta_netif);
    esp_netif_ip_info_t ip_info;
    IP4_ADDR(&ip_info.ip, 192, 168, 1, 200);
    IP4_ADDR(&ip_info.gw, 192, 168, 1, 1);
    IP4_ADDR(&ip_info.netmask, 255, 255, 255, 0);
    esp_netif_set_ip_info(sta_netif, &ip_info);
#else
    (void)sta_netif;
#endif

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL);

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };

    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();

    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdFALSE,
        pdFALSE,
        pdMS_TO_TICKS(10000)
    );

    return (bits & WIFI_CONNECTED_BIT) != 0;
}

static float read_distance_cm(void)
{
    // Pastikan ECHO tidak masih HIGH dari pantulan sisa
    int64_t guard = esp_timer_get_time();
    while (gpio_get_level(ECHO_PIN) == 1) {
        if (esp_timer_get_time() - guard > 5000) return -1.0f;
    }

    gpio_set_level(TRIG_PIN, 0);
    esp_rom_delay_us(2);
    gpio_set_level(TRIG_PIN, 1);
    esp_rom_delay_us(10);
    gpio_set_level(TRIG_PIN, 0);

    int64_t t0 = esp_timer_get_time();
    while (gpio_get_level(ECHO_PIN) == 0) {
        if (esp_timer_get_time() - t0 > TIMEOUT_US) return -1.0f;
    }

    int64_t start = esp_timer_get_time();
    while (gpio_get_level(ECHO_PIN) == 1) {
        if (esp_timer_get_time() - start > TIMEOUT_US) return -1.0f;
    }
    int64_t end = esp_timer_get_time();

    float dist = (float)(end - start) * 0.0343f / 2.0f;
    if (dist < PING_MIN_CM || dist > PING_MAX_CM) {
        return -1.0f;
    }
    return dist;
}

static float compute_median(float *arr, int count)
{
    if (count <= 0) return -1.0f;
    for (int i = 1; i < count; i++) {
        float key = arr[i];
        int j = i - 1;
        while (j >= 0 && arr[j] > key) {
            arr[j + 1] = arr[j];
            j--;
        }
        arr[j + 1] = key;
    }
    if (count % 2 == 1) return arr[count / 2];
    return 0.5f * (arr[(count / 2) - 1] + arr[count / 2]);
}

static int64_t enter_light_sleep_ms(uint64_t duration_ms)
{
    ESP_LOGI(TAG, ">>> [STATUS: LIGHT_SLEEP] Tidur ringan selama %llu ms...", duration_ms);
    flush_uart_before_sleep();

    int64_t t_start = esp_timer_get_time();
    esp_sleep_enable_timer_wakeup(duration_ms * 1000ULL);
    esp_light_sleep_start();
    int64_t t_end = esp_timer_get_time();

    ESP_LOGI(TAG, "<<< [STATUS: WAKE_LIGHT_SLEEP] Bangun dari Light-Sleep (aktual %.1f ms)",
             (t_end - t_start) / 1000.0);
    return (t_end > t_start) ? (t_end - t_start) : 0;
}

static void send_http_status(const char *status, float jarak_cm, int siklus, const char *info)
{
    char payload[220];
    if (jarak_cm >= 0.0f) {
        snprintf(payload, sizeof(payload),
                 "{\"siklus\":%d,\"status\":\"%s\",\"jarak_cm\":%.2f,\"info\":\"%s\"}",
                 siklus, status, jarak_cm, info);
    } else {
        snprintf(payload, sizeof(payload),
                 "{\"siklus\":%d,\"status\":\"%s\",\"info\":\"%s\"}",
                 siklus, status, info);
    }

    esp_http_client_config_t config = {
        .url = SERVER_URL,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 2500,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, payload, strlen(payload));

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "[SERVER] HTTP %d -> %s", esp_http_client_get_status_code(client), payload);
    } else {
        ESP_LOGE(TAG, "[SERVER] Gagal POST (%s): %s", status, esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
}

void app_main(void)
{
    int64_t cycle_start_us = esp_timer_get_time();
    int64_t total_light_us = 0;

    boot_count++;
    ESP_LOGI(TAG, "============================================================");
    ESP_LOGI(TAG, ">>> [STATUS: WAKEUP] Siklus #%d | Mode=%s",
             boot_count, MEASURE_MODE ? "UKUR_ARUS" : "FINAL");
    ESP_LOGI(TAG, "============================================================");

    gpio_config_t trig = {
        .pin_bit_mask = 1ULL << TRIG_PIN,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&trig);
    gpio_set_level(TRIG_PIN, 0);

    gpio_config_t echo = {
        .pin_bit_mask = 1ULL << ECHO_PIN,
        .mode = GPIO_MODE_INPUT,
    };
    gpio_config(&echo);

    float samples[PING_COUNT];
    int valid_count = 0;

#if MEASURE_MODE
    // ------------------------------------------------------------------------
    // FASE 1: ACTIVE PING (Kirim TRIG & Terima ECHO HC-SR04, Wi-Fi OFF) — 5s
    // ------------------------------------------------------------------------
    ESP_LOGI(TAG, ">>> [STATUS: PING_SENSOR] Mengirim & menerima HC-SR04 selama %d ms (Wi-Fi OFF)...",
             SENSOR_ACTIVE_HOLD_MS);
    int64_t ping_hold_until = esp_timer_get_time() + ((int64_t)SENSOR_ACTIVE_HOLD_MS * 1000LL);
    int ping_idx = 0;
    while (esp_timer_get_time() < ping_hold_until) {
        float d = read_distance_cm();
        ping_idx++;
        if (d > 0.0f && valid_count < PING_COUNT) {
            samples[valid_count++] = d;
        }
        if (ping_idx <= 5 || (ping_idx % 15 == 0)) {
            ESP_LOGI(TAG, "    [PING #%d] jarak = %.2f cm", ping_idx, d);
        }
        // Jeda aktif 60 ms antar-ping (tanpa light-sleep) agar TWDT tidak reset
        vTaskDelay(pdMS_TO_TICKS(60));
    }

    // ------------------------------------------------------------------------
    // FASE 2: LIGHT-SLEEP (Wi-Fi OFF) — 5s
    // ------------------------------------------------------------------------
    total_light_us += enter_light_sleep_ms(LIGHT_SLEEP_MS);

    // 1 ping cepat pasca-light-sleep untuk verifikasi sensor & RAM masih utuh tanpa reboot
    float post_light_d = read_distance_cm();
    ESP_LOGI(TAG, "    [POST-LIGHT-SLEEP PING] jarak = %.2f cm", post_light_d);
    if (post_light_d > 0.0f && valid_count < PING_COUNT) {
        samples[valid_count++] = post_light_d;
    }
#else
    // ------------------------------------------------------------------------
    // MODE FINAL: 5x Ping diselingi Light-Sleep wajib 60 ms antar-ping
    // ------------------------------------------------------------------------
    ESP_LOGI(TAG, ">>> [STATUS: PING_SENSOR] Ambil %d sampel + Light-Sleep %d ms antar-ping...",
             PING_COUNT, LIGHT_SLEEP_MS);
    for (int i = 0; i < PING_COUNT; i++) {
        float d = read_distance_cm();
        ESP_LOGI(TAG, "    [PING %d/%d] jarak = %.2f cm", i + 1, PING_COUNT, d);
        if (d > 0.0f) {
            samples[valid_count++] = d;
        }
        if (i + 1 < PING_COUNT) {
            total_light_us += enter_light_sleep_ms(LIGHT_SLEEP_MS);
        }
    }
#endif

    float median_cm = compute_median(samples, valid_count);
    int64_t sensor_done_us = esp_timer_get_time();
    int64_t ping_active_us = (sensor_done_us - cycle_start_us > total_light_us)
                                 ? (sensor_done_us - cycle_start_us - total_light_us)
                                 : 0;
    ESP_LOGI(TAG, ">>> [STATUS: OLAH_DATA] Median = %.2f cm (%d/%d sampel valid)",
             median_cm, valid_count, PING_COUNT);

    // ------------------------------------------------------------------------
    // FASE 3: MENGIRIM DATA & STATUS CUE KE SERVER (Wi-Fi ON) — 5s hold di MEASURE_MODE 1
    // ------------------------------------------------------------------------
    int64_t wifi_start_us = esp_timer_get_time();
    ESP_LOGI(TAG, ">>> [STATUS: MENGIRIM] Menyalakan Wi-Fi & mengirim data ke %s...", SERVER_URL);
    if (wifi_init_sta()) {
        float t_wifi_conn_ms = (esp_timer_get_time() - wifi_start_us) / 1000.0f;
        char info[140];
        if (last_t_wifi_ms > 0.0f) {
            snprintf(info, sizeof(info),
                     "valid=%d/%d t_ping=%.1fms t_light=%.1fms t_wifi_conn=%.1fms prev_t_wifi=%.1fms",
                     valid_count, PING_COUNT, ping_active_us / 1000.0, total_light_us / 1000.0,
                     t_wifi_conn_ms, last_t_wifi_ms);
        } else {
            snprintf(info, sizeof(info),
                     "valid=%d/%d t_ping=%.1fms t_light=%.1fms t_wifi_conn=%.1fms",
                     valid_count, PING_COUNT, ping_active_us / 1000.0, total_light_us / 1000.0,
                     t_wifi_conn_ms);
        }
        send_http_status("MENGIRIM", median_cm, boot_count, info);

#if MEASURE_MODE
        // Tahan fase kirim Wi-Fi 5 detik agar mudah dibaca di multimeter
        ESP_LOGI(TAG, "    [MENGIRIM HOLD] Menahan fase Wi-Fi aktif selama %d ms untuk ukur arus...",
                 TX_HOLD_MS);
        int steps = TX_HOLD_MS / 1000;
        for (int s = 1; s <= steps; s++) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            snprintf(info, sizeof(info), "tx_hold %d/%d detik", s, steps);
            send_http_status("MENGIRIM_HOLD", -1.0f, boot_count, info);
        }

        // Cue terakhir ke server tepat sebelum Wi-Fi mati & masuk Deep-Sleep
        snprintf(info, sizeof(info),
                 "Masuk DEEP_SLEEP %ds -> PING_SENSOR %ds -> LIGHT_SLEEP %ds -> MENGIRIM %ds",
                 DEEP_SLEEP_SECONDS, SENSOR_ACTIVE_HOLD_MS / 1000,
                 LIGHT_SLEEP_MS / 1000, TX_HOLD_MS / 1000);
        send_http_status("DEEP_SLEEP", -1.0f, boot_count, info);
#endif
        esp_wifi_disconnect();
    } else {
        ESP_LOGE(TAG, "[WIFI] Timeout koneksi, skip kirim ke server");
    }
    esp_wifi_stop();
    int64_t wifi_us = esp_timer_get_time() - wifi_start_us;
    last_t_wifi_ms = wifi_us / 1000.0f;

    ESP_LOGI(TAG, "[TIMING] t_ping=%.1f ms | t_light=%.1f ms | t_wifi=%.1f ms | t_deep=%d ms",
             ping_active_us / 1000.0, total_light_us / 1000.0,
             wifi_us / 1000.0, DEEP_SLEEP_SECONDS * 1000);

    // ------------------------------------------------------------------------
    // FASE 4: DEEP-SLEEP
    // ------------------------------------------------------------------------
    ESP_LOGI(TAG, ">>> [STATUS: DEEP_SLEEP] Masuk Deep-Sleep selama %d detik...", DEEP_SLEEP_SECONDS);
    flush_uart_before_sleep();
    esp_sleep_enable_timer_wakeup((uint64_t)DEEP_SLEEP_SECONDS * 1000000ULL);
    esp_deep_sleep_start();
}
