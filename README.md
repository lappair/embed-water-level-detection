# Low-Power ESP32-S3 Water Tank Level Sensor Node (Alternatif C — ESP-IDF)

**Link Video:** [Tonton Video Demo (Google Drive)](https://drive.google.com/file/d/191eE1VR_LuMR7P1zsulDSDNvYbZuVTyO/view?usp=drive_link)  
**Kontributor:** [Athallah (`@lappair`)](https://github.com/lappair) & [Nicholas Benaya (`@nicholasbenaya`)](https://github.com/nicholasbenaya) — lihat [Grafik Kontributor](https://github.com/lappair/embed-water-level-detection/graphs/contributors) & [Riwayat Commit](https://github.com/lappair/embed-water-level-detection/commits/main).

Node sensor level air tandon hemat energi berbasis **ESP32-S3-DevKitC-1 (ESP-IDF 6.1)** dan sensor ultrasonik **HC-SR04** yang menggabungkan **Deep Sleep (2 menit)** dan **Light Sleep (60 ms antar-ping)**, lengkap dengan pengukuran arus tiap fase dan perhitungan umur baterai **2000 mAh**.

---

## 1. Wiring Hardware

| Komponen / Pin | Koneksi ke ESP32-S3 | Catatan |
|---|---|---|
| Suplai Daya | Baterai 18650 2S → Step-Down **5,00V** → `5VIN` & `GND` | Multimeter dipasang **seri** antara `OUT+` step-down dan `5VIN` (+ `VCC` HC-SR04) dengan USB dicabut saat ukur arus. |
| `VCC` / `GND` HC-SR04 | `5V` / `GND` | Suplai bersama 5,00V dari step-down. |
| `TRIG` HC-SR04 | `GPIO 4` | Pulsa trigger 10 µs. |
| `ECHO` HC-SR04 | `GPIO 5` **via Voltage Divider** | `ECHO → 1 kΩ → GPIO 5 → 2 kΩ → GND` (~3,33V, aman untuk GPIO 3,3V ESP32-S3). |

---

## 2. Alasan Pemakaian Deep-Sleep & Light-Sleep

Siklus berjalan tertutup di `app_main()` (`src/main.c`) dengan counter siklus disimpan di `RTC_DATA_ATTR`:

1. **Deep-Sleep (`esp_deep_sleep_start`) — Jeda 2 menit (120 s):**
   - Perubahan tinggi permukaan air tandon berlangsung lambat (skala menit), sehingga CPU dan RAM utama dapat dimatikan penuh selama 120 detik dan hanya menyisakan RTC timer serta RTC slow memory.
2. **Light-Sleep (`esp_light_sleep_start`) — Jeda wajib ≥ 60 ms antar-ping (5 sampel, median filter):**
   - Datasheet HC-SR04 mewajibkan jeda minimal **60 ms** antar-ping agar sisa gema pantulan sebelumnya reda sebelum ping berikutnya dikirim.
   - Menggunakan `delay()` membuat CPU tetap aktif pada **38,6 mA** selama `4 × 60 ms`. Sebaliknya, deep-sleep untuk jeda 60 ms tidak efisien karena biaya reboot ratusan milidetik.
   - **Light-Sleep** menurunkan arus fase sensor sebesar **83,7%** (`38,6 mA → 6,3 mA`) sambil mempertahankan isi RAM (array 5 sampel) dan bangun kembali dalam **< 1 ms** tanpa reboot. Kelima sampel lalu disaring dengan **median filter** untuk membuang noise pantulan air.

---

## 3. Hasil Pengukuran Arus & Durasi Aktual (4 Fase)

Pengukuran arus dilakukan dengan **multimeter digital seri** di jalur `5VIN` pada `MEASURE_MODE 1` (tiap fase ditahan 5 detik agar terbaca stabil), sedangkan durasi aktual diambil dari mode normal `MEASURE_MODE 0` (`Jarak: 6,21 cm`, `valid=5/5`, interval tepat 2 menit di `server.py`):

| Fase | Arus Terukur ($I$) | Durasi Aktual ($t$) | Porsi Energi per Siklus | Keterangan |
|---|---:|---:|---:|---|
| **1. Ping Sensor (Active)** | **38,6 mA** | **100,6 ms** | 0,81% | 5× ping HC-SR04 + hitung median (Wi-Fi OFF) |
| **2. Light-Sleep** | **6,3 mA** | **231,7 ms** | 0,30% | 4× jeda ~60 ms antar-ping (turun 83,7% dari 38,6 mA) |
| **3. Kirim Wi-Fi (HTTP POST)** | **57,5 mA** *(rentang 25–90 mA)* | **1407,4 ms** | 16,78% | Konek Wi-Fi, POST ke `server.py`, lalu `esp_wifi_stop()` |
| **4. Deep-Sleep** | **3,3 mA** | **120.000,0 ms** | 82,11% | Jeda antar-siklus 2 menit |

---

## 4. Perhitungan Umur Baterai 2000 mAh

Total durasi 1 siklus: $T_{\text{total}} = 100.6 + 231.7 + 1407.4 + 120000 = 121739.7\text{ ms}$ ($\approx 121.74\text{ detik}$).

```math
\begin{aligned}
I_{\text{avg}} &= \frac{I_{\text{ping}}\cdot t_{\text{ping}} + I_{\text{light}}\cdot t_{\text{light}} + I_{\text{wifi}}\cdot t_{\text{wifi}} + I_{\text{deep}}\cdot t_{\text{deep}}}{t_{\text{ping}} + t_{\text{light}} + t_{\text{wifi}} + t_{\text{deep}}} \\[6pt]
&= \frac{(38.6 \times 100.6) + (6.3 \times 231.7) + (57.5 \times 1407.4) + (3.3 \times 120000)}{100.6 + 231.7 + 1407.4 + 120000} \\[6pt]
&= \frac{3883.16 + 1459.71 + 80925.50 + 396000.00}{121739.7} = \frac{482268.37}{121739.7} \approx 3.9615\text{ mA}
\end{aligned}
```

```math
\begin{aligned}
\text{Umur Ideal (100\%)} &= \frac{2000\text{ mAh}}{3.9615\text{ mA}} \approx 504.9\text{ jam} \approx 21.0\text{ hari} \\[6pt]
\text{Umur Realistis (80\%)} &= \frac{2000 \times 0.8\text{ mAh}}{3.9615\text{ mA}} = \frac{1600\text{ mAh}}{3.9615\text{ mA}} \approx 403.9\text{ jam} \approx 16.8\text{ hari}
\end{aligned}
```

| Skenario (Baterai 2000 mAh) | $I_{\text{avg}}$ (mA) | Umur Ideal (100%) | Umur Realistis (80%) |
|---|---:|---:|---:|
| **1. Tanpa Sleep (Always Active)** | `38,82 mA` | 51,5 jam (2,1 hari) | 41,2 jam (1,7 hari) |
| **2. Deep-Sleep Saja (`delay(60)` antar-ping)** | `4,02 mA` | 497,1 jam (20,7 hari) | 397,7 jam (16,6 hari) |
| **3. Deep-Sleep + Light-Sleep (Implementasi)** | **`3,96 mA`** | **504,9 jam (21,0 hari)** | **403,9 jam (16,8 hari)** |
| *Worst-case Wi-Fi puncak (`I_wifi = 90 mA`)* | `4,34 mA` | 461,1 jam (19,2 hari) | 368,9 jam (15,4 hari) |

**Analisis Singkat:**
- Kombinasi Deep-Sleep + Light-Sleep **9,8× lebih awet** dibanding mode tanpa sleep.
- Sekitar **82,1%** konsumsi total saat ini berasal dari arus baseline Deep-Sleep `3,3 mA` (overhead LDO/LED/USB-UART pada board DevKitC-1 serta arus idle HC-SR04 yang tersambung langsung ke 5V). Pada proyeksi **bare module ESP32-S3 + transistor *power gating* HC-SR04** tanpa Wi-Fi (`I_deep ≈ 0,015 mA`, `I_light ≈ 1,2 mA`), penghematan Light-Sleep terhadap `delay(60)` meningkat menjadi **59,2%** dengan $I_{\text{avg}} \approx 0.05\text{ mA}$.

---

## 5. Mode Operasi & Cara Menjalankan

Ubah `#define MEASURE_MODE` di baris atas `src/main.c`:
- `MEASURE_MODE 0` — **Mode Final:** 5× ping + Light-Sleep 60 ms antar-ping + median filter + HTTP POST + Deep-Sleep 120 detik.
- `MEASURE_MODE 1` — **Mode Ukur Arus:** menahan tiap fase selama 5 detik (`PING_SENSOR 5s → LIGHT_SLEEP 5s → MENGIRIM_HOLD 5s → DEEP_SLEEP 5s`) dengan status cue di Serial Monitor dan `server.py`.

Perintah utama:
- **Jalankan Server Penerima:** `python server.py` *(atau `python3 server.py`)*
- **Build & Upload (PlatformIO ESP-IDF):** `pio run -t upload -t monitor`
- **Hitung Ulang Umur Baterai dari CSV (`data/power_measurements.csv`):** `python tools/battery_estimator.py`
