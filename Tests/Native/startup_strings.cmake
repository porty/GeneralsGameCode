# Native startup slices compile production engine units, so they take the
# engine's build configuration from core_config (RTS_DEBUG/RTS_RELEASE, the
# logging/crashing switches, memory-pool debug options, DISABLE_GAMEMEMORY under
# RTS_BUILD_OPTION_ASAN, RTS_FLAGS and the language standard) and core_libraries (Lib/Debug.cpp, the
# DEBUG_LOG/DEBUG_CRASH back end those switches turn on) exactly as
# corei_always gives it to the Windows engine libraries. Sanitizers and warnings
# come from the global compile options (RTS_BUILD_OPTION_ASAN, CMAKE_CXX_FLAGS).
# Section/visibility flags let --gc-sections drop the uncalled closure; they are
# the only slice-specific settings.
function(rts_native_startup_slice target)
 target_link_libraries(${target} PUBLIC core_libraries core_config)
 target_compile_options(${target} PRIVATE -ffunction-sections -fdata-sections -fvisibility=hidden)
endfunction()
function(rts_native_gc_sections target)
 if(APPLE)
  target_link_options(${target} PRIVATE -Wl,-dead_strip)
 else()
  target_link_options(${target} PRIVATE -Wl,--gc-sections)
 endif()
endfunction()

add_library(native_startup_strings STATIC
 ../../Core/GameEngine/Source/Common/System/SubsystemInterface.cpp
 ../../Core/Libraries/Source/WWVegas/WWLib/utf8.cpp
 ../../Core/GameEngine/Source/Common/System/AsciiString.cpp
 ../../Core/GameEngine/Source/Common/System/UnicodeString.cpp
 # Exactly one of these is non-empty: GameMemoryNull.cpp when DISABLE_GAMEMEMORY.
 ../../Core/GameEngine/Source/Common/System/GameMemory.cpp
 ../../Core/GameEngine/Source/Common/System/GameMemoryNull.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/NameKeyGenerator.cpp
 # Native stand-in for Debug.cpp's GameDebugInit (window/keyboard hooks).
 Headless/game_debug_native.cpp
 # AudioEventRTS.cpp's (empty) key function; see the file for why it is needed.
 Headless/audio_event_rts_key.cpp)
target_include_directories(native_startup_strings PUBLIC
 ../../GeneralsMD/Code/GameEngine/Include ../../Core/GameEngine/Include
 ../../Core/Libraries/Source/Lib/Include ../../Core/Libraries/Source/WWVegas)
target_link_libraries(native_startup_strings PUBLIC deps_utility core_debug Threads::Threads)
# Zero Hour slice: every native startup library and its consumers see the same game.
target_compile_definitions(native_startup_strings PUBLIC RTS_ZEROHOUR=1)
rts_native_startup_slice(native_startup_strings)
add_executable(native_startup_strings_test startup_strings.cpp)
target_link_libraries(native_startup_strings_test PRIVATE native_startup_strings)
rts_native_gc_sections(native_startup_strings_test)
add_test(NAME native_startup_strings COMMAND native_startup_strings_test)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_strings)
add_custom_target(check_native_startup_strings
 COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -R "^native_startup_strings$"
 DEPENDS native_startup_strings_test)
