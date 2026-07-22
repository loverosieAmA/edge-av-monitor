if(NOT DEFINED EDGE_SOURCE_DIR OR NOT DEFINED EDGE_BINARY_DIR)
    message(FATAL_ERROR "EDGE_SOURCE_DIR and EDGE_BINARY_DIR are required")
endif()

# 缺失 SDK 使用测试构建树中的固定路径，避免误读开发机上可能存在的真实 SDK。
file(REMOVE_RECURSE "${EDGE_BINARY_DIR}")
set(missing_sdk "${EDGE_BINARY_DIR}/missing-sdk")

execute_process(
    COMMAND "${CMAKE_COMMAND}"
        -S "${EDGE_SOURCE_DIR}"
        -B "${EDGE_BINARY_DIR}"
        "-DCMAKE_TOOLCHAIN_FILE=${EDGE_SOURCE_DIR}/cmake/toolchain-imx6ull.cmake"
        "-DIMX6ULL_SDK_ROOT=${missing_sdk}"
        -DEDGE_BUILD_TESTS=OFF
        -DEDGE_BUILD_TOOLS=OFF
        -DEDGE_BUILD_LINUX_SERIAL=ON
    RESULT_VARIABLE configure_result
    OUTPUT_VARIABLE configure_stdout
    ERROR_VARIABLE configure_stderr
)

set(configure_output "${configure_stdout}\n${configure_stderr}")
if(configure_result EQUAL 0)
    message(FATAL_ERROR "invalid SDK root unexpectedly configured successfully")
endif()
if(NOT configure_output MATCHES "i.MX6ULL C compiler not found")
    message(FATAL_ERROR
        "configure did not report the missing compiler:\n${configure_output}")
endif()
