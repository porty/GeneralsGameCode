#!/bin/sh
# retail_render.sh's output handling (Tests/Native/retail_render.sh): links
# planted at the names of its outputs in OUT before a run must not be written
# through, with RTS_HEADLESS_ISOLATION=off (the path guards alone) and under
# bwrap (whose read-only mounts do not cover a hard link inside a writable
# directory to a file elsewhere on the same file system); and the run
# directory and OUT may contain spaces (bwrap's bind list is quoted). Each
# case plants a symbolic link and a hard link to files outside OUT at the
# model's .ppm and .stream.txt names; the run must pass, the targets keep
# their contents, and the outputs are new files in a new directory below OUT.
# Skipped (77) without the install; the bwrap cases are skipped (said, not
# failed) without bwrap.
#
#   retail_render_links_test.sh zh|generals EXE GOLDEN SCRATCH
set -u
game=$1 exe=$2 golden=$3
case $game in
zh) key=retail_zh_PMFireHydrt ;;
generals) key=retail_generals_PMFireHydrt2 ;;
*) echo "retail_render_links_test: unknown game $game"; exit 2 ;;
esac
mkdir -p "$4" || exit 2
scratch=$(mktemp -d "$4/retail_render_links.XXXXXX") || exit 2
scratch=$(cd "$scratch" && pwd -P) || exit 2
here=$(cd "$(dirname "$0")" && pwd -P) || exit 2
fail=0 ran=0
kept="must not change"
printf '%s\n' "$kept" > "$scratch/kept"
plain() {	# a regular file, not a link, with one name
	[ -f "$1" ] && [ ! -L "$1" ] && [ "$(stat -c %h "$1" 2> /dev/null || stat -f %l "$1")" = 1 ]
}
run_case() {	# run_case ISOLATION PPM_KIND
	root="$scratch/root with space-$1-$2" out="$scratch/out with space-$1-$2" outside="$scratch/outside-$1-$2"
	log="$scratch/log-$1-$2.txt"
	mkdir -p "$root" "$out" "$outside"
	printf '%s\n' "$kept" > "$outside/symlinked"
	printf '%s\n' "$kept" > "$outside/hardlinked"
	if [ "$2" = symlink ]; then
		ln -s "$outside/symlinked" "$out/$key.ppm"
		ln "$outside/hardlinked" "$out/$key.stream.txt"
	else
		ln "$outside/hardlinked" "$out/$key.ppm"
		ln -s "$outside/symlinked" "$out/$key.stream.txt"
	fi
	RTS_HEADLESS_ISOLATION=$1 sh "$here/retail_render.sh" "$game" "$exe" "$root" "$golden" "$out" > "$log" 2>&1
	rc=$?
	if [ $rc -eq 77 ]; then
		echo "retail_render_links_test: the install or isolation is missing; skipped"
		tail -3 "$log"
		rm -rf "$scratch"
		exit 77
	fi
	bad=
	cmp -s "$scratch/kept" "$outside/symlinked" || bad="$bad the symbolic link's target was written;"
	cmp -s "$scratch/kept" "$outside/hardlinked" || bad="$bad the hard link's target was written;"
	[ $rc -eq 0 ] || bad="$bad the run failed (exit $rc);"
	n=0
	for d in "$out"/run.*; do
		[ -d "$d" ] && [ ! -L "$d" ] || continue
		plain "$d/$key.ppm" && [ -s "$d/$key.ppm" ] && plain "$d/$key.stream.txt" && n=$((n + 1))
	done
	[ $n -eq 1 ] || bad="$bad not exactly one new output directory with both outputs ($n);"
	if [ "$1" = require ] && ! grep -q '^retail_render: isolation: bwrap' "$log"; then
		bad="$bad the run was not isolated;"
	fi
	if [ -n "$bad" ]; then
		echo "retail_render_links_test: FAIL: isolation $1, $2 at $key.ppm:$bad"
		tail -5 "$log"
		fail=1
	else
		echo "retail_render_links_test: isolation $1, $2 at $key.ppm: nothing written through: ok"
	fi
	ran=$((ran + 1))
}
for kind in symlink hardlink; do
	run_case off "$kind"
done
if command -v bwrap > /dev/null 2>&1 && bwrap --ro-bind / / --dev /dev --proc /proc --unshare-net -- /bin/true > /dev/null 2>&1; then
	for kind in symlink hardlink; do
		run_case require "$kind"
	done
else
	echo "retail_render_links_test: no working bwrap; the isolated cases skipped"
fi
[ $fail -eq 0 ] || exit 1
rm -rf "$scratch"
echo "retail_render_links_test: ok ($ran case(s))"
exit 0
