# The native Zero Hour engine library (batch 11). Every z_gameengine unit
# compiles natively, so native targets link the game's own objects
# ($<TARGET_OBJECTS:z_gameengine>, built with the game target's flags) instead
# of startup slices. Not linked: z_gameengine's Windows link interface (the
# renderer z_ww3d2, the minidumper, DX8 and dbghelp), which the headless device
# layer below replaces.
set(rts_native_engine_link_libraries
 z_wwdownload core_wwmath core_wwlib core_wwdebug core_compression gamespy
 core_libraries core_debug core_profile_legacy core_config deps_utility
 Threads::Threads ${CMAKE_DL_LIBS})

# Compile a native target like z_gameengine: the same include directories,
# definitions and options (RTS_DEBUG and the memory options change class
# layouts the engine objects were built with).
function(rts_native_like_gameengine target)
 foreach(property INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES)
  set_property(TARGET ${target} APPEND PROPERTY ${property} $<TARGET_PROPERTY:z_gameengine,${property}>)
 endforeach()
 target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ../../Core/GameEngineDevice/Include)
endfunction()

# The headless device layer: what a native process supplies in place of the
# W3D, Win32 and Miles devices and of WinMain (Headless/device/). Engine
# owners are linked from the engine objects, never stood in for.
add_library(native_headless_device STATIC
 Headless/device/headless_game_engine.cpp
 Headless/device/renderer_globals.cpp
 Headless/main_globals.cpp
 Headless/minimum_requirements.cpp
 # The device-free audio manager (batch 8; not in the Windows engine library,
 # which uses MilesAudioManagerDummy).
 ../../Core/GameEngine/Source/Common/Audio/AudioManagerDummy.cpp
 ../../Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFile.cpp
 ../../Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFileSystem.cpp
 ../../Core/Libraries/Source/WWVegas/WW3D2/texturefiltermode.cpp)
rts_native_like_gameengine(native_headless_device)
target_link_libraries(native_headless_device PUBLIC ${rts_native_engine_link_libraries})

# The link closure of the whole engine library without the device layer: every
# unresolved symbol is one the device layer (or WinMain) must supply. Counted by
# link_diagnostic_count.py; docs/headless-milestone.md groups them by owner.
#   ninja -k 0 native_engine_link_diagnostic > LOG 2>&1   (build/linux-amd64-check)
add_executable(native_engine_link_diagnostic EXCLUDE_FROM_ALL
 link_diagnostic.cpp
 $<TARGET_OBJECTS:z_gameengine>)
rts_native_like_gameengine(native_engine_link_diagnostic)
target_link_libraries(native_engine_link_diagnostic PRIVATE ${rts_native_engine_link_libraries})

# The same objects with the device layer: the whole engine links natively.
add_executable(native_engine_link_check
 link_diagnostic.cpp
 $<TARGET_OBJECTS:z_gameengine>)
rts_native_like_gameengine(native_engine_link_check)
target_link_libraries(native_engine_link_check PRIVATE native_headless_device)

# GameMain over the whole engine: the production GameEngine::init with the
# headless engine (Headless/engine_main.cpp), over synthetic data.
add_executable(native_headless_engine Headless/engine_main.cpp $<TARGET_OBJECTS:z_gameengine>)
rts_native_like_gameengine(native_headless_engine)
target_link_libraries(native_headless_engine PRIVATE native_headless_device)
add_test(NAME native_headless_engine
 COMMAND native_headless_engine --root ${CMAKE_CURRENT_BINARY_DIR}/headless_engine_root --expect-init --frames 3)
set_tests_properties(native_headless_engine PROPERTIES TIMEOUT 120
 PASS_REGULAR_EXPRESSION "engine: shut down"
 FAIL_REGULAR_EXPRESSION "during GameEngine::init|runtime error|AddressSanitizer|LeakSanitizer")
