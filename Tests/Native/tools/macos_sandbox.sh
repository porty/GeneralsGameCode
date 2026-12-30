#!/bin/sh
# macOS (batch 53): runs COMMAND so that it can write only below WRITABLE
# (and to devices), and reach no network but loopback; the retail installs and
# the account's Library stay unwritten whatever the engine or a test does.
#
#   macos_sandbox.sh [--network] WRITABLE COMMAND [ARGUMENT...]
#
# --network: the network stays open (native_client.sh: a player's LAN games).
#
# bwrap's role in the Linux runs, by the system's sandbox-exec(1) (deprecated
# in its manual page, present in every macOS; no privileges needed). A
# sandboxed process cannot apply a second profile, so what COMMAND starts must
# not use this script again: the retail tests do not (retail_guard.sh), and
# native_client.sh sees RTS_MACOS_SANDBOX, which holds WRITABLE.
# HOME, TMPDIR and XDG_* stay as given: the caller names ones in WRITABLE.
# Exit: COMMAND's status; 2 on a usage or setup error.
set -u
network=0
[ "${1:-}" = --network ] && { network=1; shift; }
[ $# -ge 2 ] || { echo "usage: macos_sandbox.sh [--network] WRITABLE COMMAND [ARGUMENT...]"; exit 2; }
[ "$(uname)" = Darwin ] && [ -x /usr/bin/sandbox-exec ] || { echo "macos_sandbox.sh: no sandbox-exec here"; exit 2; }
writable=$(cd "$1" 2> /dev/null && pwd -P) || { echo "macos_sandbox.sh: no directory '$1'"; exit 2; }
[ "$writable" != / ] || { echo "macos_sandbox.sh: '/' refused"; exit 2; }
shift
# (xcrun_db: for the tests that compile, the c++ of the command line tools keeps
# a cache of that name in the account's own temporary directory, whatever TMPDIR
# says, and fails when it cannot renew it.)
profile='(version 1)
(allow default)
(deny file-write*)
(allow file-write* (subpath (param "WRITABLE")) (subpath "/dev")
 (regex #"^/private/var/folders/.*/T/xcrun_db[^/]*$"))'
[ $network -eq 1 ] || profile="$profile"'
(deny network*)
(allow network* (local unix-socket) (remote unix-socket))
(allow network-bind network-inbound (local ip "localhost:*"))
(allow network-outbound (remote ip "localhost:*"))'
RTS_MACOS_SANDBOX=$writable
export RTS_MACOS_SANDBOX
# The sandbox is checked before it is relied on: a file outside cannot be made.
# In a new directory of the probe's own (batch 53b: a file named by the process
# ID beside WRITABLE could be somebody's, and was removed), outside WRITABLE:
# TMPDIR may lie in it. Only what the probe made is removed.
probe=
for d in "${TMPDIR:-/tmp}" "$(dirname "$writable")" /tmp /var/tmp; do
	probe=$(mktemp -d "$d/rts-sandbox-probe.XXXXXX" 2> /dev/null) || { probe=; continue; }
	probe=$(cd "$probe" && pwd -P) || exit 2
	case $probe/ in
	"$writable"/*) rmdir "$probe"; probe= ;;
	*) break ;;
	esac
done
[ -n "$probe" ] || { echo "macos_sandbox.sh: no directory outside '$writable' to check the sandbox with"; exit 2; }
if /usr/bin/sandbox-exec -D "WRITABLE=$writable" -p "$profile" /bin/sh -c ': > "$1"' sh "$probe/file" 2> /dev/null || [ -e "$probe/file" ]; then
	rm -f "$probe/file"
	rmdir "$probe"
	echo "macos_sandbox.sh: the sandbox does not hold (a file outside '$writable' could be written)"
	exit 2
fi
rmdir "$probe"
exec /usr/bin/sandbox-exec -D "WRITABLE=$writable" -p "$profile" "$@"
