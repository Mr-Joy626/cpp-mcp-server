#pragma once
#include <chrono>
#include <mutex>
#include <string>
#include <unordered_map>

namespace mcp {

// Lightweight session store with TTL expiration and lazy cleanup.
// Each MCP client gets an isolated session id (Mcp-Session-Id header).
class SessionManager {
public:
    using Clock = std::chrono::steady_clock;

    explicit SessionManager(int ttl_seconds = 1800) : ttl_(ttl_seconds) {}

    std::string create() {
        std::lock_guard<std::mutex> lk(mu_);
        cleanup_locked();
        std::string id = next_id();
        sessions_[id] = Clock::now();
        return id;
    }

    bool touch(const std::string& id) {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = sessions_.find(id);
        if (it == sessions_.end()) return false;
        if (std::chrono::duration<double>(Clock::now() - it->second).count() > ttl_) {
            sessions_.erase(it);
            return false;
        }
        it->second = Clock::now();
        return true;
    }

    size_t size() {
        std::lock_guard<std::mutex> lk(mu_);
        cleanup_locked();
        return sessions_.size();
    }

private:
    std::string next_id() {
        static uint64_t counter = 0;
        return "mcp-sess-" + std::to_string(++counter) + "-" +
               std::to_string(Clock::now().time_since_epoch().count());
    }
    void cleanup_locked() {
        auto now = Clock::now();
        for (auto it = sessions_.begin(); it != sessions_.end();) {
            if (std::chrono::duration<double>(now - it->second).count() > ttl_) {
                it = sessions_.erase(it);
            } else {
                ++it;
            }
        }
    }
    double ttl_;
    std::mutex mu_;
    std::unordered_map<std::string, Clock::time_point> sessions_;
};

}  // namespace mcp
