#!/bin/sh
# Checks the render backend's enumerators and layouts against the Direct3D 8
# SDK headers (render_backend_d3d8_values.cpp's static_asserts: values, struct
# sizes and field offsets), with a Windows cross compiler that has <d3d8.h>;
# skipped (77) without one. The same unit with one wrong pair added
# (RB_D3D8_VALUES_SELF_TEST) and with one wrong offset added
# (RB_D3D8_LAYOUT_SELF_TEST) must each fail.
#
#   render_backend_d3d8_values.sh CXX SOURCE_ROOT
set -u
cxx=$1 root=$2
if [ -z "$cxx" ] || ! command -v "$cxx" > /dev/null 2>&1; then
	echo "render_backend_d3d8_values: no Windows cross compiler (i686-w64-mingw32-g++); skipped"
	exit 77
fi
compile() {
	"$cxx" -std=gnu++20 -fsyntax-only -w "$@" \
		-I"$root/Core/Libraries/Source/RenderBackend/Include" -I"$root/Core/Libraries/Source/WWVegas" \
		-I"$root/Core/Libraries/Source/WWVegas/WWLib" -I"$root/Core/Libraries/Source/Lib/Include" \
		-I"$root/Dependencies/Utility" -I"$root/Dependencies/Precompiled" \
		"$root/Tests/Native/render_backend_d3d8_values.cpp"
}
if ! compile; then
	echo "render_backend_d3d8_values: FAIL: a value differs from D3D8's or WW3D2's (see the static_assert above)"
	exit 1
fi
if compile -DRB_D3D8_VALUES_SELF_TEST > /dev/null 2>&1; then
	echo "render_backend_d3d8_values: FAIL: a deliberately wrong pair compiled: the checks are not enforced"
	exit 1
fi
if compile -DRB_D3D8_LAYOUT_SELF_TEST > /dev/null 2>&1; then
	echo "render_backend_d3d8_values: FAIL: a deliberately wrong field offset compiled: the layout checks are not enforced"
	exit 1
fi
echo "render_backend_d3d8_values: every enumerator and layout equals D3D8's and WW3D2's ($cxx)"
