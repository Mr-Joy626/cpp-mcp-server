#pragma once
#include "json.hpp"
#include <optional>
#include <string>

namespace mcp {

using json = nlohmann::json;

// JSON-RPC 2.0 standard error codes (spec: https://www.jsonrpc.org/specification)
namespace rpc_error {
constexpr int PARSE_ERROR      = -32700;
constexpr int INVALID_REQUEST  = -32600;
constexpr int METHOD_NOT_FOUND = -32601;
constexpr int INVALID_PARAMS   = -32602;
constexpr int INTERNAL_ERROR   = -32603;
}  // namespace rpc_error

struct RpcRequest {
    std::optional<json> id;          // null for notifications
    std::string method;
    json params = json::object();
    bool is_notification() const { return !id.has_value(); }
};

struct RpcResponse {
    json id = nullptr;
    bool is_error = false;
    json result;
    int error_code = 0;
    std::string error_message;
    std::optional<json> error_data;

    json to_json() const {
        json out = {{"jsonrpc", "2.0"}, {"id", id}};
        if (is_error) {
            json err = {{"code", error_code}, {"message", error_message}};
            if (error_data) err["data"] = *error_data;
            out["error"] = std::move(err);
        } else {
            out["result"] = result;
        }
        return out;
    }

    static RpcResponse ok(const json& id, const json& result) {
        RpcResponse r;
        r.id = id;
        r.result = result;
        return r;
    }

    static RpcResponse fail(const json& id, int code, const std::string& msg,
                            std::optional<json> data = std::nullopt) {
        RpcResponse r;
        r.id = id;
        r.is_error = true;
        r.error_code = code;
        r.error_message = msg;
        r.error_data = std::move(data);
        return r;
    }
};

// Parse a raw JSON string into a validated JSON-RPC 2.0 request.
// Returns std::nullopt on parse/validation failure with the appropriate error code.
inline std::optional<RpcRequest> parse_request(const std::string& body,
                                               int& out_error_code,
                                               std::string& out_error_message,
                                               json& out_id) {
    out_id = nullptr;
    json doc;
    try {
        doc = json::parse(body);
    } catch (const json::parse_error& e) {
        out_error_code = rpc_error::PARSE_ERROR;
        out_error_message = std::string("Parse error: ") + e.what();
        return std::nullopt;
    }
    if (!doc.is_object() || doc.value("jsonrpc", "") != "2.0" ||
        !doc.contains("method") || !doc["method"].is_string()) {
        out_error_code = rpc_error::INVALID_REQUEST;
        out_error_message = "Invalid Request: expected jsonrpc=2.0 and string method";
        if (doc.is_object() && doc.contains("id")) out_id = doc["id"];
        return std::nullopt;
    }
    RpcRequest req;
    req.id = doc.contains("id") ? std::optional<json>(doc["id"]) : std::nullopt;
    req.method = doc["method"].get<std::string>();
    if (doc.contains("params") && doc["params"].is_object()) {
        req.params = doc["params"];
    } else if (doc.contains("params") && !doc["params"].is_null()) {
        out_error_code = rpc_error::INVALID_PARAMS;
        out_error_message = "Invalid params: expected object";
        out_id = req.id.value_or(json(nullptr));
        return std::nullopt;
    }
    return req;
}

}  // namespace mcp
