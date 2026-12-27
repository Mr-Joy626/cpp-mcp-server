#pragma once
#include "json.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <deque>
#include <algorithm>

namespace mcp {

// Lock-free counters + a bounded latency sample window for /metrics.
// Design goal: negligible overhead on the hot path (atomic increments only),
// with P50/P95/P99 computed on demand from a bounded ring-like sample deque.
class Metrics {
public:
    using Clock = std::chrono::steady_clock;

    void record_request(uint64_t latency_us, bool ok) {
        total_requests_.fetch_add(1, std::memory_order_relaxed);
        if (ok) success_.fetch_add(1, std::memory_order_relaxed);
        else errors_.fetch_add(1, std::memory_order_relaxed);
        double ms = latency_us / 1000.0;
        std::lock_guard<std::mutex> lk(mu_);
        if (latencies_.size() >= kMaxSamples) latencies_.pop_front();
        latencies_.push_back(ms);
    }

    void record_active_connection(int delta) {
        int cur = active_connections_.fetch_add(delta, std::memory_order_relaxed) + delta;
        int peak = peak_connections_.load(std::memory_order_relaxed);
        while (cur > peak && !peak_connections_.compare_exchange_weak(peak, cur)) {}
    }

    nlohmann::json snapshot() const {
        uint64_t total = total_requests_.load(std::memory_order_relaxed);
        uint64_t ok = success_.load(std::memory_order_relaxed);
        uint64_t err = errors_.load(std::memory_order_relaxed);
        std::vector<double> samples;
        {
            std::lock_guard<std::mutex> lk(mu_);
            samples.assign(latencies_.begin(), latencies_.end());
        }
        double p50 = 0, p95 = 0, p99 = 0, avg = 0;
        if (!samples.empty()) {
            std::sort(samples.begin(), samples.end());
            auto q = [&](double p) {
                size_t idx = std::min(samples.size() - 1,
                                      static_cast<size_t>(p * (samples.size() - 1)));
                return samples[idx];
            };
            p50 = q(0.50); p95 = q(0.95); p99 = q(0.99);
            double sum = 0; for (double v : samples) sum += v;
            avg = sum / samples.size();
        }
        return {
            {"total_requests", total},
            {"success", ok},
            {"errors", err},
            {"error_rate", total ? static_cast<double>(err) / total : 0.0},
            {"latency_ms", {{"avg", avg}, {"p50", p50}, {"p95", p95}, {"p99", p99}}},
            {"active_connections", active_connections_.load(std::memory_order_relaxed)},
            {"peak_connections", peak_connections_.load(std::memory_order_relaxed)},
            {"sample_window", samples.size()}
        };
    }

private:
    static constexpr size_t kMaxSamples = 10000;
    std::atomic<uint64_t> total_requests_{0};
    std::atomic<uint64_t> success_{0};
    std::atomic<uint64_t> errors_{0};
    std::atomic<int> active_connections_{0};
    std::atomic<int> peak_connections_{0};
    mutable std::mutex mu_;
    std::deque<double> latencies_;
};

}  // namespace mcp
