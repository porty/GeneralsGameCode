# The native video player's engine-free part (batch 42; MoviePlayback.h, the
# rts_native_movie library of Core/GameEngineDevice/PlatformDevices.cmake,
# RTS_BUILD_FFMPEG_VIDEO) over the retail Bink files, which are only read
# (movie_playback.cpp's header): every movie of both installs against the
# reference table ffmpeg made (tools/movie_reference.py), damaged files,
# allocation failures, the decoder thread under ThreadSanitizer (label
# thread). Exit 77 without the installs. Included by engine_tests.cmake after
# PlatformDevices.cmake.
if(TARGET rts_native_movie)
 add_executable(native_movie_playback_test movie_playback.cpp alloc_inject.cpp)
 target_link_libraries(native_movie_playback_test PRIVATE rts_native_movie rts_native_movie_ffmpeg Threads::Threads)
 set(rts_movie_fail "FAIL|runtime error|AddressSanitizer|LeakSanitizer|ThreadSanitizer")
 foreach(game zh generals)
  # A processor's own table where FFmpeg decodes otherwise (batch 45: Bink
  # audio's float transform on aarch64, NEON against x86's SIMD; the pictures
  # are the same).
  set(rts_movie_table ${CMAKE_CURRENT_SOURCE_DIR}/Data/retail_movies_${game}.tsv)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Data/retail_movies_${game}_${CMAKE_SYSTEM_PROCESSOR}.tsv)
   set(rts_movie_table ${CMAKE_CURRENT_SOURCE_DIR}/Data/retail_movies_${game}_${CMAKE_SYSTEM_PROCESSOR}.tsv)
  endif()
  add_test(NAME native_retail_${game}_movies
   COMMAND native_movie_playback_test retail ${game} ${rts_movie_table})
  set_tests_properties(native_retail_${game}_movies PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "${rts_movie_fail}")
 endforeach()
 # Zero Hour's EA logo (3.2 s, sound): the faults, the allocation failures
 # and the threads.
 foreach(mode faults inject threads)
  add_test(NAME native_retail_movie_${mode} COMMAND native_movie_playback_test ${mode} zh:Data/English/Movies/EA_LOGO.BIK)
  set_tests_properties(native_retail_movie_${mode} PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "${rts_movie_fail}")
 endforeach()
 set_tests_properties(native_retail_movie_threads PROPERTIES LABELS thread)
 # (batch 42b) Restarts at random moments of the decoding and against a slow
 # flush (the generation handshake; also under ThreadSanitizer), and the
 # loading screens' loops over Generals' first campaign movie and the
 # Generals Challenge's background: every frame number the engine acts on.
 add_test(NAME native_retail_movie_restarts COMMAND native_movie_playback_test restarts zh:Data/English/Movies/EA_LOGO.BIK)
 set_tests_properties(native_retail_movie_restarts PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS thread FAIL_REGULAR_EXPRESSION "${rts_movie_fail}")
 add_test(NAME native_retail_movie_loadscreens
  COMMAND native_movie_playback_test loadscreens generals:Data/Movies/USA01_Final_00s.bik zh:Data/Movies/GC_Background.bik)
 set_tests_properties(native_retail_movie_loadscreens PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "${rts_movie_fail}")
elseif(DEFINED rts_ffmpeg_choice AND rts_ffmpeg_choice STREQUAL "AUTO")
 # Asked for when found, and not found: one test says so (a skip, counted by
 # ctest_matrix.sh) instead of the movie tests silently missing.
 add_test(NAME native_movies_without_ffmpeg
  COMMAND sh -c "echo 'SKIP: RTS_BUILD_FFMPEG_VIDEO=AUTO found no FFmpeg (missing: ${rts_ffmpeg_missing_text}): the native video player and its tests are not built'; exit 77")
 set_tests_properties(native_movies_without_ffmpeg PROPERTIES SKIP_RETURN_CODE 77)
endif()
