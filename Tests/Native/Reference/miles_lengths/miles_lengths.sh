#!/bin/sh
# Measures what the retail Miles Sound System (mss32.dll) answers for the
# length of every retail audio file: MilesAudioManager::getFileLengthMS's
# AIL_open_stream + AIL_stream_ms_position total, through milesprobe.exe (an
# i686 MinGW program loading a COPY of the install's mss32.dll and MSS
# folder) under Wine. Writes Tests/Native/Data/miles_lengths.tsv's format,
# then prints what a 2D sample's pitch shift becomes in MilesAudioManager's
# order of calls.
#
#   miles_lengths.sh ZH_INSTALL GENERALS_INSTALL SCRATCH OUT.tsv
#
# The installs are only read (BIG archives extracted, the DLLs copied, into
# SCRATCH). Wine runs under bwrap: the file system read-only except SCRATCH, a
# private /tmp (mounted before SCRATCH is bound, so a SCRATCH under /tmp stays
# visible), no network, no display. HOME, XDG_*, WINEPREFIX and TMPDIR point
# into SCRATCH in this script's own environment (so whatever runs, in the box
# or not, `wine --version` included, sees them) and again in the box's. The
# box is verified before anything else runs, as retail_audio.sh and the
# driver verify theirs: inside it a directory of the script's own next to
# SCRATCH (writable outside) must not be writable, SCRATCH must be writable
# with a file made outside visible, and HOME must be SCRATCH's, answered by a
# status only the check gives (73): a bwrap that runs nothing, or runs the
# command without isolating it, is refused (exit 3) before any Wine tool or
# extraction runs. Miles needs a waveOut device: Wine's ALSA driver over an
# ALSA "null" PCM (ALSA_CONFIG_PATH), so no sound is played and no sound
# server is used. Needs python3, i686-w64-mingw32-gcc, wine and bwrap.
# (MILES_LENGTHS_TMPFS, default /tmp, names the private temporary directory;
# Tests/Native/Reference/miles_lengths/miles_lengths_test.sh sets it to
# SCRATCH's parent to check the mount order without a scratch under /tmp.)
set -eu
zh=$1 gen=$2 scratch=$3 out=$4
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mkdir -p "$scratch"
s=$(CDPATH= cd -- "$scratch" && pwd -P)
tmpfs=${MILES_LENGTHS_TMPFS:-/tmp}
mkdir -p "$s/files" "$s/run" "$s/home" "$s/runtime" "$s/prefix" "$s/tmp"
chmod 700 "$s/runtime"
export HOME="$s/home" XDG_CONFIG_HOME="$s/home/.config" XDG_DATA_HOME="$s/home/.local/share" \
	XDG_CACHE_HOME="$s/home/.cache" XDG_STATE_HOME="$s/home/.local/state" XDG_RUNTIME_DIR="$s/runtime" \
	WINEPREFIX="$s/prefix" TMPDIR="$s/tmp"
wine_in_box() {
	bwrap --ro-bind / / --dev /dev --proc /proc --tmpfs "$tmpfs" --bind "$s" "$s" --unshare-net --die-with-parent \
		--setenv HOME "$s/home" --setenv XDG_CONFIG_HOME "$s/home/.config" --setenv XDG_DATA_HOME "$s/home/.local/share" \
		--setenv XDG_CACHE_HOME "$s/home/.cache" --setenv XDG_STATE_HOME "$s/home/.local/state" --setenv XDG_RUNTIME_DIR "$s/runtime" \
		--setenv WINEPREFIX "$s/prefix" --setenv WINEDEBUG -all --setenv TMPDIR /tmp --setenv ALSA_CONFIG_PATH "$s/asound-null.conf" \
		--setenv WINEDLLOVERRIDES "winewayland.drv=d;winex11.drv=d;winepulse.drv=d;mscoree=d;mshtml=d" \
		--unsetenv DISPLAY --unsetenv WAYLAND_DISPLAY --unsetenv PULSE_SERVER --unsetenv DBUS_SESSION_BUS_ADDRESS \
		--chdir "$s/run" -- "$@"
}
# The box verified first (see above).
probe=$(mktemp -d "$s.probe.XXXXXX")
: > "$s/run/.made-outside"
set +e
wine_in_box /bin/sh -c 'test -w "$1" && exit 3; test -w "$2" || exit 4; test -f "$2/run/.made-outside" || exit 5
	test "$HOME" = "$2/home" || exit 6; : > "$2/run/.made-inside" || exit 7; exit 73' sh "$probe" "$s" > /dev/null 2>&1
rc=$?
set -e
rmdir "$probe"
if [ $rc -ne 73 ] || [ ! -f "$s/run/.made-inside" ]; then
	echo "miles_lengths: FAIL: the isolation did not verify (status $rc); nothing run"
	exit 3
fi
rm -f "$s/run/.made-outside" "$s/run/.made-inside"
echo "miles_lengths: isolation: bwrap, the file system read-only except $s"
# Every .wav and .mp3 of every archive of both installs.
python3 -I "$here/bigextract.py" "$s/files" zh "$zh"/*.big
python3 -I "$here/bigextract.py" "$s/files" gen "$gen"/*.big
cp "$zh/mss32.dll" "$s/run/"
cp -r "$zh/MSS" "$s/run/"
i686-w64-mingw32-gcc -O1 -Wall -static -o "$s/run/milesprobe.exe" "$here/milesprobe.c"
find "$s/files" -type f | LC_ALL=C sort | while read -r f; do printf 'Z:%s\n' "$f" | tr / '\\'; done > "$s/list.txt"
printf 'pcm.!default { type null }\npcm.null { type null }\nctl.!default { type null }\n' > "$s/asound-null.conf"
# The prefix, waiting for wineserver to save it (bwrap would kill it on exit).
wine_in_box sh -c 'wineboot -i; wineserver -w' > /dev/null 2>&1 || true
wine_in_box sh -c 'wine milesprobe.exe lengths "$1"; status=$?; wineserver -w; exit $status' sh \
	"Z:$(printf '%s' "$s/list.txt" | tr / '\\')" > "$s/lengths.tsv"
head -1 "$s/lengths.tsv" | grep -q '^# driver ok' || { echo "miles_lengths: Miles opened no driver"; exit 1; }
{
	echo "# Miles' file lengths (AIL_stream_ms_position's total, ms): path, file bytes, ms."
	echo "# Measured by Tests/Native/Reference/miles_lengths/miles_lengths.sh with the retail mss32.dll"
	echo "# (sha256 $(sha256sum "$s/run/mss32.dll" | cut -d' ' -f1)) under $(wine --version 2>/dev/null)."
	python3 -I "$here/totable.py" "$s/lengths.tsv" "$s/files"
} > "$out"
echo "miles_lengths: $(grep -vc '^#' "$out") lengths written to $out"
# MilesAudioManager::playSample's order for a 2D sample (AIL_init_sample, the
# pitch shift's AIL_set_sample_playback_rate, then AIL_set_sample_file): which
# rate the sample plays at.
wav=$(grep -m1 -i '\.wav$' "$s/list.txt" || true)
[ -z "$wav" ] || wine_in_box sh -c 'wine milesprobe.exe pitch "$1"; wineserver -w' sh "$wav" | grep -v '^#' || true

