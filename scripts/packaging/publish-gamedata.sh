#!/usr/bin/env bash
# Uploads the game data packages (package-gamedata.sh) to PRIVATE Artifact
# Keeper repositories, never anywhere else:
#
#   publish-gamedata.sh [--create] [--dry-run] [deb] [arch] [nuget]   default: all three
#
#   deb    build/packages/gamedata/*_all.deb       -> $AK_DATA_DEB_REPO (debian), component "data"
#   arch   build/packages/gamedata/*-any.pkg.tar.zst -> $AK_DATA_ARCH_REPO (pacman)
#   nuget  build/packages/gamedata/*.nupkg         -> $AK_DATA_NUGET_REPO (nuget)
#
# Repositories (defaults): AK_DATA_DEB_REPO=gamedata-deb AK_DATA_ARCH_REPO=gamedata-arch
#   AK_DATA_NUGET_REPO=gamedata-nuget. --create makes missing ones, private.
#
# The game data is not redistributable. Before any upload each repository
# must be private: visibility "private" (not "public", nor "internal", which
# every signed-in user reads), no anonymous access, and an anonymous request
# to it refused. After each upload the file itself is requested anonymously;
# if that succeeds the file is deleted again and the script stops.
. "$(dirname "$0")/lib.sh"

AK_DATA_DEB_REPO=${AK_DATA_DEB_REPO:-gamedata-deb}
AK_DATA_ARCH_REPO=${AK_DATA_ARCH_REPO:-gamedata-arch}
AK_DATA_NUGET_REPO=${AK_DATA_NUGET_REPO:-gamedata-nuget}
data=$PKG_ROOT/build/packages/gamedata

create=0 dry=0
while [ $# -gt 0 ]; do
	case $1 in
	--create) create=1; shift ;;
	--dry-run) dry=1; shift ;;
	*) break ;;
	esac
done
[ $# -gt 0 ] || set -- deb arch nuget

# anon_status PATH: the HTTP status of an unauthenticated GET.
anon_status() { curl -s -o /dev/null -w '%{http_code}' "$ARTIFACT_KEEPER_URL$1"; }

# require_private KEY FORMAT PROBE-PATH
require_private() {
	local key=$1 format=$2 probe=$3 info tmp
	tmp=$(mktemp)
	# Not in $(...): AK_STATUS must reach this shell.
	if AK_QUIET=1 ak_curl GET "/api/v1/repositories/$key" > "$tmp"; then info=$(cat "$tmp"); else info=; fi
	rm -f "$tmp"
	if [ -z "$info" ]; then
		[ "$AK_STATUS" = 404 ] || die "$key: HTTP $AK_STATUS"
		[ $create = 1 ] || die "repository '$key' does not exist (--create makes it, private)"
		log "create $key ($format, private)"
		if [ $dry = 1 ]; then echo "would create $key"; return; fi
		ak_curl POST /api/v1/repositories -H 'Content-Type: application/json' \
			-d "{\"key\":\"$key\",\"name\":\"Game data ($format, private)\",\"format\":\"$format\",\"repo_type\":\"local\",\"visibility\":\"private\",\"description\":\"Retail game data: not redistributable, private only\"}" > /dev/null
		info=$(ak_curl GET "/api/v1/repositories/$key")
	fi
	printf '%s' "$info" | python3 -c '
import json, sys
r = json.load(sys.stdin); key, fmt = sys.argv[1], sys.argv[2]
bad = []
if r.get("format") != fmt: bad.append("format %s, not %s" % (r.get("format"), fmt))
if r.get("visibility") != "private": bad.append("visibility %r" % r.get("visibility"))
if r.get("is_public") is not False: bad.append("is_public %r" % r.get("is_public"))
if r.get("allow_anonymous_access") is not False: bad.append("anonymous access %r" % r.get("allow_anonymous_access"))
if bad: sys.exit("%s is not private: %s. Game data goes only to private repositories." % (key, ", ".join(bad)))
' "$key" "$format" || exit 1
	local s; s=$(anon_status "$probe")
	case $s in 401|403|404) ;; *) die "$key: an anonymous GET $probe answered $s (expected 401/403/404): not uploading game data" ;; esac
	log "$key: private (visibility private, no anonymous access, anonymous request refused: $s)"
}

