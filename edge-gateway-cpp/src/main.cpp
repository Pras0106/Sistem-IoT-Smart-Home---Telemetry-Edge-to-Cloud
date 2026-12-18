#include "aggregator.hpp"
#include "http_client.hpp"
#include "offline_queue.hpp"
#include "tcp_server.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

namespace {

std::atomic<bool> g_running{true};

void handle_signal(int) {
    g_running = false;
}

uint64_t now_epoch_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

void print_usage(const char* prog) {
    std::cout << "Usage: " << prog
              << " [--listen-port PORT] [--cloud-url URL] [--window-ms MS] [--max-queue N]\n";
}

}  // namespace

int main(int argc, char** argv) {
    uint16_t listen_port = 9000;
    std::string cloud_url = "http://localhost:8080/api/v1/telemetry";
    uint64_t window_ms = 5000;
    size_t max_queue = 1000;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--listen-port" && i + 1 < argc) {
            listen_port = static_cast<uint16_t>(std::atoi(argv[++i]));
        } else if (arg == "--cloud-url" && i + 1 < argc) {
            cloud_url = argv[++i];
        } else if (arg == "--window-ms" && i + 1 < argc) {
            window_ms = static_cast<uint64_t>(std::atoll(argv[++i]));
        } else if (arg == "--max-queue" && i + 1 < argc) {
            max_queue = static_cast<size_t>(std::atoll(argv[++i]));
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        }
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);
    std::signal(SIGPIPE, SIG_IGN);

    edge::TelemetryAggregator aggregator;
    edge::OfflineQueue offline_queue(max_queue);
    edge::HttpClient http_client(cloud_url, 3);
    edge::TcpServer tcp_server(listen_port, aggregator);

    if (!tcp_server.start()) {
        return 1;
    }

    std::cout << "[GATEWAY] Cloud endpoint: " << cloud_url
              << " | Window: " << window_ms << "ms"
              << " | Offline queue cap: " << max_queue << '\n';

    auto last_flush = std::chrono::steady_clock::now();

    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        const auto now = std::chrono::steady_clock::now();
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_flush).count();
        if (elapsed_ms < static_cast<long long>(window_ms)) {
            continue;
        }
        last_flush = now;

        // 1. Flush current 5-second aggregated windows into the dispatch queue
        const uint64_t epoch_ms = now_epoch_ms();
        auto batches = aggregator.flush_windows(epoch_ms);
        for (const auto& agg : batches) {
            std::cout << "[AGGREGATED] " << agg.device_id
                      << " | samples=" << agg.sample_count
                      << " | T_avg=" << agg.temperature_c.avg() << "C"
                      << " | P_avg=" << agg.power_watts.avg() << "W"
                      << (agg.anomaly_detected ? " [ANOMALY]" : "")
                      << '\n';
            offline_queue.push(agg.to_json());
        }

        // 2. Drain offline queue in FIFO order
        size_t sent_count = 0;
        while (auto payload = offline_queue.pop()) {
            const auto res = http_client.post_json(*payload);
            if (!res.ok) {
                offline_queue.push_front(std::move(*payload));
                std::cerr << "[GATEWAY] Cloud unreachable (" << res.error
                          << "). Buffered in offline queue (size=" << offline_queue.size()
                          << ", dropped=" << offline_queue.dropped_count() << ").\n";
                break;
            }
            ++sent_count;
        }

        if (sent_count > 0) {
            std::cout << "[GATEWAY] Dispatched " << sent_count
                      << " aggregated payload(s) to cloud (remaining queue="
                      << offline_queue.size() << ").\n";
        }
    }

    std::cout << "\n[GATEWAY] Shutting down...\n";
    tcp_server.stop();
    return 0;
}
