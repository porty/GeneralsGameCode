#!/usr/bin/env python3
"""Mutation check of the native video player's tests (batch 42;
docs/headless-milestone.md, batch 42): single changes to the movie layer
(MoviePlayback.cpp: the decoder thread, the clock, the conversion), the
OpenAL device's movie channel (OpenALAudioManager.cpp) and, with --engine,
the engine's player (NativeVideoPlayer.cpp) and its factory
(W3DNativeGameEngine.cpp), each against the ctests that should notice.

Each mutant is a copy of the unit with the change (the source tree is never
written), compiled with the configured tree's own command for each test
program that holds the unit (`ninja -t commands`), linked into a copy of
that program (in place of the tree's object, or in a copy of the archive
holding it), and the mutant's ctests run with their own command and
environment (ctest --show-only=json-v1) and the program replaced. A mutant
is killed when a test fails (its FAIL_REGULAR_EXPRESSION, a nonzero exit
that is not the skip code, a timeout). The run fails when a mutant expected
to be killed survives, or the unmutated copies do not pass. 'none' marks an
equivalent mutant (the table says why).

    python3 -I Tests/Native/tools/movie_mutants.py [--tree build/b42-asan] [--out DIR] [-j N]
        [--only NAME[,NAME...]] [--engine] [--list] [--check]

--tree: a configured native tree with RTS_BUILD_FFMPEG_VIDEO (and, for the
OpenAL and engine mutants, RTS_BUILD_OPENAL_AUDIO, the GL backend and the
SDL3 device); its programs are built first. --out defaults to
build/movie-mutants. The retail installs are read (RTS_RETAIL_ZH_DIR, ...):
set HOME, TMPDIR and the XDG directories to scratch ones before running.
--engine adds the engine units' mutants (each links the W3D engine, 650 MB
in a sanitizer tree, and runs minutes of tests).

Batch 42b (the review fixes) adds m17-m25 (the loading screens' stepping
and its hold, the restart's flush order, the close's flush, the wrap's
paused sound, revision k, frameGoto's numbering), a07 (the OpenAL channel's
paused FIFO) and p04 (the stepping chosen at open); m13, batch 42's
"equivalent", is killed by the restarts test.
"""

import argparse
import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
DEV = os.path.join(REPO, 'Core', 'GameEngineDevice', 'Source')
PLAY = 'NativeVideoDevice/MoviePlayback.cpp'
PLAYER = 'NativeVideoDevice/NativeVideoPlayer.cpp'
AL = 'OpenALDevice/OpenALAudioManager.cpp'
FACTORY = 'W3DNativeDevice/W3DNativeGameEngine.cpp'

# Unit -> the test programs holding it.
PROGRAMS = {
    PLAY: ['native_movie_playback_test', 'native_openal_audio_test'],
    AL: ['native_openal_audio_test'],
    PLAYER: ['native_w3d_engine'],
    FACTORY: ['native_w3d_engine'],
}
ENGINE_UNITS = {PLAYER, FACTORY}

FAST = ['native_retail_movie_faults', 'native_retail_movie_inject']
SYNC = ['native_retail_movie_audio_sync']
RETAIL = ['native_retail_zh_movies']
OPENAL = ['native_openal_audio']
W3D = ['native_retail_zh_w3d_movie', 'native_retail_zh_w3d_intro_skip']
RESTARTS = ['native_retail_movie_restarts']	# (batch 42b)
LOADSCREENS = ['native_retail_movie_loadscreens']
CAMPAIGN = ['native_retail_zh_w3d_campaign']