# after_upload KEY DOWNLOAD-PATH DELETE-PATH: the uploaded file must not be readable anonymously.
after_upload() {
	local s; s=$(anon_status "$2")
	case $s in 401|403|404) return ;; esac
	echo "${0##*/}: $1: the uploaded file is readable anonymously (HTTP $s at $2): deleting it" >&2
	ak_curl DELETE "$3" > /dev/null || echo "${0##*/}: DELETE $3 FAILED: remove it by hand" >&2
	exit 1
}

run() { if [ $dry = 1 ]; then echo "would: $*"; else "$@"; fi; }

publish_deb() {
	local debs=("$data"/*_all.deb) d f name
	[ -e "${debs[0]}" ] || die "no $data/*_all.deb (run package-gamedata.sh)"
	require_private "$AK_DATA_DEB_REPO" debian "/debian/$AK_DATA_DEB_REPO/dists/stable/Release"
	for d in "${debs[@]}"; do
		run ak_put_deb "$AK_DATA_DEB_REPO" data "$d"
		f=${d##*/}; name=${f%%_*}
		[ $dry = 1 ] || after_upload "$AK_DATA_DEB_REPO" "/debian/$AK_DATA_DEB_REPO/pool/data/${name:0:1}/$name/$f" \
			"/debian/$AK_DATA_DEB_REPO/pool/data/${name:0:1}/$name/$f"
	done
}

publish_arch() {
	local pkgs=("$data"/*-any.pkg.tar.zst) p
	[ -e "${pkgs[0]}" ] || die "no $data/*-any.pkg.tar.zst (run package-gamedata.sh)"
	require_private "$AK_DATA_ARCH_REPO" pacman "/pacman/$AK_DATA_ARCH_REPO/x86_64/gamedata.db"
	for p in "${pkgs[@]}"; do
		run ak_put_pacman "$AK_DATA_ARCH_REPO" "$p"
		[ $dry = 1 ] || after_upload "$AK_DATA_ARCH_REPO" "/pacman/$AK_DATA_ARCH_REPO/x86_64/${p##*/}" \
			"/pacman/$AK_DATA_ARCH_REPO/x86_64/${p##*/}"
	done
}

publish_nuget() {
	local pkgs=("$data"/*.nupkg) p f id ver
	[ -e "${pkgs[0]}" ] || die "no $data/*.nupkg (run package-gamedata.sh)"
	require_private "$AK_DATA_NUGET_REPO" nuget "/nuget/$AK_DATA_NUGET_REPO/v3/index.json"
	for p in "${pkgs[@]}"; do
		run ak_put_nuget "$AK_DATA_NUGET_REPO" "$p"
		f=${p##*/}; f=${f%.nupkg}; id=${f%%.[0-9]*}; ver=${f#"$id".}
		[ $dry = 1 ] || after_upload "$AK_DATA_NUGET_REPO" "/nuget/$AK_DATA_NUGET_REPO/v3/flatcontainer/$id/$ver/$id.$ver.nupkg" \
			"/nuget/$AK_DATA_NUGET_REPO/api/v2/package/$id/$ver"
	done
}

for target in "$@"; do
	case $target in
	deb|arch|nuget) log "publish game data: $target"; "publish_$target" ;;
	*) die "unknown target $target (deb, arch, nuget)" ;;
	esac
done

cat <<EOF

Install (an API key with read access to the private repositories is needed):
  Debian    /etc/apt/auth.conf.d/generalsgamecode.conf (mode 600):
              machine ${ARTIFACT_KEEPER_URL#https://}/debian/$AK_DATA_DEB_REPO login <user> password <api key>
            deb [signed-by=...] $ARTIFACT_KEEPER_URL/debian/$AK_DATA_DEB_REPO stable data
            sudo apt install generalsgamecode-data-zh generalsgamecode-data-generals
  Arch      [generalsgamecode-data]
            Server = https://<user>:<api key>@${ARTIFACT_KEEPER_URL#https://}/pacman/$AK_DATA_ARCH_REPO/\$arch
  Windows   choco source add -n=generalsgamecode-data -s="$ARTIFACT_KEEPER_URL/nuget/$AK_DATA_NUGET_REPO/v3/index.json" -u=<user> -p=<api key>
            choco install generalsgamecode-data-zh generalsgamecode-data-generals --source=generalsgamecode-data
EOF
