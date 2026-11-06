# Production file-system layer for the headless startup slice: the engine's
# FileSystem front end, the local (Std device) and BIG archive back ends.
set(rts_core_system ../../Core/GameEngine/Source/Common/System)
set(rts_std_device ../../Core/GameEngineDevice/Source/StdDevice/Common)
add_library(native_startup_filesystem STATIC
 ${rts_core_system}/File.cpp
 ${rts_core_system}/FileSystem.cpp
 ${rts_core_system}/LocalFile.cpp
 ${rts_core_system}/LocalFileSystem.cpp
 ${rts_core_system}/RAMFile.cpp
 ${rts_core_system}/StreamingArchiveFile.cpp
 ${rts_core_system}/ArchiveFile.cpp
 ${rts_core_system}/ArchiveFileSystem.cpp
 ${rts_core_system}/BIGFileSystem.cpp
 ${rts_std_device}/StdLocalFile.cpp
 ${rts_std_device}/StdLocalFileSystem.cpp)
target_include_directories(native_startup_filesystem PUBLIC ../../Core/GameEngineDevice/Include)
target_link_libraries(native_startup_filesystem PUBLIC native_startup_strings)
rts_native_startup_slice(native_startup_filesystem)
target_sources(native_startup_filesystem PRIVATE
 ../../GeneralsMD/Code/GameEngine/Source/Common/System/registry.cpp)

# Production allocator tables and critical sections. OBJECT, not STATIC: the user
# pool callbacks are referenced from the allocator archive, which links later.
# Object libraries do not propagate, so executables link this one directly.
add_library(native_startup_runtime OBJECT
 ../../GeneralsMD/Code/GameEngine/Source/Common/System/CriticalSection.cpp
 ${rts_core_system}/GameMemoryInit.cpp)
target_link_libraries(native_startup_runtime PUBLIC native_startup_filesystem)
rts_native_startup_slice(native_startup_runtime)

# WinMain/GameEngine::init ordering over the production slice above.
add_library(native_headless_startup OBJECT
 Headless/headless_startup.cpp)
target_include_directories(native_headless_startup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(native_headless_startup PUBLIC native_startup_runtime native_startup_stores)
rts_native_startup_slice(native_headless_startup)

# Null globals (and aborting members) whose owning production unit is not linked
# yet, one archive member per owner: the linker pulls a member only when nothing
# else defined its symbols, so a ported owner overrides it without duplicate
# definitions. The archive hangs off native_startup_strings, the bottom slice,
# after every slice in the cycle (startup_ini.cmake links it last), so it is
# searched after every slice archive that refers to an owner. The engine
# link diagnostic sets RTS_NATIVE_NO_UNPORTED_OWNERS to measure the real gaps.
add_library(native_unported_owners STATIC
 Headless/unported/ai.cpp
 Headless/unported/control_bar.cpp
 Headless/unported/display.cpp
 Headless/unported/drawable.cpp
 Headless/unported/dx8wrapper.cpp
 Headless/unported/game_audio.cpp
 Headless/unported/game_client.cpp
 Headless/unported/game_engine.cpp
 Headless/unported/game_info.cpp
 Headless/unported/game_logic.cpp
 Headless/unported/game_state.cpp
 Headless/unported/image_collection.cpp
 Headless/unported/in_game_ui.cpp
 Headless/unported/keyboard.cpp
 Headless/unported/mouse.cpp
 Headless/unported/object.cpp
 Headless/unported/partition_manager.cpp
 Headless/unported/pathfinder.cpp
 Headless/unported/radar.cpp
 Headless/unported/recorder.cpp
 Headless/unported/script_engine.cpp
 Headless/unported/scripts.cpp
 Headless/unported/terrain_logic.cpp
 Headless/unported/terrain_visual.cpp
 Headless/unported/thing.cpp
 Headless/unported/thing_factory.cpp
 Headless/unported/victory_conditions.cpp
 Headless/unported/view.cpp)
# The owners take the slices' usage requirements but no link dependency, so the
# archive is placed after the slices that refer to it, not before their chain.
foreach(property INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES)
 set_property(TARGET native_unported_owners APPEND PROPERTY ${property}
  $<TARGET_PROPERTY:native_startup_framepacer,INTERFACE_${property}>)
endforeach()
rts_native_startup_slice(native_unported_owners)
target_include_directories(native_unported_owners PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas) # View.h
set_property(TARGET native_engine_link_diagnostic PROPERTY RTS_NATIVE_NO_UNPORTED_OWNERS ON)

# The engine diagnostic links the production slice (not the headless owners,
# which GameEngine.cpp defines itself) to measure the remaining closure.
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_runtime)

add_executable(native_startup_filesystem_test startup_filesystem.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_startup_filesystem_test PRIVATE native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_startup_filesystem_test)
add_test(NAME native_startup_filesystem COMMAND native_startup_filesystem_test)
set_tests_properties(native_startup_filesystem PROPERTIES TIMEOUT 30)

# Native paths in the startup units: per-user instance lock, nested user data
# folder, Windows-style -mod paths.
add_executable(native_startup_paths_test startup_paths.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_startup_paths_test PRIVATE native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_startup_paths_test)
add_test(NAME native_startup_paths COMMAND native_startup_paths_test)
set_tests_properties(native_startup_paths PROPERTIES TIMEOUT 30)

# Native headless entry: WinMain/GameEngine::init order as far as the slice goes.
# Headless/ini_block_table.cpp: the INI block types the slice can parse (the
# engine's table is INIBlockTable.cpp); tests that parse their own blocks omit it.
add_executable(native_headless_main Headless/headless_main.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_headless_main PRIVATE native_headless_startup native_startup_runtime native_startup_engineinit)
rts_native_gc_sections(native_headless_main)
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
set_tests_properties(native_headless_main_selftest native_headless_main_no_assets PROPERTIES TIMEOUT 30)
# The production pool usage report (peak/unused KB per pool) at native object sizes.
add_test(NAME native_headless_main_pool_report
 COMMAND native_headless_main --selftest --pool-report ${CMAKE_CURRENT_BINARY_DIR}/headless_pool_usage)
set_tests_properties(native_headless_main_pool_report PROPERTIES TIMEOUT 30)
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
