#!/bin/sh
# The CRC word dump (Common/CRCWordDump.h) through the driver, on the
# synthetic map (--map --frames 120: the logic CRC of frame 100 is dumped in
# every build; frame 0's only in non-debug builds): links planted at
# the dump's names inside --root before the run must not be written through,
# with RTS_HEADLESS_ISOLATION=off (the path guards alone) and under bwrap
# (whose read-only mounts do not cover a hard link inside --root to a file
# elsewhere on the same file system). Each case plants a symbolic link and a
# hard link to files outside --root, and a dangling link whose target must
# not be created; the run must pass, the targets keep their contents, and the
# dump's files are new plain files (docs/headless-milestone.md, batch 27).
# The bwrap cases are skipped (said, not failed) without bwrap.
#   crc_dump_links_test.sh EXE SCRATCH
set -u
exe=$1
mkdir -p "$2" || exit 2
scratch=$(mktemp -d "$2/crc_dump_links_test.XXXXXX") || exit 2
scratch=$(cd "$scratch" && pwd -P) || exit 2
fail=0 ran=0
kept="must not change"
printf '%s\n' "$kept" > "$scratch/kept"
links() {	# links ROOT OUTSIDE WORDS_KIND: plants the links, WORDS_KIND names the one at .f100.words
	rm -rf "$1" "$2"
	mkdir -p "$1/words" "$2"
	printf '%s\n' "$kept" > "$2/symlinked"
	printf '%s\n' "$kept" > "$2/hardlinked"
	if [ "$3" = symlink ]; then
		ln -s "$2/symlinked" "$1/words/crc.f100.words"
		ln "$2/hardlinked" "$1/words/crc.f100.ctx"
	else
		ln "$2/hardlinked" "$1/words/crc.f100.words"
		ln -s "$2/symlinked" "$1/words/crc.f100.ctx"
	fi
	ln -s "$2/created-through-a-link" "$1/words/crc.f100.2.words"
}
plain() {	# a regular file, not a link, with one name
	[ -f "$1" ] && [ ! -L "$1" ] && [ "$(stat -c %h "$1" 2> /dev/null || stat -f %l "$1")" = 1 ]
}
run_case() {	# run_case ISOLATION WORDS_KIND
	root="$scratch/root-$1-$2" outside="$scratch/outside-$1-$2" log="$scratch/out-$1-$2.txt"
	links "$root" "$outside" "$2"
	RTS_HEADLESS_ISOLATION=$1 RTS_CRC_DUMP_FRAME=100 RTS_CRC_DUMP_PREFIX="$root/words/crc" \
		"$exe" --map --root "$root" --frames 120 > "$log" 2>&1
	rc=$?
	bad=
	cmp -s "$scratch/kept" "$outside/symlinked" || bad="$bad the symbolic link's target was written;"
	cmp -s "$scratch/kept" "$outside/hardlinked" || bad="$bad the hard link's target was written;"
	[ "$(stat -c %h "$outside/hardlinked" 2> /dev/null || stat -f %l "$outside/hardlinked")" = 1 ] || bad="$bad the hard link is still there;"
	[ -e "$outside/created-through-a-link" ] && bad="$bad the dangling link's target was created;"
	[ $rc -eq 0 ] || bad="$bad the run failed (exit $rc);"
	{ plain "$root/words/crc.f100.words" && [ -s "$root/words/crc.f100.words" ]; } || bad="$bad no new crc.f100.words;"
	{ plain "$root/words/crc.f100.ctx" && grep -q ' end crc [0-9A-F]*$' "$root/words/crc.f100.ctx"; } || bad="$bad no new crc.f100.ctx;"
	[ -L "$root/words/crc.f100.2.words" ] && bad="$bad the stale crc.f100.2.words link was left;"
	if [ "$1" = require ] && ! grep -q '^engine: isolation: bwrap' "$log"; then
		bad="$bad the run was not isolated;"
	fi
	if [ -n "$bad" ]; then
		echo "crc_dump_links_test: FAIL: isolation $1, $2 at crc.f100.words:$bad"
		tail -5 "$log"
		fail=1
	else
		echo "crc_dump_links_test: isolation $1, $2 at crc.f100.words: nothing written through: ok"
	fi
	ran=$((ran + 1))
}
for kind in symlink hardlink; do
	run_case off "$kind"
done
if command -v bwrap > /dev/null 2>&1 || [ -x /usr/bin/bwrap ]; then
	for kind in symlink hardlink; do
		run_case require "$kind"
	done
else
	echo "crc_dump_links_test: no bwrap; the isolated cases skipped"
fi
[ $fail -eq 0 ] || exit 1
rm -rf "$scratch"
echo "crc_dump_links_test: ok ($ran case(s))"
exit 0
