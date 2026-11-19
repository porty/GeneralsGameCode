# The native W3D client (batch 37; docs/renderer-backend-design.md, section
# 12): the headless driver (Headless/engine_main.cpp) built a second time with
# RTS_NATIVE_W3D_CLIENT over the W3D device layer (z_gameenginedevice, built
# natively with the D3D8 shim attached), the linked renderer (z_ww3d2), the
# shim and the OpenGL backend, in the shim's SDL3 / OpenGL window (hidden, on
# SDL's offscreen driver). Zero Hour; with RTS_BUILD_RENDER_BACKEND_GL and
# RTS_BUILD_SDL3_DEVICE on. Included by ww3d2_render.cmake.
if(TARGET rts_d3d8_shim_gl AND RTS_BUILD_SDL3_DEVICE AND RTS_BUILD_ZEROHOUR)
 # The native client's own unit (Core/GameEngineDevice/Source/W3DNativeDevice:
 # the engine's factory, WinMain's globals, the application window over the
 # shim's GL window), compiled like the device library (its include
 # directories, the shim's first, and definitions; the libraries it links but
 # the one carrying the device's own sources).
 add_library(native_w3d_device_zh OBJECT ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeGameEngine.cpp)
 foreach(property INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES)
  set_property(TARGET native_w3d_device_zh APPEND PROPERTY ${property} $<TARGET_PROPERTY:z_gameenginedevice,${property}>)
 endforeach()
 target_link_libraries(native_w3d_device_zh PUBLIC zi_always zi_main corei_gameenginedevice_public z_gameengine rts_d3d8_shim_gl)
 rts_add_platform_devices(native_w3d_platform_zh z_gameengine)
 add_executable(native_w3d_engine Headless/engine_main.cpp Headless/w3d_frame.cpp Headless/main_globals.cpp
  ${PROJECT_SOURCE_DIR}/Core/GameEngine/Source/Common/Audio/AudioManagerDummy.cpp
  ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFile.cpp
  ${PROJECT_SOURCE_DIR}/Core/GameEngineDevice/Source/StdDevice/Common/StdLocalFileSystem.cpp
  $<TARGET_OBJECTS:z_gameengine>)
 rts_native_like_gameengine(native_w3d_engine)
 target_compile_definitions(native_w3d_engine PRIVATE RTS_NATIVE_W3D_CLIENT)
 # The device library and the renderer refer to each other: one group.
 target_link_libraries(native_w3d_engine PRIVATE native_w3d_device_zh native_w3d_platform_zh
  "$<LINK_GROUP:RESCAN,z_gameenginedevice,z_ww3d2>" rts_d3d8_shim_gl ${rts_native_engine_link_libraries})

 # The engine's UBSan findings on the W3D paths are suppressed by function,
 # each explained (Data/ubsan_w3d_client.supp). ASan's printf interceptor
 # (check_printf) is off: the money counter's transition logs an MSVC "%hs"
 # (GameWindowTransitionsStyles.cpp, CountUpTransition::init's DEBUG_LOG),
 # which the interceptor warns about ("unexpected format specifier") on the
 # first call; glibc prints it as %s (headless-milestone.md, batch 37).
 # A retail skirmish map drawn by W3DDisplay: the frame written as a PNG in the
 # run directory and checked for structure (Headless/w3d_frame.cpp), the GL
 # device without errors. 77 without the install, bwrap or a GL context.
 add_test(NAME native_retail_zh_w3d_frame
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail.sh zh $<TARGET_FILE:native_w3d_engine>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_zh_w3d_frame skirmish ${rts_retail_map} 1500)
 set_tests_properties(native_retail_zh_w3d_frame PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS retail
  ENVIRONMENT "ASAN_OPTIONS=check_printf=0;UBSAN_OPTIONS=print_stacktrace=1:suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/ubsan_w3d_client.supp;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0"
  FAIL_REGULAR_EXPRESSION "${rts_retail_fail}")
endif()
