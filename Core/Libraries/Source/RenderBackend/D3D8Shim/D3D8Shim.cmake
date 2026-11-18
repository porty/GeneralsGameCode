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
 ${rts_d3d8_shim_root}/Source/Win32.cpp)
target_include_directories(rts_d3d8_shim BEFORE PUBLIC ${rts_d3d8_shim_root}/Include)
# Validation.h's shader token parse: the shim measures the engine's token
# arrays to their END tokens with the backend's own rules.
target_include_directories(rts_d3d8_shim PRIVATE ${rts_render_backend_root}/Source)
target_link_libraries(rts_d3d8_shim PUBLIC rts_render_backend deps_utility ${CMAKE_DL_LIBS})
target_compile_features(rts_d3d8_shim PUBLIC cxx_std_17)

# The renderer's units against the shim: its include directory first (before
# the targets' own), so <windows.h>, <d3d8.h>, <d3dx8*.h>, <ddraw.h> and the
# other headers listed in Include/ resolve to the shim's.
function(rts_d3d8_shim_attach_renderer root)
 foreach(target z_ww3d2 g_ww3d2)
  if(TARGET ${target})
   target_include_directories(${target} BEFORE PRIVATE ${root}/Include)
   target_link_libraries(${target} PRIVATE rts_d3d8_shim)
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
