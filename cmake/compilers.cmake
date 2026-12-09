
# Print some information
message(STATUS "CMAKE_CXX_COMPILER: ${CMAKE_CXX_COMPILER}")
message(STATUS "CMAKE_CXX_COMPILER_ID: ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "CMAKE_CXX_COMPILER_VERSION: ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "CMAKE_INSTALL_PREFIX: ${CMAKE_INSTALL_PREFIX}")
if (DEFINED MSVC_VERSION)
    message(STATUS "MSVC_VERSION: ${MSVC_VERSION}")
endif()

# Detect MinGW-w64
if(MINGW)
    message(STATUS "MinGW-w64 detected")
    set(IS_MINGW_BUILD TRUE)
else()
    set(IS_MINGW_BUILD FALSE)
endif()

# Set variable for VS6 to handle special cases.
if (DEFINED MSVC_VERSION AND MSVC_VERSION LESS 1300)
    set(IS_VS6_BUILD TRUE)
else()
    set(IS_VS6_BUILD FALSE)
endif()

# Make release builds have debug information too.
if(MSVC)
    # Create PDB for Release as long as debug info was generated during compile.
    string(APPEND CMAKE_EXE_LINKER_FLAGS_RELEASE " /DEBUG /OPT:REF /OPT:ICF")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS_RELEASE " /DEBUG /OPT:REF /OPT:ICF")

    # /INCREMENTAL:NO prevents PDB size bloat in Debug configuration(s).
    add_link_options("/INCREMENTAL:NO")
else()
    # We go a bit wild here and assume any other compiler we are going to use supports -g for debug info.
    # Add debug symbols to Release builds for crash dump analysis, profiling, and post-mortem debugging.
    # For MinGW, symbols will be stripped to separate .debug files (matching MSVC PDB workflow).
    string(APPEND CMAKE_CXX_FLAGS_RELEASE " -g")
    string(APPEND CMAKE_C_FLAGS_RELEASE " -g")
endif()

set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)  # Ensures only ISO features are used
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if (NOT IS_VS6_BUILD)
    if (MSVC)
        # Multithreaded build.
        add_compile_options(/MP)
        # Enforce strict __cplusplus version
        add_compile_options(/Zc:__cplusplus)
    else()
        add_compile_options(-Wsuggest-override)
        # Prevent FMA contraction (a*b+c -> fmadd) which skips intermediate
        # rounding and breaks cross-platform deterministic math parity with MSVC (/fp:precise).
        add_compile_options(-ffp-contract=off)
        if(NOT WIN32)
            # Native builds: the engine type-puns throughout (Vector3 through
            # D3D8 colours in DX8Wrapper, Coord3D as Vector3 in ScriptActions,
            # Dict's data, the network's packets, WWMath's float bits); MSVC never
            # assumes strict aliasing and the MinGW builds pass this flag too
            # (cmake/mingw.cmake). Batch 35 found GCC -O2 dropping such a store.
            add_compile_options(-fno-strict-aliasing)
            # Native builds: char is signed, as on x86 and with MSVC, on every
            # target (arm64's ABI makes plain char unsigned). The engine was
            # written for a signed char: its Byte and Char are plain char
            # (BaseTypes.h), sign-extended in hashes (NameKeyGenerator's) and
            # arithmetic, compared with negative values (batch 45).
            # A no-op on x86; RTS_NATIVE_SIGNED_CHAR=OFF shows what it changes.
            option(RTS_NATIVE_SIGNED_CHAR "Native builds: plain char is signed on every target (-fsigned-char)" ON)
            if(RTS_NATIVE_SIGNED_CHAR)
                add_compile_options(-fsigned-char)
            endif()
        endif()
    endif()
else()
    if(RTS_BUILD_OPTION_VC6_FULL_DEBUG)
        set_property(GLOBAL PROPERTY JOB_POOLS compile=1 link=1)
    else()
        # Define two pools: 'compile' with plenty of slots, 'link' with just one
        set_property(GLOBAL PROPERTY JOB_POOLS compile=0 link=1)
    endif()

    # Tell CMake that all compile steps go into 'compile'
    set(CMAKE_JOB_POOL_COMPILE compile)
    # and all link steps go into 'link' (so only one link ever runs since vc6 can't handle multithreaded linking)
    set(CMAKE_JOB_POOL_LINK link)
endif()

if(RTS_BUILD_OPTION_ASAN)
    if(MSVC)
        set(ENV{ASAN_OPTIONS} "shadow_scale=2")
        add_compile_options(/fsanitize=address)
        add_link_options(/fsanitize=address)
    else()
        add_compile_options(-fsanitize=address)
        add_link_options(-fsanitize=address)
    endif()
endif()

if(RTS_BUILD_OPTION_UBSAN OR RTS_BUILD_OPTION_TSAN)
    if(MSVC)
        message(FATAL_ERROR "RTS_BUILD_OPTION_UBSAN and RTS_BUILD_OPTION_TSAN need GCC or Clang")
    endif()
endif()
if(RTS_BUILD_OPTION_UBSAN)
    add_compile_options(-fsanitize=undefined)
    add_link_options(-fsanitize=undefined)
endif()
if(RTS_BUILD_OPTION_TSAN)
    if(RTS_BUILD_OPTION_ASAN)
        message(FATAL_ERROR "RTS_BUILD_OPTION_TSAN cannot be combined with RTS_BUILD_OPTION_ASAN")
    endif()
    add_compile_options(-fsanitize=thread)
    add_link_options(-fsanitize=thread)
endif()
