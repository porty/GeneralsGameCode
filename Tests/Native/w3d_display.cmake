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
 # The menu-to-match runs' leak suppressions: the GL stack's and two engine
 # leaks (Data/w3d_match.lsan.supp), one file (LeakSanitizer reads one).
 file(READ ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp rts_lsan_gl)
 file(READ ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_match.lsan.supp rts_lsan_match)
 file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/lsan_w3d_match_all.supp CONTENT "${rts_lsan_gl}${rts_lsan_match}" @ONLY)
 set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp
  ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_match.lsan.supp)
 set(rts_w3d_match_env "UBSAN_OPTIONS=print_stacktrace=1:suppressions=${CMAKE_CURRENT_BINARY_DIR}/ubsan_w3d_client_all.supp;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_BINARY_DIR}/lsan_w3d_match_all.supp:print_suppressions=0")
 set(rts_w3d_client_env "UBSAN_OPTIONS=print_stacktrace=1:suppressions=${CMAKE_CURRENT_BINARY_DIR}/ubsan_w3d_client_all.supp;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0")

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
  add_library(native_w3d_device_${game} OBJECT ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeGameEngine.cpp
   ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeMouse.cpp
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
  add_executable(native_w3d_engine${suffix} Headless/engine_main.cpp Headless/w3d_frame.cpp Headless/w3d_input.cpp Headless/w3d_match.cpp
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
   "$<LINK_GROUP:RESCAN,${p}_gameenginedevice,${p}_ww3d2>" rts_d3d8_shim_gl ${rts_native_engine_link_libraries})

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
  # (Exported symbols: the fatal-signal report's backtrace names functions.)
  set_target_properties(native_client_${game} PROPERTIES OUTPUT_NAME ${client_name} ENABLE_EXPORTS ON)
  target_link_libraries(native_client_${game} PRIVATE native_w3d_device_${game} native_w3d_platform_${game}
   "$<LINK_GROUP:RESCAN,${p}_gameenginedevice,${p}_ww3d2>" rts_d3d8_shim_gl ${rts_native_engine_link_libraries})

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
   set(extra_env "RTS_W3D_MINIMIZE_AT=600;")
   if(NOT frames EQUAL 1500)
    set(name native_retail_${game}_w3d_frame_${frames})
    # The 300-frame run's window is shown (SDL's offscreen driver: nothing on
    # a display), focused from its creation as the client's: checkInput's
    # focused path (the engine active from the start, the quit menu).
    set(extra_env "RTS_W3D_SHOWN_WINDOW=1;")
   endif()
   add_test(NAME ${name}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_frame_${frames} skirmish ${rts_retail_map} ${frames}
     --crc-reference ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_skirmish)
   set_tests_properties(${name} PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
    FIXTURES_REQUIRED retail_${game}_skirmish_crcs
    ENVIRONMENT "${extra_env}RTS_W3D_FRAME_REFERENCE=${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_frame_reference${suffix}_${frames}.txt;${rts_w3d_client_env}"
    FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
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
  # From the main menu into a skirmish and out again (batch 39;
  # Headless/w3d_match.cpp, checkMatch): the init mode, then SOLO PLAY,
  # SKIRMISH, START, the map loaded, a structure ordered by the dozer's
  # command card, placed, built, a unit trained, the dozer moved, 5400 logic
  # frames in all (three minutes of game time), the GL device's report, the in-game menu's EXIT GAME, the score screen, the main
  # menu's EXIT GAME, all by pushed SDL events at the engine's windows.
  add_test(NAME native_retail_${game}_w3d_match
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match init --frames 300)
  set_tests_properties(native_retail_${game}_w3d_match PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "RTS_W3D_MATCH=skirmish;${rts_w3d_match_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
  # The match's own recording played by the headless engine (batch 40): the
  # same simulation without a renderer, so no CRC mismatch (before batch 40
  # the headless engine kept the ground the W3D engine flattens under a new
  # structure: two of three such Zero Hour recordings mismatched).
  add_test(NAME native_retail_${game}_w3d_match_replay
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_headless_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match_replay replay ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match)
  set_tests_properties(native_retail_${game}_w3d_match PROPERTIES FIXTURES_SETUP retail_${game}_w3d_match_replay)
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
  endif()
  # The same with a stored resolution larger than the window (batch 39: the
  # user's 2560 x 1440 in Options.ini, the window 800 x 600: the back buffer
  # stretched over it, the clicks scaled by SDL3Mouse, batch 38b): into the
  # skirmish and out, 300 logic frames. Zero Hour only (the same device code).
  if(game STREQUAL "zh")
   add_test(NAME native_retail_${game}_w3d_match_stretched
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_match_stretched init --frames 300)
   set_tests_properties(native_retail_${game}_w3d_match_stretched PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "RTS_W3D_MATCH=skirmish;RTS_W3D_MATCH_LOGIC_FRAMES=300;RTS_W3D_MATCH_WINDOW=800x600;RTS_W3D_OPTIONS_INI=Resolution = 2560 1440;${rts_w3d_match_env}"
    FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
  endif()
  # The same into the USA campaign's first mission (SOLO PLAY, USA, MEDIUM;
  # no briefing movie natively), 1800 logic frames of its opening, then out.
  add_test(NAME native_retail_${game}_w3d_campaign
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh ${game} $<TARGET_FILE:native_w3d_engine${suffix}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_w3d_campaign init --frames 300)
  set_tests_properties(native_retail_${game}_w3d_campaign PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "RTS_W3D_MATCH=campaign;${rts_w3d_match_env}" FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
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
  # The client's fatal-signal report (batch 39; client_signal.sh): the hidden
  # client raises a signal at frame 200: its report and backtrace on stderr,
  # the launcher's "died of signal", status 128 + the signal. SIGABRT in every
  # build; SIGSEGV where no sanitizer reports faults itself.
  set(signals 6)
  if(NOT RTS_BUILD_OPTION_ASAN AND NOT RTS_BUILD_OPTION_TSAN)
   list(APPEND signals 11)
  endif()
  foreach(sig ${signals})
   add_test(NAME native_retail_${game}_client_signal_${sig}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/client_signal.sh ${game} ${CMAKE_BINARY_DIR}
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_client_signal_${sig} ${sig})
   set_tests_properties(native_retail_${game}_client_signal_${sig} PROPERTIES TIMEOUT 400 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_w3d_client_env};LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe${rts_mesa_egl_vendor}"
    FAIL_REGULAR_EXPRESSION "client_signal.sh: FAIL|runtime error|AddressSanitizer|LeakSanitizer")
  endforeach()
  foreach(variant hidden display)
   set(name native_retail_${game}_client)
   set(labels retail)
   set(env "${rts_w3d_client_env};LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe${rts_mesa_egl_vendor}")
   if(variant STREQUAL "display")
    set(name native_retail_${game}_client_display)
    set(labels "retail;display")
    set(env "${rts_w3d_client_env}")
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
 endforeach()
 # Without a GL window (SDL's dummy video driver) the client skips cleanly:
 # exit 77, not an abort in the exit-time destructors (134 before batch 37b).
 add_test(NAME native_retail_zh_w3d_frame_no_gl
  COMMAND sh -c "\"$@\"; status=$?; echo \"w3d_frame_no_gl: exit $status\"; test $status -eq 77" sh
   sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_w3d_engine>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_w3d_frame_no_gl skirmish ${rts_retail_map} 1)
 set_tests_properties(native_retail_zh_w3d_frame_no_gl PROPERTIES TIMEOUT 300 LABELS retail
  ENVIRONMENT "RTS_W3D_ANY_DRIVER=1;SDL_VIDEO_DRIVER=dummy;${rts_w3d_client_env}"
  FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
endif()
