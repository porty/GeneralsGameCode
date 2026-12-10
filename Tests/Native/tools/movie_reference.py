#!/usr/bin/env python3
# The retail movies' reference table (batch 42): every Bink file (.bik, any
# case) below an install's Data folders (and Zero Hour's ZH_Generals copy of
# Generals' data), described by the system's ffprobe and decoded by its ffmpeg
# binary, independently of the native video player:
#
#   movie_reference.py INSTALL OUT.tsv
#
# One row per file (sorted by path, relative to INSTALL, '/' separators):
#   path size width height fps_num fps_den header_frames frames
#   adler_first adler_mid adler_last luma_first luma_mid luma_last
#   audio_tracks audio_rate audio_channels audio_samples audio_adler
#   bgra_first bgra_mid bgra_last
# - header_frames: the stream's duration in its time base (Bink's header
#   count; bink.c sets the time base to one frame);
# - frames, adler_*: `ffmpeg -f framecrc` of the first video stream (the
#   decoded pictures as rawvideo, adler32 from 0, as framecrcenc.c); mid is
#   frame frames // 2;
# - luma_*: the brightest value of those frames' luma plane as decoded
#   (yuv420p's Y, not converted: `-pix_fmt gray` would stretch the video
#   range to the full one);
# - audio_*: the first sound track as signed 16-bit little-endian PCM at its
#   rate, mixed down to at most 2 channels (`-ac`), its sample frames and its
#   zlib adler32 (from 1); "-" without a sound track;
# - bgra_*: the first, middle and last frame as ffmpeg's swscale converts
#   them to 32-bit BGRA (the game's X8R8G8B8; `-sws_flags bilinear` as the
#   player asks), the zlib adler32 (from 1) of the rows: the conversion's own
#   reference (batch 45c; the adler_* columns are of the planes as decoded, so
#   a conversion that changed every pixel passed them).
# Tests/Native/movie_playback.cpp checks the native player against it
# (Tests/Native/Data/retail_movies_<game>.tsv). Every decode runs FFmpeg's C
# code (`-cpuflags 0`; the test sets av_force_cpu_flags(0)): Bink audio's float
# transform and swresample's s16 conversion round otherwise in each SIMD path
# (AVX, AVX2, NEON), so a table made with them held on one kind of CPU only
# (batch 45b; batch 45 had made an aarch64 table). Nothing is written but OUT;
# the install is only read.
#
#   movie_reference.py --grid INSTALL FILE TITLE FRAME COLS ROWS X Y W H TOLERANCE OUT
#
# The reference grid of the W3D window movie test (Headless/w3d_movie.cpp's
# checkMovies, Tests/Native/Data/w3d_movie_grid_<game>.txt): frame FRAME of
# FILE (relative to INSTALL) as ffmpeg converts it to 8-bit RGB, split in
# COLS x ROWS cells, each cell's mean colour; the window the test plays
# Video.ini's TITLE in (X, Y, W x H pixels of the 800 x 600 frame) and the
# tolerance per channel of a cell's mean.
import json
import os
import subprocess
import sys
import zlib


def run(args):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, stdin=subprocess.DEVNULL).stdout


def movies(install):
    found = []
    for top in ("Data", "ZH_Generals"):
        root = os.path.join(install, top)
        if not os.path.isdir(root):
            continue
        for d, _, files in os.walk(root):
            for f in files:
                if f.lower().endswith(".bik"):
                    found.append(os.path.relpath(os.path.join(d, f), install).replace(os.sep, "/"))
    return sorted(found)


