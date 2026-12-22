#!/bin/sh
# The VC6 comparison of record (batch 51e): the VC6 build of this source plays
# the 16 Windows replays of GeneralsReplays and the three Generals v4 map
# recordings under Wine (vc6_wine_replay.sh), and each check's CRC is compared
# with the pins: the replays' with the VC6 value of every check in
# Tests/Native/retail_windows_replays_<game>_checks.txt (the CRC where the
# line says "vc6", else its fourth field), the v4 recordings' with the CRC
# messages in them (made by VC6). The native engines are held to the same
# pins by native_retail_*_windows_replays and native_retail_generals_v4_maps.
#
#   vc6_replays.sh VC6_BUILD_DIR OUT_DIR [JOBS]
#
# VC6_BUILD_DIR is scripts/docker-build.sh's build/docker (GeneralsMD/
# generalszh.exe, Generals/generalsv.exe), configured again with
# -DRTS_DEBUG_CRC_WORD_DUMP=ON: the "crc check" lines come from
# Common/CRCWordDump.h, which a Windows build has only with it. From the
# source root, after docker-build.sh made build/docker:
#   docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:/build/cnc" --entrypoint bash zerohour-build -c \
#     'cd /build/cnc/build/docker && wineboot > /dev/null 2>&1; wine /build/tools/cmake/bin/cmake.exe -DRTS_DEBUG_CRC_WORD_DUMP=ON . &&
#      wine cmd /c "set TMP=Z:\build\tmp& set TEMP=Z:\build\tmp& Z:\build\tools\ninja.exe z_generals g_generals"'
# A log without "crc check" lines fails below (no check equals its pin).
# OUT_DIR gets one log per recording and the maps; each run's
# directory (a Wine prefix, about 500 MB) is removed after its run. JOBS
# recordings at once (default 5; about 5 minutes for all at 5 on 32 cores).
# Needs RTS_RETAIL_ZH_DIR and RTS_RETAIL_GENERALS_DIR. Exit 0 when every check
# equals its pin, 1 otherwise, 2 on a setup error.
set -u
[ $# -ge 2 ] || { sed -n '2,26p' "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd -P)
native=$(cd "$here/.." && pwd -P)
root=$(cd "$here/../../.." && pwd -P)
vc6=$(cd "$1" && pwd -P) || exit 2
mkdir -p "$2" && out=$(cd "$2" && pwd -P) || exit 2
jobs=${3:-5}
for e in GeneralsMD/generalszh.exe Generals/generalsv.exe; do
	[ -f "$vc6/$e" ] || { echo "vc6_replays.sh: no $vc6/$e"; exit 2; }
done
python3 -I "$native/retail_v4_maps.py" "${RTS_RETAIL_ZH_DIR:-}" "$out/v4maps" > "$out/v4maps.log" 2>&1 || { cat "$out/v4maps.log"; exit 2; }
list="$out/list.tsv"
: > "$list"
for k in shipped water head; do printf 'generals\t%s\tv4-%s\tv4\n' "$native/Data/generals_v4_$k.rep" "$k" >> "$list"; done
for r in "$root"/GeneralsReplays/GeneralsZH/1.04/Replays/*.rep; do printf 'zh\t%s\tzh-%s\t\n' "$r" "$(basename "$r" .rep | tr -c 'A-Za-z0-9_.\n-' '_')" >> "$list"; done
for r in "$root"/GeneralsReplays/Generals/1.08/Replays/*.rep; do printf 'generals\t%s\tg-%s\t\n' "$r" "$(basename "$r" .rep | tr -c 'A-Za-z0-9_.\n-' '_')" >> "$list"; done
[ "$(wc -l < "$list")" -eq 19 ] || { echo "vc6_replays.sh: $(wc -l < "$list") recordings, not 19 (the GeneralsReplays submodule?)"; exit 2; }
# One recording: TAB-separated GAME REPLAY TAG KIND.
one() {
	IFS='	' read -r game rep tag kind <<EOF
$1
EOF
	case $game in zh) exe=$vc6/GeneralsMD/generalszh.exe ;; *) exe=$vc6/Generals/generalsv.exe ;; esac
	if [ "$kind" = v4 ]; then m=$out/v4maps; else m=; fi
	RTS_REPLAY_CRC_LOG=1 MAPS=$m TMO=${TMO:-7200} sh "$here/vc6_wine_replay.sh" "$game" "$exe" "$out/run-$tag" "$rep" -ignoreReplaySyncErrors \
		> "$out/$tag.log" 2>&1
	echo "vc6_replays.sh: $tag: exit $?, $(grep -c '^crc check' "$out/$tag.log") checks"
	case "$(cd "$out/run-$tag" 2> /dev/null && pwd -P)" in "$out"/run-*) rm -rf "$out/run-$tag" ;; esac
}
while IFS= read -r line; do printf '%s\n' "$line"; done < "$list" | {
	n=0
	while IFS= read -r line; do
		one "$line" &
		n=$((n + 1))
		[ $n -lt "$jobs" ] || { wait; n=0; }
	done
	wait
}
python3 -I - "$out" "$native" <<'EOF'
import os, re, sys
out, native = sys.argv[1], sys.argv[2]
def pins(game):
    p, cur = {}, None
    for line in open(os.path.join(native, "retail_windows_replays_%s_checks.txt" % game), encoding="utf-8"):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        if line.startswith("replay "):
            cur = p.setdefault(line[7:], {})
            continue
        f = line.split()
        cur[int(f[0])] = (f[1] if f[2] == "vc6" else f[3]).upper()
    return p
P = {"zh": pins("zh"), "generals": pins("generals")}
total = equal = 0
bad = []
for line in open(os.path.join(out, "list.tsv")):
    game, rep, tag, kind = line.rstrip("\n").split("\t")
    text = open(os.path.join(out, tag + ".log"), errors="replace").read()
    got = {int(m.group(1)): (m.group(2).upper(), m.group(3).upper())
           for m in re.finditer(r"^crc check: frame (\d+) computed ([0-9A-Fa-f]{8}) recorded ([0-9A-Fa-f]{8})", text, re.M)}
    if kind == "v4":
        diff = sorted(f for f, (c, r) in got.items() if c != r)
        print("vc6_replays.sh: %s: %d checks, %d differ from the recording's" % (tag, len(got), len(diff)))
        if diff or len(got) < 10:
            bad.append(tag)
        continue
    want = P[game].get(os.path.basename(rep), {})
    d = sorted(f for f in want if f not in got or got[f][0] != want[f])
    extra = sorted(f for f in got if f not in want)
    total += len(want)
    equal += len(want) - len(d)
    print("vc6_replays.sh: %s: %d of %d checks equal their pins%s%s" % (tag, len(want) - len(d), len(want),
          "; the first other at frame %d: %s, pinned %s" % (d[0], got.get(d[0], ("none",))[0], want[d[0]]) if d else "",
          "; %d checks not pinned" % len(extra) if extra else ""))
    if not want or d or extra:
        bad.append(tag)
print("vc6_replays.sh: %s: %d of %d replay checks equal their pins; %s" % ("FAIL" if bad else "PASS", equal, total, ", ".join(bad) or "every recording as pinned"))
sys.exit(1 if bad else 0)
EOF
