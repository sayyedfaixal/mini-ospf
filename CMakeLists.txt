cmake_minimum_required(VERSION 3.14)
project(ospfd CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Warnings. Linux/GCC/Clang only; this daemon targets POSIX sockets.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    add_compile_options(-Wall -Wextra -Werror -pedantic)
endif()

option(ENABLE_ASAN "Enable AddressSanitizer for debug builds" OFF)
if(ENABLE_ASAN)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address)
    else()
        message(WARNING "AddressSanitizer is only supported with GCC/Clang")
    endif()
endif()

add_executable(ospfd
    src/main.cpp
    src/config.cpp
    src/net.cpp
    src/packet.cpp
    src/neighbor.cpp
    src/lsdb.cpp
    src/flooding.cpp
    src/spf.cpp
    src/routing.cpp
    src/timer.cpp
    src/logger.cpp
    src/cli.cpp
)

target_include_directories(ospfd PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(WIN32)
    target_link_libraries(ospfd PRIVATE ws2_32)
endif()

# Optional: unit tests with GoogleTest.
option(BUILD_TESTS "Build unit tests with GoogleTest" OFF)
if(BUILD_TESTS)
    find_package(GTest REQUIRED)
    enable_testing()
    add_executable(ospfd_tests
        tests/test_packet.cpp
    )
    target_include_directories(ospfd_tests PRIVATE include)
    target_link_libraries(ospfd_tests GTest::GTest ospfd_common)
endif()
