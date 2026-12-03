cmake_minimum_required(VERSION 3.16)

project(Gateway LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}")

add_executable(gateway src/main.cpp
    src/tcp_utils.cpp)

target_include_directories(gateway PRIVATE include)