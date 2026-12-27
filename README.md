# cpp-mcp-server

A high-performance **Model Context Protocol (MCP) server implemented in C++17**, built on `cpp-httplib` and `nlohmann/json`. Supports both **Streamable HTTP** and **stdio** transports, so it can be embedded in MCP hosts (Claude Desktop, Cursor, etc.) or deployed as a concurrent HTTP service.

## Features

- **MCP protocol (JSON-RPC 2.0)**: `initialize` (capability negotiation), `ping`, `tools/list`, `tools/call`, `notifications/initialized`, standard error codes
- **Two transports**: Streamable HTTP with `Mcp-Session-Id` session management, and stdio for native MCP hosts
- **Extensible tool registry**: register a new tool with one call; protocol layer is decoupled from business logic
- **5 built-in tools**: `echo`, `calculator` (recursive-descent parser, no eval), `system_info`, `file_read` (sandbox + path-traversal defense), `json_format`
- **Concurrency & stability**: configurable thread pool, per-client **token-bucket rate limiting**, optional **API Key (Bearer)** auth, session TTL cleanup
- **Observability**: structured logging, `/health`, `/metrics` (QPS, success/errors, latency avg/P50/P95/P99, active/peak connections)
- **Tests & benchmark**: 10 unit tests (no external framework), stdlib-only concurrent benchmark script

## Architecture

```
                     ┌──────────────────────────────────────────┐
   HTTP (POST /mcp) ─▶  httplib Server + ThreadPool (N threads) │
   stdio  ──────────▶  line-based transport                     │
                     └─────────────────┬────────────────────────┘
                                       │ Auth / Session / RateLimit
                                       ▼
                     ┌──────────────────────────────────────────┐
                     │  McpServer  (JSON-RPC 2.0 dispatch)      │
                     │  initialize / ping / tools/list|call     │
                     └─────────────────┬────────────────────────┘
                                       ▼
                     ┌──────────────────────────────────────────┐
                     │  ToolRegistry  (name -> handler + schema)│
                     │  echo | calculator | system_info | ...   │
                     └─────────────────┬────────────────────────┘
                                       ▼
                            Metrics (atomic + bounded window)
```

Data flow: request -> parse & validate -> auth -> session -> rate limit -> dispatch -> tool handler -> JSON-RPC response -> metrics.

## Build & Run

Dependencies (`httplib.h`, `json.hpp`) are vendored in `third_party/` — **no package manager or network needed**.

```bash
# Make (recommended)
make server          # -> ./build_server
make test            # build + run 10 unit tests
./build_server       # HTTP on :8080

# Or CMake
cmake -B build && cmake --build build
ctest --test-dir build --output-on-failure
./build/cpp_mcp_server
```

Configuration via environment variables:

| Var | Default | Description |
|-----|---------|-------------|
| `MCP_PORT` | `8080` | HTTP listen port |
| `MCP_THREADS` | `8` | HTTP thread pool size |
| `MCP_SANDBOX` | `.` | allowed root for `file_read` |
| `MCP_API_KEY` | (empty) | enable Bearer auth when set |
| `MCP_RATE_CAP` | `100` | token bucket burst capacity |
| `MCP_RATE_REFILL` | `50` | tokens refilled per second |

## Usage

Streamable HTTP:

```bash
curl -X POST http://127.0.0.1:8080/mcp \
  -H 'Content-Type: application/json' \
  -d '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}'

curl -X POST http://127.0.0.1:8080/mcp \
  -H 'Content-Type: application/json' \
  -d '{"jsonrpc":"2.0","id":2,"method":"tools/call",
       "params":{"name":"calculator","arguments":{"expression":"(2+3)*4"}}}'
```

stdio (for MCP hosts):

```bash
./build_server --stdio
```

## Benchmark

Measured on Apple clang++ 17 (`-O2`), localhost, 16 concurrent clients, 5s duration, `tools/call calculator`, rate limit raised for throughput test:

```
python3 scripts/benchmark.py http://127.0.0.1:8080/mcp 16 5
```

| Metric | Value |
|--------|-------|
| Total requests | 3075 |
| Throughput (QPS) | ~615 |
| Errors | 0 |
| Server-side latency P99 | ~0.042 ms |
| Client-side latency P99 (incl. Python HTTP overhead) | ~48 ms |

Note: numbers are environment-dependent; re-run `make bench` on your own machine for reproducible figures.

## Add a Tool

```cpp
reg.register_tool({
    "my_tool", "description",
    {{"type","object"}, {"properties", {{"x", {{"type","integer"}}}}}, {"required", {"x"}}},
    [](const json& args) -> ToolResult {
        return ToolResult::ok(std::to_string(args["x"].get<int>() * 2));
    }
});
```

## License

MIT
