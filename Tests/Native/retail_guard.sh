# Sourced by the retail test scripts (retail.sh, retail_coverage.sh,
# retail_windows_replays.sh) before they create or write anything:
#
#   retail_find_data zh|generals   sets $data to the install, or exits 77 (skip)
#   retail_check_root DIR          exits 2 unless DIR is disjoint from the
#                                  protected paths (retail_protected: both
#                                  installs and Steam's tree; canonical paths,
#                                  DIR need not exist yet)
#   retail_output_dir ROOT         prints a new directory below ROOT (mktemp -d)
#   retail_listing                 prints a listing of $data (path, size, mtime);
#                                  exits 2 if it cannot be collected

# The driver's OS isolation, decided at run time: with a working bwrap the
# engine must run under it (RTS_HEADLESS_ISOLATION=require); without one the
# test is skipped (77), unless RTS_HEADLESS_ISOLATION=off asks for a run with
# the path guards only. Not Linux: the guards are all there is.
retail_require_isolation() {
	[ "$(uname)" = Linux ] || return 0
	[ "${RTS_HEADLESS_ISOLATION:-}" = off ] && { echo "retail: isolation off by request (RTS_HEADLESS_ISOLATION=off)"; return 0; }
	if command -v bwrap > /dev/null 2>&1 && bwrap --ro-bind / / --dev /dev --proc /proc --unshare-net -- /bin/true > /dev/null 2>&1; then
		RTS_HEADLESS_ISOLATION=require
		export RTS_HEADLESS_ISOLATION
		return 0
	fi
	echo "retail: no working bwrap (OS isolation); skipped (RTS_HEADLESS_ISOLATION=off runs with the path guards only)"
	exit 77
}

retail_find_data() {
	steam="${HOME:-}/.local/share/Steam/steamapps/common"
	[ "$(uname)" = Darwin ] && steam="${HOME:-}/Games"	# (batch 53)
	case $1 in
	zh) data=${RTS_RETAIL_ZH_DIR:-"$steam/Command & Conquer Generals - Zero Hour"} ;;
	generals) data=${RTS_RETAIL_GENERALS_DIR:-"$steam/Command and Conquer Generals"} ;;
	*) echo "retail: unknown game $1"; exit 2 ;;
	esac
	if [ ! -d "$data" ]; then
		echo "retail: no retail $1 data at '$data' (set RTS_RETAIL_ZH_DIR or RTS_RETAIL_GENERALS_DIR); skipped"
		exit 77
	fi
}

