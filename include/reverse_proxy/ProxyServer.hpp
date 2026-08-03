#pragma once

#include "reverse_proxy/BackendClient.hpp"
#include "reverse_proxy/LRUCache.hpp"
#include "reverse_proxy/Metrics.hpp"
#include "reverse_proxy/SocketUtils.hpp"
#include "reverse_proxy/ThreadPool.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <ostream>
#include <string>

namespace reverse_proxy {

struct ProxyConfig {
    std::uint16_t listenPort{8080};
    std::string backendHost{"127.0.0.1"};
    std::uint16_t backendPort{9000};
    std::size_t workerCount{4};
    std::size_t cacheCapacity{100};
    std::chrono::seconds cacheTtl{30};
    std::size_t maxHeaderSize{16 * 1024};
    std::size_t maxBodySize{1024 * 1024};
    std::size_t maxCachedResponseSize{1024 * 1024};
    std::ostream* logStream{nullptr};
};

class ProxyServer {
public:
    explicit ProxyServer(ProxyConfig config);
    ~ProxyServer();

    ProxyServer(const ProxyServer&) = delete;
    ProxyServer& operator=(const ProxyServer&) = delete;

    bool start();
    void run(const volatile std::sig_atomic_t* stopRequested = nullptr);
    void stop();
    std::uint16_t boundPort() const noexcept;
    const Metrics& metrics() const noexcept;

private:
    void handleClient(int clientDescriptor);
    static std::string errorResponse(
        int status,
        const std::string& reason,
        const std::string& extraHeaders = {});
    void logRequest(
        const std::string& method,
        const std::string& target,
        int status,
        const std::string& cacheState,
        std::size_t bytes,
        std::chrono::steady_clock::time_point startedAt);

    ProxyConfig config_;
    SocketHandle listener_;
    ThreadPool threadPool_;
    BackendClient backend_;
    LRUCache<std::string, std::string> cache_;
    Metrics metrics_;
    std::mutex logMutex_;
    std::atomic<bool> stopping_{false};
    std::uint16_t boundPort_{0};
};

}  // namespace reverse_proxy
