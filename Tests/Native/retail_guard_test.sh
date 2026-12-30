#!/bin/sh
# The retail scripts' guards (retail_guard.sh) on a fake install: a ROOT that
# resolves into a protected path through missing components and "..", or
# into Steam's tree, is refused before anything is written; a ROOT holding
# links named like the scripts' output files does not get them written
# through. The engine is a stand-in that fails at once.
#   retail_guard_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd)
fail=0
# A new directory of its own below SCRATCH (nothing the caller had there is
# touched), removed at the end.
mkdir -p "$1" || exit 2
scratch=$(mktemp -d "$1/retail_guard_test.XXXXXX") || exit 2
scratch=$(cd "$scratch" && pwd -P) || { echo "retail_guard_test: FAIL: cannot resolve '$scratch'"; exit 2; }
mkdir -p "$scratch/home/.local/share/Steam/steamapps/common" "$scratch/base/out"
install="$scratch/install"
mkdir -p "$install/Data"
echo keep > "$install/sentinel.txt"
export HOME="$scratch/home"
export RTS_RETAIL_ZH_DIR="$install"
export RTS_RETAIL_GENERALS_DIR="$install"
# The guards are tested here, not the isolation (native_headless_isolation).
export RTS_HEADLESS_ISOLATION=off
fake="$scratch/fake-engine.sh"
printf '#!/bin/sh\nexit 1\n' > "$fake"
chmod +x "$fake"
snapshot() { (cd "$install" && find . -exec ls -ld {} + | sort); }
before=$(snapshot)

# A Steam library elsewhere and a link to it (reached behind a missing
# component and "..").
mkdir -p "$scratch/lib/steamapps"
ln -s "$scratch/lib/steamapps" "$scratch/steamlink"
# A dangling link, and a link to the install (same directory by identity).
ln -s "$scratch/nowhere" "$scratch/dangle"
ln -s "$install" "$scratch/installalias"
# Refused ROOTs: none may create or write anything.
for root in "$install" "$install/Data/new" "$scratch/base/out/missing/../../../install" \
	"$scratch/base/out/missing/../../../install/sub" "$scratch/base/out/a/b/../../../../install" \
	"$scratch/home/.local/share/Steam/x" "$scratch/home" "$scratch" / "$scratch/lib/steamapps/out" \
	"$scratch/missing/../steamlink/out" "$scratch/steamlink/out" // "$scratch/dangle/out" "$scratch/installalias/out"; do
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
if [ -e "$scratch/base/out/missing" ] || [ -e "$scratch/base/out/a" ] || [ -e "$scratch/home/.local/share/Steam/x" ] \
	|| [ -e "$scratch/lib/steamapps/out" ] || [ -e "$scratch/missing" ] || [ -e "$scratch/nowhere" ] || [ -e "$install/out" ]; then
	echo "retail_guard_test: FAIL: a refused ROOT was created"
	fail=1
fi

# A redirected HOME keeps the installs protected (the overrides here; the
# account's real Steam tree is protected from the password database, which a
# test cannot redirect without touching that tree).
HOME="$scratch/elsewhere" sh "$here/retail.sh" zh "$fake" "$install/x" init > "$scratch/out.txt" 2>&1
rc=$?
if [ $rc -ne 2 ] || ! grep -q "refusing" "$scratch/out.txt" || [ -e "$install/x" ]; then
	echo "retail_guard_test: FAIL: a ROOT in the install was accepted with HOME redirected (exit $rc)"
	fail=1
fi
# The account home is found without $HOME.
acct=$(sh -c '. "$1/retail_guard.sh"; HOME=/nonexistent; retail_account_home' sh "$here")
if [ -z "$acct" ] || [ "$acct" = /nonexistent ]; then
	echo "retail_guard_test: FAIL: the account home is taken from \$HOME ('$acct')"
	fail=1
fi

# A bind of a subdirectory of the install (made with bwrap where available):
# ROOT inside it is refused, nothing created in the install.
if command -v bwrap > /dev/null 2>&1 && bwrap --bind / / --dev /dev --proc /proc -- /bin/true > /dev/null 2>&1; then
	mkdir -p "$scratch/subalias"
	bwrap --bind / / --dev /dev --proc /proc --bind "$install/Data" "$scratch/subalias" -- \
		sh "$here/retail.sh" zh "$fake" "$scratch/subalias/out" init > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q "refusing" "$scratch/out.txt" || [ -e "$install/Data/out" ]; then
		echo "retail_guard_test: FAIL: a ROOT in a bind-mounted subdirectory of the install was accepted (exit $rc)"
		cat "$scratch/out.txt"
		fail=1
	fi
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

# No here-document in the scripts the suite runs (batch 53b): Apple's /bin/sh
# makes a temporary file for one, which macos_sandbox.sh does not let it, and a
# loop fed by it then runs zero times: pins "ok" and guards passed with nothing
# compared. (tools/vc6_replays.sh is for Linux with Docker.)
documents=$(grep -nE "<<-?[ ]*['\"\\\\]?[A-Za-z_]" "$here"/*.sh "$here"/tools/*.sh | grep -vE '/vc6_replays\.sh:|/retail_guard_test\.sh:|:[0-9]+:[[:space:]]*#')
if [ -n "$documents" ]; then
	echo "retail_guard_test: FAIL: here-documents, which fail in the macOS sandbox:"
	printf '%s\n' "$documents"
	fail=1
fi

# Nor a mktemp without a template: Apple's then takes the account's temporary
# directory whatever TMPDIR says, which the sandbox does not let it write.
bare=$(grep -nE '\$\(mktemp( -d)?\)' "$here"/*.sh "$here"/tools/*.sh | grep -vE '/retail_guard_test\.sh:|:[0-9]+:[[:space:]]*#')
if [ -n "$bare" ]; then
	echo "retail_guard_test: FAIL: mktemp without a template, which fails in the macOS sandbox:"
	printf '%s\n' "$bare"
	fail=1
fi

if [ "$(cat "$install/sentinel.txt")" != keep ] || [ "$before" != "$(snapshot)" ]; then
	echo "retail_guard_test: FAIL: the install changed"
	fail=1
fi
[ $fail -eq 0 ] && echo "retail_guard_test: ok"
[ $fail -eq 0 ] && rm -rf "$scratch"
exit $fail
