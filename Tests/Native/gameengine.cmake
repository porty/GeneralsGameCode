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
# An optional second argument names the game engine target (default z_gameengine).
function(rts_native_like_gameengine target)
 set(engine z_gameengine)
 if(ARGC GREATER 1)
  set(engine ${ARGV1})
 endif()
 foreach(property INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES)
  set_property(TARGET ${target} APPEND PROPERTY ${property} $<TARGET_PROPERTY:${engine},${property}>)
 endforeach()
 target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ../../Core/GameEngineDevice/Include)
endfunction()

# The headless device layer: what a native process supplies in place of the
# W3D, Win32 and Miles devices and of WinMain (Headless/device/). Engine
# owners are linked from the engine objects, never stood in for.
set(rts_native_headless_device_sources
 Headless/device/headless_game_engine.cpp
 Headless/device/headless_draw_modules.cpp
 Headless/device/headless_model_draw.cpp
 Headless/device/headless_w3d.cpp
 Headless/device/headless_function_lexicon.cpp
 Headless/device/headless_terrain.cpp
 Headless/device/renderer_globals.cpp
 Headless/main_globals.cpp
 Headless/minimum_requirements.cpp
 # The device-free audio manager (batch 8; not in the Windows engine library,
 # which uses MilesAudioManagerDummy).
 ../../Core/GameEngine/Source/Common/Audio/AudioManagerDummy.cpp
 ../../Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFile.cpp
 ../../Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFileSystem.cpp
 ../../Core/Libraries/Source/WWVegas/WW3D2/texturefiltermode.cpp)
# The renderer-free part of WW3D2 the headless W3DModelDraw uses for model bones
# (Headless/device/headless_w3d.h): hierarchies, animations and their managers,
# and W3DFileSystem, which finds .w3d files as on Windows. Unchanged sources;
# GAME is the game's code directory (GeneralsMD or Generals), whose WW3D2 and
# W3DDevice copies are used.
function(rts_native_w3d_hierarchy_sources out game)
 set(${out}
  ../../Core/Libraries/Source/WWVegas/WW3D2/htree.cpp
  ../../Core/Libraries/Source/WWVegas/WW3D2/hanim.cpp
  ../../Core/Libraries/Source/WWVegas/WW3D2/hcanim.cpp
  ../../Core/Libraries/Source/WWVegas/WW3D2/pivot.cpp
  ../../Core/Libraries/Source/WWVegas/WW3D2/w3dexclusionlist.cpp
  ../../${game}/Code/Libraries/Source/WWVegas/WW3D2/htreemgr.cpp
  ../../${game}/Code/Libraries/Source/WWVegas/WW3D2/hanimmgr.cpp
  ../../${game}/Code/Libraries/Source/WWVegas/WW3D2/hrawanim.cpp
  ../../${game}/Code/Libraries/Source/WWVegas/WW3D2/hmorphanim.cpp
  ../../${game}/Code/Libraries/Source/WWVegas/WW3D2/motchan.cpp
  ../../${game}/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DFileSystem.cpp
  PARENT_SCOPE)
endfunction()
function(rts_native_w3d_hierarchy_includes target game)
 target_include_directories(${target} PRIVATE
  ../../${game}/Code/Libraries/Source/WWVegas/WW3D2
  ../../Core/Libraries/Source/WWVegas/WW3D2
  ../../${game}/Code/GameEngineDevice/Include)
endfunction()

rts_native_w3d_hierarchy_sources(rts_native_w3d_zh GeneralsMD)
add_library(native_headless_device OBJECT ${rts_native_headless_device_sources} ${rts_native_w3d_zh})
rts_native_like_gameengine(native_headless_device)
rts_native_w3d_hierarchy_includes(native_headless_device GeneralsMD)
target_link_libraries(native_headless_device PUBLIC ${rts_native_engine_link_libraries})

# The native engine library: every z_gameengine object (the game target's own
# build) and the headless device layer in one archive, so the linker resolves
# the engine and the device layer against each other and takes only what an
# executable needs. Tests and drivers link it; nothing stands in for an engine
# owner (batch 12 retired the startup slices and Headless/unported/).
add_library(native_engine STATIC $<TARGET_OBJECTS:z_gameengine> $<TARGET_OBJECTS:native_headless_device>)
rts_native_like_gameengine(native_engine)
target_link_libraries(native_engine PUBLIC ${rts_native_engine_link_libraries})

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
# The test re-runs the link through the build system (so a stale or missing
# executable cannot pass) and then runs it.
add_executable(native_engine_link_check
 link_diagnostic.cpp
 $<TARGET_OBJECTS:z_gameengine>
 $<TARGET_OBJECTS:native_headless_device>)
rts_native_like_gameengine(native_engine_link_check)
target_link_libraries(native_engine_link_check PRIVATE ${rts_native_engine_link_libraries})
add_test(NAME native_engine_link_check
 COMMAND ${CMAKE_COMMAND} -DBUILD_DIR=${CMAKE_BINARY_DIR} -DEXECUTABLE=$<TARGET_FILE:native_engine_link_check> -DNM=${CMAKE_NM}
  -P ${CMAKE_CURRENT_SOURCE_DIR}/engine_link_check.cmake)
# RUN_SERIAL: it runs the build system, which must not race the other tests.
set_tests_properties(native_engine_link_check PROPERTIES TIMEOUT 1800 RUN_SERIAL TRUE)