def describe(install, rel):
    path = os.path.join(install, rel)
    probe = json.loads(run(["ffprobe", "-v", "error", "-show_streams", "-of", "json", path]))
    video = [s for s in probe["streams"] if s["codec_type"] == "video"][0]
    audio = [s for s in probe["streams"] if s["codec_type"] == "audio"]
    tb_num, tb_den = (int(x) for x in video["time_base"].split("/"))
    header = int(video.get("duration_ts", 0))
    lines = [l for l in run(["ffmpeg", "-cpuflags", "0", "-v", "error", "-nostdin", "-i", path, "-map", "0:v:0", "-f", "framecrc", "-"]).decode().splitlines()
             if l and not l.startswith("#")]
    adlers = [l.split(",")[-1].strip() for l in lines]
    frames = len(adlers)
    picks = [0, frames // 2, frames - 1]
    w, h = int(video["width"]), int(video["height"])
    select = "+".join("eq(n\\,%d)" % n for n in sorted(set(picks)))
    pix = video["pix_fmt"]
    if pix != "yuv420p":
        raise SystemExit("movie_reference.py: %s: %s pictures (the table knows yuv420p)" % (rel, pix))
    raw = run(["ffmpeg", "-cpuflags", "0", "-v", "error", "-nostdin", "-i", path, "-map", "0:v:0", "-vf", "select=" + select, "-fps_mode", "passthrough",
               "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"])
    size = w * h + 2 * ((w + 1) // 2) * ((h + 1) // 2)
    maxima = {n: max(raw[i * size:i * size + w * h]) for i, n in enumerate(sorted(set(picks)))}
    bgra = run(["ffmpeg", "-cpuflags", "0", "-v", "error", "-nostdin", "-i", path, "-map", "0:v:0", "-vf", "select=" + select, "-fps_mode", "passthrough",
                "-sws_flags", "bilinear", "-f", "rawvideo", "-pix_fmt", "bgra", "-"])
    if len(bgra) != w * h * 4 * len(set(picks)):
        raise SystemExit("movie_reference.py: %s: %d bytes of BGRA for %d frames" % (rel, len(bgra), len(set(picks))))
    bgras = {n: "0x%08x" % zlib.adler32(bgra[i * w * h * 4:(i + 1) * w * h * 4]) for i, n in enumerate(sorted(set(picks)))}
    row = [rel, str(os.path.getsize(path)), str(w), str(h), str(tb_den), str(tb_num), str(header), str(frames)]
    row += [adlers[n] for n in picks] + [str(maxima[n]) for n in picks]
    if audio:
        a = audio[0]
        ch = min(int(a["channels"]), 2)
        pcm = run(["ffmpeg", "-cpuflags", "0", "-v", "error", "-nostdin", "-i", path, "-map", "0:a:0", "-ac", str(ch), "-f", "s16le", "-"])
        row += [str(len(audio)), a["sample_rate"], str(ch), str(len(pcm) // (2 * ch)), "0x%08x" % zlib.adler32(pcm)]
    else:
        row += ["0", "-", "-", "-", "-"]
    row += [bgras[n] for n in picks]
    return row


def grid(args):
    install, rel, title, frame, cols, rows, x, y, w, h, tolerance, out = args
    frame, cols, rows = int(frame), int(cols), int(rows)
    path = os.path.join(install, rel)
    probe = json.loads(run(["ffprobe", "-v", "error", "-show_streams", "-select_streams", "v:0", "-of", "json", path]))["streams"][0]
    vw, vh = int(probe["width"]), int(probe["height"])
    rgb = run(["ffmpeg", "-v", "error", "-nostdin", "-i", path, "-map", "0:v:0", "-vf", "select=eq(n\\,%d)" % frame, "-fps_mode", "passthrough",
               "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"])
    if len(rgb) != vw * vh * 3:
        raise SystemExit("movie_reference.py: frame %d of %s not decoded" % (frame, rel))
    with open(out, "w") as f:
        f.write("# The W3D window movie test's reference (Tests/Native/tools/movie_reference.py --grid; %s)\n" % run(["ffmpeg", "-version"]).decode().splitlines()[0])
        f.write("# frame %d of %s (%d x %d) as ffmpeg converts it to RGB, mean colour per cell, row by row\n" % (frame, rel, vw, vh))
        f.write("movie %s %d\nwindow %s %s %s %s\ncells %d %d %s\n" % (title, frame, x, y, w, h, cols, rows, tolerance))
        for r in range(rows):
            for c in range(cols):
                x0, x1, y0, y1 = c * vw // cols, (c + 1) * vw // cols, r * vh // rows, (r + 1) * vh // rows
                s = [0, 0, 0]
                for yy in range(y0, y1):
                    row = rgb[(yy * vw + x0) * 3:(yy * vw + x1) * 3]
                    for k in range(3):
                        s[k] += sum(row[k::3])
                n = (x1 - x0) * (y1 - y0)
                f.write("cell %d,%d,%d\n" % tuple(int(round(v / n)) for v in s))
    print("movie_reference.py: grid %d x %d of %s frame %d" % (cols, rows, rel, frame))
    return 0


def main():
    if len(sys.argv) == 14 and sys.argv[1] == "--grid":
        return grid(sys.argv[2:])
    if len(sys.argv) != 3:
        print("usage: movie_reference.py INSTALL OUT.tsv")
        return 2
    install, out = sys.argv[1], sys.argv[2]
    rows = [describe(install, rel) for rel in movies(install)]
    with open(out, "w") as f:
        f.write("# path\tsize\twidth\theight\tfps_num\tfps_den\theader_frames\tframes\tadler_first\tadler_mid\tadler_last"
                "\tluma_first\tluma_mid\tluma_last\taudio_tracks\taudio_rate\taudio_channels\taudio_samples\taudio_adler"
                "\tbgra_first\tbgra_mid\tbgra_last\n")
        f.write("# made by Tests/Native/tools/movie_reference.py with %s, -cpuflags 0 (FFmpeg's C code)\n" % run(["ffmpeg", "-version"]).decode().splitlines()[0])
        for r in rows:
            f.write("\t".join(r) + "\n")
    print("movie_reference.py: %d movies" % len(rows))
    return 0


if __name__ == "__main__":
    sys.exit(main())
