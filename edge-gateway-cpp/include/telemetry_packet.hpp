#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace edge {

inline constexpr uint16_t TELEMETRY_MAGIC   = 0xAA55u;
inline constexpr uint8_t  TELEMETRY_VERSION = 1u;
inline constexpr size_t   DEVICE_ID_MAX_LEN = 32u;

inline constexpr uint8_t TELEMETRY_FLAG_NONE          = 0x00u;
inline constexpr uint8_t TELEMETRY_FLAG_ANOMALY_SPIKE = 0x01u;

#pragma pack(push, 1)
struct TelemetryPacket {
    uint16_t magic;
    uint8_t  version;
    uint8_t  flags;
    char     device_id[DEVICE_ID_MAX_LEN];
    uint64_t timestamp_ms;
    float    temperature_c;
    float    humidity_pct;
    float    power_watts;
    float    voltage;
    uint16_t checksum;
};
#pragma pack(pop)

static_assert(sizeof(TelemetryPacket) == 62, "TelemetryPacket must be exactly 62 bytes");

inline uint16_t telemetry_crc16(const uint8_t* data, size_t len) noexcept {
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x8000u) {
                crc = static_cast<uint16_t>((crc << 1) ^ 0x1021u);
            } else {
                crc = static_cast<uint16_t>(crc << 1);
            }
        }
    }
    return crc;
}

inline bool validate_packet(const TelemetryPacket& pkt) noexcept {
    if (pkt.magic != TELEMETRY_MAGIC || pkt.version != TELEMETRY_VERSION) {
        return false;
    }
    const auto* raw = reinterpret_cast<const uint8_t*>(&pkt);
    const uint16_t expected = telemetry_crc16(raw, sizeof(TelemetryPacket) - sizeof(pkt.checksum));
    return pkt.checksum == expected;
}

inline std::string extract_device_id(const TelemetryPacket& pkt) {
    size_t len = 0;
    while (len < DEVICE_ID_MAX_LEN && pkt.device_id[len] != '\0') {
        ++len;
    }
    return std::string(pkt.device_id, len);
}

}  // namespace edge
