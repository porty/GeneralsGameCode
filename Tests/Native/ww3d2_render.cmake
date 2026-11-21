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

# The engine-text undefined behaviour the vptr check reports on these paths,
# suppressed by type (Data/ubsan_ww3d2.supp says what and why); an engine
# assertion (WWASSERT and DEBUG_ASSERTCRASH print "ASSERTION FAILURE" in
# debug builds: a failing DX8CALL is one) fails the tests.
set(rts_ww3d2_ubsan "UBSAN_OPTIONS=print_stacktrace=1:suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/ubsan_ww3d2.supp")
set(rts_ww3d2_fail "FAIL|ASSERTION FAILURE|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")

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
 # The whole renderer library linked (every object), without the engine: the
 # W3D memory pool from WWStub. The link is the closure check; the program
 # checks the native units that close it (ww3d2_link.cpp).
 add_executable(native_ww3d2_link_${game}_test ww3d2_link.cpp)
 rts_native_like_renderer(native_ww3d2_link_${game}_test ${renderer})
 target_link_libraries(native_ww3d2_link_${game}_test PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,${renderer}>" rts_d3d8_shim
  core_wwstub core_wwlib core_wwmath core_wwdebug core_libraries core_debug core_profile_legacy core_compression)
 # Run inside its scratch directory: debug builds write WW3D2's asset_report.txt
 # (AssetStatusClass, at exit) to the working directory.
 add_test(NAME native_ww3d2_link_${game} COMMAND sh -c "rm -rf \"$1\" && mkdir -p \"$1\" && cd \"$1\" && exec \"$0\" \"$1\""
  $<TARGET_FILE:native_ww3d2_link_${game}_test> ${CMAKE_CURRENT_BINARY_DIR}/ww3d2_link_${game})
 # FontCharsClass's Blit_Char checks read the bitmap font's 'A' (its bar
 # across the middle): the bitmap font pinned (batch 41; the TrueType glyphs
 # are d3d8_shim_truetype.cpp's and the menu tests').
 set_tests_properties(native_ww3d2_link_${game} PROPERTIES TIMEOUT 60 ENVIRONMENT "${rts_ww3d2_ubsan};RTS_NATIVE_FONT=bitmap"
  FAIL_REGULAR_EXPRESSION "${rts_ww3d2_fail}")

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
  ENVIRONMENT "${rts_ww3d2_ubsan}" FAIL_REGULAR_EXPRESSION "${rts_ww3d2_fail}")
 # The same at the budget policy's floor (D3D8Shim/Budget.h: 1 GiB, what a host
 # with 2 GiB or less available gets): the default run's budget depends on the
 # host's available memory, this one does not, and both must give the pins.
 if(game STREQUAL "zh")
  add_test(NAME native_retail_${game}_ww3d2_render_floor
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_render.sh ${model_game} $<TARGET_FILE:${exe}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_ww3d2_render_floor ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_ww3d2_render_floor_out)
  set_tests_properties(native_retail_${game}_ww3d2_render_floor PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "${rts_ww3d2_ubsan};RTS_D3D8_SHIM_BUDGET_MIB=1024" FAIL_REGULAR_EXPRESSION "${rts_ww3d2_fail}")
 endif()
 # With the OpenGL backend: the same calls drive a GL device (llvmpipe through
 # SDL's offscreen driver) and the software device below a mirror
 # (render_mirror.h); the software checks and pins hold, the GL frames are
 # compared with the software frames under the tolerance rule of
 # renderer-backend-design.md section 11, and the llvmpipe frame is pinned
 # (retail_<game>_ww3d2_gl_<model>). 77 without a GL context.
 if(TARGET rts_render_backend_gl)
  target_compile_definitions(${exe} PRIVATE RTS_WW3D2_RENDER_GL)
  target_link_libraries(${exe} PRIVATE rts_d3d8_shim_gl rts_render_backend_gl SDL3::SDL3)
  add_test(NAME native_retail_${game}_ww3d2_render_gl
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_render.sh ${model_game} $<TARGET_FILE:${exe}>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_ww3d2_render_gl ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_ww3d2_render_gl_out --gl)
  set_tests_properties(native_retail_${game}_ww3d2_render_gl PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS retail
   ENVIRONMENT "${rts_ww3d2_ubsan};LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0"
   FAIL_REGULAR_EXPRESSION "${rts_ww3d2_fail}")
  # The same in the shim's SDL3 / OpenGL window (hidden): the window shows the
  # presented frame, and a lost context is recovered by WW3D::Begin_Render's
  # own reset. Zero Hour only (the path is the same code in both games).
  if(game STREQUAL "zh")
   add_test(NAME native_retail_${game}_ww3d2_render_window
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_render.sh ${model_game} $<TARGET_FILE:${exe}>
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_ww3d2_render_window ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt
     ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_ww3d2_render_window_out --window)
   set_tests_properties(native_retail_${game}_ww3d2_render_window PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS retail
    ENVIRONMENT "${rts_ww3d2_ubsan};LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0"
    FAIL_REGULAR_EXPRESSION "${rts_ww3d2_fail}")
  endif()
 endif()
endfunction()

# The native RegistryClass (WW3D2Native/Registry.cpp) compiled into a program
# of its own, like the renderer library (one renderer's flags suffice: the
# unit is the same in both), so that its phases run as separate processes
# (restarts) and a mutant rebuilds one unit (tools/ww3d2_native_mutants.py).
if(RTS_BUILD_ZEROHOUR)
 set(rts_registry_renderer z_ww3d2)
else()
 set(rts_registry_renderer g_ww3d2)
endif()
add_executable(native_ww3d2_registry_test ww3d2_registry.cpp
 ${PROJECT_SOURCE_DIR}/Core/Libraries/Source/RenderBackend/WW3D2Native/Registry.cpp)
rts_native_like_renderer(native_ww3d2_registry_test ${rts_registry_renderer})
target_link_libraries(native_ww3d2_registry_test PRIVATE core_wwstub core_wwlib core_wwdebug core_libraries core_debug
 core_profile_legacy core_compression)
add_test(NAME native_ww3d2_registry COMMAND sh -c "rm -rf \"$1\" && mkdir -p \"$1\" && exec \"$0\" \"$1\""
 $<TARGET_FILE:native_ww3d2_registry_test> ${CMAKE_CURRENT_BINARY_DIR}/ww3d2_registry)
set_tests_properties(native_ww3d2_registry PROPERTIES TIMEOUT 300 ENVIRONMENT "${rts_ww3d2_ubsan}"
 FAIL_REGULAR_EXPRESSION "${rts_ww3d2_fail}")

# The renderer and engine targets are defined after Tests/Native: named here,
# resolved when the build is generated.
if(RTS_BUILD_ZEROHOUR)
 rts_add_ww3d2_render(zh z_ww3d2 z_gameengine native_engine GeneralsMD)
endif()
if(RTS_BUILD_GENERALS)
 rts_add_ww3d2_render(generals g_ww3d2 g_gameengine native_engine_generals Generals)
endif()


# The native W3D client over the GL window (batch 37).
include(${CMAKE_CURRENT_LIST_DIR}/w3d_display.cmake)
