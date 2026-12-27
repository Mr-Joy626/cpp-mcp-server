cmake_minimum_required(VERSION 3.16)
project(cpp_mcp_server LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)

add_library(mcp_core INTERFACE)
target_include_directories(mcp_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
target_link_libraries(mcp_core INTERFACE Threads::Threads)

add_executable(cpp_mcp_server src/main.cpp)
target_link_libraries(cpp_mcp_server PRIVATE mcp_core)

enable_testing()
add_executable(test_mcp tests/test_mcp.cpp)
target_link_libraries(test_mcp PRIVATE mcp_core)
add_test(NAME unit_tests COMMAND test_mcp)
