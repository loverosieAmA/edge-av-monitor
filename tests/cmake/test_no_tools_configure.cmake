if(NOT DEFINED EDGE_SOURCE_DIR OR NOT DEFINED EDGE_BINARY_DIR)
    message(FATAL_ERROR "EDGE_SOURCE_DIR and EDGE_BINARY_DIR are required")
endif()

# 该目录固定在当前测试构建树内，清理不会触碰源码或用户的其他构建目录。
file(REMOVE_RECURSE "${EDGE_BINARY_DIR}")

set(configure_command
    "${CMAKE_COMMAND}"
    -S "${EDGE_SOURCE_DIR}"
    -B "${EDGE_BINARY_DIR}"
    -DEDGE_BUILD_TESTS=OFF
    -DEDGE_BUILD_TOOLS=OFF
    -DEDGE_BUILD_LINUX_SERIAL=ON
    -DUNIX=TRUE
    "-DCMAKE_PROJECT_INCLUDE_BEFORE=${EDGE_SOURCE_DIR}/tests/cmake/reject_libutil.cmake"
)

if(DEFINED EDGE_GENERATOR AND NOT EDGE_GENERATOR STREQUAL "")
    list(APPEND configure_command -G "${EDGE_GENERATOR}")
endif()
if(DEFINED EDGE_MAKE_PROGRAM AND NOT EDGE_MAKE_PROGRAM STREQUAL "")
    list(APPEND configure_command
        "-DCMAKE_MAKE_PROGRAM=${EDGE_MAKE_PROGRAM}")
endif()
if(DEFINED EDGE_C_COMPILER AND NOT EDGE_C_COMPILER STREQUAL "")
    list(APPEND configure_command "-DCMAKE_C_COMPILER=${EDGE_C_COMPILER}")
endif()

execute_process(
    COMMAND ${configure_command}
    RESULT_VARIABLE configure_result
    OUTPUT_VARIABLE configure_stdout
    ERROR_VARIABLE configure_stderr
)

if(NOT configure_result EQUAL 0)
    message(FATAL_ERROR
        "tools-disabled configure failed:\n${configure_stdout}\n${configure_stderr}")
endif()
