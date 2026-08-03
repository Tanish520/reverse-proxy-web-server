#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>

namespace reverse_proxy {

using Headers = std::unordered_map<std::string, std::string>;

struct HttpRequest {
    std::string method;
    std::string target;
    std::string version;
    Headers headers;
    std::string body;
};

enum class ParseError {
    None,
    Incomplete,
    BadRequest,
    MethodNotAllowed,
    TooLarge,
};

struct RequestParseResult {
    HttpRequest request;
    ParseError error{ParseError::None};
    std::size_t consumed{0};

    bool ok() const noexcept {
        return error == ParseError::None;
    }
};

struct HttpResponseMetadata {
    int statusCode{0};
    Headers headers;
    std::size_t headerSize{0};
    std::optional<std::size_t> contentLength;
};

}  // namespace reverse_proxy
