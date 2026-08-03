#include "reverse_proxy/SocketUtils.hpp"

#include "reverse_proxy/HttpParser.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

namespace reverse_proxy {

SocketHandle::SocketHandle(int descriptor) noexcept : descriptor_(descriptor) {}

SocketHandle::~SocketHandle() {
    reset();
}

SocketHandle::SocketHandle(SocketHandle&& other) noexcept
    : descriptor_(other.release()) {}

SocketHandle& SocketHandle::operator=(SocketHandle&& other) noexcept {
    if (this != &other) {
        reset(other.release());
    }
    return *this;
}

int SocketHandle::get() const noexcept {
    return descriptor_;
}

bool SocketHandle::valid() const noexcept {
    return descriptor_ >= 0;
}

int SocketHandle::release() noexcept {
    const int descriptor = descriptor_;
    descriptor_ = -1;
    return descriptor;
}

void SocketHandle::reset(int descriptor) noexcept {
    if (descriptor_ >= 0) {
        ::close(descriptor_);
    }
    descriptor_ = descriptor;
}

bool sendAll(int descriptor, std::string_view data) {
    std::size_t sentBytes = 0;
    while (sentBytes < data.size()) {
        const auto sent = ::send(
            descriptor,
            data.data() + sentBytes,
            data.size() - sentBytes,
#ifdef MSG_NOSIGNAL
            MSG_NOSIGNAL
#else
            0
#endif
        );
        if (sent < 0 && errno == EINTR) {
            continue;
        }
        if (sent <= 0) {
            return false;
        }
        sentBytes += static_cast<std::size_t>(sent);
    }
    return true;
}

std::optional<std::string> receiveUntilClose(int descriptor) {
    std::string data;
    char buffer[8192];

    while (true) {
        const auto received = ::recv(descriptor, buffer, sizeof(buffer), 0);
        if (received > 0) {
            data.append(buffer, static_cast<std::size_t>(received));
            continue;
        }
        if (received == 0) {
            return data;
        }
        if (errno != EINTR) {
            return std::nullopt;
        }
    }
}

ReceivedRequest receiveHttpRequest(
    int descriptor,
    std::size_t maxHeaderSize,
    std::size_t maxBodySize) {
    ReceivedRequest result;
    char buffer[8192];

    while (true) {
        const auto parsed =
            HttpParser::parseRequest(result.data, maxHeaderSize, maxBodySize);
        if (parsed.ok()) {
            result.data.resize(parsed.consumed);
            return result;
        }
        if (parsed.error == ParseError::TooLarge) {
            result.error = ReceiveRequestError::TooLarge;
            return result;
        }
        if (parsed.error == ParseError::BadRequest ||
            parsed.error == ParseError::MethodNotAllowed) {
            return result;
        }

        const auto received = ::recv(descriptor, buffer, sizeof(buffer), 0);
        if (received > 0) {
            result.data.append(buffer, static_cast<std::size_t>(received));
            continue;
        }
        if (received == 0) {
            result.error = ReceiveRequestError::Closed;
            return result;
        }
        if (errno != EINTR) {
            result.error = ReceiveRequestError::IoError;
            return result;
        }
    }
}

SocketHandle createListeningSocket(std::uint16_t port, int backlog) {
    SocketHandle listener(::socket(AF_INET, SOCK_STREAM, 0));
    if (!listener.valid()) {
        return {};
    }

    int reuseAddress = 1;
    if (::setsockopt(
            listener.get(),
            SOL_SOCKET,
            SO_REUSEADDR,
            &reuseAddress,
            sizeof(reuseAddress)) != 0) {
        return {};
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (::bind(
            listener.get(),
            reinterpret_cast<const sockaddr*>(&address),
            sizeof(address)) != 0 ||
        ::listen(listener.get(), backlog) != 0) {
        return {};
    }
    return listener;
}

SocketHandle connectTcp(const std::string& host, std::uint16_t port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* addresses = nullptr;
    const auto portText = std::to_string(port);
    if (::getaddrinfo(host.c_str(), portText.c_str(), &hints, &addresses) != 0) {
        return {};
    }

    SocketHandle connection;
    for (auto* address = addresses; address != nullptr;
         address = address->ai_next) {
        SocketHandle candidate(
            ::socket(address->ai_family, address->ai_socktype, address->ai_protocol));
        if (candidate.valid() &&
            ::connect(candidate.get(), address->ai_addr, address->ai_addrlen) == 0) {
            connection = std::move(candidate);
            break;
        }
    }
    ::freeaddrinfo(addresses);
    return connection;
}

std::uint16_t localPort(int descriptor) {
    sockaddr_in address{};
    socklen_t length = sizeof(address);
    if (::getsockname(
            descriptor, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        return 0;
    }
    return ntohs(address.sin_port);
}

}  // namespace reverse_proxy
