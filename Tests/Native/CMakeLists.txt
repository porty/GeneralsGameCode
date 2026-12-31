find_package(Threads REQUIRED)
if(APPLE AND NOT CMAKE_CXX_STANDARD)
    # The tests that set no standard use the compiler's: C++17 with GCC and
    # Clang, but C++14 with Apple Clang, without std::filesystem (batch 53).
    set(CMAKE_CXX_STANDARD 20)
endif()
# RTS_NATIVE_TEST_TIMEOUT_SCALE (batch 45): for a tree whose executables run
# under an emulator (an arm64 build tested through qemu-user on x86-64, where
# the W3D client's matches over llvmpipe take ten times as long). Every
# TIMEOUT of this directory is multiplied by it (at the end of this file), and
# the W3D tests' own guards of real time by RTS_W3D_TEST_TIME_SCALE, which
# w3d_display.cmake sets to it (Headless/w3d_frame.h, testTimeScale). 1: nothing
# changes.
set(RTS_NATIVE_TEST_TIMEOUT_SCALE "1" CACHE STRING "Native tests: factor applied to every TIMEOUT and the W3D tests' time guards (an emulated target)")
if(NOT RTS_NATIVE_TEST_TIMEOUT_SCALE MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "RTS_NATIVE_TEST_TIMEOUT_SCALE must be a positive integer (got '${RTS_NATIVE_TEST_TIMEOUT_SCALE}')")
endif()
# The target's processor by one name for the tests (batch 45b): macOS's
# CMAKE_SYSTEM_PROCESSOR says arm64 where Linux says aarch64 (and amd64 /
# AMD64 are x86_64). Single-architecture builds only: a universal macOS
# build's slices share the tests' configuration.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" rts_test_processor)
if(rts_test_processor MATCHES "^(arm64|aarch64)$")
    set(rts_test_processor aarch64)
elseif(rts_test_processor MATCHES "^(amd64|x86_64|x64)$")
    set(rts_test_processor x86_64)
endif()
add_executable(native_foundation_test foundation.cpp)
rts_export_debug_symbols(native_foundation_test) # stack test names an application frame
target_link_libraries(native_foundation_test PRIVATE
    core_debug core_config depsi_always deps_utility Threads::Threads)
