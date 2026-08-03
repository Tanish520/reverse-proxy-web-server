#include "reverse_proxy/BackendClient.hpp"

#include "reverse_proxy/HttpParser.hpp"
#include "reverse_proxy/SocketUtils.hpp"

#include <sys/socket.h>
#include <utility>

namespace reverse_proxy {

BackendClient::BackendClient(std::string host, std::uint16_t port)
    : host_(std::move(host)), port_(port) {}

BackendResult BackendClient::forward(const HttpRequest& request) const {
    BackendResult result;
    auto connection = connectTcp(host_, port_);
    if (!connection.valid()) {
        return result;
    }

    const auto outgoing =
        HttpParser::serializeForBackend(request, host_, port_);
    if (!sendAll(connection.get(), outgoing)) {
        return result;
    }
    ::shutdown(connection.get(), SHUT_WR);

    auto response = receiveUntilClose(connection.get());
    if (!response.has_value()) {
        return result;
    }
    auto metadata = HttpParser::parseResponseMetadata(*response);
    if (!metadata.has_value()) {
        return result;
    }
    if (metadata->contentLength.has_value() &&
        response->size() - metadata->headerSize != *metadata->contentLength) {
        return result;
    }

    result.success = true;
    result.response = std::move(*response);
    result.metadata = std::move(*metadata);
    return result;
}

}  // namespace reverse_proxy
