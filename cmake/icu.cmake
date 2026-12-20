# ICU4C for the engine.
#
# Preference order:
# 1. The converter in utf8_native.cpp on non-Windows platforms: no ICU there (see unichar.h)
# 2. Runtime LoadLibrary of OS icu.dll on Windows
#
# Windows always uses IcuLoader for the UTF conversion exports, without ICU headers
# or import libraries. If the DLL or either export is missing, conversion falls back to Win32 CP_UTF8.
# Windows tests also link ICU from vcpkg when available, to compare it with IcuLoader.

add_library(deps_icu STATIC)

set(RTS_ICU_LINKED FALSE)
set(RTS_ICU_DYNAMIC FALSE)

if(WIN32 AND RTS_BUILD_OPTION_TESTS)
    find_package(ICU 59 QUIET COMPONENTS uc OPTIONAL_COMPONENTS data)
endif()

if(WIN32)
    set(RTS_ICU_DYNAMIC TRUE)
    target_compile_definitions(deps_icu PUBLIC RTS_ICU_DYNAMIC)
    message(STATUS "ICU4C: IcuLoader resolves UTF conversion exports from icu.dll; Win32 fallback if unavailable")
else()
    message(STATUS "ICU4C: not used; utf8_native.cpp converts")
endif()

add_feature_info(IcuLinked RTS_ICU_LINKED "Link ICU4C into the engine")
add_feature_info(IcuDynamic RTS_ICU_DYNAMIC "Load OS icu.dll at runtime")