# name: (unit, [(old, new, count)], expected 'killed' / 'none', why, tests)
MUTANTS = [
    # --- MoviePlayback.cpp -------------------------------------------------
    ('m01-red-blue', PLAY, [('case PixelFormat::X8R8G8B8: return AV_PIX_FMT_BGRA;', 'case PixelFormat::X8R8G8B8: return AV_PIX_FMT_RGBA;', 1)],
     'killed', 'X8R8G8B8 converted with red and blue swapped', FAST),
    ('m02-no-copy', PLAY, [('\tfor (int row = 0; row < h; ++row)\n\t\tstd::memcpy(dst', '\tfor (int row = 0; row < 0; ++row)\n\t\tstd::memcpy(dst', 1)],
     'killed', 'the converted rows never copied into the buffer (the upload dropped)', FAST),
    ('m03-no-wrap', PLAY, [('\t\tm.restart(0);\t// Bink\'s wrap to the first frame\n\t\treturn;', '\t\treturn;', 1)],
     'killed', 'frameNext after the last frame stays there (no wrap to frame 0)', FAST),
    ('m04-no-skip', PLAY, [('\t\tif (due > next)\n', '\t\tif (false && due > next)\n', 1)],
     'killed', 'a late frame does not skip to the clock\'s', FAST),
    ('m05-no-early-end', PLAY, [('\t\tnext = m.info.frameCount - 1;\t// the data ended', '\t\t(void)0;\t// the data ended', 1)],
     'killed', 'data ending early: the index steps on to the last (a frozen picture for the header\'s remaining time)', FAST),
    ('m16-frozen-end', PLAY, [('\t\tif (m.stats.ended && m.stats.lastDecoded < m.index && m.queued == 0)\n\t\t\treturn true;',
                              '\t\tif (false)\n\t\t\treturn true;', 1)],
     'killed', 'past the data\'s end the last frame waits for the header\'s time', FAST),
    ('m06-wall-clock-only', PLAY, [('\tif (audioMode)\n\t{\n\t\tint64_t played = 0;', '\tif (false)\n\t{\n\t\tint64_t played = 0;', 1)],
     'killed', 'the sound heard is never the clock', FAST + SYNC),
    ('m07-no-stall', PLAY, [('const bool stalled = now - lastAdvance > kAudioStallMicros;', 'const bool stalled = false;', 1)],
     'killed', 'a stalled sound output holds the pictures forever', FAST),
    ('m08-goto-sound', PLAY, [('audioSkip = info.hasAudio ? av_rescale(int64_t(skip) * info.audioRate, info.fpsDen, info.fpsNum) : 0;',
                               'audioSkip = 0;', 1)],
     'killed', 'frameGoto plays the sound from the start', FAST),
    ('m09-no-stale', PLAY, [('\tm.takeStale();\n\t{\n\t\t// Past the data', '\t{\n\t\t// Past the data', 1)],
     'killed', 'frames moved past stay queued: the decoder never reaches the frame due', FAST),
    ('m10-no-signature', PLAY, [("bytes[0] != 'B' || bytes[1] != 'I' || bytes[2] != 'K'", "false", 1)],
     'killed', 'a file that is not Bink reaches the demuxer (and opens)', FAST),
    ('m11-padded-rows', PLAY, [('m.scratch + size_t(row) * scratchPitch, size_t(rowBytes));', 'm.scratch + size_t(row) * scratchPitch, size_t(scratchPitch));', 1)],
     'killed', 'each row copied with the scratch\'s padding (written past the rectangle)', FAST),
    ('m12-no-sound-out', PLAY, [('const int taken = out ? out->queue(gen, pcmData, frames) : 0;', 'const int taken = 0;', 1)],
     'killed', 'the decoded sound never reaches the channel', FAST + SYNC + RETAIL),
    ('m13-stale-generation', PLAY, [('\t\tif (stop || generation != gen)\n\t\t{\n\t\t\tl.unlock();', '\t\tif (stop)\n\t\t{\n\t\t\tl.unlock();', 1)],
     'killed', 'a picture of the generation before a restart queued after it (a restart during a packet\'s decode: batch 42 took it for '
     'equivalent; the review\'s frameGoto(0) at random moments, batch 42b\'s restarts test, shows a wrong frame)', RESTARTS),
    ('m14-frame-number', PLAY, [('\t\t\tif (at >= 0 && at < kMaxFrames)\n\t\t\t\tframeIndex = int(at);', '\t\t\tif (at >= 0 && at < kMaxFrames)\n\t\t\t\tframeIndex = int(at) + 1;', 1)],
     'killed', 'frames numbered one late', FAST + RETAIL),
    ('m15-audio-digest-skip', PLAY, [('\t\tpcmData += size_t(drop) * info.audioChannels;', '\t\tpcmData += size_t(drop);', 1)],
     'killed', 'frameGoto\'s skipped sound counted in samples, not frames (the channels shift)', FAST),
    # (batch 42b) the review fixes
    ('m17-exact-skips', PLAY, [('\telse if (m.started && m.stepping == Stepping::Clock)\n', '\telse if (m.started)\n', 1)],
     'killed', 'Stepping::Exact skips late frames as Clock does (the loading screens miss their trigger frames)', LOADSCREENS + FAST),
    ('m18-no-hold', PLAY, [('\t\tif (t - due <= kMaxLagMicros)\n\t\t\treturn;', '\t\tif (true)\n\t\t\treturn;', 1)],
     'killed', 'Exact never holds the clock: the pictures fall behind the sound without bound', LOADSCREENS + FAST),
    ('m19-no-release', PLAY, [('\t\tif (due < heldMedia)\n\t\t\treturn;', '\t\tif (true)\n\t\t\treturn;', 1)],
     'killed', 'a held clock never goes on (the movie stops)', LOADSCREENS + FAST),
    ('m20-hold-sound-plays', PLAY, [('\tconst bool want = held || gated;', '\tconst bool want = gated;', 1)],
     'killed', 'the clock held but the sound not paused (out of step after the hold)', LOADSCREENS + FAST),
    ('m21-flush-after-lock', PLAY, [('\t\tif (out)\n\t\t{\n\t\t\tout->setPaused(true);\n\t\t\tout->flush(gen);\n\t\t}\n\t}\n\twake.notify_all();\n',
                                    '\t}\n\twake.notify_all();\n\tif (out)\n\t{\n\t\tout->setPaused(true);\n\t\tout->flush(generation);\n\t}\n', 1)],
     'killed', 'the restart\'s flush after the lock (batch 42): the new generation\'s first sound refused', RESTARTS + SYNC),
    ('m22-no-close-flush', PLAY, [('\tif (channel)\n\t\tchannel->flush(generation + 1);\n', '', 1)],
     'killed', 'a closed movie\'s channel keeps playing what it holds', FAST + SYNC),
    ('m23-no-gate', PLAY, [('\t\t\tout->setPaused(true);\n\t\t\tout->flush(gen);', '\t\t\tout->flush(gen);', 1),
                           ('\toutPaused = out != nullptr;\n\tgated = true;', '\toutPaused = false;\n\tgated = false;', 1)],
     'killed', 'after the wrap the sound plays without the engine asking for a frame (a paused window replays its opening\'s sound)', FAST + SYNC),
    ('m24-no-revision-k', PLAY, [('std::strchr("bfghik", bytes[3])', 'std::strchr("bfghi", bytes[3])', 1)],
     'killed', 'Bink revision k refused (the demuxer takes it)', FAST),
    ('m25-goto-zero-based', PLAY, [('\tconst int64_t to = int64_t(frame) - 1;', '\tconst int64_t to = int64_t(frame);', 1)],
     'killed', 'frameGoto numbered from 0 (Bink numbers from 1)', FAST),
    # --- OpenALAudioManager.cpp: the movie channel -------------------------
    ('a01-no-direct', AL, [('\t\t\talSourcei(m_source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);', '\t\t\t(void)0;', 1)],
     'none', 'equivalent on the tests\' stereo loopback output without HRTF (OpenAL Soft puts a stereo source\'s channels on the two '
     'speakers either way); it differs with HRTF or other speaker layouts, which the loopback device does not have', OPENAL + SYNC),
    ('a02-heard', AL, [('\t\t\t\t\tm_heard += m_bufferFrames[i];', '\t\t\t\t\t(void)0;', 1)],
     'killed', 'played buffers not counted: the clock stops at a buffer\'s length', OPENAL + SYNC),
    ('a03-no-pump', AL, [('\t\t\tfor (OpenALMovieChannel *movie : m_movies)\n\t\t\t\tmovie->service();', '\t\t\t(void)0;', 1)],
     'killed', 'the refill thread does not feed movie channels (a blocking loading screen starves them)', OPENAL),
    ('a04-no-orphan', AL, [('\t\treapMovieChannels(TRUE);\n\t\tstopAllAudioImmediately();', '\t\tstopAllAudioImmediately();', 1)],
     'killed', 'closing the device leaves its movie channels with dead sources', OPENAL),
    ('a05-no-generation', AL, [('\t\tif (m_orphan || gen != m_gen || frames <= 0)', '\t\tif (m_orphan || frames <= 0)', 1)],
     'killed', 'a flushed generation\'s samples are taken', OPENAL),
    ('a07-paused-stopped-queued', AL, [('\t\t\tif (state != AL_PAUSED && state != AL_PLAYING)\n\t\t\t\treturn;\n\t\t}\n\t\tALint processed = 0;',
                                        '\t\t}\n\t\tALint processed = 0;', 1)],
     'killed', 'paused after a flush, the FIFO moved onto the stopped source, whose queue counts as played: the restarted movie\'s sound lost '
     '(batch 42b)', SYNC),
    ('a06-no-handle', AL, [('\treturn m_context ? static_cast<void *>(static_cast<rtsmovie::AudioDevice *>(this)) : nullptr;', '\treturn nullptr;', 1)],
     'killed', 'getHandleForBink null again (batch 26\'s blocker)', OPENAL),
    # --- the engine's player and factory (--engine) -------------------------
    ('p01-no-upload', PLAYER, [('\tconst bool drawn = m_playback->render(', '\tconst bool drawn = false && m_playback->render(', 1)],
     'killed', 'frameRender does not convert into the buffer', W3D),
    ('p02-format', PLAYER, [('\tcase VideoBuffer::TYPE_X8R8G8B8: return rtsmovie::PixelFormat::X8R8G8B8;',
                             '\tcase VideoBuffer::TYPE_X8R8G8B8: return rtsmovie::PixelFormat::R5G6B5;', 1)],
     'killed', 'the buffer\'s format ignored', W3D),
    ('p03-no-audio', PLAYER, [('\t\t\t\t\tplayback->attachAudio(channel);', '\t\t\t\t\t(void)0;', 1)],
     'killed', 'the movie\'s channel opened but not given its sound', W3D),
    ('p04-load-by-clock', PLAYER, [('\t\trecord.exact = TheGlobalData && TheGlobalData->m_loadScreenRender;', '\t\trecord.exact = false;', 1)],
     'killed', 'a movie opened during a loading screen steps by the clock (late frames skipped: frame numbers the load screen acts on missed)',
     CAMPAIGN),
    ('g01-bink', FACTORY, [('\t\treturn NEW NativeVideoPlayer;', '\t\treturn NEW BinkVideoPlayer;', 1)],
     'killed', 'the factory keeps BinkVideoPlayer (no movies natively)', W3D),
]


