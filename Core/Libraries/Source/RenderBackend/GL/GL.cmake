# The OpenGL 3.3 core render backend (RenderBackend/GL.h; docs/renderer-
# backend-design.md, section 11): rb::Device on a GL context created through
# SDL3. Native builds only, with RTS_BUILD_RENDER_BACKEND_GL on (off by
# default), which needs RTS_BUILD_RENDER_BACKEND and the SDL3 CMake package.
# RenderBackend.cmake includes this file; a Windows build never sees it.
#
# Defines rts_render_backend_gl (static library) over rts_render_backend.

option(RTS_BUILD_RENDER_BACKEND_GL "Native builds: the OpenGL 3.3 core render backend (needs RTS_BUILD_RENDER_BACKEND and SDL3)" OFF)

if(NOT RTS_BUILD_RENDER_BACKEND_GL OR TARGET rts_render_backend_gl)
 return()
endif()
if(WIN32)
 message(FATAL_ERROR "RTS_BUILD_RENDER_BACKEND_GL is for native (non-Windows) builds")
endif()
if(NOT RTS_BUILD_RENDER_BACKEND)
 message(FATAL_ERROR "RTS_BUILD_RENDER_BACKEND_GL needs RTS_BUILD_RENDER_BACKEND=ON")
endif()
find_package(SDL3 REQUIRED CONFIG)

set(rts_render_backend_gl_root "${CMAKE_CURRENT_LIST_DIR}")
add_library(rts_render_backend_gl STATIC
 ${rts_render_backend_gl_root}/Source/GLApi.cpp
 ${rts_render_backend_gl_root}/Source/GLDevice.cpp
 ${rts_render_backend_gl_root}/Source/GLShaderGen.cpp)
# Validation.h and Texels.h: the software device's checks and codecs.
target_include_directories(rts_render_backend_gl PRIVATE ${rts_render_backend_root}/Source)
target_link_libraries(rts_render_backend_gl PUBLIC rts_render_backend PRIVATE SDL3::SDL3)
target_compile_features(rts_render_backend_gl PUBLIC cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
 # The CPU side computes the products the software device computes (the
 # world-view-projection, the normal matrix, the eye-space lights) the same way.
 target_compile_options(rts_render_backend_gl PRIVATE -ffp-contract=off)
endif()

# The shim's SDL3 / OpenGL window and its GL device factory
# (D3D8Shim/GLWindow.h): an SDL_WINDOW_OPENGL window with the HWND the shim's
# window calls answer for, CreateDevice for it giving a GL device presenting
# into it; the Win32 input and thread calls the shim leaves to the platform
# layer (WinPlatform.cpp). renderer-backend-design.md, section 12.
if(TARGET rts_d3d8_shim)
 add_library(rts_d3d8_shim_gl STATIC ${rts_render_backend_root}/D3D8Shim/Source/GLWindow.cpp
  ${rts_render_backend_root}/D3D8Shim/Source/WinPlatform.cpp)
 target_link_libraries(rts_d3d8_shim_gl PUBLIC rts_d3d8_shim rts_render_backend_gl SDL3::SDL3)
 target_compile_features(rts_d3d8_shim_gl PUBLIC cxx_std_17)
endif()
