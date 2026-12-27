#pragma once
#include "json.hpp"
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace mcp {

using json = nlohmann::json;

struct ToolResult {
    bool is_error = false;
    std::string text;
    static ToolResult ok(const std::string& t) { return {false, t}; }
    static ToolResult err(const std::string& t) { return {true, t}; }
};

struct Tool {
    std::string name;
    std::string description;
    json input_schema;                                    // JSON Schema for arguments
    std::function<ToolResult(const json& args)> handler;  // business logic
};

// Registry + dispatcher: decouples tool registration from MCP method handling.
// Adding a new tool is a single register() call — no changes to the protocol layer.
class ToolRegistry {
public:
    void register_tool(Tool tool) { tools_[tool.name] = std::move(tool); }

    // MCP tools/list
    json list_tools() const {
        json arr = json::array();
        for (const auto& [name, t] : tools_) {
            arr.push_back({
                {"name", t.name},
                {"description", t.description},
                {"inputSchema", t.input_schema}
            });
        }
        return arr;
    }

    bool has(const std::string& name) const { return tools_.count(name) > 0; }

    // MCP tools/call -> returns the "result" object of the JSON-RPC response
    json call(const std::string& name, const json& args) const {
        auto it = tools_.find(name);
        if (it == tools_.end()) {
            return {
                {"isError", true},
                {"content", {{{"type", "text"}, {"text", "Unknown tool: " + name}}}}
            };
        }
        ToolResult r = it->second.handler(args);
        return {
            {"isError", r.is_error},
            {"content", {{{"type", "text"}, {"text", r.text}}}}
        };
    }

private:
    std::map<std::string, Tool> tools_;
};

}  // namespace mcp
