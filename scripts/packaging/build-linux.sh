#!/usr/bin/env bash
# Builds the native Linux clients (generalszh-native, generals-native) and
# stages them as an installed file system tree:
#
#   build-linux.sh [--build-dir DIR] [--stage DIR] [--sdl3-prefix DIR]
#
#   <stage>/usr/lib/generalsgamecode/{generalszh-native,generals-native}   stripped
#   <stage>/usr/bin/{generalszh-native,generals-native}                    launchers
#   <stage>/usr/share/applications/*.desktop, /usr/share/doc/generalsgamecode/
#
# --sdl3-prefix: an SDL3 (3.4+) built for this package (distributions that
# ship an older one); its libSDL3.so.0 is copied next to the clients, which
# find it through their RUNPATH ($ORIGIN).
#
# Used directly by package-arch.sh and inside the container by package-deb.sh.
. "$(dirname "$0")/lib.sh"

build=$PKG_ROOT/build/pkg-linux
stage=
sdl3=
while [ $# -gt 0 ]; do
	case $1 in
	--build-dir) build=$2; shift 2 ;;
	--stage) stage=$2; shift 2 ;;
	--sdl3-prefix) sdl3=$2; shift 2 ;;
	*) die "usage: build-linux.sh [--build-dir DIR] [--stage DIR] [--sdl3-prefix DIR]" ;;
	esac
done
stage=${stage:-$build/stage}

args=(--preset linux-amd64-play -B "$build"
	-DRTS_BUILD_FFMPEG_VIDEO=ON          # movies are part of the package: fail without FFmpeg
	-DCMAKE_BUILD_TYPE=RelWithDebInfo
	# __FILE__ (asserts, logs) relative: the packages name no build machine path
	"-DCMAKE_C_FLAGS=-ffile-prefix-map=$PKG_ROOT/=" "-DCMAKE_CXX_FLAGS=-ffile-prefix-map=$PKG_ROOT/=")
[ -z "$sdl3" ] || args+=(-DSDL3_DIR="$sdl3/lib/cmake/SDL3" "-DCMAKE_BUILD_RPATH=\$ORIGIN" -DCMAKE_BUILD_RPATH_USE_ORIGIN=ON)

log "configure $build"
(cd "$PKG_ROOT" && cmake "${args[@]}")
log "build the clients"
cmake --build "$build" --target native_client_zh native_client_generals

lib=$stage/usr/lib/$PKG_NAME
rm -rf "$stage"
install -d "$lib" "$stage/usr/bin" "$stage/usr/share/applications" "$stage/usr/share/doc/$PKG_NAME" "$stage/usr/share/licenses/$PKG_NAME"

for exe in generalszh-native generals-native; do
	install -m 755 "$build/Tests/Native/$exe" "$lib/$exe"
	strip --strip-unneeded "$lib/$exe"
done
if [ -n "$sdl3" ]; then
	cp -P "$sdl3"/lib/libSDL3.so.0* "$lib/"
	strip --strip-unneeded "$lib"/libSDL3.so.0.*
	for exe in generalszh-native generals-native; do
		patchelf --set-rpath '$ORIGIN' "$lib/$exe"
	done
fi

mk_launcher() { # name exe title install-var config steam-dir data-name
	sed -e "s|@LAUNCHER@|$1|g" -e "s|@EXE@|$2|g" -e "s|@GAME_TITLE@|$3|g" \
		-e "s|@INSTALL_VAR@|$4|g" -e "s|@CONFIG_NAME@|$5|g" -e "s|@STEAM_DIR@|$6|g" \
		-e "s|@DATA_NAME@|$7|g" -e "s|@DATA_PKG@|$PKG_NAME-data-$7|g" \
		-e "s|@LIBDIR@|/usr/lib/$PKG_NAME|g" "$PKG_SCRIPTS/linux/launcher.sh" > "$stage/usr/bin/$1"
	chmod 755 "$stage/usr/bin/$1"
}
mk_launcher generalszh-native generalszh-native "C\\&C Generals Zero Hour" RTS_RETAIL_ZH_DIR zh-install "Command \& Conquer Generals - Zero Hour" zh
mk_launcher generals-native generals-native "C\\&C Generals" RTS_RETAIL_GENERALS_DIR generals-install "Command and Conquer Generals" generals

mk_desktop() { # file name exec comment
	cat > "$stage/usr/share/applications/$1" <<-EOF
	[Desktop Entry]
	Type=Application
	Name=$2
	Comment=$4
	Exec=$3
	Terminal=false
	Categories=Game;StrategyGame;
	EOF
}
mk_desktop generalsgamecode-zh.desktop "Generals Zero Hour (native)" generalszh-native "Zero Hour on the community engine; needs the retail game files"
mk_desktop generalsgamecode-generals.desktop "Generals (native)" generals-native "Generals on the community engine; needs the retail game files"

install -m 644 "$PKG_ROOT/LICENSE.md" "$stage/usr/share/licenses/$PKG_NAME/LICENSE.md"
cat > "$stage/usr/share/doc/$PKG_NAME/README" <<-EOF
$PKG_SUMMARY

Version $(pkg_version) (commit $(pkg_commit)). $PKG_HOMEPAGE

Run generalszh-native or generals-native. The first time, point it at your
retail install (the folder that holds Data/):

    generalszh-native --install "/path/to/Command & Conquer Generals - Zero Hour"

Steam's default library is found without it. Game options (-xres 1920
-yres 1080, -win, -nologo, ...) follow on the command line.
EOF
log "staged in $stage"
