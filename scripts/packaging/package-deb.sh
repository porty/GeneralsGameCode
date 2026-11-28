#!/usr/bin/env bash
# Builds the .deb for Debian / Ubuntu releases, each in its own container
# (the binaries link to that release's libraries):
#
#   package-deb.sh [IMAGE...]        default: debian:trixie ubuntu:26.04
#
# Output: $PKG_OUT/debian/generalsgamecode_<version>-1~<codename>_amd64.deb
# The source is HEAD of this checkout (cloned inside the container: commit first).
. "$(dirname "$0")/lib.sh"
command -v docker > /dev/null || die "needs docker"
pkg_require_clean
[ $# -gt 0 ] || set -- debian:trixie ubuntu:26.04
mkdir -p "$PKG_OUT/debian"
for image in "$@"; do
	log "$image"
	# /work in a volume per image: a rerun rebuilds incrementally
	# (docker volume rm generalsgamecode-pkg-<image> starts afresh).
	docker run --rm \
		-v "generalsgamecode-pkg-${image//[:\/]/-}:/work" \
		-v "$PKG_ROOT:/src:ro" -v "$PKG_OUT/debian:/out" \
		-e PKG_VERSION="$(pkg_version)" -e PKG_COMMIT="$(pkg_commit)" \
		-e PKG_MAINTAINER="$PKG_MAINTAINER" -e PKG_HOMEPAGE="$PKG_HOMEPAGE" -e PKG_SUMMARY="$PKG_SUMMARY" \
		-e SDL3_TAG="${SDL3_TAG:-release-3.4.18}" \
		-e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" \
		"$image" bash /src/scripts/packaging/debian/in-container.sh
done
ls -1 "$PKG_OUT"/debian/*_"$(pkg_version)"-1~*_amd64.deb
