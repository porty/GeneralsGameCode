# Handoff: 64-bit / Linux / macOS port (branch `port/64bit-review-fixes`)

Written 2026-11-07 so work can continue on a larger machine. Read this first,
then `headless-milestone.md` (long; the batch records), `platform-status.md`
(what is verified vs. only compiled), `native-compile-coverage.md` and
`renderer-strategy.md`.

## Goal

64-bit builds of Generals / Zero Hour first, then Linux and macOS (x86_64 and
arm64), without breaking the existing Windows 32-bit builds (VC6, MSVC,
MinGW). The Windows build stays the reference: every change to shared engine
code has to leave Windows behavior and symbol sets identical.

## Getting the work onto the new machine

- The branch `port/64bit-review-fixes` has about 130 commits on top of `main`
  and has **never been pushed**. `main` is untouched. Nothing here has run on
  hosted CI (no runners were set up).
- Move it with a push to your fork, or `git bundle create port.bundle main..port/64bit-review-fixes`
  and `git fetch port.bundle port/64bit-review-fixes:port/64bit-review-fixes`.
- `origin` is TheSuperHackers/GeneralsGameCode. The branch has already merged
  `origin/main` (as of the start of batch 1); expect new upstream commits,
  especially around `GameMemory.cpp`, which was reconciled with upstream
  e2a1216b1.

## Where it stands

- Production `GameEngine::init` runs natively on Linux x86_64 over synthetic
  data: 46 subsystems come up, three `GameEngine::update` frames run, and
  `GameLogic::startNewGame` loads a generated map (heights, objects,
  waypoints, sides, players), spawns a vehicle and runs 30 frames.
- The whole engine library links natively with 19 unresolved symbols
  (renderer / device / WinMain only; none engine-internal), supplied by a
  null device layer that currently lives under `Tests/Native/Headless/device/`.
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
- Retail data: no retail `.big` archives or Windows-recorded replays were
  available, so nothing has been run over real game data. The vanilla
  Generals tree was not exercised.
- Anything that needs a renderer, audio device, input, window or network peer.

## Open items from reviews

- **Batch 12 has had no independent review.** Batches 1-11 were each reviewed
  by a read-only review agent. Do a fresh review of `git log 002aa0ede^..HEAD`.
- Known and deliberately deferred: the headless device layer should move out
  of `Tests/` into a supported library; terrain height arithmetic exists twice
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

## Build and test

```
cmake --preset linux-amd64-experimental
cmake --build --preset linux-amd64-experimental --parallel N --target native_tests
ctest --test-dir build/linux-amd64-experimental -R '^native_'
```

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

1. Push or bundle the branch; build and run the full suite on the new machine
   across the presets, including TSan and -O2.
2. Get retail Zero Hour data and a Windows-recorded `.rep` onto the machine;
   run the replay natively and compare per-frame CRCs with the Windows build.
   This is the strongest correctness check available for lockstep determinism
   (RandomValue and XferCRC already match the originals; the rest of the
   simulation is unproven natively).
3. Review batch 12 (fresh read-only review, ideally with TSan and a Windows
   symbol-set diff), then fix what it finds.
4. Move the headless device layer out of `Tests/`; delete the duplicated
   terrain height code.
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