def run(cmd, log, timeout, cwd=None, env=None):
    with open(log, 'w') as f:
        try:
            return subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, timeout=timeout, cwd=cwd, env=env).returncode
        except subprocess.TimeoutExpired:
            f.write('\nTIMEOUT\n')
            return 'timeout'


def commands(tree, target):
    """Each unit's compile command (by its source path) and the final link command of TARGET."""
    out = subprocess.run(['ninja', '-C', tree, '-t', 'commands', target], capture_output=True, text=True, check=True).stdout
    lines = [l for l in out.splitlines() if l.strip()]
    compiles = {}
    for l in lines:
        m = re.search(r' -c (\S+)', l)
        if m and ' -o ' in l:
            compiles[os.path.normpath(os.path.join(tree, m.group(1)))] = l
    return compiles, lines[-1]


def ctest_run(tree, test):
    out = subprocess.run(['ctest', '--test-dir', tree, '--show-only=json-v1', '-R', '^%s$' % re.escape(test)], capture_output=True, text=True,
                         check=True).stdout
    tests = json.loads(out)['tests']
    if len(tests) != 1:
        sys.exit('ctest: no single test %s in %s' % (test, tree))
    props = {p['name']: p['value'] for p in tests[0].get('properties', [])}
    env = dict(os.environ)
    for kv in props.get('ENVIRONMENT', []):
        k, _, v = kv.partition('=')
        env[k] = v
    for kv in props.get('ENVIRONMENT_MODIFICATION', []):
        k, _, op = kv.partition('=')
        how, _, v = op.partition(':')
        if how == 'set':
            env[k] = v
        elif how == 'unset':
            env.pop(k, None)
    fail = re.compile('|'.join(props.get('FAIL_REGULAR_EXPRESSION', [])) or r'$^')
    return tests[0]['command'], env, fail, props.get('WORKING_DIRECTORY', tree), int(props.get('SKIP_RETURN_CODE', -1)), float(props.get('TIMEOUT', 600))


