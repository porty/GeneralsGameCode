find_package(Threads REQUIRED)
add_executable(native_foundation_test foundation.cpp)
rts_export_debug_symbols(native_foundation_test) # stack test names an application frame
target_link_libraries(native_foundation_test PRIVATE
    core_profile_legacy core_debug core_config depsi_always deps_utility Threads::Threads)
add_executable(native_abi_test abi.cpp)
target_include_directories(native_abi_test PRIVATE ../../Core/Libraries/Source/WWVegas/WWLib)
target_link_libraries(native_abi_test PRIVATE deps_utility Threads::Threads)
add_test(NAME native_abi COMMAND native_abi_test)
add_executable(native_endian_test endian.cpp)
target_link_libraries(native_endian_test PRIVATE deps_utility)
add_test(NAME native_endian COMMAND native_endian_test)
add_test(NAME native_foundation COMMAND native_foundation_test)
add_test(NAME native_startup_file COMMAND native_foundation_test --dbgcmd)
set_tests_properties(native_startup_file PROPERTIES TIMEOUT 15)
set_tests_properties(native_abi native_foundation PROPERTIES TIMEOUT 15)
add_executable(native_common_test common.cpp)
target_link_libraries(native_common_test PRIVATE core_libraries core_profile_legacy core_debug core_config depsi_always deps_utility Threads::Threads)
add_test(NAME native_common COMMAND native_common_test)
set_tests_properties(native_common PROPERTIES TIMEOUT 15)
add_executable(native_wwdebug_test wwdebug.cpp)
target_link_libraries(native_wwdebug_test PRIVATE core_wwdebug core_wwcommon corei_always)
add_test(NAME native_wwdebug COMMAND native_wwdebug_test)
set_tests_properties(native_wwdebug PROPERTIES TIMEOUT 15)
add_executable(native_synchronization_test synchronization.cpp)
target_link_libraries(native_synchronization_test PRIVATE core_wwlib core_wwcommon corei_always Threads::Threads)
target_include_directories(native_synchronization_test PRIVATE ../../Core/Libraries/Source/WWVegas/WWLib)
add_test(NAME native_synchronization COMMAND native_synchronization_test)
set_tests_properties(native_synchronization PROPERTIES TIMEOUT 15)
# Production cpudetect.cpp (static-init CPU probe and the _rdtsc rate) on this architecture.
add_executable(native_cpu_detect_test cpu_detect.cpp)
target_link_libraries(native_cpu_detect_test PRIVATE core_wwlib core_wwcommon corei_always)
target_include_directories(native_cpu_detect_test PRIVATE ../../Core/Libraries/Source/WWVegas/WWLib)
add_test(NAME native_cpu_detect COMMAND native_cpu_detect_test)
set_tests_properties(native_cpu_detect PROPERTIES TIMEOUT 30)
include(thread_services.cmake)
include(engine_synchronization.cmake)
include(logging_io.cmake)
# The OS command line before and in main (CommandLine's source natively).
add_executable(native_process_arguments_test process_arguments.cpp)
target_link_libraries(native_process_arguments_test PRIVATE deps_utility)
add_test(NAME native_process_arguments COMMAND native_process_arguments_test "two words" "" -last)
set_tests_properties(native_process_arguments PROPERTIES TIMEOUT 15)
add_executable(native_debug_widths_test debug_widths.cpp)
target_link_libraries(native_debug_widths_test PRIVATE core_debug core_config depsi_always deps_utility)
add_test(NAME native_debug_widths COMMAND native_debug_widths_test)
set_tests_properties(native_debug_widths PROPERTIES TIMEOUT 15)

# Production spatial-query primitive; no device or presentation dependency.
add_library(native_simulation_spatial STATIC
    ../../Core/GameEngine/Source/Common/DiscreteCircle.cpp)
target_include_directories(native_simulation_spatial PUBLIC
    ../../Core/GameEngine/Include ../../Core/Libraries/Source/Lib/Include)
add_executable(native_simulation_spatial_test simulation_spatial.cpp)
target_link_libraries(native_simulation_spatial_test PRIVATE native_simulation_spatial)
add_test(NAME native_simulation_spatial COMMAND native_simulation_spatial_test)
target_link_libraries(native_simulation_spatial PUBLIC deps_utility)

