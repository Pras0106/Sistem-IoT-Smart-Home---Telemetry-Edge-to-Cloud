#include "http_client.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace edge {

HttpClient::HttpClient(std::string endpoint_url, int timeout_sec)
    : endpoint_url_(std::move(endpoint_url)), timeout_sec_(timeout_sec) {
    std::string rest = endpoint_url_;
    constexpr const char* kHttpPrefix = "http://";
    if (rest.rfind(kHttpPrefix, 0) == 0) {
        rest.erase(0, std::strlen(kHttpPrefix));
    }

    const size_t slash_pos = rest.find('/');
    std::string host_port = (slash_pos == std::string::npos) ? rest : rest.substr(0, slash_pos);
    path_ = (slash_pos == std::string::npos) ? "/" : rest.substr(slash_pos);

    const size_t colon_pos = host_port.find(':');
    if (colon_pos != std::string::npos) {
        host_ = host_port.substr(0, colon_pos);
        port_ = static_cast<uint16_t>(std::stoi(host_port.substr(colon_pos + 1)));
    } else {
        host_ = host_port;
        port_ = 80;
    }
}

HttpResult HttpClient::post_json(const std::string& json_body) const {
    HttpResult result;

    struct addrinfo hints{};
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo* res = nullptr;
    const std::string port_str = std::to_string(port_);
    const int gai = getaddrinfo(host_.c_str(), port_str.c_str(), &hints, &res);
    if (gai != 0) {
        result.error = std::string("getaddrinfo failed: ") + gai_strerror(gai);
        return result;
    }

    int sock = -1;
    for (struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
        sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sock < 0) {
            continue;
        }

        struct timeval tv{};
        tv.tv_sec = timeout_sec_;
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

        if (connect(sock, p->ai_addr, p->ai_addrlen) == 0) {
            break;
        }
        close(sock);
        sock = -1;
    }
    freeaddrinfo(res);

    if (sock < 0) {
        result.error = "Unable to connect to " + host_ + ":" + port_str;
        return result;
    }

    std::ostringstream req;
    req << "POST " << path_ << " HTTP/1.1\r\n"
        << "Host: " << host_ << ":" << port_ << "\r\n"
        << "Content-Type: application/json\r\n"
        << "Content-Length: " << json_body.size() << "\r\n"
        << "Connection: close\r\n\r\n"
        << json_body;

    const std::string req_str = req.str();
    size_t sent = 0;
    while (sent < req_str.size()) {
        const ssize_t n = send(sock, req_str.data() + sent, req_str.size() - sent, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) {
                continue;
            }
            close(sock);
            result.error = "Failed to send HTTP request";
            return result;
        }
        sent += static_cast<size_t>(n);
    }

    char buf[1024];
    std::string response;
    while (true) {
        const ssize_t n = recv(sock, buf, sizeof(buf), 0);
        if (n > 0) {
            response.append(buf, static_cast<size_t>(n));
            if (response.find("\r\n") != std::string::npos) {
                break;
            }
        } else if (n == 0) {
            break;
        } else {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
    }
    close(sock);

    const size_t line_end = response.find("\r\n");
    if (line_end == std::string::npos) {
        result.error = "Empty or malformed HTTP response";
        return result;
    }

    const std::string status_line = response.substr(0, line_end);
    const size_t sp1 = status_line.find(' ');
    if (sp1 == std::string::npos) {
        result.error = "Malformed HTTP status line";
        return result;
    }

    try {
        result.status_code = std::stoi(status_line.substr(sp1 + 1, 3));
    } catch (...) {
        result.error = "Invalid HTTP status code";
        return result;
    }

    result.ok = (result.status_code >= 200 && result.status_code < 300);
    if (!result.ok) {
        result.error = "HTTP status " + std::to_string(result.status_code);
    }
    return result;
}

}  // namespace edge
