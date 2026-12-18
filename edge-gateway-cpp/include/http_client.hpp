#pragma once

#include <cstdint>
#include <string>

namespace edge {

struct HttpResult {
    bool ok = false;
    int  status_code = 0;
    std::string error;
};

class HttpClient {
public:
    explicit HttpClient(std::string endpoint_url, int timeout_sec = 3);

    [[nodiscard]] HttpResult post_json(const std::string& json_body) const;
    [[nodiscard]] const std::string& endpoint_url() const noexcept { return endpoint_url_; }

private:
    std::string endpoint_url_;
    std::string host_;
    uint16_t    port_ = 80;
    std::string path_ = "/";
    int         timeout_sec_ = 3;
};

}  // namespace edge