# Excluded from ALL: diagnostic production-unit probes may expose porting blockers.
foreach(unit GameEngine GameLogic)
    if(unit STREQUAL "GameEngine")
        set(probe_source Common/GameEngine.cpp)
    else()
        set(probe_source GameLogic/System/GameLogic.cpp)
    endif()
    add_library(native_probe_${unit} OBJECT EXCLUDE_FROM_ALL
        ../../GeneralsMD/Code/GameEngine/Source/${probe_source})
    target_include_directories(native_probe_${unit} PRIVATE
        ../../GeneralsMD/Code/GameEngine/Include
        ../../Core/GameEngine/Include
        ../../Core/Libraries/Source/Lib/Include)
    target_include_directories(native_probe_${unit} PRIVATE ../../Core/Libraries/Source/WWVegas)
    target_include_directories(native_probe_${unit} PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
    target_link_libraries(native_probe_${unit} PRIVATE deps_utility gsinterface)
endforeach()

add_executable(native_key_codes_test key_codes.cpp)
target_include_directories(native_key_codes_test PRIVATE ../../Core/GameEngine/Include ../../GeneralsMD/Code/GameEngine/Include ../../Core/Libraries/Source/Lib/Include)
target_link_libraries(native_key_codes_test PRIVATE deps_utility)
add_test(NAME native_key_codes COMMAND native_key_codes_test)
add_executable(native_key_codes_generals_test key_codes.cpp)
target_include_directories(native_key_codes_generals_test PRIVATE ../../Core/GameEngine/Include ../../Generals/Code/GameEngine/Include ../../Core/Libraries/Source/Lib/Include)
target_link_libraries(native_key_codes_generals_test PRIVATE deps_utility)
add_test(NAME native_key_codes_generals COMMAND native_key_codes_generals_test)

add_executable(native_simulation_floating_point_test SimulationFloatingPointTest.cpp)
target_include_directories(native_simulation_floating_point_test PRIVATE ../../Core/GameEngine/Include)
target_link_libraries(native_simulation_floating_point_test PRIVATE Threads::Threads)
add_test(NAME native_simulation_floating_point COMMAND native_simulation_floating_point_test)

add_executable(native_timestamp_test timestamp.cpp)
target_include_directories(native_timestamp_test PRIVATE ../../Core/GameEngine/Include)
add_test(NAME native_timestamp COMMAND native_timestamp_test)

# Deliberately unresolved until the production startup closure is portable.
# Explicit object inclusion and retained method references prevent a false pass.
add_executable(native_engine_link_diagnostic EXCLUDE_FROM_ALL
    link_diagnostic.cpp
    $<TARGET_OBJECTS:native_probe_GameEngine>
    $<TARGET_OBJECTS:native_probe_GameLogic>)
target_include_directories(native_engine_link_diagnostic PRIVATE
    ../../GeneralsMD/Code/GameEngine/Include ../../Core/GameEngine/Include
    ../../Core/Libraries/Source/Lib/Include)
target_include_directories(native_engine_link_diagnostic PRIVATE ../../Core/Libraries/Source/WWVegas ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE
    core_libraries core_profile_legacy core_debug core_config deps_utility
    gsinterface Threads::Threads)
include(startup_strings.cmake)
include(worker_process.cmake)
include(startup_filesystem.cmake)
include(startup_ini.cmake)

add_executable(native_memory_size_test memory_size.cpp)
target_include_directories(native_memory_size_test PRIVATE ../../Core/GameEngine/Include)
add_test(NAME native_memory_size COMMAND native_memory_size_test)

add_executable(native_lan_wire_string_test lan_wire_string.cpp)
target_include_directories(native_lan_wire_string_test PRIVATE ../../Core/GameEngine/Include ../../Dependencies/Precompiled)
add_test(NAME native_lan_wire_string COMMAND native_lan_wire_string_test)

add_executable(native_compiler_string_compat_test CompilerStringCompatibilityTest.cpp)
target_link_libraries(native_compiler_string_compat_test PRIVATE deps_utility)
add_test(NAME native_compiler_string_compat COMMAND native_compiler_string_compat_test)

# Extract the packed production LANMessage declaration and compile it with the
# configured C++ compiler; its static_asserts pin size and field offsets.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME native_lan_wire_layout
    COMMAND ${CMAKE_COMMAND}
        -DPYTHON=${Python3_EXECUTABLE}
        -DCXX=${CMAKE_CXX_COMPILER}
        -DSCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/lan_wire_layout.py
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lan_wire_layout.cpp
        -P ${CMAKE_CURRENT_SOURCE_DIR}/lan_wire_layout.cmake
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
set_tests_properties(native_lan_wire_layout PROPERTIES TIMEOUT 60)

# Standalone allocator and LZHL suites, renamed into the '^native_' CTest set.
add_subdirectory(../Memory ${CMAKE_CURRENT_BINARY_DIR}/Memory)
add_subdirectory(../LZHL ${CMAKE_CURRENT_BINARY_DIR}/LZHL)

# Aggregate target for CI: every executable defined by the native test tree.
set(native_test_targets)
foreach(dir ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../Memory ${CMAKE_CURRENT_SOURCE_DIR}/../LZHL)
    get_property(dir_targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target ${dir_targets})
        get_target_property(target_type ${target} TYPE)
        get_target_property(target_excluded ${target} EXCLUDE_FROM_ALL)
        if(target_type STREQUAL "EXECUTABLE" AND NOT target_excluded)
            list(APPEND native_test_targets ${target})
        endif()
    endforeach()
endforeach()
add_custom_target(native_tests DEPENDS ${native_test_targets})

# The native port's progress metric: compile every Zero Hour game unit from the
# engine and WWVegas sources with its target's native flags and classify the
# failures (docs/native-compile-coverage.md). Needs CMAKE_EXPORT_COMPILE_COMMANDS
# and a configure that includes the Zero Hour game targets.
add_custom_target(native_engine_compile_coverage
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/compile_coverage.py ${CMAKE_BINARY_DIR}
        --output ${CMAKE_SOURCE_DIR}/docs/native-compile-coverage.md
        --json ${CMAKE_BINARY_DIR}/native-compile-coverage.json
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    USES_TERMINAL
    COMMENT "Measuring native compile coverage of the Zero Hour game sources")
