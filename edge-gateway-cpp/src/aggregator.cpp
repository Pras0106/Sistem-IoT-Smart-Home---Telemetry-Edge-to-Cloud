#include "aggregator.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace edge {

namespace {

std::string json_escape(const std::string& input) {
    std::ostringstream oss;
    for (char ch : input) {
        switch (ch) {
            case '"':  oss << "\\\""; break;
            case '\\': oss << "\\\\"; break;
            case '\b': oss << "\\b";  break;
            case '\f': oss << "\\f";  break;
            case '\n': oss << "\\n";  break;
            case '\r': oss << "\\r";  break;
            case '\t': oss << "\\t";  break;
            default:
                if (static_cast<unsigned char>(ch) < 0x20) {
                    oss << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<int>(static_cast<unsigned char>(ch));
                } else {
                    oss << ch;
                }
        }
    }
    return oss.str();
}

void write_stats_json(std::ostringstream& oss, const MetricStats& stats) {
    oss << std::fixed << std::setprecision(2)
        << "{\"avg\":" << stats.avg()
        << ",\"min\":" << stats.min
        << ",\"max\":" << stats.max << "}";
}

}  // namespace

void MetricStats::add(double value) noexcept {
    if (count == 0) {
        min = value;
        max = value;
    } else {
        min = std::min(min, value);
        max = std::max(max, value);
    }
    sum += value;
    ++count;
}

double MetricStats::avg() const noexcept {
    return count == 0 ? 0.0 : (sum / static_cast<double>(count));
}

std::string AggregatedTelemetry::to_json() const {
    std::ostringstream oss;
    oss << "{"
        << "\"device_id\":\"" << json_escape(device_id) << "\","
        << "\"window_start_ms\":" << window_start_ms << ","
        << "\"window_end_ms\":" << window_end_ms << ","
        << "\"sample_count\":" << sample_count << ","
        << "\"anomaly_detected\":" << (anomaly_detected ? "true" : "false") << ","
        << "\"temperature_c\":";
    write_stats_json(oss, temperature_c);
    oss << ",\"humidity_pct\":";
    write_stats_json(oss, humidity_pct);
    oss << ",\"power_watts\":";
    write_stats_json(oss, power_watts);
    oss << ",\"voltage\":";
    write_stats_json(oss, voltage);
    oss << "}";
    return oss.str();
}

void TelemetryAggregator::add_sample(const TelemetryPacket& pkt) {
    std::string device_id = extract_device_id(pkt);
    if (device_id.empty()) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    auto& bucket = buckets_[device_id];
    if (bucket.sample_count == 0) {
        bucket.window_start_ms = pkt.timestamp_ms;
    }
    bucket.temperature_c.add(static_cast<double>(pkt.temperature_c));
    bucket.humidity_pct.add(static_cast<double>(pkt.humidity_pct));
    bucket.power_watts.add(static_cast<double>(pkt.power_watts));
    bucket.voltage.add(static_cast<double>(pkt.voltage));
    if ((pkt.flags & TELEMETRY_FLAG_ANOMALY_SPIKE) != 0) {
        bucket.anomaly_detected = true;
    }
    ++bucket.sample_count;
}

std::vector<AggregatedTelemetry> TelemetryAggregator::flush_windows(uint64_t now_ms) {
    std::vector<AggregatedTelemetry> flushed;
    std::lock_guard<std::mutex> lock(mutex_);

    for (auto& [device_id, bucket] : buckets_) {
        if (bucket.sample_count == 0) {
            continue;
        }
        AggregatedTelemetry agg;
        agg.device_id        = device_id;
        agg.window_start_ms  = bucket.window_start_ms;
        agg.window_end_ms    = now_ms;
        agg.sample_count     = bucket.sample_count;
        agg.anomaly_detected = bucket.anomaly_detected;
        agg.temperature_c    = bucket.temperature_c;
        agg.humidity_pct     = bucket.humidity_pct;
        agg.power_watts      = bucket.power_watts;
        agg.voltage          = bucket.voltage;
        flushed.push_back(std::move(agg));

        bucket = DeviceBucket{};
    }

    return flushed;
}

}  // namespace edge
