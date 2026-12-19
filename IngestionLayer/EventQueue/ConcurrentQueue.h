#ifndef CONCURRENTQUEUE_H
#define CONCURRENTQUEUE_H

#include <condition_variable>
#include <mutex>
#include <queue>
#include <utility>

// Unbounded MPMC queue. Consumers can poll (try_pop) or block (wait_pop) until an item
// arrives or the queue is closed. After close(), wait_pop drains what is left and then
// returns false, which gives the consumer thread a clean shutdown signal.
template <typename T>
class ConcurrentQueue {
public:
    void push(T in) {
        {
            std::lock_guard<std::mutex> lg(m_);
            q_.push(std::move(in));
        }
        cv_.notify_one();
    }

    bool try_pop(T& out) {
        std::lock_guard<std::mutex> lg(m_);
        if (q_.empty()) return false;
        out = std::move(q_.front());
        q_.pop();
        return true;
    }

    bool wait_pop(T& out) {
        std::unique_lock<std::mutex> lk(m_);
        cv_.wait(lk, [this] { return !q_.empty() || closed_; });
        if (q_.empty()) return false;  // closed and drained
        out = std::move(q_.front());
        q_.pop();
        return true;
    }

    void close() {
        {
            std::lock_guard<std::mutex> lg(m_);
            closed_ = true;
        }
        cv_.notify_all();
    }

    bool empty() {
        std::lock_guard<std::mutex> lg(m_);
        return q_.empty();
    }

private:
    std::queue<T> q_;
    std::mutex m_;
    std::condition_variable cv_;
    bool closed_ = false;
};

#endif  // CONCURRENTQUEUE_H
