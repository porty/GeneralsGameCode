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
# private /tmp, no network, HOME / XDG_* / WINEPREFIX inside SCRATCH, no
# display. Miles needs a waveOut device: Wine's ALSA driver over an ALSA "null"
# PCM (ALSA_CONFIG_PATH), so no sound is played and no sound server is used.
# Needs python3, i686-w64-mingw32-gcc, wine and bwrap.
set -eu
zh=$1 gen=$2 scratch=$3 out=$4
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mkdir -p "$scratch"
s=$(CDPATH= cd -- "$scratch" && pwd)
mkdir -p "$s/files" "$s/run" "$s/home" "$s/runtime" "$s/prefix"
chmod 700 "$s/runtime"
# Every .wav and .mp3 of every archive of both installs.
python3 -I "$here/bigextract.py" "$s/files" zh "$zh"/*.big
python3 -I "$here/bigextract.py" "$s/files" gen "$gen"/*.big
cp "$zh/mss32.dll" "$s/run/"
cp -r "$zh/MSS" "$s/run/"
i686-w64-mingw32-gcc -O1 -Wall -static -o "$s/run/milesprobe.exe" "$here/milesprobe.c"
find "$s/files" -type f | LC_ALL=C sort | while read -r f; do printf 'Z:%s\n' "$f" | tr / '\\'; done > "$s/list.txt"
printf 'pcm.!default { type null }\npcm.null { type null }\nctl.!default { type null }\n' > "$s/asound-null.conf"
wine_in_box() {
	bwrap --ro-bind / / --dev /dev --proc /proc --bind "$s" "$s" --tmpfs /tmp --unshare-net --die-with-parent \
		--setenv HOME "$s/home" --setenv XDG_CONFIG_HOME "$s/home/.config" --setenv XDG_DATA_HOME "$s/home/.local/share" \
		--setenv XDG_CACHE_HOME "$s/home/.cache" --setenv XDG_STATE_HOME "$s/home/.local/state" --setenv XDG_RUNTIME_DIR "$s/runtime" \
		--setenv WINEPREFIX "$s/prefix" --setenv WINEDEBUG -all --setenv TMPDIR /tmp --setenv ALSA_CONFIG_PATH "$s/asound-null.conf" \
		--setenv WINEDLLOVERRIDES "winewayland.drv=d;winex11.drv=d;winepulse.drv=d;mscoree=d;mshtml=d" \
		--unsetenv DISPLAY --unsetenv WAYLAND_DISPLAY --unsetenv PULSE_SERVER --unsetenv DBUS_SESSION_BUS_ADDRESS \
		--chdir "$s/run" -- "$@"
}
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
wav=$(grep -m1 -i '\.wav$' "$s/list.txt")
wine_in_box sh -c 'wine milesprobe.exe pitch "$1"; wineserver -w' sh "$wav" | grep -v '^#'

