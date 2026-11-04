find_package(Threads REQUIRED)
add_executable(native_foundation_test foundation.cpp)
target_link_libraries(native_foundation_test PRIVATE
    core_profile_legacy core_debug core_config depsi_always deps_utility Threads::Threads)
add_executable(native_abi_test abi.cpp)
target_include_directories(native_abi_test PRIVATE ../../Core/Libraries/Source/WWVegas/WWLib)
target_link_libraries(native_abi_test PRIVATE deps_utility Threads::Threads)
add_test(NAME native_abi COMMAND native_abi_test)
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
include(thread_services.cmake)
include(engine_synchronization.cmake)
include(logging_io.cmake)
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