add_executable(native_abi_test abi.cpp)
target_include_directories(native_abi_test PRIVATE ../../Core/Libraries/Source/WWVegas/WWLib)
target_link_libraries(native_abi_test PRIVATE deps_utility Threads::Threads)
add_test(NAME native_abi COMMAND native_abi_test)
add_executable(native_endian_test endian.cpp)
target_link_libraries(native_endian_test PRIVATE deps_utility)
add_test(NAME native_endian COMMAND native_endian_test)
# The native W3D client's cursor files (Core/GameEngineDevice/Source/
# W3DNativeDevice/AniCursor.cpp, batch 38): synthetic .ANI / .CUR files
# decoded exactly, malformed ones and every truncation refused; and every
# cursor of both retail games against an independent decoder's digest
# (label retail, 77 without the installs).
add_executable(native_ani_cursor_test ani_cursor.cpp ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/AniCursor.cpp)
target_include_directories(native_ani_cursor_test PRIVATE ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Include)
add_test(NAME native_ani_cursor COMMAND native_ani_cursor_test)
set_tests_properties(native_ani_cursor PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL")
add_test(NAME native_retail_ani_cursors COMMAND native_ani_cursor_test --retail)
set_tests_properties(native_retail_ani_cursors PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "FAIL")
# The native client's launcher (tools/native_client.sh; batch 38b) with a
# stand-in client: the sandbox (writes outside the scratch directory fail,
# EROFS), the scratch directory's checks (inside the install, links out of
# it), output paths from the environment refused, the no-sandbox rules, paths
# with spaces. Its bwrap cases are skipped without a working bwrap.
add_test(NAME native_client_launcher
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/native_client_launcher_test.sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/native_client.sh
  ${CMAKE_CURRENT_BINARY_DIR}/native_client_launcher)
set_tests_properties(native_client_launcher PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "launcher_test: FAIL")
# The CRC oracle (tools/crc_oracle.c; docs/headless-milestone.md, batch 25) on a
# synthetic stream; native_retail_zh_crc_words runs it on a retail replay.
add_executable(native_crc_oracle tools/crc_oracle.c)
# Its modes (Tests/Native/crc_oracle_test.sh) on the stream the self-test
# leaves in the build tree, LeakSanitizer on in the sanitizer trees.
# (macOS' AddressSanitizer has none and refuses detect_leaks=1; batch 53.)
set(rts_detect_leaks "detect_leaks=1")
if(APPLE)
 set(rts_detect_leaks "detect_leaks=0")
endif()
add_test(NAME native_crc_oracle
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/crc_oracle_test.sh $<TARGET_FILE:native_crc_oracle> ${CMAKE_CURRENT_BINARY_DIR}/crc_oracle)
set_tests_properties(native_crc_oracle PROPERTIES TIMEOUT 60 ENVIRONMENT "ASAN_OPTIONS=${rts_detect_leaks}"
 FAIL_REGULAR_EXPRESSION "crc_oracle_test: FAIL|runtime error|AddressSanitizer|LeakSanitizer")
# miles_lengths.sh's isolation (Tests/Native/Reference/miles_lengths/
# miles_lengths_test.sh): fake bwraps refused before anything runs, HOME kept
# in the scratch directory, the private /tmp mounted before the scratch; Wine,
# MinGW and the installs replaced by stand-ins (the bwrap run skipped without
# bwrap).
add_test(NAME native_miles_lengths_isolation
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/Reference/miles_lengths/miles_lengths_test.sh ${CMAKE_CURRENT_BINARY_DIR}/miles_lengths_test)
set_tests_properties(native_miles_lengths_isolation PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "miles_lengths_test: FAIL")
add_test(NAME native_foundation COMMAND native_foundation_test)
add_test(NAME native_startup_file COMMAND native_foundation_test --dbgcmd)
set_tests_properties(native_startup_file PROPERTIES TIMEOUT 15)
set_tests_properties(native_abi native_foundation PROPERTIES TIMEOUT 15)
add_executable(native_common_test common.cpp)
target_link_libraries(native_common_test PRIVATE core_libraries core_debug core_config depsi_always deps_utility Threads::Threads)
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
set_tests_properties(native_synchronization PROPERTIES TIMEOUT 15 LABELS "native;thread")
# Production cpudetect.cpp (static-init CPU probe and the _rdtsc rate) on this architecture.
add_executable(native_cpu_detect_test cpu_detect.cpp)
target_link_libraries(native_cpu_detect_test PRIVATE core_wwlib core_wwcommon corei_always)
target_include_directories(native_cpu_detect_test PRIVATE ../../Core/Libraries/Source/WWVegas/WWLib)
add_test(NAME native_cpu_detect COMMAND native_cpu_detect_test)
set_tests_properties(native_cpu_detect PROPERTIES TIMEOUT 30)
# WWLib's ObjectPoolClass blocks on 64-bit targets (mempool.h; batch 35).
add_executable(native_wwlib_object_pool_test wwlib_object_pool.cpp)
target_link_libraries(native_wwlib_object_pool_test PRIVATE core_wwlib core_wwcommon corei_always Threads::Threads)
add_test(NAME native_wwlib_object_pool COMMAND native_wwlib_object_pool_test)
set_tests_properties(native_wwlib_object_pool PROPERTIES TIMEOUT 15
 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer")
# Engine structures and casts that assume a 32-bit long (WWLib's Targa,
# WWMath's Is_Valid_*), through the native shadows that fix them.
add_executable(native_wwlib_64bit_test wwlib_64bit.cpp)
target_link_libraries(native_wwlib_64bit_test PRIVATE core_wwlib core_wwmath core_wwcommon corei_always Threads::Threads)
add_test(NAME native_wwlib_64bit COMMAND sh -c "rm -rf \"$1\" && mkdir -p \"$1\" && exec \"$0\" \"$1\""
 $<TARGET_FILE:native_wwlib_64bit_test> ${CMAKE_CURRENT_BINARY_DIR}/wwlib_64bit)
set_tests_properties(native_wwlib_64bit PROPERTIES TIMEOUT 30
 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer")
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

add_executable(native_real_to_int_test real_to_int.cpp)
target_include_directories(native_real_to_int_test PRIVATE ../../Core/GameEngine/Include ../../Core/Libraries/Source/Lib/Include ../../Dependencies/Utility ../../Dependencies/Precompiled)
target_compile_features(native_real_to_int_test PRIVATE cxx_std_20)
add_test(NAME native_real_to_int COMMAND native_real_to_int_test)

add_executable(native_timestamp_test timestamp.cpp)
target_include_directories(native_timestamp_test PRIVATE ../../Core/GameEngine/Include)
add_test(NAME native_timestamp COMMAND native_timestamp_test)

include(gameengine.cmake)
include(engine_tests.cmake)
include(render_backend.cmake)

add_executable(native_memory_size_test memory_size.cpp)
target_include_directories(native_memory_size_test PRIVATE ../../Core/GameEngine/Include)
add_test(NAME native_memory_size COMMAND native_memory_size_test)

add_executable(native_lan_wire_string_test lan_wire_string.cpp)
target_include_directories(native_lan_wire_string_test PRIVATE ../../Core/GameEngine/Include ../../Dependencies/Precompiled)
add_test(NAME native_lan_wire_string COMMAND native_lan_wire_string_test)

# The compressed data readers (maps, batch 50): damaged streams stay within
# their buffers, whole ones decode as by the engine's decoders.
add_executable(native_compression_bounds_test compression_bounds.cpp)
target_link_libraries(native_compression_bounds_test PRIVATE corei_always core_compression)
add_test(NAME native_compression_bounds COMMAND native_compression_bounds_test)
set_tests_properties(native_compression_bounds PROPERTIES TIMEOUT 600 FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|runtime error:")
add_test(NAME native_compression_bounds_long COMMAND native_compression_bounds_test long)
set_tests_properties(native_compression_bounds_long PROPERTIES TIMEOUT 3600 LABELS "long" FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|runtime error:")

add_executable(native_compiler_string_compat_test CompilerStringCompatibilityTest.cpp)
target_link_libraries(native_compiler_string_compat_test PRIVATE deps_utility)
add_test(NAME native_compiler_string_compat COMMAND native_compiler_string_compat_test)

# Extract the packed production LANMessage declaration and compile it with the
# configured C++ compiler; its static_asserts pin size and field offsets.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
# The native shadows of engine text (Core/Libraries/Source/NativeShadow): made
# against the recorded originals, and no object compiled against an original.
add_test(NAME native_shadow_sources COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/native_shadow_sources.py
 ${CMAKE_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/Data/native_shadow.txt)
set_tests_properties(native_shadow_sources PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "FAIL")
# The particle angle's shadow (batch 37b): the x86 / VC6 byte for every
# angle, no undefined conversion (the original's is reported).
add_test(NAME native_shadow_particle_angle COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/shadow_particle_angle.py
 ${CMAKE_BINARY_DIR} ${CMAKE_CXX_COMPILER} ${CMAKE_CURRENT_BINARY_DIR}/shadow_particle_angle)
set_tests_properties(native_shadow_particle_angle PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL")
# The vertical slider's shadow (batch 38b): VC6's float-to-Int value (INT_MIN
# for NaN and out of range) at all six conversions, none undefined.
add_test(NAME native_shadow_slider_ftol COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/shadow_slider_ftol.py
 ${CMAKE_BINARY_DIR} ${CMAKE_CXX_COMPILER} ${CMAKE_CURRENT_BINARY_DIR}/shadow_slider_ftol)
set_tests_properties(native_shadow_slider_ftol PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL")
# The batch 44 float shadows no Windows replay holds (batch 44b): each site's
# statement from the generated shadow and from the original, compiled with the
# unit's flags; the shadow's results pinned, the original's must differ.
add_test(NAME native_shadow_vc6_sites COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/shadow_vc6_sites.py
 ${CMAKE_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/shadow_vc6_sites)
set_tests_properties(native_shadow_vc6_sites PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "FAIL")
# lsan_expect.py (the campaign tests' exact leak counts) against synthetic
# output: a skip stays 77, the tables of several processes summed (batch 39c).
add_test(NAME native_lsan_expect_selftest COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/lsan_expect_selftest.py
 ${CMAKE_CURRENT_SOURCE_DIR}/lsan_expect.py ${CMAKE_CURRENT_BINARY_DIR}/lsan_expect_selftest)
set_tests_properties(native_lsan_expect_selftest PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "^FAIL|\nFAIL|selftest.py: FAIL")
# Every native unit compiled with -fno-strict-aliasing (cmake/compilers.cmake).
add_test(NAME native_strict_aliasing_flags COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/strict_aliasing_flags.py
 ${CMAKE_BINARY_DIR})
set_tests_properties(native_strict_aliasing_flags PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL")
add_test(NAME native_lan_wire_layout
    COMMAND ${CMAKE_COMMAND}
        -DPYTHON=${Python3_EXECUTABLE}
        -DCXX=${CMAKE_CXX_COMPILER}
        -DSCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/lan_wire_layout.py
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lan_wire_layout.cpp
        -P ${CMAKE_CURRENT_SOURCE_DIR}/lan_wire_layout.cmake
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
set_tests_properties(native_lan_wire_layout PROPERTIES TIMEOUT 60)

# Every engine test takes the per-user instance lock (GameDebugInit, through
# ClientInstance): give each its own lock directory so parallel runs (and a game
# running on the host) do not collide.
get_property(rts_native_engine_tests DIRECTORY PROPERTY TESTS)
foreach(test ${rts_native_engine_tests})
 get_test_property(${test} ENVIRONMENT test_environment)
 if(NOT test_environment MATCHES "XDG_RUNTIME_DIR=")
  file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/instance_lock/${test})
  set_property(TEST ${test} APPEND PROPERTY ENVIRONMENT "XDG_RUNTIME_DIR=${CMAKE_CURRENT_BINARY_DIR}/instance_lock/${test}")
 endif()
endforeach()

# Standalone allocator and LZHL suites, renamed into the '^native_' CTest set.
add_subdirectory(../Memory ${CMAKE_CURRENT_BINARY_DIR}/Memory)
add_subdirectory(../LZHL ${CMAKE_CURRENT_BINARY_DIR}/LZHL)

# Lib/VC6CrtMath.h (batches 44 and 54): the VC6 build's acos, asin and pow against
# what a real Windows gave tools/vc6_crt_probe.c (Data/vc6_crt_windows.txt);
# _full: of every float.
add_executable(native_vc6_crt_math_test vc6_crt_math.cpp)
target_include_directories(native_vc6_crt_math_test PRIVATE ../../Core/Libraries/Source/Lib/Include)
add_test(NAME native_vc6_crt_math COMMAND native_vc6_crt_math_test ${CMAKE_CURRENT_SOURCE_DIR}/Data/vc6_crt_windows.txt)
add_test(NAME native_vc6_crt_math_full COMMAND native_vc6_crt_math_test ${CMAKE_CURRENT_SOURCE_DIR}/Data/vc6_crt_windows.txt --full 4)
set_tests_properties(native_vc6_crt_math_full PROPERTIES TIMEOUT 7200 PROCESSORS 4 LABELS long)
set_tests_properties(native_vc6_crt_math native_vc6_crt_math_full PROPERTIES FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
# The simulation's own sine, cosine and arc tangent (batch 53b): one hash of
# their results on every platform, compiled as the build compiles and at -O0
# and -O3, and the engine's functions that must return them.
foreach(level "" 0 3)
    set(rts_trig_test native_vc6_trig)
    if(NOT level STREQUAL "")
        set(rts_trig_test native_vc6_trig_o${level})
    endif()
    add_executable(${rts_trig_test}_test vc6_trig.cpp)
    target_include_directories(${rts_trig_test}_test PRIVATE ../../Core/Libraries/Source/Lib/Include)
    if(NOT level STREQUAL "")
        target_compile_options(${rts_trig_test}_test PRIVATE -O${level})
    endif()
    add_test(NAME ${rts_trig_test} COMMAND ${rts_trig_test}_test)
    set_tests_properties(${rts_trig_test} PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
endforeach()
# VC6Trig.h by itself keeps the compiler from fusing its products and sums (batch
# 53c), also where it may elsewhere (Clang: the form that heeds pragmas) and the
# processor can (x86-64: -mfma, skipped without; arm64: always).
add_executable(native_vc6_trig_contract_test vc6_trig.cpp)
target_include_directories(native_vc6_trig_contract_test PRIVATE ../../Core/Libraries/Source/Lib/Include)
target_compile_options(native_vc6_trig_contract_test PRIVATE -O2
    $<IF:$<CXX_COMPILER_ID:GNU>,-ffp-contract=fast,-ffp-contract=fast-honor-pragmas>
    $<$<BOOL:$<IN_LIST:${CMAKE_SYSTEM_PROCESSOR},x86_64;AMD64>>:-mfma>)
add_test(NAME native_vc6_trig_contract COMMAND native_vc6_trig_contract_test)
set_tests_properties(native_vc6_trig_contract PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
# And it does not compile where they may be reordered.
add_test(NAME native_vc6_trig_fast_math COMMAND ${CMAKE_CXX_COMPILER} -std=c++20 -ffast-math -fsyntax-only
    -I${PROJECT_SOURCE_DIR}/Core/Libraries/Source/Lib/Include ${CMAKE_CURRENT_SOURCE_DIR}/vc6_trig.cpp)
set_tests_properties(native_vc6_trig_fast_math PROPERTIES TIMEOUT 60 PASS_REGULAR_EXPRESSION "not with -ffast-math")
add_executable(native_vc6_trig_callers_test vc6_trig_callers.cpp)
target_link_libraries(native_vc6_trig_callers_test PRIVATE core_wwmath core_wwlib core_wwdebug core_libraries core_debug core_wwcommon corei_always Threads::Threads)
add_test(NAME native_vc6_trig_callers COMMAND native_vc6_trig_callers_test)
set_tests_properties(native_vc6_trig_callers PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer")

# VC6's std::sort (STLport 4.5.3's; batch 53c), whose order of equal elements the
# simulation takes on every platform, and no use of the C++ library's own.
add_executable(native_vc6_sort_test vc6_sort.cpp)
target_include_directories(native_vc6_sort_test PRIVATE ../../Core/Libraries/Source/Lib/Include)
add_test(NAME native_vc6_sort COMMAND native_vc6_sort_test)
set_tests_properties(native_vc6_sort PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
add_test(NAME native_no_library_order COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/library_order.py ${CMAKE_BINARY_DIR})
add_test(NAME native_no_library_order_self_test COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/library_order.py --self-test)
set_tests_properties(native_no_library_order native_no_library_order_self_test PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "library_order: FAIL")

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
# The executables of the CTest label 'thread' (the linux-amd64-tsan presets).
add_custom_target(native_thread_tests DEPENDS native_thread_services_test native_thread_after_shutdown_test
    native_synchronization_test native_engine_synchronization_Generals native_engine_synchronization_GeneralsMD)
if(TARGET native_openal_audio_test)
    # native_openal_audio_threads: the OpenAL streams' refill thread.
    add_dependencies(native_thread_tests native_openal_audio_test)
endif()
if(TARGET native_movie_playback_test)
    # native_retail_movie_threads: the movies' decoder thread (batch 42).
    add_dependencies(native_thread_tests native_movie_playback_test)
endif()
if(TARGET native_render_backend_gl_test)
    # native_render_backend_gl_threads and _tsan_planted: locks written from another thread.
    add_dependencies(native_thread_tests native_render_backend_gl_test)
endif()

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

# Every native test with a TIMEOUT gets it multiplied by
# RTS_NATIVE_TEST_TIMEOUT_SCALE (defined at the top; batch 45): this
# directory's and the Memory and LZHL suites' (added above, batch 45b: they
# were left at 1x). Tests without one take ctest's default (--timeout).
if(NOT RTS_NATIVE_TEST_TIMEOUT_SCALE EQUAL 1)
    foreach(rts_dir ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../Memory ${CMAKE_CURRENT_SOURCE_DIR}/../LZHL)
        get_property(rts_native_scaled_tests DIRECTORY ${rts_dir} PROPERTY TESTS)
        foreach(rts_test IN LISTS rts_native_scaled_tests)
            get_test_property(${rts_test} TIMEOUT DIRECTORY ${rts_dir} rts_test_timeout)
            if(rts_test_timeout)
                math(EXPR rts_test_timeout "${rts_test_timeout} * ${RTS_NATIVE_TEST_TIMEOUT_SCALE}")
                set_tests_properties(${rts_test} DIRECTORY ${rts_dir} PROPERTIES TIMEOUT ${rts_test_timeout})
            endif()
        endforeach()
    endforeach()
endif()
