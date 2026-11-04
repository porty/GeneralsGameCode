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
target_compile_options(native_startup_filesystem PRIVATE -ffunction-sections -fdata-sections -fvisibility=hidden)
# PreRTSPortable.h emits inline AudioEventRTS code in every unit. GCC's ASan global
# metadata keeps its UBSan vptr descriptors alive past --gc-sections, and those name
# typeinfo owned by AudioEventRTS.cpp, which is not portable yet (GameClient closure).
# Drop only the vptr check for consumers of this slice until AudioEventRTS links.
if(CMAKE_CXX_FLAGS MATCHES "-fsanitize=[^ ]*undefined")
 target_compile_options(native_startup_filesystem PUBLIC -fno-sanitize=vptr)
endif()
target_sources(native_startup_filesystem PRIVATE
 ../../GeneralsMD/Code/GameEngine/Source/Common/System/registry.cpp)

# WinMain/GameEngine::init ordering over the production slice above, with the
# production pool tables and critical sections.
# OBJECT, not STATIC: GameMemoryInit's user pool callbacks are referenced from the
# allocator archive, which links after this one.
add_library(native_headless_startup OBJECT
 Headless/headless_startup.cpp
 Headless/unported_owners.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/System/CriticalSection.cpp
 ${rts_core_system}/GameMemoryInit.cpp)
target_include_directories(native_headless_startup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(native_headless_startup PUBLIC native_startup_filesystem)
target_compile_options(native_headless_startup PRIVATE -ffunction-sections -fdata-sections -fvisibility=hidden)

add_executable(native_startup_filesystem_test startup_filesystem.cpp)
target_link_libraries(native_startup_filesystem_test PRIVATE native_headless_startup)
if(APPLE)
 target_link_options(native_startup_filesystem_test PRIVATE -Wl,-dead_strip)
else()
 target_link_options(native_startup_filesystem_test PRIVATE -Wl,--gc-sections)
endif()
add_test(NAME native_startup_filesystem COMMAND native_startup_filesystem_test)
set_tests_properties(native_startup_filesystem PROPERTIES TIMEOUT 30)

# Native headless entry: WinMain/GameEngine::init order as far as the slice goes.
add_executable(native_headless_main Headless/headless_main.cpp)
target_link_libraries(native_headless_main PRIVATE native_headless_startup)
if(APPLE)
 target_link_options(native_headless_main PRIVATE -Wl,-dead_strip)
else()
 target_link_options(native_headless_main PRIVATE -Wl,--gc-sections)
endif()
add_test(NAME native_headless_main_selftest COMMAND native_headless_main --selftest)
# Without Zero Hour data the entry must fail rather than report a started engine.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/headless_empty_root)
add_test(NAME native_headless_main_no_assets
 COMMAND native_headless_main --root ${CMAKE_CURRENT_BINARY_DIR}/headless_empty_root)
set_tests_properties(native_headless_main_no_assets PROPERTIES WILL_FAIL TRUE)
set_tests_properties(native_headless_main_selftest native_headless_main_no_assets PROPERTIES TIMEOUT 30)
