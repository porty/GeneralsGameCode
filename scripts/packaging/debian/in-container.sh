#!/usr/bin/env bash
# Runs inside a Debian / Ubuntu container (package-deb.sh): build
# dependencies, SDL3 3.4 when the distribution's is older, the clients
# (build-linux.sh), then the .deb with its Depends from dpkg-shlibdeps.
# /src: the checkout (read-only); /out: where the .deb goes.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
. /etc/os-release
codename=${VERSION_CODENAME:?}

apt-get update -qq
apt-get install -y -qq --no-install-recommends \
	build-essential cmake ninja-build git ca-certificates python3 pkg-config file patchelf dpkg-dev \
	libopenal-dev libmpg123-dev zlib1g-dev libgl-dev libegl-dev \
	libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev > /dev/null

ver_ge() { dpkg --compare-versions "$1" ge "$2"; }
sdl_cand=$(apt-cache policy libsdl3-dev 2>/dev/null | sed -n 's/^ *Candidate: //p')
sdl3_prefix=
if [ -n "$sdl_cand" ] && [ "$sdl_cand" != "(none)" ] && ver_ge "$sdl_cand" 3.4; then
	echo "==> SDL3 from $ID $codename ($sdl_cand)"
	apt-get install -y -qq --no-install-recommends libsdl3-dev > /dev/null
else
	echo "==> $ID $codename has SDL3 '${sdl_cand:-none}': building SDL3 ${SDL3_TAG:?} to bundle"
	apt-get install -y -qq --no-install-recommends \
		libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev \
		libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libdrm-dev libgbm-dev \
		libpulse-dev libpipewire-0.3-dev libasound2-dev libudev-dev libdbus-1-dev > /dev/null
	if [ "$(cat /work/sdl3/.tag 2> /dev/null)" != "$SDL3_TAG" ]; then
		rm -rf /work/sdl3-src /work/sdl3-build /work/sdl3
		git clone -q --depth 1 --branch "$SDL3_TAG" https://github.com/libsdl-org/SDL.git /work/sdl3-src
		cmake -S /work/sdl3-src -B /work/sdl3-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
			-DCMAKE_INSTALL_PREFIX=/work/sdl3 -DCMAKE_INSTALL_LIBDIR=lib -DSDL_TESTS=OFF -DSDL_STATIC=OFF > /dev/null
		cmake --build /work/sdl3-build > /dev/null
		cmake --install /work/sdl3-build > /dev/null
		echo "$SDL3_TAG" > /work/sdl3/.tag
	fi
	sdl3_prefix=/work/sdl3
fi

git config --global --add safe.directory '*'
# /work is a volume kept between runs (package-deb.sh): the source refreshed
# to /src's HEAD, the build tree reused.
if [ -d /work/src/.git ]; then
	git -C /work/src fetch -q --depth 1 file:///src HEAD && git -C /work/src checkout -q --force FETCH_HEAD
else
	git clone -q --depth 1 file:///src /work/src
fi
cd /work/src
./scripts/packaging/build-linux.sh --build-dir /work/build ${sdl3_prefix:+--sdl3-prefix "$sdl3_prefix"}
stage=/work/build/stage

# Depends: dpkg-shlibdeps over the clients (the bundled SDL3 is private:
# searched in the package's own directory first, so it is not a dependency).
mkdir -p /work/shlib/debian
printf 'Source: generalsgamecode\n\nPackage: generalsgamecode\nArchitecture: amd64\n' > /work/shlib/debian/control
lib=$stage/usr/lib/generalsgamecode
# --ignore-missing-info: the bundled libSDL3 belongs to no installed package.
deps=$(cd /work/shlib && dpkg-shlibdeps -O --ignore-missing-info -l"$lib" -e "$lib/generalszh-native" -e "$lib/generals-native" |
	sed -n 's/^shlibs:Depends=//p')
[ -n "$deps" ] || { echo "dpkg-shlibdeps found no dependencies" >&2; exit 1; }
deps=$(printf '%s' "$deps" | sed 's/libsdl3-0 ([^)]*)/libsdl3-0 (>= 3.4)/')
# SDL opens GL / EGL at run time (no ELF dependency): needed either way. The
# bundled SDL also opens the display servers' libraries itself, which the
# distribution's libsdl3-0 would otherwise pull in.
deps="$deps, libegl1, libgl1"
recommends=
[ -z "$sdl3_prefix" ] || recommends="libwayland-client0, libwayland-egl1, libwayland-cursor0, libxkbcommon0, libdecor-0-0, libx11-6, libxext6, libxcursor1, libxrandr2, libxi6, libxfixes3, libxss1"

version="${PKG_VERSION:?}-1~$codename"
size=$(du -sk "$stage" | cut -f1)
mkdir -p "$stage/DEBIAN"
cat > "$stage/DEBIAN/control" <<CTL
Package: generalsgamecode
Version: $version
Architecture: amd64
Maintainer: ${PKG_MAINTAINER:?}
Installed-Size: $size
Depends: $deps
${recommends:+Recommends: $recommends
}Suggests: generalsgamecode-data-zh, generalsgamecode-data-generals
Section: games
Priority: optional
Homepage: ${PKG_HOMEPAGE:?}
Description: ${PKG_SUMMARY:?}
 Native Linux clients (generalszh-native, generals-native) of the community
 engine, built from commit ${PKG_COMMIT:?}. They run over an existing retail
 install of the game: the game data is not part of this package.
CTL
deb=/out/generalsgamecode_${version}_amd64.deb
dpkg-deb --root-owner-group -Zxz --build "$stage" "$deb"
dpkg-deb -I "$deb"
chown "${HOST_UID:?}:${HOST_GID:?}" "$deb"
