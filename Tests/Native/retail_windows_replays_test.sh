#!/bin/sh
# retail_windows_replays.sh's first-mismatch baseline with a fake engine and a
# fake install (RTS_RETAIL_ZH_DIR): a replay whose first CRC mismatch comes
# earlier than its baseline fails, as does one without a baseline line; at or
# after the baseline, or no mismatch, passes. The pinned native CRCs of
# frames 100 and 200 (RTS_WINDOWS_REPLAY_CRC_PINS): a replay whose CRC at
# a pinned frame differs (with its first mismatch still at the baseline,
# which the baseline alone passed), one without pins, or a log without a
# pinned frame's CRC fails; the observed values are written in the pins
# format. The pins of every check (retail_check_pins.sh,
# RTS_WINDOWS_REPLAY_CHECK_PINS; batch 47b): a check whose CRC differs, before
# or after the first mismatch, one missing or one not pinned fails, and the
# observed checks keep the VC6 build's values. RTS_WINDOWS_REPLAY_EXPECT_REPORT
# (batch 51c; exact since 51d): a playback that ends with exactly the expected
# sanitizer report, its checks before it pinned, passes; another kind or
# access, the function at another frame, another region size or free site,
# another last check, a second report, a UBSan line, an assertion (unless
# CHECKS_ONLY=1, a debug build's) or FAIL line,
# no report, or a wrong check before it fails; without it any report fails.
# Batch 51e (the 51d review's surviving script mutants): a crash line among
# the reports, another sanitizer's ERROR or SUMMARY line, the function at #1
# of the free or allocation stack only, the free function in another stack
# only, names that only begin with the expected ones, the expected access on
# a later line, a check after the report, a sanitizer line in a playback
# played to its end with CHECKS_ONLY=1 and no expected report, and an
# assertion of the port's own (text beginning "Native") even with
# CHECKS_ONLY=1 all fail; the function named without its parameters or last
# on its line passes. The fake engine prints what the driver prints for a
# replay ($t/extra: lines before its verdict). Skipped
# (77) without a working bwrap, as the retail scripts are.
#   retail_windows_replays_test.sh SCRATCH
set -u
here=$(cd "$(dirname "$0")" && pwd -P)
mkdir -p "$1" || exit 2
t=$(mktemp -d "$(cd "$1" && pwd -P)/retail_windows_replays_test.XXXXXX") || exit 2
mkdir -p "$t/install" "$t/games/Replays" "$t/games/Maps" "$t/root"
: > "$t/install/INIZH.big"
for r in a b "c d"; do : > "$t/games/Replays/$r.rep"; done
# The fake engine: the frame of each replay's first mismatch from $t/frames
# ("-": none).
{
	echo '#!/bin/sh'
	echo 'while [ $# -gt 0 ]; do [ "$1" = --replay ] && r=$(basename "$2"); shift; done'
	echo "f=\$(awk -v n=\"\$r\" '{ f = \$1; sub(/^[0-9-]+ /, \"\"); if (\$0 == n) print f }' \"$t/frames\")"
	echo "awk -v n=\"\$r\" '{ f = \$1; c = \$2; sub(/^[0-9]+ [^ ]+ /, \"\"); if (\$0 == n) print \"crc: frame \" f \" \" c }' \"$t/crcs\""
	echo '[ -n "$RTS_REPLAY_CRC_LOG" ] &&' "awk -v n=\"\$r\" -v stop=\$([ -f \"$t/report\" ] && echo 300 || echo 0) '{ f = \$1; c = \$2; r = \$3; sub(/^[0-9]+ [^ ]+ [^ ]+ /, \"\"); if (\$0 == n && (stop == 0 || f + 0 < stop)) print \"crc check: frame \" f \" computed \" c \" recorded \" r }' \"$t/checks\""
	echo "if [ -f \"$t/report\" ]; then cat \"$t/report\"; exit 1; fi"
	echo "[ -f \"$t/extra\" ] && cat \"$t/extra\""
	echo 'echo "replay: played 300 of 300 frames, 3 logic CRCs computed, CRC MISMATCH"'
	echo '[ "$f" = - ] || echo "replay: first CRC mismatch seen at logic frame $f (played on; assertions after it are counted, not judged)"'
	echo 'echo "engine: PASS: replay"'
} > "$t/engine"
chmod +x "$t/engine"
printf '%s\n' '# test baseline' '112 a.rep' '113 b.rep' '166 c d.rep' > "$t/baseline"
# The pins, and the CRCs the fake engine prints (the same unless a case changes them).
pins() {
	echo '# test pins'
	for r in a.rep b.rep "c d.rep"; do printf '100 0x000000B0 %s\n200 0x00000C00 %s\n' "$r" "$r"; done
}
pins > "$t/pins"; grep -v '^#' "$t/pins" > "$t/crcs"
# The check pins (the recording's mismatch at 210; the VC6 build equal to 210,
# not at 310), and the checks the fake engine prints: FRAME CRC RECORDED NAME.
check_pins() {
	echo '# test check pins'
	for r in a.rep b.rep "c d.rep"; do
		printf 'replay %s\n110 0000000A vc6\n210 000000B0 vc6\n310 00000C00 native 00000C01\n' "$r"
	done
}
checks() {
	for r in a.rep b.rep "c d.rep"; do printf '110 0000000A 0000000A %s\n210 000000B0 000000BF %s\n310 00000C00 00000CFF %s\n' "$r" "$r" "$r"; done
}
check_pins > "$t/check_pins"; checks > "$t/checks"
fail=0
expect= checks_only=
run() {	# run EXPECTED_EXIT PATTERN FRAMES...
	expected=$1 pattern=$2; shift 2
	printf '%s\n' "$@" > "$t/frames"
	env RTS_RETAIL_ZH_DIR="$t/install" RTS_WINDOWS_REPLAY_BASELINE="$t/baseline" RTS_WINDOWS_REPLAY_CRC_PINS="$t/pins" \
		RTS_WINDOWS_REPLAY_CHECK_PINS="$t/check_pins" ${expect:+RTS_WINDOWS_REPLAY_EXPECT_REPORT="$expect"} ${checks_only:+RTS_WINDOWS_REPLAY_CHECKS_ONLY=1} \
		sh "$here/retail_windows_replays.sh" zh "$t/engine" "$t/root" "$t/games" > "$t/out.txt" 2>&1
	rc=$?
	if [ $rc -eq 77 ]; then
		echo "retail_windows_replays_test: skipped (the retail scripts skip without a working bwrap)"
		rm -rf "$t"
		exit 77
	fi
	if [ $rc -ne "$expected" ] || ! grep -q -e "$pattern" "$t/out.txt"; then
		echo "retail_windows_replays_test: FAIL: frames '$*': exit $rc (expected $expected) or no '$pattern'"
		cat "$t/out.txt"
		fail=1
	else
		echo "retail_windows_replays_test: frames '$*': exit $rc: ok"
	fi
}
run 0 "PASS: 3 replay(s) played" "112 a.rep" "113 b.rep" "166 c d.rep"
run 0 "later than its baseline 112: update it" "200 a.rep" "113 b.rep" "- c d.rep"
run 1 "first CRC mismatch at frame 111, earlier than its baseline 112" "111 a.rep" "113 b.rep" "166 c d.rep"
run 1 "frame 165, earlier than its baseline 166" "112 a.rep" "113 b.rep" "165 c d.rep"
# The observed CRCs, in the pins format.
obs=$(sed -n 's/^retail_windows_replays.sh: the native CRCs observed (pins format): //p' "$t/out.txt")
if [ -z "$obs" ] || ! cmp -s "$obs" "$t/pins"; then
	echo "retail_windows_replays_test: FAIL: the observed CRCs ('$obs') are not the pins"; fail=1
