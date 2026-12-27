// Lightweight unit tests (no external test framework required).
// Build: clang++ -std=c++17 -Iinclude -Ithird_party tests/test_mcp.cpp -o test_mcp
#include "mcp_server.hpp"
#include "tools.hpp"
#include <cassert>
#include <iostream>

using namespace mcp;

int main() {
    ToolRegistry tools;
    register_builtin_tools(tools, ".");
    SessionManager sessions(60);
    TokenBucketLimiter limiter(1000, 1000);
    Metrics metrics;
    McpServer server("test", "1.0", tools, limiter, metrics);

    // 1. JSON-RPC parse error
    {
        auto r = server.handle("{bad json", "t");
        assert(r && r->is_error && r->error_code == rpc_error::PARSE_ERROR);
    }
    // 2. initialize
    {
        auto r = server.handle(R"({"jsonrpc":"2.0","id":1,"method":"initialize"})", "t");
        assert(r && !r->is_error);
        assert(r->result["protocolVersion"] == "2025-06-18");
    }
    // 3. method not found
    {
        auto r = server.handle(R"({"jsonrpc":"2.0","id":2,"method":"no/such"})", "t");
        assert(r && r->error_code == rpc_error::METHOD_NOT_FOUND);
    }
    // 4. tools/list returns 5 tools
    {
        auto r = server.handle(R"({"jsonrpc":"2.0","id":3,"method":"tools/list"})", "t");
        assert(r && r->result["tools"].size() == 5);
    }
    // 5. calculator
    {
        auto r = server.handle(R"({"jsonrpc":"2.0","id":4,"method":"tools/call",
            "params":{"name":"calculator","arguments":{"expression":"(2+3)*4"}}})", "t");
        assert(r && !r->is_error);
        assert(r->result["isError"] == false);
        assert(std::stod(r->result["content"][0]["text"].get<std::string>()) == 20.0);
    }
    // 6. calculator rejects injection
    {
        auto r = server.handle(R"json({"jsonrpc":"2.0","id":5,"method":"tools/call",
            "params":{"name":"calculator","arguments":{"expression":"1;system('rm')"}}})json", "t");
        assert(r && r->result["isError"] == true);
    }
    // 7. file_read path traversal blocked
    {
        auto r = server.handle(R"({"jsonrpc":"2.0","id":6,"method":"tools/call",
            "params":{"name":"file_read","arguments":{"path":"../../etc/passwd"}}})", "t");
        assert(r && r->result["isError"] == true);
    }
    // 8. notification produces no response
    {
        auto r = server.handle(R"({"jsonrpc":"2.0","method":"notifications/initialized"})", "t");
        assert(!r.has_value());
    }
    // 9. rate limiter blocks after burst
    {
        TokenBucketLimiter lim(2, 0.0001);
        assert(lim.allow("k") && lim.allow("k") && !lim.allow("k"));
    }
    // 10. session expiry
    {
        SessionManager sm(0);
        std::string id = sm.create();
        assert(!sm.touch(id));  // ttl=0 expires immediately
    }

    std::cout << "All 10 unit tests passed.\n";
    return 0;
}
