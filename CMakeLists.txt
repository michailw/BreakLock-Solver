cmake_minimum_required(VERSION 4.2)
project(BreakLock)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(breaklock_client main.cpp)
target_compile_definitions(breaklock_client PRIVATE ASIO_STANDALONE)

find_path(ASIO_INCLUDE_DIR asio.hpp
        PATHS
        /opt/homebrew/include
        /usr/local/include
)

if (NOT ASIO_INCLUDE_DIR)
    message(FATAL_ERROR "asio.hpp not found. Install standalone Asio and ensure include path is visible.")
endif()

target_include_directories(breaklock_client PRIVATE ${ASIO_INCLUDE_DIR})

add_custom_command(
        TARGET breaklock_client
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:breaklock_client>
        ${CMAKE_SOURCE_DIR}/breaklock_client
)
