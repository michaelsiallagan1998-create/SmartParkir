# Sistem Parkir Pintar Berbasis ESP32 (`SmartParkir`)

Repositori ini berisi *firmware* **`Parkir.ino`** untuk prototipe sistem parkir pintar berbasis mikrokontroler **ESP32** yang terintegrasi dengan sensor slot parkir inframerah (IR), sensor ultrasonik gerbang masuk/keluar, motor servo palang otomatis, 4 LED indikator arah, LCD 16x2 I2C, sinkronisasi waktu NTP, *dashboard* **Blynk**, dan telemetri **MQTT**.

## Fitur Utama
- **Pemantauan 4 Slot Parkir:** membaca status kosong/terisi tiap slot menggunakan sensor IR (`INPUT_PULLUP`) dan menghitung jumlah slot kosong serta terisi secara *real-time*.
- **Deteksi Kendaraan Masuk & Keluar:** menggunakan dua sensor ultrasonik (A untuk masuk, B untuk keluar) dengan pembacaan median 3 sampel tanpa `delay()` panjang.
- **Kontrol Gerbang & Indikator:** menggerakkan servo gerbang (`0°` tutup, `90°` buka otomatis selama `5000 ms` dengan jeda deteksi ulang `1200 ms`), menyalakan kombinasi 4 LED sesuai arah siklus (`MASUK` / `KELUAR`), serta menampilkan status pada LCD 16x2 I2C (`0x27`).
- **Logika Non-Blocking:** memanfaatkan `millis()` dan `BlynkTimer` agar pembacaan sensor, pembaruan tampilan/aktuator, dan komunikasi jaringan berjalan lancar.
- **Telemetri & Monitoring:** mengirimkan pembaruan ke Blynk (`V0`–`V7`) serta memublikasikan data ke broker MQTT (`broker.emqx.io`, port `1883`, client ID `ESP32_Parkiran_01`) beserta *payload* JSON ber-`timestamp_ms` hasil sinkronisasi NTP (`pool.ntp.org`, `time.nist.gov`).

## Pemetaan Pinout ESP32 (`Parkir.ino`)

| Komponen | Pin / Koneksi | GPIO ESP32 | Keterangan |
| :--- | :--- | :--- | :--- |
| **IR1** (Slot 1) | Digital In | `GPIO 13` | `INPUT_PULLUP` |
| **IR2** (Slot 2) | Digital In | `GPIO 14` | `INPUT_PULLUP` |
| **IR3** (Slot 3) | Digital In | `GPIO 25` | `INPUT_PULLUP` |
| **IR4** (Slot 4) | Digital In | `GPIO 26` | `INPUT_PULLUP` |
| **Ultrasonik A** (Masuk) | `TRIG` / `ECHO` | `GPIO 4` / `GPIO 18` | Deteksi jarak `2.0–7.0 cm` |
| **Ultrasonik B** (Keluar) | `TRIG` / `ECHO` | `GPIO 19` / `GPIO 23` | Deteksi jarak `2.0–7.0 cm` |
| **Servo Gerbang** | PWM Signal | `GPIO 15` | `0°` (tutup) / `90°` (buka) |
| **LED Hijau A** | Digital Out | `GPIO 27` | Indikator siklus `MASUK` |
| **LED Hijau B** | Digital Out | `GPIO 32` | Indikator siklus `KELUAR` |
| **LED Merah A** | Digital Out | `GPIO 5` | Indikator saat siklus `KELUAR` |
| **LED Merah B** | Digital Out | `GPIO 2` | Indikator saat siklus `MASUK` |
| **LCD 16x2 I2C** | `SDA` / `SCL` | `GPIO 21` / `GPIO 22` | Alamat I2C `0x27` |

## Pemetaan Virtual Pin Blynk (`V0`–`V7`)
- **`V0`**: Jumlah slot kosong / tersedia (`integer`)
- **`V1`**: Jumlah slot terisi (`integer`)
- **`V2`**: Arah kendaraan (`"MASUK"`, `"KELUAR"`, atau `"-"`)
- **`V3`**: Status portal (`"TERBUKA"` atau `"TERTUTUP"`)
- **`V4`–`V7`**: Status Slot 1 sampai Slot 4 (`1` = berisi, `0` = kosong)

## Komunikasi MQTT & Struktur JSON
- **Broker & Port:** `broker.emqx.io` (`1883`)
- **Client ID:** `ESP32_Parkiran_01`
- **Topik JSON:** `parkiran/esp32/telemetry` (dikirim berkala tiap `2000 ms` dan saat perubahan status portal)
- **Topik per-field:** `parkiran/esp32/slot/kosong`, `parkiran/esp32/slot/terisi`, `parkiran/esp32/arah`, `parkiran/esp32/portal/status`, serta `parkiran/esp32/slot/1`–`4`

Contoh *payload* JSON yang dikirim oleh `kirimJSONMQTT()`:
```json
{
  "seq": 1,
  "device_id": "ESP32_Parkiran_01",
  "timestamp_ms": 1765955880000,
  "slot_kosong": 4,
  "slot_terisi": 0,
  "arah": "-",
  "portal": "TERTUTUP",
  "slot_1": 0,
  "slot_2": 0,
  "slot_3": 0,
  "slot_4": 0
}
