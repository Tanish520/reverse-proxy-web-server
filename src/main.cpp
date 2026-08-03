#include "reverse_proxy/ProxyServer.hpp"

#include <csignal>
#include <iostream>

namespace {

volatile std::sig_atomic_t stopRequested = 0;

void interruptAccept(int) {
    stopRequested = 1;
}

void installSignalHandlers() {
    struct sigaction stopAction {};
    stopAction.sa_handler = interruptAccept;
    sigemptyset(&stopAction.sa_mask);
    sigaction(SIGINT, &stopAction, nullptr);
    sigaction(SIGTERM, &stopAction, nullptr);

    struct sigaction pipeAction {};
    pipeAction.sa_handler = SIG_IGN;
    sigemptyset(&pipeAction.sa_mask);
    sigaction(SIGPIPE, &pipeAction, nullptr);
}

}  // namespace

int main() {
    installSignalHandlers();

    sigset_t stopSignals;
    sigemptyset(&stopSignals);
    sigaddset(&stopSignals, SIGINT);
    sigaddset(&stopSignals, SIGTERM);
    sigprocmask(SIG_BLOCK, &stopSignals, nullptr);

    reverse_proxy::ProxyConfig config;
    config.logStream = &std::cout;
    reverse_proxy::ProxyServer server(config);
    sigprocmask(SIG_UNBLOCK, &stopSignals, nullptr);
    if (!server.start()) {
        std::cerr << "Failed to listen on port " << config.listenPort << '\n';
        return 1;
    }

    std::cout << "Proxy listening on http://127.0.0.1:" << server.boundPort()
              << " and forwarding to http://" << config.backendHost << ':'
              << config.backendPort << '\n';
    server.run(&stopRequested);
    return 0;
}
