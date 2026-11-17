# Handoff: 64-bit / Linux / macOS port (branch `port/64bit-review-fixes`)

Written 2026-11-07 so work can continue on a larger machine; updated
2026-11-08 (batch 15), 2026-11-17 (phase 1 devices) and 2026-11-18 (their
review fixes, branch `t3/sdl3-openal-device-behavior`). Read this first,
then `headless-milestone.md` (long; the batch records), `platform-status.md`
(what is verified vs. only compiled), `native-compile-coverage.md` and
`renderer-strategy.md`.

## Goal

64-bit builds of Generals / Zero Hour first, then Linux and macOS (x86_64 and
arm64), without breaking the existing Windows 32-bit builds (VC6, MSVC,
MinGW). The Windows build stays the reference: every change to shared engine
code has to leave Windows behavior and symbol sets identical.

## Getting the work onto the new machine

- The branch `port/64bit-review-fixes` has well over 200 commits on top of `main`
  and has **never been pushed**. The local `main` is not upstream's: it points
  at an early commit of this port (an ancestor of the branch, 50 commits past
  `origin/main` on 2026-11-07), so compare with `origin/main`, not `main`, to
  see the port's whole change. Nothing here has run on
  hosted CI (no runners were set up).
- Move it with a push to your fork, or `git bundle create port.bundle main..port/64bit-review-fixes`
  and `git fetch port.bundle port/64bit-review-fixes:port/64bit-review-fixes`.
- `origin` is TheSuperHackers/GeneralsGameCode. The branch has already merged
  `origin/main` (as of the start of batch 1); expect new upstream commits,
  especially around `GameMemory.cpp`, which was reconciled with upstream
  e2a1216b1.

## Where it stands

- Phase 1 devices (2026-11-17, review fixes 2026-11-18): the SDL3 window,
  keyboard and mouse and the OpenAL Soft audio manager (still behind
  `RTS_BUILD_SDL3_DEVICE` / `RTS_BUILD_OPENAL_AUDIO`, off by default; the
  audio also needs libmpg123) follow the Win32 and Miles devices' code case
  by case: key mapping (all KeyDefs.h keys but KEY_KANJI), WndProc's
  focus/close/resize handling, Win32Mouse's cursor and capture rules,
  committed text as GWM_IME_CHAR; 2D/3D samples, music and speech streams
  (with a refill thread), the sample cache, volume categories, pause, fade,
  after MilesAudioManager. What is verified is the engine side under SDL's
  dummy video driver and OpenAL Soft's loopback and null backends
  (`native_sdl3_input`, `native_openal_audio`, `native_openal_audio_threads`
  under TSan), and over the retail audio: every file the Zero Hour and
  Generals audio INI name decodes, and getFileLengthMS answers exactly what
  the retail mss32.dll answers for every one of them (measured under Wine:
  `headless-milestone.md`, "Miles' file lengths, measured"). The mixed output
  was never compared with Miles', and no real display, input device, sound
  card or input method was used. No client uses these devices yet.
  **Blocker for the video phase:** FFmpegVideoPlayer (under `RTS_USE_OPENAL`,
  defined by no build yet) dereferences `TheAudio->getHandleForBink()` as an
  `OpenALAudioStream`; OpenALAudioManager returns null. Known in Windows code,
  not changed: MilesAudioManager's sample cache reads AudioEventInfo pointers
  that reset() can have deleted (fixed in the OpenAL device). See
  `headless-milestone.md`, "Phase 1 devices" and "Phase 1 devices: review
  fixes".

- Batch 18 (2026-11-08): on Linux the driver runs the engine under bwrap
  with the file system read-only except --root (verified before each run;
  `native_headless_isolation`); the path guards (now also by identity, with a
  pinned run directory and descriptor-based cleanup) are advisory. Without
  bwrap, and on macOS, the guards are all there is.

- Batch 17 (2026-11-08): the replays' recorded CRCs used as an oracle. Zero
  Hour: this install's INI data and AI/multiplayer scripts equal the
  recording clients' (INI CRC and the VC6 EXE CRC recomputed from the scripts
  match the headers of 9 of 10 replays), so the working hypothesis is that the
  remaining difference is code (the headers do not cover the W3D archives);
  uninitialized stack reads, MSVCRT-style acos/asin/pow and sqrt rounding were
  tried and did not change the checked CRC (which does not exclude them).
  Generals' replays are 1.07 clients (the INI CRC difference says nothing
  about logic) and fail at the same first check (corrected in batch 20). See
  `headless-milestone.md`, "Batch 17" and "Batch 20".

