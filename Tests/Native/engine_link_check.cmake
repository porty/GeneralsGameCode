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
execute_process(COMMAND "${EXECUTABLE}" RESULT_VARIABLE run_result)
if(NOT run_result EQUAL 0)
    message(FATAL_ERROR "native_engine_link_check: ${EXECUTABLE} exited with ${run_result}")
endif()
message(STATUS "native_engine_link_check: the whole engine links and runs")
