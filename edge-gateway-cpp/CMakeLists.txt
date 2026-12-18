cmake_minimum_required(VERSION 3.16)
project(edge_gateway_cpp VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_executable(edge_gateway
    src/main.cpp
    src/aggregator.cpp
    src/http_client.cpp
    src/tcp_server.cpp
)

target_include_directories(edge_gateway PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_options(edge_gateway PRIVATE
    -Wall
    -Wextra
    -Werror
    -O2
)

target_link_libraries(edge_gateway PRIVATE
    Threads::Threads
)
