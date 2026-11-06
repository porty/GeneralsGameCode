# Production WorkerProcess.cpp (replay simulation workers) natively: posix_spawn.
add_executable(native_worker_process_test worker_process.cpp
 ../../Core/GameEngine/Source/Common/WorkerProcess.cpp)
target_link_libraries(native_worker_process_test PRIVATE native_startup_strings)
target_include_directories(native_worker_process_test PRIVATE ../../Core/GameEngine/Include/Precompiled) # PreRTS.h
rts_native_startup_slice(native_worker_process_test)
rts_native_gc_sections(native_worker_process_test)
add_test(NAME native_worker_process COMMAND native_worker_process_test)
set_tests_properties(native_worker_process PROPERTIES TIMEOUT 30)
