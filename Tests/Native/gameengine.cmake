# The native Zero Hour engine library (batch 11). Every z_gameengine unit
# compiles natively, so native targets link the game's own objects
# ($<TARGET_OBJECTS:z_gameengine>, built with the game target's flags) instead
# of startup slices. Not linked: z_gameengine's Windows link interface (the
# renderer z_ww3d2, the minidumper, DX8 and dbghelp), which the headless device
# layer below replaces.
set(rts_native_engine_link_libraries
 z_wwdownload core_wwmath core_wwlib core_wwdebug core_compression gamespy
 core_libraries core_debug core_config deps_icu deps_utility
 Threads::Threads ${CMAKE_DL_LIBS})

include(${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngineDevice/HeadlessDevice.cmake)

# Compile a native target like z_gameengine (HeadlessDevice.cmake), with the
# test directory's headers. An optional second argument names the game engine
# target (default z_gameengine).
function(rts_native_like_gameengine target)
 rts_headless_like_engine(${ARGV})
 target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
endfunction()

# The game's version headers for an entry point (WinMain's TheVersion): the
# BuildVersion.h and GeneratedVersion.h the game's Main/CMakeLists.txt
# writes into its build directory (Zero Hour: GeneralsMD, Generals: Generals).
function(rts_native_game_version target game)
 if(game STREQUAL "zh")
  target_include_directories(${target} PRIVATE ${CMAKE_BINARY_DIR}/GeneralsMD/Code/Main/fileinfo/z_generals)
 else()
  target_include_directories(${target} PRIVATE ${CMAKE_BINARY_DIR}/Generals/Code/Main/fileinfo/g_generals)
 endif()
endfunction()

# The headless device layer (Core/GameEngineDevice/Source/HeadlessDevice), and
# the globals WinMain defines for the engine (an entry point's own).
rts_add_headless_device(native_headless_device z_gameengine GeneralsMD)
target_sources(native_headless_device PRIVATE Headless/main_globals.cpp)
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

# No object of the simulation calls the C library's sin, cos, atan2 and the like
# (no_host_trig.sh; batch 53b): PROGRAM, linked from ENGINE and the libraries
# below, imports them for the objects of no_host_trig_allowed.txt only. ALLOWED:
# the lists beside that one; OBJECTS: object libraries PROGRAM has besides.
function(rts_no_host_trig test program engine)
 cmake_parse_arguments(arg "" "" "ALLOWED;LIBRARIES;OBJECTS" ${ARGN})
 set(libraries)
 foreach(library ${engine} ${arg_LIBRARIES} z_wwdownload core_wwmath core_wwlib core_wwdebug core_compression gamespy core_libraries core_debug gamemath)
  list(APPEND libraries $<TARGET_FILE:${library}>)
 endforeach()
 foreach(library ${arg_OBJECTS})
  list(APPEND libraries $<TARGET_OBJECTS:${library}>)
 endforeach()
 list(TRANSFORM arg_ALLOWED PREPEND ",${CMAKE_CURRENT_SOURCE_DIR}/")
 list(JOIN arg_ALLOWED "" allowed)
 add_test(NAME ${test}
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/no_host_trig.sh ${CMAKE_CURRENT_SOURCE_DIR}/no_host_trig_allowed.txt${allowed} $<TARGET_FILE:${program}> ${libraries}
  COMMAND_EXPAND_LISTS)
 set_tests_properties(${test} PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77 ENVIRONMENT "NM=${CMAKE_NM}" FAIL_REGULAR_EXPRESSION "no_host_trig: FAIL")
endfunction()

# GameMain over the whole engine: the production GameEngine::init with the
# headless engine (Headless/engine_main.cpp), over synthetic data.
add_executable(native_headless_engine Headless/engine_main.cpp Headless/save_load.cpp Headless/save_load_script.cpp Headless/train_checks.cpp Headless/damaged_files.cpp)
rts_native_like_gameengine(native_headless_engine)
rts_native_game_version(native_headless_engine zh)
target_link_libraries(native_headless_engine PRIVATE native_engine)
add_test(NAME native_headless_engine
 COMMAND native_headless_engine --root ${CMAKE_CURRENT_BINARY_DIR}/headless_engine_root --frames 3)
# The driver's exit status is the verdict (all 46 subsystems, the frames, the
# exact expected assertions); the expression only adds sanitizer reports that
# do not change the status (UBSan without halt_on_error).
set_tests_properties(native_headless_engine PROPERTIES TIMEOUT 120
 FAIL_REGULAR_EXPRESSION "engine: crash|engine: FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
rts_no_host_trig(native_no_host_trig native_headless_engine native_engine)
# The check's own negative case: a library that calls such functions, unlisted.
add_library(rts_host_trig_probe STATIC render_backend_libm_probe.cpp)
add_dependencies(native_headless_engine rts_host_trig_probe)	# built with native_tests
add_test(NAME native_no_host_trig_self_test
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/no_host_trig.sh ${CMAKE_CURRENT_SOURCE_DIR}/no_host_trig_allowed.txt
  $<TARGET_FILE:native_headless_engine> $<TARGET_FILE:native_engine> $<TARGET_FILE:core_wwmath> $<TARGET_FILE:rts_host_trig_probe>)
set_tests_properties(native_no_host_trig_self_test PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77 ENVIRONMENT "NM=${CMAKE_NM}"
 PASS_REGULAR_EXPRESSION "render_backend_libm_probe.cpp cosf.*FAIL: 7 call")
# And its checks on the lines GNU's and Apple's nm print (no_host_trig_test.sh; batch 53c).
add_test(NAME native_no_host_trig_script
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/no_host_trig_test.sh ${CMAKE_CURRENT_BINARY_DIR}/no_host_trig_test)
set_tests_properties(native_no_host_trig_script PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "no_host_trig_test: FAIL")
# The same driver over a synthetic map (--map): GameEngine::init with -file,
# the frames that start the game, and the map's terrain logic, objects, sides
# and waypoints checked against the file.
add_test(NAME native_headless_map
 COMMAND native_headless_engine --map --root ${CMAKE_CURRENT_BINARY_DIR}/headless_map_root --frames 30)
set_tests_properties(native_headless_map PROPERTIES TIMEOUT 120
 FAIL_REGULAR_EXPRESSION "engine: crash|engine: FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")


find_package(Python3 REQUIRED COMPONENTS Interpreter)

# The headless terrain logic's copy of the renderer's height arithmetic stays
# in step with BaseHeightMapRenderObjClass::getHeightMapHeight, as native
# builds compile it: the native shadow's copy (batch 44: the VC6 build's
# order of the height's terms and its folded normal, baseheightmap-*).
add_test(NAME native_headless_terrain_height
 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/headless_terrain_height.py
  ${CMAKE_BINARY_DIR}/native_shadow/core/device/W3DDevice/GameClient/BaseHeightMap.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngineDevice/Source/HeadlessDevice/HeadlessTerrain.cpp)

# An alarm for upstream changes to W3DModelDraw.cpp, which the headless
# W3DModelDraw (HeadlessModelDraw.cpp) ports: the same INI field tables, and
# the ported functions' fingerprints in W3DModelDraw.cpp (a change there fails
# until the port follows). The port's behaviour is native_headless_map's.
add_test(NAME native_headless_model_draw_upstream
 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/headless_model_draw_upstream.py
  ${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngineDevice/Source/W3DDevice/GameClient/Drawable/Draw/W3DModelDraw.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngineDevice/Source/HeadlessDevice/HeadlessModelDraw.cpp)

# The driver refuses a --root that overlaps --data before touching anything,
# and never deletes a caller's --root (Tests/Native/root_guard.sh).
# The retail scripts' guards on a fake install (Tests/Native/retail_guard_test.sh):
# ROOTs resolving into the install or Steam's tree through missing components
# and "..", and links in ROOT named like output files.
add_test(NAME native_retail_guard
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_guard_test.sh ${CMAKE_CURRENT_BINARY_DIR}/retail_guard_test)
set_tests_properties(native_retail_guard PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "retail_guard_test: FAIL")
# The OS isolation the driver runs the engine under (bwrap; Linux): the engine
# process cannot create a file outside --root (Tests/Native/isolation_test.sh).
add_test(NAME native_headless_isolation
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/isolation_test.sh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/headless_isolation)
set_tests_properties(native_headless_isolation PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
 FAIL_REGULAR_EXPRESSION "isolation_test: FAIL")
# The driver's argument checks (Tests/Native/driver_args_test.sh): a bad
# --dump-objects-at, or a CRC dump prefix outside --root (by "..", a linked
# directory or a sibling sharing the root's name as a prefix), a missing dump
# directory or a bad RTS_CRC_DUMP_FRAME, is refused before anything runs.
add_test(NAME native_headless_driver_args
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/driver_args_test.sh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/headless_driver_args)
set_tests_properties(native_headless_driver_args PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "driver_args_test: FAIL")
# The CRC word dump through the driver on the synthetic map
# (Tests/Native/crc_dump_links_test.sh, batch 27): symbolic and hard links
# planted at the dump's names inside --root are not written through, with
# RTS_HEADLESS_ISOLATION=off and under bwrap (those cases skipped without it).
add_test(NAME native_headless_crc_dump_links
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/crc_dump_links_test.sh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/headless_crc_dump_links)
set_tests_properties(native_headless_crc_dump_links PROPERTIES TIMEOUT 600
 FAIL_REGULAR_EXPRESSION "crc_dump_links_test: FAIL|runtime error|AddressSanitizer|LeakSanitizer")
# The replay object oracle's argument roles on a synthetic replay
# (Tests/Native/tools/replay_object_check_test.py): targets may be any
# player's objects, selections and sources only the commanding player's.
add_test(NAME native_replay_object_check
 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/replay_object_check_test.py
  ${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngine/Include/Common/MessageStream.h
  ${CMAKE_CURRENT_BINARY_DIR}/replay_object_check_test)
set_tests_properties(native_replay_object_check PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "replay_object_check_test: FAIL")
# The x87 comparison script's guards and verdicts with mock runners
# (Tests/Native/Reference/x87/compare_replay_test.sh; no Wine needed, bwrap is).
add_test(NAME native_x87_compare_replay_script
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/Reference/x87/compare_replay_test.sh ${CMAKE_CURRENT_BINARY_DIR}/x87_compare_replay_test)
set_tests_properties(native_x87_compare_replay_script PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77
 FAIL_REGULAR_EXPRESSION "compare_replay_test: FAIL")
# The test matrix script's verdicts with a mock ctest (Tests/Native/ctest_matrix_test.sh).
add_test(NAME native_ctest_matrix_script
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/ctest_matrix_test.sh ${CMAKE_CURRENT_BINARY_DIR}/ctest_matrix_test)
set_tests_properties(native_ctest_matrix_script PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "ctest_matrix_test: FAIL")
# GameStateMap's destructor does not use the deleted GameState (batch 53b; Tests/Native/gamestatemap_teardown.sh).
add_test(NAME native_gamestatemap_teardown COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/gamestatemap_teardown.sh ${PROJECT_SOURCE_DIR})
add_test(NAME native_gamestatemap_teardown_self_test
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/gamestatemap_teardown.sh --self-test ${PROJECT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/gamestatemap_teardown)
set_tests_properties(native_gamestatemap_teardown native_gamestatemap_teardown_self_test PROPERTIES TIMEOUT 30
 FAIL_REGULAR_EXPRESSION "gamestatemap_teardown: .*FAIL")
# macos_sandbox.sh's own probe, with stand-ins for uname and sandbox-exec (batch
# 53b): it removes nothing it did not make (Tests/Native/macos_sandbox_test.sh).
add_test(NAME native_macos_sandbox_script
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/macos_sandbox_test.sh ${CMAKE_CURRENT_BINARY_DIR}/macos_sandbox_test)
set_tests_properties(native_macos_sandbox_script PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "macos_sandbox_test: FAIL")
add_test(NAME native_headless_root_guard
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/root_guard.sh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/headless_root_guard)
set_tests_properties(native_headless_root_guard PROPERTIES TIMEOUT 120
 FAIL_REGULAR_EXPRESSION "root_guard: FAIL|AddressSanitizer|LeakSanitizer")

# The headless function lexicon registers W3DFunctionLexicon's table names in
# its order (they decide name key IDs, which must match the Windows client).
add_test(NAME native_headless_lexicon_names
 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/headless_lexicon_names.py
  ${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngineDevice/Source/W3DDevice/Common/System/W3DFunctionLexicon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngineDevice/Source/HeadlessDevice/HeadlessFunctionLexicon.cpp)

# The same driver over retail data, when it is installed (Tests/Native/retail.sh:
# $RTS_RETAIL_ZH_DIR or Steam's default library; exit 77, skipped, without it).
# GameEngine::init with the shell map's first frames, a skirmish on a retail map
# that records a replay, and that replay played back with the recorder's CRC
# check. The install is only read: the engine runs in an overlay of it, the
# init runs pass -logAssets (debug builds write PreloadedAssets.txt to the
# working directory), and retail.sh fails if a listing of the install changed.
set(rts_retail_fail "engine: crash|engine: FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
set(rts_retail_map "Maps\\Tournament Desert\\Tournament Desert.map")

# Files a player may get from elsewhere, cut short and damaged (batch 50,
# Headless/damaged_files.h): maps, scripts, map.ini and map.str, MapCache.ini,
# replays, saves. Each is refused or played, and the undamaged map then gives
# the same logic CRC as before. What a refused file had read is freed (batch
# 50b; not checked with the install's files, which leak of themselves). What
# UBSan and LeakSanitizer pass over is in the suppressions, with the reasons.
set(rts_damaged_fail "engine: crash|engine: FAIL|damaged: FAIL|runtime error|ERROR: AddressSanitizer|ThreadSanitizer")
set(rts_damaged_env "ASAN_OPTIONS=detect_leaks=0;UBSAN_OPTIONS=print_stacktrace=1:suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/damaged_files.supp")
set(rts_damaged_synthetic_env "${rts_damaged_env}")
if(NOT APPLE) # no LeakSanitizer there
 list(TRANSFORM rts_damaged_synthetic_env REPLACE "detect_leaks=0" "detect_leaks=1")
 list(APPEND rts_damaged_synthetic_env "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/damaged_files.lsan.supp:print_suppressions=0")
endif()
set(rts_damaged_kinds aimed:100,map:300,scripts:125,ini:60,cache:100,replay:100,save:100)
set(rts_damaged_kinds_long map:4000:2,scripts:735:2,ini:1000:2,cache:1000:2,replay:2000:2,save:2000:2)
function(rts_add_damaged_tests game exe)
 # Orders to places far off the map, as a damaged or hand-made replay (or another
 # player's game) has (batch 50b): a Windows recording from GeneralsReplays cut
 # at 2500 frames, in every fourth order's place a coordinate of 2e7 to 1e30 or
 # infinity, in every second number 1e7 or -1e8; the players' names and
 # addresses are made up. The CRC messages hold what the VC6 build computes
 # playing it (under Wine, through RTS_REPLAY_CRC_LOG).
 add_test(NAME native_retail_${game}_far_orders
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:${exe}>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_far_orders replay-file ${CMAKE_CURRENT_SOURCE_DIR}/Data/${game}_far_orders.rep)
 set_tests_properties(native_retail_${game}_far_orders PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail
  FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
 add_test(NAME native_damaged_files_${game}
  COMMAND ${exe} --damaged ${rts_damaged_kinds} --root ${CMAKE_CURRENT_BINARY_DIR}/damaged_files_${game})
 set_tests_properties(native_damaged_files_${game} PROPERTIES TIMEOUT 1800)
 add_test(NAME native_damaged_files_${game}_long
  COMMAND ${exe} --damaged ${rts_damaged_kinds_long} --root ${CMAKE_CURRENT_BINARY_DIR}/damaged_files_${game}_long)
 set_tests_properties(native_damaged_files_${game}_long PROPERTIES TIMEOUT 14400 LABELS long)
 # The retail maps, a skirmish recorded and a game saved on one of them.
 add_test(NAME native_retail_${game}_damaged_files
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:${exe}>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_damaged_files init --damaged map:8,replay:20,save:6)
 set_tests_properties(native_retail_${game}_damaged_files PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail)
 add_test(NAME native_retail_${game}_damaged_files_long
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:${exe}>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_damaged_files_long init --damaged good:1000,map:150:2,scripts:375:2,ini:80:2,replay:200:2,save:60:2)
 set_tests_properties(native_retail_${game}_damaged_files_long PROPERTIES TIMEOUT 14400 SKIP_RETURN_CODE 77 LABELS "retail;long")
 set_tests_properties(native_damaged_files_${game} native_damaged_files_${game}_long PROPERTIES
  ENVIRONMENT "${rts_damaged_synthetic_env}" FAIL_REGULAR_EXPRESSION "${rts_damaged_fail}")
 set_tests_properties(native_retail_${game}_damaged_files
  native_retail_${game}_damaged_files_long PROPERTIES ENVIRONMENT "${rts_damaged_env}" FAIL_REGULAR_EXPRESSION "${rts_damaged_fail}")
endfunction()
rts_add_damaged_tests(zh native_headless_engine)
add_test(NAME native_retail_zh_init
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_init init --frames 30 -logAssets)
add_test(NAME native_retail_zh_skirmish
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_skirmish skirmish ${rts_retail_map} 1500)
add_test(NAME native_retail_zh_replay
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_replay replay ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_skirmish)
# The engine's -dataDir (batch 51, upstream's): the game's INI archive in a folder of its own.
add_test(NAME native_retail_zh_data_dir
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_data_dir data-dir INIZH.big --frames 30)
set_tests_properties(native_retail_zh_skirmish PROPERTIES FIXTURES_SETUP retail_zh_replay)
set_tests_properties(native_retail_zh_replay PROPERTIES FIXTURES_REQUIRED retail_zh_replay)
set_tests_properties(native_retail_zh_init native_retail_zh_data_dir native_retail_zh_skirmish native_retail_zh_replay PROPERTIES
 TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
# Two Zero Hour skirmishes recorded by the W3D client (batch 39's match test),
# played by the headless engine with the recorder's CRC check (batch 40). A
# structure placed by a dozer flattens the ground under it
# (TerrainLogic::flattenTerrain through TheTerrainVisual->setRawMapHeight);
# the headless terrain visual ignored that until batch 40, and these replays
# mismatched at logic frames 2202 and 3802 (the AI's buildings on uneven
# ground). The W3D engine plays them clean. Each is its recording without the
# per-frame MSG_SET_REPLAY_CAMERA messages (the logic hands those to the
# camera only; the CRCs are the full recording's), the last one kept so the
# playback runs to frame 5406: commands and native CRCs, no asset data.
# Batch 44 changed the native simulation (the VC6 build's float evaluation):
# the CRC messages now hold what native_w3d_engine computes playing the same
# commands (each old value checked, then replaced; the W3D engine plays them
# clean). Not re-checked: that they still fail without batch 40's fix. Batch 49
# did so again (the CRCs then held what the trains computed before that batch).
foreach(frame 2202 3802)
 add_test(NAME native_retail_zh_flatten_replay_${frame}
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_flatten_replay_${frame} replay-file ${CMAKE_CURRENT_SOURCE_DIR}/Data/zh_flatten_replay_${frame}.rep)
 set_tests_properties(native_retail_zh_flatten_replay_${frame} PROPERTIES
  TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
endforeach()
# Ten minute LAN matches of native clients (batch 49; lan_test.py's "match" on a
# bad network: GCC -O2 against Clang, two computer players; in Zero Hour three
# clients). The VC6 build plays both on real Windows with the CRCs they hold, at
# every check, to their ends (four of each recording's checks were made with
# Wine's acos, asin and pow and now hold Windows' values, batch 54). Zero Hour's
# fails without the fix of the script timers (a computer player that sells off).
# Assertion builds: the original's own, pinned by text and number (docs/handoff.md,
# batch 49, says where each comes from); one more, one less or another fails.
add_test(NAME native_retail_zh_lan_replay
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_lan_replay replay-file ${CMAKE_CURRENT_SOURCE_DIR}/Data/lan_match_zh.rep
  --allow-assertion "Couldn't find player SkirmishAmerica=120"
  --allow-assertion "Player does not exist for mask=119"
  --allow-assertion "find a generic script, but couldn't. ('China Leave Transports3')=1"
  --allow-assertion "isCapableOfPurchasingScience: need other prereqs=2")
set_tests_properties(native_retail_zh_lan_replay PROPERTIES
 TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
# Several maps (snow and night among them) and seeds, an AI against AI game,
# run-to-run determinism and each recording played back
# (Tests/Native/retail_coverage.sh; its .crc files serve retail_crc_compare.sh
# across builds). 2000 frames per game.
add_test(NAME native_retail_zh_coverage
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_coverage.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_coverage 2000)
set_tests_properties(native_retail_zh_coverage PROPERTIES
 TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "retail_coverage.sh: FAIL")
# The Battlemaster launch bone the batch 14 notes give, re-derived from the
# retail NVBtMstr.w3d's hierarchy by an independent evaluation (Python).
add_test(NAME native_retail_zh_battlemaster_bone
 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/retail_battlemaster_bone.py)
set_tests_properties(native_retail_zh_battlemaster_bone PROPERTIES
 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "FAIL")
# Native save and load (batch 46; Tests/Native/retail_saveload.sh): a game
# saved at a frame and loaded in game, from the main menu and in a new process
# must continue with the uninterrupted game's CRC at every frame; save -> load
# -> save gives the same bytes (the client's differences by design aside);
# the save without its native block (a Windows build's layout) loads and runs.
# The skirmish tests also load the save with its native block damaged in
# each way save_blocks.py --damage lists (batch 46b): the block is skipped
# for the reason given, and the rest loads as a Windows build's save.
# A skirmish, an AI against AI game with fighting, and a campaign mission.
set(rts_saveload_fail "retail_saveload.sh: FAIL|engine: crash|runtime error|AddressSanitizer|LeakSanitizer")
set(rts_saveload_eagle "Maps\\Lone Eagle\\Lone Eagle.map")
add_test(NAME native_retail_zh_saveload
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_saveload --damaged skirmish ${rts_retail_map} 1200 --save-at 600)
add_test(NAME native_retail_zh_saveload_ai
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_saveload_ai skirmish ${rts_saveload_eagle} 3000 --save-at 2500 --seed 31337 --ai-vs-ai)
add_test(NAME native_retail_zh_saveload_campaign
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_saveload_campaign init --campaign USA --save-at 600 --frames 1200)
set_tests_properties(native_retail_zh_saveload native_retail_zh_saveload_ai native_retail_zh_saveload_campaign PROPERTIES
 TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_saveload_fail}")
# The game's own command line save (-saveatframe / -saveto, upstream's #3135;
# RTS_DEBUG builds only): saved by the game at frame 600, loaded by a new
# process, equal to the uninterrupted game at every frame to 900
# (retail_saveatframe.sh; batch 51b).
if(RTS_BUILD_OPTION_DEBUG)
 add_test(NAME native_retail_zh_saveatframe
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveatframe.sh zh $<TARGET_FILE:native_headless_engine>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_saveatframe ${rts_retail_map} 600 900)
 set_tests_properties(native_retail_zh_saveatframe PROPERTIES
  TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "retail_saveatframe.sh: FAIL|${rts_saveload_fail}")
endif()
# Trains (batch 48b; Data/saveload_trains.txt).
add_test(NAME native_retail_zh_saveload_trains
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload_wide.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_saveload_trains ${CMAKE_CURRENT_SOURCE_DIR}/Data/saveload_trains.txt)
set_tests_properties(native_retail_zh_saveload_trains PROPERTIES
 TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "retail_saveload_wide.sh: FAIL|${rts_saveload_fail}")
# Long (batch 46b): the save and load of each Zero Hour setup in
# Data/saveload_setups.txt (retail_saveload_wide.sh: early frames, every
# campaign mission, training and challenge maps, AI against AI of each pair
# of generals up to frame 18000), each CRC-equal after its loads.
add_test(NAME native_retail_zh_saveload_wide
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload_wide.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_saveload_wide)
set_tests_properties(native_retail_zh_saveload_wide PROPERTIES
 TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS "retail;long" FAIL_REGULAR_EXPRESSION "retail_saveload_wide.sh: FAIL|${rts_saveload_fail}")
# Long (batch 46c): the scripted scenarios of Data/saveload_scenarios.txt
# (superweapons, EMP, transports, garrisons, mobs, guard orders, formations
# made after the load, ...), each with a second save on the way.
add_test(NAME native_retail_zh_saveload_scenarios
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload_wide.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_saveload_scenarios ${CMAKE_CURRENT_SOURCE_DIR}/Data/saveload_scenarios.txt)
set_tests_properties(native_retail_zh_saveload_scenarios PROPERTIES
 TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS "retail;long" FAIL_REGULAR_EXPRESSION "retail_saveload_wide.sh: FAIL|${rts_saveload_fail}")
# Replays recorded by Windows (retail VC6 clients, the GeneralsReplays
# submodule), each played to its end: every CRC the recorded game sent must be
# the native one (batch 54: no mismatch is allowed), and no crash or unexpected
# assertion on the way.
#
# In AddressSanitizer builds (batch 51b) each replay is its own test, judged by
# its CRC lines and by sanitizer reports, not by the
# debug build's assertions (RTS_WINDOWS_REPLAY_CHECKS_ONLY): any report fails.
# ASan's quarantine is on (batch 51c), as in every other test, except where
# the simulation depends on a freed block's address being handed out again,
# as the game's pools and VC6's heap do: AIAttackState::update (ZH
# AIStates.cpp 5721, Generals 5508) compares the Weapon it locked on entering
# with the current one, and WeaponSet::updateWeaponSet (WeaponSet.cpp 337-344)
# deletes and at once makes each slot's Weapon again: with reuse the new one
# has the old address and the state goes on; the quarantine gives another,
# and the attack fails. Upstream's code; VC6 shares it. That parts three
# replays from their pins (by CRC only, no report): ZH 00-03-45 (from check
# 8810), 00-41-30 (10010) and 366648 (9611), which run with the quarantine
# off (rts_add_asan_replay's QUARANTINE_OFF). Two reads of freed memory
# remain, both upstream's, which the pools hide (docs/handoff.md, batches 51b
# and 51c): Pathfinder::moveAllies reads a path node that a nested move order
# freed (RETAIL_COMPATIBLE_PATHFINDING; upstream fixes it only without retail
# compatibility), and ASan reports it in ZH 15-07-24, which is left out; and
# Generals' Object::onDestroy reads the tunnel it was in after the tunnel was
# freed (20_51_02 near frame 24630). 20_51_02 runs twice: to its end with the
# quarantine off, where the block that took the tunnel's place is read and
# nothing is reported, and with the quarantine on, where that read must be the
# only report, a heap-use-after-free in Object::onDestroy, and every check
# before it the pinned CRC (RTS_WINDOWS_REPLAY_EXPECT_REPORT; the playback
# stops at the report). Batch 51d pins the report exactly: a READ of size 8,
# Object::onDestroy at frame #1, in the 848-byte region Object::~Object
# freed, after the check of frame 24630, and nothing else reported (no
# sanitizer output, crash or FAIL; the debug build's own assertions are not
# judged, as in every replay of this tree). Long:
# up to 40 minutes a replay, 12-11-35 about three hours.
set(rts_asan_replays_env "RTS_WINDOWS_REPLAY_CHECKS_ONLY=1")
set(rts_asan_quarantine_on "ASAN_OPTIONS=halt_on_error=1:detect_leaks=0")
set(rts_asan_quarantine_off "ASAN_OPTIONS=halt_on_error=1:detect_leaks=0:quarantine_size_mb=0:thread_local_quarantine_size_kb=0")
# rts_add_asan_replay(GAME EXE TAG REPLAY [TIMEOUT] [QUARANTINE_OFF]
#   [EXPECT "KIND|ACCESS|FUNCTION|SIZE|FREED_IN|FRAME"]) (retail_windows_replays.sh)
function(rts_add_asan_replay game exe tag replay)
 cmake_parse_arguments(PARSE_ARGV 4 arg "QUARANTINE_OFF" "TIMEOUT;EXPECT" "")
 set(timeout 7200)
 if(arg_TIMEOUT)
  set(timeout ${arg_TIMEOUT})
 endif()
 set(env "${rts_asan_replays_env};RTS_WINDOWS_REPLAY_ONLY=${replay}")
 if(arg_QUARANTINE_OFF)
  list(APPEND env "${rts_asan_quarantine_off}")
 else()
  list(APPEND env "${rts_asan_quarantine_on}")
 endif()
 if(arg_EXPECT)
  list(APPEND env "RTS_WINDOWS_REPLAY_EXPECT_REPORT=${arg_EXPECT}")
 endif()
 if(game STREQUAL "zh")
  set(dir ${CMAKE_CURRENT_SOURCE_DIR}/../../GeneralsReplays/GeneralsZH/1.04)
 else()
  set(dir ${CMAKE_CURRENT_SOURCE_DIR}/../../GeneralsReplays/Generals/1.08)
 endif()
 add_test(NAME native_retail_${game}_windows_replay_asan_${tag}
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_windows_replays.sh ${game} $<TARGET_FILE:${exe}>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_windows_replay_asan_${tag} ${dir})
 set_tests_properties(native_retail_${game}_windows_replay_asan_${tag} PROPERTIES
  TIMEOUT ${timeout} SKIP_RETURN_CODE 77 LABELS "retail;long" FAIL_REGULAR_EXPRESSION "retail_windows_replays.sh: FAIL"
  ENVIRONMENT "${env}")
endfunction()
if(NOT RTS_BUILD_OPTION_ASAN)
add_test(NAME native_retail_zh_windows_replays
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_windows_replays.sh zh $<TARGET_FILE:native_headless_engine>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_windows_replays ${CMAKE_CURRENT_SOURCE_DIR}/../../GeneralsReplays/GeneralsZH/1.04)
set_tests_properties(native_retail_zh_windows_replays PROPERTIES
 TIMEOUT 7200 SKIP_RETURN_CODE 77 LABELS "retail;long" FAIL_REGULAR_EXPRESSION "retail_windows_replays.sh: FAIL")
else()
 rts_add_asan_replay(zh native_headless_engine 00-03-45 "00-03-45_2v6_PC03_ss_HardAI_HardAI_HardAI_HardAI_HardAI_HardAI.rep" QUARANTINE_OFF)
 rts_add_asan_replay(zh native_headless_engine 00-31-22 "00-31-22_2v2_Derky_DESKTOPJ_HardAI_HardAI.rep")
 rts_add_asan_replay(zh native_headless_engine 00-41-30 "00-41-30_2v2_Nic_BOMD2MAS_HardAI_HardAI.rep" QUARANTINE_OFF)
 rts_add_asan_replay(zh native_headless_engine 05-01-50 "05-01-50_2v2_amoor123_beshr_HardAI_HardAI.rep")
 rts_add_asan_replay(zh native_headless_engine 11-25-57 "11-25-57_2v2_Kana_HardAI_Erbolat_Hulk.rep")
 rts_add_asan_replay(zh native_headless_engine 12-11-35 "12-11-35_2v2_babai_ILnur_HardAI_HardAI.rep" TIMEOUT 14400) # (about 3 hours)
 rts_add_asan_replay(zh native_headless_engine 18-13-02 "18-13-02_3v3_Supremac_Loonen_JB_HardAI_HardAI_HardAI.rep")
 rts_add_asan_replay(zh native_headless_engine 366648 "366648.rep" QUARANTINE_OFF)
 rts_add_asan_replay(zh native_headless_engine golden1 "!Golden Replay #1.rep")
endif()

# How the Windows replay tests judge, with a fake engine and install
# (Tests/Native/retail_windows_replays_test.sh): a mismatch at any check, a
# check left out or a sanitizer report other than the expected one fails.
add_test(NAME native_retail_windows_replays_judges
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_windows_replays_test.sh ${CMAKE_CURRENT_BINARY_DIR}/retail_windows_replays_test)
set_tests_properties(native_retail_windows_replays_judges PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77
 FAIL_REGULAR_EXPRESSION "retail_windows_replays_test: FAIL")

# The CRC word dump and the CRC oracle on 366648.rep's first CRC check
# (docs/headless-milestone.md, batch 25): the dumped words must reproduce the
# CRC the engine computed; the oracle's verdicts are printed. Not in debug
# builds: 366648.rep's custom map meets "Couldn't find the token in its own
# string" assertions before the check (batch 15, "Not verified").
if(NOT RTS_BUILD_OPTION_DEBUG)
add_test(NAME native_retail_zh_crc_words
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_crc_words.sh $<TARGET_FILE:native_headless_engine> $<TARGET_FILE:native_crc_oracle>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_crc_words ${CMAKE_CURRENT_SOURCE_DIR}/../../GeneralsReplays/GeneralsZH/1.04)
set_tests_properties(native_retail_zh_crc_words PROPERTIES
 TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS "retail" FAIL_REGULAR_EXPRESSION "retail_crc_words.sh: FAIL")
endif()
# The same on the 2v2 Derky replay (an official map, no data assertions in
# debug builds), in every build: the dump's hooks and the oracle over retail
# data under the sanitizer trees too (batch 27; LeakSanitizer on).
add_test(NAME native_retail_zh_crc_words_2v2
 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_crc_words.sh $<TARGET_FILE:native_headless_engine> $<TARGET_FILE:native_crc_oracle>
  ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_crc_words_2v2 ${CMAKE_CURRENT_SOURCE_DIR}/../../GeneralsReplays/GeneralsZH/1.04
  00-31-22_2v2_Derky_DESKTOPJ_HardAI_HardAI.rep)
set_tests_properties(native_retail_zh_crc_words_2v2 PROPERTIES
 TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS "retail" ENVIRONMENT "ASAN_OPTIONS=${rts_detect_leaks}"
 FAIL_REGULAR_EXPRESSION "retail_crc_words.sh: FAIL|runtime error|AddressSanitizer|LeakSanitizer")

# Vanilla Generals (RTS_BUILD_GENERALS): the same device layer and driver over
# the Generals engine objects (g_gameengine), and its retail tests
# ($RTS_RETAIL_GENERALS_DIR or Steam's default library; skipped without it).
if(RTS_BUILD_GENERALS)
 rts_add_headless_device(native_headless_device_generals g_gameengine Generals)
 target_sources(native_headless_device_generals PRIVATE Headless/main_globals.cpp)
 target_link_libraries(native_headless_device_generals PUBLIC ${rts_native_engine_link_libraries})
 add_library(native_engine_generals STATIC $<TARGET_OBJECTS:g_gameengine> $<TARGET_OBJECTS:native_headless_device_generals>)
 rts_native_like_gameengine(native_engine_generals g_gameengine)
 target_link_libraries(native_engine_generals PUBLIC ${rts_native_engine_link_libraries})
 add_executable(native_headless_engine_generals Headless/engine_main.cpp Headless/save_load.cpp Headless/save_load_script.cpp Headless/train_checks.cpp Headless/damaged_files.cpp)
 rts_native_like_gameengine(native_headless_engine_generals g_gameengine)
 rts_native_game_version(native_headless_engine_generals generals)
 target_link_libraries(native_headless_engine_generals PRIVATE native_engine_generals)
 rts_no_host_trig(native_no_host_trig_generals native_headless_engine_generals native_engine_generals)
 add_test(NAME native_headless_engine_generals
  COMMAND native_headless_engine_generals --root ${CMAKE_CURRENT_BINARY_DIR}/headless_engine_generals_root --frames 3)
 set_tests_properties(native_headless_engine_generals PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
 rts_add_damaged_tests(generals native_headless_engine_generals)
 add_test(NAME native_retail_generals_init
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_init init --frames 30 -logAssets)
 add_test(NAME native_retail_generals_skirmish
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_skirmish skirmish ${rts_retail_map} 1500)
 add_test(NAME native_retail_generals_replay
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_replay replay ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_skirmish)
 add_test(NAME native_retail_generals_data_dir
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_data_dir data-dir INI.big --frames 30)
 set_tests_properties(native_retail_generals_skirmish PROPERTIES FIXTURES_SETUP retail_generals_replay)
 set_tests_properties(native_retail_generals_replay PROPERTIES FIXTURES_REQUIRED retail_generals_replay)
 set_tests_properties(native_retail_generals_init native_retail_generals_data_dir native_retail_generals_skirmish native_retail_generals_replay PROPERTIES
  TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
 # (as native_retail_zh_lan_replay)
 add_test(NAME native_retail_generals_lan_replay
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_lan_replay replay-file ${CMAKE_CURRENT_SOURCE_DIR}/Data/lan_match_generals.rep
   --allow-assertion "find a generic script, but couldn't. ('China Apply Anti Tank Attack Priority3')=1"
   --allow-assertion "sorry, this routine is not reentrant=39"
   --allow-assertion "checkfortransitionsnum is > 20=52")
 set_tests_properties(native_retail_generals_lan_replay PROPERTIES
  TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
 add_test(NAME native_retail_generals_coverage
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_coverage.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_coverage 2000)
 set_tests_properties(native_retail_generals_coverage PROPERTIES
  TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "retail_coverage.sh: FAIL")
 add_test(NAME native_retail_generals_saveload
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_saveload --damaged skirmish ${rts_retail_map} 1200 --save-at 600)
 add_test(NAME native_retail_generals_saveload_ai
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_saveload_ai skirmish ${rts_saveload_eagle} 3000 --save-at 2500 --seed 31337 --ai-vs-ai)
 add_test(NAME native_retail_generals_saveload_campaign
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_saveload_campaign init --campaign USA --save-at 600 --frames 1200)
 set_tests_properties(native_retail_generals_saveload native_retail_generals_saveload_ai native_retail_generals_saveload_campaign PROPERTIES
  TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_saveload_fail}")
 # (as native_retail_zh_saveatframe)
 if(RTS_BUILD_OPTION_DEBUG)
  add_test(NAME native_retail_generals_saveatframe
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveatframe.sh generals $<TARGET_FILE:native_headless_engine_generals>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_saveatframe ${rts_retail_map} 600 900)
  set_tests_properties(native_retail_generals_saveatframe PROPERTIES
   TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "retail_saveatframe.sh: FAIL|${rts_saveload_fail}")
 endif()
 # Zero Hour's maps in Generals (upstream's #3634, batch 51b): a retail
 # compatible Generals reads their trigger areas (version 4) from the wrong
 # bytes and past the end of the file, where the VC6 game takes a point from
 # its stack (the shadow's misreadEnd). Twilight Flame from the Zero Hour
 # install as shipped, and two variants with the area chunk last
 # (retail_v4_maps.py): a water area that the point read past the end makes,
 # and an area whose head the end of the file cuts. Each played back from a
 # recording made natively whose CRC messages are the VC6 build's (under Wine;
 # on real Windows it plays them clean too, batch 54).
 add_test(NAME native_retail_generals_v4_maps
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_v4_maps.sh $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_v4_maps ${Python3_EXECUTABLE})
 set_tests_properties(native_retail_generals_v4_maps PROPERTIES
  TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "retail_v4_maps.sh: FAIL|${rts_retail_fail}")
 add_test(NAME native_retail_generals_saveload_trains
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload_wide.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_saveload_trains ${CMAKE_CURRENT_SOURCE_DIR}/Data/saveload_trains.txt)
 set_tests_properties(native_retail_generals_saveload_trains PROPERTIES
  TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "retail_saveload_wide.sh: FAIL|${rts_saveload_fail}")
 add_test(NAME native_retail_generals_saveload_wide
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload_wide.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_saveload_wide)
 set_tests_properties(native_retail_generals_saveload_wide PROPERTIES
  TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS "retail;long" FAIL_REGULAR_EXPRESSION "retail_saveload_wide.sh: FAIL|${rts_saveload_fail}")
 add_test(NAME native_retail_generals_saveload_scenarios
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_saveload_wide.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_saveload_scenarios ${CMAKE_CURRENT_SOURCE_DIR}/Data/saveload_scenarios.txt)
 set_tests_properties(native_retail_generals_saveload_scenarios PROPERTIES
  TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS "retail;long" FAIL_REGULAR_EXPRESSION "retail_saveload_wide.sh: FAIL|${rts_saveload_fail}")
 if(NOT RTS_BUILD_OPTION_ASAN)
 add_test(NAME native_retail_generals_windows_replays
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_windows_replays.sh generals $<TARGET_FILE:native_headless_engine_generals>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_generals_windows_replays ${CMAKE_CURRENT_SOURCE_DIR}/../../GeneralsReplays/Generals/1.08)
 set_tests_properties(native_retail_generals_windows_replays PROPERTIES
  TIMEOUT 7200 SKIP_RETURN_CODE 77 LABELS "retail;long" FAIL_REGULAR_EXPRESSION "retail_windows_replays.sh: FAIL")
 else()
  # (as the Zero Hour replays in ASan builds above: all six hold, five with
  # the quarantine on; 20_51_02 twice)
  rts_add_asan_replay(generals native_headless_engine_generals 10-54-36 "10-54-36_2v4_1_02_HardAI_HardAI_HardAI_HardAI.rep")
  rts_add_asan_replay(generals native_headless_engine_generals 15-00-59 "15-00-59_2v6_AKAKIY_umar_HardAI_HardAI_HardAI_HardAI_HardAI_HardAI.rep")
  rts_add_asan_replay(generals native_headless_engine_generals 20_17_41 "20_17_41_1v1v1v1v1v1_Scotsman_JoKeR_jas_DooM_Viking_mp3.rep")
  rts_add_asan_replay(generals native_headless_engine_generals 20-49-07 "20-49-07_1v1v1v1v1v1v1_Scotsman_Viking_LoMMiKwA_DooM_Mr_jas_RDR.rep")
  rts_add_asan_replay(generals native_headless_engine_generals 20_51_02 "20_51_02_2v2v2_mp3_jas_Scotsman_Viking_DooM_JoKeR.rep" QUARANTINE_OFF)
  rts_add_asan_replay(generals native_headless_engine_generals 20_51_02_quarantine "20_51_02_2v2v2_mp3_jas_Scotsman_Viking_DooM_JoKeR.rep"
   EXPECT "heap-use-after-free|READ of size 8|Object::onDestroy|848|Object::~Object|24630")
  rts_add_asan_replay(generals native_headless_engine_generals CW_050307 "CW_050307_OoE_Silver_CvC_awesome.rep")
 endif()
endif()

# The retail scripts decide about the OS isolation at run time
# (retail_require_isolation in retail_guard.sh): with a working bwrap the
# engine must run under it, without one they skip (77).
