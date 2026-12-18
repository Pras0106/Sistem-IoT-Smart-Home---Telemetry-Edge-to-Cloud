#include "sensor_hal.h"
#include "telemetry_packet.h"

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUM_VIRTUAL_SENSORS 3

static volatile sig_atomic_t g_running = 1;

#ifdef SIMULATION_MODE
static void handle_signal(int sig) {
    (void)sig;
    g_running = 0;
}
#endif

static const SensorProfile g_sensors[NUM_VIRTUAL_SENSORS] = {
    {
        .device_id         = "SENSOR-LIVING-ROOM",
        .base_temp_c       = 25.0f,
        .base_humidity_pct = 55.0f,
        .base_power_watts  = 240.0f,
        .base_voltage      = 220.0f
    },
    {
        .device_id         = "SENSOR-KITCHEN",
        .base_temp_c       = 29.0f,
        .base_humidity_pct = 62.0f,
        .base_power_watts  = 780.0f,
        .base_voltage      = 219.5f
    },
    {
        .device_id         = "SENSOR-MAIN-PANEL",
        .base_temp_c       = 32.0f,
        .base_humidity_pct = 45.0f,
        .base_power_watts  = 1250.0f,
        .base_voltage      = 221.0f
    }
};

static void build_packet(TelemetryPacket *pkt,
                         const SensorProfile *profile,
                         const SensorReading *reading,
                         uint64_t timestamp_ms) {
    memset(pkt, 0, sizeof(*pkt));
    pkt->magic         = TELEMETRY_MAGIC;
    pkt->version       = TELEMETRY_VERSION;
    pkt->flags         = reading->anomaly_injected
                             ? TELEMETRY_FLAG_ANOMALY_SPIKE
                             : TELEMETRY_FLAG_NONE;
    strncpy(pkt->device_id, profile->device_id, DEVICE_ID_MAX_LEN - 1);
    pkt->timestamp_ms  = timestamp_ms;
    pkt->temperature_c = reading->temperature_c;
    pkt->humidity_pct  = reading->humidity_pct;
    pkt->power_watts   = reading->power_watts;
    pkt->voltage       = reading->voltage;
    pkt->checksum      = telemetry_crc16((const uint8_t *)pkt,
                                         sizeof(*pkt) - sizeof(pkt->checksum));
}

static void print_usage(const char *prog) {
    printf("Usage: %s [--host HOST] [--port PORT] [--interval-ms MS] [--anomaly-prob PROB]\n", prog);
}

int main(int argc, char **argv) {
    const char *host = "127.0.0.1";
    uint16_t port = 9000;
    uint32_t interval_ms = 1000;
    double anomaly_prob = 0.08;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--interval-ms") == 0 && i + 1 < argc) {
            interval_ms = (uint32_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--anomaly-prob") == 0 && i + 1 < argc) {
            anomaly_prob = atof(argv[++i]);
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

#ifdef SIMULATION_MODE
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);
    signal(SIGPIPE, SIG_IGN);
#endif

    sensor_hal_init(0);

    printf("[FIRMWARE] Smart Home Virtual Sensor Node started (%zu-byte packed frame)\n",
           sizeof(TelemetryPacket));
    printf("[FIRMWARE] Target Edge Gateway: %s:%u | Interval: %ums | Anomaly prob: %.0f%%\n",
           host, (unsigned)port, (unsigned)interval_ms, anomaly_prob * 100.0);

    int sock = -1;
    uint64_t cycle = 0;

    while (g_running) {
        if (sock < 0) {
            sock = sensor_hal_transport_connect(host, port);
            if (sock < 0) {
                fprintf(stderr, "[FIRMWARE] Waiting for Edge Gateway at %s:%u...\n",
                        host, (unsigned)port);
                sensor_hal_sleep_ms(2000);
                continue;
            }
            printf("[FIRMWARE] Connected to Edge Gateway %s:%u\n", host, (unsigned)port);
        }

        uint64_t now_ms = sensor_hal_get_time_ms();
        ++cycle;

        for (int i = 0; i < NUM_VIRTUAL_SENSORS && g_running; ++i) {
            SensorReading reading = sensor_hal_read(&g_sensors[i], anomaly_prob);
            TelemetryPacket pkt;
            build_packet(&pkt, &g_sensors[i], &reading, now_ms);

            if (sensor_hal_transport_send(sock, &pkt, sizeof(pkt)) != 0) {
                fprintf(stderr, "[FIRMWARE] Connection lost while sending %s. Reconnecting...\n",
                        g_sensors[i].device_id);
                sensor_hal_transport_close(sock);
                sock = -1;
                break;
            }

            printf("[CYCLE %llu] %-18s | T=%.2fC H=%.1f%% P=%.1fW V=%.1fV %s\n",
                   (unsigned long long)cycle,
                   pkt.device_id,
                   pkt.temperature_c,
                   pkt.humidity_pct,
                   pkt.power_watts,
                   pkt.voltage,
                   reading.anomaly_injected ? "[ANOMALY]" : "");
        }

        fflush(stdout);
        if (g_running) {
            sensor_hal_sleep_ms(interval_ms);
        }
    }

    sensor_hal_transport_close(sock);
    printf("\n[FIRMWARE] Shutdown complete.\n");
    return 0;
}
