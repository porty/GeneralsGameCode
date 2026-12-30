# The native Direct3D 8 compatibility shim (Core/Libraries/Source/RenderBackend/
# D3D8Shim, with RTS_BUILD_RENDER_BACKEND; docs/renderer-backend-design.md,
# "The D3D8 compatibility shim"). Included by render_backend.cmake.
if(TARGET rts_d3d8_shim)
 add_executable(native_d3d8_shim_test d3d8_shim.cpp d3d8_shim_inject.cpp alloc_inject.cpp)
 target_link_libraries(native_d3d8_shim_test PRIVATE rts_d3d8_shim)
 target_compile_definitions(native_d3d8_shim_test PRIVATE RTS_D3D8_SHIM_DEFAULT_BUDGET=${RTS_D3D8_SHIM_DEFAULT_BUDGET}ull)
 # Every adapter method's return codes, reference counts and state semantics
 # against D3D8's documented behavior, D3DX included.
 add_test(NAME native_d3d8_shim COMMAND native_d3d8_shim_test --unit)
 # The render backend's composite scene issued as D3D8 calls: the pinned image,
 # and the pinned command stream but for the one unbind D3D8 requires.
 add_test(NAME native_d3d8_shim_composite
  COMMAND native_d3d8_shim_test --composite --golden ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt)
 # DX8Wrapper's D3D8 call sequence (Init to Shutdown, a Reset between two
 # frames) drawing a triangle whose pixels are worked out by hand.
 add_test(NAME native_d3d8_shim_wrapper COMMAND native_d3d8_shim_test --wrapper)
 # Every creation path (and every other call that allocates) with each of its
 # allocations failing in turn (alloc_inject.h): out-of-memory codes, no
 # exception out of the API, nothing left referenced, counted or allocated.
 add_test(NAME native_d3d8_shim_inject COMMAND native_d3d8_shim_test --inject)
 set_tests_properties(native_d3d8_shim_inject PROPERTIES TIMEOUT 600
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 set_tests_properties(native_d3d8_shim native_d3d8_shim_composite native_d3d8_shim_wrapper PROPERTIES TIMEOUT 120
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 # The same composite through the shim onto a GL device (with
 # RTS_BUILD_RENDER_BACKEND_GL): the pinned stream, the image within the
 # composite's tolerance of the software run's; 77 without a GL context.
 if(TARGET rts_render_backend_gl)
  target_link_libraries(native_d3d8_shim_test PRIVATE rts_render_backend_gl SDL3::SDL3)
  target_compile_definitions(native_d3d8_shim_test PRIVATE RTS_D3D8_SHIM_TEST_GL=1)
  add_test(NAME native_d3d8_shim_composite_gl
   COMMAND native_d3d8_shim_test --composite-gl --golden ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt)
  set_tests_properties(native_d3d8_shim_composite_gl PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
   ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0"
   FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
  # The shim's SDL3 / OpenGL window (D3D8Shim/GLWindow.h): CreateDevice for
  # its HWND presents into it, resizes both ways, a reset to the new size, a
  # lost context recovered through TestCooperativeLevel / Reset; hidden, on
  # SDL's offscreen driver. 77 without a GL context.
  add_executable(native_d3d8_shim_gl_window_test d3d8_shim_gl_window.cpp)
  target_link_libraries(native_d3d8_shim_gl_window_test PRIVATE rts_d3d8_shim_gl)
  add_test(NAME native_d3d8_shim_gl_window COMMAND native_d3d8_shim_gl_window_test)
  set_tests_properties(native_d3d8_shim_gl_window PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
   ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0"
   FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
  # The native client's window state over SDL's own drivers (batch 43;
  # display_window.cpp): full screen, windowed sizes, exclusive modes and a
  # refusing platform with a GL device on the offscreen driver (shown on no
  # display), and the presenter over a dummy-driver window (no GL).
  add_executable(native_display_window_test display_window.cpp)
  target_link_libraries(native_display_window_test PRIVATE rts_d3d8_shim_gl)
  foreach(driver offscreen dummy)
   add_test(NAME native_display_window_${driver} COMMAND native_display_window_test ${driver})
   set_tests_properties(native_display_window_${driver} PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
    ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_gl.lsan.supp:print_suppressions=0"
    ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:"
    FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
  endforeach()
 endif()

 # The retail shaders: every compiled .pso / .vso of the archives passes the
 # shim's token parse, and every engine .nvp / .nvv source with a compiled
 # counterpart assembles (D3DXAssembleShader) to its retail tokens. The
 # installs are only read; skipped (77) without them.
 find_package(Python3 REQUIRED COMPONENTS Interpreter)
 add_test(NAME native_retail_d3d8_shim_shaders
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/d3d8_shim_shaders.py $<TARGET_FILE:native_d3d8_shim_test>
   ${PROJECT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/d3d8_shim_shaders)
 set_tests_properties(native_retail_d3d8_shim_shaders PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 LABELS retail
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer")

 # The shim's format tables against WW3D2's formconv.cpp itself, compiled
 # natively against the shim.
 if(RTS_BUILD_ZEROHOUR)
 add_executable(native_d3d8_shim_formconv_test d3d8_shim_formconv.cpp
  ${PROJECT_SOURCE_DIR}/Core/Libraries/Source/WWVegas/WW3D2/formconv.cpp)
 target_include_directories(native_d3d8_shim_formconv_test BEFORE PRIVATE
  ${PROJECT_SOURCE_DIR}/Core/Libraries/Source/RenderBackend/D3D8Shim/Include)
 target_include_directories(native_d3d8_shim_formconv_test PRIVATE ${PROJECT_SOURCE_DIR}/Core/Libraries/Source/WWVegas/WW3D2)
 # What z_ww3d2 compiles with (its WW3D2/CMakeLists.txt), the sources aside.
 target_link_libraries(native_d3d8_shim_formconv_test PRIVATE rts_d3d8_shim core_wwlib core_wwdebug z_wwcommon zi_always)
 add_test(NAME native_d3d8_shim_formconv COMMAND native_d3d8_shim_formconv_test)
 set_tests_properties(native_d3d8_shim_formconv PROPERTIES TIMEOUT 60
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer")
 endif()

 # The headers' enumerators, macros, GUIDs and struct layouts against the
 # SDK's (MinGW's <d3d8.h>, <ddraw.h>); skipped (77) without the cross compiler.
 find_package(Python3 REQUIRED COMPONENTS Interpreter)
 find_program(RTS_D3D8_SHIM_MINGW_CXX i686-w64-mingw32-g++)
 set(rts_d3d8_shim_mingw "")
 if(RTS_D3D8_SHIM_MINGW_CXX)
  set(rts_d3d8_shim_mingw ${RTS_D3D8_SHIM_MINGW_CXX})
 endif()
 add_test(NAME native_d3d8_shim_values
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/d3d8_shim_values.py
   ${PROJECT_SOURCE_DIR}/Core/Libraries/Source/RenderBackend/D3D8Shim/Include ${PROJECT_SOURCE_DIR}/Dependencies/Utility
   ${CMAKE_CXX_COMPILER} "${rts_d3d8_shim_mingw}" ${CMAKE_CURRENT_BINARY_DIR}/d3d8_shim_values)
 set_tests_properties(native_d3d8_shim_values PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77
  FAIL_REGULAR_EXPRESSION "d3d8_shim_values: FAIL")

 # The shim beside the port's Utility/dynlib_compat.h and d3dx8math_compat.h:
 # a unit including both of a pair does not compile, and objects from each
 # side define no symbol in common (no silent ODR merge at link time).
 add_test(NAME native_d3d8_shim_clash
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/d3d8_shim_clash.py ${CMAKE_CXX_COMPILER}
   ${PROJECT_SOURCE_DIR}/Core/Libraries/Source/RenderBackend/D3D8Shim/Include ${PROJECT_SOURCE_DIR}/Dependencies/Utility
   ${PROJECT_SOURCE_DIR}/Core/Libraries/Source/RenderBackend/D3D8Shim/Source/Win32.cpp ${CMAKE_CURRENT_BINARY_DIR}/d3d8_shim_clash)
 set_tests_properties(native_d3d8_shim_clash PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "d3d8_shim_clash: FAIL"
  ENVIRONMENT "NM=${CMAKE_NM}")  # the toolchain's: a cross build's objects (batch 45)

 # The renderer's units compiled (-fsyntax-only, the tree's own flags) against
 # the shim: every unit but the expected failures listed in
 # Data/d3d8_shim_ww3d2_expected.txt and the units excluded natively
 # (D3D8Shim.cmake) must compile, and every listed one must still fail.
 string(REPLACE ";" "," rts_d3d8_shim_excluded "${RTS_D3D8_SHIM_RENDERER_EXCLUDED}")
 set(rts_d3d8_shim_renderers)
 if(RTS_BUILD_ZEROHOUR)
  list(APPEND rts_d3d8_shim_renderers z_ww3d2)
 endif()
 if(RTS_BUILD_GENERALS)
  list(APPEND rts_d3d8_shim_renderers g_ww3d2)
 endif()
 foreach(renderer ${rts_d3d8_shim_renderers})
  add_test(NAME native_d3d8_shim_${renderer}
   COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/d3d8_stub_probe.py ${CMAKE_BINARY_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}/d3d8_shim_${renderer} --target ${renderer} --jobs 8
    --expect ${CMAKE_CURRENT_SOURCE_DIR}/Data/d3d8_shim_ww3d2_expected.txt --excluded "${rts_d3d8_shim_excluded}")
  set_tests_properties(native_d3d8_shim_${renderer} PROPERTIES TIMEOUT 600
   PASS_REGULAR_EXPRESSION "d3d8_shim_ww3d2: ${renderer}: .* as expected" FAIL_REGULAR_EXPRESSION "d3d8_shim_ww3d2: FAIL")
 endforeach()
 # The W3D device library measured against the shim (built natively since
 # batch 37, the units D3D8Shim.cmake excludes left out): every other unit
 # compiles but those listed in Data/w3d_device_expected.txt.
 set(rts_d3d8_shim_devices)
 if(RTS_BUILD_ZEROHOUR)
  list(APPEND rts_d3d8_shim_devices z_gameenginedevice)
 endif()
 if(RTS_BUILD_GENERALS)
  list(APPEND rts_d3d8_shim_devices g_gameenginedevice)
 endif()
 string(REPLACE ";" "," rts_d3d8_shim_device_excluded "${RTS_D3D8_SHIM_DEVICE_EXCLUDED}")
 foreach(device ${rts_d3d8_shim_devices})
  add_test(NAME native_d3d8_shim_${device}
   COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/d3d8_stub_probe.py ${CMAKE_BINARY_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}/d3d8_shim_${device} --target ${device} --jobs 8
    --shim ${PROJECT_SOURCE_DIR}/Core/Libraries/Source/RenderBackend/D3D8Shim/Include
    --expect ${CMAKE_CURRENT_SOURCE_DIR}/Data/w3d_device_expected.txt --excluded "${rts_d3d8_shim_device_excluded}")
  set_tests_properties(native_d3d8_shim_${device} PROPERTIES TIMEOUT 900
   PASS_REGULAR_EXPRESSION "d3d8_shim_ww3d2: ${device}: .* as expected" FAIL_REGULAR_EXPRESSION "d3d8_shim_ww3d2: FAIL")
 endforeach()
 # A compiler killed by a signal is an infrastructure error for the probe,
 # retried, never "does not compile" (one renderer unit, a killing launcher).
 list(GET rts_d3d8_shim_renderers 0 rts_probe_renderer)
 add_test(NAME native_d3d8_stub_probe_signals
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/d3d8_stub_probe_signals.sh ${Python3_EXECUTABLE}
   ${CMAKE_CURRENT_SOURCE_DIR}/tools/d3d8_stub_probe.py ${CMAKE_CURRENT_SOURCE_DIR}/tools/probe_kill_launcher.sh
   ${CMAKE_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/d3d8_stub_probe_signals ${rts_probe_renderer} ww3dformat.cpp
   ${CMAKE_CURRENT_SOURCE_DIR}/Data/d3d8_shim_ww3d2_expected.txt)
 set_tests_properties(native_d3d8_stub_probe_signals PROPERTIES TIMEOUT 300 FAIL_REGULAR_EXPRESSION "FAIL")
 # The shim's native Win32 window, GDI and AVIFile calls (D3D8Shim/Window.h).
 # The native client's display modes and full-screen state (batch 43;
 # D3D8Shim/DisplayModes.h): the mode list, a stored resolution replaced,
 # the presenter over a fake platform, the shim's current mode and hook.
 add_executable(native_display_modes_test display_modes.cpp)
 target_link_libraries(native_display_modes_test PRIVATE rts_d3d8_shim)
 add_test(NAME native_display_modes COMMAND native_display_modes_test)
 set_tests_properties(native_display_modes PROPERTIES TIMEOUT 60
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 add_executable(native_d3d8_shim_win32_test d3d8_shim_win32.cpp)
 target_link_libraries(native_d3d8_shim_win32_test PRIVATE rts_d3d8_shim)
 add_test(NAME native_d3d8_shim_win32 COMMAND sh -c "rm -rf \"$1\" && mkdir -p \"$1\" && exec \"$0\" \"$1\"" $<TARGET_FILE:native_d3d8_shim_win32_test>
  ${CMAKE_CURRENT_BINARY_DIR}/d3d8_shim_win32)
 set_tests_properties(native_d3d8_shim_win32 PROPERTIES TIMEOUT 60
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 # TrueType text (batch 41; D3D8Shim/Source/TrueTypeFont.h): the tests use
 # the Liberation fonts (SIL OFL 1.1; no font is shipped in the repository),
 # found here once: a directory holding Liberation Sans regular and bold,
 # Liberation Serif and Liberation Mono (Arch's ttf-liberation, Debian's
 # fonts-liberation2, Fedora's liberation-fonts). The engine's tests are
 # pinned to it (RTS_NATIVE_FONT_DIR; w3d_display.cmake), or to the bitmap
 # font without it.
 find_path(RTS_NATIVE_TEST_FONT_DIR LiberationSans-Regular.ttf
  PATHS /usr/share/fonts /usr/local/share/fonts /opt/homebrew/share/fonts
  PATH_SUFFIXES liberation2 truetype/liberation2 liberation liberation-fonts liberation-sans truetype/liberation TTF truetype
  NO_DEFAULT_PATH DOC "a directory of the Liberation 2.x fonts for the native TrueType tests")
 # (Liberation 2's directories first: Debian installs 1.x as fonts-liberation
 # in truetype/liberation and 2.x as fonts-liberation2 in truetype/liberation2.
 # The test checks the version itself: anything but 2.x exits 77, skipped
 # with a message, since its numbers are 2.1.5's; batch 41b.)
 if(RTS_NATIVE_TEST_FONT_DIR AND NOT (EXISTS ${RTS_NATIVE_TEST_FONT_DIR}/LiberationSans-Bold.ttf
   AND EXISTS ${RTS_NATIVE_TEST_FONT_DIR}/LiberationSerif-Regular.ttf AND EXISTS ${RTS_NATIVE_TEST_FONT_DIR}/LiberationMono-Regular.ttf))
  message(STATUS "Native TrueType tests: ${RTS_NATIVE_TEST_FONT_DIR} lacks Liberation Sans Bold, Serif or Mono; not registered")
  set(rts_native_test_fonts "")
 elseif(RTS_NATIVE_TEST_FONT_DIR)
  set(rts_native_test_fonts ${RTS_NATIVE_TEST_FONT_DIR})
 else()
  message(STATUS "Native TrueType tests: no Liberation fonts found (install ttf-liberation / fonts-liberation2); not registered")
  set(rts_native_test_fonts "")
 endif()
 # The client's font search as a program (batch 41c, the review of 41b):
 # tools/native_client.sh runs it to warn about a --font-dir the client takes
 # nothing from (font_probe.cpp); the launcher's test runs it over crafted
 # directories (native_client_launcher, its environment below).
 add_executable(native_font_probe font_probe.cpp)
 target_link_libraries(native_font_probe PRIVATE rts_d3d8_shim)
 set_property(TEST native_client_launcher APPEND PROPERTY ENVIRONMENT "RTS_LAUNCHER_TEST_FONT_PROBE=$<TARGET_FILE:native_font_probe>")
 if(rts_native_test_fonts)
  set_property(TEST native_client_launcher APPEND PROPERTY ENVIRONMENT "RTS_LAUNCHER_TEST_FONTS=${rts_native_test_fonts}")
  add_executable(native_d3d8_shim_truetype_test d3d8_shim_truetype.cpp)
  target_link_libraries(native_d3d8_shim_truetype_test PRIVATE rts_d3d8_shim stb)
  add_test(NAME native_d3d8_shim_truetype COMMAND sh -c "rm -rf \"$2\" && mkdir -p \"$2\" && exec \"$0\" \"$1\" \"$2\""
   $<TARGET_FILE:native_d3d8_shim_truetype_test> ${rts_native_test_fonts} ${CMAKE_CURRENT_BINARY_DIR}/d3d8_shim_truetype)
  set_tests_properties(native_d3d8_shim_truetype PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77
   FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
  set(rts_native_font_env "RTS_NATIVE_FONT_DIR=${rts_native_test_fonts}")
 else()
  set(rts_native_font_env "RTS_NATIVE_FONT=bitmap")
 endif()
 # The injection test's font search scenario over the same fonts. (Exit 77:
 # a scenario could not run here, the fresh-process one where the test cannot
 # find its own file: skipped, batch 41c.)
 set_tests_properties(native_d3d8_shim_inject PROPERTIES ENVIRONMENT "${rts_native_font_env}" SKIP_RETURN_CODE 77)
 # The fresh-process scenario without /proc/self/exe (batch 41c, the review
 # of 41b: it failed on macOS instead of finding the test another way or
 # skipping): RTS_INJECT_TEST_NO_PROC_EXE makes the test pass over
 # /proc/self/exe; run again through argv[0] (ctest names the program by its
 # path), and skipped (exit 77, a SKIP line) when argv[0] names no path
 # either (the program found through PATH).
 add_test(NAME native_d3d8_shim_inject_fresh_argv0 COMMAND native_d3d8_shim_test --inject-fresh)
 set_tests_properties(native_d3d8_shim_inject_fresh_argv0 PROPERTIES TIMEOUT 600 ENVIRONMENT "${rts_native_font_env};RTS_INJECT_TEST_NO_PROC_EXE=1"
  FAIL_REGULAR_EXPRESSION "FAIL|SKIP|/proc/self/exe run again|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 set(rts_no_executable_path "no /proc/self/exe")
 if(APPLE)
  set(rts_no_executable_path "no /proc/self/exe, _NSGetExecutablePath failed")
 endif()
 add_test(NAME native_d3d8_shim_inject_fresh_skip
  COMMAND sh -c "PATH=\"$(dirname \"$0\"):$PATH\" native_d3d8_shim_test --inject-fresh > \"$1\" 2>&1; s=$?; cat \"$1\"; echo \"exit $s\"; [ $s -eq 77 ] && grep -q \"^SKIP CreateFontA's first font search in a fresh process: this test cannot run itself again (${rts_no_executable_path}, argv.0. .native_d3d8_shim_test. names no path)\" \"$1\""
   $<TARGET_FILE:native_d3d8_shim_test> ${CMAKE_CURRENT_BINARY_DIR}/d3d8_shim_inject_fresh_skip.log)
 set_tests_properties(native_d3d8_shim_inject_fresh_skip PROPERTIES TIMEOUT 120 ENVIRONMENT "${rts_native_font_env};RTS_INJECT_TEST_NO_PROC_EXE=1"
  FAIL_REGULAR_EXPRESSION "runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 # GDI's text metrics (batch 39b): tools/gdi_text_reference.cpp captures them
 # on Windows (Reference/gdi_text_windows.txt once captured; nothing here is
 # guessed from memory); built over the shim, it gives the shim's. The
 # comparer's self-test always; the comparison with Windows' numbers when the
 # capture is in the tree.
 add_executable(native_gdi_text_reference tools/gdi_text_reference.cpp)
 target_link_libraries(native_gdi_text_reference PRIVATE rts_d3d8_shim)
 add_test(NAME native_gdi_reference_selftest COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/gdi_reference.sh $<TARGET_FILE:native_gdi_text_reference>
  ${Python3_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/gdi_reference_selftest selftest)
 set_tests_properties(native_gdi_reference_selftest PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer"
  ENVIRONMENT "${rts_native_font_env}")
 if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Reference/gdi_text_windows.txt)
  add_test(NAME native_gdi_windows_reference COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/gdi_reference.sh $<TARGET_FILE:native_gdi_text_reference>
   ${Python3_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/gdi_windows_reference windows ${CMAKE_CURRENT_SOURCE_DIR}/Reference/gdi_text_windows.txt)
  set_tests_properties(native_gdi_windows_reference PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "FAIL"
   ENVIRONMENT "${rts_native_font_env}")
 endif()
 set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Reference)
 # The real renderer linked natively over the shim (ww3d2_render.cmake).
 include(${CMAKE_CURRENT_SOURCE_DIR}/ww3d2_render.cmake)
endif()
