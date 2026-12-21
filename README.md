# Sistem IoT Smart Home & Telemetry Edge-to-Cloud

## Demonstrasi


https://github.com/user-attachments/assets/a28d3fb8-6f06-4a5a-a190-c04d702fa2af



Arsitektur monorepo *end-to-end* untuk simulasi sistem IoT Smart Home & Telemetry **tanpa perangkat keras fisik**, menggabungkan 6 teknologi dalam satu pipeline terintegrasi:

1. **Virtual Sensor Firmware (`firmware-sensor-c/`)** — C11 (`gcc`, `Makefile`) dengan paket biner `#pragma pack(push, 1)` (62 byte + CRC-16) dan `#ifdef SIMULATION_MODE`.
2. **Edge Gateway (`edge-gateway-cpp/`)** — C++20 (`CMakeLists.txt`) menerima stream biner TCP (`:9000`), melakukan agregasi 5 detik (*avg/min/max*), *offline buffering queue*, dan mengirim JSON ke Cloud.
3. **Ingestion & WebSocket Broker (`ingestion-go/`)** — Go 1.22+ (`:8080`) menerima HTTP/MQTT telemetri, menyiarkan real-time ke dashboard via WebSocket (`/ws/telemetry`), meneruskan ke Rust (`:8081`), serta menyediakan REST API kontrol perangkat.
4. **Memory-Safe Stream Processor (`stream-processor-rust/`)** — Rust + Tokio + Axum + SQLx (`:8081`) memvalidasi payload, mendeteksi anomali (`OVERHEAT` > 45°C, `POWER_SURGE` > 2200W), dan melakukan *batch insert* ke TimescaleDB.
5. **Time-Series Database (`docker-compose.yml` + `init-timescaledb.sql`)** — PostgreSQL 16 + TimescaleDB (`:5432`) & Eclipse Mosquitto MQTT (`:1883`).
6. **Cross-Platform Control App (`control-app-flutter/`)** — Dart/Flutter (Web, Desktop, Mobile) untuk grafik *real-time*, peringatan anomali, dan sakelar kontrol aktuator pintar.

---

## Arsitektur Aliran Data

```text
[C11 Virtual Sensors] ──(TCP Binary 62B :9000)──▶ [C++20 Edge Gateway]
                                                          │
                                              (HTTP POST JSON 5s window
                                               + Offline Queue Buffer)
                                                          ▼
[Flutter Dashboard] ◀──(WS /ws/telemetry & REST)── [Go Ingestion :8080] ◀──(MQTT :1883)
                                                          │
                                               (HTTP POST /internal/ingest)
                                                          ▼
                                             [Rust Stream Processor :8081]
                                                          │
                                                  (SQLx Batch Insert)
                                                          ▼
                                             [PostgreSQL 16 + TimescaleDB]
```

---

## Prasyarat

- **Docker & Docker Compose** (TimescaleDB + Mosquitto)
- **GCC & Make** (C11)
- **CMake & G++/Clang** (C++20)
- **Go 1.22+**
- **Rust & Cargo** (1.75+)
- **Flutter SDK 3.x+** (untuk Web/Desktop/Mobile)

---

## Panduan Menjalankan Seluruh Ekosistem (Runbook)

Buka beberapa terminal terpisah dari direktori root proyek.

### 1. Jalankan Infrastruktur Database & MQTT Broker
```bash
docker compose up -d
docker compose ps
```
Verifikasi TimescaleDB & seed data:
```bash
docker exec -it smarthome-timescaledb psql -U smarthome -d smarthome_telemetry -c "SELECT id, device_type, status FROM devices;"
```

### 2. Jalankan Rust Stream Processor (`:8081`)
```bash
cd stream-processor-rust
DATABASE_URL="postgres://smarthome:smarthome_secret@localhost:5432/smarthome_telemetry" cargo run --release
```

### 3. Jalankan Go Ingestion & WebSocket Service (`:8080`)
```bash
cd ingestion-go
go run ./cmd/server
```
Menjalankan unit test Go:
```bash
cd ingestion-go && go test -v ./...
```

### 4. Jalankan C++20 Edge Gateway (`:9000`)
```bash
cd edge-gateway-cpp
cmake -B build && cmake --build build -j
./build/edge_gateway
```
*(Alternatif tanpa CMake: `g++ -std=c++20 -Wall -Wextra -Werror -O2 -pthread -Iinclude src/*.cpp -o build/edge_gateway`)*

### 5. Jalankan Virtual Sensor Firmware C11
```bash
cd firmware-sensor-c
make run
```
Simulator ini mengirim paket biner dari `SENSOR-LIVING-ROOM`, `SENSOR-KITCHEN`, dan `SENSOR-MAIN-PANEL` setiap 1 detik, dengan ~8% peluang injeksi lonjakan suhu (>45°C) atau daya (>2200W) untuk menguji deteksi anomali.

### 6. Jalankan Flutter Control App
```bash
cd control-app-flutter
flutter pub get
flutter run -d web-server --web-port=8085
```
> **Catatan Android Emulator:** Gunakan `--dart-define=API_HOST=10.0.2.2` saat menjalankan `flutter run` agar dapat terhubung ke `localhost:8080` host.

---

## Pengujian Skenario Utama

- **Deteksi Anomali:** Biarkan `virtual_sensor` berjalan beberapa detik hingga muncul `[ANOMALY]`; Rust akan mencatat ke `anomaly_alerts` dan dashboard Flutter langsung menampilkan alert `OVERHEAT` / `POWER_SURGE`.
- **Offline Buffering:** Hentikan sementara `ingestion-go` (`Ctrl+C`). Perhatikan log `edge_gateway` yang menyimpan payload ke *offline queue*, lalu jalankan ulang `ingestion-go` — seluruh payload tertunda akan otomatis terkirim secara berurutan.
- **Kontrol Aktuator:** Ubah sakelar `AC-LIVING-ROOM`, `LIGHT-KITCHEN`, atau `PLUG-MAIN-PANEL` di Flutter untuk mengirim `POST /api/v1/devices/{id}/command` dan mem-publish perintah ke topik MQTT `smarthome/commands/{id}`.
