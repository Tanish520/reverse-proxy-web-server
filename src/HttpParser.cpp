#include "reverse_proxy/HttpParser.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <limits>
#include <sstream>
#include <vector>

namespace reverse_proxy {
namespace {

std::string trim(std::string_view value) {
    std::size_t first = 0;
    while (first < value.size() &&
           (value[first] == ' ' || value[first] == '\t')) {
        ++first;
    }

    std::size_t last = value.size();
    while (last > first &&
           (value[last - 1] == ' ' || value[last - 1] == '\t')) {
        --last;
    }
    return std::string(value.substr(first, last - first));
}

std::string lowercase(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(), [](char ch) {
        return static_cast<char>(
            std::tolower(static_cast<unsigned char>(ch)));
    });
    return result;
}

bool validHeaderName(std::string_view name) {
    if (name.empty()) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](char ch) {
        const auto byte = static_cast<unsigned char>(ch);
        return std::isalnum(byte) != 0 ||
               std::string_view("!#$%&'*+-.^_`|~").find(ch) !=
                   std::string_view::npos;
    });
}

bool parseUnsigned(std::string_view text, std::size_t& result) {
    if (text.empty()) {
        return false;
    }
    std::size_t value = 0;
    const auto parsed =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
        return false;
    }
    result = value;
    return true;
}

bool parseHeaderBlock(
    std::string_view block,
    Headers& headers,
    std::optional<std::size_t>* contentLength) {
    std::size_t position = 0;

    while (position < block.size()) {
        const auto lineEnd = block.find("\r\n", position);
        const auto end = lineEnd == std::string_view::npos ? block.size() : lineEnd;
        const auto line = block.substr(position, end - position);
        if (line.empty()) {
            return false;
        }

        const auto colon = line.find(':');
        if (colon == std::string_view::npos ||
            !validHeaderName(line.substr(0, colon))) {
            return false;
        }

        const auto name = lowercase(line.substr(0, colon));
        const auto value = trim(line.substr(colon + 1));
        if (std::any_of(value.begin(), value.end(), [](char ch) {
                const auto byte = static_cast<unsigned char>(ch);
                return (byte < 32 && ch != '\t') || byte == 127;
            })) {
            return false;
        }

        if (contentLength != nullptr && name == "content-length") {
            std::size_t parsedLength = 0;
            if (!parseUnsigned(value, parsedLength)) {
                return false;
            }
            if (contentLength->has_value() &&
                contentLength->value() != parsedLength) {
                return false;
            }
            *contentLength = parsedLength;
        }

        auto existing = headers.find(name);
        if (name == "host" && existing != headers.end()) {
            return false;
        }
        if (existing == headers.end()) {
            headers.emplace(name, value);
        } else if (name != "content-length") {
            existing->second += ", " + value;
        }

        if (lineEnd == std::string_view::npos) {
            break;
        }
        position = lineEnd + 2;
    }
    return true;
}

std::string createHostHeader(const std::string& host, std::uint16_t port) {
    return host + ':' + std::to_string(port);
}

}  // namespace

RequestParseResult HttpParser::parseRequest(
    std::string_view data,
    std::size_t maxHeaderSize,
    std::size_t maxBodySize) {
    RequestParseResult result;
    const auto headerEnd = data.find("\r\n\r\n");

    if (headerEnd == std::string_view::npos) {
        result.error = data.size() > maxHeaderSize ? ParseError::TooLarge
                                                   : ParseError::Incomplete;
        return result;
    }

    const std::size_t bodyStart = headerEnd + 4;
    if (bodyStart > maxHeaderSize) {
        result.error = ParseError::TooLarge;
        return result;
    }

    const auto firstLineEnd = data.find("\r\n");
    if (firstLineEnd == std::string_view::npos || firstLineEnd > headerEnd) {
        result.error = ParseError::BadRequest;
        return result;
    }

    std::istringstream requestLine(std::string(data.substr(0, firstLineEnd)));
    std::string extra;
    if (!(requestLine >> result.request.method >> result.request.target >>
          result.request.version) ||
        (requestLine >> extra) || result.request.target.empty() ||
        result.request.version != "HTTP/1.1") {
        result.error = ParseError::BadRequest;
        return result;
    }

    if (result.request.method != "GET" && result.request.method != "POST") {
        result.error = ParseError::MethodNotAllowed;
        return result;
    }

    std::optional<std::size_t> contentLength;
    const auto headerBlock = data.substr(
        firstLineEnd + 2, headerEnd - (firstLineEnd + 2));
    if (!headerBlock.empty() &&
        !parseHeaderBlock(headerBlock, result.request.headers, &contentLength)) {
        result.error = ParseError::BadRequest;
        return result;
    }

    if (result.request.headers.find("transfer-encoding") !=
        result.request.headers.end()) {
        result.error = ParseError::BadRequest;
        return result;
    }
    const auto host = result.request.headers.find("host");
    if (host == result.request.headers.end() || host->second.empty()) {
        result.error = ParseError::BadRequest;
        return result;
    }

    const std::size_t bodyLength = contentLength.value_or(0);
    if (bodyLength > maxBodySize) {
        result.error = ParseError::TooLarge;
        return result;
    }
    if (data.size() - bodyStart < bodyLength) {
        result.error = ParseError::Incomplete;
        return result;
    }

    result.request.body = std::string(data.substr(bodyStart, bodyLength));
    result.consumed = bodyStart + bodyLength;
    return result;
}

