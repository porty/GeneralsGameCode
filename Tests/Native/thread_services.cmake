add_executable(native_thread_services_test thread_services.cpp)
target_link_libraries(native_thread_services_test PRIVATE core_wwlib core_wwcommon corei_always Threads::Threads)
target_include_directories(native_thread_services_test PRIVATE ../../Core/Libraries/Source/WWVegas/WWLib)
add_test(NAME native_thread_services COMMAND native_thread_services_test)
set_tests_properties(native_thread_services PROPERTIES TIMEOUT 15)

# A detached worker returning after shutdownMemoryManager, with the real
# GameMemory.cpp replacing global new/delete (compiled like Tests/Memory's
# global_lifecycle: the engine allocator itself, never DISABLE_GAMEMEMORY, which
# ASan builds give the engine through core_config).
add_library(native_thread_game_memory OBJECT ../../Core/GameEngine/Source/Common/System/GameMemory.cpp)
set(native_thread_game_memory_includes
    ../../Dependencies ../../Dependencies/Precompiled ../../Dependencies/Utility
    ../../Core/GameEngine/Include ../../GeneralsMD/Code/GameEngine/Include
    ../../Core/Libraries/Source/Lib/Include ../../Core/Libraries/Source/WWVegas)
target_include_directories(native_thread_game_memory PRIVATE ${native_thread_game_memory_includes})
target_compile_features(native_thread_game_memory PRIVATE cxx_std_20)
add_executable(native_thread_after_shutdown_test thread_after_shutdown.cpp $<TARGET_OBJECTS:native_thread_game_memory>)
target_include_directories(native_thread_after_shutdown_test PRIVATE
    ${native_thread_game_memory_includes} ../../Core/Libraries/Source/WWVegas/WWLib)
# Only WWLib (thread.cpp and what it names); not corei_always/core_config, which
# would define DISABLE_GAMEMEMORY in sanitizer builds.
target_link_libraries(native_thread_after_shutdown_test PRIVATE core_wwlib Threads::Threads)
target_compile_features(native_thread_after_shutdown_test PRIVATE cxx_std_20)
add_test(NAME native_thread_after_shutdown COMMAND native_thread_after_shutdown_test)
set_tests_properties(native_thread_after_shutdown PROPERTIES TIMEOUT 15)

set_tests_properties(native_thread_services native_thread_after_shutdown PROPERTIES LABELS "native;thread")
