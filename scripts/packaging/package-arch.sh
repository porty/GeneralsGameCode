#!/usr/bin/env bash
# Builds the Arch Linux package from this checkout:
#
#   package-arch.sh [--no-build]
#
# Output: $PKG_OUT/arch/generalsgamecode-<version>-1-x86_64.pkg.tar.zst
# --no-build packages the tree build-linux.sh staged last time.
. "$(dirname "$0")/lib.sh"
command -v makepkg > /dev/null || die "needs makepkg (an Arch Linux host)"

build=$PKG_ROOT/build/pkg-linux
[ "${1:-}" = --no-build ] || { pkg_require_clean; "$PKG_SCRIPTS/build-linux.sh" --build-dir "$build"; }
[ -x "$build/stage/usr/lib/$PKG_NAME/generalszh-native" ] || die "nothing staged in $build/stage (run build-linux.sh)"

work=$PKG_ROOT/build/pkg-arch
rm -rf "$work"; mkdir -p "$work" "$PKG_OUT/arch"
cp "$PKG_SCRIPTS/arch/PKGBUILD" "$work/"
(cd "$work" && PKG_VERSION=$(pkg_version) PKG_SUMMARY=$PKG_SUMMARY PKG_HOMEPAGE=$PKG_HOMEPAGE PKG_STAGE=$build/stage \
	PKGDEST=$PKG_OUT/arch makepkg --force --nodeps --noconfirm)
ls -1 "$PKG_OUT"/arch/$PKG_NAME-$(pkg_version)-*.pkg.tar.zst
