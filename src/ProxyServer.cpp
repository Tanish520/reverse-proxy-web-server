#include "reverse_proxy/ProxyServer.hpp"

#include "reverse_proxy/HttpParser.hpp"

#include <cerrno>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>
#include <thread>

namespace reverse_proxy {

ProxyServer::ProxyServer(ProxyConfig config)
    : config_(std::move(config)),
      threadPool_(config_.workerCount),
      backend_(config_.backendHost, config_.backendPort),
      cache_(config_.cacheCapacity) {}

ProxyServer::~ProxyServer() {
    stop();
    threadPool_.shutdown();
}

bool ProxyServer::start() {
    listener_ = createListeningSocket(config_.listenPort);
    if (!listener_.valid()) {
        return false;
    }
    boundPort_ = localPort(listener_.get());
    stopping_ = false;
    return true;
}

void ProxyServer::run(const volatile std::sig_atomic_t* stopRequested) {
    if (!listener_.valid()) {
        return;
    }

    while (!stopping_ &&
           (stopRequested == nullptr || *stopRequested == 0)) {
        const int client = ::accept(listener_.get(), nullptr, nullptr);
        if (client < 0) {
            if (errno == EINTR) {
                break;
            }
            break;
        }
        if (stopping_) {
            ::close(client);
            break;
        }

        try {
            threadPool_.submit([this, client] { handleClient(client); });
        } catch (...) {
            ::close(client);
            break;
        }
    }

    listener_.reset();
    threadPool_.shutdown();
}

void ProxyServer::stop() {
    if (stopping_.exchange(true) || !listener_.valid()) {
        return;
    }
    auto wakeup = connectTcp("127.0.0.1", boundPort_);
}

std::uint16_t ProxyServer::boundPort() const noexcept {
    return boundPort_;
}

const Metrics& ProxyServer::metrics() const noexcept {
    return metrics_;
}

void ProxyServer::handleClient(int clientDescriptor) {
    SocketHandle client(clientDescriptor);
    const auto startedAt = std::chrono::steady_clock::now();
    ++metrics_.totalRequests;

    const auto respond = [&](const std::string& response,
                             int status,
                             const std::string& method,
                             const std::string& target,
                             const std::string& cacheState) {
        sendAll(client.get(), response);
        logRequest(
            method, target, status, cacheState, response.size(), startedAt);
    };

    const auto received = receiveHttpRequest(
        client.get(), config_.maxHeaderSize, config_.maxBodySize);
    if (received.error != ReceiveRequestError::None) {
        respond(errorResponse(400, "Bad Request"), 400, "-", "-", "BYPASS");
        return;
    }

    const auto parsed = HttpParser::parseRequest(
        received.data, config_.maxHeaderSize, config_.maxBodySize);
    if (parsed.error == ParseError::MethodNotAllowed) {
        respond(
            errorResponse(405, "Method Not Allowed", "Allow: GET, POST\r\n"),
            405,
            parsed.request.method,
            parsed.request.target,
            "BYPASS");
        return;
    }
    if (!parsed.ok()) {
        respond(errorResponse(400, "Bad Request"), 400, "-", "-", "BYPASS");
        return;
    }

    const bool cacheAllowed = HttpParser::canUseCache(parsed.request);
    std::string cacheKey;
    if (cacheAllowed) {
        cacheKey = HttpParser::buildCacheKey(parsed.request);
        auto cachedResponse = cache_.get(cacheKey);
        if (cachedResponse.has_value()) {
            ++metrics_.cacheHits;
            respond(
                *cachedResponse,
                200,
                parsed.request.method,
                parsed.request.target,
                "HIT");
            return;
        }
        ++metrics_.cacheMisses;
    }

    auto backendResult = backend_.forward(parsed.request);
    if (!backendResult.success) {
        ++metrics_.backendFailures;
        respond(
            errorResponse(502, "Bad Gateway"),
            502,
            parsed.request.method,
            parsed.request.target,
            cacheAllowed ? "MISS" : "BYPASS");
        return;
    }
    if (cacheAllowed && HttpParser::shouldCacheResponse(
                            parsed.request,
                            backendResult.metadata,
                            backendResult.response.size(),
                            config_.maxCachedResponseSize)) {
        cache_.put(cacheKey, backendResult.response, config_.cacheTtl);
    }
    respond(
        backendResult.response,
        backendResult.metadata.statusCode,
        parsed.request.method,
        parsed.request.target,
        cacheAllowed ? "MISS" : "BYPASS");
}

std::string ProxyServer::errorResponse(
    int status,
    const std::string& reason,
    const std::string& extraHeaders) {
    const std::string body = reason + '\n';
    std::ostringstream response;
    response << "HTTP/1.1 " << status << ' ' << reason << "\r\n"
             << "Content-Type: text/plain\r\n"
             << "Content-Length: " << body.size() << "\r\n"
             << "Connection: close\r\n"
             << extraHeaders << "\r\n"
             << body;
    return response.str();
}

void ProxyServer::logRequest(
    const std::string& method,
    const std::string& target,
    int status,
    const std::string& cacheState,
    std::size_t bytes,
    std::chrono::steady_clock::time_point startedAt) {
    if (config_.logStream == nullptr) {
        return;
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - startedAt);
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
    localtime_r(&time, &localTime);

    std::lock_guard<std::mutex> lock(logMutex_);
    *config_.logStream << std::put_time(&localTime, "%Y-%m-%dT%H:%M:%S")
                       << " thread=" << std::this_thread::get_id()
                       << " method=" << method << " target=" << target
                       << " status=" << status << " cache=" << cacheState
                       << " bytes=" << bytes
                       << " latency_ms=" << elapsed.count() << '\n';
}

}  // namespace reverse_proxy
