# The native Direct3D 8 compatibility shim (docs/renderer-backend-design.md,
# "The D3D8 compatibility shim"): D3D8/D3DX headers with the SDK's names and
# values, the Win32/COM declarations the renderer touches, and the D3D8
# interfaces implemented over rb::Device. Native builds with
# RTS_BUILD_RENDER_BACKEND on only (RenderBackend.cmake includes this file);
# a Windows build never sees this directory.
#
# Defines rts_d3d8_shim (static library) and, once the whole project is
# configured, puts the shim's include directory first on the renderer
# library targets (z_ww3d2, g_ww3d2) so that their units compile natively
# against it. Those targets are not part of a native build's default link
# (GeneralsMD/Code/Libraries/Source/WWVegas/CMakeLists.txt); their units are
# compiled and counted by native_d3d8_shim_ww3d2_compile.

if(WIN32)
 return()
endif()

set(rts_d3d8_shim_root "${CMAKE_CURRENT_LIST_DIR}")

add_library(rts_d3d8_shim STATIC
 ${rts_d3d8_shim_root}/Source/Direct3D8.cpp
 ${rts_d3d8_shim_root}/Source/Device8.cpp
 ${rts_d3d8_shim_root}/Source/Resources8.cpp
 ${rts_d3d8_shim_root}/Source/Formats.cpp
 ${rts_d3d8_shim_root}/Source/D3DX8.cpp
 ${rts_d3d8_shim_root}/Source/D3DXAssemble.cpp
 ${rts_d3d8_shim_root}/Source/Win32.cpp
 # The Win32 window, GDI and Video for Windows calls the renderer makes above
 # the D3D8 seam (D3D8Shim/Window.h; docs/renderer-backend-design.md, section 9).
 ${rts_d3d8_shim_root}/Source/WinUser.cpp
 ${rts_d3d8_shim_root}/Source/WinGdi.cpp
 ${rts_d3d8_shim_root}/Source/BitmapFont.cpp
 # TrueType glyphs through stb_truetype (batch 41; the font files are found
 # at run time: TrueTypeFont.h).
 ${rts_d3d8_shim_root}/Source/TrueTypeFont.cpp
 ${rts_d3d8_shim_root}/Source/Vfw.cpp
 # The native client's display modes and full-screen state (batch 43; pure,
 # the SDL side is GLWindow.cpp's: D3D8Shim/DisplayModes.h).
 ${rts_d3d8_shim_root}/Source/DisplayModes.cpp)
target_include_directories(rts_d3d8_shim BEFORE PUBLIC ${rts_d3d8_shim_root}/Include)
# Validation.h's shader token parse: the shim measures the engine's token
# arrays to their END tokens with the backend's own rules.
target_include_directories(rts_d3d8_shim PRIVATE ${rts_render_backend_root}/Source)
target_link_libraries(rts_d3d8_shim PUBLIC rts_render_backend deps_utility ${CMAKE_DL_LIBS})
# stb_truetype.h from the repository's stb dependency (cmake/stb.cmake: a
# pinned commit of TheSuperHackers/stb, public domain / MIT).
target_link_libraries(rts_d3d8_shim PRIVATE stb)
target_compile_features(rts_d3d8_shim PUBLIC cxx_std_17)

# The renderer's units against the shim: its include directory first (before
# the targets' own), so <windows.h>, <d3d8.h>, <d3dx8*.h>, <ddraw.h> and the
# other headers listed in Include/ resolve to the shim's.
#
# Two of the renderer's units are left out natively (docs/renderer-backend-
# design.md, section 9, says why and what replaces them): soundrobj.cpp plays
# sounds through WWAudio, which is the Miles SDK's (natively: the OpenAL audio
# device's, a later step; nothing the renderer links names its class), and
# dx8webbrowser.cpp embeds Internet Explorer through COM (comutil.h, comip.h,
# the EABrowserEngine type library); natively there is no browser, as in the
# device layer (W3DWebBrowser): WW3D2Native/DX8WebBrowser.cpp answers its
# calls. animatedsoundmgr.cpp (batch 33 left it out too) compiles natively
# against empty WWAudio headers (WW3D2Native.cmake).
# In debug builds (RTS_BUILD_OPTION_DEBUG) sphereobj.cpp is left out too: its
# WWASSERT at line 1673 casts pointers to int, an error on 64-bit targets that
# only builds with RTS_DEBUG compile (engine text, an upstream fix);
# WW3D2Native/SphereLoaderDebug.cpp gives the asset manager its loader.
set(rts_d3d8_shim_excluded soundrobj.cpp dx8webbrowser.cpp)
if(RTS_BUILD_OPTION_DEBUG)
 list(APPEND rts_d3d8_shim_excluded sphereobj.cpp)
