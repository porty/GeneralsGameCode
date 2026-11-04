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

# GlobalData (WinMain step 3 / GameEngine::init step 14), the command line and the
# units GlobalData.cpp needs: OptionPreferences (Options.ini overrides, with
# UserPreferences, QuotedPrintable and IPEnumeration), Money, WeaponBonusSet,
# the texture filter names, CRC/Version (exe CRC), working directory and client
# instance (CommandLine). gsinterface supplies GameSpy headers only.
add_library(native_startup_globaldata STATIC
 ../../GeneralsMD/Code/GameEngine/Source/Common/GlobalData.cpp
 ../../Core/GameEngine/Source/Common/INI/INIGameData.cpp
 ../../Core/GameEngine/Source/Common/CommandLine.cpp
 ../../Core/GameEngine/Source/Common/WorkingDirectory.cpp
 ../../Core/GameEngine/Source/GameClient/ClientInstance.cpp
 ../../Core/GameEngine/Source/Common/System/GameType.cpp
 ../../Core/GameEngine/Source/Common/AddonCompat.cpp
 ../../Core/GameEngine/Source/Common/crc.cpp
 ../../Core/GameEngine/Source/Common/System/Snapshot.cpp
 ../../Core/GameEngine/Source/Common/OptionPreferences.cpp
 ../../Core/GameEngine/Source/Common/UserPreferences.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/System/QuotedPrintable.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/Money.cpp
 ../../GeneralsMD/Code/GameEngine/Source/GameLogic/Object/WeaponBonus.cpp
 ../../Core/GameEngine/Source/GameNetwork/IPEnumeration.cpp
 ../../Core/Libraries/Source/WWVegas/WW3D2/texturefiltermode.cpp
 ../../Core/GameEngine/Source/Common/version.cpp)
target_link_libraries(native_startup_globaldata PUBLIC native_startup_ini)
rts_native_startup_slice(native_startup_globaldata)
target_include_directories(native_startup_globaldata PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_startup_globaldata PRIVATE gsinterface resources)

# The engine diagnostic links the ported INI and GlobalData closure as well (not
# a block table: the engine's INIBlockTable.cpp is not ported).
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_globaldata)

# GameMain's TheFramePacer, and TheNetwork (null: no network implementation).
add_library(native_startup_framepacer STATIC
 ../../Core/GameEngine/Source/Common/FramePacer.cpp
 ../../Core/GameEngine/Source/Common/FrameRateLimit.cpp
 ../../Core/GameEngine/Source/GameNetwork/NetworkInterface.cpp)
target_link_libraries(native_startup_framepacer PUBLIC native_startup_globaldata)
rts_native_startup_slice(native_startup_framepacer)
target_include_directories(native_startup_framepacer PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_framepacer)
