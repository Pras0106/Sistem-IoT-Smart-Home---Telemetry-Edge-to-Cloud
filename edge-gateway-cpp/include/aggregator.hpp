#pragma once

#include "telemetry_packet.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace edge {

struct MetricStats {
    double sum = 0.0;
    double min = 0.0;
    double max = 0.0;
    size_t count = 0;

    void add(double value) noexcept;
    [[nodiscard]] double avg() const noexcept;
};

struct AggregatedTelemetry {
    std::string device_id;
    uint64_t    window_start_ms = 0;
    uint64_t    window_end_ms   = 0;
    size_t      sample_count    = 0;
    bool        anomaly_detected = false;

    MetricStats temperature_c;
    MetricStats humidity_pct;
    MetricStats power_watts;
    MetricStats voltage;

    [[nodiscard]] std::string to_json() const;
};

class TelemetryAggregator {
public:
    void add_sample(const TelemetryPacket& pkt);
    [[nodiscard]] std::vector<AggregatedTelemetry> flush_windows(uint64_t now_ms);

private:
    struct DeviceBucket {
        uint64_t    window_start_ms = 0;
        size_t      sample_count    = 0;
        bool        anomaly_detected = false;
        MetricStats temperature_c;
        MetricStats humidity_pct;
        MetricStats power_watts;
        MetricStats voltage;
    };

    std::mutex mutex_;
    std::unordered_map<std::string, DeviceBucket> buckets_;
};

}  // namespace edge
