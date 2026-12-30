# The native W3D client (batch 37; docs/renderer-backend-design.md, sections
# 12 and 13): the headless driver (Headless/engine_main.cpp) built a second
# time with RTS_NATIVE_W3D_CLIENT over the W3D device layer
# (z_gameenginedevice / g_gameenginedevice, built natively with the D3D8 shim
# attached), the linked renderer (z_ww3d2 / g_ww3d2), the shim and the OpenGL
# backend, in the shim's SDL3 / OpenGL window (hidden, on SDL's offscreen
# driver). Zero Hour (native_w3d_engine) and, with RTS_BUILD_GENERALS,
# Generals (native_w3d_engine_generals, batch 38); with
# RTS_BUILD_RENDER_BACKEND_GL and RTS_BUILD_SDL3_DEVICE on. Included by
# ww3d2_render.cmake.
if(TARGET rts_d3d8_shim_gl AND RTS_BUILD_SDL3_DEVICE AND RTS_BUILD_ZEROHOUR)
 # The engine's UBSan findings on the W3D paths are suppressed by function,
 # each explained (Data/ubsan_w3d_client.supp); UBSan reads one file, so the
 # test's is the renderer's (Data/ubsan_ww3d2.supp) followed by the client's,
 # generated here. (ASan's printf check stays on: the money counter's debug
 # log's MSVC "%hs", which it stopped at, is "%s" natively, a shadow patch;
 # headless-milestone.md, batch 37b.)
 file(READ ${CMAKE_CURRENT_SOURCE_DIR}/Data/ubsan_ww3d2.supp rts_ubsan_renderer)
 file(READ ${CMAKE_CURRENT_SOURCE_DIR}/Data/ubsan_w3d_client.supp rts_ubsan_client)
 file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ubsan_w3d_client_all.supp CONTENT "${rts_ubsan_renderer}${rts_ubsan_client}" @ONLY)
 set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Data/ubsan_ww3d2.supp
  ${CMAKE_CURRENT_SOURCE_DIR}/Data/ubsan_w3d_client.supp)
 # The menu-to-match runs' leak suppressions: the GL stack's and an engine
 # leak (Data/w3d_match.lsan.supp), one file (LeakSanitizer reads one).
 file(READ ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp rts_lsan_gl)
 file(READ ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_match.lsan.supp rts_lsan_match)
 file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/lsan_w3d_match_all.supp CONTENT "${rts_lsan_gl}${rts_lsan_match}" @ONLY)
 set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp
  ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_match.lsan.supp)
 set(rts_w3d_match_env "UBSAN_OPTIONS=print_stacktrace=1:suppressions=${CMAKE_CURRENT_BINARY_DIR}/ubsan_w3d_client_all.supp;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_BINARY_DIR}/lsan_w3d_match_all.supp:print_suppressions=1")
 # The save/load tests' (batch 48) with the leak of the missions' map.ini beside.
 file(READ ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_saveload.lsan.supp rts_lsan_saveload)
 file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/lsan_w3d_saveload_all.supp CONTENT "${rts_lsan_gl}${rts_lsan_match}${rts_lsan_saveload}" @ONLY)
 set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_saveload.lsan.supp)
 string(REPLACE "lsan_w3d_match_all.supp" "lsan_w3d_saveload_all.supp" rts_w3d_saveload_env "${rts_w3d_match_env}")
 set(rts_w3d_client_env "UBSAN_OPTIONS=print_stacktrace=1:suppressions=${CMAKE_CURRENT_BINARY_DIR}/ubsan_w3d_client_all.supp;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0")
 # (batch 45) The client scripts' own limits of real time scaled with ctest's (client_smoke.sh, client_signal.sh);
 # set in every tree (batch 45b, Fable's review: at 1 it was left out, and an ambient value reached the scripts).
 string(APPEND rts_w3d_client_env ";RTS_W3D_TEST_TIME_SCALE=${RTS_NATIVE_TEST_TIMEOUT_SCALE}")
 # Every variable the W3D engine's tests read (checkMatch's, the frame and
 # menu tests'), pinned per test (batch 39b, Fable's review: an ambient
 # RTS_W3D_MATCH_LOGIC_FRAMES or RTS_W3D_MATCH changed the tests): the ones a
 # test names set, every other one unset (ENVIRONMENT_MODIFICATION, applied
 # after ENVIRONMENT).
 set(rts_w3d_test_vars RTS_W3D_MATCH RTS_W3D_MATCH_LOGIC_FRAMES RTS_W3D_MATCH_FACTIONS RTS_W3D_MATCH_STARTS RTS_W3D_MATCH_SEED
  RTS_W3D_MATCH_DROP RTS_W3D_MATCH_STOP_ON_FAILURE RTS_W3D_MATCH_LOCKSTEP RTS_W3D_MATCH_CLIENT_FRAMES RTS_W3D_MATCH_FIRST_FRAME
  RTS_W3D_MATCH_CRC_FILE RTS_W3D_MATCH_WINDOW RTS_W3D_OPTIONS_INI RTS_W3D_SHOWN_WINDOW RTS_W3D_MINIMIZE_AT RTS_W3D_FRAME_REFERENCE
  RTS_W3D_FRAME_HIDE_CONTROL_BAR RTS_W3D_UI_WAIT_SECONDS RTS_W3D_UI_WAIT_FRAMES RTS_NATIVE_FONT_DIR RTS_NATIVE_FONT
  RTS_W3D_TEST_GPU_RENDERER RTS_W3D_TEST_CPU_MHZ RTS_W3D_MATCH_DETAIL RTS_W3D_DETAIL_SWEEP
  # (batch 39c, the review of 39b) The GL driver's choice (w3d_frame.cpp's
  # createWindow: set, the environment's video driver), and what else the
  # engine, the device layer and the driver read (tools/w3d_env_pinned.py
  # finds the names and checks every W3D engine test against this list).
  RTS_W3D_ANY_DRIVER RTS_ASSET_BASELINE_RECORD RTS_ISOLATION_TEST_WRITE RTS_ASSERT_BACKTRACE RTS_ASSERT_POLICY
  RTS_CRC_DUMP_FRAME RTS_CRC_DUMP_PREFIX RTS_REPLAY_CRC_LOG RTS_PRINT_LAUNCH_BONES RTS_NATIVE_AUDIO RTS_NATIVE_CURSOR
  RTS_D3D8_SHIM_BUDGET_MIB RTS_REGISTRY_FILE
  # (batch 41) The font search's built-in directory list reads it (TrueTypeFont.cpp); RTS_NATIVE_FONT_DIR replaces the list.
  XDG_DATA_DIRS
  # (batch 43) Display modes: full screen's kind, the driver's display checks and its test hooks.
  RTS_NATIVE_FULLSCREEN RTS_W3D_DISPLAY RTS_W3D_DISPLAY_GRID RTS_W3D_DISPLAY_EXPECT RTS_W3D_DISPLAY_EXPECT_LOG RTS_W3D_TEST_DISPLAY_MODES
  RTS_W3D_TEST_REFUSE_FULLSCREEN RTS_W3D_MATCH_DISPLAY_CHANGES
  # (batch 43b) Full screen's fit, the test's desktop mode, the expected engine list.
  RTS_NATIVE_FULLSCREEN_SCALE RTS_W3D_TEST_DESKTOP_MODE RTS_W3D_DISPLAY_EXPECT_MODES
  # (batch 42) The movies: the driver's intro and movie modes, the player's choice and log.
  RTS_W3D_INTRO RTS_W3D_MOVIE RTS_W3D_MOVIE_GRID RTS_NATIVE_VIDEO RTS_NATIVE_VIDEO_LOG
  # (batch 46) The save and load check's field trace (save_load.cpp).
  RTS_SAVELOAD_TRACE RTS_SAVELOAD_TRACE_AT
  # (batch 44) The CRC word dump's every-frame mode and its first frame (Common/CRCWordDump.h).
  RTS_CRC_DUMP_EVERY_FRAME RTS_CRC_DUMP_FROM
  # (batch 45) The driver's replay CRC after every logic frame; the tests'
  # guards of real time multiplied (RTS_NATIVE_TEST_TIMEOUT_SCALE's value).
  RTS_REPLAY_CRC_EVERY_FRAME RTS_W3D_TEST_TIME_SCALE
  # (batch 48) Save and load through the menus (w3d_saveload.cpp).
  RTS_W3D_SAVELOAD RTS_W3D_SAVELOAD_SCRIPT RTS_W3D_SAVELOAD_AT RTS_W3D_SAVELOAD_AFTER RTS_W3D_SAVELOAD_LIST RTS_W3D_SAVES LC_ALL
  # (batch 49) The clients of a LAN game (w3d_lan.cpp); lan_net.py sets them for each.
  RTS_W3D_LAN RTS_W3D_LAN_DELAY RTS_W3D_LAN_SHELLMAP RTS_W3D_USER_DATA RTS_HEADLESS_NETWORK
  # (batch 51c) The trigger areas after a playback (engine_main.cpp, retail_v4_maps.sh).
  RTS_PRINT_TRIGGER_AREAS)
 function(rts_w3d_test_env test)
  set(mods)
  foreach(var ${rts_w3d_test_vars})
   set(found FALSE)
   # The fonts (batch 41): the configured Liberation directory, or the
   # bitmap font without one (d3d8_shim.cmake), unless the test names its own.
   foreach(arg ${rts_native_font_env} ${ARGN})
    if(arg MATCHES "^${var}=(.*)$")
     set(found TRUE)
     set(value "${CMAKE_MATCH_1}")
    endif()
   endforeach()
   if(NOT found AND var STREQUAL "RTS_W3D_TEST_TIME_SCALE" AND NOT RTS_NATIVE_TEST_TIMEOUT_SCALE EQUAL 1)
    set(found TRUE)
    set(value "${RTS_NATIVE_TEST_TIMEOUT_SCALE}")
   endif()
   if(found)
    list(APPEND mods "${var}=set:${value}")
   else()
    list(APPEND mods "${var}=unset:")
   endif()
  endforeach()
  set_property(TEST ${test} PROPERTY ENVIRONMENT_MODIFICATION ${mods})
 endfunction()

 # GNU ld needs archives that refer to each other in one group; Apple's ld
 # searches every archive again until nothing is left undefined, and CMake has
 # no RESCAN feature for it (batch 53).
 if(APPLE)
  set(rts_w3d_device_group "@p@_gameenginedevice" "@p@_ww3d2")
 else()
  set(rts_w3d_device_group "$<LINK_GROUP:RESCAN,@p@_gameenginedevice,@p@_ww3d2>")
 endif()
 set(rts_w3d_games zh)
 if(RTS_BUILD_GENERALS)
  list(APPEND rts_w3d_games generals)
 endif()
 foreach(game ${rts_w3d_games})
  if(game STREQUAL "zh")
   set(p z)
   set(i zi)
   set(suffix "")
  else()
   set(p g)
   set(i gi)
   set(suffix "_generals")
  endif()
  # The native client's own units (Core/GameEngineDevice/Source/W3DNativeDevice:
  # the engine's factory, WinMain's globals, the application window over the
  # shim's GL window, the mouse and its cursor files), compiled like the
  # device library (its include directories, the shim's first, and
  # definitions; the libraries it links but the one carrying the device's
  # own sources).
  string(REPLACE "@p@" "${p}" rts_w3d_group "${rts_w3d_device_group}")
  add_library(native_w3d_device_${game} OBJECT ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeGameEngine.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeMouse.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeDisplay.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/AniCursor.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/FatalSignal.cpp)
  foreach(property INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES)
   set_property(TARGET native_w3d_device_${game} APPEND PROPERTY ${property} $<TARGET_PROPERTY:${p}_gameenginedevice,${property}>)
  endforeach()
  rts_add_platform_devices(native_w3d_platform_${game} ${p}_gameengine)
  # (The platform devices' definitions too: RTS_HAVE_OPENAL_AUDIO selects the
  # OpenAL manager at run time, RTS_NATIVE_AUDIO=openal.)
  target_link_libraries(native_w3d_device_${game} PUBLIC ${i}_always ${i}_main corei_gameenginedevice_public ${p}_gameengine rts_d3d8_shim_gl
   native_w3d_platform_${game})
  add_executable(native_w3d_engine${suffix} Headless/engine_main.cpp Headless/save_load.cpp Headless/save_load_script.cpp Headless/train_checks.cpp Headless/w3d_frame.cpp Headless/w3d_input.cpp Headless/w3d_match.cpp
   Headless/w3d_display_modes.cpp
   Headless/w3d_movie.cpp
   Headless/w3d_saveload.cpp
   Headless/w3d_lan.cpp
   Headless/main_globals.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/Common/Audio/AudioManagerDummy.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFile.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFileSystem.cpp
   $<TARGET_OBJECTS:${p}_gameengine>)
  rts_native_like_gameengine(native_w3d_engine${suffix} ${p}_gameengine)
  rts_native_game_version(native_w3d_engine${suffix} ${game})
  target_compile_definitions(native_w3d_engine${suffix} PRIVATE RTS_NATIVE_W3D_CLIENT)
  # The device library and the renderer refer to each other: one group.
  target_link_libraries(native_w3d_engine${suffix} PRIVATE native_w3d_device_${game} native_w3d_platform_${game}
   ${rts_w3d_group} rts_d3d8_shim_gl ${rts_native_engine_link_libraries})

  # The playable client (batch 38): WinMain's role natively
  # (Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeMain.cpp: the
  # window, the engine's own GameMain, the teardown) over the same device
  # layer: generalszh-native / generals-native. Run it with
  # Tests/Native/tools/native_client.sh (the install read-only, user data in
  # a scratch directory).
  if(game STREQUAL "zh")
   set(client_name generalszh-native)
  else()
   set(client_name generals-native)
  endif()
  add_executable(native_client_${game} ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeMain.cpp
   Headless/main_globals.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/Common/Audio/AudioManagerDummy.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFile.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFileSystem.cpp
   $<TARGET_OBJECTS:${p}_gameengine>)
  rts_native_like_gameengine(native_client_${game} ${p}_gameengine)
  rts_native_game_version(native_client_${game} ${game})
  # No call of the C library's sin, cos and the like in the client itself: its own
  # engine library, the renderer and the device layer (the logic reads bones),
  # outside what the lists name (batches 53b and 53c).
  set(rts_client_objects native_w3d_device_${game})
  if(TARGET native_w3d_platform_${game})
   list(APPEND rts_client_objects native_w3d_platform_${game})
  endif()
  rts_no_host_trig(native_no_host_trig_w3d${suffix} native_client_${game} ${p}_gameengine ALLOWED no_host_trig_allowed_w3d.txt
   LIBRARIES ${p}_gameenginedevice ${p}_ww3d2 rts_d3d8_shim_gl rts_render_backend_gl OBJECTS ${rts_client_objects})
  # (Exported symbols: the fatal-signal report's backtrace names functions.
  # Only the C++ ones, batch 39b: client_exports.map.)
  set_target_properties(native_client_${game} PROPERTIES OUTPUT_NAME ${client_name} ENABLE_EXPORTS ON)
  # (The launcher's --font-dir check runs the client's font search: font_probe.cpp.)
  add_dependencies(native_client_${game} native_font_probe)
  # (Not on macOS, batch 53: Mach-O's two-level namespace binds a library's
  # symbols to the library they came from, so the client's cannot preempt them.)
  if(NOT APPLE)
   target_link_options(native_client_${game} PRIVATE
    "-Wl,--version-script=${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/client_exports.map")
   set_property(TARGET native_client_${game} APPEND PROPERTY LINK_DEPENDS
    ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/client_exports.map)
  endif()
  if(game STREQUAL "zh")
   # The fatal-signal report itself (batch 39b; fatal_signal.cpp): each case
   # in a child process: the signals' and faults' reports, the re-fault for
   # the core's siginfo (ptrace), stack overflows on the main thread, on a
   # thread of the shim's CreateThread and on one with the native thread
   # hooks, a closed and a full stderr pipe, one another writer fills after
   # each ready poll (batch 39c), the malloc arena and the
   # dynamic loader's lock held by another thread (the watchdog).
   add_library(native_fatal_signal_block MODULE fatal_signal_block.cpp)
   add_executable(native_fatal_signal_test fatal_signal.cpp
    ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/FatalSignal.cpp)
   target_include_directories(native_fatal_signal_test PRIVATE ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Include
    ${PROJECT_SOURCE_DIR}/Dependencies/Utility)
   target_link_libraries(native_fatal_signal_test PRIVATE rts_d3d8_shim_gl ${CMAKE_DL_LIBS})
   # pipe-race's poll wrapper (batch 39c): every poll of the test, the report's included.
   if(NOT APPLE) # (fatal_signal.cpp defines poll itself there)
    target_link_options(native_fatal_signal_test PRIVATE "-Wl,--wrap=poll")
   endif()
   add_dependencies(native_fatal_signal_test native_fatal_signal_block)
   add_test(NAME native_fatal_signal COMMAND native_fatal_signal_test $<TARGET_FILE:native_fatal_signal_block>
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
   set_tests_properties(native_fatal_signal PROPERTIES TIMEOUT 600 FAIL_REGULAR_EXPRESSION "^FAIL|\nFAIL")
  endif()
  # No exported symbol of the client clashes with a library's (batch 39b:
  # GameSpy's MD5Init and the like preempted libmd's; client_exports.py).
  if(NOT APPLE) # ELF symbols (nm, readelf, ldd); see the two-level namespace above
   add_test(NAME native_client_${game}_exports COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/client_exports.py
    $<TARGET_FILE:native_client_${game}>)
   set_tests_properties(native_client_${game}_exports PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "client_exports.py: FAIL"
    ENVIRONMENT "NM=${CMAKE_NM};READELF=${CMAKE_READELF}")  # the toolchain's: a cross build's client (batch 45)
  endif()
  target_link_libraries(native_client_${game} PRIVATE native_w3d_device_${game} native_w3d_platform_${game}
   ${rts_w3d_group} rts_d3d8_shim_gl ${rts_native_engine_link_libraries})

  # A retail skirmish map drawn by W3DDisplay: Tournament Desert, the frame
  # after FRAMES engine frames and the control bar's slide-in (logic paused
  # meanwhile; Headless/w3d_frame.cpp) written as a PNG in the run directory
  # and checked against a reference grid of per-cell means
  # (Data/w3d_frame_reference[_generals]_FRAMES.txt; llvmpipe's tolerance, a
  # looser one elsewhere), the GL device's report, the logic CRCs against the
  # headless skirmish's run of the same map and seed (its crc.txt: the
  # fixture); then, logic still paused, input pushed as SDL events
  # (Headless/w3d_input.cpp: clicks, the radar, wheel, keys, text, focus) and
  # the cursor drawn into the frame; an SDL quit as WM_CLOSE. 1500 frames:
  # the CRCs of frames 0-1400 compared; 300: the control bar has not slid in
  # when the frames end at full speed (the wait decides). 77 without the
  # install, bwrap or a GL context.
  set_property(TEST native_retail_${game}_skirmish APPEND PROPERTY FIXTURES_SETUP retail_${game}_skirmish_crcs)
  foreach(frames 1500 300)
   set(name native_retail_${game}_w3d_frame)
   # The 1500-frame run's window is minimised at engine frame 600 and
   # restored 30 service passes later (logic must wait meanwhile; the CRCs
   # after it still equal the headless run's).
   set(extra_env "RTS_W3D_MINIMIZE_AT=600")
   if(NOT frames EQUAL 1500)
    set(name native_retail_${game}_w3d_frame_${frames})
    # The 300-frame run's window is shown (SDL's offscreen driver: nothing on
    # a display), focused from its creation as the client's: checkInput's
    # focused path (the engine active from the start, the quit menu).
    set(extra_env "RTS_W3D_SHOWN_WINDOW=1")
   endif()
   add_test(NAME ${name}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_frame_${frames} skirmish ${rts_retail_map} ${frames}
     --crc-reference ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_skirmish)
   set_tests_properties(${name} PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
    FIXTURES_REQUIRED retail_${game}_skirmish_crcs
    ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
   rts_w3d_test_env(${name} ${extra_env} "RTS_W3D_FRAME_REFERENCE=${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_frame_reference${suffix}_${frames}.txt")
  endforeach()
  # The main menu over the retail data (batch 38; Headless/w3d_input.cpp,
  # checkMenu): the driver's init mode (the shell map on), 300 frames, then
  # the shell map's battle behind the menu, a button highlighted under the
  # mouse, SOLO PLAY's group and back, the options menu and back, EXIT GAME
  # quitting the engine, all by pushed SDL events.
  add_test(NAME native_retail_${game}_w3d_menu
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_menu init --frames 300)
  set_tests_properties(native_retail_${game}_w3d_menu PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
  rts_w3d_test_env(native_retail_${game}_w3d_menu)
  # Movies (batch 42; Headless/w3d_movie.cpp, RTS_BUILD_FFMPEG_VIDEO): the
  # intro as the client plays it (no -nologo): both movies to their ends by
  # themselves, then the main menu (_intro); a click that does not skip and
  # ESC that does, the sound on OpenAL movie channels (OpenAL Soft's null
  # backend: no speakers) (_intro_skip); a cut logo and a sizzle movie that is
  # not Bink in the run's overlay of the install (_intro_damaged). Then a
  # movie in a window over the main menu checked against ffmpeg's frame
  # (Data/w3d_movie_grid_<game>.txt), missing and damaged movies (_movie).
  if(RTS_FFMPEG_VIDEO)
   foreach(intro play skip damaged)
    set(name native_retail_${game}_w3d_intro)
    set(intro_env "RTS_W3D_INTRO=${intro}")
    set(intro_ambient "${rts_w3d_client_env}")
    if(NOT intro STREQUAL "play")
     set(name native_retail_${game}_w3d_intro_${intro})
    endif()
    if(intro STREQUAL "skip" AND RTS_BUILD_OPENAL_AUDIO)
     list(APPEND intro_env "RTS_NATIVE_AUDIO=openal")
     list(APPEND intro_ambient "ALSOFT_DRIVERS=null")
    endif()
    add_test(NAME ${name}
     COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
      ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_intro_${intro} init --frames 1)
    set_tests_properties(${name} PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77 LABELS retail
     ENVIRONMENT "${intro_ambient}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}|movie: FAIL")
    rts_w3d_test_env(${name} ${intro_env} RTS_NATIVE_VIDEO_LOG=1)
   endforeach()
   add_test(NAME native_retail_${game}_w3d_movie
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_movie init --frames 300)
   set_tests_properties(native_retail_${game}_w3d_movie PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}|movie: FAIL")
   rts_w3d_test_env(native_retail_${game}_w3d_movie RTS_W3D_MOVIE=window RTS_NATIVE_VIDEO_LOG=1
    "RTS_W3D_MOVIE_GRID=${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_movie_grid_${game}.txt")
  endif()
  # The same as a new install on a GPU (batch 41b, the review of batch 41:
  # every test runs on llvmpipe, so the native detail level's High branch
  # never ran): the shim's adapter names an NVIDIA GPU's renderer
  # (RTS_W3D_TEST_GPU_RENDERER, a hook of the test driver's only) and the CPU
  # clock is measured as 0 (Zero Hour: what cpudetect gives on arm64) or
  # 1200 MHz (Generals: a low base clock, under every High preset's); the
  # level must be High, the shell map on (checkMenu), the whole menu run at
  # High on llvmpipe.
  if(game STREQUAL "zh")
   set(rts_test_clock 0)
  else()
   set(rts_test_clock 1200)
  endif()
  set(rts_test_gpu "RTS_W3D_TEST_GPU_RENDERER=NVIDIA GeForce RTX 3090/PCIe/SSE2")
  add_test(NAME native_retail_${game}_w3d_menu_gpu
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_menu_gpu init --frames 300)
  set_tests_properties(native_retail_${game}_w3d_menu_gpu PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
  rts_w3d_test_env(native_retail_${game}_w3d_menu_gpu "${rts_test_gpu}" RTS_W3D_TEST_CPU_MHZ=${rts_test_clock})
  # The detail level over many CPUs (batch 41c, the review of 41b: CPUs
  # cpudetect classes by its low model nibble kept their measured clock, so
  # an Alder Lake or Sandy Bridge with a TSC under 1316 MHz got Low on a GPU):
  # after the init mode's frames, each signature below classed by the
  # cpudetect shadow's test hook (vendor, CPUID leaf 1's EAX, the class
  # cpudetect must give), then GameLOD's recommendation for a new install
  # with clocks 0 to 2400 MHz and the measured one, on a GPU's renderer and
  # on llvmpipe (Headless/w3d_input.cpp, checkDetailSweep). Intel family 6
  # models ending in 7, A or B classed as Pentium III: 0x90672 Alder Lake-S,
  # 0xB06A2 Raptor Lake-P, 0xA06A4 Meteor Lake, 0x606A6 Ice Lake-SP,
  # 0x206A7 Sandy Bridge, 0x306A9 Ivy Bridge, 0xB0671 Raptor Lake-S;
  # base family 0xF as Pentium 4: 0xF43 Prescott (64-bit); unclassified:
  # 0x506E3 Skylake, 0x906EA Coffee Lake, 0x806C1 Tiger Lake, 0xB06F2,
  # 0xC0662, 0x306C3 Haswell; AMD: 0xA20F12 Zen 3, 0xB40F40 Zen 5 (family
  # 0xF and later: unclassified), 0x681 an Athlon (K7).
  set(rts_detail_cpus GenuineIntel:0x90672:P3 GenuineIntel:0xB06A2:P3 GenuineIntel:0xA06A4:P3 GenuineIntel:0x606A6:P3
   GenuineIntel:0x206A7:P3 GenuineIntel:0x306A9:P3 GenuineIntel:0xB0671:P3 GenuineIntel:0xF43:P4 GenuineIntel:0x506E3:XX
   GenuineIntel:0x906EA:XX GenuineIntel:0x806C1:XX GenuineIntel:0xB06F2:XX GenuineIntel:0xC0662:XX GenuineIntel:0x306C3:XX
   AuthenticAMD:0xA20F12:XX AuthenticAMD:0xB40F40:XX AuthenticAMD:0x681:K7)
  string(REPLACE ";" "," rts_detail_cpus "${rts_detail_cpus}")
  add_test(NAME native_retail_${game}_w3d_detail_cpus
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_detail_cpus init --frames 2)
  set_tests_properties(native_retail_${game}_w3d_detail_cpus PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
  rts_w3d_test_env(native_retail_${game}_w3d_detail_cpus RTS_W3D_DETAIL_SWEEP=${rts_detail_cpus})
  # From the main menu into a skirmish and out again (batch 39;
  # Headless/w3d_match.cpp, checkMatch): the init mode, then SOLO PLAY,
  # SKIRMISH, the setup's factions, start positions and seed (batch 39b: one
  # test per faction of the human, each against a fixed AI faction, so a run
  # is the same every time), START, the map loaded, a structure ordered by
  # the dozer's command card, placed, built, a unit trained, the dozer moved
  # (each proved by the new objects' IDs, builder and producer, and the unit's
  # approach to the clicked point), logic frames played (5400, three minutes,
  # for the first; 1800 for the others), the GL device's report, the
  # in-game menu's EXIT GAME, the score screen, the main menu's EXIT GAME,
  # all by pushed SDL events at the engine's windows. The leaks are the GL
  # stack's only (render_backend_gl.lsan.supp; the engine's two are the
  # campaign's).
  foreach(variant usa china gla)
   if(variant STREQUAL "usa")
    set(match_env "RTS_W3D_MATCH_FACTIONS=USA,China" "RTS_W3D_MATCH_STARTS=0,1" "RTS_W3D_MATCH_SEED=1001" "RTS_W3D_MATCH_LOGIC_FRAMES=5400")
   elseif(variant STREQUAL "china")
    set(match_env "RTS_W3D_MATCH_FACTIONS=China,GLA" "RTS_W3D_MATCH_STARTS=1,0" "RTS_W3D_MATCH_SEED=1002" "RTS_W3D_MATCH_LOGIC_FRAMES=1800")
   else()
    set(match_env "RTS_W3D_MATCH_FACTIONS=GLA,USA" "RTS_W3D_MATCH_STARTS=0,1" "RTS_W3D_MATCH_SEED=1003" "RTS_W3D_MATCH_LOGIC_FRAMES=1800")
   endif()
   add_test(NAME native_retail_${game}_w3d_match_${variant}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match_${variant} init --frames 300)
   set_tests_properties(native_retail_${game}_w3d_match_${variant} PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
   rts_w3d_test_env(native_retail_${game}_w3d_match_${variant} RTS_W3D_MATCH=skirmish ${match_env})
  endforeach()
  # A skirmish at High detail (batch 41b, the review: the shadow volumes,
  # drawn from High up, cast every caster to HLodClass, two downcasts UBSan
  # reports; W3DVolumetricShadow.cpp's native shadow fixes them): the USA
  # match of 1800 logic frames, High as a new install on a GPU gets it (the
  # hooks above), the level checked (RTS_W3D_MATCH_DETAIL); clean under the
  # sanitizers like the others.
  add_test(NAME native_retail_${game}_w3d_match_high
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match_high init --frames 300)
  set_tests_properties(native_retail_${game}_w3d_match_high PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
  rts_w3d_test_env(native_retail_${game}_w3d_match_high RTS_W3D_MATCH=skirmish RTS_W3D_MATCH_FACTIONS=USA,China RTS_W3D_MATCH_STARTS=0,1
   RTS_W3D_MATCH_SEED=1001 RTS_W3D_MATCH_LOGIC_FRAMES=1800 "${rts_test_gpu}" RTS_W3D_MATCH_DETAIL=High)
  if(game STREQUAL "zh")
   # The setup's own random factions, start positions and seed (a smoke run:
   # every check holds for any of them), 900 logic frames.
   add_test(NAME native_retail_zh_w3d_match_random
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_w3d_engine>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_w3d_match_random init --frames 300)
   set_tests_properties(native_retail_zh_w3d_match_random PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
   rts_w3d_test_env(native_retail_zh_w3d_match_random RTS_W3D_MATCH=skirmish RTS_W3D_MATCH_LOGIC_FRAMES=900)
   # The click-dropping mutants (batch 39b, Astra's review): the USA match
   # with one click left out must fail that action's check (the test passes
   # when it names the check's failure): the dozer's selection, the
   # structure's placement, the unit's training, the move; and (batch 39c)
   # the human's faction changed after the setup's check: the game must be
   # seen to start as another faction.
   foreach(drop select place train move faction)
    if(drop STREQUAL "faction")
     set(killed "match: FAIL the game's local player plays USA")
    elseif(drop STREQUAL "select")
     set(killed "match: FAIL a left click on the dozer selects it alone")
    elseif(drop STREQUAL "place")
     set(killed "match: FAIL a click on the ground places a new")
    elseif(drop STREQUAL "train")
     set(killed "match: FAIL the click queues a")
    else()
     set(killed "match: FAIL the dozer moves toward the clicked point and reaches it")
    endif()
    add_test(NAME native_retail_zh_w3d_match_drop_${drop}
     COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_w3d_engine>
      ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_w3d_match_drop_${drop} init --frames 300)
    set_tests_properties(native_retail_zh_w3d_match_drop_${drop} PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
     ENVIRONMENT "${rts_w3d_client_env}" PASS_REGULAR_EXPRESSION "${killed}")
    rts_w3d_test_env(native_retail_zh_w3d_match_drop_${drop} RTS_W3D_MATCH=skirmish RTS_W3D_MATCH_FACTIONS=USA,China
     RTS_W3D_MATCH_STARTS=0,1 RTS_W3D_MATCH_SEED=1001 RTS_W3D_MATCH_DROP=${drop} RTS_W3D_MATCH_STOP_ON_FAILURE=1)
   endforeach()
   # Determinism (batch 39b, Astra's review; w3d_match_det.sh): the USA match
   # in lockstep (every click with logic paused, at a logic frame the
   # simulation decides), run three times: twice hidden as above, once shown,
   # in a 1024 x 768 window, with three client frames more per logic frame;
   # the logic CRCs and the commands' frames equal in all three.
   add_test(NAME native_retail_zh_w3d_match_deterministic
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/w3d_match_det.sh zh $<TARGET_FILE:native_w3d_engine>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_w3d_match_deterministic)
   set_tests_properties(native_retail_zh_w3d_match_deterministic PROPERTIES TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}|w3d_match_det.sh: FAIL")
   rts_w3d_test_env(native_retail_zh_w3d_match_deterministic RTS_W3D_MATCH=skirmish RTS_W3D_MATCH_FACTIONS=USA,China
    RTS_W3D_MATCH_STARTS=0,1 RTS_W3D_MATCH_SEED=1001 RTS_W3D_MATCH_LOGIC_FRAMES=1200 RTS_W3D_MATCH_LOCKSTEP=1)
  endif()
  # The match's own recording played by the headless engine (batch 40): the
  # same simulation without a renderer, so no CRC mismatch (before batch 40
  # the headless engine kept the ground the W3D engine flattens under a new
  # structure: two of three such Zero Hour recordings mismatched).
  add_test(NAME native_retail_${game}_w3d_match_replay
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_headless_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match_replay replay ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match_usa)
  set_tests_properties(native_retail_${game}_w3d_match_usa PROPERTIES FIXTURES_SETUP retail_${game}_w3d_match_replay)
  set_tests_properties(native_retail_${game}_w3d_match_replay PROPERTIES FIXTURES_REQUIRED retail_${game}_w3d_match_replay
   TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS retail FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
  # Windows-recorded replays played to their ends by both engines, every logic
  # CRC equal (batch 40; retail_engines_agree.sh): the headless engine is the
  # same simulation without a renderer. Each replay mismatches its Windows
  # recording at the first check; the two engines must not part afterwards
  # either. Zero Hour's 2v2v2 places a structure on uneven ground before
  # frame 100 and throws a terrorist off a combat bike at frame 5790 (animated
  # debris); Generals' 2v4 places a structure before frame 100. Not in
  # AddressSanitizer builds, as the Windows replay tests (gameengine.cmake).
  if(NOT RTS_BUILD_OPTION_ASAN)
   if(game STREQUAL "zh")
    set(rts_agree_dir ${CMAKE_CURRENT_SOURCE_DIR}/../../GeneralsReplays/GeneralsZH/1.04)
    set(rts_agree_replays "15-07-24_2v2v2_Emkill_haker_HardAI_HardAI_HardAI_HardAI.rep")
   else()
    set(rts_agree_dir ${CMAKE_CURRENT_SOURCE_DIR}/../../GeneralsReplays/Generals/1.08)
    set(rts_agree_replays "10-54-36_2v4_1_02_HardAI_HardAI_HardAI_HardAI.rep")
   endif()
   add_test(NAME native_retail_${game}_engines_agree
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_engines_agree.sh ${game} $<TARGET_FILE:native_headless_engine${suffix}>
     $<TARGET_FILE:native_w3d_engine${suffix}> ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_engines_agree ${rts_agree_dir} ${rts_agree_replays})
   set_tests_properties(native_retail_${game}_engines_agree PROPERTIES TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS "retail;long"
    ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "retail_engines_agree.sh: FAIL")
   rts_w3d_test_env(native_retail_${game}_engines_agree)
  endif()
  # Display modes (batch 43; Headless/w3d_display_modes.cpp, checkDisplay):
  # the driver's init mode without the shell map, the window shown on SDL's
  # offscreen driver (no display), the display's full-screen modes the
  # test's besides its 1024 x 768 desktop. Windowed (both games): the mode
  # list, 1024 x 768 by the options menu (OPTIONS, the resolution box, ACCEPT,
  # the confirmation), the layout and the frame at the new size (a grid,
  # Data/w3d_display[_generals]_1024x768.txt), Options.ini, a declined
  # change, full screen and back, bad requests. Zero Hour only (the same
  # device code): full screen from the start (a stored size that is no mode
  # kept in desktop full screen, its aspect kept or, _stretch, stretched), a
  # platform refusing full screen, unusable stored resolutions (batch 43b:
  # beyond the device's 4096 too, a display wider than it), the windowed
  # state's transitions (batch 43b: refused once, a refused leave, a leave
  # from outside, a failing reset, a display change).
  set(rts_display_env RTS_W3D_SHOWN_WINDOW=1 RTS_W3D_TEST_DISPLAY_MODES=800x600,1280x1024,1600x1200)
  set(rts_display_kinds windowed)
  if(game STREQUAL "zh")
   list(APPEND rts_display_kinds fullscreen fullscreen_stretch refused transitions stored_zero stored_huge stored_negative stored_4097
    stored_16384 stored_wide fullscreen_wide)
  endif()
  set(rts_side_note "has a side outside 320..4096 (the device's largest back buffer)")
  foreach(kind ${rts_display_kinds})
   set(kind_env RTS_W3D_DISPLAY=${kind})
   if(kind STREQUAL "windowed")
    list(APPEND kind_env RTS_W3D_DISPLAY_GRID=${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_display${suffix}_1024x768.txt)
   elseif(kind STREQUAL "fullscreen")
    list(APPEND kind_env "RTS_W3D_OPTIONS_INI=Resolution = 1000 700")
   elseif(kind STREQUAL "fullscreen_stretch")
    set(kind_env RTS_W3D_DISPLAY=fullscreen "RTS_W3D_OPTIONS_INI=Resolution = 1000 700" RTS_NATIVE_FULLSCREEN_SCALE=stretch)
   elseif(kind STREQUAL "refused")
    list(APPEND kind_env RTS_W3D_TEST_REFUSE_FULLSCREEN=1 RTS_NATIVE_FULLSCREEN=exclusive)
   elseif(kind STREQUAL "transitions")
    list(APPEND kind_env RTS_W3D_TEST_REFUSE_FULLSCREEN=once)
   elseif(kind STREQUAL "stored_wide")
    # A 5120 x 1440 display mode: listed at 4096 x 1152; the stored 5120 x
    # 1440 (windowed) replaced.
    set(kind_env RTS_W3D_DISPLAY=stored "RTS_W3D_OPTIONS_INI=Resolution = 5120 1440" RTS_W3D_DISPLAY_EXPECT=800x600
     RTS_W3D_TEST_DISPLAY_MODES=800x600,1280x1024,5120x1440
     "RTS_W3D_DISPLAY_EXPECT_LOG=the stored resolution 5120 x 1440 ${rts_side_note}: 800 x 600 instead"
     RTS_W3D_DISPLAY_EXPECT_MODES=800x600x32,1024x768x32,1280x1024x32,4096x1152x32)
   elseif(kind STREQUAL "fullscreen_wide")
    # A display whose only mode is wider than the device's limit (the desktop
    # 5120 x 1440, no full-screen mode), full screen with the stored 5120 x
    # 1440: its 4096 x 1152 (the engine's fallback over that list), never no
    # usable mode (W3DDisplay::init's ERROR_INVALID_D3D).
    set(kind_env RTS_W3D_DISPLAY=stored_fullscreen "RTS_W3D_OPTIONS_INI=Resolution = 5120 1440" RTS_W3D_DISPLAY_EXPECT=4096x1152
     RTS_W3D_TEST_DISPLAY_MODES= RTS_W3D_TEST_DESKTOP_MODE=5120x1440
     "RTS_W3D_DISPLAY_EXPECT_LOG=the stored resolution 5120 x 1440 ${rts_side_note}: 4096 x 1152 instead"
     RTS_W3D_DISPLAY_EXPECT_MODES=4096x1152x32)
   else()
    if(kind STREQUAL "stored_zero")
     set(stored "0 0")
    elseif(kind STREQUAL "stored_huge")
     set(stored "99999 99999")
    elseif(kind STREQUAL "stored_4097")
     set(stored "4097 600")
    elseif(kind STREQUAL "stored_16384")
     set(stored "16384 16384")
    else()
     set(stored "-5 -5")
    endif()
    string(REPLACE " " " x " stored_x "${stored}")
    set(kind_env RTS_W3D_DISPLAY=stored "RTS_W3D_OPTIONS_INI=Resolution = ${stored}" RTS_W3D_DISPLAY_EXPECT=800x600
     "RTS_W3D_DISPLAY_EXPECT_LOG=the stored resolution ${stored_x} ${rts_side_note}: 800 x 600 instead")
   endif()
   add_test(NAME native_retail_${game}_w3d_display_${kind}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_display_${kind} init --frames 300)
   set_tests_properties(native_retail_${game}_w3d_display_${kind} PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
   rts_w3d_test_env(native_retail_${game}_w3d_display_${kind} ${rts_display_env} ${kind_env})
  endforeach()
  # The same with a stored resolution larger than the window (batch 39: the
  # user's 2560 x 1440 in Options.ini, the window 800 x 600: the back buffer
  # stretched over it, the clicks scaled by SDL3Mouse, batch 38b): into the
  # skirmish and out, 300 logic frames. Zero Hour only (the same device code).
  if(game STREQUAL "zh")
   add_test(NAME native_retail_${game}_w3d_match_stretched
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match_stretched init --frames 300)
   set_tests_properties(native_retail_${game}_w3d_match_stretched PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
   rts_w3d_test_env(native_retail_${game}_w3d_match_stretched RTS_W3D_MATCH=skirmish RTS_W3D_MATCH_LOGIC_FRAMES=300
    RTS_W3D_MATCH_WINDOW=800x600 "RTS_W3D_OPTIONS_INI=Resolution = 2560 1440" RTS_W3D_MATCH_FACTIONS=China,USA RTS_W3D_MATCH_STARTS=1,0
    RTS_W3D_MATCH_SEED=1004)
  endif()
  # The same into the USA campaign's first mission (SOLO PLAY, USA, MEDIUM;
  # no briefing movie natively), 1800 logic frames of its opening, then out.
  # The engine leak (Data/w3d_match.lsan.supp) is suppressed for these
  # tests only, and each expected exactly (lsan_expect.py with
  # Data/w3d_campaign_${game}.lsan.expect: the count and bytes LeakSanitizer
  # reports for each suppression; batch 39b, the review: a further leak of
  # the same kind cannot hide behind them). Builds without LeakSanitizer
  # report nothing and expect nothing (macOS' AddressSanitizer has none).
  set(rts_lsan_expect_args "")
  if(RTS_BUILD_OPTION_ASAN AND NOT APPLE)
   set(rts_lsan_expect_args ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_campaign_${game}.lsan.expect ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_match.lsan.supp)
  else()
   set(rts_lsan_expect_args none none)
  endif()
  add_test(NAME native_retail_${game}_w3d_campaign
   COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/lsan_expect.py ${rts_lsan_expect_args} --
    sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_campaign init --frames 300)
  set_tests_properties(native_retail_${game}_w3d_campaign PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "${rts_w3d_match_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}|lsan_expect.py: FAIL")
  rts_w3d_test_env(native_retail_${game}_w3d_campaign RTS_W3D_MATCH=campaign)
  # Save and load through the menus (batch 48; w3d_saveload.sh,
  # Headless/w3d_saveload.cpp): a skirmish and the first mission saved and
  # loaded by the player's clicks, a new process that loads their saves;
  # saves that cannot be written; a replay kept, played and deleted; and
  # (batch 51c) the headless engine loading them.
  add_test(NAME native_retail_${game}_w3d_saveload
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/w3d_saveload.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_saveload $<TARGET_FILE:native_headless_engine${suffix}>)
  set_tests_properties(native_retail_${game}_w3d_saveload PROPERTIES TIMEOUT 5400 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "${rts_w3d_saveload_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
  rts_w3d_test_env(native_retail_${game}_w3d_saveload)
  # And (batches 48b and 48c) the cache of the user's own maps.
  foreach(kind errors replay maps)
   add_test(NAME native_retail_${game}_w3d_saveload_${kind}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_saveload_${kind} init --frames 300)
   set_tests_properties(native_retail_${game}_w3d_saveload_${kind} PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_saveload_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
   rts_w3d_test_env(native_retail_${game}_w3d_saveload_${kind} RTS_W3D_SAVELOAD=${kind})
  endforeach()
  # LAN games (batch 49; lan_test.py, lan_net.py, Headless/w3d_lan.cpp): two
  # to four clients, each in a network namespace of its own on a bridge in a
  # private one (never the host's network), through the real menus:
  #   lobby       names and chat (non-ASCII), a game made, joined, set up, left
  #   match       two and three players with AIs at different frame rates, a
  #               network that delays, loses, doubles and reorders; each logic CRC
  #   games       allies, a beacon, chat, the quit menu, surrender, victory,
  #               the score screens, the lobby again, a second game
  #   drops       a frozen client, a vote, a killed one, the packet router gone
  #   transfer    a custom map (map.ini, preview, strings) to who lacks it
  #   direct      Direct Connect by address; the lobby's host gone
  #   addresses   several interfaces, none, the saved address (Network.ini)
  #   lobbies     the lobby's sockets: none for the broadcasts, an address lost
  #               with the lobby open, closed and opened again, two clients on
  #               one machine (batch 49b)
  #   inbox       lobby messages handled in the order they came (batch 49b)
  #   online      the Online button without a network
  #   mismatch    one client's logic made different: both are told
  #   hostile     datagrams and commands no client sends
  #   wire        the packets of a VC6 build (Data/lan_vc6_packets.json)
  #   builds      another build of the version: a Windows build's executable
  #               CRC and another native build let in with a warning in the
  #               chat (by slot: again for a later joiner, gone with the
  #               player), other game data refused, unknown executables
  #               refused (Generals) or let in with a stronger warning (Zero
  #               Hour), retail Generals 1.08's INI CRC let in; as guest, a
  #               Windows host asked again as each Windows build, refusals
  #               that answer nothing ignored; every lobby message zero past
  #               its fields (batch 52, 52b)
  #   orders      a player's orders at places and angles that are no numbers:
  #               every client carries them out and stays in step (not under
  #               assertions and UBSan, which the original's arithmetic on
  #               such numbers fails)
  # (scenario "windows", a Windows build under Wine, is run by hand.) 77
  # without unprivileged user namespaces, ip or bwrap.
  set(rts_lan_lobby 900)
  set(rts_lan_match 1800)
  set(rts_lan_games 1800)
  set(rts_lan_drops 1800)
  set(rts_lan_transfer 1200)
  set(rts_lan_direct 1200)
  set(rts_lan_addresses 900)
  set(rts_lan_lobbies 1200)
  set(rts_lan_inbox 900)
  set(rts_lan_online 600)
  set(rts_lan_mismatch 900)
  set(rts_lan_hostile 1200)
  set(rts_lan_wire 900)
  set(rts_lan_builds 900)
  set(rts_lan_orders 1200)
  set(rts_lan_kinds lobby match games drops transfer direct addresses lobbies inbox online mismatch hostile wire builds long)
  if(NOT RTS_BUILD_OPTION_DEBUG AND NOT RTS_BUILD_OPTION_ASAN)
   list(APPEND rts_lan_kinds orders)
  endif()
  foreach(kind ${rts_lan_kinds})
   set(rts_lan_args ${kind})
   set(rts_lan_labels retail)
   if(kind STREQUAL "long")	# ten minutes of game time, the bad network, three players
    set(rts_lan_args match players=3 ai=2 bad=1 frames=18000)
    set(rts_lan_labels "retail;long")
    set(rts_lan_long 7200)
   elseif(kind STREQUAL "match")
    set(rts_lan_args match bad=1)
   endif()
   add_test(NAME native_retail_${game}_w3d_lan_${kind}
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/lan_test.py ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_lan ${rts_lan_args})
   set_tests_properties(native_retail_${game}_w3d_lan_${kind} PROPERTIES TIMEOUT ${rts_lan_${kind}} SKIP_RETURN_CODE 77 LABELS "${rts_lan_labels}"
    PROCESSORS 2 ENVIRONMENT "${rts_w3d_match_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}|lan: FAIL")
   if(RTS_BUILD_OPTION_ASAN AND RTS_NATIVE_TEST_TIMEOUT_SCALE EQUAL 1)	# (several slow clients that wait for each other)
    rts_w3d_test_env(native_retail_${game}_w3d_lan_${kind} RTS_W3D_TEST_TIME_SCALE=3)
   else()
    rts_w3d_test_env(native_retail_${game}_w3d_lan_${kind})
   endif()
  endforeach()
  # The playable client itself (Tests/Native/tools/native_client.sh): from the
  # install, read-only, user data in a scratch directory below the build
  # tree; 600 frames (the main menu), the engine's screenshot at frame 500,
  # then a close request: exit 0, the install unchanged, Options.ini and the
  # screenshot in the scratch user data. Hidden (SDL's offscreen driver,
  # llvmpipe); the _display variant shows the window on the session's
  # display (label display: ctest_matrix.sh runs it only with --display; 77
  # without a display).
  # glvnd picks the GPU vendor's EGL (NVIDIA's) even with
  # LIBGL_ALWAYS_SOFTWARE: the hidden run names Mesa's vendor file so it uses
  # llvmpipe on any machine (the frame tests' driver does the same itself).
  set(rts_mesa_egl_vendor "")
  foreach(vendor /usr/share/glvnd/egl_vendor.d/50_mesa.json /etc/glvnd/egl_vendor.d/50_mesa.json)
   if(rts_mesa_egl_vendor STREQUAL "" AND EXISTS ${vendor})
    set(rts_mesa_egl_vendor ";__EGL_VENDOR_LIBRARY_FILENAMES=${vendor}")
   endif()
  endforeach()
  # The client's fatal-signal report (batch 39, 39b; client_signal.sh): the
  # hidden client raises a signal or faults at frame 200: its report (the
  # si_code, raw return addresses, a backtrace) on stderr, the launcher's
  # "killed by signal" from the report's marker, status 128 + the signal;
  # exit=139 is an exit status, not a signal. SIGABRT and exit=139 in every
  # build; SIGSEGV raised, and (Zero Hour) a null write, an integer division
  # by zero, an illegal instruction and a stack overflow on a CreateThread
  # thread where no sanitizer handles faults itself.
  set(signals 6)
  if(game STREQUAL "zh")
   list(APPEND signals exit=139)
  endif()
  if(NOT RTS_BUILD_OPTION_ASAN AND NOT RTS_BUILD_OPTION_TSAN)
   list(APPEND signals 11)
   if(game STREQUAL "zh")
    list(APPEND signals segv fpe ill trap stack-thread)
   endif()
  endif()
  foreach(what ${signals})
   string(REPLACE "=" "" tag "${what}")
   string(REPLACE "-" "_" tag "${tag}")
   add_test(NAME native_retail_${game}_client_signal_${tag}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/client_signal.sh ${game} ${CMAKE_BINARY_DIR}
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_client_signal_${tag} ${what})
   set_tests_properties(native_retail_${game}_client_signal_${tag} PROPERTIES TIMEOUT 400 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env};LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe${rts_mesa_egl_vendor};RTS_TEST_PROCESSOR=${rts_test_processor}"
    FAIL_REGULAR_EXPRESSION "client_signal.sh: FAIL|runtime error|AddressSanitizer|LeakSanitizer")
  endforeach()
  set(rts_client_variants hidden display)
  if(game STREQUAL "zh")
   list(APPEND rts_client_variants fullscreen)	# (batch 43: the launcher's --fullscreen, hidden)
  endif()
  foreach(variant ${rts_client_variants})
   set(name native_retail_${game}_client)
   set(labels retail)
   set(env "${rts_w3d_client_env};LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe${rts_mesa_egl_vendor}")
   if(variant STREQUAL "display")
    set(name native_retail_${game}_client_display)
    set(labels "retail;display")
    set(env "${rts_w3d_client_env}")
   elseif(variant STREQUAL "fullscreen")
    set(name native_retail_${game}_client_fullscreen)
   endif()
   # Zero Hour's hidden run with the OpenAL Soft manager (its null backend)
   # where the build has it.
   set(audio "")
   if(game STREQUAL "zh" AND variant STREQUAL "hidden" AND RTS_BUILD_OPENAL_AUDIO)
    set(audio openal)
    set(env "${env};ALSOFT_DRIVERS=null")
   endif()
   add_test(NAME ${name}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/client_smoke.sh ${game} ${variant} ${CMAKE_BINARY_DIR}
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_client_${variant} ${audio})
   set_tests_properties(${name} PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS "${labels}" ENVIRONMENT "${env}"
    FAIL_REGULAR_EXPRESSION "client_smoke.sh: FAIL|runtime error|AddressSanitizer|LeakSanitizer")
  endforeach()
  # The intro through the launcher (batch 42): the client as a player starts
  # it (no -nologo), hidden, the movies' sound on OpenAL Soft's null backend,
  # to the main menu after both movies (client_smoke.sh's "intro").
  if(RTS_FFMPEG_VIDEO AND RTS_BUILD_OPENAL_AUDIO)
   add_test(NAME native_retail_${game}_client_intro
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/client_smoke.sh ${game} hidden ${CMAKE_BINARY_DIR}
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_client_intro intro)
   set_tests_properties(native_retail_${game}_client_intro PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env};LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe${rts_mesa_egl_vendor};ALSOFT_DRIVERS=null"
    FAIL_REGULAR_EXPRESSION "client_smoke.sh: FAIL|runtime error|AddressSanitizer|LeakSanitizer")
  endif()
 endforeach()
 # Without a GL window (SDL's dummy video driver) the client skips cleanly:
 # exit 77, not an abort in the exit-time destructors (134 before batch 37b).
 add_test(NAME native_retail_zh_w3d_frame_no_gl
  COMMAND sh -c "\"$@\"; status=$?; echo \"w3d_frame_no_gl: exit $status\"; test $status -eq 77" sh
   sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_w3d_engine>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_w3d_frame_no_gl skirmish ${rts_retail_map} 1)
 set_tests_properties(native_retail_zh_w3d_frame_no_gl PROPERTIES TIMEOUT 300 LABELS retail
  ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;${rts_w3d_client_env}"
  FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
 rts_w3d_test_env(native_retail_zh_w3d_frame_no_gl RTS_W3D_ANY_DRIVER=1)
 # The shroud pin's conditions (engine_main.cpp, shroudPinAllows; batch 39c,
 # the review of 39b: no run raises its message in the states it must
 # refuse), each changed alone; no data, every build type.
 foreach(game ${rts_w3d_games})
  if(game STREQUAL "zh")
   set(suffix "")
  else()
   set(suffix "_generals")
  endif()
  add_test(NAME native_${game}_w3d_engine_pin_selftest COMMAND native_w3d_engine${suffix} --pin-self-test)
  set_tests_properties(native_${game}_w3d_engine_pin_selftest PROPERTIES TIMEOUT 60
   FAIL_REGULAR_EXPRESSION "engine: FAIL|runtime error|AddressSanitizer|LeakSanitizer"
   PASS_REGULAR_EXPRESSION "engine: PASS the shroud pin's self-test")
  rts_w3d_test_env(native_${game}_w3d_engine_pin_selftest)
 endforeach()
 # The pinning itself (batch 39c, the review of 39b): every variable the W3D
 # engine can read pinned by every test that runs it (tools/w3d_env_pinned.py
 # over the sources and ctest's test list), and a run with RTS_W3D_ANY_DRIVER,
 # SDL_VIDEO_DRIVER=dummy and GALLIUM_DRIVER=softpipe exported as from a
 # shell still on SDL's offscreen driver and llvmpipe (w3d_env_pinned.sh).
 add_test(NAME native_w3d_env_pinned COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/w3d_env_pinned.py
  ${PROJECT_SOURCE_DIR} ${CMAKE_BINARY_DIR} ${CMAKE_CTEST_COMMAND})
 set_tests_properties(native_w3d_env_pinned PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "w3d_env_pinned.py: FAIL")
 add_test(NAME native_retail_zh_w3d_env_pinned
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/w3d_env_pinned.sh zh $<TARGET_FILE:native_w3d_engine>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_w3d_env_pinned)
 set_tests_properties(native_retail_zh_w3d_env_pinned PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
  ENVIRONMENT "RTS_W3D_ANY_DRIVER=1;SDL_VIDEO_DRIVER=dummy;GALLIUM_DRIVER=softpipe;${rts_w3d_client_env}"
  FAIL_REGULAR_EXPRESSION "${rts_retail_fail}|w3d_env_pinned.sh: FAIL")
 rts_w3d_test_env(native_retail_zh_w3d_env_pinned RTS_W3D_SHOWN_WINDOW=1
  "RTS_W3D_FRAME_REFERENCE=${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_frame_reference_300.txt")
endif()
