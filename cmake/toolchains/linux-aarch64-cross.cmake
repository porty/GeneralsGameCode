# Linux arm64 (aarch64) cross build on a Debian / Ubuntu x86-64 host (batch 45)
# Use with: cmake --preset linux-arm64-release -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/linux-aarch64-cross.cmake
#
# Needs the distribution's cross compiler (g++-aarch64-linux-gnu) and the
# arm64 development packages installed through multiarch (dpkg
# --add-architecture arm64; libsdl3-dev:arm64, libopenal-dev:arm64, ...): the
# compiler finds them in /usr/include/aarch64-linux-gnu and
# /usr/lib/aarch64-linux-gnu, CMake's packages in
# /usr/lib/aarch64-linux-gnu/cmake. The tests run the arm64 executables
# through binfmt_misc (qemu-user) with the arm64 loader multiarch installs
# (/lib/ld-linux-aarch64.so.1); tests that compile at run time use this
# compiler.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_LIBRARY_ARCHITECTURE aarch64-linux-gnu)

# pkg-config: the arm64 packages' .pc files only.
find_program(PKG_CONFIG_EXECUTABLE aarch64-linux-gnu-pkg-config)
if(NOT PKG_CONFIG_EXECUTABLE)
    set(ENV{PKG_CONFIG_LIBDIR} "/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig")
endif()

# No CMAKE_CROSSCOMPILING_EMULATOR: ctest would prefix every test with it,
# and the engine driver's own children start through binfmt_misc anyway
# (its check that a --run process's parent is the driver compares the two
# processes' names). Register qemu-user's aarch64 binfmt handler (with the F
# flag, so it works inside containers and bwrap's namespaces) to run the tests.
