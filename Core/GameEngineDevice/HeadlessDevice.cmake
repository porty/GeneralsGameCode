# The headless device layer (Source/HeadlessDevice, Include/HeadlessDevice):
# what a native process without a renderer, audio device, input or window
# supplies in place of the W3D, Win32 and Miles devices, so the production
# engine (GameEngine::init, GameLogic, replays) runs over real game data: the
# game engine and client factories, the module factory (W3D draw module names,
# with the logic part of W3DModelDraw over the .w3d models' bones), the function
# lexicon's names, the terrain logic, and the renderer globals the engine names.
# Native builds only (Linux, macOS); the Windows targets do not use it.
#
#   include(Core/GameEngineDevice/HeadlessDevice.cmake)
#   rts_add_headless_device(TARGET ENGINE GAME)
#
# TARGET: the OBJECT library to create; ENGINE: the game engine target whose
# objects it is linked with (z_gameengine or g_gameengine), compiled with the
# same include directories, definitions and options (RTS_DEBUG and the memory
# options change class layouts); GAME: that game's code directory (GeneralsMD or
# Generals), whose WW3D2 hierarchy units and W3DFileSystem are compiled in.
# Engine owners are linked from the engine objects, never stood in for.

set(RTS_HEADLESS_DEVICE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")

# Compile TARGET like ENGINE (default z_gameengine).
function(rts_headless_like_engine target)
 set(engine z_gameengine)
 if(ARGC GREATER 1)
  set(engine ${ARGV1})
 endif()
 foreach(property INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES)
  set_property(TARGET ${target} APPEND PROPERTY ${property} $<TARGET_PROPERTY:${engine},${property}>)
 endforeach()
 target_include_directories(${target} PRIVATE ${RTS_HEADLESS_DEVICE_ROOT}/Core/GameEngineDevice/Include)
endfunction()

function(rts_add_headless_device target engine game)
 set(root ${RTS_HEADLESS_DEVICE_ROOT})
 set(device ${root}/Core/GameEngineDevice/Source/HeadlessDevice)
 add_library(${target} OBJECT
  ${device}/HeadlessGameEngine.cpp
  ${device}/HeadlessDrawModules.cpp
  ${device}/HeadlessModelDraw.cpp
  ${device}/HeadlessW3D.cpp
  ${device}/HeadlessFunctionLexicon.cpp
  ${device}/HeadlessTerrain.cpp
  ${device}/HeadlessRendererGlobals.cpp
  ${device}/HeadlessWW3DGlobals.cpp
  ${device}/HeadlessMinimumRequirements.cpp
  # The device-free audio manager (not in the Windows engine library, which uses
  # MilesAudioManagerDummy) and the standard C++ file system.
  ${root}/Core/GameEngine/Source/Common/Audio/AudioManagerDummy.cpp
  ${root}/Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFile.cpp
  ${root}/Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFileSystem.cpp
  ${root}/Core/Libraries/Source/WWVegas/WW3D2/texturefiltermode.cpp
  # The renderer-free part of WW3D2 the headless W3DModelDraw uses for model
  # bones (HeadlessW3D.h): hierarchies, animations and their managers, and
  # W3DFileSystem, which finds .w3d files as on Windows. Unchanged sources.
  ${root}/Core/Libraries/Source/WWVegas/WW3D2/htree.cpp
  ${root}/Core/Libraries/Source/WWVegas/WW3D2/hanim.cpp
  ${root}/Core/Libraries/Source/WWVegas/WW3D2/hcanim.cpp
  ${root}/Core/Libraries/Source/WWVegas/WW3D2/pivot.cpp
  ${root}/Core/Libraries/Source/WWVegas/WW3D2/w3dexclusionlist.cpp
  ${root}/${game}/Code/Libraries/Source/WWVegas/WW3D2/htreemgr.cpp
  ${root}/${game}/Code/Libraries/Source/WWVegas/WW3D2/hanimmgr.cpp
  ${root}/${game}/Code/Libraries/Source/WWVegas/WW3D2/hrawanim.cpp
  ${root}/${game}/Code/Libraries/Source/WWVegas/WW3D2/hmorphanim.cpp
  ${root}/${game}/Code/Libraries/Source/WWVegas/WW3D2/motchan.cpp
  ${root}/${game}/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DFileSystem.cpp)
 rts_headless_like_engine(${target} ${engine})
 target_include_directories(${target} PRIVATE
  ${root}/${game}/Code/Libraries/Source/WWVegas/WW3D2
  ${root}/Core/Libraries/Source/WWVegas/WW3D2
  ${root}/${game}/Code/GameEngineDevice/Include)
endfunction()
