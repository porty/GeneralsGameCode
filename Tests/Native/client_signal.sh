#!/bin/sh
# The native client's fatal-signal report (batch 39), through its launcher:
#
#   client_signal.sh zh|generals BUILD_DIR ROOT SIGNAL
#
# The hidden client (SDL's offscreen driver) raises SIGNAL (a number) at
# frame 200 (the launcher's --raise: RTS_NATIVE_CLIENT_RAISE, the main
# menu's startup); passes when
# the client wrote "client: fatal signal N (SIGNAME)" and a backtrace naming
# the client's own functions to stderr, the launcher reported "the client
# died of signal N" and returned 128 + N, the install unchanged. Before
# batch 39 the client ended without a word (the user's report: exit 139,
# nothing on stdout or stderr). 77 without the install.
set -u
game=$1 build=$2 root=$3 sig=$4
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$root" || exit 2
run=$(mktemp -d "$root/run-XXXXXX") || exit 2
set -- --hidden --frames 1000 --raise "200:$sig" --scratch "$run"
[ "$game" = generals ] && set -- --generals "$@"
log=$run/client.log
timeout 300 sh "$here/tools/native_client.sh" "$@" "$build" > "$log" 2>&1
status=$?
cat "$log"
[ $status -eq 77 ] && { echo "client_signal.sh: skipped (77)"; exit 77; }
name=SIG$(kill -l "$sig")
fail=0
check() {
	if [ "$1" = ok ]; then echo "client_signal.sh: ok   $2"; else echo "client_signal.sh: FAIL $2"; fail=1; fi
}
grep -q "^client: 200 frames: raising signal $sig " "$log" && r=ok || r=no; check $r "the client raised signal $sig at frame 200"
grep -q "^client: fatal signal $sig ($name)" "$log" && r=ok || r=no; check $r "the client reported the signal: client: fatal signal $sig ($name)"
grep -q "^client: backtrace ([0-9]* frames" "$log" && r=ok || r=no; check $r "a backtrace followed"
# The engine's entry by name (the client exports its symbols).
grep -q "(_Z8GameMainv+0x" "$log" && grep -q "(_ZN10GameEngine7executeEv+0x" "$log" && r=ok || r=no
check $r "the backtrace names the engine's GameMain and GameEngine::execute"
grep -q "native_client.sh: the client died of signal $sig ($name)" "$log" && r=ok || r=no
check $r "the launcher said the client died of signal $sig ($name)"
[ $status -eq $((128 + sig)) ] && r=ok || r=no; check $r "the launcher returned 128 + $sig (status $status)"
grep -q 'the install is unchanged' "$log" && r=ok || r=no; check $r "the install is unchanged"
[ $fail -eq 0 ] && echo "client_signal.sh: PASS" && exit 0
exit 1
