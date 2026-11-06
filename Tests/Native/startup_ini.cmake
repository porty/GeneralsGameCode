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

# The same reader with Real parsed by the legacy sscanf path, which INI.cpp selects
# where floating point std::from_chars is unavailable (libc++ before LLVM 20,
# Apple deployment targets), so both paths run on every host.
add_library(native_startup_ini_float_fallback STATIC
 ../../Core/GameEngine/Source/Common/INI/INI.cpp Headless/fp_mode.cpp)
target_link_libraries(native_startup_ini_float_fallback PUBLIC native_startup_filesystem)
rts_native_startup_slice(native_startup_ini_float_fallback)
target_compile_definitions(native_startup_ini_float_fallback PRIVATE USE_STD_FROM_CHARS_FLOAT_PARSING=0)
add_executable(native_startup_ini_float_fallback_test startup_ini.cpp)
target_link_libraries(native_startup_ini_float_fallback_test PRIVATE native_startup_ini_float_fallback native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_startup_ini_float_fallback_test)
add_test(NAME native_startup_ini_float_fallback COMMAND native_startup_ini_float_fallback_test)
set_tests_properties(native_startup_ini_float_fallback PROPERTIES TIMEOUT 30)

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
 ../../Core/GameEngine/Source/Common/version.cpp
 ../../Core/GameEngine/Source/Common/RandomValue.cpp)
target_link_libraries(native_startup_globaldata PUBLIC native_startup_ini)
rts_native_startup_slice(native_startup_globaldata)
target_include_directories(native_startup_globaldata PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_startup_globaldata PRIVATE gsinterface resources)

# The engine diagnostic links the ported INI and GlobalData closure as well (not
# a block table: the engine's INIBlockTable.cpp is not ported).
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_globaldata)

# The INI CRC (GameEngine::init's XferCRC): the Xfer base, XferCRC/XferDeepCRC and
# what Xfer's virtual members name: ScienceStore (Science.cpp, with the store
# field parsers of INIStoreFields.cpp) and the KindOf names. UpgradeCenter is in
# native_startup_stores (below); GameState's map path helpers are unported
# owners (Headless/unported/).
add_library(native_startup_xfer STATIC
 ../../Core/GameEngine/Source/Common/System/Xfer.cpp
 ../../Core/GameEngine/Source/Common/System/XferCRC.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/Science.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/System/KindOf.cpp
 ../../Core/GameEngine/Source/Common/INI/INIStoreFields.cpp)
target_link_libraries(native_startup_xfer PUBLIC native_startup_globaldata)
rts_native_startup_slice(native_startup_xfer)
target_include_directories(native_startup_xfer PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_xfer)

# GameMain's TheFramePacer, and TheNetwork (null: no network implementation).
add_library(native_startup_framepacer STATIC
 ../../Core/GameEngine/Source/Common/FramePacer.cpp
 ../../Core/GameEngine/Source/Common/FrameRateLimit.cpp
 ../../Core/GameEngine/Source/GameNetwork/NetworkInterface.cpp)
target_link_libraries(native_startup_framepacer PUBLIC native_startup_xfer)
rts_native_startup_slice(native_startup_framepacer)
target_include_directories(native_startup_framepacer PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_framepacer)

# Production XferCRC, Xfer and the INI line CRC against the Windows reference
# captured from the original code (Reference/reference.sh regenerates it).
add_executable(native_xfer_crc_test xfer_crc.cpp)
target_link_libraries(native_xfer_crc_test PRIVATE native_headless_startup native_startup_runtime native_startup_xfer)
rts_native_gc_sections(native_xfer_crc_test)
add_test(NAME native_xfer_crc
 COMMAND native_xfer_crc_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/xfer_crc_windows.txt)
set_tests_properties(native_xfer_crc PROPERTIES TIMEOUT 30)

# Production RandomValue.cpp (InitRandom, the logic/client/audio streams) against
# the Windows reference of the original generator (Reference/reference.sh).
add_executable(native_random_value_test random_value.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_random_value_test PRIVATE native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_random_value_test)
add_test(NAME native_random_value
 COMMAND native_random_value_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/random_windows.txt)
