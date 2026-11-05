# Native startup slices compile production engine units, so they take the
# engine's build configuration from core_config (RTS_DEBUG/RTS_RELEASE, the
# logging/crashing switches, memory-pool debug options, DISABLE_GAMEMEMORY under
# RTS_BUILD_OPTION_ASAN, RTS_FLAGS and the language standard) and core_libraries (Lib/Debug.cpp, the
# DEBUG_LOG/DEBUG_CRASH back end those switches turn on) exactly as
# corei_always gives it to the Windows engine libraries. Sanitizers and warnings
# come from the global compile options (RTS_BUILD_OPTION_ASAN, CMAKE_CXX_FLAGS).
# Section/visibility flags let --gc-sections drop the uncalled closure; they are
# the only slice-specific settings.
#
# UBSan builds compile the slices without the vptr check. Each vptr check names
# the typeinfo of the polymorphic class it guards, which is emitted only with the
# class's key function, i.e. by the unit that owns the class. Configure with
# -DRTS_NATIVE_SLICE_VPTR_CHECK=ON to measure (the link errors list the missing
# typeinfo). Re-measured in batch 8, with Xfer.cpp, GameAudio.cpp and Upgrade.cpp
# native (`ninja -k 0 native_tests`):
# - Clang 19 (b5-clang-asan): AudioManager, Xfer and UpgradeCenter typeinfo now
#   link; still missing, from units the slices name but do not link: Player (76
#   references), GameLogic (45), PlayerList (34), View (29), Thing (21),
#   GameClient, Object, GameState, Drawable, ControlBar (14 each),
#   PartitionManager, TerrainVisual, ImageCollection, Mouse, Keyboard,
#   ScriptEngine and ObjectModule (and UpgradeTemplate in the executables that
#   reach Xfer without the stores slice). A key-function stand-in would emit a
#   vtable naming every virtual, so none of these can be stubbed short of a port.
# - GCC 14 with ASan additionally keeps every UBSan type descriptor of a linked
#   unit alive (its ASan global descriptor array spans the unit), so even uncalled
#   code needs typeinfo: the Clang list plus DisplayString (118), Display,
#   ThingFactory, ThingTemplate, SpecialPowerStore, GameInfo, RecorderClass, the
#   weapon/OCL/FX/damage FX/armor stores, ParticleSystemManager, Anim2DCollection
#   and AcademyStats.
# The exemption therefore stays for both compilers. Revisit for Clang when
# PlayerList/Player, GameLogic, GameClient and the Thing/Object block are native,
# and for GCC when the slice links whole subsystems. PUBLIC: consumers include
# the same headers.
function(rts_native_startup_slice target)
 target_link_libraries(${target} PUBLIC core_libraries core_config)
 target_compile_options(${target} PRIVATE -ffunction-sections -fdata-sections -fvisibility=hidden)
 if(CMAKE_CXX_FLAGS MATCHES "-fsanitize=[^ ]*(undefined|vptr)" AND NOT RTS_NATIVE_SLICE_VPTR_CHECK)
  target_compile_options(${target} PUBLIC -fno-sanitize=vptr)
 endif()
endfunction()
function(rts_native_gc_sections target)
 if(APPLE)
  target_link_options(${target} PRIVATE -Wl,-dead_strip)
 else()
  target_link_options(${target} PRIVATE -Wl,--gc-sections)
 endif()
endfunction()

add_library(native_startup_strings STATIC
 ../../Core/GameEngine/Source/Common/System/SubsystemInterface.cpp
 ../../Core/Libraries/Source/WWVegas/WWLib/utf8.cpp
 ../../Core/GameEngine/Source/Common/System/AsciiString.cpp
 ../../Core/GameEngine/Source/Common/System/UnicodeString.cpp
 # Exactly one of these is non-empty: GameMemoryNull.cpp when DISABLE_GAMEMEMORY.
 ../../Core/GameEngine/Source/Common/System/GameMemory.cpp
 ../../Core/GameEngine/Source/Common/System/GameMemoryNull.cpp
 ../../GeneralsMD/Code/GameEngine/Source/Common/NameKeyGenerator.cpp)
target_include_directories(native_startup_strings PUBLIC
 ../../GeneralsMD/Code/GameEngine/Include ../../Core/GameEngine/Include
 ../../Core/Libraries/Source/Lib/Include ../../Core/Libraries/Source/WWVegas)
target_link_libraries(native_startup_strings PUBLIC deps_utility core_debug Threads::Threads)
# Zero Hour slice: every native startup library and its consumers see the same game.
target_compile_definitions(native_startup_strings PUBLIC RTS_ZEROHOUR=1)
rts_native_startup_slice(native_startup_strings)
add_executable(native_startup_strings_test startup_strings.cpp Headless/ini_block_table.cpp)
# initMemoryManager calls the engine's GameDebugInit (Debug.cpp, in the
# engine-init slice with its GlobalData and command line closure), which
# native_startup_strings pulls in. Since batch 8 that closure keeps INI::load
# (the audio and upgrade stores), which needs a block table: the headless one.
target_link_libraries(native_startup_strings_test PRIVATE native_startup_strings)
rts_native_gc_sections(native_startup_strings_test)
add_test(NAME native_startup_strings COMMAND native_startup_strings_test)
target_link_libraries(native_engine_link_diagnostic PRIVATE native_startup_strings)
add_custom_target(check_native_startup_strings
 COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -R "^native_startup_strings$"
 DEPENDS native_startup_strings_test)
