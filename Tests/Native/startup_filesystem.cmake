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
 Headless/headless_startup.cpp
 Headless/unported_owners.cpp)
target_include_directories(native_headless_startup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(native_headless_startup PUBLIC native_startup_runtime native_startup_globaldata)
rts_native_startup_slice(native_headless_startup)
target_include_directories(native_headless_startup PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas) # View.h

# The engine diagnostic links the production slice (not the headless owners,
# which GameEngine.cpp defines itself) to measure the remaining closure.
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_runtime)

add_executable(native_startup_filesystem_test startup_filesystem.cpp)
target_link_libraries(native_startup_filesystem_test PRIVATE native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_startup_filesystem_test)
add_test(NAME native_startup_filesystem COMMAND native_startup_filesystem_test)
set_tests_properties(native_startup_filesystem PROPERTIES TIMEOUT 30)

# Native headless entry: WinMain/GameEngine::init order as far as the slice goes.
# Headless/ini_block_table.cpp: the INI block types the slice can parse (the
# engine's table is INIBlockTable.cpp); tests that parse their own blocks omit it.
add_executable(native_headless_main Headless/headless_main.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_headless_main PRIVATE native_headless_startup native_startup_runtime native_startup_framepacer)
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