- Batch 16 (2026-11-08): the batch 15 review findings fixed: the driver's
  `--run` and ROOT guards (forged environments, links behind `..`, the
  account's home rather than $HOME, `/`, any Steam library), the native x87
  emulations' exponent range and out-of-range results, and a named switch
  (`RTS_EMULATE_RETAIL_UNINITIALIZED`) for the retail uninitialized-variable
  emulation. The Windows replays' first mismatch is unchanged.

- Batch 15 (2026-11-08): the Windows replays' first-CRC desync was run down
  against a MinGW i686 x87 reference build of this tree under Wine (per-frame
  CRC logs). Two causes fixed natively: the map's bridges were not created
  headless, and glibc's float math functions differ from VC6's
  `(float)f((double)x)` (Lib/Trig, WWMath wrappers and tables). Native and
  reference agreed on every frame up to the first CRC check of one replay
  (compared before 00fa6473f: native now takes the VC6 value of
  onUnitProduced's uninitialized variable, the MinGW reference does not
  unless built with -DRTS_EMULATE_RETAIL_UNINITIALIZED=1, so they agree only
  until an AI unit reaches onUnitProduced), but all 16 Windows replays still
  mismatch there (frames 112, 113, 166): the remaining cause is common to both
  GCC `-headless` builds (candidates in
  `headless-milestone.md`, "Batch 15"). Also: the batch 14 and 15 review
  findings (retail-install guards, environment paths, `--run`, asset
  baselines, the model-draw progression, the bridge section search).

- Batch 14 (2026-11-07): the review findings on batch 13 are fixed (driver
  safety around the retail install, Windows symbol/text restored for the
  veterancy functions and the registry string, NaN conversion now `_ftol`'s
  documented result). Logic reads W3D model bones natively (WW3D2's hierarchy
  code plus a headless W3DModelDraw): KNOWN GAP 124 -> 0 (Zero Hour) and 683 ->
  0 (Generals) over a skirmish to the end. The device layer is a library
  (`Core/GameEngineDevice/HeadlessDevice`). Retail coverage: five maps/seeds,
  AI against AI, determinism and replay checks, and the 16 Windows replays of
  the `GeneralsReplays` submodule played to their ends (all mismatch natively
  at the first CRC check; batch 15 found two of the causes). SDL3 window/input and
  OpenAL Soft audio skeletons behind `RTS_BUILD_SDL3_DEVICE` /
  `RTS_BUILD_OPENAL_AUDIO`. See `headless-milestone.md`, "Batch 14".

- Batch 13 (2026-11-07, 32-core machine, retail data available): the
  headless engine runs over the **retail Steam installs** of Zero Hour and
  vanilla Generals: BIG archives mounted, `GameEngine::init`, shell map, a
  Tournament Desert skirmish against a brutal AI to its end, replay recorded
  and played back with per-CRC checks, logic CRCs identical across GCC/Clang,
  debug/optimized and ASan builds. Name key IDs and the retail INI CRC
  checkpoint match the retail clients. Every vanilla Generals engine unit now
  compiles natively and `native_headless_engine_generals` exists. See
  `headless-milestone.md`, "Batch 13", for the fixes (veterancy bit 31 on
  64-bit, name keys, NaN conversion, null allocator at exit, ...).
  (Superseded: Windows replays came with the `GeneralsReplays` submodule in
  batch 14, and the bones load natively since then.)

- Production `GameEngine::init` runs natively on Linux x86_64 over synthetic
  data: 46 subsystems come up, three `GameEngine::update` frames run, and
  `GameLogic::startNewGame` loads a generated map (heights, objects,
  waypoints, sides, players), spawns a vehicle and runs 30 frames.
- The whole engine library links natively with 19 unresolved symbols
  (renderer / device / WinMain only; none engine-internal), supplied by the
  headless device layer (`Core/GameEngineDevice/Source/HeadlessDevice`, since
  batch 14; `HeadlessDevice.cmake`).
- Compile coverage (Zero Hour): 692 of 801 units compile natively. The 109
  failures are all `z_ww3d2` stopping at `<d3d8.h>`. The device layers and
  WinMain (122 units) are counted separately and do not compile natively yet.
- `ctest -R '^native_'`: batch 12 reported 58 of 58 under GCC ASan+UBSan, Clang
  ASan+UBSan (no PCH) and a real -O2 build, but those runs used hand-set
  sanitizer options: through the presets (`ctest --preset linux-amd64-asan`,
  which then set `strict_init_order=1`) 23 tests failed on an init-order
  report in AudioEventRTS. Fixed on 2026-11-07 (see `headless-milestone.md`,
  "Retail data"); the presets now run 59 of 59 under GCC 16 and Clang ASan+UBSan.
  TSan (thread label) was clean in 1,240 runs in batch 12.
- Wine/MinGW-i686 reference fixtures (`Tests/Native/Reference/reference.sh`)
  confirm byte-identical XferCRC, RandomValue, wide-char wire, QuotedPrintable
  and Unicode output against the original EA code.

## What has NOT been verified (be honest about this)

- Anything on macOS or Linux arm64 beyond header probes and cross-compiles
  (the macOS fixes were made by inspection; `_NSGetArgv`, `CLOCK_MONOTONIC`
  fallback, no-`LINK_GROUP` path, libc++ float `from_chars` fallback have never
  been compiled on a Mac). The CI jobs in `.github/workflows/linux-foundation.yml`
  have never run.
- VC6 and MSVC builds, a full MinGW link, any Windows run. Windows safety was
  checked by MinGW i686 `-fsyntax-only` and `-E` comparisons against the
  pre-change tree, plus reasoning about VC6.
- Retail data: run over the Steam installs on Linux x86-64 only. The 16
  Windows-recorded replays (VC6 retail clients) all mismatch at their first
  CRC check; frames 0-111 of one replay agree with a MinGW x87 reference
  build, which is GCC under Wine, not VC6. No VC6 build was run.
- Anything that needs a renderer, a real audio device, real input, a real
  window or a network peer. The SDL3 and OpenAL devices ran only under SDL's
  dummy video driver and OpenAL Soft's loopback and null backends; no real
  display, keyboard, mouse, sound card or input method was used, and no
  client entry point drives them.

## Open items from reviews

- Batches 12 and 13 were reviewed (findings fixed in batches 13 and 14).
- `native_headless_main_multi_instance` fails in a debug build with the game
  allocator (no preset): the launcher takes an instance before main there.
- Known and deliberately deferred: terrain height arithmetic exists twice
  (renderer and headless terrain logic); `WideChar` is 4 bytes natively and
  crosses replay / network / Xfer via `WideCharWire.h` as UTF-16, but
  `DataChunk`, `LanguageFilter`, wide `File` methods and GameSpy text were not
  all converted (see `headless-milestone.md`); memory-pool sizes were tuned
  for 32-bit object sizes and need re-measuring on real data; INI integers of
  2^32 or more and bit names past 31 are now rejected on every non-VC6
  compiler including MSVC (intentional, documented).
- Reference `.txt` files for wide-char wire and QuotedPrintable test the new
  code's Windows branch / upstream's earlier code, not the original EA drop
  (provenance headers say so).
- Native `-headless` skips the real W3D classes that Windows `-headless`
  still constructs (W3DDisplay, W3DTerrainVisual, ...); nulls replace them.
- Batches 14, 15 and the batch 15 follow-ups were reviewed (Astra, Fable)
  and their findings fixed in batches 15 and 16; batch 16 itself
  (`git log 50a0ef7f6..HEAD`) has not been reviewed. The headless W3DModelDraw is a port of
  W3DModelDraw's logic part, not shared code: `native_headless_model_draw_
  upstream` fails when a ported W3DModelDraw.cpp function changes upstream,
  and `native_headless_map` tests the port's behaviour on synthetic models.
- Retail-compatible pathfinding reads freed memory in Pathfinder::moveAllies
  (upstream fixes it only without RETAIL_COMPATIBLE_PATHFINDING); ASan reports
  it in one Windows replay, so the Windows replay tests are not run in ASan
  builds.

## Build and test

```
cmake --preset linux-amd64-experimental
cmake --build --preset linux-amd64-experimental --parallel N --target native_tests
ctest --test-dir build/linux-amd64-experimental -R '^native_'
```

The matrix of record also enables Generals and the phase 1 devices (the
presets leave them off; the devices need the SDL3, OpenAL Soft and libmpg123
development packages): `cmake --preset P -DRTS_BUILD_GENERALS=ON
-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON`. Note that `cmake --preset` alone
resets `RTS_BUILD_GENERALS` to the preset's OFF.

Other presets: `linux-amd64-asan`, `linux-amd64-clang-asan`,
`linux-amd64-tsan`, `linux-amd64-release` (a genuine -O2 build),
`linux-arm64-experimental`, `macos-arm64-experimental` and
`macos-x86_64-experimental` (never run), `mingw-w64-i686*`, `vc6*`.
Standalone suites: `Tests/Memory`, `Tests/Unicode`, `Tests/LZHL`.
Wine references: `sh Tests/Native/Reference/reference.sh <scratch-dir>`
(needs MinGW i686 and Wine). Progress metric for engine porting:
`native_engine_compile_coverage` -> `docs/native-compile-coverage.md`.
Link health: `native_engine_link_check` (a ctest) and
`native_engine_link_diagnostic`.

The old machine had 2 cores and 15 GB, so builds were slow; with more cores
the sanitizer matrix is much cheaper to run in full.

## Decision already made: renderer

Chosen direction: **a new backend interface** (option (d) in
`renderer-strategy.md`): finish upstream's `Renderer` seam over the whole
`DX8Wrapper` API and the roughly 220 raw device uses in 30 files, then add a
backend (SDL3 GPU, bgfx, or Vulkan plus Metal). The Windows build keeps the
DX8 backend as the reference. Note that `renderer-strategy.md`'s own
recommendation leaned on DXVK-native first for quicker pixels; that is
**not** the chosen path, but its measurements (190 wrapper methods, 16
assembly shaders, device code sizes, audio / video / window / input effort
estimates) are still the best starting scope. Reasonable ordering:

1. Phase 0: finish the headless target (move the device layer into
   `GameEngineDevice/HeadlessDevice` or similar; retail data; replay CRC
   comparison against Windows; see below).
2. Phase 1: platform layer, renderer independent: SDL3 window and input,
   an OpenAL Soft or miniaudio audio manager, the FFmpeg video device;
   each tested next to the existing Windows devices first.
3. Phase 2: extend the `Renderer` interface incrementally (each step must be
   a no-cost, upstreamable change on Windows), then the first backend.

## Suggested next steps

Phase 1 devices update (2026-11-18, after the review fixes): (1) if scripted
maps that wait on speech matter, answer Miles' lengths in the native
headless layer (OpenALAudioDecoder::getMilesLengthMS works without a device;
batch 23 showed the Windows replays' first check does not depend on it);
(2) a native client entry point (WinMain's role) creating SDL3Window,
SDL3Keyboard/Mouse and OpenALAudioManager, then a run with a real display,
sound card and an input method; (3) the game's .ANI cursors as SDL cursors;
(4) samples' portions and loops still start up to a frame late (completion is
polled in update; streams have a refill thread); (5) FFmpeg video, after
agreeing a movie audio stream with the OpenAL device (the Bink handle blocker
above); (6) the same AudioEventInfo-pointer fix for MilesAudioManager's cache,
upstream; (7) a constexpr FastCriticalSectionClass constructor (mutex.h,
non-VC6 branch) so Clang's strict init-order checking can be used on
engine-linked tests.

Batch 15 update: the first-CRC desync is narrowed to what both GCC
`-headless` builds share. Next: (1) a per-frame CRC log from a VC6 build (or
VC6 under Wine) for one replay, to name the first differing frame and
object; (2) without one, test the candidates one at a time in the x87
reference: drive W3DModelDraw::doDrawModule from the logic time as the
recording client's rendering did, VC6-ordered `std::sort` ties and hash_map
order, INI float parsing, MSVCRT's `_CIacos`/`_CIasin`/`_CIpow`/`_CIfmod`;
(3) save/load over retail data; (4) phase 1 proper.

Batch 14 update: bones load natively and the device layer is a library;
new first items: find why Windows replays mismatch in their first 100
frames (a MinGW or MSVC Windows build of this tree under Wine, recording a
replay, is the cleanest reference), a review of batch 14, save/load over
retail data, then phase 1 proper (wire SDL3/OpenAL into a native client,
FFmpeg video).

Batch 13 update: 1 is done on this machine (all presets run), 2 is done except
the Windows replay (none available; record one with a non-VC6 Windows build of
this tree once projectile bones load natively), 3 is done. New first items:
projectile launch bones without the renderer; more retail coverage (maps,
seeds, AI vs AI, campaign, save/load); review batch 13.


1. Push or bundle the branch; build and run the full suite on the new machine
   across the presets, including TSan and -O2.
2. Get retail Zero Hour data and a Windows-recorded `.rep` onto the machine;
   run the replay natively and compare per-frame CRCs with the Windows build.
   This is the strongest correctness check available for lockstep determinism
   (RandomValue and XferCRC already match the originals; the rest of the
   simulation is unproven natively).
3. Review batch 12 (fresh read-only review, ideally with TSan and a Windows
   symbol-set diff), then fix what it finds.
4. Delete the duplicated terrain height code (the device layer moved out of
   `Tests/` in batch 14).
5. Actually run the macOS and arm64 jobs (or a Mac / arm64 box) and fix what
   breaks; expect compile errors first, then runtime ones.
6. Start the phase 1 platform layer, then the `Renderer` interface work.

## How the work was run (so it can be continued the same way)

Work proceeded in numbered batches, each one an agent with a written brief
and each ending with updated docs. Every batch: commit after each finished
item, run `ctest -R '^native_'` under GCC and Clang with sanitizers,
`-fsyntax-only` and `-E` comparisons with MinGW i686 on touched
Windows-visible files, and say plainly what was not verified. Every second
batch or so a separate read-only review caught real problems the builder
missed (arm64 timer faults, thread use-after-free, missing macOS headers,
tests that enforced nothing). Keep that separation. The `-E` comparison
against the pre-change tree is the main protection for Windows behavior.
