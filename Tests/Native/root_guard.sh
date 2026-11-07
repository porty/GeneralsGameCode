#!/bin/sh
# The driver must refuse a --root that overlaps --data, before it creates or
# deletes anything, and must never delete a caller's --root.
#   root_guard.sh EXE SCRATCH
set -u
exe=$1 scratch=$2
fail=0
rm -rf "$scratch"
data="$scratch/install"
mkdir -p "$data/Data"
echo keep > "$data/sentinel.txt"
echo keep > "$data/Data/sentinel.txt"
for root in "$data" "$data/Data" "$data/sub/dir" "$scratch"; do
	"$exe" --data "$data" --root "$root" --frames 1 > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q "overlap; refusing" "$scratch/out.txt"; then
		echo "root_guard: FAIL: --root '$root' over --data '$data' was not refused (exit $rc)"
		cat "$scratch/out.txt"
		fail=1
	fi
	if [ ! -f "$data/sentinel.txt" ] || [ ! -f "$data/Data/sentinel.txt" ] || [ -e "$data/sub" ]; then
		echo "root_guard: FAIL: the install changed with --root '$root'"
		fail=1
	fi
done
# Options that would move the engine's working directory (into the install,
# say) are refused before anything is created.
for opt in -setCwd -SETCWD -useCwd; do
	"$exe" --data "$data" --root "$scratch/cwd" --frames 1 $opt "$data" -logAssets > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q "is not accepted" "$scratch/out.txt" || [ -e "$scratch/cwd" ]; then
		echo "root_guard: FAIL: '$opt' was not refused before the run (exit $rc)"
		cat "$scratch/out.txt"
		fail=1
	fi
done
# --run is the driver's second step only: started directly (as Fable's
# "--run -headless -setCwd DIR -logAssets", which wrote PreloadedAssets.txt
# into DIR), with a forged run directory but another -setCwd, or with an
# environment path outside the run directory, it refuses before anything runs.
forged="$scratch/forged"
mkdir -p "$forged/run"
check_run_refused() {
	what=$1
	shift
	"$@" > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q "run refused" "$scratch/out.txt" || [ -e "$data/PreloadedAssets.txt" ]; then
		echo "root_guard: FAIL: --run $what was not refused (exit $rc)"
		cat "$scratch/out.txt"
		fail=1
	fi
}
check_run_refused "without the driver" env -u RTS_HEADLESS_RUN_DIR -u RTS_HEADLESS_CWD \
	"$exe" --run -headless -setCwd "$data" -logAssets
run_env() {
	env RTS_HEADLESS_RUN_DIR="$forged/run" RTS_HEADLESS_CWD="$forged/run" HOME="$forged/run" XDG_DATA_HOME="$forged/run" \
		XDG_RUNTIME_DIR="$forged/run" XDG_CONFIG_HOME="$forged/run" XDG_CACHE_HOME="$forged/run" \
		XDG_STATE_HOME="$forged/run" TMPDIR="$forged/run" TMP="$forged/run" TEMP="$forged/run" TEMPDIR="$forged/run" "$@"
}
check_run_refused "with a second -setCwd" run_env "$exe" --run -headless -setCwd "$forged/run" -setCwd "$data" -logAssets
check_run_refused "with -useCwd" run_env "$exe" --run -headless -setCwd "$forged/run" -useCwd -logAssets
check_run_refused "with TMPDIR outside the run directory" run_env env TMPDIR=/tmp "$exe" --run -headless -setCwd "$forged/run" -logAssets
check_run_refused "with XDG_RUNTIME_DIR outside the run directory" run_env env XDG_RUNTIME_DIR="$data" "$exe" --run -headless -setCwd "$forged/run"
check_run_refused "with a working directory outside the run directory" run_env env RTS_HEADLESS_CWD="$data" \
	"$exe" --run -headless -setCwd "$data" -logAssets

# Steam's tree and the installs in it are protected whichever --data is given:
# a --root inside a (fake) Steam tree, or containing it, is refused.
fakehome="$scratch/fakehome"
mkdir -p "$fakehome/.local/share/Steam/steamapps/common/Command and Conquer Generals"
for root in "$fakehome/.local/share/Steam/out" "$fakehome/.local/share/Steam/steamapps/common/Command and Conquer Generals/x" "$fakehome"; do
	HOME="$fakehome" "$exe" --data "$data" --root "$root" --frames 1 > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q "protected" "$scratch/out.txt" || [ -e "$fakehome/.local/share/Steam/out" ]; then
		echo "root_guard: FAIL: --root '$root' in or around Steam's tree was not refused (exit $rc)"
		cat "$scratch/out.txt"
		fail=1
	fi
done

# The engine's instance lock (when a build takes one) and temporary files stay
# in its run directory: the caller's XDG_RUNTIME_DIR and TMPDIR get nothing,
# and any lock file in the run is in its runtime/ directory.
lockroot="$scratch/lock"
outer="$scratch/outer"
mkdir -p "$outer"
XDG_RUNTIME_DIR="$outer" TMPDIR="$outer" "$exe" --root "$lockroot" --frames 1 > "$scratch/out.txt" 2>&1
if [ -n "$(ls -A "$outer")" ]; then
	echo "root_guard: FAIL: the run wrote into the caller's XDG_RUNTIME_DIR/TMPDIR: $(ls -A "$outer")"
	fail=1
fi
if find "$lockroot" -name '*.lock' ! -path '*/runtime/*' | grep -q .; then
	echo "root_guard: FAIL: a lock file outside the run's runtime directory"
	fail=1
fi

if [ -e "$data/PreloadedAssets.txt" ]; then
	echo "root_guard: FAIL: something was written into the install"
	fail=1
fi
# A caller's --root that already holds files keeps them (synthetic run).
keep="$scratch/keep"
mkdir -p "$keep"
echo keep > "$keep/mine.txt"
"$exe" --root "$keep" --frames 1 > "$scratch/out.txt" 2>&1
if [ ! -f "$keep/mine.txt" ]; then
	echo "root_guard: FAIL: the driver deleted a file in its --root"
	fail=1
fi
[ $fail -eq 0 ] && echo "root_guard: ok"
exit $fail