def link_mutant(tree, unit_src, text, program, info, d):
    """The mutant unit compiled for PROGRAM and PROGRAM linked with it: the executable, or None and why."""
    compiles, link_cmd = info[program]
    key = os.path.normpath(unit_src)
    if key not in compiles:
        return None, 'no compile command for %s in %s' % (unit_src, program)
    base = os.path.basename(unit_src)
    src = os.path.join(d, program + '-' + base)
    with open(src, 'w') as f:
        f.write(text)
    args = shlex.split(compiles[key])
    i = args.index('-o') + 1
    tree_obj = args[i]
    obj = os.path.join(d, program + '-' + base + '.o')
    args[i] = obj
    args = [src if (not a.startswith('-') and os.path.normpath(os.path.join(tree, a)) == key) else a for a in args]
    # (The unit's own directory for its quoted includes.)
    args = args[:1] + ['-iquote', os.path.dirname(unit_src)] + args[1:]
    if run(args, os.path.join(d, program + '-compile.log'), 900, cwd=tree) != 0:
        return None, 'build failed (%s-compile.log)' % program
    exe = os.path.join(d, program)
    words = shlex.split(link_cmd)
    tree_exe = words[words.index('-o') + 1]
    link = link_cmd.replace(' -o ' + tree_exe, ' -o ' + shlex.quote(exe))
    if (' ' + tree_obj + ' ') in link:
        link = link.replace(' ' + tree_obj + ' ', ' ' + shlex.quote(obj) + ' ')
    else:
        member = os.path.basename(tree_obj)
        for a in words:
            path = a.split(',')[-1] if a.startswith('-Wl,') else a
            if path.endswith('.a') and os.path.exists(os.path.join(tree, path)):
                members = subprocess.run(['ar', 't', os.path.join(tree, path)], capture_output=True, text=True).stdout.split()
                if member in members:
                    copy = os.path.join(d, program + '-' + os.path.basename(path))
                    shutil.copy(os.path.join(tree, path), copy)
                    staged = os.path.join(d, 'm-' + program, member)
                    os.makedirs(os.path.dirname(staged), exist_ok=True)
                    shutil.copy(obj, staged)
                    subprocess.run(['ar', 'r', copy, staged], check=True, capture_output=True)
                    link = link.replace(path, copy)
                    break
        else:
            return None, 'no archive holds %s' % member
    if run(['sh', '-c', link], os.path.join(d, program + '-link.log'), 1800, cwd=tree) != 0:
        return None, 'link failed (%s-link.log)' % program
    return exe, ''


