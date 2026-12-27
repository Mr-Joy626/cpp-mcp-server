#!/usr/bin/env python3
"""Concurrent benchmark for cpp-mcp-server using stdlib only (no external deps).
Usage: python3 scripts/benchmark.py [url] [concurrency] [duration_sec]
"""
import concurrent.futures
import json
import sys
import time
import urllib.request

URL = sys.argv[1] if len(sys.argv) > 1 else "http://127.0.0.1:8080/mcp"
CONCURRENCY = int(sys.argv[2]) if len(sys.argv) > 2 else 16
DURATION = float(sys.argv[3]) if len(sys.argv) > 3 else 5.0

PAYLOAD = json.dumps({
    "jsonrpc": "2.0", "id": 1, "method": "tools/call",
    "params": {"name": "calculator", "arguments": {"expression": "(2+3)*4"}}
}).encode()

def worker(stop_at, results):
    latencies = []
    errors = 0
    while time.time() < stop_at:
        t0 = time.perf_counter()
        try:
            req = urllib.request.Request(URL, data=PAYLOAD,
                                         headers={"Content-Type": "application/json"})
            with urllib.request.urlopen(req, timeout=5) as resp:
                body = resp.read()
                if resp.status != 200:
                    errors += 1
                else:
                    json.loads(body)
        except Exception:
            errors += 1
        latencies.append((time.perf_counter() - t0) * 1000.0)
    return latencies, errors

if __name__ == "__main__":
    stop_at = time.time() + DURATION
    all_lat, all_err = [], 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=CONCURRENCY) as ex:
        futs = [ex.submit(worker, stop_at, None) for _ in range(CONCURRENCY)]
        for f in concurrent.futures.as_completed(futs):
            l, e = f.result()
            all_lat.extend(l)
            all_err += e
    all_lat.sort()
    total = len(all_lat)
    def pct(p): return all_lat[min(total - 1, int(p * (total - 1)))] if total else 0
    print(json.dumps({
        "url": URL,
        "concurrency": CONCURRENCY,
        "duration_sec": DURATION,
        "total_requests": total,
        "qps": round(total / DURATION, 1),
        "errors": all_err,
        "latency_ms": {
            "avg": round(sum(all_lat) / total, 2) if total else 0,
            "p50": round(pct(0.50), 2),
            "p95": round(pct(0.95), 2),
            "p99": round(pct(0.99), 2),
        }
    }, indent=2))
