# The render backend interface (rb::Device) and its offscreen software
# reference backend (Core/Libraries/Source/RenderBackend, RTS_BUILD_RENDER_BACKEND,
# off by default; docs/renderer-backend-design.md).
# The D3D8 shim's default software device budget (D3D8Shim/Shim.h,
# Config::softwareBudget; native_d3d8_shim checks the two agree, and
# native_retail_*_texture_footprint that every retail texture fits in it).
set(RTS_D3D8_SHIM_DEFAULT_BUDGET 12884901888)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../Core/Libraries/Source/RenderBackend/RenderBackend.cmake)
if(TARGET rts_render_backend)
 # Synthetic geometry: D3D8 fixed-function semantics case by case, then a
 # composite scene's image and command stream against the pins.
 add_executable(native_render_backend_test render_backend.cpp)
 target_link_libraries(native_render_backend_test PRIVATE rts_render_backend)
 file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/render_backend)
 add_test(NAME native_render_backend
  COMMAND native_render_backend_test --golden ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt
   --out ${CMAKE_CURRENT_BINARY_DIR}/render_backend --doc ${CMAKE_CURRENT_SOURCE_DIR}/../../docs/renderer-backend-design.md)
 set_tests_properties(native_render_backend PROPERTIES TIMEOUT 120
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 # Device and Recorder calls with random and hostile arguments, deterministic
 # seeds, a bare device and a recorded one in lockstep (render_backend_fuzz.cpp).
 add_executable(native_render_backend_fuzz_test render_backend_fuzz.cpp)
 target_link_libraries(native_render_backend_fuzz_test PRIVATE rts_render_backend)
 # The default 50 seeds (about 15 s in a debug ASan tree); 250 more under the
 # label long (ctest_matrix.sh --long), seeds 51-300.
 # The design document quotes the default run's summary lines (--doc checks them).
 add_test(NAME native_render_backend_fuzz COMMAND native_render_backend_fuzz_test --seeds 50 --calls 5000
  --doc ${CMAKE_CURRENT_SOURCE_DIR}/../../docs/renderer-backend-design.md)
 set_tests_properties(native_render_backend_fuzz PROPERTIES TIMEOUT 300
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 add_test(NAME native_render_backend_fuzz_long COMMAND native_render_backend_fuzz_test --first 51 --seeds 250 --calls 5000)
 set_tests_properties(native_render_backend_fuzz_long PROPERTIES TIMEOUT 1200 LABELS long
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 # Only the exact C library math functions in the backend (an allowlist: the
 # pins must not depend on libm), and the check's own negative case: a library
 # calling transcendentals it must fail on.
 add_test(NAME native_render_backend_no_libm
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/render_backend_no_libm.sh $<TARGET_FILE:rts_render_backend> ${CMAKE_CXX_COMPILER})
 set_tests_properties(native_render_backend_no_libm PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77 ENVIRONMENT "NM=${CMAKE_NM}"
  FAIL_REGULAR_EXPRESSION "render_backend_no_libm: FAIL")
 # The mirror device of the GL tests (render_mirror.h) compares every
 # backend-independent getter across its devices: a lying secondary for each.
 add_executable(native_render_mirror_test render_mirror_test.cpp)
 target_link_libraries(native_render_mirror_test PRIVATE rts_render_backend)
 add_test(NAME native_render_mirror COMMAND native_render_mirror_test)
 set_tests_properties(native_render_mirror PROPERTIES TIMEOUT 60
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 add_library(rts_render_backend_libm_probe STATIC render_backend_libm_probe.cpp)
 add_dependencies(native_render_backend_test rts_render_backend_libm_probe)	# built with native_tests
 add_test(NAME native_render_backend_no_libm_self_test
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/render_backend_no_libm.sh $<TARGET_FILE:rts_render_backend_libm_probe> ${CMAKE_CXX_COMPILER})
 set_tests_properties(native_render_backend_no_libm_self_test PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77 ENVIRONMENT "NM=${CMAKE_NM}"
  PASS_REGULAR_EXPRESSION "render_backend_no_libm: FAIL: .*acosh asinh atanh .*erf lgamma tgamma")
 # The enumerators and layouts against the D3D8 SDK headers and WW3D2's
 # formats, by a Windows cross compiler (skipped without one).
 find_program(RTS_RENDER_BACKEND_MINGW_CXX i686-w64-mingw32-g++)
 set(rts_render_backend_mingw "")
 if(RTS_RENDER_BACKEND_MINGW_CXX)
  set(rts_render_backend_mingw ${RTS_RENDER_BACKEND_MINGW_CXX})
 endif()
 add_test(NAME native_render_backend_d3d8_values
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/render_backend_d3d8_values.sh "${rts_render_backend_mingw}" ${PROJECT_SOURCE_DIR})
 set_tests_properties(native_render_backend_d3d8_values PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
  FAIL_REGULAR_EXPRESSION "render_backend_d3d8_values: FAIL")
 # A retail model and its texture from the archives through the engine's file
 # system (Tests/Native/retail_render.sh: retail_guard.sh finds the install,
 # exit 77 without it or without a working bwrap). The Zero Hour build reads
 # vanilla Generals' archives too.
 add_executable(native_retail_render_test retail_render.cpp)
 rts_native_engine_test(native_retail_render_test)
 target_link_libraries(native_retail_render_test PRIVATE rts_render_backend)
 foreach(game zh generals)
  add_test(NAME native_retail_${game}_render
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_render.sh ${game} $<TARGET_FILE:native_retail_render_test>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_render ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_render_out)
  set_tests_properties(native_retail_${game}_render PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 LABELS retail
   FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 endforeach()
 # Every texture of the archives at once, created as the D3D8 shim creates
 # them (full chains, managed), against the shim's default software budget
 # (D3D8Shim/Shim.h, Config::softwareBudget; d3d8_shim.cpp checks the two
 # agree): whatever a map loads fits.
 foreach(game zh generals)
  add_test(NAME native_retail_${game}_texture_footprint
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_render.sh ${game} $<TARGET_FILE:native_retail_render_test>
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_footprint ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt
    ${CMAKE_CURRENT_BINARY_DIR}/retail_${game}_footprint_out --texture-footprint ${RTS_D3D8_SHIM_DEFAULT_BUDGET})
  set_tests_properties(native_retail_${game}_texture_footprint PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS retail
   FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 endforeach()
 # retail_render.sh's outputs: links planted at their names in OUT are not
 # written through (isolation off and under bwrap), and paths with spaces work.
 foreach(game zh generals)
  add_test(NAME native_retail_${game}_render_links
   COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/retail_render_links_test.sh ${game} $<TARGET_FILE:native_retail_render_test>
    ${CMAKE_CURRENT_SOURCE_DIR}/Data/render_backend_golden.txt ${CMAKE_CURRENT_BINARY_DIR}/retail_render_links)
  set_tests_properties(native_retail_${game}_render_links PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS retail
   FAIL_REGULAR_EXPRESSION "retail_render_links_test: FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 endforeach()
 # The test's .dds reader and upload over a file that claims more mip levels
 # than its size has (no install needed).
 add_test(NAME native_retail_render_dds_levels COMMAND native_retail_render_test --self-test-dds)
 set_tests_properties(native_retail_render_dds_levels PROPERTIES TIMEOUT 60
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
endif()
include(${CMAKE_CURRENT_SOURCE_DIR}/d3d8_shim.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/render_backend_gl.cmake)
