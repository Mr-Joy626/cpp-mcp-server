#pragma once
#include <chrono>
#include <ctime>
#include <iostream>
#include <mutex>
#include <string>

namespace mcp {

// Minimal thread-safe structured logger (level + timestamp + message).
class Logger {
public:
    enum class Level { Info, Warn, Error };

    static void log(Level level, const std::string& msg) {
        static std::mutex mu;
        std::lock_guard<std::mutex> lk(mu);
        auto now = std::chrono::system_clock::now();
        std::time_t t = std::chrono::system_clock::to_time_t(now);
        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        const char* lvl = level == Level::Info ? "INFO" :
                          level == Level::Warn ? "WARN" : "ERROR";
        std::clog << "[" << buf << "] [" << lvl << "] " << msg << "\n";
    }
    static void info(const std::string& m) { log(Level::Info, m); }
    static void warn(const std::string& m) { log(Level::Warn, m); }
    static void error(const std::string& m) { log(Level::Error, m); }
};

}  // namespace mcp
