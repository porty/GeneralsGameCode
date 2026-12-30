#!/bin/sh
# tools/macos_sandbox.sh's own check of the sandbox (batch 53b), on any system:
# a copy of the script that calls a stand-in for sandbox-exec, which holds
# (refuses the probe's write unless it is below WRITABLE, as the real one),
# leaks (runs it) or leaks and says it failed (batch 53c). Whatever lies beside
# WRITABLE or in TMPDIR stays, nothing is left behind, a leak is refused (exit
# 2), and COMMAND runs with its own arguments and exit status when it holds.
#   macos_sandbox_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1" || exit 2
t=$(mktemp -d "$1/macos_sandbox_test.XXXXXX") || exit 2
t=$(cd "$t" && pwd -P) || exit 2
fail=0
mkdir -p "$t/bin" "$t/beside/writable/tmp" "$t/tmp"
printf '#!/bin/sh\necho Darwin\n' > "$t/bin/uname"
# (sandbox-exec -D WRITABLE=... -p PROFILE COMMAND...; the probe is the command that writes "$1".)
printf '%s\n' '#!/bin/sh' \
	'writable=${2#WRITABLE=}' \
	'shift 4' \
	'if [ "$1" = /bin/sh ] && [ "$2" = -c ]; then' \
	'	case $(cat "$STUB/state") in' \
	'	holds) case $5 in "$writable"/*) ;; *) exit 1 ;; esac ;;' \
	'	quietly) "$@"; exit 1 ;;' \
	'	esac' \
	'fi' \
	'exec "$@"' > "$t/bin/sandbox-exec"
chmod +x "$t/bin/uname" "$t/bin/sandbox-exec"
sed "s#/usr/bin/sandbox-exec#$t/bin/sandbox-exec#g" "$here/tools/macos_sandbox.sh" > "$t/macos_sandbox.sh"
grep -q "$t/bin/sandbox-exec" "$t/macos_sandbox.sh" || { echo "macos_sandbox_test: FAIL: no sandbox-exec in the script"; exit 1; }
# Files of somebody else's: every name the old probe could have (.rts-sandbox-probe.PID) for the next processes, and its directory's.
echo keep > "$t/beside/rts-sandbox-probe"
i=0
while [ $i -lt 400 ]; do echo keep > "$t/beside/.rts-sandbox-probe.$(($$ + i))"; i=$((i + 1)); done
listing() { (cd "$t" && find beside tmp | sort; cat "$t"/beside/rts-sandbox-probe "$t"/beside/.rts* | sort | uniq -c); }
before=$(listing)
STUB=$t/bin PATH=$t/bin:$PATH
export STUB PATH
for state in holds leaks quietly; do
	echo $state > "$t/bin/state"
	for tmp in "$t/tmp" "$t/beside/writable/tmp"; do
		out=$(TMPDIR=$tmp sh "$t/macos_sandbox.sh" "$t/beside/writable" expr "a b" : "a b" 2>&1)
		rc=$?
		case $state in
		holds) [ $rc -eq 0 ] && [ "$out" = 3 ] ;;
		*) [ $rc -eq 2 ] && case $out in *"does not hold"*) true ;; *) false ;; esac ;;
		esac || { echo "macos_sandbox_test: FAIL: the sandbox: $state, TMPDIR $tmp: exit $rc: $out"; fail=1; }
	done
done
[ "$before" = "$(listing)" ] || { echo "macos_sandbox_test: FAIL: files beside the sandbox changed:"; listing | head -n 20; fail=1; }
[ $fail -eq 0 ] && { rm -rf "$t"; echo "macos_sandbox_test: ok"; }
exit $fail
