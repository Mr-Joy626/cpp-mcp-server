#pragma once
#include "tool_registry.hpp"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/statvfs.h>
#include <unistd.h>
#include <filesystem>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

namespace mcp {

inline std::string exec_cmd(const std::string& cmd) {
    std::string out;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return "";
    char buf[256];
    while (fgets(buf, sizeof(buf), pipe)) out += buf;
    pclose(pipe);
    return out;
}

// Register a set of concrete, safe tools for demonstration and real use.
// 'allowed_root' restricts file_read to a sandbox directory (security boundary).
inline void register_builtin_tools(ToolRegistry& reg, const std::string& allowed_root) {
    // 1. echo — sanity check tool
    reg.register_tool({
        "echo",
        "Echo back the provided message, useful for connectivity testing.",
        {{"type", "object"},
         {"properties", {{"message", {{"type", "string"}, {"description", "Text to echo"}}}}},
         {"required", {"message"}}},
        [](const json& args) -> ToolResult {
            if (!args.contains("message") || !args["message"].is_string())
                return ToolResult::err("missing string arg: message");
            return ToolResult::ok(args["message"].get<std::string>());
        }
    });

    // 2. calculator — safe arithmetic via a whitelist parser (no eval)
    reg.register_tool({
        "calculator",
        "Evaluate a simple arithmetic expression (+ - * / and parentheses).",
        {{"type", "object"},
         {"properties", {{"expression", {{"type", "string"}}}}},
         {"required", {"expression"}}},
        [](const json& args) -> ToolResult {
            if (!args.contains("expression") || !args["expression"].is_string())
                return ToolResult::err("missing string arg: expression");
            std::string expr = args["expression"].get<std::string>();
            for (char c : expr) {
                if (!isdigit(static_cast<unsigned char>(c)) &&
                    c != '+' && c != '-' && c != '*' && c != '/' &&
                    c != ' ' && c != '(' && c != ')' && c != '.')
                    return ToolResult::err("expression contains disallowed character");
            }
            // Recursive-descent parser: expr -> term {(+|-) term}; term -> factor {(*|/) factor}
            size_t pos = 0;
            std::function<double()> parse_expr, parse_term, parse_factor;
            parse_factor = [&]() -> double {
                while (pos < expr.size() && expr[pos] == ' ') pos++;
                if (pos < expr.size() && expr[pos] == '(') {
                    pos++;
                    double v = parse_expr();
                    while (pos < expr.size() && expr[pos] == ' ') pos++;
                    if (pos >= expr.size() || expr[pos] != ')') throw std::runtime_error("unmatched (");
                    pos++;
                    return v;
                }
                size_t start = pos;
                while (pos < expr.size() && (isdigit(static_cast<unsigned char>(expr[pos])) || expr[pos] == '.')) pos++;
                if (start == pos) throw std::runtime_error("expected number");
                return std::stod(expr.substr(start, pos - start));
            };
            parse_term = [&]() -> double {
                double v = parse_factor();
                while (true) {
                    while (pos < expr.size() && expr[pos] == ' ') pos++;
                    if (pos >= expr.size() || (expr[pos] != '*' && expr[pos] != '/')) break;
                    char op = expr[pos++];
                    double rhs = parse_factor();
                    if (op == '/' && rhs == 0) throw std::runtime_error("division by zero");
                    v = (op == '*') ? v * rhs : v / rhs;
                }
                return v;
            };
            parse_expr = [&]() -> double {
                double v = parse_term();
                while (true) {
                    while (pos < expr.size() && expr[pos] == ' ') pos++;
                    if (pos >= expr.size() || (expr[pos] != '+' && expr[pos] != '-')) break;
                    char op = expr[pos++];
                    double rhs = parse_term();
                    v = (op == '+') ? v + rhs : v - rhs;
                }
                return v;
            };
            try {
                double val = parse_expr();
                while (pos < expr.size() && expr[pos] == ' ') pos++;
                if (pos != expr.size()) throw std::runtime_error("trailing input");
                return ToolResult::ok(std::to_string(val));
            } catch (const std::exception& e) {
                return ToolResult::err(std::string("eval error: ") + e.what());
            }
        }
    });

    // 3. system_info — host runtime info
    reg.register_tool({
        "system_info",
        "Return CPU count, memory usage and host uptime.",
        {{"type", "object"}, {"properties", json::object()}},
        [](const json&) -> ToolResult {
            double total_mb = 0;
#ifdef __APPLE__
            uint64_t memsize = 0;
            size_t len = sizeof(memsize);
            if (sysctlbyname("hw.memsize", &memsize, &len, nullptr, 0) == 0)
                total_mb = memsize / (1024.0 * 1024.0);
#else
            long pages = sysconf(_SC_PHYS_PAGES);
            long page_size = sysconf(_SC_PAGESIZE);
            total_mb = pages * page_size / (1024.0 * 1024.0);
#endif
            json out = {
                {"cpu_cores", sysconf(_SC_NPROCESSORS_ONLN)},
                {"mem_total_mb", total_mb},
                {"pid", getpid()}
            };
            return ToolResult::ok(out.dump(2));
        }
    });

    // 4. file_read — sandboxed file read with path traversal prevention
    reg.register_tool({
        "file_read",
        "Read a UTF-8 text file inside the configured sandbox directory.",
        {{"type", "object"},
         {"properties", {{"path", {{"type", "string"}, {"description", "Relative path in sandbox"}}}}},
         {"required", {"path"}}},
        [allowed_root](const json& args) -> ToolResult {
            if (!args.contains("path") || !args["path"].is_string())
                return ToolResult::err("missing string arg: path");
            std::filesystem::path root = std::filesystem::weakly_canonical(allowed_root);
            std::filesystem::path target = std::filesystem::weakly_canonical(root / args["path"].get<std::string>());
            // Security boundary: ensure resolved path stays under root
            auto rel = target.lexically_relative(root);
            if (rel.empty() || *rel.begin() == "..")
                return ToolResult::err("access denied: path escapes sandbox");
            std::ifstream ifs(target, std::ios::binary);
            if (!ifs) return ToolResult::err("file not found or unreadable");
            std::stringstream ss;
            ss << ifs.rdbuf();
            return ToolResult::ok(ss.str());
        }
    });

    // 5. json_format — pretty-print / compact a JSON string
    reg.register_tool({
        "json_format",
        "Pretty-print or compact a JSON string.",
        {{"type", "object"},
         {"properties", {{"json", {{"type", "string"}}},
                         {"indent", {{"type", "integer"}, {"description", "-1 compact, 2 pretty"}}}}},
         {"required", {"json"}}},
        [](const json& args) -> ToolResult {
            if (!args.contains("json") || !args["json"].is_string())
                return ToolResult::err("missing string arg: json");
            try {
                json parsed = json::parse(args["json"].get<std::string>());
                int indent = args.value("indent", 2);
                return ToolResult::ok(parsed.dump(indent));
            } catch (const json::parse_error& e) {
                return ToolResult::err(std::string("invalid json: ") + e.what());
            }
        }
    });
}

}  // namespace mcp