else
	echo "retail_windows_replays_test: observed CRCs written in the pins format: ok"
fi
obs=$(sed -n 's/^retail_windows_replays.sh: the native checks observed (check pins format): //p' "$t/out.txt")
if [ -z "$obs" ] || ! cmp -s "$obs" "$t/check_pins"; then
	echo "retail_windows_replays_test: FAIL: the observed checks ('$obs') are not the check pins"; fail=1
else
	echo "retail_windows_replays_test: observed checks written in the check pins format: ok"
fi
# The pinned checks: the first mismatch and the frames' pins unchanged.
runc() { run "$1" "$2" "112 a.rep" "113 b.rep" "166 c d.rep"; }
runc 0 "checks: 'c d.rep': 3 ok (2 equal the VC6 build's, 1 pin the native simulation only)"
sed 's/^110 0000000A 0000000A b.rep$/110 0000001A 0000000A b.rep/' "$t/checks" > "$t/checks.new"; mv "$t/checks.new" "$t/checks"
runc 1 "checks: FAIL: 'b.rep': 1 of 3 pinned checks differ: first the CRC of the check at frame 110 is 0000001A, pinned 0000000A (the VC6 build's value too: a regression"
checks | sed 's/^310 00000C00 00000CFF a.rep$/310 00000C0F 00000CFF a.rep/' > "$t/checks"
runc 1 "frame 310 is 00000C0F, pinned 00000C00 (a native pin, the VC6 build computes 00000C01: the simulation changed; after the recording's first mismatch at 210)"
checks | sed 's/^310 00000C00 00000CFF c d.rep$/310 00000C01 00000CFF c d.rep/' > "$t/checks"
runc 1 "frame 310 is 00000C01, pinned 00000C00 (now the VC6 build's value: an improvement"
obs=$(sed -n 's/^retail_windows_replays.sh: the native checks observed (check pins format): //p' "$t/out.txt")
if [ "$(tail -n 1 "$obs")" != "310 00000C01 vc6" ]; then
	echo "retail_windows_replays_test: FAIL: the observed checks do not mark the improved one as the VC6 build's: $(tail -n 1 "$obs")"; fail=1