# Logic draws with lo > hi keep the original (out of range) values; debug builds
# assert on them as caller errors, so this test logs assertions instead.
set_tests_properties(native_random_value PROPERTIES TIMEOUT 30 ENVIRONMENT RTS_ASSERT_POLICY=log)

# GameEngine::init after GlobalData: TheCommandList (MessageStream.cpp),
# TheGameLODManager (GameLOD.cpp, with the headless testMinimumRequirements: CPU
# and memory from CPUDetectClass, no display chipset), the water and weather
# INI settings (INIWater.cpp, Water.cpp, Snow.cpp), TheGameText (GameText.cpp,
# LanguageFilter.cpp), TheMultiplayerSettings, TheTerrainTypes and TheTerrainRoads
# (their stores and INI block parsers) and TheGlobalLanguageData (GlobalLanguage.cpp). The engine's
# GameDebugInit (Debug.cpp: assert policy, startup command line, client instance
# and log file) is here because it needs GlobalData, CommandLine and GameText;
# Headless/main_globals.cpp has WinMain's gAppPrefix and string table paths.
add_library(native_startup_engineinit STATIC
 ../../Core/GameEngine/Source/Common/MessageStream.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/GameLOD.cpp
 ../../Core/GameEngine/Source/Common/INI/INIWater.cpp
 ../../Core/GameEngine/Source/GameClient/Water.cpp
 ../../Core/GameEngine/Source/GameClient/Snow.cpp
 ../../Core/GameEngine/Source/GameClient/GameText.cpp
 ../../Core/GameEngine/Source/GameClient/LanguageFilter.cpp
 ../../Core/GameEngine/Source/GameClient/GlobalLanguage.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/MultiplayerSettings.cpp
 ../../Core/GameEngine/Source/Common/INI/INIMultiplayer.cpp
 ../../Core/GameEngine/Source/Common/TerrainTypes.cpp
 ../../Core/GameEngine/Source/Common/INI/INITerrain.cpp
 ../../Core/GameEngine/Source/GameClient/Terrain/TerrainRoads.cpp
 ../../Core/GameEngine/Source/Common/INI/INITerrainRoad.cpp
 ../../Core/GameEngine/Source/Common/INI/INITerrainBridge.cpp
 ../../Core/GameEngine/Source/Common/System/Debug.cpp
 Headless/main_globals.cpp
 Headless/minimum_requirements.cpp)
target_link_libraries(native_startup_engineinit PUBLIC native_startup_framepacer core_wwlib)
# The allocator in the bottom slice calls GameDebugInit: close the static-library
# cycle so the linker searches this archive again after native_startup_strings.
target_link_libraries(native_startup_strings INTERFACE native_startup_engineinit)
rts_native_startup_slice(native_startup_engineinit)
target_include_directories(native_startup_engineinit PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_engineinit)

# GameEngine::init's TheAudio: the device-independent AudioManager (GameAudio.cpp:
# audio INI, event lookup, volumes, handles), its events (AudioEventRTS,
# DynamicAudioEventInfo), requests, the music and sound managers, the audio INI
# block parsers, and AudioManagerDummy, the device-free headless manager (Windows
# keeps MilesAudioManagerDummy).
add_library(native_startup_audio STATIC
 ../../Core/GameEngine/Source/Common/Audio/GameAudio.cpp
 ../../Core/GameEngine/Source/Common/Audio/AudioEventRTS.cpp
 ../../Core/GameEngine/Source/Common/Audio/AudioRequest.cpp
 ../../Core/GameEngine/Source/Common/Audio/DynamicAudioEventInfo.cpp
 ../../Core/GameEngine/Source/Common/Audio/GameMusic.cpp
 ../../Core/GameEngine/Source/Common/Audio/GameSounds.cpp
 ../../Core/GameEngine/Source/Common/Audio/AudioManagerDummy.cpp
 ../../Core/GameEngine/Source/Common/INI/INIAudioEventInfo.cpp
 ../../Core/GameEngine/Source/Common/INI/INIMiscAudio.cpp)
# WWMath (Matrix3D, for the listener) does not declare its WWLib dependency
# (multilist), so the two are searched as a group. ld64 has no RESCAN feature (it
# already resolves against every archive regardless of order), so Apple links
# them plainly.
if(APPLE)
 target_link_libraries(native_startup_audio PUBLIC native_startup_engineinit
  core_wwmath core_wwlib)
