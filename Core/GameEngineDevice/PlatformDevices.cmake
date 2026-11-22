# The platform layer's devices for native builds (phase 1, renderer
# independent): an SDL3 window with keyboard and mouse
# (Source/SDL3Device, RTS_BUILD_SDL3_DEVICE) and an OpenAL Soft audio manager
# (Source/OpenALDevice, RTS_BUILD_OPENAL_AUDIO; MP3 music through libmpg123).
# Both are off by default and need the libraries (the SDL3 and OpenAL Soft CMake
# packages, libmpg123 through pkg-config). The Windows targets do not use them;
# the Windows devices are unchanged.
#
# Movies (batch 42): RTS_BUILD_FFMPEG_VIDEO (OFF by default; ON requires the
# libraries, AUTO takes them when found) builds the native video player
# (Source/NativeVideoDevice: FFmpeg's Bink demuxer and decoders, linked from
# the system's shared libraries through pkg-config; nothing is vendored). It
# needs FFmpeg 5.1 or later's development files: libavformat, libavcodec,
# libavutil, libswscale and libswresample (Arch: ffmpeg; Debian / Ubuntu:
# libavformat-dev libavcodec-dev libavutil-dev libswscale-dev
# libswresample-dev; Fedora: ffmpeg-devel from RPM Fusion, or ffmpeg-free-devel
# if its build has the Bink decoders; macOS: Homebrew's ffmpeg), and an
# FFmpeg built with the bink demuxer and the binkvideo / binkaudio decoders
# (checked when a movie opens). rts_native_movie is its engine-free part
# (MoviePlayback.cpp), the platform layer's object library the engine's
# player (NativeVideoPlayer.cpp, RTS_HAVE_FFMPEG_VIDEO).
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

set(RTS_BUILD_FFMPEG_VIDEO OFF CACHE STRING "Native builds: the native video player over the system's FFmpeg (OFF, ON: required, AUTO: when found)")
set_property(CACHE RTS_BUILD_FFMPEG_VIDEO PROPERTY STRINGS OFF ON AUTO)
string(TOUPPER "${RTS_BUILD_FFMPEG_VIDEO}" rts_ffmpeg_choice)
set(RTS_FFMPEG_VIDEO FALSE)
if(rts_ffmpeg_choice STREQUAL "ON" OR rts_ffmpeg_choice STREQUAL "AUTO")
 if(WIN32)
  if(rts_ffmpeg_choice STREQUAL "ON")
   message(FATAL_ERROR "RTS_BUILD_FFMPEG_VIDEO is for native builds (Windows plays Bink through binkw32; upstream's FFmpeg player is RTS_BUILD_OPTION_FFMPEG)")
  endif()
 elseif(NOT TARGET rts_native_movie)
  find_package(PkgConfig)
  find_package(Threads REQUIRED)
  set(rts_ffmpeg_missing)
  set(rts_ffmpeg_targets)
  # (FFmpeg 5.1: AVChannelLayout and swr_alloc_set_opts2.)
  foreach(lib "libavformat>=59.27" "libavcodec>=59.37" "libavutil>=57.28" "libswscale>=6.7" "libswresample>=4.7")
   string(REGEX REPLACE "[>=].*" "" name "${lib}")
   if(PKG_CONFIG_FOUND)
    pkg_check_modules(RTS_FF_${name} QUIET IMPORTED_TARGET GLOBAL "${lib}")
   endif()
   if(RTS_FF_${name}_FOUND)
    list(APPEND rts_ffmpeg_targets PkgConfig::RTS_FF_${name})
   else()
    list(APPEND rts_ffmpeg_missing "${lib}")
   endif()
  endforeach()
  if(rts_ffmpeg_missing)
   string(REPLACE ";" ", " rts_ffmpeg_missing_text "${rts_ffmpeg_missing}")
   if(rts_ffmpeg_choice STREQUAL "ON")
    message(FATAL_ERROR "RTS_BUILD_FFMPEG_VIDEO=ON needs FFmpeg's development files through pkg-config; missing: ${rts_ffmpeg_missing_text} "
     "(all five: libavformat, libavcodec, libavutil, libswscale, libswresample; Core/GameEngineDevice/PlatformDevices.cmake names the packages). "
     "AUTO builds without movies instead.")
   endif()
   message(STATUS "RTS_BUILD_FFMPEG_VIDEO=AUTO: no movies (missing: ${rts_ffmpeg_missing_text})")
  else()
   set(RTS_FFMPEG_VIDEO TRUE)
   add_library(rts_native_movie STATIC ${CMAKE_CURRENT_LIST_DIR}/Source/NativeVideoDevice/MoviePlayback.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Include/NativeVideoDevice/MoviePlayback.h ${CMAKE_CURRENT_LIST_DIR}/Include/NativeVideoDevice/MovieAudio.h)
   target_include_directories(rts_native_movie PUBLIC ${CMAKE_CURRENT_LIST_DIR}/Include PRIVATE ${PROJECT_SOURCE_DIR}/Dependencies/Utility)
   target_compile_features(rts_native_movie PUBLIC cxx_std_17)
   target_link_libraries(rts_native_movie PRIVATE ${rts_ffmpeg_targets} Threads::Threads)
   # (The tests read FFmpeg's version and decode reference frames: its headers too.)
   add_library(rts_native_movie_ffmpeg INTERFACE)
   target_link_libraries(rts_native_movie_ffmpeg INTERFACE ${rts_ffmpeg_targets})
   message(STATUS "RTS_BUILD_FFMPEG_VIDEO: the native video player over FFmpeg ${RTS_FF_libavformat_VERSION} (libavformat)")
  endif()
 else()
  set(RTS_FFMPEG_VIDEO TRUE)
 endif()
elseif(NOT rts_ffmpeg_choice STREQUAL "OFF")
 message(FATAL_ERROR "RTS_BUILD_FFMPEG_VIDEO takes OFF, ON or AUTO (not '${RTS_BUILD_FFMPEG_VIDEO}')")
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
 if(RTS_FFMPEG_VIDEO)
  list(APPEND sources ${device}/NativeVideoDevice/NativeVideoPlayer.cpp)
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
 if(RTS_FFMPEG_VIDEO)
  target_link_libraries(${target} PUBLIC rts_native_movie)
  target_compile_definitions(${target} PUBLIC RTS_HAVE_FFMPEG_VIDEO=1)
 endif()
endfunction()
