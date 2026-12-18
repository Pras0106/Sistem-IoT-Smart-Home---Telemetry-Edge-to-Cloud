#pragma once

#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <string>

namespace edge {

/**
 * Thread-safe bounded FIFO queue for buffering serialized JSON payloads
 * when the upstream cloud ingestion service is temporarily unreachable.
 */
class OfflineQueue {
public:
    explicit OfflineQueue(size_t max_capacity = 1000)
        : max_capacity_(max_capacity) {}

    void push(std::string payload) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.size() >= max_capacity_) {
            queue_.pop_front();
            ++dropped_count_;
        }
        queue_.push_back(std::move(payload));
    }

    void push_front(std::string payload) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.size() >= max_capacity_) {
            return;
        }
        queue_.push_front(std::move(payload));
    }

    [[nodiscard]] std::optional<std::string> pop() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        std::string item = std::move(queue_.front());
        queue_.pop_front();
        return item;
    }

    [[nodiscard]] size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }

    [[nodiscard]] size_t dropped_count() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return dropped_count_;
    }

private:
    size_t max_capacity_;
    mutable std::mutex mutex_;
    std::deque<std::string> queue_;
    size_t dropped_count_ = 0;
};

}  // namespace edge
