# The OpenGL 3.3 core backend (Core/Libraries/Source/RenderBackend/GL,
# RTS_BUILD_RENDER_BACKEND_GL, off by default; docs/renderer-backend-design.md,
# section 11) against the software reference backend. Included by
# render_backend.cmake.
#
# The test makes its own GL context: SDL3's offscreen video driver with Mesa's
# llvmpipe through EGL (it sets SDL_VIDEO_DRIVER, LIBGL_ALWAYS_SOFTWARE,
# GALLIUM_DRIVER and glvnd's Mesa vendor file unless they are set), and exits
# 77 (skipped) saying why when no GL 3.3 core context can be created.
if(TARGET rts_render_backend_gl)
 add_executable(native_render_backend_gl_test render_backend_gl.cpp)
 target_link_libraries(native_render_backend_gl_test PRIVATE rts_render_backend_gl SDL3::SDL3 Threads::Threads)
 # Mesa, LLVM and the GL dispatch libraries keep allocations past exit (not
 # the backend's): suppressed for LeakSanitizer by library; ThreadSanitizer
 # ignores the races it reports inside llvmpipe (Data/render_backend_gl.tsan.supp).
 set(rts_render_backend_gl_env "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0"
  "TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.tsan.supp")
 # Every scene against the software device (images within each scene's
 # documented tolerance), the composite's command stream, GL-only features,
 # 12 seeds x 1500 random calls in lockstep with a software device, a lock
 # written from another thread; no GL error, debug message or shader log.
 add_test(NAME native_render_backend_gl COMMAND native_render_backend_gl_test)
 set_tests_properties(native_render_backend_gl PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77
  ENVIRONMENT "${rts_render_backend_gl_env}"
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 # The same scenes with GLDeviceOptions::debug off (the game's devices: no
 # glGetError after every call, no KHR_debug; errors drained around
 # transfers and allocations only), 2 lockstep seeds.
 add_test(NAME native_render_backend_gl_release COMMAND native_render_backend_gl_test --release-devices --seeds 2)
 set_tests_properties(native_render_backend_gl_release PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77
  ENVIRONMENT "${rts_render_backend_gl_env}"
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 # The lock written from another thread across presented frames alone, for
 # the TSan tree (label thread).
 add_test(NAME native_render_backend_gl_threads COMMAND native_render_backend_gl_test --threads)
 set_tests_properties(native_render_backend_gl_threads PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 LABELS thread
  ENVIRONMENT "${rts_render_backend_gl_env}"
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 # In a ThreadSanitizer tree: a race planted on purpose (a locked texture's
 # texels written on another thread while a test-only hook uploads the level,
 # decoding it in the backend's own code) must be reported under the
 # suppressions above: they cannot hide the render backend's memory.
 if(RTS_BUILD_OPTION_TSAN)
  add_test(NAME native_render_backend_gl_tsan_planted COMMAND native_render_backend_gl_test --planted-race)
  set_tests_properties(native_render_backend_gl_tsan_planted PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 LABELS thread
   ENVIRONMENT "${rts_render_backend_gl_env}"
   PASS_REGULAR_EXPRESSION "WARNING: ThreadSanitizer: data race")
 endif()
 # More of the lockstep comparison (ctest_matrix.sh --long): seeds 13-112 of
 # 3000 calls, and 400 random scenes compared image against image (seeds
 # 13-412).
 add_test(NAME native_render_backend_gl_long COMMAND native_render_backend_gl_test --first 13 --seeds 100 --calls 3000 --image-seeds 400)
 set_tests_properties(native_render_backend_gl_long PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS long
  ENVIRONMENT "${rts_render_backend_gl_env}"
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
endif()