endif()
set(RTS_D3D8_SHIM_RENDERER_EXCLUDED ${rts_d3d8_shim_excluded}
 CACHE INTERNAL "z_ww3d2 / g_ww3d2 units not compiled natively")
include(${rts_d3d8_shim_root}/../WW3D2Native/WW3D2Native.cmake)
function(rts_d3d8_shim_attach_renderer root)
 foreach(target z_ww3d2 g_ww3d2)
  if(TARGET ${target})
   # The shared units come through corei_ww3d2's interface sources.
   get_target_property(sources ${target} SOURCES)
   if(TARGET corei_ww3d2)
    get_target_property(shared corei_ww3d2 INTERFACE_SOURCES)
    list(APPEND sources ${shared})
   endif()
   foreach(source ${sources})
    get_filename_component(name ${source} NAME)
    if(name IN_LIST RTS_D3D8_SHIM_RENDERER_EXCLUDED)
     set_source_files_properties(${source} TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY ON)
    endif()
   endforeach()
   rts_ww3d2_native_attach(${target})
   target_include_directories(${target} BEFORE PRIVATE ${root}/Include)
   target_link_libraries(${target} PRIVATE rts_d3d8_shim)
   # (-fno-strict-aliasing: every native unit has it since batch 35b,
   # cmake/compilers.cmake; DX8Wrapper::Set_Light_Environment stores a
   # Vector3 through a reference into a D3DLIGHT8's colour, which GCC -O2
   # dropped without it. native_strict_aliasing_flags checks the flag.)
   # The renderer's units are written against a precompiled header that
   # includes <windows.h> (its WW3D2/CMakeLists.txt): several use Win32 and
   # MSVC C runtime names (HFONT, lstrcpy, _strdup, HKEY in WWLib/registry.h)
   # without including it themselves. Where precompiled headers are disabled
   # (the Clang presets), the shim's <windows.h> is force-included instead,
   # which is what the precompiled header gives them. Not with a precompiled
   # header: an -include before it would keep GCC from using it.
   if(CMAKE_DISABLE_PRECOMPILE_HEADERS)
    target_compile_options(${target} PRIVATE "SHELL:-include ${root}/Include/windows.h")
   endif()
  endif()
 endforeach()
endfunction()
# Deferred to the end of the top-level directory (the renderer targets are
# defined after Tests/Native); a deferred call's arguments are evaluated when
# it runs, so the path is substituted now.
cmake_language(EVAL CODE
 "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL rts_d3d8_shim_attach_renderer [[${rts_d3d8_shim_root}]])")

# The W3D device libraries (z_gameenginedevice, g_gameenginedevice), batch 37:
# the shim's include directory first, the seven units that need Win32
# messages, DirectInput, COM/ATL or Miles left out (Tests/Native/Data/
# w3d_device_expected.txt says why; natively the SDL3, OpenAL and Std devices
# do their jobs), and W3DMouse, which compiles but derives from Win32Mouse
# (W3DGameClient.h's native shadow creates the SDL3 mouse instead). Not part of a native build's default link either: the native
# W3D client test links them (Tests/Native/w3d_display.cmake).
set(RTS_D3D8_SHIM_DEVICE_EXCLUDED W3DWebBrowser.cpp MilesAudioManager.cpp Win32GameEngine.cpp Win32LocalFileSystem.cpp
 Win32OSDisplay.cpp Win32DIKeyboard.cpp Win32Mouse.cpp W3DMouse.cpp
 CACHE INTERNAL "z_gameenginedevice / g_gameenginedevice units not compiled natively")
function(rts_d3d8_shim_attach_device root)
 foreach(target z_gameenginedevice g_gameenginedevice)
  if(TARGET ${target})
   get_target_property(sources ${target} SOURCES)
   if(TARGET corei_gameenginedevice_private)
    get_target_property(shared corei_gameenginedevice_private INTERFACE_SOURCES)
    if(shared)
     list(APPEND sources ${shared})
    endif()
   endif()
   # The target's sources are named relative to its own directory.
   get_target_property(dir ${target} SOURCE_DIR)
   foreach(source ${sources})
    get_filename_component(name ${source} NAME)
    if(name IN_LIST RTS_D3D8_SHIM_DEVICE_EXCLUDED)
     get_filename_component(path ${source} ABSOLUTE BASE_DIR ${dir})
     set_source_files_properties(${path} TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY ON)
    endif()
   endforeach()
   target_include_directories(${target} BEFORE PRIVATE ${root}/Include)
   target_link_libraries(${target} PRIVATE rts_d3d8_shim)
   if(CMAKE_DISABLE_PRECOMPILE_HEADERS)
    target_compile_options(${target} PRIVATE "SHELL:-include ${root}/Include/windows.h")
   endif()
  endif()
 endforeach()
endfunction()
cmake_language(EVAL CODE
 "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL rts_d3d8_shim_attach_device [[${rts_d3d8_shim_root}]])")
