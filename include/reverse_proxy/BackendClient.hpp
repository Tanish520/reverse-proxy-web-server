#pragma once

#include "reverse_proxy/HttpTypes.hpp"

#include <cstdint>
#include <string>

namespace reverse_proxy {

struct BackendResult {
    bool success{false};
    std::string response;
    HttpResponseMetadata metadata;
};

class BackendClient {
public:
    BackendClient(std::string host, std::uint16_t port);
    BackendResult forward(const HttpRequest& request) const;

private:
    std::string host_;
    std::uint16_t port_;
};

}  // namespace reverse_proxy