fi
checks | grep -v '^310 .* a.rep$' > "$t/checks"
runc 1 "no check at frame 310 in the log (pinned 00000C00)"
{ checks; echo '410 0000D000 0000D000 b.rep'; } > "$t/checks"
runc 1 "the check at frame 410 is not pinned"
checks > "$t/checks"
check_pins | sed '/^replay b.rep$/,/^310/d' > "$t/check_pins"
runc 1 "checks: FAIL: 'b.rep' has no pinned checks"
check_pins > "$t/check_pins"
# A pinned CRC changed, the first mismatch still at its baseline.
sed 's/^100 0x000000B0 c d.rep$/100 0x000000B1 c d.rep/' "$t/pins" | grep -v '^#' > "$t/crcs"
run 1 "the native CRC of frame 100 is 0x000000B1, pinned 0x000000B0" "112 a.rep" "113 b.rep" "166 c d.rep"
# A log without the CRC of a pinned frame.
grep -v '^200 0x00000C00 a.rep$' "$t/pins" | grep -v '^#' > "$t/crcs"
run 1 "'a.rep': no native CRC of frame 200 in the log" "112 a.rep" "113 b.rep" "166 c d.rep"
# A replay without pins.
grep -v '^#' "$t/pins" > "$t/crcs"
grep -v ' b.rep$' "$t/pins" > "$t/pins.new"; mv "$t/pins.new" "$t/pins"
run 1 "'b.rep' has no pinned CRCs" "112 a.rep" "113 b.rep" "166 c d.rep"
pins > "$t/pins"
# The expected report (batch 51c; exact since 51d): an AddressSanitizer error
# ends each playback after its check at 210 (the fake engine stops there).
# The crafted logs of the 51c review are among the failing ones: a WRITE,
# the function at another frame of the stack, assertion (without
# CHECKS_ONLY=1) and FAIL lines before the report, and the report after another check.
report() {	# report KIND FRAME1 SIZE FREED_IN [ACCESS] [MORE]: one report as ASan prints it
	printf '==7==ERROR: AddressSanitizer: %s on address 0x6020 at pc 0x55 bp 0x7f sp 0x7f\n' "$1"
	printf '%s at 0x6020 thread T0\n    #0 0x55 in Thing::getContain() const /src/Thing.h:1\n    #1 0x56 in %s() /src/Object.cpp:725\n' "${5:-READ of size 8}" "$2"
	printf '    #2 0x57 in Object::onDestroy() /src/Object.cpp:700\n    #3 0x58 in main /src/main.cpp:1\n\n'
	printf '0x6020 is located 8 bytes inside of %s-byte region [0x6000,0x6350)\nfreed by thread T0 here:\n    #0 0x58 in operator delete(void*)\n    #1 0x59 in %s() /src/Object.cpp:1\n\n' "$3" "$4"
	printf 'previously allocated by thread T0 here:\n    #0 0x60 in operator new(unsigned long)\n    #1 0x61 in Object::Object() /src/Object.cpp:2\n\n'
	printf 'SUMMARY: AddressSanitizer: %s /src/Object.cpp:725 in %s()\n' "$1" "$2"
	[ -z "${6:-}" ] || printf '%s\n' "$6"
}
good() { report heap-use-after-free Object::onDestroy 848 Object::~Object "READ of size 8" "${1:-}"; }
checks_only=1
expect="heap-use-after-free|READ of size 8|Object::onDestroy|848|Object::~Object|210"
good > "$t/report"
runc 0 "checks: 'c d.rep': 2 of 3 ok, to the log's end at frame 210"
report heap-buffer-overflow Object::onDestroy 848 Object::~Object > "$t/report"
runc 1 "not a heap-use-after-free"
report heap-use-after-free Object::onDestroy 848 Object::~Object "WRITE of size 8" > "$t/report"
runc 1 'the access is not "READ of size 8"'
report heap-use-after-free Object::onDestroy 848 Object::~Object "READ of size 4" > "$t/report"
runc 1 'the access is not "READ of size 8"'
report heap-use-after-free Object::onDie 848 Object::~Object > "$t/report"
runc 1 "frame #1 is not Object::onDestroy"
report heap-use-after-free Object::onDestroy 840 Object::~Object > "$t/report"
runc 1 "the region is 840 bytes, not 848"
report heap-use-after-free Object::onDestroy 848 Other::free > "$t/report"
runc 1 "not freed in Object::~Object"
{ good; good; } > "$t/report"
runc 1 "not exactly one AddressSanitizer error"
good "/src/a.cpp:1:2: runtime error: load of misaligned address" > "$t/report"
runc 1 "another report, an assertion or a FAIL: /src/a.cpp:1:2: runtime error"
{ echo 'engine: assertion after GameEngine::init: some check (Object.cpp:1)'; good; } > "$t/report"
runc 0 "checks: 'c d.rep': 2 of 3 ok, to the log's end at frame 210"
checks_only=
runc 1 "another report, an assertion or a FAIL: engine: assertion after GameEngine::init"
checks_only=1
{ good; echo 'engine: FAIL: 1 unexpected assertion(s)'; } > "$t/report"
runc 1 "another report, an assertion or a FAIL: engine: FAIL"
good "==7==WARNING: AddressSanitizer failed to allocate 0x1000 bytes" > "$t/report"
runc 1 "another report, an assertion or a FAIL: ==7==WARNING: AddressSanitizer"
# Batch 51e: the 51d review's surviving mutants.
good "engine: crash: signal 11" > "$t/report"
runc 1 "another report, an assertion or a FAIL: engine: crash: signal 11"
good "SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior /src/a.cpp:1:2" > "$t/report"
runc 1 "another report, an assertion or a FAIL: SUMMARY: UndefinedBehaviorSanitizer"
good "==7==ERROR: LeakSanitizer: detected memory leaks" > "$t/report"
runc 1 "another report, an assertion or a FAIL: ==7==ERROR: LeakSanitizer"
# Object::onDestroy at #1 of the free stack (freed in Object::~Object at
# #2) or of the allocation stack only, the access's #1 another function.
good | sed 's/^    #1 0x56 in Object::onDestroy()/    #1 0x56 in Object::onDie()/; s|^    #1 0x59 in Object::~Object() .*|    #1 0x59 in Object::onDestroy() /src/Object.cpp:3\n    #2 0x5a in Object::~Object() /src/Object.cpp:1|' > "$t/report"
runc 1 "the report is not the expected one: frame #1 is not Object::onDestroy;)"
good | sed 's/^    #1 0x56 in Object::onDestroy()/    #1 0x56 in Object::onDie()/; s/^    #1 0x61 in Object::Object()/    #1 0x61 in Object::onDestroy()/' > "$t/report"
runc 1 "the report is not the expected one: frame #1 is not Object::onDestroy;)"
# Object::~Object in the access or the allocation stack, not the free stack.
report heap-use-after-free Object::onDestroy 848 Other::free | sed 's/^    #1 0x61 in Object::Object()/    #1 0x61 in Object::~Object()/' > "$t/report"
runc 1 "the report is not the expected one: not freed in Object::~Object;)"
report heap-use-after-free Object::onDestroy 848 Other::free | sed 's/^    #3 0x58 in main /    #3 0x58 in Object::~Object() /' > "$t/report"
runc 1 "the report is not the expected one: not freed in Object::~Object;)"
# Names that only begin with the expected ones.
report heap-use-after-free Object::onDestroyAll 848 Object::~Object > "$t/report"
runc 1 "the report is not the expected one: frame #1 is not Object::onDestroy;)"
report heap-use-after-free Object::onDestroy 848 Object::~ObjectHelper > "$t/report"
runc 1 "the report is not the expected one: not freed in Object::~Object;)"
# The function without its parameters, or last on its line, is named.
good | sed 's|^\(    #1 0x56 in Object::onDestroy\)() |\1 |' > "$t/report"
runc 0 "checks: 'c d.rep': 2 of 3 ok, to the log's end at frame 210"
good | sed 's|^\(    #1 0x56 in Object::onDestroy\)() .*|\1|; s|^\(    #1 0x59 in Object::~Object\)() .*|\1|' > "$t/report"
runc 0 "checks: 'c d.rep': 2 of 3 ok, to the log's end at frame 210"
# The expected access on a later line only.
report heap-use-after-free Object::onDestroy 848 Object::~Object "WRITE of size 8" "READ of size 8 at 0x6020 thread T0" > "$t/report"
runc 1 'the report is not the expected one: the access is not "READ of size 8";)'
# A check after the report.
good "crc check: frame 310 computed 00000C00 recorded 00000CFF" > "$t/report"
runc 1 "the report is not the expected one: a check at frame 310 after it;)"
# UBSan's word on the same freed object just before the report: macOS's (its
# vtable check), accepted there only; and there not for another address or
# place, after the report, before the last check, or another finding.
same() {	# same ADDRESS PLACE_IN_SUMMARY [FINDING]
	printf '/src/Object.cpp:725:38: runtime error: %s 0x%s which does not point to an object of type '"'Object'"'\n' "${3:-member call on address}" "$1"
	printf '0x%s: note: object has invalid vptr\nSUMMARY: UndefinedBehaviorSanitizer: undefined-behavior %s \n' "$1" "$2"
}
{ same 6000 /src/Object.cpp:725:38; same 6000 /src/Object.cpp:725:38 "member access within address"; good; } > "$t/report"
if [ "$(uname)" = Darwin ]; then
	runc 0 "checks: 'c d.rep': 2 of 3 ok, to the log's end at frame 210"
