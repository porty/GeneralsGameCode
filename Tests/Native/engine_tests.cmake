# Tests of production engine units over the native engine library (native_engine:
# every z_gameengine object and the headless device layer, gameengine.cmake).
# Until batch 12 these linked "startup slices", subsets of the engine sources with
# headless registries and stand-ins for the owners a slice did not include
# (Headless/unported/); each test now links the engine itself, so a test sees
# the production INI block table, module and function registries and owners.
#
# The INI reader tests (startup_ini, xfer_crc, factories) parse their own block
# types: each defines findINIBlockParse, the only symbol of the engine's
# INIBlockTable.cpp, so that archive member is not linked into them.

function(rts_native_engine_test target)
 rts_native_like_gameengine(${target})
 target_link_libraries(${target} PRIVATE native_headless_startup native_engine)
endfunction()

# The step-by-step WinMain/GameEngine::init helper (Headless/headless_startup.cpp)
# shared by the tests and native_headless_main.
add_library(native_headless_startup STATIC Headless/headless_startup.cpp)
rts_native_like_gameengine(native_headless_startup)
target_include_directories(native_headless_startup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(native_headless_startup PUBLIC native_engine)

# Strings, name keys and the allocator (WinMain's memory setup).
add_executable(native_startup_strings_test startup_strings.cpp)
rts_native_engine_test(native_startup_strings_test)
add_test(NAME native_startup_strings COMMAND native_startup_strings_test)

# WorkerProcess.cpp (replay simulation workers, posix_spawn).
add_executable(native_worker_process_test worker_process.cpp)
rts_native_engine_test(native_worker_process_test)
add_test(NAME native_worker_process COMMAND native_worker_process_test)
set_tests_properties(native_worker_process PROPERTIES TIMEOUT 30)

# udp.cpp natively over Utility/socket_compat.h, on the loopback interface.
add_executable(native_udp_loopback_test udp_loopback.cpp)
rts_native_engine_test(native_udp_loopback_test)
add_test(NAME native_udp_loopback COMMAND native_udp_loopback_test)
set_tests_properties(native_udp_loopback PROPERTIES TIMEOUT 30)
# The LAN lobby's broadcast receiver on two networks, macOS's kind too (batch 53c; Linux: private network namespaces).
add_executable(native_broadcast_receiver_test broadcast_receiver.cpp ${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/GameNetwork/NativeSocket.cpp)
target_include_directories(native_broadcast_receiver_test PRIVATE ${PROJECT_SOURCE_DIR}/Core/GameEngine/Include)
add_test(NAME native_broadcast_receiver
 COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/broadcast_receiver.py $<TARGET_FILE:native_broadcast_receiver_test>)
set_tests_properties(native_broadcast_receiver PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77
 FAIL_REGULAR_EXPRESSION "broadcast_receiver: .*FAIL|runtime error|AddressSanitizer")

# WWDownload FTP.cpp (z_wwdownload, the game's own object): the non-blocking
# connect of Cftp::ConnectToServer against a loopback server.
add_executable(native_ftp_connect_test ftp_connect.cpp)
target_include_directories(native_ftp_connect_test PRIVATE ../../Core/Libraries/Source/WWVegas)
target_link_libraries(native_ftp_connect_test PRIVATE z_wwdownload deps_utility Threads::Threads ${CMAKE_DL_LIBS})
add_test(NAME native_ftp_connect COMMAND native_ftp_connect_test)
set_tests_properties(native_ftp_connect PROPERTIES TIMEOUT 30)

# The file systems: FileSystem, the Std local and BIG archive back ends.
add_executable(native_startup_filesystem_test startup_filesystem.cpp)
rts_native_engine_test(native_startup_filesystem_test)
add_test(NAME native_startup_filesystem COMMAND native_startup_filesystem_test)
set_tests_properties(native_startup_filesystem PROPERTIES TIMEOUT 30)

# Native paths in the startup units: per-user instance lock, nested user data
# folder, Windows-style -mod paths.
add_executable(native_startup_paths_test startup_paths.cpp)
rts_native_engine_test(native_startup_paths_test)
add_test(NAME native_startup_paths COMMAND native_startup_paths_test)
set_tests_properties(native_startup_paths PROPERTIES TIMEOUT 30)

# WinMain and GameEngine::init step by step (native_headless_engine runs the
# whole GameEngine::init): the instance lock, the INI CRC over the startup INI,
# the pool report and the no-assets failure.
add_executable(native_headless_main Headless/headless_main.cpp)
rts_native_engine_test(native_headless_main)
add_test(NAME native_headless_main_selftest COMMAND native_headless_main --selftest)
# Without Zero Hour data the entry must fail rather than report a started engine.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/headless_empty_root)
add_test(NAME native_headless_main_no_assets
 COMMAND native_headless_main --root ${CMAKE_CURRENT_BINARY_DIR}/headless_empty_root)
set_tests_properties(native_headless_main_no_assets PROPERTIES WILL_FAIL TRUE)
# GlobalData creates its user data folder (~/.local/share/...); keep it in the build tree.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/headless_user_data)
set_tests_properties(native_headless_main_no_assets PROPERTIES
 ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/headless_user_data;HOME=${CMAKE_CURRENT_BINARY_DIR}/headless_user_data")
# The production pool usage report (peak/unused KB per pool) at native object sizes.
add_test(NAME native_headless_main_pool_report
 COMMAND native_headless_main --selftest --pool-report ${CMAKE_CURRENT_BINARY_DIR}/headless_pool_usage)
# A second concurrent client: refused as a single-instance client (WinMain's
# bail-out), allowed as a multi-instance one (-replay selects it and skips the
# primary instance, so the run is instance 2).
add_test(NAME native_headless_main_second_instance COMMAND native_headless_main --hold-instance --selftest)
set_tests_properties(native_headless_main_second_instance PROPERTIES
 PASS_REGULAR_EXPRESSION "WinMain: client instance +failed: another instance is running"
 FAIL_REGULAR_EXPRESSION "runtime error|AddressSanitizer|LeakSanitizer|unexpected assertion")
add_test(NAME native_headless_main_multi_instance
 COMMAND native_headless_main --hold-instance --selftest -replay NoSuchReplay.rep)
set_tests_properties(native_headless_main_multi_instance PROPERTIES PASS_REGULAR_EXPRESSION "instance 2 \\(multi-instance\\)")
set_tests_properties(native_headless_main_multi_instance PROPERTIES FAIL_REGULAR_EXPRESSION "selftest failed|unexpected assertion|runtime error|AddressSanitizer|LeakSanitizer")
# Each run takes the per-user instance lock: give every test its own lock
# directory so parallel runs (and a game running on the host) do not collide.
foreach(test native_headless_main_selftest native_headless_main_no_assets native_headless_main_pool_report
  native_headless_main_second_instance native_headless_main_multi_instance)
 file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/instance_lock/${test})
 set_property(TEST ${test} APPEND PROPERTY ENVIRONMENT "XDG_RUNTIME_DIR=${CMAKE_CURRENT_BINARY_DIR}/instance_lock/${test}")
 set_property(TEST ${test} PROPERTY TIMEOUT 30)
endforeach()

# The INI reader over test block types (its own findINIBlockParse).
add_executable(native_startup_ini_test startup_ini.cpp)
rts_native_engine_test(native_startup_ini_test)
add_test(NAME native_startup_ini COMMAND native_startup_ini_test)
set_tests_properties(native_startup_ini PROPERTIES TIMEOUT 30)

# The same reader with Real parsed by the legacy sscanf path, which INI.cpp selects
# where floating point std::from_chars is unavailable (libc++ before LLVM 20,
# Apple deployment targets), so both paths run on every host: this executable
# compiles its own INI.cpp, so the engine archive's is not linked.
add_executable(native_startup_ini_float_fallback_test startup_ini.cpp ../../Core/GameEngine/Source/Common/INI/INI.cpp)
rts_native_engine_test(native_startup_ini_float_fallback_test)
set_source_files_properties(../../Core/GameEngine/Source/Common/INI/INI.cpp TARGET_DIRECTORY native_startup_ini_float_fallback_test
 PROPERTIES COMPILE_DEFINITIONS USE_STD_FROM_CHARS_FLOAT_PARSING=0)
add_test(NAME native_startup_ini_float_fallback COMMAND native_startup_ini_float_fallback_test)
set_tests_properties(native_startup_ini_float_fallback PROPERTIES TIMEOUT 30)

# XferCRC, Xfer and the INI line CRC against the Windows reference captured from
# the original code (Reference/reference.sh regenerates it).
add_executable(native_xfer_crc_test xfer_crc.cpp)
rts_native_engine_test(native_xfer_crc_test)
add_test(NAME native_xfer_crc
 COMMAND native_xfer_crc_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/xfer_crc_windows.txt)
set_tests_properties(native_xfer_crc PROPERTIES TIMEOUT 30)

# The INI CRC as retail Generals 1.08 computes it (Common/NativeINIRetailCRC.h,
# batches 52b, 52c): nativeINIRetailLineText and INI::readLine's native shadow
# against the original Generals reader (9be5485a4^, copied in the test), fixed
# lines and files and random files through INI::load.
add_executable(native_ini_retail_crc_test ini_retail_crc.cpp)
rts_native_engine_test(native_ini_retail_crc_test)
add_test(NAME native_ini_retail_crc COMMAND native_ini_retail_crc_test)
# ("FAIL " with its space: in builds with assertions the engine's log prints the
# reader's own assertions, which the test meets on purpose, as "ASSERTION FAILURE".)
set_tests_properties(native_ini_retail_crc PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL |FAILED|runtime error|AddressSanitizer|LeakSanitizer")

# The CRC word dump's files (Common/CRCWordDump.h, CRCWordDump.cpp; batch 27):
# links planted at a dump's name are not written through, a second dump of a
# frame does not overwrite the first, RTS_CRC_DUMP_FRAME is parsed strictly,
# failures are reported. Runs in every tree, the sanitizer ones included.
add_executable(native_crc_word_dump_test crc_word_dump.cpp)
rts_native_engine_test(native_crc_word_dump_test)
add_test(NAME native_crc_word_dump
 COMMAND native_crc_word_dump_test ${CMAKE_CURRENT_BINARY_DIR}/crc_word_dump)
set_tests_properties(native_crc_word_dump PROPERTIES TIMEOUT 30
 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer")

# RandomValue.cpp (InitRandom, the logic/client/audio streams) against the
# Windows reference of the original generator (Reference/reference.sh).
add_executable(native_random_value_test random_value.cpp)
rts_native_engine_test(native_random_value_test)
add_test(NAME native_random_value
 COMMAND native_random_value_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/random_windows.txt)
# Logic draws with lo > hi keep the original (out of range) values; debug builds
# assert on them as caller errors, so this test logs assertions instead.
set_tests_properties(native_random_value PROPERTIES TIMEOUT 30 ENVIRONMENT RTS_ASSERT_POLICY=log)

# WideChar wire formats (WideCharWire.h, NetPacketStructs.h string helpers)
# against the Windows reference of the original bytes (Reference/reference.sh).
add_executable(native_wide_char_wire_test wide_char_wire.cpp)
rts_native_engine_test(native_wide_char_wire_test)
add_test(NAME native_wide_char_wire
 COMMAND native_wide_char_wire_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/wide_wire_windows.txt)
set_tests_properties(native_wide_char_wire PROPERTIES TIMEOUT 30)

# Wide text over a 4-byte wchar_t (batch 39b): UnicodeString::nextToken's
# copy and LocalFile's wide-character reads and writes against Windows' bytes
# (native shadows of UnicodeString.cpp and LocalFile.cpp).
add_executable(native_wide_text_test wide_text.cpp)
rts_native_engine_test(native_wide_text_test)
add_test(NAME native_wide_text COMMAND native_wide_text_test)
set_tests_properties(native_wide_text PROPERTIES TIMEOUT 30 FAIL_REGULAR_EXPRESSION "FAIL")

# The player block over synthetic side and team dictionaries and INI player templates.
add_executable(native_players_test players.cpp)
rts_native_engine_test(native_players_test)
add_test(NAME native_players COMMAND native_players_test)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/players_user_data)
set_tests_properties(native_players PROPERTIES TIMEOUT 30
 ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/players_user_data;HOME=${CMAKE_CURRENT_BINARY_DIR}/players_user_data")

# The function lexicon and module factory machinery with test tables and a test
# module, registered the way W3DFunctionLexicon::init and ModuleFactory do.
add_executable(native_factories_test factories.cpp)
rts_native_engine_test(native_factories_test)
add_test(NAME native_factories COMMAND native_factories_test)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/factories_user_data)
set_tests_properties(native_factories PROPERTIES TIMEOUT 30
 ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/factories_user_data;HOME=${CMAKE_CURRENT_BINARY_DIR}/factories_user_data")

# TheMessageStream: messages for the local player through translators to
# TheCommandList, with WIDECHAR arguments as UTF-16 units (WideCharWire.h).
add_executable(native_message_stream_test message_stream.cpp)
rts_native_engine_test(native_message_stream_test)
add_test(NAME native_message_stream COMMAND native_message_stream_test)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/message_stream_user_data)
set_tests_properties(native_message_stream PROPERTIES TIMEOUT 30
 ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/message_stream_user_data;HOME=${CMAKE_CURRENT_BINARY_DIR}/message_stream_user_data")

# QuotedPrintable.cpp (Options.ini and the map cache use it) against the Windows
# reference of the code before the UTF-16 rewrite.
add_executable(native_quoted_printable_test quoted_printable.cpp)
rts_native_engine_test(native_quoted_printable_test)
add_test(NAME native_quoted_printable
 COMMAND native_quoted_printable_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/quoted_printable_windows.txt)
set_tests_properties(native_quoted_printable PROPERTIES TIMEOUT 30)
# The window transitions with their window destroyed mid-transition (batch
# 45b; the native shadow transitions-window-unlinked*; batch 45c: or missing
# when the group is initialised, transitions-window-missing): every style, both
# games (Core's GameWindowTransitions*.cpp in each game's engine).
add_executable(native_window_transitions_test window_transitions.cpp)
rts_native_engine_test(native_window_transitions_test)
add_test(NAME native_window_transitions COMMAND native_window_transitions_test)
set_tests_properties(native_window_transitions PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
# GameFileClass::Set_Name's paths with a user data folder longer than its
# buffer (batch 45b; the native shadow w3dfilesystem-bounded-path), both games.
add_executable(native_w3d_file_paths_test w3d_file_paths.cpp)
rts_native_engine_test(native_w3d_file_paths_test)
target_include_directories(native_w3d_file_paths_test PRIVATE ${PROJECT_SOURCE_DIR}/GeneralsMD/Code/GameEngineDevice/Include)
add_test(NAME native_w3d_file_paths COMMAND native_w3d_file_paths_test)
set_tests_properties(native_w3d_file_paths PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")

# A guard mode in a save's native block (rtsNativeXferGuardMode; batch 47b):
# saving one that is no guard mode writes a normal guard, loading one refuses.
add_executable(native_guard_mode_xfer_test guard_mode_xfer.cpp)
rts_native_engine_test(native_guard_mode_xfer_test)
add_test(NAME native_guard_mode_xfer COMMAND native_guard_mode_xfer_test)
set_tests_properties(native_guard_mode_xfer PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")

# Which unit boards which transport (PartitionSolver): VC6's order of equal
# sizes, not this C++ library's (batch 53c; native shadow partitionsolver-*).
add_executable(native_partition_solver_test partition_solver.cpp)
rts_native_engine_test(native_partition_solver_test)
add_test(NAME native_partition_solver COMMAND native_partition_solver_test)
set_tests_properties(native_partition_solver PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")

# The save game's file (NativeFileReplace.cpp; batches 48b, 48c): written beside the save
# and renamed over it, whatever is at that name already.
add_executable(native_save_file_test save_file.cpp)
rts_native_engine_test(native_save_file_test)
if(NOT APPLE) # (save_file.cpp defines the calls itself there)
 target_link_options(native_save_file_test PRIVATE "-Wl,--wrap=fclose,--wrap=rename,--wrap=fsync,--wrap=fchmod,--wrap=flock,--wrap=fcntl,--wrap=fcntl64")
endif()
add_test(NAME native_save_file COMMAND native_save_file_test)
set_tests_properties(native_save_file PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")

# Generals' own copy (Generals/Code/GameEngine/Source/Common/System), the same
# reference (batch 39: its 4-byte WideChar form decoded the map cache's
# display names into characters above U+FFFF, and the skirmish menu's font
# crashed on them; a native shadow carries Zero Hour's UTF-16 units).
if(TARGET native_engine_generals)
 add_library(native_headless_startup_generals STATIC Headless/headless_startup.cpp)
 rts_native_like_gameengine(native_headless_startup_generals g_gameengine)
 target_include_directories(native_headless_startup_generals PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
 target_link_libraries(native_headless_startup_generals PUBLIC native_engine_generals)
 add_executable(native_quoted_printable_generals_test quoted_printable.cpp)
 rts_native_like_gameengine(native_quoted_printable_generals_test g_gameengine)
 target_link_libraries(native_quoted_printable_generals_test PRIVATE native_headless_startup_generals native_engine_generals)
 add_test(NAME native_quoted_printable_generals
  COMMAND native_quoted_printable_generals_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/quoted_printable_windows.txt)
 set_tests_properties(native_quoted_printable_generals PROPERTIES TIMEOUT 30)
 add_executable(native_window_transitions_generals_test window_transitions.cpp)
 rts_native_like_gameengine(native_window_transitions_generals_test g_gameengine)
 target_link_libraries(native_window_transitions_generals_test PRIVATE native_headless_startup_generals native_engine_generals)
 add_test(NAME native_window_transitions_generals COMMAND native_window_transitions_generals_test)
 set_tests_properties(native_window_transitions_generals PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
 add_executable(native_w3d_file_paths_generals_test w3d_file_paths.cpp)
 rts_native_like_gameengine(native_w3d_file_paths_generals_test g_gameengine)
 target_include_directories(native_w3d_file_paths_generals_test PRIVATE ${PROJECT_SOURCE_DIR}/Generals/Code/GameEngineDevice/Include)
 target_link_libraries(native_w3d_file_paths_generals_test PRIVATE native_headless_startup_generals native_engine_generals)
 add_test(NAME native_w3d_file_paths_generals COMMAND native_w3d_file_paths_generals_test)
 set_tests_properties(native_w3d_file_paths_generals PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
 add_executable(native_guard_mode_xfer_generals_test guard_mode_xfer.cpp)
 rts_native_like_gameengine(native_guard_mode_xfer_generals_test g_gameengine)
 target_link_libraries(native_guard_mode_xfer_generals_test PRIVATE native_headless_startup_generals native_engine_generals)
 add_test(NAME native_guard_mode_xfer_generals COMMAND native_guard_mode_xfer_generals_test)
 set_tests_properties(native_guard_mode_xfer_generals PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
 add_executable(native_partition_solver_generals_test partition_solver.cpp)
 rts_native_like_gameengine(native_partition_solver_generals_test g_gameengine)
 target_link_libraries(native_partition_solver_generals_test PRIVATE native_headless_startup_generals native_engine_generals)
 add_test(NAME native_partition_solver_generals COMMAND native_partition_solver_generals_test)
 set_tests_properties(native_partition_solver_generals PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
 add_executable(native_save_file_generals_test save_file.cpp)
 rts_native_like_gameengine(native_save_file_generals_test g_gameengine)
 target_link_libraries(native_save_file_generals_test PRIVATE native_headless_startup_generals native_engine_generals)
 if(NOT APPLE) # (save_file.cpp defines the calls itself there)
  target_link_options(native_save_file_generals_test PRIVATE "-Wl,--wrap=fclose,--wrap=rename,--wrap=fsync,--wrap=fchmod,--wrap=flock,--wrap=fcntl,--wrap=fcntl64")
 endif()
 add_test(NAME native_save_file_generals COMMAND native_save_file_generals_test)
 set_tests_properties(native_save_file_generals PROPERTIES TIMEOUT 60 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer")
endif()


# The phase 1 platform devices (Core/GameEngineDevice/PlatformDevices.cmake:
# RTS_BUILD_SDL3_DEVICE, RTS_BUILD_OPENAL_AUDIO), without a display or sound
# hardware: SDL's dummy video driver and OpenAL Soft's null backend.
include(${CMAKE_CURRENT_SOURCE_DIR}/../../Core/GameEngineDevice/PlatformDevices.cmake)
rts_add_platform_devices(native_platform_devices z_gameengine)
# The movies' engine-free tests (batch 42).
include(${CMAKE_CURRENT_SOURCE_DIR}/movie_tests.cmake)
if(TARGET native_platform_devices)
 add_executable(native_platform_devices_test platform_devices.cpp $<TARGET_OBJECTS:native_platform_devices>)
 rts_native_engine_test(native_platform_devices_test)
 target_link_libraries(native_platform_devices_test PRIVATE native_platform_devices)
 add_test(NAME native_platform_devices COMMAND native_platform_devices_test)
 set_tests_properties(native_platform_devices PROPERTIES TIMEOUT 60
  ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy;ALSOFT_DRIVERS=null"
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/platform_devices_user_data)
 set(platform_devices_home "${CMAKE_CURRENT_BINARY_DIR}/platform_devices_user_data")
 if(RTS_BUILD_SDL3_DEVICE)
  # The SDL3 window, keyboard and mouse against the engine's Keyboard, Mouse,
  # message stream, IME manager and audio mute (SDL's dummy video driver).
  add_executable(native_sdl3_input_test sdl3_input.cpp $<TARGET_OBJECTS:native_platform_devices>)
  rts_native_engine_test(native_sdl3_input_test)
  target_link_libraries(native_sdl3_input_test PRIVATE native_platform_devices)
  add_test(NAME native_sdl3_input COMMAND native_sdl3_input_test)
  set_tests_properties(native_sdl3_input PROPERTIES TIMEOUT 60
   ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;XDG_DATA_HOME=${platform_devices_home};HOME=${platform_devices_home}"
   FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 endif()
 if(RTS_BUILD_OPENAL_AUDIO)
  # The OpenAL audio manager and decoders over synthetic data: a loopback device
  # (the test mixes and measures the output), then OpenAL Soft's null backend.
  add_executable(native_openal_audio_test openal_audio.cpp $<TARGET_OBJECTS:native_platform_devices>)
  rts_native_engine_test(native_openal_audio_test)
  target_link_libraries(native_openal_audio_test PRIVATE native_platform_devices)
  add_test(NAME native_openal_audio
   COMMAND native_openal_audio_test ${CMAKE_CURRENT_SOURCE_DIR}/Data/tone_440hz_22050_mono.mp3)
  set_tests_properties(native_openal_audio PROPERTIES TIMEOUT 120
   ENVIRONMENT "ALSOFT_DRIVERS=null;XDG_DATA_HOME=${platform_devices_home};HOME=${platform_devices_home}"
   FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
  # The loopback part alone, for ThreadSanitizer (label 'thread'): the streams'
  # refill thread against update(). The null backend part is left out: OpenAL
  # Soft's own mixer thread is not instrumented and TSan reports its ring
  # buffers (4 reports, with or without the refill thread).
  add_test(NAME native_openal_audio_threads
   COMMAND native_openal_audio_test ${CMAKE_CURRENT_SOURCE_DIR}/Data/tone_440hz_22050_mono.mp3 --loopback-only)
  set_tests_properties(native_openal_audio_threads PROPERTIES TIMEOUT 120 LABELS thread
   ENVIRONMENT "ALSOFT_DRIVERS=null;XDG_DATA_HOME=${platform_devices_home};HOME=${platform_devices_home};TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/openal.tsan.supp"
   FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
  if(RTS_FFMPEG_VIDEO)
   # (batch 42) The native video player's decoder feeding a movie channel on
   # the loopback device: Zero Hour's EA logo (read only), every frame shown
   # by the sound's clock within a mixing step, the sound mixed as decoded;
   # (batch 42b) silence after a close and after the wrap of a paused stream,
   # 300 restarts without a lost start; also under ThreadSanitizer (the
   # decoder thread, the refill thread, the consumer). 77 without the install.
   add_test(NAME native_retail_movie_audio_sync
    COMMAND native_openal_audio_test ${CMAKE_CURRENT_SOURCE_DIR}/Data/tone_440hz_22050_mono.mp3 --movie zh:Data/English/Movies/EA_LOGO.BIK)
   set_tests_properties(native_retail_movie_audio_sync PROPERTIES TIMEOUT 300 LABELS thread SKIP_RETURN_CODE 77
    ENVIRONMENT "ALSOFT_DRIVERS=null;XDG_DATA_HOME=${platform_devices_home};HOME=${platform_devices_home};TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/openal.tsan.supp"
    FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
  endif()
  # The same over a retail install's audio, when it is installed
  # (Tests/Native/retail_audio.sh: retail_guard.sh finds it, exit 77 without it
  # or without a working bwrap): every audio file the audio INI names decoded,
  # then a GUI click, a world sound, a speech line and a music track played on
  # a loopback device. The install is only read (links to its archives, bwrap,
  # a listing compared after the run). The Zero Hour build reads vanilla
  # Generals' data too: the audio code and INI are Core's.
  add_executable(native_retail_audio_test retail_audio.cpp $<TARGET_OBJECTS:native_platform_devices>)
  rts_native_engine_test(native_retail_audio_test)
  target_link_libraries(native_retail_audio_test PRIVATE native_platform_devices)
  foreach(game zh generals)
   add_test(NAME native_retail_${game}_audio
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_audio.sh ${game} $<TARGET_FILE:native_retail_audio_test>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_audio)
   set_tests_properties(native_retail_${game}_audio PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "ALSOFT_DRIVERS=null"
    FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
  endforeach()
  # The same with a Miles table missing rows (retail_audio_lost_rows.sh): it
  # must fail on the table (files not in it, fewer than the pinned count).
  add_test(NAME native_retail_zh_audio_lost_rows
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_audio_lost_rows.sh zh $<TARGET_FILE:native_retail_audio_test>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_audio_lost_rows)
  set_tests_properties(native_retail_zh_audio_lost_rows PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "ALSOFT_DRIVERS=null"
   FAIL_REGULAR_EXPRESSION "retail_audio_lost_rows: FAILED|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 endif()
endif()

# WWMath's float to int helpers natively: x86 results, no undefined behavior.
add_executable(native_wwmath_float_to_int_test wwmath_float_to_int.cpp)
rts_native_engine_test(native_wwmath_float_to_int_test)
add_test(NAME native_wwmath_float_to_int COMMAND native_wwmath_float_to_int_test)
set_tests_properties(native_wwmath_float_to_int PROPERTIES TIMEOUT 30
 FAIL_REGULAR_EXPRESSION "FAIL|runtime error")
