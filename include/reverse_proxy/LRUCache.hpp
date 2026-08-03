#pragma once

#include <chrono>
#include <cstddef>
#include <list>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace reverse_proxy {

template <typename Key, typename Value>
class LRUCache {
public:
    using Duration = std::chrono::steady_clock::duration;

    explicit LRUCache(std::size_t capacity) : capacity_(capacity) {}

    LRUCache(const LRUCache&) = delete;
    LRUCache& operator=(const LRUCache&) = delete;

    std::optional<Value> get(const Key& key) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto mapEntry = entriesByKey_.find(key);
        if (mapEntry == entriesByKey_.end()) {
            return std::nullopt;
        }

        const auto listEntry = mapEntry->second;
        if (std::chrono::steady_clock::now() >= listEntry->expiresAt) {
            entries_.erase(listEntry);
            entriesByKey_.erase(mapEntry);
            return std::nullopt;
        }

        entries_.splice(entries_.begin(), entries_, listEntry);
        return entries_.front().value;
    }

    void put(Key key, Value value, Duration ttl) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (capacity_ == 0) {
            return;
        }

        const auto existing = entriesByKey_.find(key);
        if (existing != entriesByKey_.end()) {
            entries_.erase(existing->second);
            entriesByKey_.erase(existing);
        }

        entries_.push_front(
            Entry{std::move(key), std::move(value),
                  std::chrono::steady_clock::now() + ttl});
        entriesByKey_[entries_.front().key] = entries_.begin();

        if (entries_.size() > capacity_) {
            const auto leastRecent = std::prev(entries_.end());
            entriesByKey_.erase(leastRecent->key);
            entries_.pop_back();
        }
    }

    std::size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return entries_.size();
    }

private:
    struct Entry {
        Key key;
        Value value;
        std::chrono::steady_clock::time_point expiresAt;
    };

    std::size_t capacity_;
    std::list<Entry> entries_;
    std::unordered_map<Key, typename std::list<Entry>::iterator> entriesByKey_;
    mutable std::mutex mutex_;
};

}  // namespace reverse_proxy
