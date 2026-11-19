# The platform layer's devices for native builds (phase 1, renderer
# independent): an SDL3 window with keyboard and mouse
# (Source/SDL3Device, RTS_BUILD_SDL3_DEVICE) and an OpenAL Soft audio manager
# (Source/OpenALDevice, RTS_BUILD_OPENAL_AUDIO; MP3 music through libmpg123).
# Both are off by default and need the libraries (the SDL3 and OpenAL Soft CMake
# packages, libmpg123 through pkg-config). The Windows targets do not use them;
# the Windows devices are unchanged.
#
#   include(Core/GameEngineDevice/PlatformDevices.cmake)
#   rts_add_platform_devices(TARGET ENGINE)
#
# TARGET: an OBJECT library with the enabled devices, compiled like ENGINE (a
# game engine target), linking the libraries; nothing if neither is enabled.

option(RTS_BUILD_SDL3_DEVICE "Native builds: the SDL3 window, keyboard and mouse device (needs SDL3)" OFF)
option(RTS_BUILD_OPENAL_AUDIO "Native builds: the OpenAL Soft audio manager (needs OpenAL Soft)" OFF)

if(RTS_BUILD_SDL3_DEVICE)
 # 3.4: the native W3D client's OS cursors are SDL animated cursors
 # (SDL_CreateAnimatedCursor, new in SDL 3.4.0; W3DNativeMouse.cpp). Required,
 # not worked around: no static-frame fallback is kept.
 find_package(SDL3 3.4 REQUIRED CONFIG)
endif()
if(RTS_BUILD_OPENAL_AUDIO)
 find_package(OpenAL REQUIRED CONFIG)
 find_package(PkgConfig REQUIRED)
 pkg_check_modules(RTS_MPG123 REQUIRED IMPORTED_TARGET libmpg123)
endif()

set(RTS_PLATFORM_DEVICES_ROOT "${CMAKE_CURRENT_LIST_DIR}")

function(rts_add_platform_devices target engine)
 set(device ${RTS_PLATFORM_DEVICES_ROOT}/Source)
 set(sources)
 if(RTS_BUILD_SDL3_DEVICE)
  list(APPEND sources
   ${device}/SDL3Device/GameClient/SDL3Keyboard.cpp
   ${device}/SDL3Device/GameClient/SDL3Mouse.cpp
   ${device}/SDL3Device/GameClient/SDL3Window.cpp)
 endif()
 if(RTS_BUILD_OPENAL_AUDIO)
  list(APPEND sources
   ${device}/OpenALDevice/OpenALAudioFile.cpp
   ${device}/OpenALDevice/OpenALAudioManager.cpp)
 endif()
 if(NOT sources)
  return()
 endif()
 add_library(${target} OBJECT ${sources})
 rts_headless_like_engine(${target} ${engine})
 if(RTS_BUILD_SDL3_DEVICE)
  target_link_libraries(${target} PUBLIC SDL3::SDL3)
  target_compile_definitions(${target} PUBLIC RTS_HAVE_SDL3_DEVICE=1)
 endif()
 if(RTS_BUILD_OPENAL_AUDIO)
  target_link_libraries(${target} PUBLIC OpenAL::OpenAL PkgConfig::RTS_MPG123)
  target_compile_definitions(${target} PUBLIC RTS_HAVE_OPENAL_AUDIO=1)
 endif()
endfunction()
