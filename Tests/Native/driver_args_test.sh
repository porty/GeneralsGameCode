#!/bin/sh
# The driver's argument checks that run before anything is created:
# --dump-objects-at takes a logic frame number (0 or more) and needs --replay;
# anything else, or a missing value, is refused with a message (exit 2), not
# read as 0 or ignored. RTS_CRC_DUMP_PREFIX (the CRC word dump, which the
# engine writes) must be an absolute path in a directory inside --root, as
# -SaveDebugCRCPerFrame's directory must: checked with paths that exist on
# disk and leave --root by "..", through a linked directory, or name a
# sibling sharing --root's name as a prefix (root2 against root), not only
# with a --root that is missing. The dump's directory must exist, and
# RTS_CRC_DUMP_FRAME must be a frame number set together with the prefix.
#   driver_args_test.sh EXE SCRATCH
set -u
exe=$1
mkdir -p "$2" || exit 2
scratch=$(mktemp -d "$2/driver_args_test.XXXXXX") || exit 2
fail=0
expect() {	# expect PATTERN ARGS...: exit 2 and PATTERN in the output
	pattern=$1; shift
	"$exe" --root "${root:-$scratch/root}" "$@" > "$scratch/out.txt" 2>&1
	rc=$?
	if [ $rc -ne 2 ] || ! grep -q -e "$pattern" "$scratch/out.txt"; then
		echo "driver_args_test: FAIL: '$*' gave exit $rc without '$pattern'"
		cat "$scratch/out.txt"
		fail=1
	else
		echo "driver_args_test: '$*' refused: ok"
	fi
}
number="--dump-objects-at needs a logic frame number"
expect "$number" --dump-objects-at abc --replay "$scratch/none.rep"
expect "$number" --dump-objects-at -1 --replay "$scratch/none.rep"
expect "$number" --dump-objects-at 5x --replay "$scratch/none.rep"
expect "$number" --dump-objects-at "" --replay "$scratch/none.rep"
expect "$number" --dump-objects-at 99999999999 --replay "$scratch/none.rep"
expect "--dump-objects-at needs --replay" --dump-objects-at 3 --frames 1
# The option last, without a value (was ignored: the run went ahead and passed).
expect "$number" --frames 1 --dump-objects-at
expect "$number" --replay "$scratch/none.rep" --dump-objects-at
dump="RTS_CRC_DUMP_PREFIX needs an absolute path in a directory inside --root"
export RTS_CRC_DUMP_FRAME=0
for prefix in "$scratch/elsewhere/crc" "$scratch/root/../elsewhere/crc" "relative/crc" "$scratch/root/" "/crc"; do
	RTS_CRC_DUMP_PREFIX=$prefix
	export RTS_CRC_DUMP_PREFIX
	expect "$dump" --frames 1
done
unset RTS_CRC_DUMP_PREFIX
[ -e "$scratch/elsewhere" ] && { echo "driver_args_test: FAIL: a refused run created the dump directory"; fail=1; }
[ -e "$scratch/root" ] && { echo "driver_args_test: FAIL: a refused run created its root"; fail=1; }
# The same with every path on disk: --root exists, and so do the places the
# paths lead to outside it.
real="$scratch/real"
mkdir -p "$real/root/sub" "$real/root/words" "$real/elsewhere" "$real/root2"
ln -s "$real/elsewhere" "$real/root/linked"
root="$real/root"
for prefix in "$real/root/../elsewhere/crc" "$real/root/sub/../../elsewhere/crc" "$real/root/linked/crc" "$real/root2/crc" \
		"$real/root/words/../../elsewhere/crc"; do
	RTS_CRC_DUMP_PREFIX=$prefix
	export RTS_CRC_DUMP_PREFIX
	expect "$dump" --frames 1
done
unset RTS_CRC_DUMP_PREFIX RTS_CRC_DUMP_FRAME
saveCRC="-SaveDebugCRCPerFrame needs an absolute directory inside --root"
for dir in "$real/root/../elsewhere" "$real/root/sub/../../elsewhere" "$real/root/linked" "$real/root2"; do
	expect "$saveCRC" --frames 1 -SaveDebugCRCPerFrame "$dir"
done
# A link in such a directory (the engine's fopen would write through it).
mkdir -p "$real/root/stats" "$real/root/crcs/sub"
: > "$real/elsewhere-file"
ln -s "$real/elsewhere-file" "$real/root/stats/link"
ln "$real/elsewhere-file" "$real/root/crcs/sub/hard"
expect "-saveStats's directory holds a link" --frames 1 -saveStats "$real/root/stats"
expect "-SaveDebugCRCPerFrame's directory holds a link" --frames 1 -SaveDebugCRCPerFrame "$real/root/crcs"
rm "$real/root/stats/link" "$real/root/crcs/sub/hard"
# The dump's directory must exist (the driver does not create it).
export RTS_CRC_DUMP_FRAME=0
export RTS_CRC_DUMP_PREFIX="$real/root/missing/crc"
expect "directory $real/root/missing does not exist" --frames 1
[ -e "$real/root/missing" ] && { echo "driver_args_test: FAIL: a refused run created the missing dump directory"; fail=1; }
# RTS_CRC_DUMP_FRAME: a frame number (0 to 4294967295), set with the prefix.
export RTS_CRC_DUMP_PREFIX="$real/root/words/crc"
frame="RTS_CRC_DUMP_FRAME needs a logic frame number"
for value in -1 abc 5x "" " 5" +5 4294967296 0x10; do
	export RTS_CRC_DUMP_FRAME="$value"
	expect "$frame" --frames 1
done
unset RTS_CRC_DUMP_FRAME
expect "RTS_CRC_DUMP_PREFIX and RTS_CRC_DUMP_FRAME go together" --frames 1
unset RTS_CRC_DUMP_PREFIX
export RTS_CRC_DUMP_FRAME=0
expect "RTS_CRC_DUMP_PREFIX and RTS_CRC_DUMP_FRAME go together" --frames 1
if [ -n "$(find "$real/elsewhere" "$real/root2" "$real/root/words" -mindepth 1)" ] || ls "$real/root" | grep -q '^run-'; then
	echo "driver_args_test: FAIL: a refused run created something:"
	ls -lAR "$real"
	fail=1
fi
unset root
# A prefix inside --root is accepted (the run goes ahead).
mkdir -p "$scratch/ok/words"
RTS_CRC_DUMP_PREFIX="$scratch/ok/words/crc" "$exe" --root "$scratch/ok" --frames 1 > "$scratch/out.txt" 2>&1
rc=$?
if grep -q "RTS_CRC_DUMP_PREFIX" "$scratch/out.txt" || ! grep -q '^engine: PASS' "$scratch/out.txt"; then
	echo "driver_args_test: FAIL: a dump prefix inside --root was not accepted (exit $rc)"
	tail -5 "$scratch/out.txt"
	fail=1
else
	echo "driver_args_test: a dump prefix inside --root accepted: ok"
fi
unset RTS_CRC_DUMP_FRAME
[ $fail -eq 0 ] && echo "driver_args_test: ok" && rm -rf "$scratch"
exit $fail