std::string HttpParser::serializeForBackend(
    const HttpRequest& request,
    const std::string& backendHost,
    std::uint16_t backendPort) {
    std::ostringstream output;
    output << request.method << ' ' << request.target << " HTTP/1.1\r\n";

    for (const auto& [name, value] : request.headers) {
        if (name == "host" || name == "connection" ||
            name == "content-length" || name == "proxy-connection") {
            continue;
        }
        output << name << ": " << value << "\r\n";
    }

    output << "Host: " << createHostHeader(backendHost, backendPort) << "\r\n";
    output << "Connection: close\r\n";
    if (request.method == "POST" || !request.body.empty()) {
        output << "Content-Length: " << request.body.size() << "\r\n";
    }
    output << "\r\n" << request.body;
    return output.str();
}

std::optional<HttpResponseMetadata> HttpParser::parseResponseMetadata(
    std::string_view response) {
    const auto headerEnd = response.find("\r\n\r\n");
    const auto firstLineEnd = response.find("\r\n");
    if (headerEnd == std::string_view::npos ||
        firstLineEnd == std::string_view::npos || firstLineEnd > headerEnd) {
        return std::nullopt;
    }

    const auto statusLine = response.substr(0, firstLineEnd);
    std::istringstream input{std::string(statusLine)};
    std::string version;
    std::string statusText;
    if (!(input >> version >> statusText) ||
        (version != "HTTP/1.0" && version != "HTTP/1.1") ||
        statusText.size() != 3 ||
        !std::all_of(statusText.begin(), statusText.end(), [](char ch) {
            return std::isdigit(static_cast<unsigned char>(ch)) != 0;
        })) {
        return std::nullopt;
    }

    HttpResponseMetadata metadata;
    metadata.statusCode = std::stoi(statusText);
    metadata.headerSize = headerEnd + 4;
    std::optional<std::size_t> contentLength;
    const auto headerBlock = response.substr(
        firstLineEnd + 2, headerEnd - (firstLineEnd + 2));
    if (!headerBlock.empty() &&
        !parseHeaderBlock(headerBlock, metadata.headers, &contentLength)) {
        return std::nullopt;
    }
    if (contentLength.has_value() &&
        metadata.headers.find("transfer-encoding") != metadata.headers.end()) {
        return std::nullopt;
    }
    metadata.contentLength = contentLength;
    return metadata;
}

bool HttpParser::canUseCache(const HttpRequest& request) {
    return request.method == "GET" &&
           request.headers.find("authorization") == request.headers.end();
}

std::string HttpParser::buildCacheKey(const HttpRequest& request) {
    const auto host = request.headers.find("host");
    return request.method + '|' +
           (host == request.headers.end() ? std::string{} : host->second) + '|' +
           request.target;
}

bool HttpParser::shouldCacheResponse(
    const HttpRequest& request,
    const HttpResponseMetadata& response,
    std::size_t responseSize,
    std::size_t maxCacheableSize) {
    if (!canUseCache(request) || response.statusCode != 200 ||
        responseSize > maxCacheableSize ||
        response.headers.find("set-cookie") != response.headers.end()) {
        return false;
    }
    if (response.headers.find("transfer-encoding") != response.headers.end()) {
        return false;
    }

    const auto cacheControl = response.headers.find("cache-control");
    if (cacheControl == response.headers.end()) {
        return true;
    }
    const auto directives = lowercase(cacheControl->second);
    return directives.find("no-store") == std::string::npos &&
           directives.find("private") == std::string::npos;
}

}  // namespace reverse_proxy
