# Shared helpers of the packaging scripts (sourced, bash).
#
# Environment:
#   ARTIFACT_KEEPER_URL         the server (default https://artifactkeeper.7x.io)
#   ARTIFACT_KEEPER_TOKEN       an API key, or
#   ARTIFACT_KEEPER_TOKEN_FILE  a file holding one (read only when a request is sent)
#   PKG_VERSION                 overrides the version computed from git
#   PKG_OUT                     where packages are written (default build/packages)

set -euo pipefail

PKG_ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
PKG_SCRIPTS=$PKG_ROOT/scripts/packaging
PKG_OUT=${PKG_OUT:-$PKG_ROOT/build/packages}
PKG_NAME=generalsgamecode
PKG_MAINTAINER=${PKG_MAINTAINER:-"GeneralsGameCode packagers <packagers@invalid>"}
PKG_HOMEPAGE=https://github.com/TheSuperHackers/GeneralsGameCode
PKG_SUMMARY="Community engine builds of Command & Conquer Generals and Zero Hour (game data not included)"
ARTIFACT_KEEPER_URL=${ARTIFACT_KEEPER_URL:-https://artifactkeeper.7x.io}

die() { echo "${0##*/}: $*" >&2; exit 1; }
log() { echo "==> $*" >&2; }

# The version every format can take: 0.1.<commits on HEAD>. Monotonic along a
# branch; the commit itself is recorded beside it (pkg_commit).
pkg_version() {
	if [ -n "${PKG_VERSION:-}" ]; then echo "$PKG_VERSION"; return; fi
	echo "0.1.$(git -C "$PKG_ROOT" rev-list --count HEAD)"
}
pkg_commit() { [ -n "${PKG_COMMIT:-}" ] && { echo "$PKG_COMMIT"; return; }; git -C "$PKG_ROOT" rev-parse --short=9 HEAD; }

# Refuses to package a tree whose tracked files differ from HEAD (the version
# would name a commit that is not what was built), unless PKG_ALLOW_DIRTY=1.
pkg_require_clean() {
	[ "${PKG_ALLOW_DIRTY:-0}" = 1 ] && return
	git -C "$PKG_ROOT" diff --quiet HEAD -- || die "tracked files differ from HEAD (commit, or PKG_ALLOW_DIRTY=1)"
}

# ---------------------------------------------------------------------------
# Artifact Keeper
# ---------------------------------------------------------------------------

_ak_key() {
	if [ -n "${ARTIFACT_KEEPER_TOKEN:-}" ]; then printf '%s' "$ARTIFACT_KEEPER_TOKEN"; return; fi
	[ -n "${ARTIFACT_KEEPER_TOKEN_FILE:-}" ] || die "set ARTIFACT_KEEPER_TOKEN or ARTIFACT_KEEPER_TOKEN_FILE"
	tr -d '\r\n' < "$ARTIFACT_KEEPER_TOKEN_FILE"
}

# ak_curl METHOD URL-PATH [curl args...]: an authenticated request; prints the
# body, fails on an HTTP error (the body on stderr unless AK_QUIET=1). The
# status is left in AK_STATUS. The key goes through a header file
# descriptor, never on the command line.
AK_STATUS=
ak_curl() {
	local method=$1 path=$2; shift 2
	local body
	body=$(mktemp)
	AK_STATUS=$(curl -sS -X "$method" -o "$body" -w '%{http_code}' \
		-H @<(printf 'Authorization: Bearer %s\n' "$(_ak_key)") \
		"$@" "$ARTIFACT_KEEPER_URL$path") || { rm -f "$body"; die "$method $path: curl failed"; }
	if [ "${AK_STATUS:0:1}" != 2 ]; then
		if [ "${AK_QUIET:-0}" != 1 ]; then
			echo "${0##*/}: $method $path: HTTP $AK_STATUS" >&2
			cat "$body" >&2; echo >&2
		fi
		rm -f "$body"
		return 1
	fi
	cat "$body"; rm -f "$body"
}

# ak_repo_format KEY: the repository's format, or nothing when it is not visible.
ak_repo_format() {
	ak_curl GET "/api/v1/repositories?per_page=200" |
		python3 -c 'import json,sys; k=sys.argv[1]; print(next((r["format"] for r in json.load(sys.stdin)["items"] if r["key"]==k), ""))' "$1"
}

# ak_put_generic KEY PATH FILE [replace]: a file into a generic repository at
# PATH. A path already holding a file is refused (409: artifacts are
# immutable) unless "replace" is given (If-Match: *, for files that change
# from release to release, such as a pacman database).
ak_put_generic() {
	log "generic $1: $2"
	local url="/api/v1/repositories/$1/artifacts/$2"
	if AK_QUIET=1 ak_curl PUT "$url" -H 'Content-Type: application/octet-stream' -T "$3" > /dev/null; then return; fi
	if [ "$AK_STATUS" = 409 ] && [ "${4:-}" = replace ]; then
		# If-Match: * replaces on newer servers; 1.12.3 answers 409 to it as
		# well, so the old file is deleted and the new one uploaded (a client
		# reading in between misses the file once).
		AK_QUIET=1 ak_curl PUT "$url" -H 'Content-Type: application/octet-stream' -H 'If-Match: *' -T "$3" > /dev/null && return
		ak_curl DELETE "$url" > /dev/null
		ak_curl PUT "$url" -H 'Content-Type: application/octet-stream' -T "$3" > /dev/null
		return
	fi
	if [ "$AK_STATUS" = 409 ]; then
		# The same bytes already there (a rerun): fine. The ETag is the quoted SHA-256.
		local etag
		etag=$(curl -sI -H @<(printf 'Authorization: Bearer %s\n' "$(_ak_key)") \
			"$ARTIFACT_KEEPER_URL/api/v1/repositories/$1/download/$2" | tr -d '\r"' | sed -n 's/^[Ee][Tt]ag: *//p')
		if [ -n "$etag" ] && [ "$etag" = "$(sha256sum "$3" | cut -d' ' -f1)" ]; then
			log "  (already there, same content)"
			return
		fi
		die "generic $1: $2 exists already with other content (artifacts are immutable: a new version, or delete it first)"
	fi
	ak_curl PUT "$url" -H 'Content-Type: application/octet-stream' -T "$3" > /dev/null
}

# ak_put_nuget KEY FILE: a .nupkg pushed (the NuGet v2 push API, as nuget/choco push).
ak_put_nuget() {
	log "nuget $1: ${2##*/}"
	ak_curl PUT "/nuget/$1/api/v2/package" -F "package=@$2" > /dev/null
}

# ak_put_deb KEY COMPONENT FILE: a .deb into the apt repository's pool.
ak_put_deb() {
	local f=${3##*/} name=${3##*/}; name=${name%%_*}
	log "debian $1 ($2): $f"
	ak_curl PUT "/debian/$1/pool/$2/${name:0:1}/$name/$f" -H 'Content-Type: application/vnd.debian.binary-package' -T "$3" > /dev/null
}

# ak_put_pacman KEY FILE: a package into a pacman repository (server-built databases).
ak_put_pacman() {
	log "pacman $1: ${2##*/}"
	ak_curl PUT "/pacman/$1/${2##*/}" -H 'Content-Type: application/octet-stream' -T "$2" > /dev/null
}
