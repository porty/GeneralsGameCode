# native_engine_link_check: link the whole native engine (every z_gameengine
# object with the headless device layer) through the build system, then run
# the result. Fails if the link fails or the executable is missing.
execute_process(COMMAND ${CMAKE_COMMAND} --build ${BUILD_DIR} --target native_engine_link_check
    RESULT_VARIABLE build_result)
if(NOT build_result EQUAL 0)
    message(FATAL_ERROR "native_engine_link_check: the engine did not link (${build_result})")
endif()
if(NOT EXISTS "${EXECUTABLE}")
    message(FATAL_ERROR "native_engine_link_check: ${EXECUTABLE} is missing")
endif()
# The engine must not define C library functions: a macro clash once turned
# socket_compat.h's closesocket into a recursive close() that replaced libc's.
if(NM)
    execute_process(COMMAND ${NM} --defined-only "${EXECUTABLE}" OUTPUT_VARIABLE symbols RESULT_VARIABLE nm_result)
    if(nm_result EQUAL 0)
        string(REGEX MATCHALL "[\n][0-9a-fA-F]+ [TtWw] (close|ioctl|open|read|write|socket)\n" candidates "\n${symbols}")
        # A sanitizer runtime linked statically (Clang) defines its interceptors
        # under the same names, next to __interceptor_<name>; those are not clashes.
        set(clashes)
        foreach(candidate ${candidates})
            string(REGEX REPLACE ".* [TtWw] ([a-z]+)\n?$" "\\1" name "${candidate}")
            if(NOT symbols MATCHES "[ _]__interceptor_${name}\n")
                list(APPEND clashes ${name})
            endif()
        endforeach()
        if(clashes)
            message(FATAL_ERROR "native_engine_link_check: the engine defines C library functions: ${clashes}")
        endif()
    endif()
endif()
execute_process(COMMAND "${EXECUTABLE}" RESULT_VARIABLE run_result)
if(NOT run_result EQUAL 0)
    message(FATAL_ERROR "native_engine_link_check: ${EXECUTABLE} exited with ${run_result}")
endif()
message(STATUS "native_engine_link_check: the whole engine links and runs")
