cmake_minimum_required(VERSION 3.28)

# Use packagename_ROOT for FindPackage.
if(POLICY CMP0074)
    cmake_policy(SET CMP0074 NEW)
endif()

# Disable default MSVC setting CRT type so we can set it ourselves.
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

# Disable default MSVC warning level so we can set it ourselves.
if(POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif()

# Allow specifying MSVC debug configurations.
#if(POLICY CMP0141)
#    cmake_policy(SET CMP0141 NEW)
#endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/")

include(FeatureSummary)
include(CMakeDependentOption)

# We don't support in tree builds, so help people make the right choice.
if (CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
    message(FATAL_ERROR "Building in-source is not supported! Create a build dir and remove ${CMAKE_SOURCE_DIR}/CMakeCache.txt")
endif()

# Define VCPKG feature before the project block
# since they need to be initialized before the toolchain is
include(cmake/config-vcpkg.cmake)

# Top level project, doesn't really affect anything.
project(genzh LANGUAGES C CXX)

# This file handles extra settings wanted/needed for different compilers.
include(cmake/compilers.cmake)

# Debug symbol stripping for Release builds (MinGW)
include(cmake/debug_strip.cmake)

include(FetchContent)

# MinGW-w64 specific configuration
if(MINGW)
    include(cmake/mingw.cmake)
    include(cmake/reference-x87.cmake)
    include(cmake/reactos-atl.cmake)
    include(cmake/widl.cmake)
endif()

# Find/Add build dependencies and stubs shared by all projects
if((WIN32 OR "${CMAKE_SYSTEM}" MATCHES "Windows") AND ${CMAKE_SIZEOF_VOID_P} EQUAL 4)
    include(cmake/dx8.cmake)
endif()

if (IS_VS6_BUILD)
    include(cmake/stlport.cmake)
else()
    add_library(stlport INTERFACE)
endif()

include(cmake/config.cmake)
include(cmake/gamespy.cmake)
if (IS_VS6_BUILD)
    add_library(gamemath INTERFACE)
else()
    include(cmake/gamemath.cmake)
endif()
include(cmake/lzhl.cmake)
include(cmake/stb.cmake)

if(RTS_BUILD_OPTION_PROFILE_TRACY)
    include(cmake/tracy.cmake)
else()
    add_library(core_profile_tracy INTERFACE)
endif()

option(RTS_BUILD_NATIVE_FOUNDATION_TESTS "Build standalone native (Linux/macOS, 64-bit) foundation tests" OFF)
if(RTS_BUILD_NATIVE_FOUNDATION_TESTS)
    # Linux amd64 is CI-verified; Linux arm64 and macOS x86_64/arm64 are experimental.
    # A universal macOS build lists several architectures ("x86_64;arm64"); each
    # must be supported. Architecture-specific code is selected per translation
    # unit by the compiler's predefined macros, never at configure time, so every
    # slice of a universal build compiles its own variant.
    if(APPLE AND CMAKE_OSX_ARCHITECTURES)
        set(rts_native_archs ${CMAKE_OSX_ARCHITECTURES})
    else()
        set(rts_native_archs ${CMAKE_SYSTEM_PROCESSOR})
    endif()
    set(rts_native_arch_ok TRUE)
    foreach(rts_native_arch IN LISTS rts_native_archs)
        if(NOT rts_native_arch MATCHES "^(x86_64|amd64|AMD64|aarch64|arm64|ARM64)$")
            set(rts_native_arch_ok FALSE)
        endif()
    endforeach()
    if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin)$" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8
        OR NOT rts_native_archs OR NOT rts_native_arch_ok)
        message(FATAL_ERROR "Native foundation tests require 64-bit Linux or macOS on x86_64 or arm64 "
            "(got ${CMAKE_SYSTEM_NAME} ${rts_native_archs})")
    endif()
    enable_testing()
endif()

if(RTS_BUILD_OPTION_TESTS)
    # Must come before the subdirectories that add tests.
    enable_testing()
    include(cmake/googletest.cmake)
endif()

if(RTS_BUILD_OPTION_BENCHMARKS)
    include(cmake/googlebenchmark.cmake)
endif()

add_subdirectory(Dependencies)

add_subdirectory(resources)

# Native builds: derived copies of engine files with their 64-bit fixes
# (the engine text itself unchanged; Core/Libraries/Source/NativeShadow).
if(NOT WIN32)
    include(Core/Libraries/Source/NativeShadow/NativeShadow.cmake)
endif()

add_subdirectory(Core)

if(RTS_BUILD_NATIVE_FOUNDATION_TESTS)
    add_subdirectory(Tests/Native)
endif()

# Add main build targets
if(RTS_BUILD_ZEROHOUR)
    add_subdirectory(GeneralsMD)
endif()

if(RTS_BUILD_GENERALS)
    add_subdirectory(Generals)
endif()

if(RTS_BUILD_OPTION_TESTS)
    add_subdirectory(Tests)
endif()

if(RTS_BUILD_OPTION_BENCHMARKS)
    add_subdirectory(Benchmarks)
endif()

feature_summary(WHAT ENABLED_FEATURES DESCRIPTION "Enabled features:")
feature_summary(WHAT DISABLED_FEATURES DESCRIPTION "Disabled features:")
