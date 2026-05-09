cmake_minimum_required(VERSION 4.2)
project(BreakLock)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(BreakLock main.cpp)
target_compile_definitions(BreakLock PRIVATE ASIO_STANDALONE)

find_path(ASIO_INCLUDE_DIR asio.hpp
        PATHS
        /opt/homebrew/include
        /usr/local/include
)

if (NOT ASIO_INCLUDE_DIR)
    message(FATAL_ERROR "asio.hpp not found. Install standalone Asio and ensure include path is visible.")
endif()

target_include_directories(BreakLock PRIVATE ${ASIO_INCLUDE_DIR})
