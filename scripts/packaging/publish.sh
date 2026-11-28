#!/usr/bin/env bash
# Uploads the packages built for this version to Artifact Keeper:
#
#   publish.sh [--dry-run] [windows] [debian] [arch]      default: all three
#
#   windows  $PKG_OUT/windows/*.nupkg  -> $AK_NUGET_REPO (NuGet: choco install)
#            $PKG_OUT/windows/*.zip    -> $AK_GENERIC_REPO generalsgamecode/<version>/
#   debian   $PKG_OUT/debian/*.deb     -> $AK_DEB_REPO, component = the release's codename
#   arch     $PKG_OUT/arch/*.pkg.tar.zst -> $AK_ARCH_REPO: a pacman repository when
#            its format is pacman (the server builds the database), otherwise a
#            static pacman repository written into the generic repository
#            under arch/x86_64/ (the database built here with repo-add)
#
# Repositories (defaults): AK_NUGET_REPO=nugetstuff AK_DEB_REPO=debstuff
#   AK_GENERIC_REPO=miscstuff AK_ARCH_REPO=$AK_GENERIC_REPO
# Credentials: ARTIFACT_KEEPER_TOKEN or ARTIFACT_KEEPER_TOKEN_FILE (lib.sh).
#
# Artifacts are immutable: a version already uploaded is refused (HTTP 409);
# commit, so that the version changes, and package again.
. "$(dirname "$0")/lib.sh"

AK_NUGET_REPO=${AK_NUGET_REPO:-nugetstuff}
AK_DEB_REPO=${AK_DEB_REPO:-debstuff}
AK_GENERIC_REPO=${AK_GENERIC_REPO:-miscstuff}
AK_ARCH_REPO=${AK_ARCH_REPO:-$AK_GENERIC_REPO}
ARCH_DB=$PKG_NAME          # the [section] users add to pacman.conf

dry=0
[ "${1:-}" = --dry-run ] && { dry=1; shift; }
[ $# -gt 0 ] || set -- windows debian arch
v=$(pkg_version)

run() { if [ $dry = 1 ]; then echo "would: $*"; else "$@"; fi; }
found() { [ $# -gt 0 ] && [ -e "$1" ]; }

check_repo() { # key expected-format...
	local key=$1 fmt; shift
	fmt=$(ak_repo_format "$key")
	[ -n "$fmt" ] || die "repository '$key' is not visible to this API key"
	for want in "$@"; do [ "$fmt" = "$want" ] && { echo "$fmt"; return; }; done
	die "repository '$key' is $fmt, expected $*"
}

publish_windows() {
	local nupkg=("$PKG_OUT"/windows/$PKG_NAME.$v.nupkg) zip=("$PKG_OUT"/windows/$PKG_NAME-$v-win32.zip)
	found "${nupkg[@]}" || die "no $PKG_OUT/windows/$PKG_NAME.$v.nupkg (run package-windows.sh)"
	check_repo "$AK_NUGET_REPO" nuget > /dev/null
	check_repo "$AK_GENERIC_REPO" generic > /dev/null
	run ak_put_nuget "$AK_NUGET_REPO" "${nupkg[0]}"
	found "${zip[@]}" && run ak_put_generic "$AK_GENERIC_REPO" "$PKG_NAME/$v/${zip[0]##*/}" "${zip[0]}"
}

publish_debian() {
	local debs=("$PKG_OUT"/debian/${PKG_NAME}_$v-1~*_amd64.deb) d codename
	found "${debs[@]}" || die "no $PKG_OUT/debian/${PKG_NAME}_$v-1~*_amd64.deb (run package-deb.sh)"
	check_repo "$AK_DEB_REPO" debian > /dev/null
	for d in "${debs[@]}"; do
		codename=${d##*~}; codename=${codename%%_*}
		run ak_put_deb "$AK_DEB_REPO" "$codename" "$d"
	done
}

publish_arch() {
	local pkgs=("$PKG_OUT"/arch/$PKG_NAME-$v-*-x86_64.pkg.tar.zst) fmt
	found "${pkgs[@]}" || die "no $PKG_OUT/arch/$PKG_NAME-$v-*-x86_64.pkg.tar.zst (run package-arch.sh)"
	fmt=$(check_repo "$AK_ARCH_REPO" pacman generic)
	if [ "$fmt" = pacman ]; then
		run ak_put_pacman "$AK_ARCH_REPO" "${pkgs[0]}"
		return
	fi
	# A static repository: the package, then the databases naming it (only
	# this version: pacman installs the newest anyway). Uploaded last, so a
	# client never reads a database naming a package that is not there yet.
	command -v repo-add > /dev/null || die "needs repo-add (pacman)"
	local db=$PKG_ROOT/build/pkg-arch-repo f
	rm -rf "$db"; mkdir -p "$db"
	cp "${pkgs[0]}" "$db/"
	(cd "$db" && repo-add -q "$ARCH_DB.db.tar.gz" "${pkgs[0]##*/}")
	run ak_put_generic "$AK_ARCH_REPO" "arch/x86_64/${pkgs[0]##*/}" "${pkgs[0]}"
	for f in "$ARCH_DB.db.tar.gz" "$ARCH_DB.files.tar.gz" "$ARCH_DB.db" "$ARCH_DB.files"; do
		run ak_put_generic "$AK_ARCH_REPO" "arch/x86_64/$f" "$(readlink -f "$db/$f")" replace
	done
}

for target in "$@"; do
	case $target in
	windows|debian|arch) log "publish $target $v"; "publish_$target" ;;
	macos) echo "${0##*/}: macOS: no client to package yet (the macOS presets build the foundation tests only)" >&2 ;;
	*) die "unknown target $target (windows, debian, arch)" ;;
	esac
done

base=$ARTIFACT_KEEPER_URL
cat <<EOF

Install:
  Windows   choco source add -n=$AK_NUGET_REPO -s="$base/nuget/$AK_NUGET_REPO/v3/index.json"
            choco install $PKG_NAME --source=$AK_NUGET_REPO
  Debian    curl -fsSL $base/debian/$AK_DEB_REPO/gpg-key.asc | sudo gpg --dearmor -o /usr/share/keyrings/$PKG_NAME.gpg
            echo "deb [signed-by=/usr/share/keyrings/$PKG_NAME.gpg] $base/debian/$AK_DEB_REPO <codename> <codename>" | sudo tee /etc/apt/sources.list.d/$PKG_NAME.list
            sudo apt update && sudo apt install $PKG_NAME
  Arch      [$ARCH_DB] in /etc/pacman.conf with SigLevel = Optional TrustAll and
            Server = $( [ "$(ak_repo_format "$AK_ARCH_REPO" 2> /dev/null)" = pacman ] && echo "$base/pacman/$AK_ARCH_REPO/\$arch" || echo "$base/api/v1/repositories/$AK_ARCH_REPO/download/arch/\$arch" )
EOF
