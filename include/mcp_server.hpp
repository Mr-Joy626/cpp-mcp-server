#pragma once
#include "jsonrpc.hpp"
#include "logger.hpp"
#include "metrics.hpp"
#include "rate_limiter.hpp"
#include "session.hpp"
#include "tool_registry.hpp"
#include <string>

namespace mcp {

// MCP protocol handler (stateless-friendly, spec revision 2025-06-18 compatible).
// Keeps transport (HTTP/stdio) separate from protocol logic for testability.
class McpServer {
public:
    McpServer(std::string server_name, std::string version,
              ToolRegistry& tools,
              TokenBucketLimiter& limiter, Metrics& metrics)
        : name_(std::move(server_name)), version_(std::move(version)),
          tools_(tools), limiter_(limiter), metrics_(metrics) {}

    // Returns std::nullopt for JSON-RPC notifications (no response).
    std::optional<RpcResponse> handle(const std::string& body,
                                      const std::string& client_key) {
        int err_code = 0;
        std::string err_msg;
        json id = nullptr;
        auto req = parse_request(body, err_code, err_msg, id);
        if (!req) {
            metrics_.record_request(0, false);
            return RpcResponse::fail(id, err_code, err_msg);
        }
        if (req->is_notification()) {
            // Notifications (e.g. notifications/initialized) require no response
            Logger::info("notification: " + req->method);
            return std::nullopt;
        }
        // Rate limit per client
        if (!limiter_.allow(client_key)) {
            metrics_.record_request(0, false);
            return RpcResponse::fail(id, -32029, "Rate limit exceeded");
        }
        auto t0 = std::chrono::steady_clock::now();
        RpcResponse resp = dispatch(*req);
        auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                      std::chrono::steady_clock::now() - t0).count();
        metrics_.record_request(static_cast<uint64_t>(us), !resp.is_error);
        return resp;
    }

private:
    RpcResponse dispatch(const RpcRequest& req) {
        const std::string& m = req.method;
        if (m == "initialize") {
            // Capability negotiation
            return RpcResponse::ok(*req.id, {
                {"protocolVersion", "2025-06-18"},
                {"capabilities", {{"tools", {{"listChanged", false}}}}},
                {"serverInfo", {{"name", name_}, {"version", version_}}}
            });
        }
        if (m == "ping") {
            return RpcResponse::ok(*req.id, json::object());
        }
        if (m == "tools/list") {
            return RpcResponse::ok(*req.id, {{"tools", tools_.list_tools()}});
        }
        if (m == "tools/call") {
            if (!req.params.contains("name") || !req.params["name"].is_string()) {
                return RpcResponse::fail(*req.id, rpc_error::INVALID_PARAMS, "missing tool name");
            }
            std::string tool_name = req.params["name"].get<std::string>();
            json args = req.params.contains("arguments") && req.params["arguments"].is_object()
                        ? req.params["arguments"] : json::object();
            return RpcResponse::ok(*req.id, tools_.call(tool_name, args));
        }
        return RpcResponse::fail(*req.id, rpc_error::METHOD_NOT_FOUND,
                                 "Method not found: " + m);
    }

    std::string name_, version_;
    ToolRegistry& tools_;
    TokenBucketLimiter& limiter_;
    Metrics& metrics_;
};

}  // namespace mcp
