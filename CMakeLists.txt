cmake_minimum_required(VERSION 3.20)

project(edge_av_monitor VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(EDGE_BUILD_TESTS "Build host-side tests" ON)
option(EDGE_BUILD_LINUX_SERIAL "Build the Linux serial service" ON)

include(cmake/Warnings.cmake)

add_library(edge_protocol STATIC
    shared/protocol/av_crc16.c
)

target_sources(edge_protocol PRIVATE
    shared/protocol/av_protocol.c
    shared/protocol/av_messages.c
)

target_include_directories(edge_protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/shared/protocol
)

edge_enable_warnings(edge_protocol)

if(EDGE_BUILD_LINUX_SERIAL)
    find_package(Threads REQUIRED)

    add_library(edge_linux_serial STATIC
        linux/core/av_state_store.c
        linux/services/av_serial_service.c
    )

    if(UNIX)
        target_sources(edge_linux_serial PRIVATE
            linux/platform/av_posix_serial.c
        )
    endif()

    target_include_directories(edge_linux_serial PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/linux/core
        ${CMAKE_CURRENT_SOURCE_DIR}/linux/platform
        ${CMAKE_CURRENT_SOURCE_DIR}/linux/services
    )

    target_link_libraries(edge_linux_serial PUBLIC
        edge_protocol
        Threads::Threads
    )

    edge_enable_warnings(edge_linux_serial)
endif()

if(EDGE_BUILD_TESTS)
    include(CTest)
    enable_testing()

    add_executable(test_crc16 tests/protocol/test_crc16.c)
    target_include_directories(test_crc16 PRIVATE tests)
    target_link_libraries(test_crc16 PRIVATE edge_protocol)
    edge_enable_warnings(test_crc16)
    add_test(NAME crc16 COMMAND test_crc16)

    add_executable(test_protocol tests/protocol/test_protocol.c)
    target_include_directories(test_protocol PRIVATE tests)
    target_link_libraries(test_protocol PRIVATE edge_protocol)
    target_compile_definitions(test_protocol PRIVATE __USE_MINGW_ANSI_STDIO=1)
    edge_enable_warnings(test_protocol)
    add_test(NAME protocol COMMAND test_protocol)

    add_executable(test_messages tests/protocol/test_messages.c)
    target_include_directories(test_messages PRIVATE tests)
    target_link_libraries(test_messages PRIVATE edge_protocol)
    target_compile_definitions(test_messages PRIVATE __USE_MINGW_ANSI_STDIO=1)
    edge_enable_warnings(test_messages)
    add_test(NAME messages COMMAND test_messages)

    if(EDGE_BUILD_LINUX_SERIAL)
        add_executable(test_linux_serial tests/linux/test_serial_service.c)
        target_include_directories(test_linux_serial PRIVATE tests)
        target_link_libraries(test_linux_serial PRIVATE edge_linux_serial)
        target_compile_definitions(test_linux_serial PRIVATE __USE_MINGW_ANSI_STDIO=1)
        edge_enable_warnings(test_linux_serial)
        add_test(NAME linux_serial COMMAND test_linux_serial)

        if(UNIX)
            find_library(UTIL_LIBRARY util REQUIRED)
            add_executable(test_posix_serial tests/linux/test_posix_serial.c)
            target_include_directories(test_posix_serial PRIVATE tests)
            target_link_libraries(test_posix_serial PRIVATE
                edge_linux_serial
                ${UTIL_LIBRARY}
            )
            edge_enable_warnings(test_posix_serial)
            add_test(NAME posix_serial COMMAND test_posix_serial)
        endif()
    endif()
endif()
