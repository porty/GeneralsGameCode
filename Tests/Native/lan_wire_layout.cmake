# ctest driver: generate the LANMessage layout probe and compile it.
execute_process(COMMAND ${PYTHON} ${SCRIPT} OUTPUT_FILE ${OUT} RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "lan_wire_layout.py failed: ${result}")
endif()
execute_process(COMMAND ${CXX} -std=c++17 -fsyntax-only ${OUT} RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "LANMessage layout probe failed to compile: ${result}")
endif()
