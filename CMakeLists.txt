cmake_minimum_required(VERSION 3.20)

project(edge_av_monitor VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(EDGE_BUILD_TESTS "Build host-side tests" ON)
option(EDGE_BUILD_LINUX_SERIAL "Build the Linux serial service" ON)
option(EDGE_BUILD_TOOLS "Build host-side development tools" ON)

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

add_library(edge_stm32_app STATIC
    stm32/edge_av_stm32/App/av_stm32_command_processor.c
)

target_include_directories(edge_stm32_app PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/stm32/edge_av_stm32/App
)

target_link_libraries(edge_stm32_app PUBLIC edge_protocol)
edge_enable_warnings(edge_stm32_app)

if(EDGE_BUILD_LINUX_SERIAL)
    find_package(Threads REQUIRED)

    add_library(edge_linux_serial STATIC
        linux/core/av_state_store.c
        linux/services/av_serial_service.c
    )

    if(UNIX AND (EDGE_BUILD_TOOLS OR EDGE_BUILD_TESTS))
        # openpty() 只服务模拟器和 PTY 测试，真实串口控制台不应继承这个主机依赖。
        find_library(UTIL_LIBRARY util REQUIRED)
    endif()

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

    add_library(edge_console_support STATIC
        linux/apps/av_console_commands.c
    )

    target_include_directories(edge_console_support PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/linux/apps
    )

    target_link_libraries(edge_console_support PUBLIC edge_protocol)

    edge_enable_warnings(edge_console_support)

    if(UNIX)
        add_executable(edge_serial_console
            linux/apps/serial_console.c
        )
        target_link_libraries(edge_serial_console PRIVATE
            edge_console_support
            edge_linux_serial
        )
        edge_enable_warnings(edge_serial_console)

        if(EDGE_BUILD_TOOLS)
            add_executable(edge_stm32_simulator
                tools/stm32_simulator.c
            )
            target_link_libraries(edge_stm32_simulator PRIVATE
                edge_protocol
                ${UTIL_LIBRARY}
            )
            edge_enable_warnings(edge_stm32_simulator)
        endif()
    endif()
endif()

if(EDGE_BUILD_TESTS)
    include(CTest)
    enable_testing()

    add_test(NAME cmake_no_tools_configure
        COMMAND ${CMAKE_COMMAND}
            "-DEDGE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DEDGE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/no-tools-configure"
            "-DEDGE_GENERATOR=${CMAKE_GENERATOR}"
            "-DEDGE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
            "-DEDGE_C_COMPILER=${CMAKE_C_COMPILER}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_no_tools_configure.cmake
    )

    add_test(NAME cmake_imx6ull_toolchain_validation
        COMMAND ${CMAKE_COMMAND}
            "-DEDGE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DEDGE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/invalid-imx6ull-sdk"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/test_imx6ull_toolchain_validation.cmake
    )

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

    add_executable(test_stm32_commands
        tests/stm32/test_stm32_command_processor.c
    )
    target_include_directories(test_stm32_commands PRIVATE tests)
    target_link_libraries(test_stm32_commands PRIVATE edge_stm32_app)
    edge_enable_warnings(test_stm32_commands)
    add_test(NAME stm32_commands COMMAND test_stm32_commands)

    if(EDGE_BUILD_LINUX_SERIAL)
        add_executable(test_linux_serial tests/linux/test_serial_service.c)
        target_include_directories(test_linux_serial PRIVATE tests)
        target_link_libraries(test_linux_serial PRIVATE edge_linux_serial)
        target_compile_definitions(test_linux_serial PRIVATE __USE_MINGW_ANSI_STDIO=1)
        edge_enable_warnings(test_linux_serial)
        add_test(NAME linux_serial COMMAND test_linux_serial)

        add_executable(test_console_commands
            tests/linux/test_console_commands.c
        )
        target_include_directories(test_console_commands PRIVATE tests)
        target_link_libraries(test_console_commands PRIVATE edge_console_support)
        edge_enable_warnings(test_console_commands)
        add_test(NAME console_commands COMMAND test_console_commands)

        if(UNIX)
            add_executable(test_posix_serial tests/linux/test_posix_serial.c)
            target_include_directories(test_posix_serial PRIVATE tests)
            target_link_libraries(test_posix_serial PRIVATE
                edge_linux_serial
                ${UTIL_LIBRARY}
            )
            edge_enable_warnings(test_posix_serial)
            add_test(NAME posix_serial COMMAND test_posix_serial)

            if(EDGE_BUILD_TOOLS)
                add_test(NAME serial_console_e2e
                    COMMAND sh
                        ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux/test_serial_console.sh
                        $<TARGET_FILE:edge_stm32_simulator>
                        $<TARGET_FILE:edge_serial_console>
                )
                set_tests_properties(serial_console_e2e PROPERTIES TIMEOUT 10)
            endif()
        endif()
    endif()
endif()
