function(find_library variable)
    if(variable STREQUAL "UTIL_LIBRARY")
        message(FATAL_ERROR
            "tools-disabled build unexpectedly searched for libutil")
    endif()

    # 只拦截本项目的 UTIL_LIBRARY；其他 CMake 模块仍需使用原生命令查找系统库。
    _find_library(${ARGV})
endfunction()
