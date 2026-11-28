#!/usr/bin/env bash
# Packages your own retail game installs as game data packages, for a
# PRIVATE repository only (publish-gamedata.sh refuses any other):
#
#   package-gamedata.sh [zh] [generals]          default: both
#
#   generalsgamecode-data-zh        Zero Hour      from $RTS_RETAIL_ZH_DIR or Steam's default library
#   generalsgamecode-data-generals  Generals       from $RTS_RETAIL_GENERALS_DIR or Steam's default library
#
# Each install is packaged whole (Steam's install script, logs and the
# redistributable installers left out) as:
#   .deb (Architecture: all)  /usr/share/generalsgamecode/data/<game>/
#   Arch (any)                /usr/share/generalsgamecode/data/<game>/
#   .nupkg (Chocolatey)       portable: tools\game\ in the package's lib folder
# The code packages' launchers (Linux) and install script (Windows) look there.
#
# Output: build/packages/gamedata/ (never under version control: build/ is ignored).
# Version: the retail patch level (1.04 Zero Hour, 1.08 Generals) and a
# revision, $PKG_DATA_REVISION (default 1): raise it to upload again.
. "$(dirname "$0")/lib.sh"

out=$PKG_ROOT/build/packages/gamedata
work=$PKG_ROOT/build/pkg-gamedata
rev=${PKG_DATA_REVISION:-1}
steam=$HOME/.local/share/Steam/steamapps/common
[ $# -gt 0 ] || set -- zh generals
command -v docker > /dev/null || die "needs docker (dpkg-deb)"
command -v makepkg > /dev/null || die "needs makepkg"
mkdir -p "$out" "$work"

for game in "$@"; do
	case $game in
	zh) src=${RTS_RETAIL_ZH_DIR:-$steam/Command & Conquer Generals - Zero Hour}; ver=1.04; title="Command & Conquer Generals Zero Hour" ;;
	generals) src=${RTS_RETAIL_GENERALS_DIR:-$steam/Command and Conquer Generals}; ver=1.08; title="Command & Conquer Generals" ;;
	*) die "unknown game $game (zh, generals)" ;;
	esac
	[ -d "$src/Data" ] || die "no $title install at '$src'"
	name=$PKG_NAME-data-$game
	desc="$title game data (your retail install, packaged for a private repository)"
	log "$name $ver-$rev from $src"

	# The install, staged by reflink copies where the file system allows (btrfs, xfs).
	stage=$work/$game/root
	game_dir=$stage/usr/share/$PKG_NAME/data/$game
	rm -rf "$work/$game"; mkdir -p "$game_dir"
	(cd "$src" && find . -type f ! -name installScript.vdf ! -name '*.log' ! -path './RedistInstallers/*' -print0 |
		cpio -0 -pdm --quiet "$game_dir")
	find "$game_dir" -type d -exec chmod 755 {} +
	find "$game_dir" -type f -exec chmod 644 {} +
	size=$(du -sk "$stage" | cut -f1)
	log "  $(find "$game_dir" -type f | wc -l) files, $((size / 1024)) MiB"

	# Debian: one package for every release (no dependencies, no code).
	mkdir -p "$stage/DEBIAN"
	cat > "$stage/DEBIAN/control" <<-EOF
	Package: $name
	Version: $ver-$rev
	Architecture: all
	Maintainer: $PKG_MAINTAINER
	Installed-Size: $size
	Section: non-free/games
	Priority: optional
	Enhances: $PKG_NAME
	Description: $desc
	 The retail files the native clients of the $PKG_NAME package run over,
	 installed in /usr/share/$PKG_NAME/data/$game. Not redistributable: for a
	 private repository only.
	EOF
	deb=${name}_$ver-${rev}_all.deb
	docker run --rm -v "$stage:/stage:ro" -v "$out:/out" debian:trixie \
		bash -c "dpkg-deb --root-owner-group -Zzstd -z3 --build /stage /out/$deb > /dev/null && chown $(id -u):$(id -g) /out/$deb"
	rm -rf "$stage/DEBIAN"
	log "  $deb"

	# Arch: the same tree.
	mkdir -p "$work/$game/arch"
	cat > "$work/$game/arch/PKGBUILD" <<-EOF
	pkgname=$name
	pkgver=$ver
	pkgrel=$rev
	pkgdesc="$desc"
	arch=(any)
	url=$PKG_HOMEPAGE
	license=(LicenseRef-proprietary)
	options=(!strip !debug)
	package() { cp -a --reflink=auto "$stage/." "\$pkgdir/"; }
	EOF
	printf 'source /etc/makepkg.conf\nCOMPRESSZST=(zstd -c -T0 -3 -)\n' > "$work/$game/makepkg.conf"
	(cd "$work/$game/arch" && PKGDEST=$out makepkg --config "$work/$game/makepkg.conf" --force --nodeps --noconfirm > "$work/$game/makepkg.log" 2>&1) ||
		{ tail -20 "$work/$game/makepkg.log"; die "makepkg failed"; }
	log "  $name-$ver-$rev-any.pkg.tar.zst"

	# Chocolatey: portable, the install in tools\game; shims suppressed for
	# the game's own executables (.ignore files).
	tools=$work/$game/nupkg/tools
	mkdir -p "$tools"
	cp -a --reflink=auto "$game_dir" "$tools/game"
	find "$tools/game" -iname '*.exe' -exec touch {}.ignore \;
	cat > "$tools/chocolateyInstall.ps1" <<-'EOF'
	# Portable: the game stays in this package's folder (tools\game). The
	# generalsgamecode package copies its executables there: install it after
	# this one, or reinstall it (choco install generalsgamecode --force).
	$game = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Definition) 'game'
	Write-Host "Game data installed in $game"
	if (Test-Path (Join-Path $env:ChocolateyInstall 'lib\generalsgamecode')) {
	  Write-Host 'generalsgamecode is installed: run "choco install generalsgamecode --force" to add its executables here.'
	}
	EOF
	python3 "$PKG_SCRIPTS/windows/make_nupkg.py" "$out/$name.$ver.$rev.nupkg" --store \
		--id "$name" --version "$ver.$rev" --title "$title data" --authors "Electronic Arts" \
		--summary "$desc" --description "$desc. Portable: installed in the package's own folder." \
		--project-url "$PKG_HOMEPAGE" --license-url "$PKG_HOMEPAGE" --tools "$tools" > /dev/null
	log "  $name.$ver.$rev.nupkg"
	rm -rf "$work/$game"
done
ls -lh "$out"