def build_and_run(name, unit, edits, tests, tree, info, out):
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    unit_src = os.path.join(DEV, unit)
    text = open(unit_src).read()
    for old, new, count in edits:
        n = text.count(old)
        if n != count:
            return 'error: %r occurs %d times, not %d' % (old[:60], n, count), ''
        text = text.replace(old, new)
    exes = {}
    for program in PROGRAMS[unit]:
        exe, why = link_mutant(tree, unit_src, text, program, info, d)
        if exe is None:
            return 'error: ' + why, ''
        exes[program] = exe
    for test in tests:
        cmd, env, fail, cwd, skip, timeout = ctest_run(tree, test)
        tree_programs = {os.path.join(tree, 'Tests', 'Native', p): exes[p] for p in exes}
        runs = os.path.join(tree, 'Tests', 'Native', 'retail_')
        cmd = [tree_programs.get(a, a) for a in cmd]
        if not any(a in exes.values() for a in cmd):
            return 'error: %s does not run %s' % (test, ', '.join(sorted(exes))), ''
        cmd = [os.path.join(d, 'run-' + test) if a.startswith(runs) else a for a in cmd]
        log = os.path.join(d, test + '.log')
        rc = run(cmd, log, timeout, cwd=cwd, env=env)
        with open(log, errors='replace') as f:
            body = f.read()
        if rc == skip:
            return 'error: %s skipped (exit %s)' % (test, rc), ''
        m = fail.search(body)
        if rc != 0 or m:
            first = body[m.start():].split('\n', 1)[0][:150] if m else ('exit %s' % rc)
            for e in exes.values():
                if os.path.exists(e) and os.path.getsize(e) > 100 * 1024 * 1024:
                    os.remove(e)	# (a sanitizer engine: 650 MB)
            return 'killed', '%s: %s' % (test, first)
    for e in exes.values():
        if os.path.exists(e) and os.path.getsize(e) > 100 * 1024 * 1024:
            os.remove(e)
    return 'survived', ''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tree', default=os.path.join(REPO, 'build', 'b42-asan'))
    ap.add_argument('--out', default=os.path.join(REPO, 'build', 'movie-mutants'))
    ap.add_argument('-j', type=int, default=3)
    ap.add_argument('--only', default='')
    ap.add_argument('--engine', action='store_true')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    tree = os.path.abspath(a.tree)
    if a.check:
        bad = 0
        for name, unit, edits, _, _, _ in MUTANTS:
            text = open(os.path.join(DEV, unit)).read()
            for old, _, count in edits:
                n = text.count(old)
                if n != count:
                    print('%s: %s: the pattern occurs %d times, not %d' % (name, unit, n, count))
                    bad += 1
        names = [m[0] for m in MUTANTS]
        dup = sorted({n for n in names if names.count(n) > 1})
        if dup:
            print('duplicate names: ' + ' '.join(dup))
        print('movie_mutants: %d mutants, %d pattern(s) wrong' % (len(MUTANTS), bad + len(dup)))
        return 1 if bad or dup else 0
    if a.list:
        for name, unit, _, expect, why, tests in MUTANTS:
            print('%-24s %-40s %-7s %s [%s]' % (name, unit, expect, why, ', '.join(tests)))
        return 0
    only = set(x for x in a.only.split(',') if x)
    chosen = [m for m in MUTANTS if (not only or m[0] in only) and (a.engine or m[1] not in ENGINE_UNITS)]
    units = sorted({m[1] for m in chosen})
    programs = sorted({p for u in units for p in PROGRAMS[u]})
    subprocess.run(['ninja', '-C', tree, '-j%d' % max(1, a.j * 2)] + programs, check=True, capture_output=True)
    info = {p: commands(tree, p) for p in programs}
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    # The unmutated copies first: each unit with the tests its mutants run.
    jobs = []
    for unit in units:
        tests = sorted({t for m in chosen if m[1] == unit for t in m[5]})
        jobs.append(('unmutated-' + os.path.basename(unit).split('.')[0], unit, [], 'pass', 'the copy as it is', tests))
    jobs += chosen
    with concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        results = list(pool.map(lambda m: (m, build_and_run(m[0], m[1], m[2], m[5], tree, info, a.out)), jobs))
    bad = 0
    print('| Mutant | Unit | Expected | Result | First failure |')
    print('| --- | --- | --- | --- | --- |')
    for (name, unit, _, expect, why, _), (verdict, first) in results:
        ok = (expect == 'pass' and verdict == 'survived') or (expect == 'killed' and verdict == 'killed') or (expect == 'none' and verdict == 'survived')
        bad += not ok
        shown = 'passes' if expect == 'pass' and verdict == 'survived' else verdict
        print('| %s | %s | %s | %s%s | %s |' % (name, os.path.basename(unit), expect, shown, '' if ok else ' **UNEXPECTED**', first.replace('|', '/')))
    print('%d mutant(s), %d unexpected' % (len(chosen), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