else()
 target_link_libraries(native_startup_audio PUBLIC native_startup_engineinit
  "$<LINK_GROUP:RESCAN,core_wwmath,core_wwlib>")
endif()
rts_native_startup_slice(native_startup_audio)
target_include_directories(native_startup_audio PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_audio)

# The template stores GameEngine::init loads without the simulation closure:
# TheRankInfoStore (RankInfo.cpp), ThePlayerTemplateStore (PlayerTemplate.cpp) and
# TheUpgradeCenter (Upgrade.cpp with its block parser INIUpgrade.cpp; the
# veterancy and academy classification names they parse, GameCommon.cpp and
# AcademyClassification.cpp; the player templates' Handicap.cpp; upgrade
# templates hold AudioEventRTS members, so this slice sits on the audio slice).
add_library(native_startup_stores STATIC
 ../../Core/GameEngine/Source/GameLogic/System/RankInfo.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/PlayerTemplate.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/System/Upgrade.cpp
 ../../Core/GameEngine/Source/Common/INI/INIUpgrade.cpp
 ../../Core/GameEngine/Source/Common/RTS/AcademyClassification.cpp
 ../../Core/GameEngine/Source/Common/System/GameCommon.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/Handicap.cpp)
target_link_libraries(native_startup_stores PUBLIC native_startup_audio)
rts_native_startup_slice(native_startup_stores)
target_include_directories(native_startup_stores PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_stores)
# Xfer (in the lower xfer slice) names TheUpgradeCenter: the stores join the
# static-library cycle that the bottom slice closes.
target_link_libraries(native_startup_strings INTERFACE native_startup_stores)

# WideChar wire formats (WideCharWire.h, NetPacketStructs.h string helpers)
# against the Windows reference of the original bytes (Reference/reference.sh).
add_executable(native_wide_char_wire_test wide_char_wire.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_wide_char_wire_test PRIVATE native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_wide_char_wire_test)
add_test(NAME native_wide_char_wire
 COMMAND native_wide_char_wire_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/wide_wire_windows.txt)
set_tests_properties(native_wide_char_wire PROPERTIES TIMEOUT 30)

# The player block: the map's side and team lists (SidesList.cpp, with Dict.cpp,
# the dictionaries they hold, and the well-known keys, WellKnownKeys.cpp), TheTeamFactory and teams
# (Team.cpp), ThePlayerList and players (PlayerList.cpp, Player.cpp) with the
# per-player state a Player owns (Energy, MissionStats, ScoreKeeper, AcademyStats,
# Squad, TunnelTracker, ResourceGatheringManager), the observed/local player
# helpers (GameUtility.cpp) and the CRC debug log (CRCDebug.cpp) Player and Team
# write to. Objects, AI players, scripts and the client are owners in
# Headless/unported/: natively only human and neutral players, without objects.
add_library(native_startup_players STATIC
 ../../Core/GameEngine/Source/Common/Dict.cpp
 ../../Core/GameEngine/Source/GameLogic/Map/SidesList.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/Team.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/Player.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/PlayerList.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/Energy.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/MissionStats.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/ScoreKeeper.cpp
 ../../Core/GameEngine/Source/Common/RTS/AcademyStats.cpp
 ../../GeneralsMD/Code/GameEngine/Source/GameLogic/AI/Squad.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/TunnelTracker.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/RTS/ResourceGatheringManager.cpp
 ../../Core/GameEngine/Source/Common/GameUtility.cpp
 ../../Core/GameEngine/Source/Common/CRCDebug.cpp
 ../../Core/GameEngine/Source/Common/WellKnownKeys.cpp)
