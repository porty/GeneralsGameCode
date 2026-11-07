#!/bin/sh
# The retail scripts' guards (retail_guard.sh) on a fake install: a ROOT that
# resolves into a protected path through missing components and "..", or
# into Steam's tree, is refused before anything is written; a ROOT holding
# links named like the scripts' output files does not get them written
# through. The engine is a stand-in that fails at once.
#   retail_guard_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd)
scratch=$1
fail=0
rm -rf "$scratch"
mkdir -p "$scratch/home/.local/share/Steam/steamapps/common" "$scratch/base/out"
install="$scratch/install"
mkdir -p "$install/Data"
echo keep > "$install/sentinel.txt"
export HOME="$scratch/home"
export RTS_RETAIL_ZH_DIR="$install"
export RTS_RETAIL_GENERALS_DIR="$install"
fake="$scratch/fake-engine.sh"
printf '#!/bin/sh\nexit 1\n' > "$fake"
chmod +x "$fake"
snapshot() { (cd "$install" && find . -exec ls -ld {} + | sort); }
before=$(snapshot)

# Refused ROOTs: none may create or write anything.
for root in "$install" "$install/Data/new" "$scratch/base/out/missing/../../../install" \
	"$scratch/base/out/missing/../../../install/sub" "$scratch/base/out/a/b/../../../../install" \
	"$scratch/home/.local/share/Steam/x" "$scratch/home" "$scratch"; do
	for script in retail.sh retail_coverage.sh; do
		case $script in
		retail.sh) sh "$here/retail.sh" zh "$fake" "$root" init > "$scratch/out.txt" 2>&1 ;;
		*) sh "$here/retail_coverage.sh" zh "$fake" "$root" 10 > "$scratch/out.txt" 2>&1 ;;
		esac
		rc=$?
		if [ $rc -ne 2 ] || ! grep -q "refusing" "$scratch/out.txt"; then
			echo "retail_guard_test: FAIL: $script did not refuse '$root' (exit $rc)"
			cat "$scratch/out.txt"
			fail=1
		fi
	done
done
if [ -e "$scratch/base/out/missing" ] || [ -e "$scratch/base/out/a" ] || [ -e "$scratch/home/.local/share/Steam/x" ]; then
	echo "retail_guard_test: FAIL: a refused ROOT was created"
	fail=1
fi

# A caller's ROOT with links named like the output files, pointing into the install.
root="$scratch/root"
mkdir -p "$root"
for name in cases.txt Tournament_Desert.log Tournament_Desert.crc listing-before.txt; do
	ln -s "$install/sentinel.txt" "$root/$name"
done
sh "$here/retail_coverage.sh" zh "$fake" "$root" 10 > "$scratch/out.txt" 2>&1
if ! grep -q "output in $root/run\." "$scratch/out.txt"; then
	echo "retail_guard_test: FAIL: retail_coverage.sh did not use a new output directory"
	cat "$scratch/out.txt"
	fail=1
fi
replays="$scratch/replays"
mkdir -p "$replays/Replays" "$replays/Maps"
: > "$replays/Replays/a.rep"
ln -s "$install/sentinel.txt" "$root/a.log"
sh "$here/retail_windows_replays.sh" zh "$fake" "$root" "$replays" > "$scratch/out.txt" 2>&1
if ! grep -q "output in $root/run\." "$scratch/out.txt"; then
	echo "retail_guard_test: FAIL: retail_windows_replays.sh did not use a new output directory"
	cat "$scratch/out.txt"
	fail=1
fi

if [ "$(cat "$install/sentinel.txt")" != keep ] || [ "$before" != "$(snapshot)" ]; then
	echo "retail_guard_test: FAIL: the install changed"
	fail=1
fi
[ $fail -eq 0 ] && echo "retail_guard_test: ok"
exit $fail
