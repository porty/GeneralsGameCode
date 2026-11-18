# The backend-neutral render device interface (rb::Device) and its offscreen
# software reference backend, for native builds (docs/renderer-backend-design.md).
# Off by default; nothing in the game or the Windows builds uses it yet.
#
#   include(Core/Libraries/Source/RenderBackend/RenderBackend.cmake)
#
# defines, with RTS_BUILD_RENDER_BACKEND on, the static library
# rts_render_backend (standard C++17, no platform or WW3D2 dependency) and,
# natively, rts_d3d8_shim (D3D8Shim/D3D8Shim.cmake) and, with
# RTS_BUILD_RENDER_BACKEND_GL, rts_render_backend_gl (GL/GL.cmake).

option(RTS_BUILD_RENDER_BACKEND "Native builds: the render backend interface, its offscreen software reference backend and the D3D8 compatibility shim" OFF)

if(RTS_BUILD_RENDER_BACKEND AND NOT TARGET rts_render_backend)
 set(rts_render_backend_root "${CMAKE_CURRENT_LIST_DIR}")
 add_library(rts_render_backend STATIC
  ${rts_render_backend_root}/Source/Common.cpp
  ${rts_render_backend_root}/Source/DetMath.cpp
  ${rts_render_backend_root}/Source/Recorder.cpp
  ${rts_render_backend_root}/Source/SoftwareDevice.cpp
  ${rts_render_backend_root}/Source/Texels.cpp)
 target_include_directories(rts_render_backend PUBLIC ${rts_render_backend_root}/Include)
 target_compile_features(rts_render_backend PUBLIC cxx_std_17)
 # Determinism of the reference images: no fused multiply-add contraction
 # (GCC contracts by default where the target has FMA, e.g. arm64).
 if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(rts_render_backend PRIVATE -ffp-contract=off)
 endif()
 # The native Direct3D 8 compatibility shim over rts_render_backend (native
 # builds only; D3D8Shim/D3D8Shim.cmake).
 include(${rts_render_backend_root}/D3D8Shim/D3D8Shim.cmake)
endif()
# The OpenGL 3.3 core backend (GL/GL.cmake: RTS_BUILD_RENDER_BACKEND_GL, off by
# default, native builds only).
include(${CMAKE_CURRENT_LIST_DIR}/GL/GL.cmake)
