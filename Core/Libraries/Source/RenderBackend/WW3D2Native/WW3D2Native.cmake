# What the renderer libraries (z_ww3d2, g_ww3d2) need natively besides the
# D3D8 shim to link (docs/renderer-backend-design.md, section 9, "The link of
# the renderer"): native units compiled into each library with its own flags,
# included by D3D8Shim.cmake (native builds with RTS_BUILD_RENDER_BACKEND on;
# a Windows build never sees this directory).
#
#   WWMathD3D.cpp      WWMath's To_D3DMATRIX / To_D3DXMATRIX / To_Matrix4x4
#                      (matrix4.cpp / matrix3d.cpp define them under _WIN32)
#   Registry.cpp       RegistryClass (WWLib's registry.cpp is Windows-only)
#   DX8WebBrowser.cpp  DX8WebBrowser without a browser (dx8webbrowser.cpp is
#                      left out natively)
#   SphereLoaderDebug.cpp  the sphere loader where sphereobj.cpp is left out
#                      (debug builds: its pointer-to-int assertion)
#
# and WW3D2's own animatedsoundmgr.cpp, unchanged, against empty stand-ins for
# the WWAudio headers it includes and does not use (AudioStandIns, before the
# real ones for that unit only: -iquote is searched before -I for quoted
# includes). The W3D memory pool (createW3DMemPool and its two siblings) is
# not here: the game engine defines it (GameMemory.cpp), WWStub's
# wwallocstub.cpp for a link without the engine.

# A cache entry: the function runs deferred, in the top-level directory.
set(rts_ww3d2_native_root "${CMAKE_CURRENT_LIST_DIR}" CACHE INTERNAL "WW3D2Native directory")

function(rts_ww3d2_native_attach target)
 target_sources(${target} PRIVATE
  ${rts_ww3d2_native_root}/WWMathD3D.cpp
  ${rts_ww3d2_native_root}/Registry.cpp
  ${rts_ww3d2_native_root}/DX8WebBrowser.cpp
  ${rts_ww3d2_native_root}/SphereLoaderDebug.cpp)
 # sphereobj.cpp is left out of debug builds (D3D8Shim.cmake): the stand-in
 # loader there, an empty unit otherwise (the same unit count either way).
 if(RTS_BUILD_OPTION_DEBUG)
  set_source_files_properties(${rts_ww3d2_native_root}/SphereLoaderDebug.cpp TARGET_DIRECTORY ${target} PROPERTIES
   COMPILE_DEFINITIONS RTS_WW3D2_NATIVE_NO_SPHEREOBJ)
 endif()
 get_target_property(sources ${target} SOURCES)
 if(TARGET corei_ww3d2)
  get_target_property(shared corei_ww3d2 INTERFACE_SOURCES)
  list(APPEND sources ${shared})
 endif()
 foreach(source ${sources})
  get_filename_component(name ${source} NAME)
  if(name STREQUAL "animatedsoundmgr.cpp")
   set_source_files_properties(${source} TARGET_DIRECTORY ${target} PROPERTIES
    COMPILE_OPTIONS "-iquote;${rts_ww3d2_native_root}/AudioStandIns")
  endif()
 endforeach()
endfunction()
