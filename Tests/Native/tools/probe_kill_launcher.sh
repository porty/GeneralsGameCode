#!/bin/sh
# probe_kill_launcher.sh COUNTER N CMD...: a compiler launcher for
# d3d8_stub_probe.py's test (native_d3d8_stub_probe_signals): the first N runs
# (counted in the file COUNTER) die of SIGKILL, as a compiler the kernel's
# out-of-memory killer stops; later runs execute CMD.
counter=$1 n=$2
shift 2
c=$(cat "$counter" 2>/dev/null || echo 0)
echo $((c + 1)) > "$counter"
if [ "$c" -lt "$n" ]; then
 kill -KILL $$
fi
exec "$@"
