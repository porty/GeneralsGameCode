# Production units over native OS services: WorkerProcess.cpp (replay simulation
# workers, posix_spawn) and udp.cpp (BSD sockets through Utility/socket_compat.h).
add_executable(native_worker_process_test worker_process.cpp Headless/ini_block_table.cpp
 ../../Core/GameEngine/Source/Common/WorkerProcess.cpp)
target_link_libraries(native_worker_process_test PRIVATE native_startup_strings)
target_include_directories(native_worker_process_test PRIVATE ../../Core/GameEngine/Include/Precompiled) # PreRTS.h
rts_native_startup_slice(native_worker_process_test)
rts_native_gc_sections(native_worker_process_test)
add_test(NAME native_worker_process COMMAND native_worker_process_test)
set_tests_properties(native_worker_process PROPERTIES TIMEOUT 30)

# Production udp.cpp natively over Utility/socket_compat.h, on the loopback interface.
add_executable(native_udp_loopback_test udp_loopback.cpp Headless/ini_block_table.cpp
 ../../Core/GameEngine/Source/GameNetwork/udp.cpp)
target_link_libraries(native_udp_loopback_test PRIVATE native_startup_strings)
target_include_directories(native_udp_loopback_test PRIVATE ../../Core/GameEngine/Include/Precompiled) # PreRTS.h
rts_native_startup_slice(native_udp_loopback_test)
rts_native_gc_sections(native_udp_loopback_test)
add_test(NAME native_udp_loopback COMMAND native_udp_loopback_test)
set_tests_properties(native_udp_loopback PROPERTIES TIMEOUT 30)

# Production WWDownload FTP.cpp (z_wwdownload, the game's own object): the
# non-blocking connect of Cftp::ConnectToServer against a loopback server.
add_executable(native_ftp_connect_test ftp_connect.cpp)
target_include_directories(native_ftp_connect_test PRIVATE ../../Core/Libraries/Source/WWVegas)
target_link_libraries(native_ftp_connect_test PRIVATE z_wwdownload deps_utility Threads::Threads ${CMAKE_DL_LIBS})
add_test(NAME native_ftp_connect COMMAND native_ftp_connect_test)
set_tests_properties(native_ftp_connect PROPERTIES TIMEOUT 30)
