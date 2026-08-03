cmake_minimum_required(VERSION 3.16)

project(reverse_proxy VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(
    reverse_proxy_core
    STATIC
        src/HttpParser.cpp
        src/BackendClient.cpp
        src/ProxyServer.cpp
        src/SocketUtils.cpp
        src/ThreadPool.cpp
)
target_include_directories(
    reverse_proxy_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(reverse_proxy_core PUBLIC Threads::Threads)

add_executable(reverse_proxy src/main.cpp)
target_link_libraries(reverse_proxy PRIVATE reverse_proxy_core)
