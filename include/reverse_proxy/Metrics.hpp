#pragma once

#include <atomic>
#include <cstddef>

namespace reverse_proxy {

struct Metrics {
    std::atomic<std::size_t> totalRequests{0};
    std::atomic<std::size_t> cacheHits{0};
    std::atomic<std::size_t> cacheMisses{0};
    std::atomic<std::size_t> backendFailures{0};
};

}  // namespace reverse_proxy