# GameMain over the whole engine: the production GameEngine::init with the
# headless engine (Headless/engine_main.cpp), over synthetic data.
add_executable(native_headless_engine Headless/engine_main.cpp)
rts_native_like_gameengine(native_headless_engine)
target_link_libraries(native_headless_engine PRIVATE native_engine)
add_test(NAME native_headless_engine
 COMMAND native_headless_engine --root ${CMAKE_CURRENT_BINARY_DIR}/headless_engine_root --frames 3)
# The driver's exit status is the verdict (all 46 subsystems, the frames, the
# exact expected assertions); the expression only adds sanitizer reports that
# do not change the status (UBSan without halt_on_error).
set_tests_properties(native_headless_engine PROPERTIES TIMEOUT 120
 FAIL_REGULAR_EXPRESSION "engine: crash|engine: FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
# The same driver over a synthetic map (--map): GameEngine::init with -file,
# the frames that start the game, and the map's terrain logic, objects, sides
# and waypoints checked against the file.
add_test(NAME native_headless_map
 COMMAND native_headless_engine --map --root ${CMAKE_CURRENT_BINARY_DIR}/headless_map_root --frames 30)
set_tests_properties(native_headless_map PROPERTIES TIMEOUT 120
 FAIL_REGULAR_EXPRESSION "engine: crash|engine: FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")


# The driver refuses a --root that overlaps --data before touching anything,
# and never deletes a caller's --root (Tests/Native/root_guard.sh).
add_test(NAME native_headless_root_guard
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/root_guard.sh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/headless_root_guard)
set_tests_properties(native_headless_root_guard PROPERTIES TIMEOUT 120
 FAIL_REGULAR_EXPRESSION "root_guard: FAIL|AddressSanitizer|LeakSanitizer")

# The headless function lexicon registers W3DFunctionLexicon's table names in
# its order (they decide name key IDs, which must match the Windows client).
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME native_headless_lexicon_names
 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/headless_lexicon_names.py
  ${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngineDevice/Source/W3DDevice/Common/System/W3DFunctionLexicon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Headless/device/headless_function_lexicon.cpp)

# The same driver over retail data, when it is installed (Tests/Native/retail.sh:
# $RTS_RETAIL_ZH_DIR or Steam's default library; exit 77, skipped, without it).
# GameEngine::init with the shell map's first frames, a skirmish on a retail map
# that records a replay, and that replay played back with the recorder's CRC
# check. The install is only read: the engine runs in an overlay of it, the
# init runs pass -logAssets (debug builds write PreloadedAssets.txt to the
# working directory), and retail.sh fails if a listing of the install changed.
set(rts_retail_fail "engine: crash|engine: FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
set(rts_retail_map "Maps\\Tournament Desert\\Tournament Desert.map")
add_test(NAME native_retail_zh_init
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_init init --frames 30 -logAssets)
add_test(NAME native_retail_zh_skirmish
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_skirmish skirmish ${rts_retail_map} 1500)
add_test(NAME native_retail_zh_replay
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_replay replay ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_skirmish)
set_tests_properties(native_retail_zh_skirmish PROPERTIES FIXTURES_SETUP retail_zh_replay)
set_tests_properties(native_retail_zh_replay PROPERTIES FIXTURES_REQUIRED retail_zh_replay)
set_tests_properties(native_retail_zh_init native_retail_zh_skirmish native_retail_zh_replay PROPERTIES
 TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")

# Vanilla Generals (RTS_BUILD_GENERALS): the same device layer and driver over
# the Generals engine objects (g_gameengine), and its retail tests
# ($RTS_RETAIL_GENERALS_DIR or Steam's default library; skipped without it).
if(RTS_BUILD_GENERALS)
 rts_native_w3d_hierarchy_sources(rts_native_w3d_generals Generals)
 add_library(native_headless_device_generals OBJECT ${rts_native_headless_device_sources} ${rts_native_w3d_generals})
 rts_native_like_gameengine(native_headless_device_generals g_gameengine)
 rts_native_w3d_hierarchy_includes(native_headless_device_generals Generals)
 target_link_libraries(native_headless_device_generals PUBLIC ${rts_native_engine_link_libraries})
 add_library(native_engine_generals STATIC $<TARGET_OBJECTS:g_gameengine> $<TARGET_OBJECTS:native_headless_device_generals>)
 rts_native_like_gameengine(native_engine_generals g_gameengine)
 target_link_libraries(native_engine_generals PUBLIC ${rts_native_engine_link_libraries})
 add_executable(native_headless_engine_generals Headless/engine_main.cpp)
 rts_native_like_gameengine(native_headless_engine_generals g_gameengine)
 target_link_libraries(native_headless_engine_generals PRIVATE native_engine_generals)
 add_test(NAME native_headless_engine_generals
  COMMAND native_headless_engine_generals --root ${CMAKE_CURRENT_BINARY_DIR}/headless_engine_generals_root --frames 3)
 set_tests_properties(native_headless_engine_generals PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
 add_test(NAME native_retail_generals_init
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_init init --frames 30 -logAssets)
 add_test(NAME native_retail_generals_skirmish
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_skirmish skirmish ${rts_retail_map} 1500)
 add_test(NAME native_retail_generals_replay
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_replay replay ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_skirmish)
 set_tests_properties(native_retail_generals_skirmish PROPERTIES FIXTURES_SETUP retail_generals_replay)
 set_tests_properties(native_retail_generals_replay PROPERTIES FIXTURES_REQUIRED retail_generals_replay)
 set_tests_properties(native_retail_generals_init native_retail_generals_skirmish native_retail_generals_replay PROPERTIES
  TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
endif()
