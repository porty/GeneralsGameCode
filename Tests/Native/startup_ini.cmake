# Production INI reader (tokenizer, block dispatch, primitive field parsers) for the
# headless slice. The engine's table of block types (INIBlockTable.cpp) and the
# store-lookup field parsers (INIStoreFields.cpp) name most subsystems, so they
# are not linked; each executable supplies findINIBlockParse for the blocks it
# can parse (Headless/ini_block_table.cpp for the startup entry).
add_library(native_startup_ini STATIC
 ../../Core/GameEngine/Source/Common/INI/INI.cpp)
target_link_libraries(native_startup_ini PUBLIC native_startup_filesystem)
rts_native_startup_slice(native_startup_ini)
# INI::load sets the simulation FP mode; production defines setFPMode in GameLogic.cpp.
target_sources(native_startup_ini PRIVATE Headless/fp_mode.cpp)

add_executable(native_startup_ini_test startup_ini.cpp)
target_link_libraries(native_startup_ini_test PRIVATE native_startup_ini native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_startup_ini_test)
add_test(NAME native_startup_ini COMMAND native_startup_ini_test)
set_tests_properties(native_startup_ini PROPERTIES TIMEOUT 30)
