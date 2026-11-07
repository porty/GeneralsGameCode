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

retail_find_data() {
	steam="${HOME:-}/.local/share/Steam/steamapps/common"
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
# ancestor resolved (cd -P), then the missing components applied lexically
# ("." dropped, ".." the parent: a component that does not exist yet cannot
# be a link, and a canonical path has none). Fails (status 1, no output)
# when ".." would leave the root or the ancestor cannot be resolved.
retail_canonical() {
	p=$1
	case $p in /*) ;; *) p="$(pwd -P)/$p" ;; esac
	rest=
	while [ ! -d "$p" ]; do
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
		..) [ "$base" != / ] || { IFS=$old_ifs; set +f; return 1; }
			base=$(dirname "$base") ;;
		*) base="${base%/}/$c" ;;
		esac
	done
	IFS=$old_ifs
	set +f
	printf '%s\n' "$base"
}

# The paths no test output may go into or contain: the install under test,
# both games' installs (overrides or Steam's defaults) and Steam's own tree.
retail_protected() {
	steam_root="${HOME:-}/.local/share/Steam"
	steam="$steam_root/steamapps/common"
	for p in "$data" "${RTS_RETAIL_ZH_DIR:-"$steam/Command & Conquer Generals - Zero Hour"}" \
		"${RTS_RETAIL_GENERALS_DIR:-"$steam/Command and Conquer Generals"}" "$steam_root"; do
		[ -e "$p" ] || continue
		retail_canonical "$p" || { echo "retail: FAIL: cannot resolve '$p'" >&2; return 1; }
	done
}

retail_check_root() {
	r=$(retail_canonical "$1") || { echo "retail: FAIL: cannot resolve '$1'; refusing"; exit 2; }
	protected=$(retail_protected) || exit 2
	[ -n "$protected" ] || { echo "retail: FAIL: no protected path resolved; refusing"; exit 2; }
	while IFS= read -r d; do
		[ -n "$d" ] || continue
		case "$r/" in "$d"/*) echo "retail: FAIL: '$1' lies inside '$d' (protected); refusing"; exit 2 ;; esac
		case "$d/" in "$r"/*) echo "retail: FAIL: '$1' contains '$d' (protected); refusing"; exit 2 ;; esac
	done <<EOF_PROTECTED
$protected
EOF_PROTECTED
}

# A new directory below ROOT (created exclusively, mktemp -d) for a script's
# own output files, so that nothing a caller left in ROOT (a link named like
# an output file) is written through.
retail_output_dir() {
	mkdir -p "$1" || exit 2
	o=$(mktemp -d "$1/run.XXXXXX") || { echo "retail: FAIL: cannot create an output directory in '$1'"; exit 2; }
	printf '%s\n' "$o"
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
