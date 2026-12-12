# Low-Power ESP32-S3 Water Tank Level Sensor Node (Alternatif C — ESP-IDF)

**Kontributor:** [Athallah (`@lappair`)](https://github.com/lappair) & [Nicholas Benaya (`@nicholasbenaya`)](https://github.com/nicholasbenaya) — lihat [Grafik Kontributor](https://github.com/lappair/embed-water-level-detection/graphs/contributors) & [Riwayat Commit](https://github.com/lappair/embed-water-level-detection/commits/main).

Node sensor level air tandon berbasis **ESP32-S3 (ESP-IDF)** dan **HC-SR04** dengan kombinasi **Light Sleep** dan **Deep Sleep**, dilengkapi mode uji ukur arus per fase + status cue di Serial Monitor dan `server.py`.

## Mode Operasi di `src/main.c`

Ubah `#define MEASURE_MODE` di baris atas `src/main.c`:

| Mode | Tujuan | Siklus Fase |
|---|---|---|
| `MEASURE_MODE 1` *(default saat ini)* | **Ukur arus per fase di multimeter** | 1. **PING_SENSOR** (5 s, HC-SR04 aktif, Wi-Fi OFF) → 2. **LIGHT_SLEEP** (5 s, Wi-Fi OFF) → 3. **MENGIRIM** (Wi-Fi ON + HTTP POST ke `server.py`, ditahan 5 s) → 4. **DEEP_SLEEP** (5 s). |
| `MEASURE_MODE 0` | **Mode Final (Hemat Energi)** | 5× ping HC-SR04 dengan jeda wajib **Light-Sleep 60 ms** antar-ping → median filter → kirim HTTP POST → **Deep-Sleep 120 s (2 menit)**. |

## Cara Jalankan Pengujian & Ukur Arus

1. Jalankan server cue di laptop (terminal 1):
   ```bash
   python server.py
   ```
2. Pastikan `WIFI_SSID`, `WIFI_PASS`, dan `SERVER_URL` di `src/main.c` sesuai IP laptop Anda, lalu build & upload:
   ```bash
   pio run -t upload
   pio device monitor -b 115200
   ```
   *(Catatan Windows: ESP-IDF menolak spasi di path folder; jika path berisi spasi, jalankan `pio run` lewat Windows ShortPath atau pindahkan folder ke path tanpa spasi seperti `C:\embed-water-level-detection`.)*
3. Cabut kabel USB dari ESP32-S3, suplai `5.00V` via step-down + multimeter **seri** ke pin `5VIN`, lalu pantau status fase secara real-time di terminal `server.py`:
   - Tepat saat `server.py` mencetak `STATUS: DEEP_SLEEP`:
     - **Detik 0–5:** catat arus **Deep-Sleep**
     - **Detik 5–10:** catat arus **Ping Sensor (Kirim & Terima HC-SR04)**
     - **Detik 10–15:** catat arus **Light-Sleep**
     - **Saat muncul `STATUS: MENGIRIM` & `MENGIRIM_HOLD` (5 s):** catat arus **Mengirim Wi-Fi**

## Kalkulasi Umur Baterai 2000 mAh

Isi angka hasil ukur ke `data/power_measurements.csv` lalu jalankan:

```bash
python tools/battery_estimator.py
```

## Menjalankan Firmware & Server
- **Build & Upload (ESP-IDF / PlatformIO):** `pio run -t upload`
- **Serial Monitor:** `pio device monitor`
- **Jalankan Server Penerima:** `python3 server.py`
