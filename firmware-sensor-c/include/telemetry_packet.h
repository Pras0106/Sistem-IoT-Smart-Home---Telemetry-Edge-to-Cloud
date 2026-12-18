#ifndef TELEMETRY_PACKET_H
#define TELEMETRY_PACKET_H

#include <stddef.h>
#include <stdint.h>

#define TELEMETRY_MAGIC   0xAA55u
#define TELEMETRY_VERSION 1u
#define DEVICE_ID_MAX_LEN 32u

#define TELEMETRY_FLAG_NONE          0x00u
#define TELEMETRY_FLAG_ANOMALY_SPIKE 0x01u

/**
 * Packed binary telemetry frame (62 bytes total, little-endian).
 * Shared wire contract between C Sensor Firmware and C++ Edge Gateway.
 */
#pragma pack(push, 1)
typedef struct {
    uint16_t magic;                        /* 0xAA55 frame sync marker          */
    uint8_t  version;                      /* Protocol version (1)              */
    uint8_t  flags;                        /* Bitmask (bit 0 = anomaly spike)   */
    char     device_id[DEVICE_ID_MAX_LEN]; /* Null-padded ASCII device ID       */
    uint64_t timestamp_ms;                 /* UTC epoch milliseconds            */
    float    temperature_c;                /* Degrees Celsius                   */
    float    humidity_pct;                 /* Relative humidity (%)             */
    float    power_watts;                  /* Active power (Watts)              */
    float    voltage;                      /* RMS line voltage (Volts)          */
    uint16_t checksum;                     /* CRC-16/CCITT over bytes [0..59]   */
} TelemetryPacket;
#pragma pack(pop)

_Static_assert(sizeof(TelemetryPacket) == 62, "TelemetryPacket must be exactly 62 bytes");

/**
 * Compute CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF).
 */
static inline uint16_t telemetry_crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x8000u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

#endif /* TELEMETRY_PACKET_H */
