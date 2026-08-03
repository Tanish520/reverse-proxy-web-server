#pragma once

#include "reverse_proxy/HttpTypes.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace reverse_proxy {

class HttpParser {
public:
    static RequestParseResult parseRequest(
        std::string_view data,
        std::size_t maxHeaderSize,
        std::size_t maxBodySize);

    static std::string serializeForBackend(
        const HttpRequest& request,
        const std::string& backendHost,
        std::uint16_t backendPort);

    static std::optional<HttpResponseMetadata> parseResponseMetadata(
        std::string_view response);

    static bool canUseCache(const HttpRequest& request);
    static std::string buildCacheKey(const HttpRequest& request);

    static bool shouldCacheResponse(
        const HttpRequest& request,
        const HttpResponseMetadata& response,
        std::size_t responseSize,
        std::size_t maxCacheableSize);
};

}  // namespace reverse_proxy
