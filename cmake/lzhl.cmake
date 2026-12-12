# LZHL_SOURCE_DIR may name an existing checkout of the pinned commit, so that
# configuring needs neither Git nor network access.
set(LZHL_SOURCE_DIR "" CACHE PATH "Existing lzhl-1.0 sources at dfd96e2 (skips the Git fetch)")
if(LZHL_SOURCE_DIR)
    set(LZHL_DIR "${LZHL_SOURCE_DIR}")
else()
    set(LZHL_DIR ${CMAKE_CURRENT_BINARY_DIR}/_deps/lzhl-src/CompLibHeader)
    FetchContent_Populate(lzhl DOWNLOAD_EXTRACT_TIMESTAMP
        GIT_REPOSITORY https://github.com/TheSuperHackers/lzhl-1.0
        GIT_TAG        dfd96e2ca64adaddb35dd4ebadd6add7d5586783
        SOURCE_DIR     ${LZHL_DIR}
    )
endif()

# Apply the checked-in patch to a build-local copy on every configure.
# Git is preferred; POSIX patch is the fallback. Without either, point
# LZHL_PATCHED_SOURCE_DIR at a copy that already has the patches applied.
set(LZHL_PATCHED_SOURCE_DIR "" CACHE PATH "Pre-patched LZHL sources to copy instead of patching")
set(LZHL_PINNED_DIR "${LZHL_DIR}")
set(LZHL_DIR "${CMAKE_CURRENT_BINARY_DIR}/lzhl-bounded")
# Start from a clean copy; otherwise file(COPY) can leave already-patched sources
# in place and the patch fails to re-apply on reconfigure.
file(REMOVE_RECURSE "${LZHL_DIR}")
file(MAKE_DIRECTORY "${LZHL_DIR}")
set(LZHL_PATCH "${CMAKE_CURRENT_LIST_DIR}/lzhl-bounds.patch")
# Native builds: a damaged stream's code table is refused where the decoder had
# only assertions (batch 50; a Windows build keeps the library's text).
if(NOT WIN32)
    list(APPEND LZHL_PATCH "${CMAKE_CURRENT_LIST_DIR}/lzhl-native-tables.patch")
endif()
if(LZHL_PATCHED_SOURCE_DIR)
    file(COPY "${LZHL_PATCHED_SOURCE_DIR}/" DESTINATION "${LZHL_DIR}")
    set(LZHL_PATCH_RESULT 0)
else()
    file(COPY "${LZHL_PINNED_DIR}/" DESTINATION "${LZHL_DIR}")
    find_package(Git QUIET)
    find_program(LZHL_PATCH_EXECUTABLE patch)
    if(GIT_EXECUTABLE)
        execute_process(COMMAND "${GIT_EXECUTABLE}" apply --unsafe-paths ${LZHL_PATCH}
            WORKING_DIRECTORY "${LZHL_DIR}" RESULT_VARIABLE LZHL_PATCH_RESULT)
    elseif(LZHL_PATCH_EXECUTABLE)
        foreach(LZHL_ONE_PATCH ${LZHL_PATCH})
            execute_process(COMMAND "${LZHL_PATCH_EXECUTABLE}" -p1 --batch --forward -i "${LZHL_ONE_PATCH}"
                WORKING_DIRECTORY "${LZHL_DIR}" RESULT_VARIABLE LZHL_PATCH_RESULT)
            if(NOT LZHL_PATCH_RESULT EQUAL 0)
                break()
            endif()
        endforeach()
    else()
        message(FATAL_ERROR "Applying ${LZHL_PATCH} needs Git or patch; alternatively set "
            "LZHL_PATCHED_SOURCE_DIR to already-patched LZHL sources")
    endif()
endif()
if(NOT LZHL_PATCH_RESULT EQUAL 0)
    message(FATAL_ERROR "Pinned LZHL bounds patch failed")
endif()

add_library(liblzhl STATIC)

target_sources(liblzhl PRIVATE
    "${LZHL_DIR}/_huff.h"
    "${LZHL_DIR}/_lz.h"
    "${LZHL_DIR}/_lzhl.h"
    "${LZHL_DIR}/Huff.cpp"
    "${LZHL_DIR}/Lz.cpp"
    #"${LZHL_DIR}/Lzhl_tcp.cpp"
    #"${LZHL_DIR}/Lzhl_tcp.h"
    "${LZHL_DIR}/Lzhl.cpp"
    "${LZHL_DIR}/lzhl.h"
)

target_include_directories(liblzhl PUBLIC ${LZHL_DIR} ${LZHL_DIR}/..)

# Target-private forced include also works with the legacy VC6 compiler.
if(MSVC)
    target_compile_options(liblzhl PRIVATE "/FI${CMAKE_CURRENT_LIST_DIR}/lzhl-widths.h")
else()
    target_compile_options(liblzhl PRIVATE -include "${CMAKE_CURRENT_LIST_DIR}/lzhl-widths.h")
endif()
