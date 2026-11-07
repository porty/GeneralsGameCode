# Sourced by the retail test scripts (retail.sh, retail_coverage.sh,
# retail_windows_replays.sh) before they create or write anything:
#
#   retail_find_data zh|generals   sets $data to the install, or exits 77 (skip)
#   retail_check_root DIR          exits 2 unless DIR and $data are disjoint
#                                  (canonical paths; DIR need not exist yet)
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
# ancestor resolved (cd -P), the rest appended.
retail_canonical() {
	p=$1
	case $p in /*) ;; *) p="$(pwd -P)/$p" ;; esac
	rest=
	while [ ! -d "$p" ]; do
		rest="/$(basename "$p")$rest"
		p=$(dirname "$p")
	done
	printf '%s%s\n' "$(cd -P "$p" && pwd -P)" "$rest" | sed 's#//*#/#g; s#/$##'
}

retail_check_root() {
	r=$(retail_canonical "$1")
	d=$(retail_canonical "$data")
	case "$r/" in "$d"/*) echo "retail: FAIL: '$1' lies inside the install '$data'; refusing"; exit 2 ;; esac
	case "$d/" in "$r"/*) echo "retail: FAIL: '$1' contains the install '$data'; refusing"; exit 2 ;; esac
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
