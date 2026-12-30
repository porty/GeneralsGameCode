#!/bin/sh
# The native client's fatal-signal report (batch 39; batch 39b), through its
# launcher:
#
#   client_signal.sh zh|generals BUILD_DIR ROOT WHAT
#
# The hidden client (SDL's offscreen driver) does WHAT at frame 200 (the
# launcher's --raise: RTS_NATIVE_CLIENT_RAISE, the main menu's startup):
# a number raises that signal; segv writes through a null pointer, fpe
# divides an integer by zero, ill executes an illegal instruction, trap
# __builtin_trap (real faults the kernel raises, not raise(); but fpe on
# aarch64, whose division by zero does not fault: the client raises SIGFPE
# after it, RTS_TEST_PROCESSOR naming the client's processor, batch 45);
# stack-thread overflows the stack
# of a thread of the shim's CreateThread (its own alternate signal stack);
# exit=S exits with status S. Passes when, for a signal, the client wrote
# "client: fatal signal N (SIGNAME), si_code ..." (the code the fault gives),
# its raw return addresses and a backtrace (naming the engine's GameMain and
# GameEngine::execute for the main thread's), the launcher said the client
# was killed by signal N (its report's marker) and returned 128 + N; for
# exit=S, no report, the launcher's status line not naming a signal as the
# cause, status S; the install unchanged either way. Before batch 39 the
# client ended without a word (the user's report: exit 139, nothing on
# stdout or stderr); before 39b the launcher called any status 129-159 a
# signal, the address of a general protection fault 0x0, and a worker
# thread's stack overflow ended without a report. 77 without the install.
set -u
game=$1 build=$2 root=$3 what=$4
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$root" || exit 2
run=$(mktemp -d "$root/run-XXXXXX") || exit 2
set -- --hidden --frames 1000 --raise "200:$what" --scratch "$run"
[ "$game" = generals ] && set -- --generals "$@"
log=$run/client.log
# 300 s, times RTS_W3D_TEST_TIME_SCALE (an emulated tree: RTS_NATIVE_TEST_TIMEOUT_SCALE).
scale=${RTS_W3D_TEST_TIME_SCALE:-1}
case $scale in ''|*[!0-9]*|0) scale=1 ;; esac
timeout $((300 * scale)) sh "$here/tools/native_client.sh" "$@" "$build" > "$log" 2>&1
status=$?
cat "$log"
[ $status -eq 77 ] && { echo "client_signal.sh: skipped (77)"; exit 77; }
fail=0
check() {
	if [ "$1" = ok ]; then echo "client_signal.sh: ok   $2"; else echo "client_signal.sh: FAIL $2"; fail=1; fi
}
has() { grep -q -e "$1" "$log" && echo ok || echo no; }
code= main=1
case $what in
	segv) sig=11 code='si_code 1 (SEGV_MAPERR) at address 0x0,' ;;
	fpe) sig=8 code='si_code 1 (FPE_INTDIV) at address 0x'
		[ "${RTS_TEST_PROCESSOR:-}" = aarch64 ] && code='si_code -6 (SI_TKILL), raised by the process itself' ;;
	trap)
		if [ "${RTS_TEST_PROCESSOR:-}" = aarch64 ]; then sig=5 code='si_code 1 (TRAP_BRKPT) at address 0x'
		else sig=4 code='si_code [0-9]* (ILL_ILLOP[NC]) at address 0x'; fi ;;
	ill) sig=4 code='si_code [0-9]* (ILL_ILLOP[NC]) at address 0x' ;;
	stack-thread) sig=11 code='si_code [12] (SEGV_\(MAPERR\|ACCERR\)) at address 0x' main=0 ;;
	exit=*) sig= ;;
	*) sig=$what code='si_code -6 (SI_TKILL), raised by the process itself' ;;
esac
# macOS (batch 53): Darwin's codes (Tests/Native/fatal_signal.cpp): the page at
# 0 is mapped without access; UDF is an ill-formed trap; raise is code 0, the
# sender named for SIGABRT only; a BRK is code 0 too; a thread's guard page
# is a SIGBUS.
if [ "$(uname)" = Darwin ]; then
	nosender='si_code 0, raised or a trap (macOS names no sender)'
	case $what in
	segv) code='si_code 2 (SEGV_ACCERR) at address 0x0,' ;;
	fpe) code=$nosender ;;
	trap) sig=5 code=$nosender ;;
	ill) code='si_code 2 (ILL_ILLTRP) at address 0x' ;;
	stack-thread) sig=10 code='si_code [12] (BUS_ADR\(ALN\|ERR\)) at address 0x' ;;
	exit=*) ;;
	6) code='si_code 0, raised by the process itself' ;;
	11) code='si_code 2 (SEGV_ACCERR) at address 0x0,' ;;	# (a fault's code for a raised one)
	*) code=$nosender ;;
	esac
fi
check "$(has "^client: 200 frames: raising ")" "the client did $what at frame 200"
if [ -n "$sig" ]; then
	name=SIG$(kill -l "$sig")
	check "$(has "^client: fatal signal $sig ($name), $code")" "the client reported the signal: client: fatal signal $sig ($name), $code"
	check "$(has "^client: return addresses ([0-9]*; the executable at 0x[0-9a-f]*")" "the raw return addresses followed"
	check "$(has "^client: backtrace ([0-9]* frames")" "a backtrace followed"
	if [ $main -eq 1 ]; then
		# The engine's entry by name (the client exports its C++ symbols).
		grep -q "(_Z8GameMainv+0x" "$log" && grep -q "(_ZN10GameEngine7executeEv+0x" "$log" && r=ok || r=no
		check $r "the backtrace names the engine's GameMain and GameEngine::execute"
	fi
	check "$(has "native_client.sh: the client was killed by signal $sig ($name; its fatal-signal report says so); exit status $((128 + sig))")" \
		"the launcher said the client was killed by signal $sig ($name), from the report's marker"
	[ $status -eq $((128 + sig)) ] && r=ok || r=no; check $r "the launcher returned 128 + $sig (status $status)"
else
	want=${what#exit=}
	grep -q "fatal signal" "$log" && r=no || r=ok; check $r "no fatal-signal report"
	grep -q "killed by signal\|died of signal" "$log" && r=no || r=ok; check $r "the launcher does not call the status a signal's"
	check "$(has "native_client.sh: the client ended with exit status $want")" "the launcher reported exit status $want"
	[ $status -eq "$want" ] && r=ok || r=no; check $r "the launcher returned $want (status $status)"
fi
check "$(has 'the install is unchanged')" "the install is unchanged"
[ $fail -eq 0 ] && echo "client_signal.sh: PASS" && exit 0
exit 1
