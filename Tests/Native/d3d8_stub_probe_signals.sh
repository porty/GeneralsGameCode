#!/bin/sh
# native_d3d8_stub_probe_signals: d3d8_stub_probe.py treats a compiler killed
# by a signal as an infrastructure error, not as a unit that does not compile
# (batch 35b; a Fable ASan matrix run once failed the device measurement so).
#   d3d8_stub_probe_signals.sh PYTHON PROBE LAUNCHER BUILD_DIR WORK_DIR TARGET UNIT EXPECT
set -u
python=$1 probe=$2 launcher=$3 build=$4 work=$5 target=$6 unit=$7 expect=$8
rm -rf "$work" && mkdir -p "$work" || exit 1
fail=0
run() { # N: the launcher kills the first N compiles
 rm -f "$work/counter"
 "$python" -I "$probe" "$build" "$work/probe" --target "$target" --jobs 1 --units "$unit" --expect "$expect" \
  --launcher "sh $launcher $work/counter $1" > "$work/out.$1" 2>&1
 echo $?
}
rc=$(run 2)
if [ "$rc" != 0 ] || ! grep -q "killed by a signal 2 time(s); compiled again" "$work/out.2" || ! grep -q "as expected" "$work/out.2"; then
 echo "FAIL two kills, then a compile: the unit is compiled again and passes (exit $rc)"; cat "$work/out.2"; fail=1
else
 echo "ok   two kills, then a compile: compiled again, as expected"
fi
rc=$(run 100)
if [ "$rc" = 0 ] || ! grep -q "infrastructure error, not a compile result: .*killed by a signal 4 times" "$work/out.100" \
  || grep -q "does not compile" "$work/out.100"; then
 echo "FAIL always killed: an infrastructure error after 3 retries, not 'does not compile' (exit $rc)"; cat "$work/out.100"; fail=1
else
 echo "ok   always killed: an infrastructure error after 3 retries"
fi
[ "$(cat "$work/counter")" = 4 ] && echo "ok   4 attempts" || { echo "FAIL $(cat "$work/counter") attempts, not 4"; fail=1; }
exit $fail
