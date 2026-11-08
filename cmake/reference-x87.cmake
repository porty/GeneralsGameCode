# The x87 reference build (docs/headless-milestone.md, batches 15 and 21): a
# MinGW-w64 i686 build of the game whose simulation math follows the shipped
# VC6 game as closely as GCC allows, run under Wine to compare per-frame CRC
# logs with the native build. Off by default; it changes nothing otherwise.
#  - RTS_REFERENCE_X87: the native VC6 emulations (BaseDefines.h
#    RTS_VC6_EMULATION) are compiled in as natively;
#  - the C math functions as x87 instructions with one rounding to float
#    (Tests/Native/Reference/x87/x87math.c, linked into the game executables);
#  - -fexcess-precision=fast (float constants not in long double), -msse2 for
#    the C sources (GameMath's intrinsics);
#  - the link inside --start-group/--end-group, ws2_32, and stubs for three
#    device symbols a headless replay never calls.
# A stub d3dx8d.dll for Wine is built from Tests/Native/Reference/x87/d3dx8stub.c.
option(RTS_REFERENCE_X87 "MinGW i686 only: build the x87 reference for CRC comparisons" OFF)

if(RTS_REFERENCE_X87)
    if(NOT MINGW OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
        message(FATAL_ERROR "RTS_REFERENCE_X87 needs the MinGW-w64 i686 toolchain")
    endif()
    add_compile_definitions(RTS_REFERENCE_X87=1)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-fexcess-precision=fast>" "$<$<COMPILE_LANGUAGE:C>:-msse2>")
    set(CMAKE_CXX_LINK_EXECUTABLE
        "<CMAKE_CXX_COMPILER> <FLAGS> <CMAKE_CXX_LINK_FLAGS> <LINK_FLAGS> <OBJECTS> -o <TARGET> -Wl,--start-group <LINK_LIBRARIES> -Wl,--end-group")
    set(RTS_REFERENCE_X87_SOURCES
        ${CMAKE_SOURCE_DIR}/Tests/Native/Reference/x87/x87math.c
        ${CMAKE_SOURCE_DIR}/Tests/Native/Reference/x87/stubs.cpp)
endif()
