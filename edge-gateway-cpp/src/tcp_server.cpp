#include "tcp_server.hpp"
#include "telemetry_packet.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace edge {

TcpServer::TcpServer(uint16_t port, TelemetryAggregator& aggregator)
    : port_(port), aggregator_(aggregator) {}

TcpServer::~TcpServer() {
    stop();
}

bool TcpServer::start() {
    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) {
        std::cerr << "[GATEWAY] socket() failed: " << std::strerror(errno) << '\n';
        return false;
    }

    int opt = 1;
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(port_);

    if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "[GATEWAY] bind(:" << port_ << ") failed: " << std::strerror(errno) << '\n';
        close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }

    if (listen(listen_fd_, 16) < 0) {
        std::cerr << "[GATEWAY] listen() failed: " << std::strerror(errno) << '\n';
        close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }

    running_ = true;
    accept_thread_ = std::jthread([this](std::stop_token st) { accept_loop(st); });
    std::cout << "[GATEWAY] TCP server listening on 0.0.0.0:" << port_ << '\n';
    return true;
}

void TcpServer::stop() {
    if (!running_.exchange(false)) {
        return;
    }
    if (accept_thread_.joinable()) {
        accept_thread_.request_stop();
    }
    if (listen_fd_ >= 0) {
        shutdown(listen_fd_, SHUT_RDWR);
        close(listen_fd_);
        listen_fd_ = -1;
    }
    if (accept_thread_.joinable()) {
        accept_thread_.join();
    }
    for (auto& t : client_threads_) {
        if (t.joinable()) {
            t.request_stop();
            t.join();
        }
    }
    client_threads_.clear();
}

void TcpServer::accept_loop(std::stop_token stop_token) {
    while (!stop_token.stop_requested() && running_) {
        pollfd pfd{};
        pfd.fd     = listen_fd_;
        pfd.events = POLLIN;

        const int ready = poll(&pfd, 1, 250);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (ready == 0) {
            continue;
        }

        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        const int client_fd = accept(listen_fd_, reinterpret_cast<sockaddr*>(&client_addr), &client_len);
        if (client_fd < 0) {
            if (errno == EINTR || !running_) {
                break;
            }
            continue;
        }

        char ip_buf[INET_ADDRSTRLEN] = {0};
        inet_ntop(AF_INET, &client_addr.sin_addr, ip_buf, sizeof(ip_buf));
        std::cout << "[GATEWAY] Sensor client connected from " << ip_buf
                  << ":" << ntohs(client_addr.sin_port) << '\n';

        client_threads_.emplace_back([this, client_fd](std::stop_token st) {
            handle_client(client_fd, st);
        });
    }
}

void TcpServer::handle_client(int client_fd, std::stop_token stop_token) {
    std::vector<uint8_t> buffer;
    buffer.reserve(4096);
    uint8_t chunk[1024];

    while (!stop_token.stop_requested() && running_) {
        pollfd pfd{};
        pfd.fd     = client_fd;
        pfd.events = POLLIN;

        const int ready = poll(&pfd, 1, 250);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (ready == 0) {
            continue;
        }

        const ssize_t n = recv(client_fd, chunk, sizeof(chunk), 0);
        if (n <= 0) {
            break;
        }
        buffer.insert(buffer.end(), chunk, chunk + n);

        // Parse 62-byte frames with 0xAA55 magic resynchronization
        while (buffer.size() >= sizeof(TelemetryPacket)) {
            uint16_t magic = 0;
            std::memcpy(&magic, buffer.data(), sizeof(magic));
            if (magic != TELEMETRY_MAGIC) {
                buffer.erase(buffer.begin());
                continue;
            }

            TelemetryPacket pkt{};
            std::memcpy(&pkt, buffer.data(), sizeof(TelemetryPacket));

            if (!validate_packet(pkt)) {
                std::cerr << "[GATEWAY] Dropped corrupted packet (CRC/version mismatch)\n";
                buffer.erase(buffer.begin() + 2);
                continue;
            }

            aggregator_.add_sample(pkt);
            buffer.erase(buffer.begin(), buffer.begin() + sizeof(TelemetryPacket));
        }
    }

    close(client_fd);
    std::cout << "[GATEWAY] Sensor client disconnected.\n";
}

}  // namespace edge