else
	runc 1 "another report, an assertion or a FAIL: /src/Object.cpp:725:38: runtime error: member call"
fi
{ same 6010 /src/Object.cpp:725:38; good; } > "$t/report"
runc 1 "another report, an assertion or a FAIL: /src/Object.cpp:725:38: runtime error: member call"
{ same 6000 /src/Other.cpp:1:1; good; } > "$t/report"
runc 1 "another report, an assertion or a FAIL: "
{ same 6000 /src/Object.cpp:725:38 "load of address"; good; } > "$t/report"
runc 1 "another report, an assertion or a FAIL: /src/Object.cpp:725:38: runtime error: load"
{ good; same 6000 /src/Object.cpp:725:38; } > "$t/report"
runc 1 "another report, an assertion or a FAIL: /src/Object.cpp:725:38: runtime error: member call"
{ same 6000 /src/Object.cpp:725:38; echo 'crc check: frame 210 computed 000000B0 recorded 000000BF'; good; } > "$t/report"
runc 1 "another report, an assertion or a FAIL: /src/Object.cpp:725:38: runtime error: member call"
# An assertion of the port's own, before the report, with CHECKS_ONLY=1.
{ echo 'engine: assertion after GameEngine::init: NativeSaveState: a lost block (NativeSaveState.cpp:1)'; good; } > "$t/report"
runc 1 "a native assertion: engine: assertion after GameEngine::init: NativeSaveState"
expect="heap-use-after-free|READ of size 8|Object::onDestroy|848|Object::~Object|110"
good > "$t/report"
runc 1 "the last check before it is at frame 210, not 110"
expect="heap-use-after-free Object::onDestroy"
runc 1 "RTS_WINDOWS_REPLAY_EXPECT_REPORT is not KIND|ACCESS|FUNCTION|SIZE|FREED_IN|FRAME"
expect="heap-use-after-free|READ of size 8|Object::onDestroy|848|Object::~Object|210"
rm "$t/report"
runc 1 "not exactly one AddressSanitizer error"
good > "$t/report"
checks | sed 's/^110 0000000A 0000000A b.rep$/110 0000001A 0000000A b.rep/' > "$t/checks"
runc 1 "'b.rep': 1 of 2 pinned checks differ: first the CRC of the check at frame 110"
checks > "$t/checks"
expect=
runc 1 "FAIL: a (exit 1)"
rm "$t/report"
# Batch 51e: played to its end with CHECKS_ONLY=1 and no expected report, a
# sanitizer line or an assertion of the port's own fails; another assertion
# is a debug build's and passes.
echo '/src/a.cpp:1:2: runtime error: load of misaligned address' > "$t/extra"
runc 1 "retail_windows_replays.sh: FAIL: a (exit 0)"
echo '==7==WARNING: LeakSanitizer: something' > "$t/extra"
runc 1 "retail_windows_replays.sh: FAIL: a (exit 0)"
echo 'engine: assertion after GameEngine::init: NativeSaveState: a lost block (NativeSaveState.cpp:1)' > "$t/extra"
runc 1 "retail_windows_replays.sh: FAIL: a (exit 0) .*(a native assertion: engine: assertion after GameEngine::init: NativeSaveState"
echo 'engine: assertion after GameEngine::init: some check (Object.cpp:1)' > "$t/extra"
runc 0 "checks: 'c d.rep': 3 ok"
rm "$t/extra"
checks_only=
printf '%s\n' '112 a.rep' '113 b.rep' > "$t/baseline"
run 1 "'c d.rep' has no first-mismatch baseline" "112 a.rep" "113 b.rep" "166 c d.rep"
[ $fail -eq 0 ] && echo "retail_windows_replays_test: ok" && rm -rf "$t"
exit $fail
