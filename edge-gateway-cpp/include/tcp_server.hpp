#pragma once

#include "aggregator.hpp"

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace edge {

class TcpServer {
public:
    TcpServer(uint16_t port, TelemetryAggregator& aggregator);
    ~TcpServer();

    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    bool start();
    void stop();

private:
    void accept_loop(std::stop_token stop_token);
    void handle_client(int client_fd, std::stop_token stop_token);

    uint16_t             port_;
    TelemetryAggregator& aggregator_;
    int                  listen_fd_ = -1;
    std::atomic<bool>    running_{false};
    std::jthread         accept_thread_;
    std::vector<std::jthread> client_threads_;
};

}  // namespace edge
