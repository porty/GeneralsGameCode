add_library(native_startup_strings STATIC
 ../../Core/GameEngine/Source/Common/System/SubsystemInterface.cpp
 ../../Core/Libraries/Source/WWVegas/WWLib/utf8.cpp
 ../../Core/GameEngine/Source/Common/System/AsciiString.cpp
 ../../Core/GameEngine/Source/Common/System/UnicodeString.cpp
 ../../Core/GameEngine/Source/Common/System/GameMemory.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/NameKeyGenerator.cpp)
target_include_directories(native_startup_strings PUBLIC
 ../../GeneralsMD/Code/GameEngine/Include ../../Core/GameEngine/Include
 ../../Core/Libraries/Source/Lib/Include ../../Core/Libraries/Source/WWVegas)
target_link_libraries(native_startup_strings PUBLIC deps_utility core_debug Threads::Threads)
# Zero Hour slice: every native startup library and its consumers see the same game.
target_compile_definitions(native_startup_strings PUBLIC RTS_ZEROHOUR=1)
target_compile_options(native_startup_strings PRIVATE -ffunction-sections -fdata-sections -fvisibility=hidden)
add_executable(native_startup_strings_test startup_strings.cpp)
target_link_libraries(native_startup_strings_test PRIVATE native_startup_strings)
if(APPLE)
 target_link_options(native_startup_strings_test PRIVATE -Wl,-dead_strip)
else()
 target_link_options(native_startup_strings_test PRIVATE -Wl,--gc-sections)
endif()
add_test(NAME native_startup_strings COMMAND native_startup_strings_test)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_strings)
option(NATIVE_STARTUP_SANITIZERS "Instrument production startup strings and test" OFF)
if(NATIVE_STARTUP_SANITIZERS)
 foreach(target native_startup_strings native_startup_strings_test)
  target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all)
  target_link_options(${target} PUBLIC -fsanitize=address,undefined)
 endforeach()
endif()
add_custom_target(check_native_startup_strings
 COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -R "^native_startup_strings$"
 DEPENDS native_startup_strings_test)