target_link_libraries(native_startup_players PUBLIC native_startup_stores)
target_include_directories(native_startup_players PRIVATE ../../Core/GameEngine/Include/Precompiled) # PreRTS.h
rts_native_startup_slice(native_startup_players)
target_include_directories(native_startup_players PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_players)
# MessageStream (GameMessage) and the audio manager name ThePlayerList: the player
# block joins the static-library cycle that the bottom slice closes.
target_link_libraries(native_startup_strings INTERFACE native_startup_players)
# Slices refer to each other in both directions (each closes over the ones below
# and the bottom slice's allocator calls GameDebugInit at the top), so the static
# libraries form one cycle, which CMake repeats on the link line. Two passes are
# not enough for every executable since the player block (a member first pulled
# late in one pass can need one earlier in the list): three.
set_property(TARGET native_startup_strings PROPERTY LINK_INTERFACE_MULTIPLICITY 3)
# The unported owners come last in the cycle, after every slice that names them
# (Headless/unported/: a member is pulled only for symbols no slice defined).
target_link_libraries(native_startup_strings INTERFACE
 $<$<NOT:$<BOOL:$<TARGET_PROPERTY:RTS_NATIVE_NO_UNPORTED_OWNERS>>>:native_unported_owners>)

# The player block over synthetic side and team dictionaries and INI player templates.
add_executable(native_players_test players.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_players_test PRIVATE native_headless_startup native_startup_runtime native_startup_players)
rts_native_gc_sections(native_players_test)
add_test(NAME native_players COMMAND native_players_test)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/players_user_data)
set_tests_properties(native_players PROPERTIES TIMEOUT 30
 ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/players_user_data;HOME=${CMAKE_CURRENT_BINARY_DIR}/players_user_data")

# GameEngine::init's TheFunctionLexicon and TheModuleFactory: the production lookup
# (FunctionLexicon.cpp) and factory (ModuleFactory.cpp). Their engine init lists,
# FunctionLexiconTables.cpp (every GUI callback) and ModuleFactoryRegistry.cpp
# (every module class), are not linked: the headless startup supplies the
# headless ones (no window callbacks, no ported module classes), as the INI block
# table does for INI.cpp.
add_library(native_startup_factories STATIC
 ../../GeneralsMD/Code/GameEngine/Source/Common/System/FunctionLexicon.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/Thing/ModuleFactory.cpp)
target_link_libraries(native_startup_factories PUBLIC native_startup_players)
rts_native_startup_slice(native_startup_factories)
target_include_directories(native_startup_factories PRIVATE ../../GeneralsMD/Code/Libraries/Source/WWVegas)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_factories)
# (Objects of the headless startup, so every startup executable links them: the
# factory archive's vtables name init.)
target_sources(native_headless_startup PRIVATE
 Headless/function_lexicon_tables.cpp
 Headless/module_registry.cpp)
target_link_libraries(native_headless_startup PUBLIC native_startup_factories)

# The lexicon and factory machinery with test tables and a test module.
add_executable(native_factories_test factories.cpp)
target_link_libraries(native_factories_test PRIVATE native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_factories_test)
add_test(NAME native_factories COMMAND native_factories_test)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/factories_user_data)
set_tests_properties(native_factories PROPERTIES TIMEOUT 30
 ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/factories_user_data;HOME=${CMAKE_CURRENT_BINARY_DIR}/factories_user_data")

# GameEngine::init's TheMessageStream (MessageStream.cpp, in the engine-init slice):
# messages for the local player through translators to TheCommandList, with
# WIDECHAR arguments as UTF-16 units (WideCharWire.h).
add_executable(native_message_stream_test message_stream.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_message_stream_test PRIVATE native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_message_stream_test)
add_test(NAME native_message_stream COMMAND native_message_stream_test)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/message_stream_user_data)
set_tests_properties(native_message_stream PROPERTIES TIMEOUT 30
 ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/message_stream_user_data;HOME=${CMAKE_CURRENT_BINARY_DIR}/message_stream_user_data")

# QuotedPrintable.cpp (in the GlobalData slice: Options.ini and the map cache use
# it) against the Windows reference of the code before the UTF-16 rewrite.
add_executable(native_quoted_printable_test quoted_printable.cpp Headless/ini_block_table.cpp)
target_link_libraries(native_quoted_printable_test PRIVATE native_headless_startup native_startup_runtime)
rts_native_gc_sections(native_quoted_printable_test)
add_test(NAME native_quoted_printable
 COMMAND native_quoted_printable_test ${CMAKE_CURRENT_SOURCE_DIR}/Reference/quoted_printable_windows.txt)
set_tests_properties(native_quoted_printable PROPERTIES TIMEOUT 30)
