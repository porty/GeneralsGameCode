# The native Direct3D 8 compatibility shim (Core/Libraries/Source/RenderBackend/
# D3D8Shim, with RTS_BUILD_RENDER_BACKEND; docs/renderer-backend-design.md,
# "The D3D8 compatibility shim"). Included by render_backend.cmake.
if(TARGET rts_d3d8_shim)
 add_executable(native_d3d8_shim_test d3d8_shim.cpp)
 target_link_libraries(native_d3d8_shim_test PRIVATE rts_d3d8_shim)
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
 set_tests_properties(native_d3d8_shim native_d3d8_shim_composite native_d3d8_shim_wrapper PROPERTIES TIMEOUT 120
  FAIL_REGULAR_EXPRESSION "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
endif()
