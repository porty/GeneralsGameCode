set(LZHL_DIR ${CMAKE_CURRENT_BINARY_DIR}/_deps/lzhl-src/CompLibHeader)

FetchContent_Populate(lzhl DOWNLOAD_EXTRACT_TIMESTAMP
    GIT_REPOSITORY https://github.com/TheSuperHackers/lzhl-1.0
    GIT_TAG        dfd96e2ca64adaddb35dd4ebadd6add7d5586783
    SOURCE_DIR     ${LZHL_DIR}
)

# Apply the checked-in patch to a build-local copy on every configure.
find_package(Git REQUIRED)
set(LZHL_PINNED_DIR "${LZHL_DIR}")
set(LZHL_DIR "${CMAKE_CURRENT_BINARY_DIR}/lzhl-bounded")
# Start from a clean copy; otherwise file(COPY) can leave already-patched sources
# in place and the patch fails to re-apply on reconfigure.
file(REMOVE_RECURSE "${LZHL_DIR}")
file(MAKE_DIRECTORY "${LZHL_DIR}")
file(COPY "${LZHL_PINNED_DIR}/" DESTINATION "${LZHL_DIR}")
execute_process(COMMAND "${GIT_EXECUTABLE}" apply --unsafe-paths
    "${CMAKE_CURRENT_LIST_DIR}/lzhl-bounds.patch"
    WORKING_DIRECTORY "${LZHL_DIR}" RESULT_VARIABLE LZHL_PATCH_RESULT)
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
    target_compile_options(liblzhl PRIVATE /FI"${CMAKE_CURRENT_LIST_DIR}/lzhl-widths.h")
else()
    target_compile_options(liblzhl PRIVATE -include "${CMAKE_CURRENT_LIST_DIR}/lzhl-widths.h")
endif()
