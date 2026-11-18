# The real renderer (z_ww3d2 / g_ww3d2) linked natively over the D3D8 shim and
# the software device: a retail model drawn by WW3D2 itself through DX8Wrapper,
# compared with the synthetic render of the same model (ww3d2_render.cpp;
# docs/renderer-backend-design.md, section 9). Included by d3d8_shim.cmake
# (RTS_BUILD_RENDER_BACKEND on).
#
# Two halves compiled two ways: ww3d2_render.cpp like the renderer library
# (against the shim's headers), and the engine side (the file systems,
# W3DFileSystem, retail_render.cpp's synthetic render) like the game engine;
# the renderer library is linked before the engine archive, so the renderer's
# own globals and WW3D2 objects are the library's (HeadlessWW3DGlobals.cpp).

# Compile TARGET like RENDERER (its include directories, the shim's first, its
# definitions and options; not its precompiled header).
function(rts_native_like_renderer target renderer)
 foreach(property INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES)
  set_property(TARGET ${target} APPEND PROPERTY ${property} $<TARGET_PROPERTY:${renderer},${property}>)
 endforeach()
endfunction()

# GAME: zh or generals; RENDERER, ENGINE_TARGET (the game engine target the
# engine half is compiled like), ENGINE_ARCHIVE (the native engine archive),
# GAME_DIR (GeneralsMD or Generals).
function(rts_add_ww3d2_render game renderer engine_target engine_archive game_dir)
 set(engine_lib native_ww3d2_render_engine_${game})
 add_library(${engine_lib} STATIC ww3d2_render_engine.cpp retail_render.cpp Headless/headless_startup.cpp)
 rts_native_like_gameengine(${engine_lib} ${engine_target})
 target_compile_definitions(${engine_lib} PRIVATE RTS_RETAIL_RENDER_LIBRARY)
 target_include_directories(${engine_lib} PRIVATE ${PROJECT_SOURCE_DIR}/${game_dir}/Code/GameEngineDevice/Include)
 target_link_libraries(${engine_lib} PUBLIC ${engine_archive} rts_render_backend)

 set(exe native_ww3d2_render_${game}_test)
 add_executable(${exe} ww3d2_render.cpp)
 rts_native_like_renderer(${exe} ${renderer})
 target_include_directories(${exe} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
 # The renderer first: its objects define what the engine archive's headless
 # stand-ins would otherwise supply.
 target_link_libraries(${exe} PRIVATE ${renderer} rts_d3d8_shim ${engine_lib})

 # The retail fire hydrant (retail_render.sh: isolated, the install unchanged).
 if(game STREQUAL "zh")
  set(model_game zh)
 else()
  set(model_game generals)
 endif()
 add_test(NAME native_retail_${game}_ww3d2_render
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_render.sh ${model_game} $<TARGET_FILE:${exe}>
   ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_ww3d2_render ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt
   ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_ww3d2_render_out)
 set_tests_properties(native_retail_${game}_ww3d2_render PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS retail
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
endfunction()

# The renderer and engine targets are defined after Tests/Native: named here,
# resolved when the build is generated.
if(RTS_BUILD_ZEROHOUR)
 rts_add_ww3d2_render(zh z_ww3d2 z_gameengine native_engine GeneralsMD)
endif()
if(RTS_BUILD_GENERALS)
 rts_add_ww3d2_render(generals g_ww3d2 g_gameengine native_engine_generals Generals)
endif()
