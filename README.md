# Low-Power ESP32 Water Tank Level Sensor Node (Alternatif C)

Node sensor level air tandon hemat energi berbasis **ESP32-S3 (Arduino-ESP32 Core 3.x)** dan sensor ultrasonik **HC-SR04** dengan kombinasi **Light Sleep** ($\ge 60\text{ ms}$ antar-ping) dan **Deep Sleep** ($120\text{ detik}$ antar-siklus).

## Struktur Proyek

```text
embed-water-level-detection/
├── include/
│   ├── config.h           # Pinout, ukuran tandon, durasi sleep, mode benchmark
│   ├── power_manager.h    # Manajemen CPU freq, light-sleep, deep-sleep, power gate
│   ├── telemetry.h        # Opsional HTTP POST Wi-Fi (kompatibel server.py)
│   └── ultrasonic.h       # Driver HC-SR04 (interrupt ECHO + esp_timer) & median filter
├── src/
│   ├── main.cpp           # Siklus tertutup di setup(); loop() kosong
│   ├── power_manager.cpp
│   ├── telemetry.cpp
│   └── ultrasonic.cpp
├── tools/
│   └── battery_estimator.py  # Kalkulator I_avg & umur baterai 2000 mAh
├── data/
│   └── power_measurements.csv # Template input hasil ukur multimeter/PPK2
├── server.py              # Opsional HTTP receiver lokal (port 8000)
└── platformio.ini         # Platform espressif32@^8.0.0 (Arduino Core 3.x)
```

## Wiring Hardware (ESP32-S3-DevKitC-1 + HC-SR04)

> **Wajib:** HC-SR04 standar 5V menghasilkan sinyal `ECHO` 5V, sedangkan GPIO ESP32-S3 hanya toleran **3.3V**. Pasang pembagi tegangan (*voltage divider*) sebelum masuk `GPIO 5`.

| Pin HC-SR04 | Koneksi ke ESP32-S3 | Catatan |
|---|---|---|
| `VCC` | `5V` *(atau via transistor/MOSFET jika `ENABLE_SENSOR_POWER_GATE = 1`)* | Putus daya sensor saat deep-sleep untuk menekan arus idle (~2–15 mA). |
| `GND` | `GND` | Ground bersama. |
| `TRIG` | `GPIO 4` | Pulsa trigger 10 µs. |
| `ECHO` | `GPIO 5` **melalui Voltage Divider** | `ECHO -> R1 (1 kΩ) -> GPIO 5 -> R2 (2 kΩ) -> GND` (~3.33V). |
| *(Opsional)* Gate/Base Power Switch | `GPIO 6` | Aktifkan `ENABLE_SENSOR_POWER_GATE 1` di `include/config.h`. |

## Arsitektur Manajemen Daya

Seluruh siklus berjalan di `setup()` (`loop()` tidak terpakai karena ESP32 reset setelah bangun dari *deep sleep*):

1. **Wake-up & Inisialisasi Minimal:** CPU diset ke `80 MHz`, status wake-up dan penghitung siklus disimpan di `RTC_DATA_ATTR`.
2. **Multi-Sampling 5× Ping + Light Sleep (`esp_light_sleep_start`):**
   - Menangkap durasi pulsa `ECHO` via interrupt (`CHANGE`) dan timer mikrodetik `esp_timer_get_time()` dengan timeout `25 ms` serta penyaringan outlier (`2–400 cm`) + **median filter**.
   - Jeda wajib datasheet HC-SR04 **60 ms** antar-ping (4× jeda untuk 5 ping = `240 ms`) diisi dengan **Light Sleep**, bukan `delay()`, sehingga daya CPU turun drastis tanpa kehilangan variabel RAM dan bangun < 1 ms.
3. **Pengolahan & Output:** Konversi jarak ke tinggi air & persentase tandon, cetak log Serial (plus opsi HTTP POST jika `ENABLE_WIFI_POST = 1`), lalu `Serial.flush()`.
4. **Deep Sleep (`esp_deep_sleep_start`):** Tidur selama **120 detik (2 menit)** menggunakan `esp_sleep_enable_timer_wakeup()`.

## Build & Upload (Arduino-ESP32 Core 3.x)

Colok kabel USB ke port **COM/UART** ESP32-S3-DevKitC-1, lalu jalankan:

```bash
pio run
pio run -t upload
pio device monitor -b 115200
```

## Prosedur Pengukuran Arus Terisolasi (Multimeter / PPK2)

Ubah `#define POWER_BENCHMARK_MODE` di `include/config.h`, upload, lalu ukur arus seri di jalur suplai 5V:

| Nilai `POWER_BENCHMARK_MODE` | Fase yang Diukur | Perilaku |
|---|---|---|
| `0` | Operasi Normal | 5× ping (+ light sleep 60 ms) → output → deep sleep 120 s (cetak `t_active`, `t_light`, `t_deep` aktual di Serial). |
| `1` | $I_{\text{active}}$ | Menahan CPU 80 MHz + ping HC-SR04 terus-menerus agar stabil terbaca multimeter. |
| `2` | $I_{\text{light\_sleep}}$ | Menahan `esp_light_sleep_start()` dalam jendela 10 detik berulang. |
| `3` | $I_{\text{deep\_sleep}}$ | Langsung masuk `esp_deep_sleep_start()` selama 10 detik. |

## Kalkulasi Umur Baterai 2000 mAh

Isi hasil pengukuran multimeter ke `data/power_measurements.csv` lalu jalankan:

```bash
python tools/battery_estimator.py
```

Atau masukkan angka langsung via CLI:

```bash
python tools/battery_estimator.py --i-active 55 --t-active 45 --i-light 4.5 --t-light 240 --i-deep 0.8 --t-deep 120000
```

Verifikasi rumus kalkulator:

```bash
python tools/battery_estimator.py --self-test
```
