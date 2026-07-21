cmake_minimum_required(VERSION 3.20)

project(edge_av_monitor VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(EDGE_BUILD_TESTS "Build host-side tests" ON)

include(cmake/Warnings.cmake)

add_library(edge_protocol STATIC
    shared/protocol/av_crc16.c
)

target_include_directories(edge_protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/shared/protocol
)

edge_enable_warnings(edge_protocol)

if(EDGE_BUILD_TESTS)
    include(CTest)
    enable_testing()

    add_executable(test_crc16 tests/protocol/test_crc16.c)
    target_include_directories(test_crc16 PRIVATE tests)
    target_link_libraries(test_crc16 PRIVATE edge_protocol)
    edge_enable_warnings(test_crc16)
    add_test(NAME crc16 COMMAND test_crc16)
endif()
