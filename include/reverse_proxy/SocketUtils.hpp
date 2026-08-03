#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace reverse_proxy {

class SocketHandle {
public:
    SocketHandle() = default;
    explicit SocketHandle(int descriptor) noexcept;
    ~SocketHandle();

    SocketHandle(const SocketHandle&) = delete;
    SocketHandle& operator=(const SocketHandle&) = delete;
    SocketHandle(SocketHandle&& other) noexcept;
    SocketHandle& operator=(SocketHandle&& other) noexcept;

    int get() const noexcept;
    bool valid() const noexcept;
    int release() noexcept;
    void reset(int descriptor = -1) noexcept;

private:
    int descriptor_{-1};
};

enum class ReceiveRequestError {
    None,
    Closed,
    TooLarge,
    IoError,
};

struct ReceivedRequest {
    std::string data;
    ReceiveRequestError error{ReceiveRequestError::None};
};

bool sendAll(int descriptor, std::string_view data);
std::optional<std::string> receiveUntilClose(int descriptor);
ReceivedRequest receiveHttpRequest(
    int descriptor,
    std::size_t maxHeaderSize,
    std::size_t maxBodySize);
SocketHandle createListeningSocket(std::uint16_t port, int backlog = 128);
SocketHandle connectTcp(const std::string& host, std::uint16_t port);
std::uint16_t localPort(int descriptor);

}  // namespace reverse_proxy
