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

#define WIFI_SSID       "ITS-WIFI-TW2"
#define WIFI_PASS       "itssurabaya"
#define SERVER_URL      "http://10.4.71.225:8000/sensor"

#define TRIG_PIN        GPIO_NUM_4
#define ECHO_PIN        GPIO_NUM_5
#define TIMEOUT_US      30000
#define SLEEP_SECONDS   10      // Lama tidur (detik). Ubah misal ke 30 atau 60 saat deploy

// Ubah ke 1 jika pakai Hotspot HP & ingin pangkas waktu konek Wi-Fi (Static IP).
// Biarkan 0 saat pakai Wi-Fi kampus (ITS-WIFI-TW2) agar tidak diblokir DHCP snooping.
#define USE_STATIC_IP   0

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static const char *TAG = "HCSR04_SLEEP";
static EventGroupHandle_t s_wifi_event_group;
static int s_retry_num = 0;

// Variabel ini disimpan di memori RTC sehingga nilainya tidak hilang saat deep-sleep
RTC_DATA_ATTR static int boot_count = 0;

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
    IP4_ADDR(&ip_info.ip, 192, 168, 1, 200);       // Sesuaikan subnet hotspot HP
    IP4_ADDR(&ip_info.gw, 192, 168, 1, 1);         // IP gateway hotspot HP
    IP4_ADDR(&ip_info.netmask, 255, 255, 255, 0);
    esp_netif_set_ip_info(sta_netif, &ip_info);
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

    // Tunggu maksimal 10 detik; kalau gagal tetap lanjut tidur agar baterai tidak habis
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
    gpio_set_level(TRIG_PIN, 0);
    esp_rom_delay_us(2);
    gpio_set_level(TRIG_PIN, 1);
    esp_rom_delay_us(10);
    gpio_set_level(TRIG_PIN, 0);

    int64_t t0 = esp_timer_get_time();
    while (gpio_get_level(ECHO_PIN) == 0) {
        if (esp_timer_get_time() - t0 > TIMEOUT_US) return -1;
    }

    int64_t start = esp_timer_get_time();
    while (gpio_get_level(ECHO_PIN) == 1) {
        if (esp_timer_get_time() - start > TIMEOUT_US) return -1;
    }
    int64_t end = esp_timer_get_time();

    return (end - start) * 0.0343f / 2.0f;
}

static void send_distance_http(float jarak_cm, int siklus)
{
    char payload[64];
    snprintf(payload, sizeof(payload), "{\"siklus\":%d,\"jarak_cm\":%.1f}", siklus, jarak_cm);

    esp_http_client_config_t config = {
        .url = SERVER_URL,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 2000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, payload, strlen(payload));

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Terkirim -> %s (HTTP %d)", payload, esp_http_client_get_status_code(client));
    } else {
        ESP_LOGE(TAG, "Gagal kirim HTTP: %s", esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
}

void app_main(void)
{
    boot_count++;
    ESP_LOGI(TAG, "=== Bangun siklus ke-%d ===", boot_count);

    // 1. Setup pin & baca sensor DULUAN sebelum menyalakan radio Wi-Fi (hemat daya)
    gpio_config_t trig = {
        .pin_bit_mask = 1ULL << TRIG_PIN,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&trig);

    gpio_config_t echo = {
        .pin_bit_mask = 1ULL << ECHO_PIN,
        .mode = GPIO_MODE_INPUT,
    };
    gpio_config(&echo);

    float d = -1.0f;
    for (int i = 0; i < 3; i++) {
        d = read_distance_cm();
        if (d >= 0) break;
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // 2. Jika sensor valid, nyalakan Wi-Fi dan kirim ke server
    if (d >= 0) {
        ESP_LOGI(TAG, "Jarak: %.1f cm", d);
        if (wifi_init_sta()) {
            send_distance_http(d, boot_count);
            esp_wifi_disconnect();
        } else {
            ESP_LOGE(TAG, "Wi-Fi timeout, skip kirim");
        }
        esp_wifi_stop();
    } else {
        ESP_LOGE(TAG, "Sensor timeout / no echo");
    }

    // 3. Masuk mode Deep-Sleep
    ESP_LOGI(TAG, "Tidur selama %d detik...", SLEEP_SECONDS);
    fflush(stdout);
    esp_sleep_enable_timer_wakeup((uint64_t)SLEEP_SECONDS * 1000000ULL);
    esp_deep_sleep_start();
}