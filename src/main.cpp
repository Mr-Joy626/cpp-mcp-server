// cpp-mcp-server: a C++17 implementation of a Model Context Protocol (MCP) server
// Supports two transports:
//   - Streamable HTTP (default): POST /mcp, GET /health, GET /metrics
//   - stdio: --stdio flag, for direct integration with MCP hosts (Claude Desktop, Cursor...)
#include "httplib.h"
#include "mcp_server.hpp"
#include "tools.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

using namespace mcp;

static std::string getenv_or(const char* key, const std::string& def) {
    const char* v = std::getenv(key);
    return v ? std::string(v) : def;
}

int main(int argc, char** argv) {
    bool stdio_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--stdio") stdio_mode = true;
    }

    std::string api_key = getenv_or("MCP_API_KEY", "");
    int port = std::stoi(getenv_or("MCP_PORT", "8080"));
    std::string sandbox = getenv_or("MCP_SANDBOX", ".");
    int threads = std::stoi(getenv_or("MCP_THREADS", "8"));
    double rate_cap = std::stod(getenv_or("MCP_RATE_CAP", "100"));
    double rate_refill = std::stod(getenv_or("MCP_RATE_REFILL", "50"));

    ToolRegistry tools;
    register_builtin_tools(tools, sandbox);
    SessionManager sessions(1800);
    TokenBucketLimiter limiter(rate_cap, rate_refill);
    Metrics metrics;
    McpServer server("cpp-mcp-server", "1.0.0", tools, limiter, metrics);

    // ---------- stdio transport ----------
    if (stdio_mode) {
        Logger::info("starting stdio transport");
        std::string line;
        while (std::getline(std::cin, line)) {
            if (line.empty()) continue;
            auto resp = server.handle(line, "stdio");
            if (resp) std::cout << resp->to_json().dump() << "\n" << std::flush;
        }
        return 0;
    }

    // ---------- Streamable HTTP transport ----------
    httplib::Server svr;
    svr.new_task_queue = [threads] {
        return new httplib::ThreadPool(threads);
    };
    svr.set_read_timeout(30, 0);
    svr.set_write_timeout(30, 0);
    svr.set_payload_max_length(4 * 1024 * 1024);  // 4 MB

    // Optional API Key auth (Bearer token) — enabled only when MCP_API_KEY is set
    auto authorize = [&](const httplib::Request& req) -> bool {
        if (api_key.empty()) return true;
        std::string auth = req.get_header_value("Authorization");
        return auth == "Bearer " + api_key;
    };

    svr.Post("/mcp", [&](const httplib::Request& req, httplib::Response& res) {
        metrics.record_active_connection(1);
        if (!authorize(req)) {
            res.status = 401;
            res.set_content(R"({"error":"unauthorized"})", "application/json");
            metrics.record_active_connection(-1);
            return;
        }
        // Session management: reuse Mcp-Session-Id or allocate a new one
        std::string sid = req.get_header_value("Mcp-Session-Id");
        if (sid.empty() || !sessions.touch(sid)) {
            sid = sessions.create();
        }
        res.set_header("Mcp-Session-Id", sid);
        std::string client_key = api_key.empty() ? req.remote_addr : api_key;
        auto resp = server.handle(req.body, client_key);
        if (resp) {
            res.status = 200;
            res.set_content(resp->to_json().dump(), "application/json");
        } else {
            res.status = 202;  // notification accepted, no body
        }
        metrics.record_active_connection(-1);
    });

    svr.Get("/health", [&](const httplib::Request&, httplib::Response& res) {
        res.set_content(R"({"status":"ok","service":"cpp-mcp-server"})", "application/json");
    });

    svr.Get("/metrics", [&](const httplib::Request&, httplib::Response& res) {
        res.set_content(metrics.snapshot().dump(2), "application/json");
    });

    Logger::info("listening on 0.0.0.0:" + std::to_string(port) +
                 " (threads=" + std::to_string(threads) + ", tools=" +
                 std::to_string(tools.list_tools().size()) + ")");
    svr.listen("0.0.0.0", port);
    return 0;
}
