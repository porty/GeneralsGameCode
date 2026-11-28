#!/usr/bin/env bash
# Packages Windows builds of the game executables as a zip and a Chocolatey
# package (.nupkg, pushed to a NuGet feed):
#
#   package-windows.sh --from-dir DIR      generalszh.exe / generalsv.exe (and any
#                                          *.dll beside them) from DIR, e.g. an
#                                          unpacked CI artifact or weekly release
#   package-windows.sh --from-zip ZIP...   the same from zips (the weekly release's
#                                          generals-weekly-*.zip, generalszh-weekly-*.zip)
#   package-windows.sh --vc6               built here with VC6 under Wine in docker
#                                          (scripts/docker-build.sh: the compiler of
#                                          the project's releases)
#   package-windows.sh --mingw             cross-built here (mingw-w64-i686 preset)
#
# The distributable Windows builds are VC6 / MSVC ones (--vc6, or CI). The
# MinGW build links d3dx8d.dll (MinGW-w64 has only the debug D3DX8 import
# library), which Windows does not ship: --mingw is for testing the packaging.
#
# Output: $PKG_OUT/windows/generalsgamecode-<version>-win32.zip and
#         $PKG_OUT/windows/generalsgamecode.<version>.nupkg
. "$(dirname "$0")/lib.sh"

mode= ; inputs=()
case ${1:-} in
--from-dir) [ $# -eq 2 ] || die "--from-dir takes one directory"; mode=dir; inputs=("$2") ;;
--from-zip) [ $# -ge 2 ] || die "--from-zip takes zips"; mode=zip; shift; inputs=("$@") ;;
--vc6) mode=vc6 ;;
--mingw) mode=mingw ;;
*) die "usage: package-windows.sh --from-dir DIR | --from-zip ZIP... | --vc6 | --mingw" ;;
esac

work=$PKG_ROOT/build/pkg-windows
files=$work/tools/files
rm -rf "$work"; mkdir -p "$files" "$PKG_OUT/windows"

case $mode in
dir) cp "${inputs[0]}"/generalszh.exe "${inputs[0]}"/generalsv.exe "$files/" 2> /dev/null || true
	cp "${inputs[0]}"/*.dll "$files/" 2> /dev/null || true ;;
zip) for z in "${inputs[@]}"; do python3 -m zipfile -e "$z" "$work/unzip"; done
	find "$work/unzip" \( -iname generalszh.exe -o -iname generalsv.exe -o -iname '*.dll' \) -exec cp {} "$files/" \; ;;
vc6)
	pkg_require_clean
	command -v docker > /dev/null || die "needs docker"
	"$PKG_ROOT/scripts/docker-build.sh" z_generals g_generals
	cp "$PKG_ROOT/build/docker/GeneralsMD/generalszh.exe" "$PKG_ROOT/build/docker/Generals/generalsv.exe" "$files/" ;;
mingw)
	pkg_require_clean
	command -v i686-w64-mingw32-g++ > /dev/null || die "needs the i686-w64-mingw32 toolchain"
	build=$PKG_ROOT/build/pkg-mingw
	(cd "$PKG_ROOT" && cmake --preset mingw-w64-i686 -B "$build" -DRTS_BUILD_GENERALS=ON -DRTS_BUILD_ZEROHOUR=ON)
	cmake --build "$build" --target z_generals g_generals -j "$(nproc)"
	cp "$build/GeneralsMD/generalszh.exe" "$build/Generals/generalsv.exe" "$files/"
	i686-w64-mingw32-strip "$files"/*.exe
	for dll in $(i686-w64-mingw32-objdump -p "$files"/*.exe | sed -n 's/^\s*DLL Name: //p' | sort -u); do
		f=/usr/i686-w64-mingw32/bin/$dll
		[ -f "$f" ] && cp "$f" "$files/"
		[ "$dll" = d3dx8d.dll ] && echo "${0##*/}: warning: the MinGW build needs d3dx8d.dll, which Windows does not ship" >&2
	done ;;
esac
ls "$files"/*.exe > /dev/null 2>&1 || die "no generalszh.exe or generalsv.exe found"
cp "$PKG_SCRIPTS/windows/chocolateyInstall.ps1" "$PKG_SCRIPTS/windows/chocolateyUninstall.ps1" "$work/tools/"
cp "$PKG_ROOT/LICENSE.md" "$work/tools/LICENSE.txt"

v=$(pkg_version)
zip=$PKG_OUT/windows/$PKG_NAME-$v-win32.zip
rm -f "$zip"; (cd "$files" && zip -q -9 "$zip" ./*)
python3 "$PKG_SCRIPTS/windows/make_nupkg.py" "$PKG_OUT/windows/$PKG_NAME.$v.nupkg" \
	--id "$PKG_NAME" --version "$v" --title "Generals / Zero Hour community build" \
	--authors "TheSuperHackers and contributors" --summary "$PKG_SUMMARY" \
	--project-url "$PKG_HOMEPAGE" --license-url "$PKG_HOMEPAGE/blob/main/LICENSE.md" \
	--tags "generals zerohour rts game" --tools "$work/tools" \
	--description "Community engine executables (generalszh.exe, generalsv.exe; commit $(pkg_commit)) copied into your retail Generals and Zero Hour installs, found from the registry or Steam's default library. Parameters: /ZHDir:<folder> /GeneralsDir:<folder>. The game data is not part of this package."
ls -1 "$zip"
