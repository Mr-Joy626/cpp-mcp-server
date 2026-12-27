CXX ?= clang++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread -Iinclude -Ithird_party

.PHONY: all server test bench clean

all: server test

server: src/main.cpp
	$(CXX) $(CXXFLAGS) src/main.cpp -o build_server

test: tests/test_mcp.cpp
	$(CXX) $(CXXFLAGS) tests/test_mcp.cpp -o test_mcp
	./test_mcp

bench: server
	./build_server & SRV=$$!; sleep 1; \
	python3 scripts/benchmark.py http://127.0.0.1:8080/mcp 16 5; \
	kill $$SRV 2>/dev/null

clean:
	rm -f build_server test_mcp