# The canonical form of a path that may not exist: its nearest existing
# ancestor resolved (cd -P), then the missing components appended ("."
# dropped). Fails (status 1, no output) when it cannot be resolved, or when
# ".." follows a component that does not exist (A/missing/../link would
# otherwise name A/link without resolving the link).
retail_canonical() {
	p=$1
	case $p in /*) ;; *) p="$(pwd -P)/$p" ;; esac
	rest=
	while [ ! -d "$p" ]; do
		[ -e "$p" ] && return 1		# an existing non-directory component
		[ -L "$p" ] && return 1		# a dangling link: creating through it would create its target
		rest="$(basename "$p")/$rest"
		p=$(dirname "$p")
	done
	base=$(cd -P "$p" 2>/dev/null && pwd -P) || return 1
	[ -n "$base" ] || return 1
	old_ifs=$IFS
	IFS=/
	set -f
	for c in $rest; do
		case $c in
		''|.) ;;
		..) IFS=$old_ifs; set +f; return 1 ;;
		*) base="${base%/}/$c" ;;
		esac
	done
	IFS=$old_ifs
	set +f
	# "//" (which cd -P may keep) and other spellings of the root are "/".
	[ "$base" -ef / ] && base=/
	printf '%s\n' "$base"
}

# Where a canonical path physically is, "MAJ:MIN PATH": the device of the
# mount covering its nearest existing ancestor and the path inside that file
# system (findmnt's FSROOT joined with the rest), so a bind mount of a
# directory inside a protected tree is seen as inside it. Empty without
# findmnt (Linux util-linux) or when it fails.
retail_physical() {
	command -v findmnt > /dev/null 2>&1 || return 0
	e=$1
	while [ ! -e "$e" ] && [ "$e" != / ]; do e=$(dirname "$e"); done
	dev=$(findmnt -no MAJ:MIN -T "$e" 2>/dev/null | head -n 1) || return 0
	fsroot=$(findmnt -no FSROOT -T "$e" 2>/dev/null | head -n 1) || return 0
	target=$(findmnt -no TARGET -T "$e" 2>/dev/null | head -n 1) || return 0
	[ -n "$dev" ] && [ -n "$target" ] || return 0
	rest=${1#"$target"}
	printf '%s %s\n' "$dev" "${fsroot%/}/${rest#/}"
}

# Whether $1 and $2 (canonical) are on one file system and one lies inside the other physically.
retail_physically_overlap() {
	pa=$(retail_physical "$1"); pb=$(retail_physical "$2")
	[ -n "$pa" ] && [ -n "$pb" ] || return 1
	[ "${pa%% *}" = "${pb%% *}" ] || return 1
	a=${pa#* }; b=${pb#* }
	case "${a%/}/" in "${b%/}"/*) return 0 ;; esac
	case "${b%/}/" in "${a%/}"/*) return 0 ;; esac
	return 1
}

# Whether the existing directory $2 is $1 or one of $1's existing ancestors,
# by identity (-ef: device and inode), so a bind mount or other alias of $2 is
# seen as $2.
retail_identity_within() {
	[ -d "$2" ] || return 1
	q=$1
	while :; do
		[ -e "$q" ] && [ "$q" -ef "$2" ] && return 0
		[ "$q" = / ] || [ -z "$q" ] && return 1
		q=$(dirname "$q")
	done
}

# The account's home directory (the password database, whatever $HOME says).
retail_account_home() {
	h=
	if command -v getent > /dev/null 2>&1; then
		h=$(getent passwd "$(id -u)" | cut -d: -f6)
	fi
	[ -n "$h" ] || h=$(eval echo "~$(id -un)" 2>/dev/null)
	printf '%s\n' "$h"
}

# The paths no test output may go into or contain: the install under test,
# both games' installs (overrides, Steam's defaults under the account's home
# and under $HOME) and Steam's own trees.
retail_protected() {
	for home in "$(retail_account_home)" "${HOME:-}"; do
		[ -n "$home" ] || continue
		steam_root="$home/.local/share/Steam"
		for p in "$steam_root" "$home/.steam" "$steam_root/steamapps/common/Command & Conquer Generals - Zero Hour" \
			"$steam_root/steamapps/common/Command and Conquer Generals" \
			"$home/Games/Command & Conquer Generals - Zero Hour" "$home/Games/Command and Conquer Generals"; do
			[ -e "$p" ] || continue
			retail_canonical "$p" || { echo "retail: FAIL: cannot resolve '$p'" >&2; return 1; }
		done
	done
	for p in "$data" "${RTS_RETAIL_ZH_DIR:-}" "${RTS_RETAIL_GENERALS_DIR:-}"; do
		[ -n "$p" ] && [ -e "$p" ] || continue
		retail_canonical "$p" || { echo "retail: FAIL: cannot resolve '$p'" >&2; return 1; }
	done
}

# Exits 2 unless DIR may hold output: not "/", no "steamapps" component (any
# Steam library), disjoint from every protected path.
retail_check_root() {
	r=$(retail_canonical "$1") || { echo "retail: FAIL: cannot resolve '$1' safely (\"..\" after a missing component?); refusing"; exit 2; }
	[ "$r" != / ] || { echo "retail: FAIL: '$1' is the file system root; refusing"; exit 2; }
	case "/$(printf '%s' "$r" | tr '[:upper:]' '[:lower:]')/" in
	*/steamapps/*) echo "retail: FAIL: '$1' lies in a Steam library (steamapps); refusing"; exit 2 ;;
	esac
	protected=$(retail_protected) || exit 2
	[ -n "$protected" ] || { echo "retail: FAIL: no protected path resolved; refusing"; exit 2; }
	# (No here-document: under macos_sandbox.sh Apple's /bin/sh cannot make one, and
	# the loop checked nothing; batch 53b. An exit in the loop is the pipeline's status.)
	printf '%s\n' "$protected" | {
	checked=0
	while IFS= read -r d; do
		[ -n "$d" ] || continue
		checked=$((checked + 1))
		case "${r%/}/" in "${d%/}"/*) echo "retail: FAIL: '$1' lies inside '$d' (protected); refusing"; exit 2 ;; esac
		case "${d%/}/" in "${r%/}"/*) echo "retail: FAIL: '$1' contains '$d' (protected); refusing"; exit 2 ;; esac
		retail_identity_within "$r" "$d" && { echo "retail: FAIL: '$1' lies inside '$d' (protected, by identity); refusing"; exit 2; }
		retail_identity_within "$d" "$r" && { echo "retail: FAIL: '$1' contains '$d' (protected, by identity); refusing"; exit 2; }
		retail_physically_overlap "$r" "$d" && { echo "retail: FAIL: '$1' overlaps '$d' physically (a bind mount?); refusing"; exit 2; }
	done
	[ $checked -gt 0 ] || { echo "retail: FAIL: '$1' was checked against no protected path; refusing"; exit 2; }
	} || exit 2
	return 0
}

# A new directory below ROOT (created exclusively, mktemp -d) for a script's
# own output files, so that nothing a caller left in ROOT (a link named like
# an output file) is written through. Checked again once created (a link
# swapped in meanwhile): it must resolve directly below ROOT and pass
# retail_check_root, else it is removed and the script stops.
retail_output_dir() {
	retail_check_root "$1" >&2
	mkdir -p "$1" || exit 2
	o=$(mktemp -d "$1/run.XXXXXX") || { echo "retail: FAIL: cannot create an output directory in '$1'" >&2; exit 2; }
	oc=$(retail_canonical "$o") && rc=$(retail_canonical "$1") && [ "$(dirname "$oc")" = "$rc" ] && [ ! -L "$o" ] \
		|| { rmdir "$o" 2>/dev/null; echo "retail: FAIL: the output directory '$o' moved; refusing" >&2; exit 2; }
	(retail_check_root "$oc") > /dev/null || { rmdir "$o" 2>/dev/null; echo "retail: FAIL: the output directory '$o' is protected; refusing" >&2; exit 2; }
	printf '%s\n' "$oc"
}

retail_listing() {
	# GNU stat (-c), else BSD stat (-f); the flavour is detected first. Each
	# stage's status is checked (a pipeline would only report sort's).
	if stat -c '%s' "$data" > /dev/null 2>&1; then
		flag=-c form='%n %s %Y'
	elif stat -f '%z' "$data" > /dev/null 2>&1; then
		flag=-f form='%N %z %m'
	else
		echo "retail: FAIL: no usable stat" >&2; exit 2
	fi
	raw=$(find "$data" -exec stat "$flag" "$form" {} +) || { echo "retail: FAIL: cannot list '$data'" >&2; exit 2; }
	[ -n "$raw" ] || { echo "retail: FAIL: empty listing of '$data'" >&2; exit 2; }
	printf '%s\n' "$raw" | sort
}
