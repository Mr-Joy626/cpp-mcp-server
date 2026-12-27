#pragma once
#include <chrono>
#include <mutex>
#include <string>
#include <unordered_map>

namespace mcp {

// Token bucket rate limiter keyed by client identity (API key or IP).
// capacity  = burst size; refill_rate = tokens added per second.
class TokenBucketLimiter {
public:
    using Clock = std::chrono::steady_clock;

    TokenBucketLimiter(double capacity, double refill_per_sec)
        : capacity_(capacity), refill_(refill_per_sec) {}

    bool allow(const std::string& key) {
        auto now = Clock::now();
        std::lock_guard<std::mutex> lk(mu_);
        auto it = buckets_.find(key);
        if (it == buckets_.end()) {
            // New client starts with a full bucket (allows initial burst up to capacity)
            Bucket b;
            b.tokens = capacity_;
            it = buckets_.emplace(key, std::move(b)).first;
        }
        auto& b = it->second;
        double elapsed = std::chrono::duration<double>(now - b.last).count();
        b.tokens = std::min(capacity_, b.tokens + elapsed * refill_);
        b.last = now;
        if (b.tokens >= 1.0) {
            b.tokens -= 1.0;
            return true;
        }
        return false;
    }

private:
    struct Bucket {
        double tokens;
        Clock::time_point last = Clock::now();
        Bucket() : tokens(0) {}
    };
    double capacity_;
    double refill_;
    std::mutex mu_;
    std::unordered_map<std::string, Bucket> buckets_;
};

}  // namespace mcp
