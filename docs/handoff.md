# Handoff: 64-bit / Linux / macOS port (branch `port/64bit-review-fixes`)

Written 2026-11-07 so work could continue on a larger machine; refreshed
2026-11-18 after batch 24, the merges of batches 25 (the CRC oracle) and 26
(the SDL3/OpenAL phase 1 devices), which were written on side branches in
parallel with batches 23-24, batch 27 (the review fixes for those), batch 28
(the renderer backend interface, on the side branch
`t3/renderer-backend-design`), batch 29 (its review fixes, same branch,
merged), batch 30 (the review fixes for batch 29, on this branch),
batch 31 (the review fixes for batch 30, on this branch) and batch 32 (the
review fixes for batch 31, on this branch), batch 33 (the native D3D8
compatibility shim, phase 3b stage 1, on the side branch
`t3/native-d3d8-compat-shim` from 06e25d135) and batch 34 (the merge of
batch 32 into that branch and the review fixes for batch 33, same branch,
merged into this one at 2ef93f43c), batch 34b (the review fixes for
batch 34, on this branch), batch 35 (phase 3b stage 2: the renderer linked
natively and the real DX8Wrapper run over the shim, on the side branch
`t3/link-ww3d2-native-render` from 2ef93f43c) and batch 35b (its review
fixes, same branch); batches 35 and 35b were merged into this branch after
34b (2026-11-19), batch 36 (the OpenGL 3.3 core backend, phase 3c, on
the side branch `t3/opengl-render-backend` from 195da1226, written in
parallel with 35/35b) and batch 36b (that branch: this branch's tip at
c897d0933 merged into it, then the batch 36 review fixes; merged into
this one at 6f45ee534), batch 36c (the review fixes for 36b, on a worktree
from 6f45ee534) and batch 37 (the engine's rendering path on the GL device
in an SDL3 window, on the side branch `t3/engine-gl-window-render` from
6f45ee534), written in parallel and both merged into this branch
afterwards (36c first, then 37 with `git merge --no-ff`; not pushed), and
batch 37b (the review fixes for batch 37, on the worktree branch
`t3/w3d-frame-review-fixes` from 09b2adfb3; not pushed, not merged), and
batch 38 (an interactive native client: input, the game's cursors, the
Generals client, the executables and the main menu, on the worktree branch
`t3/native-interactive-client` from 73e299244, 37b's tip; not pushed, not
merged; reviewed by Fable 5.2 and Astra), and batch 38b (the review fixes
for batch 38, on the worktree branch `t3/native-client-review-fixes` from
11a483d8a, 38's tip; merged into this branch at 7ec345836, not reviewed),
and batch 39 (from the menus into a match: the Generals skirmish crash, the
fatal-signal report, Arial's metrics for the shim's text, on the worktree
branch `t3/native-skirmish-crash-fixes` from 11a483d8a with this branch at
7ec345836 merged in; merged into this branch at 9e42c4218; reviewed by
Fable 5.2, Astra's review running, its fixes not yet made),
and batch 40 (the headless engine against the W3D engine: the ground
flattened under a new structure, debris animations and the logic's random
numbers, every Windows replay's CRCs equal in both engines; on the worktree
branch `t3/headless-terrain-height-sync` from 9e42c4218; merged into this
branch at ed36269be), and batch 39b (the review fixes for batch 39, Fable
5.2's and Astra's findings: the match test deterministic and proving its
actions, the fatal-signal report, the shim's GDI limits, wide-character
width fixes as native shadows; on the worktree branch
`t3/fix-headless-match-reviews` from ed36269be; merged into this branch at
74ae16ceb, pushed to the remote `me`; reviewed by Fable 5.2 and Astra, whose
findings batch 39c fixed on `t3/fix-39b-reviews`, merged at 21d6da6d3), and
batch 41 (TrueType text behind the shim's GDI calls with Arial or the
Liberation fonts found at run time, the native detail level, the arrow-key
check made load-independent; on the worktree branch
`t3/truetype-font-rasterization` from 74ae16ceb), with batch 41b (its review
fixes by Fable 5.2 and Astra, on `t3/fix-41-reviews`), merged into this
branch, and batch 41c (the review fixes for 41b, on `t3/fix-41b-reviews`; not merged),
and batch 45 (Linux arm64: built, tested under qemu-user, replays' CRCs
equal to x86-64's frame by frame; on `t3/linux-arm64-port-replay-crcs` from
dd7c46d11; merged with its review fixes, batch 45b, on
`t3/fix-45-reviews` from 32e8a4396; see "Batch 45: Linux arm64" and "Batch
45b" below). Read
this first, then `headless-milestone.md`
(long; the batch records, newest last), `platform-status.md` (what is
verified vs. only compiled; its tables were last brought up to date in batch
13, apart from batch 26's device rows), `native-compile-coverage.md` and
`renderer-strategy.md`.

## Goal

64-bit builds of Generals / Zero Hour first, then Linux and macOS (x86_64 and
arm64), without breaking the existing Windows 32-bit builds (VC6, MSVC,
MinGW). The Windows build stays the reference: every change to shared engine
code has to leave Windows behavior and symbol sets identical.

## Getting the work onto another machine

- The branch `port/64bit-review-fixes` is several hundred commits ahead of
  `origin/main` and has **never been pushed**: `git rev-list --count
  origin/main..port/64bit-review-fixes` gives the count (add `--first-parent`
  for the branch's own line without the merged side branches; 319 and 293 at
  07e0d8ee4, before batch 27). The local `main` is not
  upstream's: it points at an early commit of this port (an ancestor of the
  branch), so compare with `origin/main`, not `main`, to see the port's whole
  change. Nothing here has run on hosted CI (no runners were set up).
- Move it with a push to your fork, or `git bundle create port.bundle origin/main..port/64bit-review-fixes`
  and `git fetch port.bundle port/64bit-review-fixes:port/64bit-review-fixes`.
- `origin` is TheSuperHackers/GeneralsGameCode. The branch merged `origin/main`
  at the start of batch 1; expect new upstream commits, especially around
  `GameMemory.cpp`, which was reconciled with upstream e2a1216b1.
- Other agents may work in separate git worktrees of the same repository
  (`git worktree list`); only one checkout should move this branch.

## Where it stands (2026-11-19)

The headless engine (Zero Hour and vanilla Generals) runs natively on Linux
x86_64 over synthetic data and over the **retail Steam installs**: init, the
shell map, skirmishes against the AI to their end, replays recorded and played
back with per-CRC checks, logic CRCs identical across GCC/Clang,
debug/optimized and sanitizer builds. Model bones load natively (WW3D2's
hierarchy code and a headless W3DModelDraw); the device layer is a library
(`Core/GameEngineDevice/HeadlessDevice`).

CRC compatibility with Windows, the open problem of the paragraphs below, is
reached: since batch 54 all 16 Windows recordings play to their ends natively
with every recorded CRC ("Batch 54", near the end). What follows is history.
Where it says that a VC6 build of this source mismatches the recordings too, that
was under Wine, whose `acos`, `asin` and `pow` are not Windows'. Before
batch 44, all 16 Windows-recorded
replays of the `GeneralsReplays` submodule (VC6 retail clients) mismatched
natively at their first CRC check (the CRC of frame 100: first mismatch
reported at frame 112 for 14 of them, 113 for the Zero Hour Golden replay, 166
for the Generals 1v1v1v1v1v1 one). Those frames are each replay's first
recorded check itself (MSG_LOGIC_CRC at 111, 112, 165, plus one): a mismatch
can only be seen when a check runs, so the committed first-mismatch
baselines (`Tests/Native/retail_windows_replays_<game>.txt`) cannot fire on
these replays. What does guard the simulation before the first check: the
native CRCs of frames 0, 100 and 200 of every replay are pinned
(`retail_windows_replays_<game>_crcs.txt`, batch 24; identical in GCC and
Clang, debug and -O2 builds); any change fails the Windows replay tests, and
a deliberate one means copying the observed file the test writes over the
pins (see `Tests/Native/retail_crc_pins.sh`). A MinGW i686 x87 reference
build of this tree under Wine (`RTS_REFERENCE_X87`, cmake/reference-x87.cmake)
mismatches the recordings at the same checks, and native and reference agree
on every per-frame log of two replays (366648 and the 2v2 Derky one) through
frame 111, object CRCs compared at the checkpoints 0 and 100. Since batch 23
the reference runs the x87 instructions themselves where native emulates them
(the inverse square root, fistp, fsin/fcos/fptan/fpatan/fsqrt with unrounded
results), so that agreement covers those emulations too; what both GCC builds
still share is the C++ code, GCC's code generation (not VC6's register
allocation and spills), libstdc++/MinGW's CRT instead of VC6's (sort and hash
orders, `_CIacos`/`_CIasin`/`_CIpow`/`_CIfmod`, modelled only), and the
headless device layer. Excluded as causes so far (for this data): INI float
parsing (batch 21: no token within 2^-40 of a float tie), production timing,
Lib/Trig Sqrt and acos in 366648 (batch 21 sensitivity probes); the
map-load terrain-alignment path was audited without a finding (batch 22).
Batch 25 added a native dump of the words of a logic CRC
(`RTS_CRC_DUMP_PREFIX`/`RTS_CRC_DUMP_FRAME`, `Common/CRCWordDump.h`; its
files are created new, never through a link, since batch 27), the
recorded CRC of each replay check (`RTS_REPLAY_CRC_LOG=1`) and
`Tests/Native/tools/crc_oracle.c`, which runs a dump backwards from the
recorded CRC to test hypotheses: for all 16 replays the recorded frame-100
CRC is not explained by one slightly-off word, by the logic random seed alone
or by one object's position within 30 ulps. Also excluded there: uninitialized
reads on the logic paths of two replays to frame 112 (a Clang
MemorySanitizer run, local), heap misuse there (ASan), VC6 for-scope, hash_map
order, sort ties, the port's own diff against upstream (by `-E -P`, not a
token-level review), and audio lengths and music completion before the first
check. See `headless-milestone.md`, batches 15-25. Batch 40 excluded the
headless device layer: `native_w3d_engine` (the real W3D device: terrain
visual and heights, model bones, draw modules) computes exactly the
headless engine's CRCs for all 16 replays, from frame 0 to each replay's
end (7975 CRCs), first mismatch included, after two headless differences
were fixed (the ground under a new structure was not flattened; a debris
animation pick drew one logic random number fewer). The fixes changed the
frame-100/200 pins of two replays, not any first mismatch
(`headless-milestone.md`, batch 40).

Safety around the retail installs (read-only, never written): on Linux the
driver runs the engine under bwrap with the file system read-only except
--root, verified before each run against a directory of the driver's own
(batch 23); the path and identity guards are advisory. What bwrap does not
cover: a file inside --root that is a hard link to one outside it (same
file system) is writable through the writable mount; the engine cannot make
one inside the box (EXDEV), so only links planted in --root before a run
matter, and since batch 27 the engine outputs named from outside the run
directory (the CRC dump, the debug options' directories) are created new or
refused when they hold a link. Without bwrap the
retail tests skip (77) unless `RTS_HEADLESS_ISOLATION=off`; on macOS the
guards are all there is. The x87 comparison script (batch 24) probes its
bwrap wrapper before any Wine tool runs, pins its run directory by
descriptor and does everything that writes (setup, Wine, the native engine,
cleanup) under bwrap with only that directory writable (`--bind-fd`), HOME
and XDG inside it; its remaining path-based writes are creating the run and
probe directories in WORK. Before batch 23, Wine runs on Nov 7-8 wrote
replays, maps and CRCAfter*Maps.dat into ~/Documents/Command and Conquer
Generals [Zero Hour] Data/, which were left in place.

Phase 1 devices (batch 26): the SDL3 window, keyboard and mouse and the
OpenAL Soft audio manager (still behind `RTS_BUILD_SDL3_DEVICE` /
`RTS_BUILD_OPENAL_AUDIO`, off by default; the audio also needs libmpg123)
follow the Win32 and Miles devices' code case by case: key mapping (all
KeyDefs.h keys but KEY_KANJI), WndProc's focus/close/resize handling,
Win32Mouse's cursor and capture rules, committed text as GWM_IME_CHAR;
2D/3D samples, music and speech streams (with a refill thread), the sample
cache, volume categories, pause, fade, after MilesAudioManager. What is
verified is the engine side under SDL's dummy video driver and OpenAL Soft's
loopback and null backends (`native_sdl3_input`, `native_openal_audio`,
`native_openal_audio_threads` under TSan), and over the retail audio
(`native_retail_{zh,generals}_audio`): every file the Zero Hour and Generals
audio INI name decodes, and getFileLengthMS answers exactly what the retail
mss32.dll answers for every one of them (measured under Wine; the table is
`Tests/Native/Data/miles_lengths.tsv`, the rules in `headless-milestone.md`,
"Miles' file lengths, measured": Zero Hour 6423 files and Generals 4810, all
equal, none missing). The native headless layer still answers 0 for lengths
(batch 25: no replay asks before its first check). No client uses these
devices yet. The video phase's blocker (getHandleForBink null) is gone: batch
42's native video player (`RTS_BUILD_FFMPEG_VIDEO`, branch `t3/native-movies`)
plays the retail Bink movies with their sound on OpenAL channels
(`headless-milestone.md`, batch 42; its review fixes, batch 42b on `t3/fix-42-reviews`, not merged). Known in Windows code, not changed: MilesAudioManager's sample
cache reads AudioEventInfo pointers that reset() can have deleted (fixed in
the OpenAL device).

Renderer, phase 3a (batch 28): the backend seam is the set of Direct3D 8
device calls the engine makes, not the `DX8Wrapper` API
([renderer-backend-design.md](renderer-backend-design.md): measurements,
seam, interface, fixed-function emulation list, OpenGL 3.3 core recommended
as the first real backend, the first wiring step and its risks).
`rb::Device`, a command-stream `Recorder` and an offscreen deterministic
software reference backend live in `Core/Libraries/Source/RenderBackend`
behind `RTS_BUILD_RENDER_BACKEND` (off by default; new files only), tested
over synthetic scenes, against MinGW's `<d3d8.h>` and over a retail W3D
model with its DXT5 texture. Nothing renders through it yet. Batch 29 fixed
the review's twelve findings (D3D8 rules for pretransformed vertices,
lighting without normals and fog; argument validation; the recorder's
copies of buffers and state; no transcendental libm behind the pins; the
SDK's DXT rounding, which moved the two retail image pins by one step per
channel in some pixels) and measured what a native `d3d8.h` buys. Batch 30
fixed the batch 29 review's findings (Fable 5.2, Astra): memory safety for
any caller argument (texture transform counts, wrapping strides, render
target formats, overlapping copies, null pointers), the device and the
recorder deciding every draw, lock and destroy alike through shared
checks (`Source/Validation.h`), cos accurate and bounded for any argument
and `FLT_EVAL_METHOD` 0 required, an allowlist for the C library math the
library may call, and a deterministic Device + Recorder fuzz test
(`native_render_backend_fuzz`, 200 seeds x 5000 calls, seconds). The
stream pins moved (the state digest covers the depth-stencil target and
shaders now), no image pin. Batch 31 fixed Astra's three findings on
batch 30: shader token arrays now carry their lengths through the
interface (`createVertexShader(decl, n, fn, m)`; nothing reads past them),
geometry digests cover exactly the vertices a draw reads (an indexed draw's
indices may name vertices outside minIndex/vertexCount: valid, as D3D8's
retail runtime treats them, and now digested), and every device has a
memory budget (256 MiB default) checked before any allocation, with
transactional creation and no `std::bad_alloc` escaping; the recorder's
copies and record are bounded too. The three stream pins moved again (the
indexed digests), no image pin. Batch 32 fixed Fable's findings on batch
31 (no memory-safety defect among them): the tests could not fail on
batch-boundary or digest errors (now every large-draw triangle is compared
with a per-triangle reference, flat strips and fans are worked out by hand,
indexed digests run through a base vertex, and
`Tests/Native/tools/render_backend_mutants.py` shows 31 of 32 single-change
mutants killed, the 32nd documented as equivalent); the recorder's shadow
kept a buffer it had undone in the target; a reset to the device's own mode
could fail for memory (now the old buffers' charge is credited); a
`std::length_error` could escape `createTexture` (arrays held to PTRDIFF_MAX
bytes, `std::exception` caught); a ps.1.x `def` constant's raw floats were
parsed as tokens. The fuzz runs 50 seeds by default and 250 more under the
label `long`; the design document's test figures are checked by the tests.
No pin moved. With the probe corrected (it counted CMake's
PCH unit): 85 of `z_ww3d2`'s 109 units compile with real D3D8/D3DX
declarations once two `_WIN32`-only `To_D3DMATRIX` guards and an `osdep.h`
are answered (83 with `RTS_BUILD_OPTION_DEBUG`; 0 today with the PCH); of
the other 24, five stop at the stubs' own gaps and nineteen need GDI text,
DDS caps without DirectDraw, the browser, frame capture, Miles, `HIWORD`/
`ZeroMemory` and CRT names (`renderer-backend-design.md`, section 8).

Renderer, phase 3b stage 1 (batch 33, side branch): the native Direct3D 8
compatibility shim (`Core/Libraries/Source/RenderBackend/D3D8Shim`, with
`RTS_BUILD_RENDER_BACKEND`; renderer-backend-design.md section 9): D3D8,
D3DX and Win32 headers with the SDK's values (1044 checked against MinGW's),
and IDirect3D8 / IDirect3DDevice8 / every resource interface implemented
over `rb::Device` with D3D8's return codes, reference counts, lock rules,
Reset rules and default states (the 52 device methods the engine calls, 83
of 94; the 9 D3DX functions with an assembler). The renderer's units compile
against it: `z_ww3d2` 106 of 109 (release; 105 in debug trees, where
`sphereobj.cpp`'s pointer-to-int assertion is engine text no header can
fix), `g_ww3d2` 105 of 108, 3 units excluded natively (Miles, the embedded
browser); both libraries build with `-c` in a release tree; a link still
lacks 47 symbols in seven groups, each with a plan. The composite scene
issued as D3D8 calls through the shim gives the pinned image and the pinned
stream (but for one unbind D3D8 requires). Nothing links the renderer yet.
Batch 34 (same branch) merged batch 32 in and fixed the batch 33 reviews
(Astra, Fable 5.2), each fix with a check that fails before it: private data
takes the interface pointer; Reset refuses (D3DERR_DEVICELOST) while the
application holds an implicit surface or a default-pool resource, before it
frees anything; another device's resources are refused; D3DX checks file
claims in 64 bits before allocating and lets no exception out; the
assembler validates registers and modifiers; null buffers on streams 1-15
(DX8Wrapper unbinds stream 1 on every vertex buffer change); reference
counts without bindings; budget refusals are D3DERR_OUTOFVIDEOMEMORY in
every pool and the default budget is 12 GiB (the retail archives' textures
charge 8377 MiB, measured); lock rectangles as Wine's tests;
POINTSIZE_MAX's default; the shim's Win32 and D3DX math names kept apart
from the port's compat headers. `Tests/Native/tools/d3d8_shim_mutants.py`
runs the shim's tests against single-change mutants (see the milestone
document for the tables).
Batch 34b (this branch) fixed the batch 34 reviews (Fable 5.2, Astra), each
fix with a check that fails before it: no exception leaves the shim's API
and a failed creation leaves no reference, count or backend resource behind
(`Tests/Native/alloc_inject.h`, a reusable allocation-failure injection
harness, and `native_d3d8_shim_inject`: 55 paths, 670 allocations failed
one at a time); private data releases an object only after its entry left
the store; a `.dds` FourCC checked as an integer; the review's surviving
mutants killed (two real heap overflows among them, now with hostile-file
tests); the assembler checks each source per instruction, operand and
version, refuses empty masks, takes ps.1.4's selectors, and assembles the
17 engine shader sources with retail counterparts to the retail tokens word
for word (`native_retail_d3d8_shim_shaders`); the software budget is 50% of
the host's available memory within 1 GiB and 12 GiB
(`RTS_D3D8_SHIM_BUDGET_MIB` overrides) with a 256 MiB cap per resource; the
OpenAL stalled-update test hands off to the refill thread (50 of 50 under
load). `d3d8_shim_mutants.py` holds 158 mutants (Fable's 70 of batch 34
included; `--check` verifies its patterns without a build).

Renderer, phase 3b stage 2 (batch 35, written on the side branch
`t3/link-ww3d2-native-render`, merged; renderer-backend-design.md section 9, "The
link of the renderer", "The real renderer over the shim", "The W3D device
layer"): the 47 missing symbols are closed (the shim's Win32 window / GDI
with a built-in bitmap font / AVI writer, `RenderBackend/WW3D2Native`:
WWMath's conversions, `RegistryClass`, `DX8WebBrowser`;
`animatedsoundmgr.cpp` compiled natively; the W3D pool from the engine or
WWStub) and both renderer libraries link whole natively
(`native_ww3d2_link_*`). `native_retail_{zh,generals}_ww3d2_render` draw the
retail fire hydrant through WW3D2 itself (WW3D::Init, Set_Render_Device,
WW3DAssetManager through W3DFileSystem, a scene, a camera, Begin_Render /
Render / End_Render) and the real DX8Wrapper over the shim and a recorded
software device, in GCC -O2 and debug ASan trees (no assertion), and
compare it with the synthetic render in-process: same draw, statistics and
silhouette; the only pixel-changing state is WW3D's default point mip
filter, and with its trilinear filter the frame equals the synthetic image
exactly; new pins `retail_*_ww3d2_*`. Running the renderer found 64-bit
engine bugs no compile check had (fixed natively, Windows tokens and line
numbers unchanged): two 64-bit layout bugs (`ddsfile.h`'s DDS header size,
WWLib `ObjectPoolClass` overlapping its block link), a `void *` deleted
(WWLib `Buffer`: undefined everywhere, GCC's scalar delete), a port
decision revisited (`ThreadClass`'s native abort on the texture loader's
priority) and GCC's strict aliasing dropping DX8Wrapper's light colour
(`-fno-strict-aliasing` on the renderer, as MinGW; everywhere natively
since batch 35b). Debug builds leave `sphereobj.cpp` out (a
stand-in sphere loader). The W3D device layer compiles 96 of 103 units per
game against the shim (pinned; the rest: browser, Miles, Win32Device).

Batch 35b (same branch, merged with it) fixed the batch 35 review's findings: the
native `RegistryClass` persists to a format of its own (`RTS_REGISTRY_FILE`,
atomic rewrites, parent keys; the INI backing crashed and lost values);
the batch 35 engine-text edits are gone: native builds compile **native
shadows** (`Core/Libraries/Source/NativeShadow`: derived copies of engine
files with their 64-bit fixes, generated at configure, checked by
`native_shadow_sources`), now also for `TARGA.h` (every `.tga` was refused
natively), `wwmath.h`'s `Is_Valid_*` and `FramGrab.cpp`;
`-fno-strict-aliasing` on every native unit (no CRC pin moved); the AVI
writer's lifetimes, links and 4 GiB limit; mutation scripts for the native
renderer units. When an upstream merge changes a patched engine file,
`native_shadow_sources` (or configure) says so: look at the patch, then
record the new hash in `Tests/Native/Data/native_shadow.txt`.

The merge of 35/35b after 34b (2026-11-19; `headless-milestone.md`,
"Batches 35 and 35b merged after 34b") resolved the mutant script (five
modes: unit, composite, wrapper, inject, win32) and the docs, and fixed
where the two sides met: the hydrant test's device now gets 34b's budget
policy (it had the 12 GiB ceiling whatever the host), with a second run at
the 1 GiB floor (`native_retail_zh_ww3d2_render_floor`); 35's Win32 calls
(window, GDI, AVIFile) let `std::bad_alloc` out, against 34b's rule, and
now answer null or `AVIERR_MEMORY` (seven more `native_d3d8_shim_inject`
scenarios, all failing before the fix); `ww3d2_native_mutants.py` has a
`--check`. Batch 36 (the OpenGL backend, below) was merged after it on its
own side branch (batch 36b).

Renderer, phase 3c (batch 36, side branch `t3/opengl-render-backend`): the
OpenGL 3.3 core backend (`Core/Libraries/Source/RenderBackend/GL`, behind
the new default-off `RTS_BUILD_RENDER_BACKEND_GL`, which needs
`RTS_BUILD_RENDER_BACKEND` and SDL3; renderer-backend-design.md section 11):
every `rb::Device` method, the software device's decisions for every
argument (refusals, handles, defaults, locks, budget charges: the same), the
fixed-function pipeline in GLSL generated from the draw's state and cached
(lighting, the 8-stage combiner with all 26 operations, texture coordinate
generation and transforms, fog, alpha test, bump mapping, ZBIAS), textures
of every format (DXT through S3TC or decoded by the software codecs),
render targets in their own bits, locks valid across frames and threads,
points and sprites. Contexts come from SDL's offscreen driver over EGL:
NVIDIA, radeonsi, llvmpipe and softpipe all work here; nothing had to be
installed. `native_render_backend_gl` runs every scene on the software and
the GL device (llvmpipe) and compares the images under documented
tolerances (identical where the state is flat; one 8-bit step where lit,
filtered or blended; the composite 648 of 9216 pixels, 40 of them
texel-boundary ties), the composite's command stream (equal), and 2.2
million lockstep answers in its long run. The tests exit 77 without a GL
context. Not on a display, not on Windows.

Batch 36b (same side branch, 2026-11-19; `headless-milestone.md`, batch
36b): this branch's tip (c897d0933) merged into the GL branch, then every
finding of Fable 5.2's and Astra's reviews of batch 36 fixed with a check
that fails before the fix. `MAXMIPLEVEL` / `SetLOD` are a clamp of the
level (Wine's semantics, read from its source), per stage, in both
backends (they were added to the level, and GL kept them in the texture
object, shared by every stage); cube faces clamp (Wine's D3D8 cube maps);
specular at power 0 and `NORMALIZENORMALS` unlit as Wine; buffer uploads
wait for every outstanding lock, draws from locked buffers draw their bytes
with a checked copy of the indices, refused transfers keep their dirty
state, a `DISCARD` region of a target keeps the rest; program creation
leaks no GL name; context loss reported and recovered by `reset()`;
points off pixel-centre ties. Tests: hand-checked scenes for each, the
composite's ties identified (a self-test), the cross-thread lock checked
by upload counters with TSan's suppressions narrowed and a planted race,
an image fuzz (random scenes image against image), a non-debug run, and
`Tests/Native/tools/gl_backend_mutants.py` (137 mutants: 128 killed, 9
equivalent; before the new scenes 33 survived).

Batch 36c (2026-11-19; `headless-milestone.md`, batch 36c): the findings
of Fable 5.2's and Astra's reviews of 36b fixed, each with a check that
fails with the fix reverted. A recovery that GL refuses any object of fails
and leaves the device lost (it had answered OK with buffer 0 as the
user-pointer buffer, and crashed the next draw under ASan); a refused reset
leaves a lost device lost, nothing reaches GL while lost (`lostDraws`); a
refused user-pointer upload abandons its draw; the recovery makes empty
objects and uploads through the deferred paths (it read outstanding locks:
checked by searching GL's objects for a marker written through them);
anisotropic stages magnify through the magnification sampler (a positive
`MIPMAPLODBIAS` took a level too small); draws and clears into a locked
render target are refused on both backends (`lockedTargetDraws`); the
software device's 36b decisions checked without GL; the review's seven
surviving mutants killed (the 'checked copy' one through a between-reads
test hook). Mutants: GL 154, 146 killed, 8 equivalent (18 survived 36b's
tests); software 37, all but 1 equivalent killed (5 survived before).
Drivers: llvmpipe 915 of 915, NVIDIA 34 and radeonsi 16 failing (as 36b,
rounding). Not reviewed.

Batch 37 (side branch `t3/engine-gl-window-render` from 6f45ee534,
2026-11-19; `headless-milestone.md`, batch 37; renderer-backend-design.md,
section 12): **the real engine draws a retail map through W3DDisplay on the
GL device in an SDL3 window** (hidden, SDL's offscreen driver, llvmpipe).
(1) The hydrant frame of batch 35 runs through a mirror device
(`Tests/Native/render_mirror.h`) on GL and the software device at once:
the software pins hold, GL's stream equals software's, the GL frames within
2600 pixels / 2 per channel / 0 ties of the software frames, the llvmpipe
frame pinned. (2) The shim's SDL3 / OpenGL window (`D3D8Shim/GLWindow.h`):
`CreateDevice` for its HWND gives a GL device presenting into it, sizes
follow both ways, a lost context is recovered by the engine's own
`Reset_Device`; the shim's declared-only Win32 input and thread calls
answered (`WinPlatform.cpp`). (3) `z_gameenginedevice` builds natively over
the shim (95 of 103 units; the Win32, Miles, COM units and W3DMouse out),
`W3DGameClient.h`'s native shadow creates the SDL3 keyboard and mouse,
`Core/GameEngineDevice/Source/W3DNativeDevice` is the engine's factory and
WinMain's globals; `native_w3d_engine` (the headless driver built with
`RTS_NATIVE_W3D_CLIENT`) plays Tournament Desert for 1500 frames and the
frame (terrain, roads, base, units, shroud, control bar, radar, money) is
written as a PNG and checked for structure. Missing for a player: input
events (nothing feeds the SDL3 devices yet), the W3D cursor, TrueType text,
sound (dummy audio). Not reviewed (Fable 5.2's and Astra's reviews pending).

Batch 37b (branch `t3/w3d-frame-review-fixes` from 09b2adfb3, 2026-11-19;
`headless-milestone.md`, batch 37b; renderer-backend-design.md, section 12,
"The review fixes"): Fable 5.2's and Astra's findings on batch 37 fixed,
each with a check that fails on the old code. The W3D frame is compared
with a committed grid of per-cell means (llvmpipe +-12, other drivers +-24;
HUD clocks and the blinking general's star masked; nine rejected fixtures,
a real loading-screen frame among them); logic pauses after the frames
while the client waits for the control bar's slide-in (300 frames pass,
`native_retail_zh_w3d_frame_300`); the client's logic CRCs must equal the
headless skirmish's (`--crc-reference`, a fixture); the GL device report is
asserted with a fixture per counter; the mirror compares its getters; the
particle angle is a native shadow (`(uint8)(Int)`, its UBSan suppression
gone); the shim's window follows SDL's position, counts quit requests (the
engine's WM_CLOSE), joins its threads and outlives its devices; a skip
without GL exits 77 (it aborted). NVIDIA and radeonsi within 0.3 of the
llvmpipe grid. Not reviewed.

Batch 44b (branch `t3/fix-44-reviews` from 8471b205f, 2026-12-09;
`headless-milestone.md`, batch 44b): the review fixes for batch 44. The
`Object::onDestroy` shadow looks only at a container's own contain list
(OpenContain's): batch 44's also fired in an ordinary tunnel/cave cave-in
and re-registered, unhid and moved the dying occupants (the review's
injected cave-in now leaves the same state as without the shadow, both
games; Supremac still plays to its end). `Lib/VC6CrtMath.h` rounds to 24
bits on a double's bits with frexp/ldexp scaling, no `__float128` or
113-bit long double (macOS targets compile it; the committed probe hash
unchanged, also on arm64 under qemu); asin(-0) is -0, and division, sqrt
and pow beyond the float range are the x87's (checked against the x87
itself, and against 50,000 new Wine pow records beyond the float range; the
probe's -0.0f is now real). `native_shadow_vc6_sites` pins the twelve float
shadows no replay held (a revert of each fails it). An x87 oracle (real
fsin/fcos/fpatan in 64-bit registers at every unrounded site) gives the same
CRCs on all 16 replays as the double stand-in, so the stand-in stays.
Batch 44's "cannot move further" claim corrected: with glibc's acos
Supremac mismatches later (4710), 366648 and Derky earlier. All 16 replays:
every CRC check equal to batch 44's. Matrix 227/227/214/214/8/97, 0 skips;
Windows text check 2035 units each, 0 differ. Reviewed (Fable 5.2; Astra's
review stopped at a usage limit with no new finding): no blocking defect;
the three low findings fixed on `port/64bit-review-fixes` after the merge
(44c): acos/asin/pow domain errors return -NaN as Wine's msvcrt
(0xFFF8000000000000) and a NaN operand keeps its sign; `add` uses Fast2Sum on
the operands ordered by magnitude (TwoSum's s - a overflowed with b at
+-DBL_MAX and rounded the wrong way); `native_shadow_vc6_sites` now requires
every result a patch can change to differ on some pinned input
(`same_outs` names the exceptions), which caught locomotor-angle-minspeed's
unpinned Sin line (re-pinned; reverting that line alone fails the test).
`native_vc6_crt_math` checks the NaN signs and adds +-DBL_MAX operands to the
x87 comparison; the Wine hash is unchanged. -O2 matrix `--long` 245/245, 0
skips (native-only files; no Windows text change). Open from the review: an
Overlord bunker destroyed directly while its redirect is active keeps the
dangling pointer, as retail (reachable only by injection), and the include
patch shifts native Object.cpp's line numbers by one.

Batch 44 (branch `t3/vc6-replay-crc-dump` from dd7c46d11, 2026-12-09;
`headless-milestone.md`, batch 44): the Windows replay desync against a VC6
build under Wine. `RTS_DEBUG_CRC_WORD_DUMP` (off by default) gives a Windows
build the native CRC word dump, and `RTS_CRC_DUMP_EVERY_FRAME` dumps every
frame; a VC6 build of this source run headless under Wine (bwrap, the
install read-only) mismatches all 16 replays too (its first mismatches at
check frames 110 to 9724), so the community source built by VC6 is not
the retail exe and full replays need the retail exe. Compared word by word
with native dumps, every first difference was a float expression VC6
evaluates differently: the CRT's acos/asin/pow (Wine's musl at 24 bits,
`Lib/VC6CrtMath.h`), divisions by constants as reciprocal multiplies,
fsin/fcos/fpatan results kept unrounded in registers, sums in another order
(inlined Length2/dot/Normalize z first, Matrix3D::Rotate_Vector's rows,
the terrain height), folded zeros (cross products with constant axes);
each fixed where it is by native shadows (`Lib/VC6Expr.h`) and the
native-only headless terrain. (Batch 54: it was Wine's CRT, not the retail
exe; on real Windows the VC6 build plays all 16 clean.) The native first mismatches moved from each
replay's first check (frame 110) to frames 2030-8334 (Kana's stays at
110, as in VC6); six replays now
mismatch exactly where the VC6 build does (366648 word for word from 3200).
A crash past a mismatch (a unit left in a garrison's contain list after a
stale tunnel exit cleared its containedBy, freed, its memory reused by a
missile) is fixed by a native shadow of `Object::onDestroy`. Baselines and
pins updated (the same in GCC and Clang -O2); the matrix passes on six
trees with 0 skips; Windows text unchanged (0 of 2035 units differ in
both MinGW trees). Not reviewed.

Batch 40 (branch `t3/headless-terrain-height-sync` from 9e42c4218,
2026-11-20; `headless-milestone.md`, batch 40): from finding 3 of Fable
5.2's review of batch 39 (match replays recorded by the W3D client
mismatched in the headless engine at logic frames 2202 and 3802). The
headless terrain visual ignored `setRawMapHeight` (TerrainLogic::
flattenTerrain lowers the ground under every structure a dozer or worker
places) and answered no terrain tile; it now does what W3DTerrainVisual
does. The headless stand-in for W3DDebrisDraw was no
`DebrisDrawInterface`, so an animated debris (a terrorist thrown off a
combat bike) drew one logic random number fewer than the W3D engine and
Windows. Both fixed (native-only files); the native recordings play clean
headless, and every Windows replay gives the same CRCs in both engines to
its end, which rules out the device layer as the Windows desync's cause
(every first mismatch unchanged; two replays' frame-100/200 pins changed).
Tests: two committed W3D-recorded replays (1.6 KB each), each match test's
recording played headless, two Windows replays compared across the
engines (`retail_engines_agree.sh`, label `long`). Still different: a map
with a water grid (`WaveGuide1`), and a headless save does not keep the
flattened heights (it does since batch 46). Not reviewed.

Batch 39 (branch `t3/native-skirmish-crash-fixes` from 11a483d8a, 38b
merged in, 2026-11-20; `headless-milestone.md`, batch 39;
renderer-backend-design.md, section 13, "From the menus into a match"):
from a player's report on a real display. A test now plays both games from
the main menu into a skirmish (the dozer builds, a unit trains, a unit
moves, three minutes of logic, the in-game menu's EXIT GAME, the score
screen, back to the main menu) and into the USA campaign's first mission,
by pushed SDL clicks at the engine's own window and object positions
(`checkMatch`; `native_retail_{zh,generals}_w3d_match`, `_w3d_campaign`).
It reproduced the report (Generals: SIGSEGV when SKIRMISH opens): Generals'
QuotedPrintable.cpp had never been ported to the 4-byte `WideChar` (Zero
Hour's was), its map names decoded into characters above U+FFFF and the
font's 16-bit Unicode table overflowed; a native shadow carries Zero Hour's
forms. Any character above U+FFFF (an emoji typed into a name) crashed
both games the same way: typed as a surrogate pair now, drawn as U+FFFD (a
shadow). The client reports a fatal signal with a backtrace and the
launcher says which signal ended it (it said nothing). The shim's GDI text
has Arial's metrics and advances (the options menu's labels overlapped);
the glyphs stay the bitmap font's. A stored 2560 x 1440 resolution in an
800 x 600 window gives clickable menus (38b's fix, checked end to end).
Two engine leaks (all platforms; the squad one fixed natively in batch
46) and three debug assertions (data and shared code) met on the way are
documented. Not reviewed.

Batch 38b (branch `t3/native-client-review-fixes` from 11a483d8a,
2026-11-19; `headless-milestone.md`, batch 38b; renderer-backend-design.md,
section 13, "Corrections after the review"): every finding of Fable 5.2's
and Astra's review of batch 38 fixed, each with a check that failed on the
old code. The client: the engine told the window's focus when it is made
(the quit menu opened only after a focus event), motion coalesced as
WM_MOUSEMOVE, mouse positions in the back buffer's pixels on a stretched
window, keys held across a focus change released, minimising waits as
Win32GameEngine does (IsIconic answered natively), the game's version set,
screenshots in the Screenshots folder, memory within cgroup limits. The
cursor: the .ANI reader's 32-bit cycle (a division by zero) and RIFF
layout fixed, the OS cursor's frame and hot spot right, a drawn fallback
when SDL cannot show a cursor, SDL 3.4 required. The launcher
(`native_client.sh`): a read-only root with only the scratch directory
writable, output paths from the environment refused, the scratch directory
checked before anything is made, no unsandboxed run of a writable install
(`native_client_launcher`). The tests: the shell maps' assertions pinned to
their traced causes (retail logic: the Patriot's laser, an immobile
attacker's state machine loop), two UBSan suppressions replaced by native
shadows, the cursor's channels checked through the renderer, the hidden
smoke run on llvmpipe, the menu's waits in seconds. Not reviewed.

Batch 38 (branch `t3/native-interactive-client` from 73e299244,
2026-11-19; `headless-milestone.md`, batch 38; renderer-backend-design.md,
section 13): an interactive native client. Input: the platform layer's
SDL3Window adopts the GL window as the engine's event loop; pushed SDL
events select a unit, change the command card, deselect, move the camera by
the radar, the wheel and the keys, type into a text entry (GWM_IME_CHAR),
resize and focus, checked by state and frame regions in the frame tests.
The cursor: retail always shows the `.ANI` files of `Data\Cursors` through
the OS (W3DMouse's RM_WINDOWS); `W3DNativeMouse` decodes them and shows them
as SDL animated cursors (default) or draws them into the frame (offscreen
tests, `RTS_NATIVE_CURSOR=drawn`), with W3DMouse's per-frame rule, the
cursor text and tooltips. Generals' client draws and plays like Zero Hour's
(its own reference grids, CRCs equal to its headless skirmish). The
executables `generalszh-native` / `generals-native` (WinMain's role natively,
the engine's own GameMain) and their launcher
`Tests/Native/tools/native_client.sh` (the install read-only under bwrap,
user data in scratch) ran both games on this machine's Wayland display
(NVIDIA): the main menu over the shell map, a clean exit on the close
button; OpenAL Soft by `RTS_NATIVE_AUDIO=openal` (run with its null backend
only). The shell map was off natively (cpudetect's memory figures were 0:
fixed by a native shadow); still open for the menu: the detail level Low
(no known chipset), the bitmap font, no movies, no sound by default,
windowed only. Not verified: real input devices, the OS cursor's look,
sound through a device. Not reviewed.

Batches 36c and 37 merged (2026-11-19; `headless-milestone.md`, "Batches
36c and 37 merged"): 36c on this branch, then 37 merged with
`git merge --no-ff` (e1e80b5f0); only documents conflicted. Batch 37's
paths follow 36c's lost-device and locked-target rules; their tests now
say so (the shim's lost frame reaches neither GL nor the window, the
engine's recovery and the map frame lose or refuse no draw).

Batch 41 (branch `t3/truetype-font-rasterization` from 74ae16ceb,
2026-11-21; `headless-milestone.md`, batch 41; renderer-backend-design.md,
section 14): from a hands-on run (the menu text squished, "Alternate Mouse
Setup" running into "Double Click Guard"). The shim's GDI text is TrueType
now: stb_truetype (the repository's stb dependency) over Windows' own
Arial / Times New Roman / Courier New where installed (macOS) or the
metric-compatible Liberation fonts (Linux), found at run time in
`RTS_NATIVE_FONT_DIR` or the macOS and XDG font directories, no font
shipped; metrics as GDI takes them from the file, advances rounded to
whole pixels, no kerning, unhinted antialiased glyphs, .notdef for missing
characters; the bitmap font (batch 39's Arial metrics) when no file is
found or with `RTS_NATIVE_FONT=bitmap`. The options menu's labels are
checked not to overlap in both games. A new native install's detail level
is High on a GPU (Low on llvmpipe; an Options.ini's level kept): a native
shadow maps the GL renderer and an unclassified CPU to GameLOD's presets
for the recommendation only. The arrow-key scroll checks count frames of
the scroll state instead of comparing distances (load-independent).
`native_client.sh --font-dir DIR / --font bitmap`. Not reviewed.

Batches, newest first (details in `headless-milestone.md`):

- 41 (2026-11-21, branch `t3/truetype-font-rasterization`): TrueType text
  (stb_truetype, Arial or Liberation at run time, the bitmap fallback),
  the native detail level, the arrow-key check in frames.
- 39 (2026-11-20, branch `t3/native-skirmish-crash-fixes`): menus to a
  match by pushed clicks; Generals' QuotedPrintable shadow (the skirmish
  crash), characters above U+FFFF, the fatal-signal report, Arial's metrics
  for the shim's text, a stored resolution larger than the window.
- 38b (2026-11-19, branch `t3/native-client-review-fixes`): the batch 38
  review fixes (Fable 5.2, Astra): focus, motion, stretched windows,
  minimising, held keys, the version, screenshots, cgroups, the .ANI reader
  and the OS cursor's fallback, the launcher's sandbox, the shell maps'
  assertions pinned, suppressions replaced by shadows.

- 38 (2026-11-19, branch `t3/native-interactive-client`): input end to
  end, the game's .ANI cursors, the Generals client, the executables and
  their launcher, the main menu over the shell map (cpudetect's memory).

- 37b (2026-11-19, branch `t3/w3d-frame-review-fixes`): the batch 37
  review fixes (Fable 5.2, Astra): the frame's reference grid, the control
  bar's readiness, the CRCs against the headless engine, the device report,
  the mirror's getters, the particle shadow, the window's position, quit,
  threads and device lifetime.

- The merge of 36c and 37 (2026-11-19): 36c on this branch, then 37
  merged (`git merge --no-ff`); only documents conflicted.

- 37 (2026-11-19, side branch `t3/engine-gl-window-render`): the hydrant
  over GL through a mirror device, the shim's SDL3 / GL window, the W3D
  device layer natively and a retail map drawn by W3DDisplay on GL.

- 36c (2026-11-19, worktree from 6f45ee534): the batch 36b review fixes
  (Fable 5.2, Astra): recovery and lost-device rules, refused uploads, the
  anisotropic magnification, locked targets, software-only reference
  checks, the surviving mutants.

- 36b (2026-11-19, side branch `t3/opengl-render-backend`): this branch
  (35/35b merged after 34b) merged into the GL branch; the batch 36 review
  fixes (Fable 5.2, Astra).

- 36 (2026-11-18, side branch `t3/opengl-render-backend`): the OpenGL 3.3
  core backend over SDL3, the differential test against the software device,
  three ctests (`native_render_backend_gl`, `_threads` label `thread`,
  `_long` label `long`).

- 35/35b merged after 34b (2026-11-19): the conflicts (the shim's mutant
  script, docs), the hydrant test under 34b's budget policy and at its
  floor, 34b's no-exception rule on 35's Win32 calls, the mutant scripts'
  `--check`; the whole matrix and the Windows `-E -P` against 34b's tip.

- 35b (2026-11-19, side branch `t3/link-ww3d2-native-render`, merged): the batch 35
  review fixes (Fable 5.2, Astra): the registry's own file format, native
  shadows instead of `#line` edits, `-fno-strict-aliasing` everywhere,
  Targa / Is_Valid / FrameGrab 64-bit fixes, the AVI writer, UBSan
  suppressions by exact type, the probe's signal deaths, mutants.

- 35 (2026-11-18, side branch `t3/link-ww3d2-native-render`, merged): the renderer
  linked natively (47 symbols closed), the real DX8Wrapper drawing the
  retail hydrant over the shim against the synthetic pin (new pins), five
  engine bugs fixed Windows-invisibly (two of them 64-bit layout bugs; a
  `void *` delete, a port decision and an aliasing flag the others), the
  W3D device layer measured
  (96 of 103), the shim's Win32 additions mutation-checked.

- 34b (2026-11-18, this branch): the batch 34 review fixes (Fable 5.2,
  Astra): no exception out of the shim's API, checked by the allocation
  failure harness (`alloc_inject`); private data's release order; the
  `.dds` FourCC; the assembler's operand rules against the retail shaders;
  the software budget a share of the available memory, a per-resource cap;
  158 mutants.

- 34 (2026-11-18, side branch `t3/native-d3d8-compat-shim`, merged at
  2ef93f43c): batch 32 merged in; the batch 33 review fixes; the shim's
  mutation script; the retail texture footprint.

- 33 (2026-11-18, side branch `t3/native-d3d8-compat-shim`; this entry
  was numbered 32 until the merge of 35/35b): the native
  D3D8 compatibility shim over `rb::Device` and its seven tests; the
  renderer's units compiled against it (106 of 109, 105 of 108), three
  excluded natively; the link closure measured; the design's section 9.
- 32 (2026-11-18): the batch 31 review findings (Fable 5.2): tests that
  could not fail on batch boundaries or digests (a per-triangle reference,
  `render_backend_mutants.py`), the recorder's shadow, a reset's memory
  credit, `std::length_error` out of `createTexture`, ps.1.x `def`
  constants; the fuzz's `long` label.
- 31 (2026-11-18): the batch 30 review findings (Astra): shader token
  lengths in `rb::Device` (out-of-bounds reads of unterminated arrays),
  indexed geometry digests of the vertices the indices name, a memory
  budget per device and for the recorder (4 GiB buffers, argument-sized
  draw scratch, `std::bad_alloc` escaping), creation transactional; the
  fuzz test covers all three (exact digests by byte flips, random shader
  arrays, sizes to 2^32 - 1 under a 4 MiB budget); DetMath.h's guard
  documented and `-ffast-math` refused.
- 30 (2026-11-18): the batch 29 review findings (Fable 5.2, Astra's partial
  review): `TTFF` counts above 4, strides wrapping the range check, render
  targets the pixel stage cannot write, overlapping copies, null pointers;
  `drawPrimitiveUP` unbinding, nested and refused locks, destroying
  not-yet-created handles, padded strides, lock keys, `DISCARD | READONLY`
  and the state digest, all decided alike by device and recorder; cos;
  `FLT_EVAL_METHOD`; the libm allowlist; the stub probe's PCH unit; a fuzz
  test; checked writes in retail_render.cpp.
- 29 (2026-11-18): the batch 28 review findings (Fable 5.2): pretransformed
  vertices skip texture transforms and generation, lighting without normals,
  fog on |z| and table fog on w or z, `BOTHSRCALPHA`; argument validation
  (hostile-argument tests under ASan/UBSan); the recorder keeping its own
  copies of buffers and state (no read locks of its target, no state
  queries per draw); no transcendental libm; the SDK's DXT rounding (retail pins
  moved); caps fields, field offsets, `SetVertexShader` codes;
  retail_render.sh's quoting and output directory; d3d8_usage.py by
  receiver; the stub-header probe (on `t3/renderer-backend-design`).
- 28 (2026-11-18): the renderer backend interface and its software reference
  backend, with tests (phase 3a).
- 27 (2026-11-18): the review findings on the merges of 25-26 (Fable 5.2,
  Astra): the CRC dump's files created new and never through a link (and
  the driver's own checks: the dump directory, old dumps removed, the frame
  parsed strictly, links refused in the debug options' directories), a
  frame's repeated dumps numbered, the oracle's leaks, the dump hooks and
  the retail word test in the sanitizer trees, miles_lengths.sh's box, the
  Miles table's row count pinned.
- 26 (2026-11-17/18, a side branch merged after 25, where it was called
  "Phase 1 devices"): the SDL3 input and OpenAL audio devices following the
  Windows devices, their tests, two reviews' fixes, Miles' file lengths
  measured.
- 25 (2026-11-17, a side branch merged after 24, where it was called batch
  23): the CRC word dump, the replay CRC log and the CRC oracle; MSan; the
  exclusions above; the remaining desync candidates (below).
- 24 (2026-11-18): the batch 23 review findings (Fable 5.2, Astra): the
  comparison script's isolation probed, its setup and cleanup inside a
  pinned sandbox, its verdicts on positive evidence; the test matrix on
  ctest's own status; single-object selections; the first-mismatch
  baselines' limit stated and the native CRCs pinned; a trailing
  `--dump-objects-at`.
- 23 (2026-11-17): the batch 21-22 review findings (Fable 5.2, Astra): the
  x87 comparison script guarded, isolated and strict about incomplete runs;
  the native CRC log's upgrade mask; role-aware replay object checks; the
  isolation check's probe; the reference's own x87 code; first-mismatch
  baselines; `--dump-objects-at` labelling; skipped-test counts.
- 22: the map-load terrain-alignment path audited; the command ablation
  (Derky's frame-100 CRC does not depend on the players' commands).
- 21: the x87 reference committed as a build option with a comparison
  script; sensitivity probes; INI float parsing excluded.
- 20: corrections to 17; which CRC is checked first; the frame-0 object
  oracle; safety follow-ups (mount-aware guards).
- 19: what upstream's replay CI expects; 366648 as the minimal replay.
- 18: bwrap isolation; identity checks; descriptor-based run directories.
- 17: the replays' recorded CRCs as an oracle; INI/script CRCs match 9 of 10
  Zero Hour headers.
- 16: review fixes (guards, x87 inverse square root range, fistp results,
  `RTS_EMULATE_RETAIL_UNINITIALIZED`).
- 15: the first-CRC desync run down against the x87 reference: bridges
  headless, VC6-style float math functions.
- 14: model bones natively; device library; retail coverage; SDL3/OpenAL
  skeletons.
- 13: retail data (Steam installs); name keys, veterancy bit 31, ...
- 12 and before: `GameEngine::init` natively, the engine library linking, a
  synthetic map (see the milestone document).

Compile coverage (Zero Hour): 692 of 801 units compile natively; the 109
failures are all `z_ww3d2` stopping at `<d3d8.h>` (batch 12; the device layers
and WinMain counted separately).

Tests at batch 41: see `headless-milestone.md`, batch 41 (GCC and Clang
ASan+UBSan 183 of 183, GCC -O2 194 of 194 with GL and 145 of 145 without,
TSan `thread` 8 of 8 three times, default options 95 of 95, 0 skipped
anywhere, with `--long`; the first -O2 run found the ww3d2 link tests
reading the bitmap glyphs, fixed, the whole -O2 matrix again); Windows
`-E -P` of all 2035 units of both MinGW trees identical to 74ae16ceb (a
base snapshot); d3d8_shim_mutants.py's 31 TrueType mutants (29 killed, 2
equivalent) and its 29 bitmap GDI and font mutants (all killed) at -O2.
Tests at batch 40: see `headless-milestone.md`, batch 40 (GCC and Clang
ASan+UBSan 166 of 166, GCC -O2 173 of 173 with GL and 142 of 142 without,
TSan `thread` 8 of 8 three times, default options 94 of 94, 0 skipped
anywhere, with `--long`; three first runs repeated whole: a load-paced
arrow-key check, a coverage test killed from outside, a session time
limit); Windows `-E -P` of all 2035 units of both MinGW trees identical to
9e42c4218 (a base snapshot); 10 hand mutants of the new code, 8 killed and
2 equivalent.
Tests at batch 39: see `headless-milestone.md`, batch 39 (GCC and Clang
ASan+UBSan 162 of 162, GCC -O2 167 of 167 with GL and 140 of 140 without,
TSan `thread` 8 of 8 three times, default options 92 of 92, 0 skipped
anywhere, with `--long`); Windows `-E -P` of all 2035 units of both MinGW
trees identical to 11a483d8a but `__TIME__` in WinMain (a base swap in
this worktree); the D3D8 shim's 24 GDI and font mutants killed (`--check`:
203, 0 wrong).
Tests at batch 38b: see `headless-milestone.md`, batch 38b (GCC and Clang
ASan+UBSan 154 of 154, GCC -O2 157 of 157 with GL and 139 of 139 without,
TSan `thread` 8 of 8 three times, default options 92 of 92, 0 skipped
anywhere, with `--long`; the two `display` tests passed on this machine's
Wayland display); Windows `-E -P` of all 2035 units of both MinGW trees
identical to 11a483d8a but `__TIME__` in WinMain and the generated
`gitinfo.cpp`; 41 hand mutants of the new code, 40 killed and 1
equivalent; the D3D8 shim's mutation script rerun (PASS, 197), the other
three `--check` clean.
Tests at batch 38: see `headless-milestone.md`, batch 38 (GCC and Clang
ASan+UBSan 152 of 152, GCC -O2 155 of 155 with GL and 137 of 137 without,
TSan `thread` 8 of 8 three times, default options 90 of 90, 0 skipped
anywhere, with `--long`; the two `display` tests passed on this machine's
Wayland display, the frame, input and menu tests on NVIDIA and radeonsi);
Windows `-E -P` of all 2035 units of both MinGW trees identical to
73e299244 but `__TIME__` in WinMain; 23 hand mutants of the new code
killed; the four mutation scripts' `--check` clean (their files unchanged).
Tests at batch 37b (280ffe9ea): see `headless-milestone.md`, batch 37b
(GCC and Clang ASan+UBSan 144 of 144, GCC -O2 147 of 147 with GL and 135
of 135 without, TSan `thread` 8 of 8 three times, default options 88 of
88, 0 skipped anywhere, with `--long`); Windows `-E -P` of all 2035 units of
both MinGW trees identical to 09b2adfb3 but `__TIME__` in WinMain; mutants
D3D8 shim 195 and GL 154 (146 killed, 8 equivalent) run again, PASS.
Tests at the merge of 36c and 37 (0e447eb01): see `headless-milestone.md`,
"Batches 36c and 37 merged": the same counts as batch 37 (below), 0
skipped, with `--long`; Windows `-E -P` of all 2035 units of both MinGW trees identical to 55142472d but
`__TIME__` in WinMain.
Tests at batch 37: see `headless-milestone.md`, batch 37 (GCC and Clang
ASan+UBSan 140 of 140, GCC -O2 143 of 143 with GL and 133 of 133 without,
TSan `thread` 8 of 8, default options 87 of 87, 0 skipped anywhere,
with `--long`); Windows `-E -P` of all 2035 units of both MinGW trees
identical to 6f45ee534 but `__TIME__` in WinMain.
Tests at batch 36: see `headless-milestone.md`, batch 36 (GCC and Clang
ASan+UBSan 120 of 120, GCC -O2 123 of 123, TSan `thread` 7 of 7, default
options 83 of 83, 0 skipped anywhere, with `--long`; four more tests with
`RTS_BUILD_RENDER_BACKEND_GL=ON`); Windows `-E -P` of all 2035 units of both
MinGW trees identical to 195da1226 but `__TIME__` in WinMain.
Tests at batch 32: see `headless-milestone.md`, batch 32, for the counts
(the batch 31 trees rebuilt; one more test, `native_render_backend_fuzz_long`,
label `long`, which `ctest_matrix.sh` now leaves out unless `--long` is
given, as it does the Windows replay tests, also labelled `long`).
Tests at the merge of 35/35b (1d880e83a): see `headless-milestone.md`,
"Batches 35 and 35b merged after 34b" (build/b31-* trees, rebuilt; results
in build/s35m-runs): GCC and Clang ASan+UBSan 130 of 130, GCC -O2 133 of
133, TSan `thread` 6 of 6, default options 87 of 87, all with `--long`,
none skipped; 14 more than batch 34b with the render backend on (batch
35/35b's 13 and `native_retail_zh_ww3d2_render_floor`), 4 more without;
Windows `-E -P` of all 2035 units of both MinGW trees identical to
336f51e23 but `__TIME__` in WinMain.
Tests at batch 34b: see `headless-milestone.md`, batch 34b (build/b31-*
trees of this checkout, reconfigured; results in build/s34b-runs; two more
tests with the render backend on: `native_d3d8_shim_inject` and
`native_retail_d3d8_shim_shaders`, label `retail`: 116 / 116 / 119 / 6 / 83
passed, none skipped).
Tests at batches 33/34: see `headless-milestone.md`, batch 34 (the shim
branch's worktree, build/s1-* trees, results in build/s34-runs; ten more
tests with the render backend on: `native_d3d8_shim`, `_composite`,
`_wrapper`, `_values`, `_formconv`, `_clash`, `_z_ww3d2`, `_g_ww3d2`, and
`native_retail_{zh,generals}_texture_footprint`, label `retail`).
Tests at batch 31: see `headless-milestone.md`, batch 31, for the counts
(build/b31-* trees; no new ctest: the new cases are inside
`native_render_backend` and `native_render_backend_fuzz`).
Tests at batch 30: see `headless-milestone.md`, batch 30, for the counts
(build/b30-* trees; two more tests with the render backend on:
`native_render_backend_fuzz`, `native_render_backend_no_libm_self_test`).
Tests at batch 29 (ca2d33551, the batch 28 trees rebuilt): see
`headless-milestone.md`, batch 29, for the counts (four more tests with the
render backend on: `native_render_backend_no_libm`,
`native_retail_{zh,generals}_render_links`,
`native_retail_render_dds_levels`); Windows `-E -P` of all 2035 units of
both MinGW trees identical to 47d33b783 but `__TIME__` in WinMain.
Tests at batch 28 (cd7162e30, `RTS_BUILD_RENDER_BACKEND=ON` added to the
matrix trees, build/b28-*): GCC and Clang ASan+UBSan 97 of 97, GCC -O2 100
of 100, TSan `thread` 6 of 6, default options 83 of 83, 0 skipped anywhere;
Windows `-E -P` of all 2035 units of a debug and a release MinGW tree
identical to 47d33b783 but `__TIME__` in WinMain. Previously:
Tests (`ctest -R '^native_'`, batch 27 at 7fe3c4b90, counted by
`Tests/Native/ctest_matrix.sh`; Generals, SDL3 and OpenAL on): GCC ASan+UBSan
and Clang ASan+UBSan 93 of 93 passed, 0 skipped; GCC -O2 96 of 96 passed, 0
skipped (the two Windows replay tests and native_retail_zh_crc_words, on
366648.rep, are not registered in ASan/debug builds;
native_retail_zh_crc_words_2v2 runs the dump and the oracle over the Derky
replay in every tree); TSan the `thread` label, 6 of 6; a default-options
tree (devices and Generals off) 83 of 83, 0 skipped. Windows: MinGW i686
`-E -P` of all 2035 units of a debug and a release tree (generated headers
made first; see "Windows text check" below) identical to 07e0d8ee4, only
`__TIME__` in the WinMain units (`headless-milestone.md`, batch 27). Wine/MinGW-i686 reference fixtures (`Tests/Native/Reference/reference.sh`)
confirm byte-identical XferCRC, RandomValue, wide-char wire, QuotedPrintable
and Unicode output against the original EA code.

## Batch 45: Linux arm64 (2026-12-09)

Branch `t3/linux-arm64-port-replay-crcs` from dd7c46d11 (not pushed;
reviewed by Fable and Astra, and merged with the fixes on
`t3/fix-45-reviews`: see batch 45b below). The native port built, ran and passed its tests for
aarch64, and plays every retail replay with the same CRCs as x86-64, frame
by frame. No real arm64 hardware was used: everything arm64 ran under
qemu-user on this x86-64 host (binfmt), so weak memory ordering was never
exercised (qemu runs guest threads on an x86 TSO host).

**How it was run.** Cross build in an x86-64 Ubuntu 26.04 container
(`scripts/linux-arm64/Dockerfile.cross`: Ubuntu's aarch64-linux-gnu-g++
15.2, the same GCC build as its native arm64 one, and the arm64 libraries
by multiarch) with `cmake/toolchains/linux-aarch64-cross.cmake`; ctest runs
the arm64 programs directly through binfmt (the F flag), with no
`CMAKE_CROSSCOMPILING_EMULATOR` (it would make ctest start "qemu-aarch64",
whose name the driver's `--run` parent check refuses). bwrap cannot create
namespaces under qemu-user, so the host's x86-64 bwrap (0.13.1) was mounted
into the container. A native arm64 userland (an arm64 Ubuntu container,
everything emulated, configured natively with the preset) built the
`-O2` tree as well and passed the 8 retail and fatal-signal tests run
there. Presets: `linux-arm64-release`, `linux-arm64-asan`,
`linux-arm64-play` (the linux-amd64 ones' options) beside the old
`linux-arm64-experimental`.

**What broke on arm64, and the fixes** (all native-only; nothing compiles
differently on Windows):

- Compiling: nothing. The x86-only code (inline asm, CPUID, `_mm`
  intrinsics, the x87 control word, rdtsc) was already behind `#ifdef`s or
  native shadows from earlier batches, and `long` / pointer sizes are the
  same as x86-64's (LP64). GCC on aarch64 warns `-Wstringop-overflow` in
  `itoa` (string_compat.h, from OpenContain and FirewallHelper): a
  vectoriser false positive on an 8-byte buffer of small integers; left.
- Plain `char` is unsigned on aarch64. `Byte` and `Char` are plain `char`
  (BaseTypes.h) and NameKeyGenerator's hash sign-extends through them, so
  native builds now compile with `-fsigned-char` on every target
  (`RTS_NATIVE_SIGNED_CHAR`, default ON, cmake/compilers.cmake, non-Windows
  only). An arm64 tree without it played the same CRCs (all names ASCII),
  so it is a guard, not a fix of an observed divergence. `wchar_t` is
  unsigned there too; nothing observed depends on it.
- `cpudetect` (WWLib) reads the system's memory only after CPUID: arm64 has
  none, so the memory was 0 bytes (`native_cpu_detect`; GameLOD's
  recommendation reads it). A native shadow patch
  (`wwlib-cpudetect-memory-nocpuid`) calls `Init_Memory` without CPUID too.
- The fatal-signal report: `__builtin_trap` (and `__debugbreak`) is BRK on
  arm64, which raises SIGTRAP where x86's UD2 raises SIGILL; SIGTRAP is
  handled on aarch64 (`TRAP_BRKPT` / `TRAP_TRACE` named). (45b, Astra's
  review: the handler returned from every SIGTRAP with a positive code, so a
  non-breakpoint trap would have carried on after its report. Only BRK,
  `TRAP_BRKPT`, returns now, and SIGTRAP is handled on every target.) Integer division
  by zero does not trap on arm64 (SDIV gives 0), so the test's fpe case
  raises SIGFPE itself there; its ill case is `UDF #0`, and a trap case was
  added. The pc is read from `uc_mcontext.pc`. The client's fault triggers
  (`RTS_NATIVE_CLIENT_RAISE`, W3DNativeMain.cpp) the same way: on arm64 its
  fpe divided by zero and ran on to client_signal.sh's limit, its ill
  reported SIGTRAP; fpe now raises SIGFPE after the division there (the
  report says SI_TKILL, raised by the process itself), ill is `UDF #0`,
  and `native_retail_zh_client_signal_trap` (`__builtin_trap`: SIGTRAP /
  TRAP_BRKPT on arm64, SIGILL on x86-64) is new on both.
- swscale's NEON YUV-to-RGB converters round 24-bit RGB differently from its
  other formats (white 255 as 253; the four formats disagreed by more than
  1 in a third of a frame's pixels: `native_retail_movie_faults`). On
  aarch64 the player asked for `SWS_ACCURATE_RND` (MoviePlayback.cpp).
  **Corrected in 45b** (Fable's review): the flag took every format off
  swscale's NEON converters, the 32-bit one the game draws too, which then
  differed from x86-64's by more than 2 in thousands of pixels (white, Y 235,
  as 253); the odd one was only 24-bit RGB (no NEON yuv420p to bgr24). The
  flag is gone; R8G8B8 is converted as X8R8G8B8 and packed, on every target.
- FFmpeg decodes Bink audio differently on arm64 (its float transform:
  EA_LOGO's s16 adler32 is 0x31fba1ec on arm64 FFmpeg 8.0.1, 0x6e2243d4 on
  x86-64 8.0.1 and 9.0.2; 0xa51043cf on arm64 with `-cpuflags 0`). Batch 45
  guessed FMA contraction in FFmpeg's C code and added
  `Data/retail_movies_<game>_aarch64.tsv`. **Corrected in 45b** (Fable's
  review): the hash depends on the SIMD path, not the architecture. x86-64
  gives different hashes by `-cpuflags` (AVX, AVX2), so the x86-64 table held
  only on AVX2 CPUs, and FFmpeg's C code gives 0xa51043cf on x86-64 too (the
  C-path table made on x86-64 equals arm64's `-cpuflags 0` value). arm64's
  main difference was swresample's NEON float-to-s16 conversion. One table
  now, made and checked with SIMD off (batch 45b).
- Test tools under cross builds: `nm`, `readelf` and `ldd` of the host do
  not read the target's files. `native_d3d8_shim_clash`,
  `native_client_*_exports` and `native_render_backend_no_libm*` take the
  toolchain's (`NM=${CMAKE_NM}`, `READELF=${CMAKE_READELF}`), and
  client_exports.py lists the libraries with the client's program
  interpreter (`ld-linux-aarch64.so.1 --list`) when ldd cannot.

**What only the emulator broke** (each checked by running the x86-64 build
under qemu-x86_64, which fails the same way where the native run passes;
the tests detect an emulator by `/proc/self/exe` differing from
`/proc/thread-self/exe` and say so in their output):

- `native_fatal_signal`: pipe-full, pipe-race and refault are skipped
  (qemu-user does not interrupt a blocked write with the report's alarm, and
  re-faults differently). The other cases ran.
- `native_worker_process`: qemu-user runs posix_spawn's `CLONE_VFORK` as a
  fork, so an exec failure is not reported to the parent; under an emulator
  the missing executable's worker must end with 127 instead.
- The driver's `--run` parent check: under binfmt the parent's
  `/proc/PID/exe` is qemu; it now also accepts a parent that maps the
  driver's executable (Tests/Native/Headless/engine_main.cpp). (45b: only
  when the process itself runs under an emulator.)
- Speed: the W3D client's matches over llvmpipe run about ten times slower
  (a 300 s match took an hour). `RTS_NATIVE_TEST_TIMEOUT_SCALE` (a cache
  integer, default 1: nothing changes) multiplies the native tests' ctest
  TIMEOUT (Tests/Native's own; **corrected in 45b**: not "every": the Memory
  and LZHL suites' 11 tests were left at 1x until 45b) and, through `RTS_W3D_TEST_TIME_SCALE` (pinned in
  w3d_display.cmake), the W3D drivers' guards of real time
  (`w3dframe::testTimeScale`: settleUi's limit, the match, input and
  display-mode drivers' `framesUntilSeconds`, the movie test's window movie
  and the menu before it); the arm64 tree used 10. The
  intro test's logo must draw 20 frames within 10 s of real time: under
  qemu-aarch64 the first frames take seconds (llvmpipe's shaders compiled
  by an emulated LLVM; even the sizzle draws 549 of its 1961 frames), so
  under an emulator those two thresholds are not checked (it says so); the
  logo must still play to its last frame with its clock. The x86-64 build
  under qemu-x86_64 draws 94 of 96 and passes them, so this one is the
  aarch64 emulation's speed, not shown by the x86 cross-check.
- Not the emulator's nor arm64's: the match test typed the default player
  name back and expected its whole length, but the name is the machine's
  and the retail entry holds 11 characters (MAXLEN 12): a container's
  12-character host name failed it on any architecture. It now expects at
  most the entry's room.

**Engine bugs the arm64 runs found** (on every platform; native shadows,
the originals unchanged):

- `native_retail_zh_w3d_display_windowed` crashed (SIGSEGV) on arm64:
  FadeTransition's `FADETRANSITION_FADE_IN_9` called `m_win->winHide`
  after the window had been destroyed mid-transition
  (`GameWindow::~GameWindow` -> `TransitionWindow::unlinkGameWindow` nulls
  the transition's `m_win`). The emulator's slow frames made the window's
  teardown land inside the fade. Shadow patch
  `transitions-fade-unlinked-window`. **Corrected in 45b** (Fable's and
  Astra's reviews): the record said "every other case of every style checks
  it", which is false. TextType, CountUp, FullFade, TextOnFrame and
  MainMenuMediumScaleUp dereference `m_win` unchecked too, and the guarded
  fade never finished (its end waits for a window), so the handler never
  started its pending group. 45b replaced the patch with a root fix in
  TransitionWindow.
- `native_retail_zh_engines_agree`'s W3D engine stopped on arm64 with
  glibc's `*** buffer overflow detected ***` on replay 15-07-24:
  `GameFileClass::Set_Name` (`<game>/.../W3DFileSystem.cpp`) `sprintf`s the
  user data folder (under the run's root, whose path the test makes 191
  characters long) into its `_MAX_PATH` (260) `m_filePath` when a texture
  is not found in the data (a road texture here). Ubuntu's GCC defines
  `_FORTIFY_SOURCE=3` at -O2 and the host's Arch GCC does not, so only the
  arm64 (Ubuntu cross) tree checked it; on x86-64 the write ran on into
  the adjacent `m_filename` silently, inside the object, where ASan does
  not look (a 359-character root under the x86-64 ASan tree reported
  nothing). Shadow patch `w3dfilesystem-bounded-path` (both games): every
  `sprintf(m_filePath, ...)` there is an `snprintf` bounded by the buffer;
  a truncated path names no file, as strlcat's truncation of the name
  already did. Found by an `LD_PRELOAD` probe printing the backtrace on
  SIGABRT (gdb's stub under qemu-user did not stop, and no core survived);
  `build/a45-runs/fortify/long.sh` reproduces it (60 frames, a 191-character
  root). A root that long still loses the screenshots (their path is
  `_MAX_PATH` too, as on Windows); not changed.

**Replay CRCs across architectures.** Identical. The headless driver
prints the CRC after every logic frame with `RTS_REPLAY_CRC_EVERY_FRAME=1`
(pinned in w3d_display.cmake's environment list); both flatten replays and
every Windows replay of both games (`GeneralsReplays`, Zero Hour 1.04 and
Generals 1.08) were played with it on the arm64 -O2 tree and the x86-64 -O2
tree: 18 replays (2 flatten, 10 Zero Hour, 6 Generals), 807,400 logic
frames, every CRC the same on both, in order (`build/a45-runs/crc_cmp.sh`
compared the `crc-every:` and summary lines). The Windows recordings
mismatch their VC6 CRCs natively (known: retail_windows_replays.sh), and
the two architectures keep agreeing frame by frame after that mismatch to
the replays' ends. The coverage tests' `.crc` files (Zero Hour 17 files,
351 lines; Generals 14, 289) and the skirmishes match x86-64's too, also
in an arm64 tree built with unsigned `char`. Nothing had to change for it:
`-ffp-contract=off` was already set for every non-MSVC build
(cmake/compilers.cmake), and the retail-compatible math (glibc's double
functions rounded to float) gave the same results on both in every frame
played; glibc does not promise that for every input (x86-64 glibc picks FMA
variants of some functions at run time), so a replay outside this set could
still differ.

**Tests.** `ctest_matrix.sh -j 4 --long`: the arm64
-O2 tree (cross, under qemu-user, `-DRTS_NATIVE_TEST_TIMEOUT_SCALE=10`)
244 tests, 241 passed and 3 failed at 3db503b14 (11 h 8 min): the two shadow
tests' UBSan probes could not start (the cross image lacked the arm64
`libubsan.so.1` on the loader's path: `libubsan1:arm64` added to
Dockerfile.cross) and `generals_w3d_movie`'s window movie (800 Bink frames,
every one decoded) did not reach its end within 120 s of emulated real
time (that wait scaled: bfc8af8a5); those three rerun at bfc8af8a5 passed
(with `zh_w3d_movie`), so 244 of 244. x86-64 GCC -O2 244 of 244 and GCC
ASan+UBSan 232 of 232 (`-j 3`) at 3db503b14, and both trees' movie and
shadow tests again at bfc8af8a5 (5 of 5 each); 0 skipped anywhere. The skips under the emulator, each printed by the test
and each failing the same way for the x86-64 build under qemu-x86_64
(except the intro logo's thresholds, see above): fatal_signal's pipe-full,
pipe-race and refault; worker_process's failed start (checked as exit 127
instead); the intro logo's 20 drawn frames and 10 s. Two earlier arm64 runs
were stopped: the first at the W3D tests (their ctest limits, 1x), the
second when the match test's 1800 s guard of real time and its typed name
failed (the name: a 12-character container host name, a test bug on any
architecture, fixed). A third was stopped after 172 tests (171 passed;
`w3d_display_windowed`, the FadeTransition crash above, failed) once the
fortify stop in `engines_agree` was understood, so that the last run is of
the final code. The arm64 native userland (an arm64 container,
everything emulated) passed the 8 tests run there (cpu_detect,
headless_engine, fatal_signal, both games' skirmish and replay, a flatten
replay).

**Windows text.** `-E -P` of all 2035 units of both MinGW trees
(build/b23-mingw, build/b14-mingw-rel of the main checkout) identical to
dd7c46d11 (a `git archive` base snapshot and this worktree swapped into
their compile commands, `__TIME__` / `__DATE__` fixed): 0 differ in either.
Every change is in non-Windows CMake branches, native-only files, a
native shadow patch or Tests/Native, which the Windows trees do not
compile. The full check ran mid-batch (after 5e8fde6a5); every file
changed since 5e8fde6a5 (shadow patches, NativeShadow.cmake,
MoviePlayback.cpp, W3DNativeMain.cpp, Tests/Native, the Dockerfile) was
looked up in both trees' compile commands: none is compiled there.

**macOS arm64** (no Mac here; by reading the code): no bwrap, so the
retail tests skip unless `RTS_HEADLESS_ISOLATION=off`; the driver's `--run`
check, the emulator probe and several tests read `/proc`; the fatal-signal
report's backtrace and pc are glibc / Linux only (macOS would want
`uc_mcontext->__ss.__pc` and its own backtrace); GLWindow.cpp (the shim's
window) does not set `SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG`, which
GLDevice.cpp sets on `__APPLE__` and macOS needs for a 3.3 core context;
`_NSGetArgv` and the other `__APPLE__` paths have still never compiled;
the macOS presets build no client; SDL3, OpenAL Soft and FFmpeg would come
from Homebrew. Apple's clang keeps `char` signed on arm64 and
`-ffp-contract` defaults to `on` there, so the same flags apply.

**Not done.** No ASan or TSan tree for arm64 (the preset exists; ASan
under qemu-user was not tried). No real arm64 machine, so no weak memory
ordering, no real GPU and no timing. The packaging scripts are still
amd64-only (`scripts/packaging/build-linux.sh` builds `linux-amd64-play`,
the deb's `Architecture: amd64`).

## Batch 45b: review fixes for batch 45 (2026-12-10)

Branch `t3/fix-45-reviews` from `port/64bit-review-fixes` (32e8a4396), with
batch 45 (`t3/linux-arm64-port-replay-crcs`, 6957a3ac9) merged first
(8af05d46c: two conflicts, both sides kept: `native_shadow.txt`'s hashes and
w3d_display.cmake's pinned variables). Not pushed. Fable's and Astra's
reviews of batch 45; the batch 45 record above is corrected in place where it
was wrong (marked "45b").

- **Transitions on a destroyed window, at the root** (both games). Batch
  45's patch guarded one case of one style (FadeTransition's
  `FADE_IN_9`); TextType, CountUp, FullFade, TextOnFrame and
  MainMenuMediumScaleUp dereferenced the null `m_win` too, and the guarded
  fade waited for a window to finish, so its group never finished and the
  handler never started the group asked for next (Astra's case). Now
  `TransitionWindow::unlinkGameWindow` deletes the style with the window
  (the style holds the window; there is nothing left for it to show or
  hide), and `TransitionWindow::update` skips a window without a style;
  `isFinished`, `reverse`, `skip`, `draw` and `getTotalFrames` already
  checked for none. A group with its last window gone is finished, one with
  others runs on with them. Shadow patches `transitions-window-unlinked` and
  `transitions-window-unlinked-update` (GameWindowTransitions.cpp, Core);
  batch 45's `transitions-fade-unlinked-window` is removed. A group
  re-initialised later looks its windows up again, as before (45c: and
  when the window is missing then, it got a style with a null window, the
  same crashes; fixed in batch 45c, which also keeps the screen fade's and
  the reverse sound's style after an unlink).
  `native_window_transitions` (and `_generals`, engine-linked): every style
  but CONTROLBARARROW (it needs the control bar) on a window beside a
  delayed companion fade, the window destroyed before forward frame 1, 2, 3,
  5, 9 or 14, before reverse frame 1, 2 or 5, or never; the group must
  finish forward and reversed and skip, each case in its own child process;
  and the handler case (group A's window destroyed at frame 1, 3 or 9, then
  group B asked for: B must start and run to its end). Checked by relinking
  the test with other objects of GameWindowTransitions.cpp: the original
  source fails 144 cases in both games (12 styles × 12; SCREENFADE and
  REVERSESOUND never touch the window), the delete without the update
  guard 168 (segfaults: the companion keeps the group updating), the guard
  without the delete 144; the patched copy passes. The test's windows keep
  their user data (the headless `GameWindowDummy` returns none, so the text
  styles there type and count nothing), and its TYPETEXT text is 30
  characters or more: TextTypeTransition finishes only on frame 30, which
  TransitionWindow drives only when the text is that long (upstream; a
  shorter text's group finishes only by skip). Not changed.
- **SIGTRAP** (FatalSignal.cpp). Returning from the handler re-runs the
  faulting instruction only for a real fault; batch 45 returned from every
  SIGTRAP with a positive `si_code`. Now only arm64's BRK (`TRAP_BRKPT`, the
  pc on the BRK) returns to refault; every other SIGTRAP (a single step,
  `TRAP_TRACE`, a queued one, x86's int3) is reported and re-raised. SIGTRAP
  is handled on every target, not only aarch64: x86-64 clang's
  `__debugbreak` is `__builtin_debugtrap` (int3, SIGTRAP / SI_KERNEL with
  the pc after it, so returning would carry on past it), named in the report
  as "a breakpoint instruction (x86's int3; the pc is after it)". GCC's
  `__debugbreak` is `__builtin_trap` (UD2, SIGILL) on x86-64, unchanged.
  `native_fatal_signal`: a new `trap` case on x86-64 (int3) and
  `trap-trace` on every target (SIGTRAP with `TRAP_TRACE` queued to the
  thread by `rt_tgsigqueueinfo`: reported and re-raised once). Batch 45's
  FatalSignal.cpp relinked into the test fails both (on x86-64 SIGTRAP was
  not handled).
- **swscale** (MoviePlayback.cpp). `SWS_ACCURATE_RND` is gone (it moved
  every format off NEON on arm64). R8G8B8 is converted as BGRA (X8R8G8B8)
  into the scratch rows and packed to B, G, R, on every target, so it is
  the 32-bit picture to the bit. `native_retail_movie_faults` checks that
  R8G8B8 equals BGRA's B, G, R exactly (it allowed 1 before), and a short
  R8G8B8 pitch is refused.
- **Bink audio tables.** One table per game, made with FFmpeg's SIMD off:
  `movie_reference.py` runs ffmpeg with `-cpuflags 0`, and the test calls
  `av_force_cpu_flags(0)` before decoding (it prints so). Remade on x86-64
  (FFmpeg n9.0.2): the pictures' columns are unchanged against both old
  tables (the decode and conversion with SIMD off give the same frames);
  the sound hashes changed for every movie with sound (Zero Hour 49 of 70,
  Generals 33 of 33), EA_LOGO's to 0xa51043cf, batch 45's arm64
  `-cpuflags 0` value. The `_aarch64` tables are removed. The arm64 tree (FFmpeg 8.0.1 from
  Ubuntu's arm64 packages, under qemu-user) passes both games' movie tests
  against the same tables, pictures and sound.
- **Set_Name's overflow, a test** (`native_w3d_file_paths`, both games):
  the user data folder is put more than 300 characters deep (XDG_DATA_HOME
  under the fixture; 45c: five 60-character folders below the scratch root,
  522 characters at Fable's root, past both buffers; batch 45c builds it to
  330 whatever the root), and a missing `.tga`, `.dds` and `.w3d` are opened
  through `GameFileClass`: the name must come back unchanged, the path must
  end inside its buffer, and the file must not be found. With batch 45's
  `w3dfilesystem-bounded-path` reverted in the shadow copy (relinked), it
  fails on x86-64 in both games (the path runs over into `m_filename`, which
  then reads "ccc…2/ddd…"); no `_FORTIFY_SOURCE` is needed to see it.
- **Timeout scale.** The Memory and LZHL suites' 11 tests are scaled too
  (Tests/Native/CMakeLists.txt walks their directories with CMake 3.28's
  `DIRECTORY` test properties): in the arm64 tree (scale 10) they are 300 s
  and 600 s, in the x86-64 trees 30 s and 60 s as before.
- Smaller: one `userModeEmulator()` (Tests/Native/user_mode_emulator.h) for
  worker_process, fatal_signal, the W3D drivers and the headless driver;
  `RTS_W3D_TEST_TIME_SCALE` is set in every tree's client environment (at 1
  an ambient value reached client_smoke.sh and client_signal.sh); the
  driver's `--run` check accepts a parent by its maps only when the driver
  itself runs under an emulator; `CMAKE_SYSTEM_PROCESSOR` is normalised for
  the tests (`rts_test_processor`: macOS's arm64 is aarch64, amd64 is
  x86_64).
- **Recorded, not changed:** a float-to-integer cast out of the integer's
  range is undefined, and x86-64 and arm64 give different results (x86's
  `cvttss2si` gives INT_MIN, arm64's `fcvtzs` saturates). An engine built
  with `-fsanitize=float-cast-overflow` played all 18 replays (807,400
  frames) with 0 reports (Fable's review), so the CRCs do not depend on
  it today; a replay that reaches such a cast could differ between the
  architectures.

- **SIGTRAP under qemu-user:** qemu takes a queued host SIGTRAP with a
  kernel code as its own ("QEMU internal SIGTRAP") and ends the process
  before the guest's handler runs; the x86-64 build under qemu-x86_64 fails
  the same way. `trap-trace` is skipped under an emulator (it says so), so
  the arm64 side of the change (TRAP_TRACE re-raised, TRAP_BRKPT returned
  to) ran only as code; the BRK case (`trap`) passes there as before.

**After the merge, arm64 again.** Per-frame CRCs of the merge (8af05d46c,
both trees built from a snapshot of it; 45b's later changes touch no game
logic): the 18 replays (2 flatten, 10 Zero Hour, 6 Generals), 807,400 logic
frames, every `crc-every:` and summary line identical between the arm64
tree (qemu-user) and the x86-64 -O2 tree (crc_cmp.sh: 815,519 lines).
`native_shadow_vc6_sites` and `native_vc6_crt_math` pass in the arm64 tree
of the final code, with the movie tests, the new tests and the Memory and
LZHL suites.

**Tests.** `ctest_matrix.sh -j 4` at 1e6bbd3a4: x86-64 GCC -O2 (`--long`,
every option) 250 of 250; GCC ASan+UBSan (`--long`) 238 of 238; the default
preset (`linux-amd64-experimental`, no options) 99 of 99; 0 skipped in each.
The arm64 -O2 tree (cross, qemu-user, scale 10, `--long`, at 1e6bbd3a4):
250 tests, 249 passed, 0 skipped, 1 failed, in 9 h 53 min. The failure was
`native_retail_zh_w3d_intro_skip`. An engine frame took about a third of a
second there, so the waits around the click carried the 96-frame logo from
frame 51 to 90, and ESC's close at frame 95 could not be told from the
logo's own end (its sound had run out too). Batch 45's run passed it by
timing. 62666c50a counts the click's two frames within its 0.4 s; under an
emulator, ESC's skip and the sound check are judged only when the logo
would not reach frame 90 within the 4 frames allowed, and otherwise the test
says so. After it, the six intro tests pass in both trees. On arm64 ESC was
judged and closed the logo at frame 72 (Zero Hour) and 59 (Generals).

**Windows text.** `Tests/Native/tools/windows_epp_hash.py` on both MinGW
trees of the main checkout (build/b23-mingw, build/b14-mingw-rel), their
compile commands swapped to a `git archive` snapshot of 32e8a4396 and to
this worktree (response files expanded, PCH headers rewritten, `__TIME__` /
`__DATE__` fixed, `-fmacro-prefix-map` for `__FILE__`): 2035 units each, 0
differ, 0 failed to preprocess. Every change is in a native shadow patch,
native-only CMake, a native-only source (FatalSignal.cpp,
MoviePlayback.cpp) or Tests/Native.

**Open.** No real arm64 machine (as in 45). The arm64 TRAP_TRACE path is not
run under the emulator (above). TextTypeTransition with a text under 30
characters never finishes by itself (upstream; groups end by skip).

## Batch 45c: review fixes for batch 45b (2026-12-10)

Branch `t3/fix-45b-reviews` from `t3/fix-45-reviews` (ca7aae26d). Not
pushed. Astra's and Fable's reviews of batch 45b; batch 45b's record above
is corrected in place where it was wrong (marked "45c").

- **The movie conversion's own reference** (Astra). The retail tables'
  picture digests are of the decoded planes, before the conversion, and
  `native_retail_movie_faults` compares the four formats only with one
  another, so batch 45's `SWS_ACCURATE_RND` on arm64 (every pixel of the
  game's 32-bit format changed) passed both. `movie_reference.py` adds three
  columns, `bgra_first`, `bgra_mid`, `bgra_last`: the zlib adler32 of the
  first, middle and last frame as ffmpeg's swscale converts them to BGRA
  (`-sws_flags bilinear` as the player asks, `-cpuflags 0`), and
  `native_retail_<game>_movies` converts those frames to X8R8G8B8 and checks
  them against it. Both tables remade with FFmpeg n9.0.2: the 19 old columns
  unchanged. Mutants (the test relinked with batch 45's MoviePlayback.cpp,
  8af05d46c): on arm64 under qemu every movie fails (Zero Hour 70 of 70,
  Generals 33 of 33; the faults test still passes, as Astra saw); on x86-64
  that file's X8R8G8B8 conversion is today's (its flag was arm64's only) and
  passes; the
  same file with the flag on every target fails 33 of 33 on x86-64. The
  check runs with FFmpeg's SIMD off (the table's); the SIMD pictures (the
  game's) are compared with nothing but one another (the faults test).
- **The SIMD sound the game plays** (Fable). `runRetail` decodes with
  FFmpeg's C code since 45b; now each movie with sound is decoded once more
  with the CPU's flags (`av_force_cpu_flags(-1)`, then 0 again; the decoder
  thread is joined in between): the same number of samples as the C code's,
  each within 1 of it. x86-64 (AVX2, flags 0x7fd3db): Zero Hour 49 movies,
  153,822,720 samples, 53,491 differ by 1; Generals 33, 90,720,000, 43,700.
  arm64 under qemu (NEON, 0xf60): 75,162,525 and 44,911,831 differ by 1 (about
  half; none by more). Cost: in the -O2 matrix Zero Hour 46 s and Generals
  25 s; arm64 under qemu 291 s and 165 s (45b's review: 200 s and 121 s).
- **A transition group initialised without its window** (Fable). Upstream's
  `TransitionWindow::init` gives the style a null window when the window
  does not exist (never made; or destroyed, and then the handler's
  `setGroup` sets the same group again, or `reverse(name)` initialises a
  group that is neither current nor pending): BUTTONFLASH, WINFADE,
  MAINMENUSCALEUP, FULLFADE, TEXTONFRAME, MAINMENUMEDIUMSCALEUP and
  MAINMENUSMALLSCALEDOWN crash, FLASH, WINSCALEUP, TYPETEXT, COUNTUP and
  SCORESCALEUP never finish. New shadow patch `transitions-window-missing`:
  init makes no style then (45b's update guard skips it, the group
  finishes). SCREENFADE and REVERSESOUND never use their window (the screen
  is faded, a sound played): they keep their style without one, at init and
  now also after an unlink (45b deleted it there), as in the Windows build.
  Not reachable with retail data as far as Fable found.
  `native_window_transitions` (both games) looks windows up as the client
  does (`GameWindowManager::winGetWindowFromId`; the headless dummy answers
  some window for a missing name, which hid this) and adds four cases per
  style: the window never made (the group run both ways and skipped), and
  through the handler: the group set without its window, the same group set
  again after its window went at frame 3, and B set, A's window gone, then
  `reverse("GroupA")`; each must finish and then let group B run to its end.
  Each child has a 60 s alarm. Relinked with other sources (both games
  alike): upstream's fails 192 cases, 45b's shadow 66 (the 48 new cases of
  the 12 window styles, and 18 for SCREENFADE and REVERSESOUND losing their
  style), the unlink change without the init patch 48; today's passes 239.
- **trap-trace's syscall** (Fable). The child checks `rt_tgsigqueueinfo`'s
  result: refused, it prints the errno and exits with its own status, and
  the parent says it skipped the case. The report names `TRAP_BRANCH`,
  `TRAP_HWBKPT`, `TRAP_UNK` and `TRAP_PERF` too (where the C library
  defines them; `native_fatal_signal` checks the names).
- **Set_Name's fixture** (nit). Batch 45b's XDG_DATA_HOME was five
  60-character folders below the scratch root: 522 characters at Fable's
  root, so a reverted format ran past `m_filename` too. It is now built to
  330 characters whatever the root (the user data folder 375 in Zero Hour,
  331 in Generals), and the test checks that the longest path fits in the two
  buffers together. With `w3dfilesystem-bounded-path` reverted (relinked) it
  fails in both games by the name alone ("ccc…2/ddd…3/…"), no crash.

**Tests.** `ctest_matrix.sh -j 4 --long` at 539e53d63: x86-64 GCC -O2
(every option) 250 of 250; GCC ASan+UBSan 238 of 238; 0 skipped in each.
(A first ASan run caught the new SIMD pass reading the movie's `Info`, a
reference into the closed player, after closing it: fixed before these runs.)
arm64 (cross tree `linux-arm64-release`, scale 10, only the changed tests'
targets built, qemu-user): `native_retail_zh_movies`,
`native_retail_generals_movies`, `native_retail_movie_faults`,
`native_fatal_signal`, `native_window_transitions` (and `_generals`),
`native_w3d_file_paths` (and `_generals`): 8 of 8 passed; the three movie
tests again after the fix above: 3 of 3. No engine logic
changed beyond the transitions (GUI), so no arm64 matrix or CRC run.

**Windows text.** `windows_epp_hash.py` on both MinGW trees of the main
checkout (b23-mingw, b14-mingw-rel), base a snapshot of 32e8a4396, head this
worktree (the 45b method): 2035 units each, 0 differ, 0 failed to
preprocess. Every change is in a native shadow patch, FatalSignal.cpp
(native-only) or Tests/Native.

**Open.** The game's SIMD pictures have no independent reference (above).
No real arm64 machine; the arm64 TRAP_TRACE path still does not run under
qemu (45b).

## Batch 46: native save and load (2026-12-11)

Branch `t3/native-save-load` from `port/64bit-review-fixes` (da0d31d68). Not
pushed, not reviewed. Handoff item 3 ("Save/load over retail data"):
both games save and load natively (in game, from the main menu, and in a
new process), and a loaded game continues with the uninterrupted game's
CRC at every frame. Details: `headless-milestone.md`, batch 46.

**The mechanism.** The file format is the engine's, byte for byte
(RETAIL_COMPATIBLE_XFER_SAVE, the retail snapshot versions), plus one
block of its own registered last, `CHUNK_NativeLogicState`
(`Core/GameEngine/Source/Common/System/SaveGame/NativeSaveState.cpp`,
native builds only), which a Windows build skips as an unknown block. It
holds the logic state the format leaves out, restored after everything
else has loaded, and a side channel: where a snapshot's retail version
drops a field (or no version saves it), a NativeShadow patch hands it to
the side channel at that point in the xfer, and the load reads the native
block ahead so the same xfer reads it back. A save without the block (a
Windows one) loads as on Windows. The headless engine's draw modules and
terrain visual now write the W3D client's layout, so a Windows build and
the native W3D engine load headless saves.

**What broke, and the fixes.** First the crashes and refusals: the save
folder's separator (`Save\\` named a file), the map path compared
case-sensitively (every load refused), the headless modules' layout (a W3D
or Windows load failed in GameClient), the headless terrain's heights (a
load lost flattened ground). Then determinism. Every divergence found
traces to a gap that a Windows build has too (recorded here, not changed
there: the Windows text is identical, below). Restored natively:

- never saved: the logic random generator; the AI's groups and the next
  group ID; the pathfinder's request queue, its cells (type, pinched bit,
  obstacle, goal and position units), its zones' next recalculation frame,
  its examined-cells counter and its failover flag; each partition cell's
  threat and value, each object's cell and last threat and value; the
  order of the objects in each partition cell, and the partition's dirty
  list; the weapons' delayed damage; trigger area state, team entered
  flags, the script conditions' caches; the user's input enabled flag (a
  cinematic's "off": a load turned it on, and the retaliation message the
  client posts every second reached the logic); Zero Hour's retaliation
  mode;
- saved but rebuilt otherwise by the load: the ID counters (the load's own
  objects advanced them), the drawable list's order, a player's upgrade
  list (reversed), team members (reversed) and the team ID counter, the
  sleepy updates' heap order, the AI's attack priority sets (looked up
  before the script engine's block loads), the players' energy and radar
  (credited to the neutral player while the load ran: also the radar,
  power plant, cost modifier, science and player upgrades, tunnels,
  superweapon timers and supply lists, each patched not to run during a
  load);
- dropped by a retail snapshot version, or by every version (side
  channel): about twenty fields, among them a dozer's and worker's task and
  action machine, the turret's machine, an AI's path timestamp and moving
  flag (the retail xfer writes `m_isSafePath` twice), its blocked state and
  bump speed limit, an inactive body's die-called flag (the death ran
  again), horde membership, a dock's next action frame, a team prototype's
  production condition script (after a load every AI team's condition was
  evaluated at once), the guard machines' sub-states (their load
  post-process entered them again: a new attack, the nemesis taken again;
  the outer state's `AIGuardOuterState onEnter();` is a declaration), and an
  attack machine's states other than the current one (the format saves the
  current state only);
- wrong by the load itself: its closing partition update ran the shroud's
  pending unlooks a frame early and applied the frame's collisions a second
  time; an occupant taken out of the world lost its pathfinding cell, and
  one a script's border switch had put back in the partition stayed out;
  a weapon slot saved empty kept the dozer's mine-clearing weapon; a unit's
  goal cell moved by half a cell;
- found by the ASan tree: `Path::xfer` saves a value it never sets (4
  bytes of stack per path, also in Windows' saves; zeroed), the headless
  window manager's stand-in idle worker button freed by a load's reset and
  then enabled (Windows `-headless` too), `AIStateMachine::clear`
  dropping its goal squad undeleted (batch 39's leak, suppressed for the W3D
  campaign tests until now; the suppression is removed), and the headless
  audio manager keeping a level's customized sounds across a reset (a leak
  on the next load);
- byte stability only: maps keyed by pointer or hashed (the score keeper,
  attack priority sets, control bar and buildable overrides, team and
  player relations) are saved in name or ID order.

Differences by design in a save → load → save round trip, which the check
explains rather than fails on: the save date, the map name lowercased, the
script engine's fade-in, the sway's random phase, a drawable's previous
tint status and stealth look (TheSuperHackers' resets).

**Determinism.** Saved at a frame, then loaded in game and from the main
menu, compared frame by frame with the uninterrupted game (and in a new
process, `retail_saveload.sh`). Every case equal at every frame, and every
round trip byte-clean but for the differences by design:
Zero Hour: Tournament Desert (600 → 1200), Alpine Assault (900 → 1200),
Bitter Winter (1000 → 1500), Lone Eagle AI against AI (2500 → 3000 and
6000 → 7000), USA 1 (600 → 1200 and 2400 → 4000), GLA 1 (600 → 1200 and
3000 → 4500), China 1 (600 → 1200); Generals: Tournament Desert, Winter
Wolf, Lone Eagle AI against AI (2500 → 3000, 6000 → 7000), USA 1 (600 →
1200, 2400 → 4000), GLA 1, China 1 (900 → 2400). Each new case found a new
gap until the last round; more remain likely (TurretAI's force-attack bit
is one not yet seen to matter; another machine's idle states could be).

**Windows format.** VC6 (the zerohour-build image under Wine, batch 44's
method) with a scratch hook to save at a frame and dump CRC words (not
committed):

- VC6 `-headless` loads native saves of both games (headless and W3D
  client) and plays on; its CRC words at the next frames equal the native
  load's except the state the native block restores (the random seed, the
  partition's shroud words, the pathfinder queue, the AI groups) and the
  native fix of the empty weapon slot.
- The native engine loads VC6's saves of both games and plays on; at the
  next frames its words equal VC6's own except the seed and the shroud
  words (VC6's early unlook).
- So the layouts agree. A Windows save loaded natively behaves as on
  Windows: without the native block a load diverges as upstream's does.
  The tests load each native save without its native block (Windows'
  layout, `save_blocks.py --strip-native`). The VC6 saves are not committed
  (they are retail game state); two round-trip values of a VC6 save
  loaded natively (GameStateMap's value 8, the headless client's animation
  data) were not explained (a third, a path's 4 bytes, was the unset value
  above).

**Tests.** `native_retail_{zh,generals}_saveload`, `_saveload_ai`,
`_saveload_campaign` (label `retail`, not `display`;
`Tests/Native/retail_saveload.sh`): the save, the in-game and main-menu
loads with every frame's CRC, the round trip, a new process loading the
save (`--load-save`, `--saveload-reference`), and the save without its
native block. Engine options: `--save-at`, `--load-save`,
`--saveload-reference`, `--campaign`, `--mission`.
Matrix (x86-64, `ctest_matrix.sh -j 4`, 0 skipped in every tree): `-O2`
with `--long` 256/256; GCC ASan 242/242 (241 in the run: the Generals W3D
campaign test's leak expectation still counted the squad leak fixed here;
passed again once it no longer did); the default tree 102/102; Clang ASan
242/242. arm64 (cross tree `linux-arm64-release`, scale 10, the two
headless engines built, qemu-user): the six save and load tests passed,
and their per-frame CRC files equal x86-64's byte for byte. The ASan tree
found four problems the `-O2` runs did not show (above: the unset path
value, the freed idle worker button, the two leaks).

**Windows text.** `windows_epp_hash.py` on both MinGW trees of the main
checkout (b23-mingw, b14-mingw-rel), base a snapshot of da0d31d68, head this
worktree: 2035 units each, 0 differ, 0 failed to preprocess. Every engine
change is a native shadow patch, a native-only file
(`NativeSaveState.cpp`, the headless device, `AudioManagerDummy`) or in
`Tests/Native`.

**Open.** The native W3D engine's own round trip differs in client blocks
(GameClient's animation data, particles, trees, ghost objects) — loads and
CRCs are fine; not investigated. China 1's retail data has asset errors
outside the baseline (Generals 13, Zero Hour 3), so a China campaign test
would fail on those alone (none is added). The format of the native block
is version 1 and new; a later change must bump it (46b: version 2).

## Batch 46b: review fixes for batch 46 (2026-12-11)

Branch `t3/fix-46-reviews` from `t3/native-save-load` (50cd01bc7). Not
pushed. The review of batch 46 (its reviewer's scripts and setups in
`t3-b7ebd055…/build/r46-runs`) found nine causes of divergence, the tests'
weak coverage and the block's robustness. Every cause is an upstream gap a
Windows build has too; all are fixed natively (NativeShadow patches, the
native block or its side channel). The block is now **version 2**
(`[version][side size][side][state][CRC-32]`); version 2 fields go
through `rtsNativeSideXferSince(…, 2)`, so a version 1 save (batch 46)
still loads, without them. Details: `headless-milestone.md`, batch 46b.

**The findings.**

1. *A guard's return state lost its move-to base* (AIGuard.cpp, Zero
   Hour's AIGuardRetaliate.cpp; the tunnel network guard's return state,
   AITNGuardReturnState, saves its AIEnterState base already): `guard-return-base` carries the base (goal, path
   request) through the side channel. The four failing setups pass.
2. *A team's queued sequential scripts vanished* (only each chain's head
   was saved): `seqscript-side-chain` saves the chain. ZH AI 6000 and 18000
   pass.
3. *A second Avenger turret on every load* (Overlord's and Helix's payload
   made in `onObjectCreated` before xfer restores `m_payloadCreated`):
   `payload-load-overlord`, `-helix`, and the same pattern in
   GarrisonContain's initial roster and MobNexusContain: no payload is made
   while a load runs, so neither the object nor an ID is spent. ZH USA 4,
   GLA 5, China 5 pass.
4. *Team instances reversed*: the block's post-process puts each
   prototype's instances back in their saved order (the round trip of
   `CHUNK_TeamFactory` is clean in all setups).
5. *Reskinned units rebuilt their weapons*: the block restores the weapon
   set template the object's own template owns (`weaponset-native-save-
   friend`).
6. *A shell lost its launcher's bonus*: `side-dumbprojectile-bonus`.
7. *Path::computePointOnPath's cache dropped*: `path-side-cpop` (also the
   flight path's recent start).
8. *Pending zones calculated at once*: the block saves the zone tables as
   they were (cell zones, block zones, layer zones, the bridges' states)
   and restores them; the pending recalculation happens at its frame.
9. *Pathfinder::m_ignoreObstacleID*: in the block.
10. *Coverage*: `native_retail_{zh,generals}_saveload_wide` (labels
    `retail;long`), 111 setups in `Tests/Native/Data/saveload_setups.txt`
    (the review's 54 and 57 new: training, the challenge, every campaign
    mission at 2500, pairs of sides and generals to 18000;
    `--ai-factions F0,F1` is a new engine option). The revert sweep is
    below.
11. *Low priority*, all fixed: the minefield generator's wake frame
    (`minefield-side-wake`), a growing object's partition intersections
    (resized for the loaded geometry before the load's partition update),
    the brown-out edges a load fired (`brownout-load-quiet`), the Propaganda
    tower's inside list (`propaganda-inside-order`).
12. *Robustness*: the block is read whole before the load and checked: its
    size field, a CRC-32 of its contents, counts bounded by the bytes left
    before any resize. A newer version, a damaged block, a bad size, an
    empty block or a second copy is skipped with a note, and the save loads
    as a Windows save does. `retail_saveload.sh --damaged` (both games'
    Desert tests) loads eight damaged copies of the save in new processes
    and checks the note.
13. *Decisions*: **team-id-counter-max** stays. A native load continues
    with the uninterrupted game's team IDs, which is what the CRC checks
    need. A Windows save (no block) loaded natively hands out the next team
    the highest saved ID + 1, where Windows gives + 2. Saves are
    single-player, nobody compares CRCs across builds after a load, and the
    Windows numbering skips an ID. **SpectreGunship version 1**: patched
    (`spectre-v1-decal-skip`): the two raw 12-byte RadiusDecal structs are
    skipped and the decals are left as made, since their pointers were
    stale on Windows too. Not tested with a real version 1 save: no
    version 1 Spectre save was available.

**Found by the new setups** (all fixed the same way):
- Generals' airfield parking info built at load though the save had not
  built it yet (`parking-load-lazy-info`).
- A jet's takeoff lift and speed (`side-jet-takeoff-lift`).
- A challenge game's map name and its slots' accepted flags
  (`gamestate-portable-bare-name`, `gameinfo-load-unaccepted`).
- The attack move's unset command source: a Red Guard's AI capture
  stopped (`side-attackmove-command-source`).
- A duplicate superweapon timer (`specialpower-load-ui-saved`).
- The pathfinder's active area, unset until the next path queue
  (`m_logicalExtent`, in the block).
- An object made in the saved frame, put in its cells a frame early by
  the load's partition update. The block restores its last cell and takes
  it back out.
- A team prototype's own copies of its generic scripts, whose condition
  caches were lost (`team-generic-scripts`: Generals America against
  America ran "USA Alert Tank0" a frame later).
- An AI machine's idle move states (`aimove-native-save-friend`):
  `AIFollowPathState::onEnter` asks for its first path before it sets
  whether the goal is adjusted, so the path took the flag its last entry
  left. ZH 12000 Nuke against Toxin and Infantry against Air Force.

The round trip now also explains a drawable's previous tint status when a
tint ended in the saved frame. Upstream's load zeroes it; before this, the
check accepted it only when it equalled the tint status.

**Setups.** Fresh round on the final engine: all 111 setups (both games,
saved from frame 1 to 18000) pass. Every frame after the in-game and
main-menu loads has the uninterrupted game's CRC, and every round trip is
clean but for the differences by design.

Version 1 saves from batch 46's engine (both games: Desert, Lone Eagle AI
2500, the USA and GLA campaigns) load in a new process with every CRC
equal. Only the native block differs on resave, as version 2.

**Revert sweep.** `build/b46b-runs/rev3.py` builds scratch engines from x86-rel by
object-first relinking. In each, one patch's `.new` text is set back to its
`.old` text, or one restore step of the block is disabled. Each engine then
runs the setups until one fails: the tests' three, then the 111 wide ones
of its game. A kill is a CRC difference after a load, an unexplained round
trip, or a failed load.

- **Batch 46b's own** (50 mutants): 33 killed, 17 survive: 13 patch
  reverts and 4 block steps. In 9 of the 13 patch reverts, the cause the
  setups found is in the other game only:
  - attack-move source, sequential scripts, parking info, jet lift
    (Generals);
  - generic-script caches, superweapon timer, the garrison's initial
    roster (Zero Hour);
  - the challenge's map name and slots: Generals has no challenge.

  The other four are never reached at a save by any setup: a unit in a
  retaliation guard's return state (Zero Hour), a mob nexus's payload
  (both games), and a Helix's payload. Each is the same code as a
  mutant that was killed: AIGuard's return state, and Overlord's and the
  garrison's payload. Four block steps also survive: Zero Hour's bridge
  states, the dirty objects' last cells and their partition cells, and
  Generals' resize of the partition intersections. Each of these is
  killed in the other game.
- **Batch 46's patches** (the review's 124 reverts that build): 73 killed,
  51 survive (the review: 66 survived the six tests). The six whose
  reverts only the ASan tree detects (the idle worker button, the goal
  squad, Path's unset value) were not run again. Their patches are
  unchanged, and the review's ASan runs killed five of the six.

  The survivors are fields and guards of states that no setup has at its
  save. The side channel's:
  - experience tracker, weapon set pitch, poisoned, flammable, spawn,
    particle uplink, assault transport, the dozer's and worker's previous
    task, a jet's landing, money income;
  - guard sub-states (inner, outer, aggressor of each guard kind, the
    tunnel network's);
  - Generals' idle states.

  The load-quiet patches only matter when the object the load makes holds
  a cost modifier, a granted science or upgrade, a power plant bonus, a
  missile launcher's sound, a supply center or a tunnel. Also surviving:
  Zero Hour's team relation order and Generals' empty weapon slot.

  A survivor is not shown harmless: no setup reached it.
- **Batch 46's block steps** (54 that build; the drawable-order mutant
  does not compile): 46 killed, 8 survive (the review: 15 of 53). Each
  object's trigger area position and entered frame, the cells' threat,
  and the players' radar flag survive in both games. The load rebuilds
  the same values in every setup (the round trip, which writes them as
  they stand, is clean).

With the wide setups, 59 of batch 46's 178 reverts and steps survive.
The review found 81 of 177 surviving the six tests. Counting 46b's too,
76 of 228 survive.

**Tests.** `ctest_matrix.sh -j 4`, x86-64, 0 skipped in every tree:
`-O2` with `--long` 258/258 (the two wide tests: Generals 270 s, Zero
Hour 492 s); GCC ASan 242/242; default 102/102; Clang ASan 242/242.

arm64 (cross tree `linux-arm64-release`, the two headless engines,
qemu-user): the six save and load tests passed, the Desert ones with
their eight damaged loads. Four late-found setups were also run on both
architectures: Generals GLA 2 at 2500, Zero Hour Nuke against Toxin and
Infantry against Air Force at 12000, Generals America against America
at 12000. Their per-frame CRC files are byte-identical to x86-64's. The
wide tests were not run on arm64 (about ten times slower under qemu).

**Windows text.** `windows_epp_hash.py` on both MinGW trees of the main
checkout (b23-mingw, b14-mingw-rel), base a snapshot of da0d31d68, head
this worktree (the batch 46 path-swap method): 2035 units each, 0 differ,
0 failed to preprocess. Every engine change is a NativeShadow patch,
`NativeSaveState.cpp` (native only) or `Tests/Native`.

**Open.** - The sweep's survivors above: no setup reaches them. The fixes are
  still there, but the tests do not guard them.
- Not checked against VC6 again this batch. The block is now version 2
  and checksummed, and a Windows build skips it as an unknown block (as in
  batch 46). The engine's own blocks keep their layouts.
- SpectreGunship version 1 is untested with a real save.
- Batch 46's open items stand: the native W3D engine's round trip in
  client blocks, the two unexplained values of a VC6 save loaded
  natively, and China 1's asset errors.
- More setups may still find more gaps. The last two rounds found one
  each (the idle move states and the generic scripts), then 111 of 111
  passed.

## Batch 46c: review fixes for batch 46b (2026-12-11)

Branch `t3/fix-46b-reviews` from `t3/fix-46-reviews` (bee0d28fb). Not
pushed. The review of batch 46b (Fable) found sixteen problems. Every
cause is an upstream gap a Windows build has too, and each is fixed
natively: NativeShadow patches, the native block or its side channel. The
block is now **version 3**. Version 3's side fields go through
`rtsNativeSideXferSince(…, 3)`, so version 1 and 2 saves still load
without them. How the new gaps were found is in `headless-milestone.md`,
batch 46c.

**The findings.**

1. *Stray mines for the Infantry general's bunker.* GrantUpgradeCreate's
   object branch gave the upgrade while the load built the object
   (`grantupgrade-load-object`, both games). Iron Dragon 3000 and
   Tournament Urban 11000 pass. The onCreate/onObjectCreated family (the
   hooks a load runs; onBuildComplete does not run then) was swept again:
   - Payloads, the tunnel, the supply buildings and the upgrades were
     already guarded by 46 and 46b's load-quiet patches.
   - CashBountyPower only raises its player's bounty to the value the
     player already has.
   - VeterancyGainCreate sets a unit's starting level, and at Elite that
     gives `Upgrade_Veterancy_ELITE` (the inherited AutoHeal). It is left
     unguarded: the object's own xfer then restores its level, weapon set,
     upgrades and module state. No setup reaches an Elite-start unit at a
     save, so it is listed as open.
   - The rest change only the object being made, and its xfer overwrites
     that.
2. *EMPUpdate saved nothing.* `emp-side-state` saves its five fields and
   its UpdateModule wake frame through the side channel. Zero Hour's
   LeafletDropBehavior, in the same file, did not save its wake frame
   either (`leafletdrop-side-state`).

   A rejected heap order, and any other state the block's restore cannot
   put back, is now a load problem: the release build logs it, and the
   save and load checks fail on it (`rtsNativeLastLoadProblems`).
3. *Cargo planes blew up after a load.* `headoffmap-side-facing` (Zero
   Hour's DeliverPayloadAIUpdate.h).
4. *The Generals paradrop.* `deliverpayload-side-distance` saves the last
   approach distance and the pre-open distance.
5. *The bunker buster's victim.* `bunkerbuster-side-victim`.
6. *The spawner's next template* (an Angry Mob's next member) and its wake
   frame: `spawn-side-template-index`, both games.
7. *The AI special power check frame.* The block saves the script
   conditions' parameters.
8. *Cached heights above terrain.* The block saves each object's cached
   angle and heights, and their flags; Thing.h makes the block a friend
   (`thing-native-save-friend`).
9. *PhysicsBehavior::m_lastCollidee.* `physics-side-last-collidee`.
10. *Partition cell membership.* The block restores each object's exact
    cells, not only their order. Flooded Plains 10300 passes.
11. *The formation ID counter* is in the block. Setups make a formation
    after the load (`form-*` in the scenarios).
12. *Saving was not neutral.* Object::xfer set the transform while saving,
    which re-derived the cached angle and dirtied the partition. It no
    longer does (`object-save-no-transform`). Phase 3 of every check makes
    a second save in the main menu's loaded game: the uninterrupted game
    has no such save, so every CRC after it checks that a save changes
    nothing.
13. *Block edge cases.*
    - A failed load's cleanup no longer crashes: the destroy list takes a
      stale sleepy-heap index from the heap's array
      (`gamelogic-destroy-stale-index`, both games). This also covers a
      damaged `CHUNK_GameLogic`, which predates 46b.
    - A version 2 block with version byte 1 is skipped with a note ("do not
      read as version 1"), not refused.
    - Checked: 99 damage kinds on a version 3 save of each game and a
      version 2 save of Zero Hour, each loaded in a new process (297 loads):
      0 crashes. A side channel that is garbage behind a valid checksum is
      refused cleanly (loadGame returns 6, no crash).
    - `retail_saveload.sh --damaged` gained `version1` and `side-zero`.
14. *A garrisoned stinger soldier's cell.* The batch 46b patch
    `aiupdate-load-goal-cell` now keeps the saved cell (a container moves
    its riders without Pathfinder::updatePos). The second round trip
    catches it (`sc-gen-stinger-500`).
15. *RadiusDecal without a shadow manager* (headless):
    `radiusdecal-no-shadow-manager`. The local player's delivery
    superweapons no longer crash.
16. *Sweep survivors.* Generals GLA 3 at 6500 is in the wide setups, and
    the guard scenarios (both games) are in the scenario tests. Their
    reverts are now killed:
    - jet take-off lift: by f-gen-GLA3-6500 (a CRC at 6501);
    - Generals' and Zero Hour's guard inner state, and Zero Hour's
      aggressor state: by sc-*-guard-150/250 (the second round trip).

**Found by the new setups and scenarios** (all fixed the same way):
- TunnelTracker's nemesis and its age (`tunneltracker-side-nemesis`).
- Whether an object was in the partition (the block): Generals training
  at 1300.
- TurretAI's victim team when the attack began
  (`turretai-side-victim-team`, `turretai-load-victim-team`). The team goes
  through the side channel as a live team ID (`rtsNativeXferTeamRef`),
  resolved after the load.
- ScoreKeeper's count entries for a template's override
  (`scorekeeper-side-override-save`, `-load`).
- Zero Hour's AnimationSteeringUpdate turn state
  (`animsteer-side-state`). A vehicle's rider was redeployed after a load.
  The campaign test `native_retail_zh_saveload_campaign` (USA 0, save at
  600) reaches it through this batch's second save at 900, and it failed
  first in the arm64 run. It is the same on x86-64, and 46b's engine has
  the gap too: a plain save at 900 diverges at 910.

**Tests.**
- `saveload_setups.txt` now holds 273 setups (150 Zero Hour, 123
  Generals): 46b's 111, the review's fresh ones (other maps, seeds and
  generals, every campaign mission at five frames), and `o-*` lines at the
  frames where 46c's causes showed.
- New file `saveload_scenarios.txt`: 435 scripted scenarios (249 Zero
  Hour, 186 Generals). They cover EMP, Patriot under EMP, paradrop, cargo
  planes, bunker busters, mobs, guards, superweapons, two saves in a row,
  formations, building, and more.
- New tests `native_retail_{zh,generals}_saveload_scenarios` (labels
  `retail;long`).
- The script driver (`save_load_script.cpp`, `--saveload-script`) runs
  actions in every timeline, including after each load. A second round
  trip follows the second save.

**Setups.** On the final engine, in the -O2 matrix:
- all 708 setups and scenarios pass (wide: Zero Hour 150, Generals 123;
  scenarios: Zero Hour 249, Generals 186);
- every frame after every load equals the uninterrupted game's, including
  after the second save;
- every round trip is clean.

The engine before the AnimationSteeringUpdate fix had passed the other
707.

**v1/v2 saves.** Saves from batch 46's engine (version 1) and 46b's
(version 2) load in a new process with every CRC equal: Zero Hour and
Generals AI 3000, Zero Hour USA 1, Generals GLA 2.

**Revert sweep** (`build/b46c-runs/rev3.py`, scratch engines by object-first
relinking; each runs its game's share of the 708 setups and scenarios
until one fails):
43 mutants: each new patch reverted, or a version 3 block step
disabled, one game at a time, plus the four 46/46b reverts of finding 16.
34 are killed and 9 survive.

- **Killed by a CRC difference after a load:** EMP (both), paradrop distances, bunker buster, spawn (both), physics
  (Generals), tunnel nemesis (Zero Hour), turret team (Zero Hour), cargo
  plane facing, the turn animation, jet lift.
- **Killed because a save was not neutral:** the object save's transform
  (both games; the main menu's load with its second save).
- **Killed by a round trip:** cached heights, condition parameters,
  formation counter, object cells, partitioned flag (all in both games),
  the stinger's cell (Generals), score overrides (Generals), and the
  guard inner and aggressor states.
- **Killed by a load problem the block reported:** the live team ID (both
  games: "no team N"), and grant upgrade in Zero Hour (the sleepy update
  count: the stray mines' updates).
- **Crash:** RadiusDecal (both games, in the paradrop scenarios).
- **Checked by hand:** the destroy-list index. Its mutants crash on the
  side-zero damaged load, which `retail_saveload.sh --damaged` now
  includes.

Survivors, all with the patch kept:
- Generals' grant upgrade, tunnel nemesis and turret team: no Generals
  setup reaches them. The same code is killed in Zero Hour.
- Zero Hour's physics last collidee and the stinger's cell: no Zero Hour
  setup reaches them. Killed in Generals.
- Zero Hour's score overrides: no Zero Hour setup has a template override
  with counts. Killed in Generals.
- Zero Hour's leaflet drop: the lost wake frame only makes the drop's
  client particles again. Its update sleeps until the drop dies, so
  nothing in the logic changes.
- The deferred team lookup (both games): teams load before objects, so a
  lookup at the object's xfer finds the same team. The deferral is kept;
  it is harmless.

**Tests (matrices).** `ctest_matrix.sh -j 4`, x86-64, 0 skipped in every tree:
- `-O2` with `--long`: 260/260. The four new long tests took Zero Hour
  wide 1413 s, Generals wide 713 s, Zero Hour scenarios 934 s, Generals
  scenarios 572 s.
- GCC ASan: 242/242.
- default: 102/102.
- Clang ASan: 241/242. `native_retail_zh_w3d_campaign` failed on one
  unexpected assertion. Run again alone, it passed (322 s).
  - The assertion is upstream's `DeliveringState::onExit` debug check,
    "Not enough time for the doors to open to drop anything!". It fires
    when a map is torn down while a cargo plane is still delivering.
  - The W3D client runs a number of logic frames before the map changes
    that depends on wall-clock pacing, so whether a plane is mid-delivery
    then depends on load: here, the full matrix with the arm64 runs
    beside it.
  - This batch changes that code only in its xfer.

**arm64** (cross tree `linux-arm64-release`, the two headless engines,
qemu-user):
- The six save and load tests that are not long-labelled passed. That
  includes the Zero Hour campaign test, which failed before the
  AnimationSteeringUpdate fix (the same failure as on x86-64).
- 119 more runs on both architectures (`build/b46c-runs/arm/pair.sh`):
  the `o-*` setups and the first of each scenario kind in both games.
  All 119 pass on each, and their per-frame CRC files are byte-identical
  between the two.
- The wide and scenario tests were not run whole on arm64 (about ten
  times slower under qemu).

**Windows text.** `windows_epp_hash.py` on b23-mingw and b14-mingw-rel
(base: a snapshot of da0d31d68; head: this worktree, path swap):
2035 units each, 0 differ, 0 failed to preprocess (rerun on the final
source). Every engine change is a NativeShadow patch,
`NativeSaveState.cpp` (native only) or `Tests/Native`.

**Open.**
- The sweep's 9 survivors above. The patches stay, but nothing in the
  tests guards them.
- VeterancyGainCreate's start level is still applied while a load builds
  an object. At Elite this gives `Upgrade_Veterancy_ELITE`, and the
  object's xfer then restores its state. No setup reaches it at a save.
- Not checked against VC6 again. Version 3 is the same kind of unknown
  block to a Windows build, and the engine's own blocks keep their
  layouts.
- Batch 46b's open items stand: SpectreGunship version 1 is untested with
  a real save; the native W3D engine's round trip of client blocks; the
  two unexplained values of a VC6 save loaded natively; China 1's asset
  errors.
- The Clang ASan flake above: the doors assertion is not in the W3D
  driver's expected list.
- More setups may still find more. This batch's 161 fresh setups and 435
  scenarios found six gaps beyond the review's, the last one only on the
  arm64 run of a test whose new second save fell at 900.

## Batch 46d: save and load follow-ups from the batch 46c reviews (2026-12-11)

Branch `t3/saveload-followups` from `port/64bit-review-fixes` (891eb7684).
Not pushed. The two reviews of batch 46c (Astra, Fable) left eleven items.
Every cause is an upstream gap a Windows build has too, and each is fixed
natively: NativeShadow patches, the native block or its side channel. The
block is now **version 4**. Version 4's side fields go through
`rtsNativeSideXferSince(…, 4)` and its block state is read only from a
version 4 block, so version 1 to 3 saves still load. Each item was
reproduced on 46c's engine first. Each reproduction is now a setup or
scenario, and reverting its fix fails it (the revert sweep below). How the
reproductions were found is in `headless-milestone.md`, batch 46d.

**The findings.**

1. *Partition membership (Astra).* Version 3 saves whether each object
   was in the partition. The load put back the ones that were out of it,
   but left in the ones the load itself had put in. A hijacker inside the
   vehicle it took is not a contained passenger, so the load made it in
   the partition; it then looked and was seen. The block's post-process
   now takes such an object out again. Reproduced in both games: an
   EMP-disabled Crusader hijacked, saved at 800, diverged at 801
   (`sc-*-hijackemp-800`).
2. *A guard's position of the object it guards (Fable).*
   `AIGuardIdleState::m_guardeePos` was never saved (and the constructor
   leaves it unset). After a load the unit saw the object "move" and
   walked back to it. Fixed by `guard-idle-side-pos` (both games).
   `AITNGuard.cpp`'s and Zero Hour's `AIGuardRetaliate.cpp`'s idle states
   keep no such position. Generals GLA mission 6 failed at 200, 1300 and
   4000 and now passes (`d-gen-GLA6-*` in the wide setups). No Zero Hour
   setup reaches it; the patch is the same code.
3. *An attack's victim team (Fable).* `AIAttackState::loadPostProcess`
   took the victim's team at the load, as 46c's TurretAI did. Fixed by
   `attack-side-victim-team` and `attack-load-victim-team` (both games),
   the team as a live ID like the turret's.
   - Fable's reproduction, Manic Aggression saved at 17369, was a
     different gap (item 12). Reverting this fix still passed it.
   - A plain attack hides it: another check ends the attack in the same
     frame. A force attack does not. Tanks force-attack a building whose
     garrison leaves at 600 (it turns neutral); saved at 602, they kept
     firing after the load. Reproduced in both games
     (`sc-*-forceevac-602`). The script driver gained `forceattack`.
4. *Zero Hour's MOAB stopped homing (Fable).*
   `SmartBombTargetHomingUpdate` saved neither its target nor whether it
   had one (`smartbomb-side-target`). It shows only while the bomb falls:
   saves at 210 to 270 failed, 200 and 280 on passed
   (`sc-zh-moab-210/240/270`).
5. *Defeat state (Fable).* `VictoryConditions` has no xfer. After a load,
   a player already defeated was defeated again: the map revealed for
   them again, `killPlayer` again, their slot's last frame reset. The
   block now holds each cached player's defeated and victorious flags, the
   local player's defeat, whether one alliance is left, and the end frame
   (`victory-native-save-friend`, `victory-native-save.append`). A load
   whose players differ from the saved ones is a load problem.
   - Reproduced in a real three-player skirmish. The driver gained
     `--third-ai FACTION` (a third player, a brutal AI) and the script ref
     `all:WHO` (every object a player has).
   - On Lone Eagle, the China AI, or the local player, is eliminated at
     60 and the game saved at 200. The CRCs differed from 201 before; both
     games pass now (`sc-*-defeat-200`, `sc-*-localdefeat-200`).
6. *A state machine with no current state (Fable).* Reproduced through
   `AIUpdateInterface::joinTeam`. It is what AIPlayer calls for a
   finished reinforcement: it clears the machine and sets no state when
   no other member of the team has an AI. The driver gained `jointeam`.
   - In Zero Hour, `StateMachine::xfer`'s heal made the default state
     current while saving. The first save wrote 999999, the next 0 (a
     round trip failure), and the saving game went on in the default
     state. `statemachine-save-no-heal` writes the same bytes and leaves
     the machine without a state; a native load takes the state away
     again (a side channel flag).
   - Generals has no heal: the save threw (`xferSnapshot` of null) and
     `saveGame` returned 7. Generals' load throws on 999999, so
     `statemachine-save-default-id` and `statemachine-save-no-current`
     write the default state's ID and snapshot, then do as Zero Hour.
   - Scenarios: `sc-*-jointeam-100`.
   - A debug build asserts at that save ("currentState was null on xfer")
     and at its load ("using state 999999"), as a Windows debug build
     would. The driver allows these two only within GameState's save or
     load, counts them and reports them (`kNoCurrentStateAssertions`).
7. *A disguised bomb truck stopped for a frame after a load (Fable).*
   `StealthUpdate` reset the truck's physics when it put the disguise back
   (`stealth-load-keep-physics`: not after a load with the native block).
   The round trip then showed one more difference: `PhysicsBehavior::
   m_velMag`, a cached speed (-1 when unset) that the client's bind of a
   wheeled drawable computes during the load
   (`Drawable::calcPhysicsXformWheels`). It is by design; `save_load.cpp`
   now explains it. Scenarios: `sc-*-btruckmove-200`.
8. *UBSan on crafted blocks (Fable).* The block's reader now refuses a
   saved boolean that is neither 0 nor 1, and a module index below 0
   (`n--` overflowed at INT_MIN). Either makes the block unreadable, like
   any other value out of range. The damage kinds gained booleans of 2,
   0x80 and 0xff, and INT_MIN, at random places in the side channel and
   the state.
   - Run in the Clang ASan and UBSan tree: 143 kinds on a version 4 save
     of each game, each loaded in a new process (286 loads).
   - One more overflow of the same kind: 46c's
     `scorekeeper-side-override-load` counted a saved override depth down
     with `depth-- > 0`, and INT_MIN overflowed. A depth below 0 now takes
     no override.
   - After that fix: 0 sanitizer reports, crashes or timeouts. 95 loads
     equal the uninterrupted game to the end, 55 are refused cleanly, and
     136 skip the block with a note.
9. *`aiupdate-load-goal-cell` on Windows saves (Fable).* The 46b/46c
   patch now applies only to a load with the native block. A save without
   the block (a Windows one) runs upstream's code unchanged.
10. *VeterancyGainCreate during a load.* Guarded like GrantUpgradeCreate
    (`veterancygain-load`). In the retail data every Elite start level
    needs a science (the Battlemaster's), and a load makes each object on
    the neutral team, so the Elite branch never ran at a load. The
    science-free Veteran start levels did run (the agent, the bomb truck,
    Generals' pilot, Zero Hour's Infa_ and Tank_ units), and the object's
    xfer then restored the saved level. Scenarios `sc-zh-elite-300` and
    `sc-gen-veteran-300` save such units. Their revert survives, as
    expected.
11. *The cargo plane doors assertion (Clang ASan flake).* "Not enough
    time for the doors to open to drop anything!" is now allowed only
    while the map is torn down: `GameLogic::clearGameData` (a map's end),
    or GameState's load replacing the game in progress. It is counted and
    reported; anywhere else it still fails the run.
    - Checked in the GCC ASan debug tree: a paradrop at 60 waits for its
      doors at frames 71 to 86, so a run ending at 78 tears the map down
      inside the delay.
    - Its in-game loads asserted too: each one replaces a game at 78. With
      `clearGameData` alone, 2 of the 4 assertions failed the run. With
      the load included, it passes and reports 4.

**Found on the way.**

12. *Minefields set off again after a load.* `MinefieldBehavior::xfer`
    cleared the units that had set the field off, and where. A unit still
    standing on it, not moved far enough, set it off again. Fixed by
    `minefield-side-detonators` (both games). This was Fable's Manic
    Aggression divergence at 17369 (`d-zh-manic-17369`). Scenarios:
    tanks ordered onto a bunker's mines (`sc-*-minestand-270`).

**Tests.**
- `saveload_setups.txt` holds 277 setups (151 Zero Hour, 126 Generals):
  46c's 273, plus Generals GLA mission 6 at three frames and Manic
  Aggression at 17369 (`d-*`).
- `saveload_scenarios.txt` holds 454 scenarios (260 Zero Hour, 194
  Generals): 46c's 435, plus 19 for this batch's items at the frames where
  they showed.
- The driver gained `--third-ai FACTION`, the script ref `all:WHO`, and
  the actions `forceattack` and `jointeam`. With `--third-ai` the
  skirmish check expects three playable players.

**Revert sweep** (`build/b46d-runs/rev3.py`, scratch engines relinked
object-first; each runs its game's share of the 23 new setups and
scenarios, its own reproduction first): 18 mutants, each a new patch
reverted or a block step disabled, one game at a time. 15 are killed:
- by a CRC difference after a load: the guard (Generals, GLA mission 6 at
  209), the victim team (both, 603), the MOAB (211), the bomb truck
  (both, 202), the minefield (both, the second save's load at 346);
- by a round trip: the victory state (both), the partition flag (both),
  Zero Hour's state machine;
- Generals' state machine: the save fails (`saveGame` returned 7)
  without `statemachine-save-no-current`; the load fails (returned 6)
  without `statemachine-save-default-id`.

Three survive, with the patch kept: Zero Hour's guard position (no Zero
Hour setup reaches it; the same code is killed in Generals), and the
veterancy guard in both games (item 10).

**Older saves.** Saves from batch 46's engine (version 1), 46b's
(version 2) and 46c's (version 3) load in a new process with every CRC
equal to the end: Zero Hour and Generals AI 3000, Zero Hour USA 1,
Generals GLA 2. Only the native block differs in the round trip, as the
load writes version 4.

**Tests (matrices).** `ctest_matrix.sh -j 4`, x86-64, 0 skipped in every
tree:
- `-O2` with `--long`: 260/260. The long save and load tests took Zero
  Hour wide 1445 s, Generals wide 748 s, Zero Hour scenarios 987 s,
  Generals scenarios 604 s.
- GCC ASan: 242/242.
- default: 102/102.
- Clang ASan: 242/242.

**arm64** (cross tree `linux-arm64-release`, qemu-user):
- The six save and load tests that are not long-labelled passed.
- The 23 new setups and scenarios pass on both architectures. Their
  per-frame CRC files are byte-identical between the two.

**Windows text.** `windows_epp_hash.py` on b23-mingw and b14-mingw-rel
(base: a snapshot of da0d31d68; head: this worktree, path swap): 2035
units each, 0 differ, 0 failed to preprocess. Every engine change is a
NativeShadow patch, `NativeSaveState.cpp` (native only) or `Tests/Native`.

**Open.**
- Zero Hour's guard position and the veterancy guard: nothing in the
  tests fails without them (above).
- The doors assertion is pinned to a map's teardown, not removed: a plane
  inside its door delay when a map ends or a save is loaded still
  asserts in a debug build, as on Windows.
- Not checked against VC6 again. Version 4 is the same kind of unknown
  block to a Windows build, and the engine's own blocks keep their
  layouts.
- Batch 46b's open items stand: SpectreGunship version 1 is untested with
  a real save; the native W3D engine's round trip of client blocks; the
  two unexplained values of a VC6 save loaded natively; China 1's asset
  errors.
- More setups may still find more. This batch found one gap beyond the
  reviews' (the minefield), through a reproduction that turned out to be
  something else.

## Batch 46e: the last save and load items from the batch 46d reviews (2026-12-11)

Branch `t3/saveload-46e` from `port/64bit-review-fixes` (b0316c021). Not
pushed. The reviews of batch 46d (Astra, Fable) left five items. Each engine
cause is an upstream gap a Windows build has too, fixed natively (NativeShadow
patches, the native block or its side channel). The block is now **version
5**: its new side fields go through `rtsNativeSideXferSince(…, 5)`, and the
minefield count is read in version 4's layout from an older block, so version
1 to 4 saves still load. Each item was reproduced first, on a scratch engine
with its fix reverted (the tip's code for that file; `build/b46e-runs/mut.py`),
and each reproduction is now a scenario that fails when the fix is reverted
(the revert sweep below). How they were found is in `headless-milestone.md`,
batch 46e.

**The items.**

1. *The minefield detonator count (Astra).* Batch 46d's
   `minefield-side-detonators` wrote the count as an UnsignedShort but every
   entry after it: at 65,536 entries the count wrapped to 0, the load misread
   the rest of the side channel, and `loadGame` returned 6.
   - Bounding the history would change the game (an entry stays until the
     game ends; its unit is never let off again from the same place), so
     the count is wider instead: from version 5 an UnsignedInt, through
     `rtsNativeSideXferCount`, which reads version 4's UnsignedShort from an
     older block and checks the count against the side channel's bytes left
     before the history is sized (a crafted count is refused, not allocated).
   - The driver's new `minefill N` action adds N synthetic entries to each
     live minefield (IDs no object gets, far off the map).
   - Reproduced in both games: 65,536 and 65,537 entries, `loadGame`
     returned 6; 65,535 passed.
   - Scenarios `sc-*-minefill65535-100`, `sc-*-minefill65536-100`, and
     `sc-*-minefillstand-270` (65,536 entries and tanks setting the field off).
   - Crafted counts (0, 65,535, 65,537, the side channel's size, INT_MAX,
     0xFFFFFFFF) in a version 5 save of each game, loaded in a new process:
     all refused cleanly (returned 6) in the -O2 and the GCC ASan trees.
     Without the check the 0xFFFFFFFF count was refused too, but only after
     the load tried to size a 64 GB history (81 s under ASan, against 12 s).
2. *A guard's position when the save is made while it is not idle (Fable).*
   46d's `guard-idle-side-pos` saved `AIGuardIdleState::m_guardeePos` in the
   idle state's xfer, but `StateMachine::xfer` saves only the current state.
   A save while the guard was returning, fighting or chasing loaded it as
   zero, so the unit walked back once more.
   - `guard-machine-side-idle` (both games): `AIGuardMachine::xfer` saves the
     idle state through the side channel whichever state is current.
   - `AITNGuard.cpp` and Zero Hour's `AIGuardRetaliate.cpp` were checked:
     their idle states' `m_guardeePos` is never used, and their scan frames
     are set on entry, so nothing is kept from one entry to the next.
   - The driver gained `guardobj REFS REF` (`aiGuardObject`) and `guardtn
     REFS` (`aiGuardTunnelNetwork`).
   - It shows only when the save falls in the guards' last walk back, after
     the object has stopped. While the object still moves, both games see it
     "move" at every scan anyway. A sweep of 120 saves (Comanches guarding a
     Crusader, Rangers guarding a Humvee; frames 120 to 405) diverged in
     about half on the reverted engine. All 120 pass with the fix.
   - Scenarios: `sc-zh-guardobj-180`, `sc-zh-guardobjb-270`,
     `sc-zh-guardobjinf-225`, `sc-gen-guardobj-195`, `sc-gen-guardobjb-270`,
     `sc-gen-guardobjinf-285`, and `sc-*-guardtn-330` (rebels guarding their
     tunnel network). Reverting 46d's `guard-idle-side-pos` is now killed in
     Zero Hour too; it survived 46d's sweep.
3. *A turret's force attack (Fable).* `TurretAI::m_isForceAttacking` was
   never saved: after a load, a force attack on a neutral or own building
   was dropped.
   - `turretai-side-force-attack` (both games) adds the flag to
     `turretai-side-victim-team`'s side record.
   - Reproduced in both games: Crusaders force-attacking a neutral town hall,
     and Humvees their own power plant, saved at 61 to 90, before the first
     shots. All 16 diverged on the reverted engine (from frame 100 to 139).
   - Scenarios `sc-*-forcebldg-61` and `sc-*-forceown-65`.
4. *`jointeam` on a debug tree (Fable).* Once `joinTeam` leaves an AI
   machine without a state, each update of the unit asserts "State machine
   has no current state" (1054 in Zero Hour's scenario, 1014 in Generals'),
   in any game, saved or not.
   - The driver now allows that assertion only when the update module
     GameLogic is running is an AI update whose machine has no current
     state (`statelessAiUpdating`, through `GameLogic::m_curUpdateModule`).
     It is counted and reported (`kStatelessUpdateAssertion`).
   - The debug run also showed two more in Zero Hour: the driver's copy of a
     save that maps its values (`traceSave`) writes GameState's blocks again,
     outside `saveGame`, and its heal asserted there. That copy now counts as
     within the save (`inGameStateCall`).
   - Both `sc-*-jointeam-100` pass in the GCC ASan debug tree. They failed on
     a scratch driver without the allowance (1056 and 1014 unexpected).
   - The two long scenario tests' lists (476 scenarios) were then run whole
     in the GCC ASan debug tree, which they had never been. Four more
     upstream assertions failed scenarios there, none from save and load (each
     raised the same number of times in every timeline, or before the save):
     - Generals' "hmm, bailed from moveto state early" (`chinacc*`): the
       Artillery Barrage's delivery AI goes idle on the way (Zero Hour's copy
       returns early for an idle AI). Allowed when the update running is a
       `DeliverPayloadAIUpdate` whose AI is idle (`kIdleDeliveryAssertion`).
     - "ProjectileLaunchPos 0 0 not found!" (`mob-150`, `mob-300`, both
       games): `GLAInfantryAngryMobMolotov02`'s retail draw data names only a
       SECONDARY fire-FX bone, but it throws its PRIMARY weapon. Found with a
       scratch engine whose assertion named the launcher. This was counted as
       a native gap (a bone the headless loader missed), which it is not.
       Allowed when the update running is that template's
       (`kBonelessLaunchAssertion`); anywhere else it stays a native gap.
     - Zero Hour's "getInterfaceMask bad for MODULE_DIE (LeafletDropBehavior)"
       (`leaflet*`): the module returns a die interface but keeps
       UpdateModule's interface mask. Added to `kRetailAssertions`.
     - Generals' "checkfortransitionsnum is > 20" (the new `guardtn-330`):
       the tunnel guard order given to rebels walking into their tunnel runs
       inner, outer, crate and return states, each ending at once, until
       StateMachine's guard stops it. Allowed only while the driver's
       `guardtn` order runs (`saveload::scriptTunnelGuardOrder`).
     A Windows debug build raises each of them the same way. Each is counted
     and reported in the engine's summary.
5. *Flying debris' last cell (Fable).* The block's post-process restores each
   object's saved last partition cell, but the load's partition update then
   sets the cell each object is in. Only the dirty objects' cells were put
   back after that update. Debris that is not dirty keeps a stale cell in the
   saved game, so the next save wrote another cell: one byte apart in the
   round trip.
   - `afterLoadPartition` now puts back every partitioned object's saved last
     cell. No version change: the cells are in every block version.
   - Reproduced on Lone Eagle with `--third-ai`: two AIs destroyed at 60,
     saved at 61, the second save's round trip differing. That was in Zero
     Hour with the default second save (180), and with the second save 65 to
     119 frames on. In Generals it was 47 to 71 frames on. The frame CRCs
     stayed equal.
   - Scenarios `sc-zh-twoai-61`, `sc-zh-twoai65-61`, `sc-gen-twoai47-61` and
     `sc-gen-twoai59-61`.

**Also found: an undefined cast in Generals (UBSan, the debug-tree run).**
Generals' `DeliveringState::update` finds a delivered cluster mine's
`GenerateMinefieldBehavior` with `Object::findUpdateModule`. That function
casts to `UpdateModule`, which Generals' `GenerateMinefieldBehavior` is not
(it is a BehaviorModule; Zero Hour's is an UpdateModule). The
`chinacc*` scenarios failed under UBSan. The native shadow patch
`deliverpayload-minefield-cast` does the same lookup without that cast. It
returns the same pointer and plays the same game.

**Tests.**
- `saveload_scenarios.txt` holds 476 scenarios (271 Zero Hour, 205
  Generals): 46d's 454, plus 11 per game for these items.
- The driver gained the `guardobj`, `guardtn` and `minefill` actions.
- The debug-tree allowances: `kStatelessUpdateAssertion`,
  `kIdleDeliveryAssertion`, `kBonelessLaunchAssertion`, the guardtn loop,
  and the leaflet mask in `kRetailAssertions`.

**Revert sweep** (`build/b46e-runs/rev3.py`, scratch engines relinked
object-first; each runs its game's share of the 22 new scenarios, its own
reproduction first): 10 mutants, all killed.
- By a CRC difference after a load: the guard machine's idle state (both
  games), 46d's `guard-idle-side-pos` (both games), and the turret's force
  attack (both).
- By the load: the minefield count, in version 4's layout (both games:
  `loadGame` returned 6).
- By the second round trip: the last cells (both games).

**Older saves.** Saves of block versions 1 to 4 were made by those commits'
engines: 50cd01bc7, bee0d28fb, 891eb7684 and b0316c021. Each was loaded
in a new process by this engine. All 20 loads gave every frame equal to
the old engine's uninterrupted game, to the end. They covered `zai3000`,
`ai3000`, `usa1` and `gla2` for each version, plus minefield setups of both
games from versions 3 and 4. The version 4 minefield saves read the narrow
count. The only round-trip difference is the expected one: the native block
is rewritten as version 5.

**Checks.**
- The scenario lists in the GCC ASan debug tree (`build/b46e-runs/
  chunks.sh`): Zero Hour 271/271, Generals 205/205.
- Matrices on x86-64, on the final code: -O2 with `--long` 260/260 (the
  scenario lists 1137 s and 690 s), GCC ASan 242/242, default 102/102 and
  Clang ASan 242/242, 0 skips.
- arm64 (cross-built, qemu-user):
  - The short save/load tests: 6/6.
  - The 22 new scenarios: all pass, and their CRC files (4978 lines) are
    identical to x86-64's.
- Windows text (`windows_epp_hash.py`, base da0d31d68, b23-mingw and
  b14-mingw-rel): 2035 units each, 0 differ. Run again on the final sources.

**Open.**
- The two upstream gaps from 46d's independent review are closed by this
  batch (the guard position when not idle; the turret's force attack).
- The debug-tree allowances above are upstream behaviour, not fixed. The
  Generals tunnel-guard loop and the Molotov thrower's missing bone are
  candidates for upstream fixes. The leaflet mask is too: it would need a
  `getInterfaceMask` in EMPUpdate.h, a Windows text change.
- The scenario lists had never run in a debug tree before this batch. They
  are not in the ctest matrix's ASan run, which skips `long`. A debug-tree
  run of them takes about 45 minutes at 10 scenarios at a time.

## Batch 46f: the guard mode, from the batch 46e review (2026-12-12)

Branch `t3/saveload-46f` from `t3/saveload-46e` (ae7a80cf7). Not pushed.
Fable's review of batch 46e found one more upstream gap, in both games, and
two test items. The native block is now **version 6**. Its new side fields
are read through `rtsNativeSideXferSince(…, 6)`, so version 1 to 5 saves
still load. How the scenarios were found is in `headless-milestone.md`,
batch 46f.

**The guard mode (both games).** No version saves a guard's mode. A unit
ordered to guard flying units only (the Raptor's and MiG's "guard air"
button, `Command_GuardFlyingUnitsOnly`, in both retail command sets) or to
guard without pursuit became a normal guard after a load.
- Causes:
  - `AIGuardMachine::xfer` does not save `m_guardMode`.
  - `AIGuardState::xfer` makes a new machine on load, with
    `GUARDMODE_NORMAL`; only `AIGuardState::onEnter` sets the mode.
  - `AIUpdateInterface::m_guardMode`, the AI's copy of the last guard
    order's mode, is not in its xfer either.
- Fix, natively (NativeShadow, side channel):
  - `guard-machine-side-mode` adds the machine's mode to
    `guard-machine-side-idle`'s side record.
  - `aiupdate-side-guard-mode` adds the AI's copy, after the guarded
    object's ID.
  - Both go through `rtsNativeXferGuardMode`. It refuses a value that is not
    a guard mode, as a boolean that is neither 0 nor 1 is refused.
- `AITNGuard.cpp`'s machine is not patched. The only tunnel guard order is a
  script's, with `GUARDMODE_NORMAL`, which is what its load's new machine
  has.
- The driver gained `guardnp` and `guardair` (`REFS DX DY`) and
  `guardobjnp` and `guardobjair` (`REFS REF`).
- Reproduced on the reverted engine (both patches undone), with saves at
  100 to 420:
  - Guard air, in both games: 29 of 30 runs diverged after the load in each
    game (only the MiGs' or Raptors' save at 400 did not). The families were
    Raptors, MiGs, Gattling tanks and Missile Defenders guarding a point, and
    Raptors guarding a tank (`guardobjair`). Tanks or infantry go by, then a
    Comanche comes.
  - Without pursuit, in both games: Rangers (`nprangers`) and Crusaders
    (`nphumvee`) guarding a point while BattleMasters or Humvees cross the
    guard area on a move order. 22 of 22 diverged in each game. Crusaders
    against an Overlord (`npoverlord`) diverged in Generals only (11 of
    11), and Rangers guarding a Humvee (`guardobjnp`) in neither.
  - The first no-pursuit setups (36 runs a game), where the enemy
    attack-moved, or stopped or died inside the guard area, passed on the
    reverted engine. One of them, compared with the same setup under a
    normal guard, had identical CRCs: the mode never mattered there.
  - The fixed engine passed all 250 candidate runs.
- Scenarios, 11 per game:
  - `sc-*-jetair-150`, `-250`; `sc-*-migair-200`, `-300`;
    `sc-*-gattair-250`; `sc-*-mdair-250`; `sc-*-gobjair-200`
  - `sc-*-nprangers-210`, `-330`; `sc-*-nphumvee-240`, `-390`

**`kStatelessUpdateAssertion` pinned to the driver's `jointeam`.** The
allowance applied to any AI machine without a state. It now applies only to
a unit the driver's `jointeam` order was given in this process
(`saveload::scriptJoinedTeam`, by object ID, which a load keeps), the way
`guardtn`'s loop is pinned to its order.
- `sc-*-jointeam-100` in the GCC ASan tree: the same counts as batch 46e
  (1054 Zero Hour, 1014 Generals), all on the units ordered.
- A scratch driver whose check is never true fails Zero Hour's with 1054
  unexpected assertions.

**Revert sweep** (scratch engines relinked object-first, `build/b46f-runs/
mut.py`; the 11 new scenarios of each game, all run):
- Both patches reverted: 11/11 fail in each game.
- `guard-machine-side-mode` reverted: 11/11 fail in each game.
- `aiupdate-side-guard-mode` reverted: survives, 11/11 pass in each game.
  This is by construction. The AI's copy is read only by
  `AIGuardState::onEnter` and `AITunnelNetworkGuardState::onEnter`, and only
  `privateGuard*` enter those states, right after setting it. Nothing reads
  the copy between a load and the next guard order. It is saved so the
  loaded state is the saved one (the task asked for both).

**Older saves.** A scratch engine writing block version 5 (both patches
reverted, `kBlockVersion` 5: batch 46e's save code) saved 10 setups:
`zh-gla2`, `gen-gla2`, `zh-USA1-2500`, `gen-USA1-2500`, `f-zh-GLA2-1300`,
`f-gen-USA1-1300` and four guard mode scenarios. Each save was loaded in a
new process by that engine and by this one.
- The six setups without guard modes: every frame equal in both engines.
- The guard mode saves: the two engines' loads are identical: the same
  frame first differs, by the same count. An older block has no mode, so
  the guards come back as normal guards there.
- The only difference between the two engines' loads is the expected one:
  the round trip rewrites the native block as version 6.

**Crafted mode.** A scratch engine writing every guard mode as 7 saved
`sc-zh-jetair-300` and `sc-gen-nprangers-120`. Loaded in a new process by
the -O2 and the GCC ASan engines, each was refused cleanly (`loadGame`
returned 6), with no sanitizer report.

**Found by Fable outside the repo's lists, not fixed (recorded):**
- A debug tree with `--third-ai FactionChina` or `FactionAmerica` fails on
  retail assertions outside save and load: the `UI_AllCheerSound` player
  restrictions, and a second `ChinaCommandCenter` name. Not allowed in
  the driver; the scenario lists' third AI is GLA (`--third-ai
  FactionGLA`), which does not raise them.
- Campaign runs in the ASan trees end with a LeakSanitizer report from
  `WeaponStore::newOverride`: a map.ini weapon `Override` is parsed into a
  copy that nothing registers (both games). The copy shares the original's
  `m_extraBonus` and points to the original as its next template, so
  deleting it would free the original twice. A real fix makes the overrides
  take effect, which changes the game against Windows. Not trivial, so it
  is not fixed (see "Open items from reviews").

**Checks.**
- The scenario lists in the GCC ASan debug tree (`build/b46f-runs/
  chunks.sh`, 10 at a time): Zero Hour 282/282, Generals 216/216.
- Matrices on x86-64, on the final code: -O2 with `--long` 260/260 (the
  scenario lists 1179 s and 713 s), GCC ASan 242/242, default 102/102 and
  Clang ASan 242/242, 0 skips.
- arm64 (cross-built, qemu-user):
  - The short save/load tests: 6/6.
  - The 22 new scenarios: all pass, and their CRC files (8822 lines) are
    identical to x86-64's.
- Windows text (`windows_epp_hash.py`, base da0d31d68, b23-mingw and
  b14-mingw-rel): 2035 units each, 0 differ, on the final sources.

**Open.**
- The AI's copy of the guard mode is saved but no scenario can show it
  (above).
- The upstream items above (the third AI's assertions, the weapon override
  leak), and the debug-tree allowances of batch 46e.

## Batch 47: the replays that mismatched natively before VC6 (2026-12-12)

Branch `t3/vc6-desync-leads` from `port/64bit-review-fixes` (f8d629e0f). Not
pushed. Ten Windows replays mismatched natively before the VC6 build did
(batch 44's table). Every one now mismatches at the VC6 build's own frame,
with CRCs equal to the VC6 build's at every check before it. Details:
`headless-milestone.md`, batch 47.

**The fixes** (29 native shadows, in both games where both have the code;
two header changes):
- Sum order, as VC6 evaluates inlined `length()`, `Length2`, `normalize()`
  and squared distances (z first or x last, and CSE of a shared length):
  `topple-speed-zyx`, `jet-takeoff-dist-zyx` (Zero Hour only),
  `align-normal-x-zyx`, `bridge-height-plane-x-last`,
  `dumbprojectile-flightpath-yzx`, `dumbprojectile-dir-zyx`,
  `dumbprojectile-victim-moved-zyx`, `dumbprojectile-victim-normalize-cse`,
  `partition-sqrdist3d-zyx`, `partition-center3d-zyx`, `physics-velmag-zyx`,
  `physics-forward3d-zyx`, `physics-collide-dist-zyx`,
  `aistates-missile-lead-zyx`, `missile-fire-dir-zyx`,
  `dock-approach-dir-zyx`, `dozer-repair-dir-zyx`, `neutron-blast-dist-yzx`,
  `locomotor-projectile-dist-zxy`, `bezier-approx-length-x-last`,
  `bezfwd-start-vc6`, `thing-bone-world-pos`, `thing-transform-point`.
- `Matrix3D::mul` and `postMul` (`matrix3d-mul-vc6`, `matrix3d-postmul-vc6`):
  VC6 compiles one copy of each and every caller gets its row orders.
- Unrounded `fsin` / `fcos` / `fpatan`: `slowdeath-random-force-rotate`,
  `locomotor-maintain-wings-atan-unrounded`,
  `locomotor-maintain-wings-trig-unrounded`.
- Reciprocal: `pathfind-cell-size-recip` (`PATHFIND_CELL_SIZE_F` divides as
  VC6's `x * 0.1f`, through `VC6ConstDivisor`).
- D3DX, not a shadow: `D3DXVec4Transform` and `D3DXVec4Dot` in
  `Utility/d3dx8math_compat.h` and the D3D8 shim's `d3dx8math.h` evaluate as
  the VC6 build's D3DX8 (its 3DNow, SSE2 and SSE code, one order; the x87
  fallback's is sequential) and VC6's inline dot product do. Only the
  Bezier code uses them natively. The Windows builds' preprocessed text is
  unchanged (text check below).
- New `VC6Expr.h` helpers: `sum3Last`, `normalizeZYX`, `transformRows`,
  `VC6ConstDivisor`, the `rotate*Unrounded` family.

**Per replay** (logic frames; native first mismatch before → now, = VC6):

| Replay | Before | Now |
| --- | --- | --- |
| ZH !Golden Replay #1 | 8334 | 9724 |
| ZH 00-31-22 Derky | 6710 | 8310 |
| ZH 05-01-50 amoor | 6010 | 6210 |
| ZH 12-11-35 babai | 3210 | 4810 |
| ZH 15-07-24 Emkill | 4010 | 4210 |
| Generals 10-54-36 | 4910 | 7510 |
| Generals 15-00-59 AKAKIY | 4910 | 5310 |
| Generals 20_17_41 | 2628 | 6431 |
| Generals 20-49-07 | 2126 | 3630 |
| Generals 20_51_02 | 2030 | 2830 |

The other six were already equal and still are. The baselines
(`retail_windows_replays_{zh,generals}.txt`, frame + 2) carry the new
numbers with a batch 47 note: all 16 replays now match the VC6 build
through the VC6 build's own mismatch.

**Past the mismatch.** A scratch VC6 build that plays on past a mismatch
(not committed) shows native equal to VC6 well beyond it (for example Derky
to 17010, Nic to 8110, Supremac to 10210; Kana to its end). The table is in
`headless-milestone.md`; those frames are the next leads.

**The audit.** `Tests/Native/tools/vc6_x87_audit.py` (new) sweeps VC6
objects symbolically and lists 3-term sums in VC6's order, uses of
unrounded transcendental results, and reciprocal products. 243 flagged
functions are reached by the 16 replays. The sites fixed are the ones the
per-frame dumps led to and the audit's others in the same code. Reverted one
at a time, 11 of the 29 move a replay's first mismatch, so only those are
shown to matter before a VC6 mismatch; 7 more change a replay's CRC only at
or past it, and 11 in no replay (batch 47b: their evidence is VC6's own code,
executed). The
remaining reached sites are in `headless-milestone.md` as candidates for
later desyncs.

**Tests.**
- `native_shadow_vc6_sites` (`shadow_vc6_sites.py`, `Data/
  shadow_vc6_sites.json`) has a site for every batch 47 patch (and ZH's
  second `dumbprojectile-dir-zyx` occurrence), plus direct sites for the two
  D3DX functions. Each site compiles the shadow's and the original's
  statement with the unit's flags and runs both on inputs where they differ:
  the shadow must give the pinned results bit for bit, the original must
  not. Reverting a patch (checked for `topple-speed-zyx` and the D3DX dot
  product) fails it.
- `native_shadow.txt`: 13 new original-file hashes.
- `native_shadow_sources` passes after deleting objects built before the
  `PathfindConstants.h` shadow existed: a new header shadow does not make
  ninja rebuild a tree's existing dependents (stale depfiles), so rebuild
  or touch them when adding one.
- Matrices on x86-64, on the final code: -O2 with `--long` 260/260 (the
  scenario lists 1117 s and 692 s), GCC ASan 242/242, default 102/102 and
  Clang ASan 242/242, 0 skips. The scenario lists in the GCC ASan debug
  tree: Zero Hour 282/282, Generals 216/216. No CRC pin, W3D frame pin or save/load pin needed a
  change: the replay CRC pins are at frames 0, 100 and 200, before any of
  these expressions changes a result, and the other pins passed as they
  are.
- arm64 (cross-built `linux-arm64-release`, qemu-user): per-frame CRCs of
  the 16 Windows replays and the two flatten replays identical to
  x86-64's, through each first mismatch (91737 lines) and to each replay's
  end with `--continue-after-mismatch` (815519 lines).
- Windows text (`windows_epp_hash.py`, base da0d31d68, b23-mingw and
  b14-mingw-rel): 2035 units each, 0 differ.

**Open.**
- The frames where native first differs from the VC6 build past its own
  mismatch (table in `headless-milestone.md`), and the reached audit sites
  without a shadow.
- The scratch VC6 build that plays on past a mismatch (a `Recorder.cpp`
  change under `RTS_REPLAY_CONTINUE`) is not committed; it was a copy of the
  sources built with preset `vc6`.

## Batch 47b: review fixes for batches 46f and 47 (2026-12-12)

On the worktree branch `t3/fix-47-reviews` from `t3/vc6-desync-leads`
(8eda46b49). Not pushed, not merged, not reviewed. The full record is
"Batch 47b" in `headless-milestone.md`.

- **VC6's machine code is now the reference for the shadow sites.**
  `Tests/Native/Reference/vc6_exec` runs the functions out of the VC6 objects
  on the CPU's x87 and compares them with the sites test's pins. All
  84 site and game pairs agree bit for bit, on the pins and on 5000
  random inputs each. Not covered: `trig-crt-asin` (the C runtime's) and
  D3DX's 3DNow `D3DXVec4Transform` (read only). Run it by hand after a change
  to a site: it needs a VC6 build directory, so it is not a ctest test.
- **`native_shadow_vc6_sites` tells wrong orders apart**: it builds every
  other order of each site's sums and demands that the pinned inputs separate
  it from the shadow's. The review's 9 surviving one-row mutants and the
  `D3DXVec4Dot` swap all fail it now; none of
  the 60 one-row mutants passes.
- **New patch `partition-boundary3d-zyx`** (both games):
  `distCalcProc_BoundaryAndBoundary_3D`, the 3D bounding sphere distance of
  attack and damage ranges, sums z first. `Locomotor::rotateObjAroundLocoPivot`,
  the other site the review named, needs no patch: both orders give the same
  bits (a site pins that).
- **The Windows replays' CRCs are pinned at every check to the end of each
  replay** (`retail_windows_replays_{zh,generals}_checks.txt`), each line
  labelled `vc6` (a VC6 build computes the same; every check through the
  first mismatch) or `native` (a regression pin only). Same values
  in GCC -O0 and -O2, Clang -O2 and arm64. A replay test now fails for 18 of
  batch 47's 29 patches reverted alone (11 before). The other 11 change no
  CRC of any replay; the sites test and VC6's executed code hold those.
- **A guard mode that is none** no longer makes native saves fail: it is
  saved as a normal guard, which is how the engine plays it. Loading still
  refuses a bad value.
- `VC6Expr.h` lost its unused helpers; the statements about what batch 47's
  patches were shown to fix, and how D3DX8 dispatches, are corrected.

**Checks.** x86-64: -O2 with `--long` 262/262, Clang ASan 244/244, default
103/103, 0 skips. arm64 (qemu-user): the replays' pins, the sites test and the
guard mode tests. Windows text (base da0d31d68): 2035 units in each of the two
MinGW trees, 0 differ.

**Open.**
- Past the first mismatch native and VC6 still part ways in most replays;
  the frames are in batch 47's table in `headless-milestone.md`.
- The VC6 build that plays on past a mismatch is described there, not
  committed: it would change Windows text.
- `onDoGuardPosition` and `onDoGuardObject` still take any guard mode from a
  command, as on Windows.

## Batch 48: save and load through the in-game menus (2026-12-12)

Branch `t3/saveload-menus` on `t3/vc6-desync-leads` (8eda46b49). Until now
saves were only tested by calling the GameState API. This batch drives the
real client (the W3D engine over OpenGL on SDL's offscreen driver, SDL
input events) through the ESC menu, Save/Load, the score screen, the main
menu's Load Game and the replay menu, in both games, compares what the
client shows before a save and after its load, and the logic CRCs of every
later frame with the uninterrupted game's.

**Bugs found and fixed** (all native only: new files, shadow patches, the
native part of `compat.h`; the Windows text is unchanged)

1. *A game saved from the ESC menu loaded without input.* The menu pauses
   the game, and pausing disables the input and remembers the state to
   return to; the save held "disabled" and nothing restored it: no
   selection, no ESC menu, no control bar. The native block is now
   **version 7** (version 6's layout; a paused save writes the remembered
   state); an older save loads with the input enabled. `NativeSaveState.cpp`.
   The original's save has no such field and its load leaves the input on.
2. *A failed save destroyed the good one.* The file was overwritten in
   place: a full disk left the player's save cut off (0 bytes in the test),
   and a failure of the last buffered write was not noticed at all ("Game
   saved"). A save is now written to `NAME.sav.part`, flushed and synced,
   and renamed over the old one only when complete
   (`SaveGame/NativeSaveFile.cpp`; its patches as batch 48b left them:
   `gamestate-save-open/-failed/-done/-name`).
3. *A save that no load accepts* (code shared with Windows, upstream's #3238
   of 2026-08-30): a finished particle system now waits, marked destroyed,
   for its slave. A save made then left the master out but wrote the slave,
   whose load throws "m_masterSystem is null or destroyed": the whole save
   is refused, for good. It needs no slow machine and no particle limit, as
   this record first said: an explosion whose smoke ends before its flames is
   ordinary play (the review: `OverlordTankSubExplosionSmoke` waits 27 frames
   after an Overlord is killed). The save now keeps the waiting master
   (`particlesys-save-waiting-master`). **Windows builds still have this;
   report it upstream.**
4. *A save that could not be opened* (read-only folder or file, the folder
   missing and not creatable) said only "Error" in the corner, and nothing
   on the score screen; now the error box with the path that other failed
   writes show (`saveload-feedback-open`).
5. *The score screen said "Game saved" after a failed mission save*
   (`scorescreen-mission-saved`, both games).
6. *The saves' dates and times* were always the C locale's (12/31/26,
   24 hours); now the user's locale (`LC_TIME`, as Windows' GetDateFormat
   and GetTimeFormat): `gamestate-native-date`, `-time`. Where the locale is
   not installed, as before.
7. *A kept replay could be neither deleted nor overwritten*: the menus pass
   `...\Replays\NAME`, and the native `DeleteFile` did not convert the
   separator (`compat.h`).
8. *A failed save leaked the map* (`gamestatemap-embed-leak`; shared code).
9. *The stealth blink of a radar dot* converts a negative float to a byte:
   undefined, and 0 on arm64 where x86 and VC6 keep the low byte
   (`w3dradar-stealth-alpha`; found by UBSan in the campaign run).

**The original game's behaviour, kept.** Not saved: the selection, the
camera's zoom and pitch (the position, angle and control groups are), the
mission objectives' subtitle text; the fade-in plays again after a load.
SAVE/LOAD is disabled during a cinematic. A model's own particle systems
(`setSaveable(FALSE)`: a burning building's smoke) start anew. The map
extracted from a save stays in `Save/` while the loaded game runs. Clicking
the selected row of the list deselects it. Leaving a game loaded from the
main menu returns to the list of saves. A list row whose file has gone
does nothing. A replay's name takes ASCII only. Generals offers a
description with ".map" in it. An error box clips a path with a segment
wider than the box (no space to break at): a usual
`~/.local/share/Command and Conquer ... Data` path fits. COPY REPLAY writes
to `$HOME/Desktop`. Chinese or Japanese descriptions are kept and
compared right, but shown as boxes (no such glyphs in Liberation Sans).
`WeaponStore`'s unregistered map.ini override leaks (already recorded).

**The tests** (label `retail`, offscreen, not `display`; driver
`Tests/Native/Headless/w3d_saveload.cpp`):
- `native_retail_{zh,generals}_w3d_saveload` (`w3d_saveload.sh`): a
  skirmish with fires, a particle uplink, a moving group and a control
  group: save with a non-ASCII description, load in the game and from the
  main menu (every object's model condition, opacity, visibility and
  position, shroud, radar, control bar, special-power timers, sounds,
  particle systems, camera; a picture; 599 frames' CRCs), selection and
  orders after each load, restart, overwrite (declined and confirmed), a
  second save, order, dates, delete. Then the campaign: a cinematic's
  disabled SAVE/LOAD, a save and load within the mission, the victory, the
  mission's own save, the next mission and the same from its save, a
  victory whose save cannot be written. Then a new process: the list
  with a cut-off, an empty, a text, an unreadable file and a folder among
  the saves, the refusal of the cut-off one, and all three real saves.
- `..._w3d_saveload_errors`: a full disk (`RLIMIT_FSIZE`) at four points, a
  read-only folder, a read-only save, a file in the folder's place, a
  missing folder, a load with a read-only folder: the error box, the old
  save untouched, the game going on.
- `..._w3d_saveload_replay`: keep the last replay, overwrite, play, delete.
- `RTS_W3D_SAVELOAD=KIND`, `_SCRIPT`, `_AT`, `_AFTER`, `_LIST` and
  `RTS_W3D_SAVES` run one by hand (`w3d_frame.h`); the pictures are in the
  run directory.

**Each test against its reverted fix** (-O2 engines): with version 6's block
the skirmish fails (no input after both loads, nothing selected); without
`particlesys-save-waiting-master` the skirmish's load is refused in both
games; without `-flush` and `-feedback-open` the errors kind fails at the
last byte's limit and at every file that cannot be opened; without
`scorescreen-mission-saved` the campaign fails; without the date patches the
list's dates fail; before the write beside the save and the `DeleteFile` fix
the errors and replay kinds failed. A version 6 save (its input off) loads
in the fixed engine with the input on and equal CRCs.

**Results.**
- -O2 with `--long`: 266/266. Clang ASan (assertions on): 248/248.
  Default: 102/102. 0 skips.
- Windows text (`windows_epp_hash.py`, base da0d31d68, b23-mingw and
  b14-mingw-rel): 2035 units each, 0 differ.
- A zh campaign and a Generals skirmish also ran with OpenAL on its null
  device: pass.
- New for the assertion and sanitizer builds: the driver's list of the
  campaign maps' own assertions (`allowCampaignAssertions`), two UBSan
  suppressions with their reasons (`ubsan_w3d_client.supp`: a sunk tree's
  frame count, `Random3Class`), the map.ini weapon override's leak
  (`w3d_saveload.lsan.supp`, these tests only), and a failing run now lists
  its unexpected assertions.

**Open.**
- A real display, keyboard, mouse and sound card; saves from the Challenge
  campaign's menus (Zero Hour); a real full disk (a size limit stood in for
  it); a campaign played rather than won by a script action.
- Music and ambient sounds after a load were only checked as the engine's
  state and with OpenAL's null device, not listened to.

## Batch 48b: review fixes for batch 48 (2026-12-12)

Branch `t3/fix-48-reviews` on `t3/saveload-menus-rebased` (2ab564040). All
engine changes are native only (new files, shadow patches, the `_WIN32`-free
parts of the compat headers); the Windows text is unchanged.

**What a player would notice**

1. *Pausing during a mission's opening scene can no longer hang the game.*
   A script that moves the camera freezes the game's time, and
   `W3DDisplay::draw` keeps drawing until the movement ends. While the frame
   pacer still says "halted" the camera's time step is 0, so when the pause
   had ended between two updates the loop never did. A player cannot do this
   with the pause key: the key is dead while a scene has the input (SHIFT + P
   does nothing in Zero Hour's USA02 and Generals' GLA02), and ESC then
   RETURN works, because the menu's pause ends with an update. A **stalled
   network game** halts the pacer the same way, without a pause: a scripted
   camera movement then would hang, on Windows too (read in the code, which
   is upstream's, not run; **report it**). `w3ddisplay-halted-loop`: the loop also ends for a halted
   game.
2. *A save from the first seconds of Zero Hour's first mission loads.* It
   froze the game (recursion without an end, which would overflow a stack on
   Windows).
   At the start a train's cars stand on each other. A loaded train looks for
   its cars again, and the last car found its own locomotive within its hitch
   radius and took it as its trailer: a ring, round which `getPulled` went
   for ever. (The review's reading, the missing track data, was not the
   cause: the track comes from the locomotive.) Saves at frames 10, 30, 32,
   34 and 60 froze; 120 did not. Existing saves load now. Both games'
   skirmish map with trains, Alpine Assault, never froze (saves at frames 1
   to 600). **Upstream's bug too: report it.**
   `railroad-hitch-search`, `-hitch-track`.
   Found on the way: a train that had lost its cars got new ones from a load
   (`railroad-load-no-new-cars`), and cars that had lost their locomotive
   stopped dead (`railroad-detached-track`: each car's track is loaded
   again from its first waypoint, which goes into a field of the save that
   only the locomotive used). Distances along a track wrap only while that
   gets anywhere, and a path into a ring the train does not start on ends
   (`railroad-wrap-*`, `-track-end`): guards, no known case.
3. *The user's own maps are read once, not at every start*: their cache was
   written to a file named `Maps\MapCache.ini` beside the Maps folder, which
   no start read. It is written to `Maps/MapCache.ini` now, as on Windows; the
   misnamed file is removed when the new one is written, if it begins as the
   game's does (`maputil-cache-separator`, `-close`, `maputil-cache.append`).
4. *Saves are safer* (`NativeSaveFile.cpp`, `gamestate-save-*`): the file a
   save is written at (`NAME.sav.part`) is always a new one. A link left
   there that led to the save emptied it, and a folder or read-only file
   there stopped every later save. What earlier runs left is removed, but for
   a part another running game has locked (and, since batch 48c, links). A failed `fclose` is a failed
   save. An overwritten save keeps its permissions (and group, where that may
   be set). A save that is a link is written where the link points, and stays
   a link; a link that leads nowhere (a disk not mounted) is refused, not
   replaced.
5. *Scorch marks stay after a load.* The original's saves have none. The
   native block is now **version 8**: version 7's layout, then the marks.
   They are the client's, so no CRC changes. Older saves load (versions 6 and
   7 tried, both games) and have no marks, as before.

**What only shows in unusual conditions**

- Saving a *loaded* game on a full disk left its map file open at each try
  (`gamestatemap-embed-close`); a load that failed within the map leaked its
  file and buffer, and a map whose last bytes a full disk refused was loaded
  and crashed the game (`gamestatemap-extract-*`).
- The save keeps every particle system that a saved one leads to by master or
  slave, not only pairs (`particlesys-save-waiting-master`): a mod's chain of
  three made a save that no load accepted.
- `DeleteFile`, `_access`, `GetFileAttributes` and `CreateDirectory` all take
  `\` as a separator (`Utility/native_path.h`); `DeleteFile` refuses folders,
  as Windows' does (it removed empty ones).

**The tests.** The driver's timing dependencies the review named are gone:
the camera's eye is compared within half a unit (the height it is set to goes
through the ground's height, a float that rounds at the boundary: 267.0 and
267.1); a unit's place on the screen is taken right before the click, and
taken again after a miss; the wait for a menu's transition and for a load
fail with a message (a refused load at once). The particle systems are
compared exactly: the "up to two" that could differ were always the waiting
master itself, which the count left out before the save and had after the
load. New in the six menu tests: a chain of three waiting systems, scorch
marks, a pause in the second mission's opening scene (by the menu and between
two updates) and by the pause key, a save cut off within its map, descriptors
before and after each refused load and failed save, the loaded game saved on
a full disk, and leftovers under the part's name. New tests:
- `native_save_file`, `native_save_file_generals` (`save_file.cpp`): the
  writing of a save without the game, with `fclose` made to fail;
- `native_retail_{zh,generals}_saveload_trains` (`Data/saveload_trains.txt`):
  USA01 at frames 10 to 60, Alpine Assault at 2 and 20 and with its
  locomotives or its cars killed (`--saveload-script`'s new `kill` and
  `map:TEMPLATE`), every later CRC equal;
- `native_d3d8_shim`: the paths of the compat functions;
- the menu kind: the user's map cache over two starts.

**Each test against its reverted fix** (a worktree of its own, -O2):

| reverted | its test |
|---|---|
| `w3ddisplay-halted-loop` | campaign: "the engine does not come back from an update", after the pause between two updates |
| `railroad-hitch-search` | trains, zh: the load of frame 10 never ends |
| `railroad-load-no-new-cars` | trains, both: the cars-killed saves differ at the first frame |
| `railroad-detached-track` | trains, both: the locomotives-killed saves differ at the first frame |
| the chain, back to pairs | skirmish: the save is refused by the load |
| the marks not given back | skirmish: none of the save's marks, twice |
| `gamestatemap-embed-close(d)` | errors: a map left open at each failed save |
| `gamestatemap-extract-close(d)` | menu: the map left open after `cutmap.sav`; errors: a load on a disk short of one byte starts the game on the cut map, which crashes |
| `gamestate-save-name` | errors: the new save is refused (a broken link has its name) |
| `maputil-cache-separator` | menu: no cache in the folder, the old file still there, the maps read again |
| `maputil-cache-close` | menu: a cache cut short is left |
| `NativeSaveFile.cpp`: no exclusive creation, no second name, old parts kept, locked parts removed, `fclose` ignored, permissions lost, a link replaced, a broken link's name free | `native_save_file`, each |
| `DeleteFile` with `remove`; each of the three other calls with the raw path | `native_save_file`; `native_d3d8_shim`, each |

No test: the guards `railroad-wrap-*` and `-track-end` (no data reaches
them; batch 48c tests them on made-up tracks) and `gamestatemap-extract-read` (a buffer leaked by a damaged save).

**Under load**: the six menu tests three times in a row, `ctest -j 4` at nice
10 beside 48 busy loops at nice 5 on 32 threads (load average 75, up to 118):
18 of 18 runs passed. They had also passed once beside two builds.

**The missions the review could not reach.** Two scenarios of the review's
kind on the fixed engine, for Zero Hour's and Generals' USA, GLA and China.
The first, in mission 1 and 2: a save during the opening scene and one in
play, loaded, the picture and the state compared. The second goes through
the campaign to its last mission: each mission won, its own save loaded from
the main menu, a save made in play and loaded with the logic CRC of every
later frame compared, orders given, CONTINUE (5 missions each in Zero Hour, 7 in Generals).
Nothing is wrong with a save or a load there. Three differences, all looked
into: the picture after a load within a minute of Zero Hour's USA01 and
Generals' USA01 opening scenes is a few pixels off (the camera's pitch, which
no save has); Zero Hour's USA02 offers a battleship as its first unit, which
does not move; and some Zero Hour missions started from their save have other
logic CRCs than the same mission reached by CONTINUE (USA 3 to 5, GLA 5,
China 2 and 5, from the first frames or the 25th). The words behind the CRCs
(`RTS_CRC_DUMP_*`, five of the six missions) differ only in the running
numbers of the AI's groups, one higher after the menus, whose selection
messages make a group more; every object, its place and the picture are the
same at frame 60. The code is the original's.

**Not changed, the original's behaviour**: as listed in batch 48, less the
scorch marks. Which of its four pictures a mark made after the load is drawn
with is the client's random choice, as before.

**Results.**
`ctest_matrix.sh -j 4`, no skips and no failures: -O2 with `--long`
272 of 272, Clang with ASan 254 of 254, the default tree 105 of 105. Windows
text (`windows_epp_hash.py`, base da0d31d68): 2035 units in each of the debug
and release trees, 0 differ.

**Open.**
- A compressed `.map` file cut short makes the engine write past a buffer as
  it reads it (seen in the mutant above: glibc's heap check, under
  `CachedFileInputStream::open`): a damaged map of the user's own can still
  crash the game. Shared code, not looked into. (Fixed natively in batch 50.)
- The issues to report upstream: the endless draw for a halted game, the
  loaded train's ring, and batch 48's save that no load accepts.
- Not tried: a real display, a real full disk, a stalled network game, the
  Challenge campaign.

## Batch 48c: review fixes for batch 48b, older save gaps (2026-12-13)

Branch `t3/fix-48b-reviews` on `port/64bit-review-fixes` (2cc0816b4). All
engine changes are native only (two new files compiled outside Windows,
shadow patches, `NativeSave*.cpp`); the Windows text is unchanged. The native
block is now **version 9**; saves of versions 6 to 8 load as before.

**What a player would notice**

1. *Generals' later missions go on as they should after a load.* Scripts may
   switch whole groups of scripts on or off. Generals' saves do not say which
   are on (Zero Hour's do), so a load put every group back as the map has it.
   In GLA's last mission saved at frame 1351 or 1900 a group was off again
   and the map it reveals stayed hidden (the shroud counts at frame 2101).
   `side-script-group-active`: in the native block's side channel.
2. *A train car destroyed after a load blows up its neighbours as it would
   have.* A car's maker is the locomotive, and a blast spares its source's
   maker. A load coupled the cars again and made each one's maker the car
   ahead of it, over the saved one, so the blast spared that car and hit the
   locomotive (Generals' China mission 5, `TrainCar01` killed at 100 or 150,
   then saved). `railroad-load-producer`, both games.
3. *Zero Hour's aircraft carrier gets its jets* in a game saved in its first
   frame (USA mission 2). The deck is laid out in its first update; a load
   before that took the empty layout for a finished one.
   `flightdeck-load-lazy-info`.
4. *A scripted aircraft still does what its script said* (found by the survey
   below: Zero Hour's USA mission 3 saved at 1361). An order that waits until
   a helicopter has unloaded, a jet has landed or a hacker has packed is
   saved without who gave it: the original writes the command's type twice
   and the source never. A loaded order counted as the player's, which,
   unlike a script's, must stay on the visible map: the helicopter that a
   script sends off the map stayed at its edge.
   `side-command-source`, both games; without a saved source (older saves)
   it is the player's.
5. *A save is not lost to a second running game, or on unusual file systems.*
   See the next section.
6. *A map of one's own that was edited shows its new players and start
   positions* even if its size is the same, and Generals shows its name, not
   its file's.

And one nobody sees: Zero Hour posts "switch retaliation mode" into the
message stream and carries it out a frame later. A save between the two lost
it, and the mode changed up to a second late (USA mission 5 saved at 1111).
The block says whether one is waiting.

**Writing a file whole or not at all** is now one class, `NativeFileReplace`
(`Common/NativeFileReplace.h`), used for saves and for `MapCache.ini`:
- The lock of the unfinished file (`NAME.part`) is kept on a second
  descriptor until after the rename, so that `fclose` can still report a late
  write error. After the lock is got, the name must still be this file's
  (device and inode); else the next name is tried.
- Cleanup removes a part only if it could open it, lock it, and the name is
  still the locked file's. **Not being able to lock means not removing**: on a
  file system without `flock` old parts stay.
- `fchmod` refused when saving over an old save (some FUSE and network file
  systems) no longer refuses the save; nor does `fsync` where there is none
  (EINVAL, ENOSYS, ENOTSUP). Any other `fsync` error is a failed save.
- In the folder that a linked save leads to only this save's own parts are
  removed.
- **Changed from batch 48b:** a link at the part's name is left there, not
  removed, as the game never makes one; the save takes the next name.

**The map cache.** The misnamed `Maps\MapCache.ini` is opened without
following links or blocking, and only a regular file that begins as the
game's is removed. A cached user map stands only while its file has the time
the cache has always stored (`maputil-cache-same`); the format is the same.
Generals' cache keeps no name tags: a user's map whose name there is not its
file's is read again, so such maps are read at every start, as all were
before batch 48b. Damaged or hand-edited caches were left to batch 50.

**Looking for relatives.**
- Every campaign mission of both games and the challenges, saved at frames 1,
  5, 600, 1111, 1900, 3333, 4100 and 7000 (271 lines; those that name no
  mission, or a frame after the game's end, do not count): two new finds,
  items 4 and the retaliation mode. Both are fixed, nothing else differs.
- Script state: everything else that scripts change is saved. Makers: no
  other load path sets one. Layouts built in the first
  update: only the carrier's and the airfield's (the latter was fixed
  earlier).

**The tests**
- `native_save_file*`: two games at each of the points above (another game
  acts right after `fclose` or right before `flock`), `rename`, `fsync`,
  `fclose`, `fchmod` and `flock` made to fail (`--wrap`), a FIFO and links at
  the names. A failure is a FAIL line, not an exception.
- `saveload_setups.txt`: six setups (`g-*`). `saveload_trains.txt`:
  `zh-train-checks`/`gen-train-checks` (`train_checks.cpp`, script
  action `trains`): the wrap and track-end guards on made-up tracks, the
  trailer search that a loaded car skips and its ring check, each alone.
- `native_retail_{zh,generals}_w3d_saveload_maps`: the user's map cache, taken
  out of the menu test; 20 s.

**Each test against its reverted fix**, -O2, one at a time:

| reverted | its test |
|---|---|
| `side-script-group-active` | both `g-gen-GLA7-*` |
| `railroad-load-producer` | `g-gen-chi5-cars-151`; both train checks |
| `flightdeck-load-lazy-info` | `g-zh-USA2-1` |
| `side-command-source` | `g-zh-USA3-1361` |
| the retaliation mode (`restoreV9`) | `g-zh-USA5-1111`, and the round trip of `g-zh-USA2-1` |
| `railroad-hitch-search`: the loaded car's skip | both train checks: "a loaded train's last car takes no new one" |
| the same: the ring check | both train checks: the engine crashes |
| `railroad-wrap-conductor`, `-wrap-position`, `-track-end` | both train checks, each with a message of its own |
| `NativeFileReplace.cpp`, 17 ways | `native_save_file`: 16; the 17th (the cleanup follows links) is guarded twice, and fails without both |
| `maputil-cache-open` and `-close` | maps: the cache cut short on a full disk, twice |
| `maputil-cache-same`; its time alone; its Generals name alone | maps: each |
| `maputil-cache-separator`; the misnamed file's removal alone | maps: each |

Saves made by batch 48b's engine (version 8; Zero Hour's USA mission 5, a
skirmish between AIs, Generals' China mission 5) load in the new one with
every later logic CRC equal.

**Results.**
`ctest_matrix.sh -j 4`, no skips and no failures: -O2 with `--long` 274 of
274; Clang with ASan 256 of 256 (in two runs: the first met the two hours a
command may take); the default tree 105 of 105. After the -O2 run one line
moved, China's cars, from the trains' list to `saveload_setups.txt`; the six
new setups were run again from there at -O2. Windows text
(`windows_epp_hash.py`, base da0d31d68): 2035 units in each of the debug and
release trees, 0 differ.

The long lists (`saveload_setups.txt` and the scenarios) are for -O2 trees:
tried here under Clang's ASan, they run into ctest's hour, and the missions'
own data raises assertions in a debug tree (audio events asked for twice,
templates that do not exist). Over the setups that ran, no load differed
and the sanitizers had one complaint, under "Open".

**Open.**
- A mission whose `map.ini` overrides weapons leaks those overrides, some KB
  each time it starts or is loaded (`WeaponStore::newOverride`; Zero Hour's
  USA mission 4 and GLA 4, many of Generals'). The original's; ASan over
  the long list shows it. Not fixed.
- Other commands that wait in the message stream at the moment of a save (a
  player's click in that very frame) are not saved, as in the original.
- On a file system without `flock` the parts of saves cut short stay until
  the user removes them. (Batch 50b: for a day.)
- To report upstream: the script groups of Generals' saves, the train cars'
  producer, the carrier saved before its first update, and the command's
  type written twice (`AICommandParmsStorage::doXfer`). All four are the
  original's and are on Windows too.

## Batch 50: damaged maps, replays and saves (2026-12-19)

Branch `t3/damaged-map-files` on eff1bcdaa (batch 48c). Maps come from the
internet and from other players, replays and saves are passed on: a file that
is cut short, damaged or made to do harm must be left out or refused, not
crash the game. All engine changes are native only (`Compression/NativeDecode.*`,
`Common/NativeFileChecks.h`, `Common/NativeCommandCheck.h`, the "Batch 50" block
of `NativeShadow.cmake`, the native save block, the headless terrain, a second
LZHL patch); the Windows text is unchanged. GameNetwork was left alone.

**The reported crash.** Every `.map` is read through `CachedFileInputStream`,
which takes the uncompressed size from the file and hands a buffer of that
size to a decoder. The three EAC decoders (RefPack, which the game's own maps
use, BTree and Huffman) are not told how long the input is nor how large the
output may be: a cut file read past the one and wrote past the other. LZHL
("nox") checked its code tables with assertions only. zlib was sound. The
native decoders stop at both bounds and refuse a stream that does not give
exactly its size; the size itself is limited by the file's and at most 256 MB.

**What else was wrong.** Every item is in the Windows builds too and is for a
report upstream, but where it says otherwise.

*Maps (the list, and a game started on one)*
- A map that could not be read ended the whole game at startup, because the
  map list lets the reader's exception out; started by a name or a replay it
  ended the game as well. Such a map now is not in the list, and a game whose
  map or `map.ini` cannot be loaded goes back to the menu with a message.
- The table of names and the chunks: counts and sizes past the file, values
  read past its end used without having been read, a sum that overflows.
- The height map and its tiles: number of play areas, blended tiles, cliffs,
  texture and edge classes past their arrays; first tiles and edge classes as
  indexes; chunks missing, twice, or in the wrong order; arrays an old
  version's file has no values for.
- The time of day is an index. A trigger area's point count;
  a water area without points. Coordinates that are no numbers, or so large
  that the cells' numbers overflow. `normalizeAngle` never ends for an angle
  of 1e8 and more (it subtracts 2 pi until it is small).
- Scripts: more parameters than the 12 there is room for, a condition of
  version 2, the kind-of index, counter and flag numbers from the file;
  Generals does not compare a script's parameters with their template (Zero
  Hour does), so an action read others than it had.
- Script actions on any arguments: the font string of the cinematic text read
  past its end; the number of a cave, to which a list grows (a `map.ini`'s and
  a save's too), never ended for a negative one;
  TEAM_ALL_USE_COMMANDBUTTON_ON_NAMED reads a third parameter that its template
  does not have; a camera shake at a waypoint there is not (Zero Hour); the
  multiplayer victory conditions in a solo game use player -1.
- The music a map's script chose stayed after the game: the next game's save
  named it and its load played it, and a name of more than 255 characters
  made every later save fail. This needs no damage.
- The map's name went into `MapCache.ini` as it is: one with a line end wrote
  lines of its own there.

*map.ini and map.str*
- A `GameData` block made the next reset loop for ever, and freed the weapon
  bonuses of the game's own data.
- A `Locomotor =` line for one of the game's objects changes the list that
  the object and its override share. The map's override is dropped after the
  game, the list was not: the next games kept it, and a locomotor that the
  `map.ini` itself had defined was freed memory by then. This needs no
  damage. Natively the lists go back to what they were (so the next game is
  that of a fresh start; on Windows it is not, and players with other games
  behind them would go out of sync).
- An object with an AI and no body crashed the game; one with a radius of
  500000 asked for gigabytes. Both refuse the map now.
- A `map.str` that ends inside a text never ended; a wave's name, the longest
  line and the longest text went past their buffers; more strings than were
  counted; the map's texts were used as formats (`%s` in one crashed it).

*MapCache.ini*: the player count is the number of start positions read; the
entries' fields could be unset. A damaged entry is dropped and its map read.

*Preview images* (`.tga`): a palette that starts past 0 or has more colors
than 256 went past the callers' 1 KB on the stack; runs past the image's end;
sizes that overflow; an image reported as loaded without one.

*Replays*: the text reader writes one past its 1024 characters; a CRC
interval of 0 divides by zero; commands no player can give, and arguments of
the wrong type or number, reach the logic (checked in
`NativeCommandCheck.h`); the difficulty is an index; a replay whose commands
end before its map is loaded left that start pending, and the next replay in
the same run began on top of it. `-replay` on a map that is not there now
counts as an error.

*Saves*: a save has nothing to tell damage by, and most of its readers trust
it. The native block is now **version 10**: version 9's layout, then the length
and a CRC-32 of the file before it; a damaged native save is refused before
anything is read. Older saves load as before. For a Windows save (or an old
one) these are checked: a block's size (4 GB were asked for), the numbers of
counters, flags and attack priorities, teams without a player, objects at no
place, an icon's name, a frame after which no update comes (an endless loop),
a game mode of a network game, the name of the map in it (which could have
been another save's, and was written over), yes and no as other than 1 and 0, the
teams a failed load left with a player (freed by the next game's start).
The other fields are not: such a save can still load into a game that is not
the saved one.

**What stays the same.** Valid files: every map of both installs (150 of Zero
Hour's, 55 of Generals') starts, and the replays' pins and all retail CRCs are
unchanged (the matrix). The limits are above anything the installs have: no
object of theirs is larger than 1117 (limit 10000), no texture wider than 1024
(8192).
A map from a converter (`GeneralsReplays`' Defcon6) has -1 for "no cliffs" and
"no edge classes"; the first version of the checks refused it, which the
Windows replays' test showed. Negative counts are none, as in the engine.
An action with the right parameters keeps any numbers it has.

**The tests.**
- `native_compression_bounds` (and `_long`): all decoders over every cut and
  many changed streams, with the buffers' ends guarded; valid streams of each
  kind come out as before.
- `native_damaged_files_{zh,generals}` (and `_long`): the engine over damaged
  files in one process (`native_headless_engine --damaged KIND:CASES[:SEED]`,
  `Headless/damaged_files.h`). The kind `aimed` has one case per check of the
  map's readers with what must come of the map; the first cases of `scripts`,
  `ini`, `replay` and `save` are the same for theirs; the others are cut short,
  extreme and random changes. After each kind the undamaged map must give the
  logic CRC it gave before.
- `native_retail_{zh,generals}_damaged_files` (and `_long`): the same over the
  install's maps and a skirmish recorded and saved there; `_long` also starts
  every map as it is (`good`).
- `.tga` files in `native_wwlib_64bit` and `native_retail_zh_ww3d2_render`; a
  flipped bit of the file before the native block in the retail save tests.
- UBSan passes over what `Data/damaged_files.supp` lists, with the reasons
  (sums of a script's own numbers, mostly).

Times at -O2 (-j4): the `native_damaged_files_*` 9 s each, the retail ones 11
and 14 s, `native_compression_bounds` 3 s; the long ones 100 and 126 s, 558 and
727 s, 160 s. Under Clang ASan about 50, 30 and 45, 37 s.

**Each fix against its revert.** Every patch was put back alone in the ASan
engines of both games (83 of Zero Hour's 112 fail the cases above, 70 of
Generals' 101); unchanged objects put through the same steps pass. What does not
fail:
- a second guard, where the first stops the file already, or a value that was
  only never set, which ASan and UBSan do not see (`datachunk-read-int` fails
  or not by what the memory held): `datachunk-cached-read`,
  `-toc-name`, `-read-int`, `-read-byte`, `-read-array`, `-read-length`,
  `-read-ascii`, `heightmap-blend-arrays`, `inimapcache-empty`, the
  `recorder-read-*` and `recorder-header-discons`, `cavecontain-load-index`,
  `xfer-bool-byte`, `locomotor-map-sets-new`;
- a write past one array into the next of the same object:
  `gametext-text-end`, and `gametext-quote-end`, whose loop now ends in
  `gametext-wave-end`'s check;
- no test reaches it: `object-load-position` (a layout older than any save of
  the retail games), `replaysimulation-refused-window` (the window build's
  copy), `worldheightmap-timeofday` (the W3D engine's copy of the headless
  terrain's check), `scriptactions-cinematic-size` (the headless client makes
  no fonts), `scripts-parameter-real` (the values it replaces go into sums);
- in Generals only: `maputil-name-tag` (its cache has the name itself, encoded),
  `player-init-teams` and `gamelogic-load-no-team` (Zero Hour's cases find
  both);
- `recorder-header-bools` with `recorder-header-discons` (the one does not
  compile without the other): yes and no as other bytes, which nothing sees.

The patches of `InGameUI.h` and `.cpp` (a map's texts used as formats) do not
compile alone either. Put back together they went unnoticed at first: the
synthetic game had no texts of its own (its `Generals.csf` is in
`Data/English`, the engine looks in the `Data/english` beside it), and without
any the game does not look up a map's. The damaged runs now have one, the first
case of `ini` compares the text shown, and both games crash without the
patches.

**Results.** -O2 with `--long`: 284 tests; Clang ASan and UBSan: 261; default
tree (Zero Hour only): 108; all passed, 0 skipped, 0 failed. After these runs
only the damaged-file driver and its fixture changed (the game's own text and
the comparison above); those tests were run again in all three trees (the long
ones at -O2) and passed, and the reverts of the text and script patches gave
the same as before. Windows text: 2035 units per tree, 0 differ, both trees.

**Open.**
- The report upstream (the list above).
- Not looked at: `.w3d` models, `.dds` textures, sounds and `.big` files
  (mods; a map cannot bring them), and what comes over the network.

## Batch 50b: review fixes for batches 48c and 50 (2026-12-20)

Branch `t3/fix-50-reviews`. Both reviews of batch 50 found maps that the
Windows game plays and the native one refused or played another way. The rule
now, for maps, `map.ini`, replays and the orders in them: **what the Windows
game accepts and plays is accepted and gives the same game; a file is refused
only where the Windows game ends, hangs or writes over memory. One bad field it
tolerates does what it does there.** Native clients are to play against Windows
ones, and one that leaves out an object is out of sync from frame 0. Everything
is native only; the Windows text is unchanged.

**How it was checked.** The oracle is the VC6 build of this source under Wine
(batch 44), and the native engine of eff1bcdaa, from before batch 50's checks.
- 358 synthetic maps (179 per game: a small map of the install's with one field
  changed) were recorded as skirmishes by the old native engine, played by VC6
  and started by the new one: 338 have VC6's logic CRCs, the other 20 are
  listed under "Where native and Windows still differ".
- 57 replays with orders to places and angles far off the map, infinite or no
  number at all (and their controls): equal to VC6 at every check but for the
  four with NaN below.
- `native_retail_{zh,generals}_far_orders` keep one such replay of each game
  (recordings from `GeneralsReplays`, cut at frame 2500, places and angles
  changed; the CRC messages in them are what VC6 computed). VC6 hangs on an
  angle of 3e9, so the fixtures stay below 1e8.
- The cases of the damaged-file driver that must play have the CRCs of the old
  engine as pins (`kGameCrcs`).

**A. Maps that are accepted again**
- An object at any place and angle, NaN too. Batch 50 dropped those beyond
  1e7. The object is made where the file says and what cannot cope is made
  safe: the partition's and the pathfinder's cells, shroud and threat circles,
  the radar, trigger areas, lines, paths. The sums wrap and the conversions
  keep the low 32 bits, as x86 and VC6 do (`Common/NativeWrapInt.h`,
  `simulationRealToInt`). VC6's `<` is true of NaN: an object at no number is
  on the map there, and so it is here.
- A river's start that is no point of it any more, as World Builder leaves
  one. The other readers of `riverStart`: `W3DWater.cpp`'s drawing (guarded
  against a start past the end; a negative or huge one is now, too), World
  Builder's, and the writers.
- A point of a trigger area anywhere, and an area with no point.
- A time of day that is none: the game keeps the one it has, as
  `setTimeOfDay` does. It is an index in the lighting all the same, so it is
  read as "invalid" there.
- An edge class or texture class with odd first tiles, widths and counts: what
  is not used as an index may be anything. One whose tiles would be written
  outside the array is refused still.
- Anything after the last chunk, and a chunk of any size: past the file's end,
  smaller than what is in it, or negative (the original reads on).
- Script coordinates and build lists anywhere; a list of play areas that is
  empty, or with a first one of no size.
- `map.ini`: an object without a body but with an AI, and objects larger than
  any map. The first gets an inactive body if one is made (Windows crashes
  then); a radius counts as 200000 at most, more than the diagonal of the
  largest map (115852), so every cell is in it as on Windows.
- `normalizeAngle` gives what VC6 does between 1e8 and 2^27; from there on the
  subtraction does not change the number and Windows hangs.
- Script actions with fewer parameters than Generals' template has read what
  memory held; the missing ones are there now, empty. A chunk that comes twice
  is the second one, as on Windows.
- Recorded orders with any place or angle; a replay with a CRC interval below
  0 (only 0 divides).
- A cave's number up to 2^24 (it was 65535); the list is as long as the number.
- A play area of any shape up to batch 50's area. From 24000 pathfinding zones on
  (10 x 10 cells each at least, so 1550 x 1550 will do) the original writes past
  two arrays on its stack; it was there before batch 50 and the long damaged-file
  run found it ("stack smashing detected" in Generals). The zones are counted in
  16 bits, so Zero Hour plays some far larger ones again: of eight with 7 to 66
  million cells VC6 played six, with native's CRCs (it ended or hung on two), so
  they are not refused. Such a map takes 34 bytes a cell natively, which the
  damaged-file driver now allows a map case (it failed above 500 MB).

**Where native and Windows still differ, and why**
- Orders with NaN for an angle or an x (`gena-angnan`, `zha-angnan`,
  `zha-xnan`, `zhb-xnan`, of the 57): VC6's and GCC's compares with NaN branch
  apart in too many places of the AI. No player can give such an order.
- A start position whose x is NaN: the same; VC6 makes one unit less (2 maps).
- An angle of 2^27 and more: Windows hangs, native plays with 0 (8 of the 20
  maps).
- An object with an AI and no body *on* the map: Windows crashes.
- A play area of 24000 to 65535 zones: both Windows games end while loading
  (Generals above that too); native plays.
- A radius above 200000, and a cave number from 2^24 on (the list would take
  more than 128 MB).
- Five maps in each game that neither plays (a second play area of
  100000 x 100000, a second and smaller height map, three compressed headers
  with a wrong size): Windows ends, native refuses.
- Refused, as Windows writes or reads outside its arrays there, or never ends:
  more blend, edge, cliff or texture classes than the arrays hold and tiles
  written outside them; more than 12 parameters in a script's call, a
  kind-of number that is none, the old condition without room for the one it
  adds; files cut short inside a value; a map that is not there; pictures
  wider than 8192; the replay header's and the texts' lengths of batch 50.
- A map's name with a line end, `;` or spaces at its ends is shown as its
  file's name, as `MapCache.ini` cannot hold it.

**B. Saves.** A save names objects, teams and scripts by number or name, and the
loads looked them up with an assertion only. Refused now, in a Windows save
too (a native one's checksum finds it first): an object twice on the radar; a
team, a unit's template, a player's own team, an energy's owner, a running
script or a bridge that is not there; a unit twice in a container or the
tunnels, or in two teams; a drawable named twice; a ghost object's object
twice; a unit docking at what is no dock; particle systems whose master and
slave do not agree. Found by reading every `loadPostProcess`, then with 1600
saves in which one to three IDs were replaced by those of other live objects:
three kinds still crashed and are fixed, and those files and the review's
three are refused. The undamaged saves they were made of load as before.

**C. Damaged native saves.** The block is **version 11** (its checksum covers the
version byte). What a load does:

| the file | the load |
|---|---|
| no native block, nor its name | a Windows save: as on Windows |
| a whole block, the file before it as saved | loads |
| a whole block, the file before it changed | refused |
| a block that is damaged, there twice, cut, or not where the blocks lead to | refused (was: loaded as a Windows save) |
| a whole block of a later version | the block is skipped, the rest (which its checksum covers) loads as on Windows |

The name counts as there with up to 3 of its 22 bytes changed. Later versions
must keep the block's end as it is (`NativeSaveState.cpp` says what).

**D. `NativeFileReplace`.** Without a second descriptor for the lock the write
fails and the part goes while the lock is held. Where there is no `flock`, a part
nobody wrote to for a day is removed; 100 of them used up the names. (Batch
48c's "stay until the user removes them" no longer holds.)

**E. Leaks of refused maps.** Scripts, conditions, actions, parameters, groups,
lists, build lists and trigger areas belong to a holder until they are
attached. The synthetic damaged-file tests run with LeakSanitizer
(`Data/damaged_files.lsan.supp` has the two leaks that are the engine's own).

**F. Saves of block versions 5 and 6 made in a cinematic** still load with the
input on. The only sign of a cinematic in those saves is the letter box, and a
wrong guess is worse than none: an input that is off by mistake stays off for
good if no script turns it on again, where one that is on lets the player click
during the cinematic. The menu offers no save during one, so few such saves can
exist.

**G. `ClipLine2D`** computes with `NativeWrapInt`: x86's bits, no undefined
overflow.

**Batch 50's record, corrected.** "Objects at no place", coordinates and the time
of day are no longer refused; the limit of 10000 is gone; the two `map.ini`
refusals are gone; the patches `datachunk-fits`, `heightmap-customedge`,
`maputil-positions`, `object-load-place`, `object-load-position`,
`polygontrigger-point` and `scripts-parameter-coord`/`-real` no longer exist.

**Tests.** `native_damaged_files_*` has new kinds of fixed cases: places (the
cells, radar, shroud, pathfinder, trigger areas, lines, moves from a place far
off), files that end inside a script, loads that must be refused one block at
a time, and maps that are played must be in the map list.

**Each fix against its revert**, one at a time, in the ASan and UBSan engines of
both games: each patch put back to the original's text, or to batch 50's where
it had one. The damaged-file driver fails for all but these (batch 49b
found twelve more that failed in one build or game only, or in none, and
added cases: its record has the table):
- `worldheightmap-*`, `w3dwater-river-start`, `radar-draw-place` and the
  `w3dradar-*` are in the W3D engine only, which no test runs on a damaged map.
  They were reverted in it by hand over 51 of the synthetic maps: 10 of the 16
  crash or report. Not shown: `worldheightmap-edge-width` (needs a full edge
  texture), `-raw-tile` (the flat terrain's textures), `w3dradar-hero-icon` and
  `-point` (no hero, no radar yet), `w3dwater-river-none` (a river of one point
  draws 65535 triangles of nothing) and `heightmap-edgeclass` there (the driver
  has it).
- `bridgebehavior-load-bridge`, `opencontain-load-twice`,
  `tunneltracker-load-twice`, `player-load-team`,
  `w3dghostobject-load-partition` and the `particlesys-*`: by reading; 800 saves
  with wrong IDs did not reach them with all of them reverted. (That run crashed
  on 28 files for `team-member-order` and `gameclient-load-twice`, and gave
  `aidock-load-goal`.)
- `aistates-cell`, `ocl-cell`, `parachute-cell` and `dynamicshroud-place`:
  conversions of a place beyond 2^31 cells, as in the patches that a test does
  reach; they need retail objects there.
- `zonemanager-collapsed`: memory never written, read only after the zones' count
  has wrapped.
- `inimapcache-checked` (the entry is dropped and the map read again: the same
  list) and `sideslist-build-place` (the maps of the VC6 comparison have it).
- `skirmishmenu-preview-places`: the menu's preview of a map with a start
  position far off; not driven.

**Results.** `ctest_matrix.sh -j 4`, 0 skips: Clang ASan and UBSan 263 of 263,
default tree 109 of 109. `-O2` with `--long` 285 of 286: the one failure was the
driver's own 500 MB limit on `native_damaged_files_generals_long` (above); with
that changed, in the driver only, it, the nine other damaged-file tests and
`native_w3d_env_pinned` pass, and the rest was not run again. Windows text
(`windows_epp_hash.py`, base da0d31d68): 2035 units in each of the debug and
release trees, 0 differ, 0 failed; the one commit after it changes shadow patches
and tests only.

**Open.**
- For upstream, besides batch 50's list: everything under B, and a river's
  negative start.
- The W3D engine asserts in a debug build on a camera at NaN (a start position
  of no number); the -O2 one plays on.

## Batch 49: LAN games between native clients (2026-12-19)

Branch `t3/lan-multiplayer` from `port/64bit-review-fixes` at 2cc0816b4, rebased
onto 909481802 (batch 50b). Nobody had run two native clients against each
other. This batch runs two to four of them on one machine, each in a network namespace of its own on a bridge in a
private one, driven through the real menus, and a VC6 build under Wine among
them. No datagram left the private namespace: the driver refuses to run
without its own network (`RTS_HEADLESS_NETWORK=private` checks that the
namespace belongs to a new user namespace).

**Bugs found and fixed** (native only: new files and shadow patches)

1. *No lobby saw another.* WinSock delivers a network's broadcasts to a
   socket bound to the machine's address; Linux does not. `UDP` now has a
   second socket for them (`udp-broadcast-*`, `NativeSocket.cpp`).
2. *The machine's address was the host name's* line in `/etc/hosts`
   (127.0.1.1 on Debian; none at all crashed the lobby). Now the interfaces'
   (`ipenumeration-*`, `getifaddrs`).
3. *A map transfer never ended*: the progress compares the path the host
   announced with the one received, by case, and the two differ in it
   (`connectionmanager-progress-path`).
4. *A user map's map.ini was not sent*, and the match went out of sync: the
   path put together again lost its leading "/" (`gameinfo-map-ini-mask`).
5. *A received file could be written outside a map's folder*, with an
   allowed extension: `Options.ini`, `MapCache.ini`, through `..`. Now only
   `Maps\FOLDER\FILE` of the user's data (`connectionmanager-receive-folder`,
   `NativeNetGuard.cpp`).
6. *Commands with a slot or a rate out of range*: PLAYERLEAVE,
   DESTROYPLAYER, DISCONNECTPLAYER and DISCONNECTVOTE for slot 8 and more
   read and wrote past arrays, RUNAHEAD with 0 frames a second divided by
   it (`connectionmanager-usable`).
7. *A received compressed map whose data makes more than its header says*
   wrote past the buffer when the map cache read it. Batch 50's decoders end
   that for every map, so a received one is written as Windows writes it and
   judged by the map's reader (`hostile` sends five such maps and has the list
   read again).
8. *Two wrappers that bring one and the same command* (a duplicate with
   another number) dereferenced null (`netcommandwrapperlist-repeated`).
9. *Trains ran apart from VC6 from their second frame* on every map that has
   them (Alpine Assault, the lobby's first map): thirteen places in
   `RailroadGuideAIUpdate.cpp`, both games, whose sums VC6 adds in another
   order or keeps unrounded (`railroad-*`, pinned in
   `shadow_vc6_sites.json` from the VC6 build's own instructions). No replay
   of the suite had a train. Native clients agreed with each other.
10. *A building with a particle emitter entering the fog of war crashed the
   client* (a ten minute match did it in both builds at once): its ghost
   clones the emitter, whose user string is null, through `_strdup`, which
   gives null for null in Microsoft's runtime and read address 0 here
   (`D3D8Shim/WinBase.h`; checked in `ww3d2_render`).
11. *A Strategy Center's battle plan put native and Windows clients out of
   sync*: `BitFlags::xfer` gives a bit set to the logic CRC with
   `sizeof( this )`, the size of a pointer: 4 bytes of it on Windows, 8
   natively (`bitflags-crc-size`; checked by every retail run of the engine
   driver, `checkBitSetCRC`).
12. *A script's timer ran a frame longer than VC6's*: "10 seconds" are
   `(10 * frames per ms) * 1000` = 300 frames in VC6's order and 301 in the
   text's, so a beaten computer player sold its buildings a frame late
   (`scriptengine-timer-frames`). Every skirmish AI script and campaign map
   with such a timer is concerned.
13. *Buildings that collapse or topple* fall as VC6 computes it
   (`structurecollapse-fall-rate`, nine `structuretopple-*`), and the
   distance to a vehicle's one crush point left (`physics-crush-too-far`):
   from VC6's instructions, found beside 12; no recording shows them.
14. *Places on a circle* (`r * Cos(a)`: a game's starting units, units put
   down around a container, scattered shots, mob members and drones, ...)
   could be an ulp off from VC6's, which multiplies the unrounded cosine: with
   one seed on Alpine Assault the first frame's CRC differed. All 24 such
   statements of the game logic now follow VC6 (`*-trig`,
   `VC6Expr.h`'s `UnroundedTrig`), and a rectangle's corners and bounds with
   them.
15. *A tank whose turning point comes within 0.1 of its goal read an angle
   nobody had set* (`rotateObjAroundLocoPivot` returns before it sets
   `relAngle`; the original's bug): its speed followed what the stack held,
   so two native builds, and the windowed and the headless engine of one
   build, could part (a 2v2v2 replay at frame 12695, a sentry drone). VC6
   finds a heap address there, what its caller's stack slot held, as a float
   nothing (batch 51b: not the locomotor's own address; 0x06B41D48 to
   0x0A49AAD0 in the Windows replays, the same as 0 up to 0x32C90FDB); now 0
   (`locomotor-treads-rel-angle`). An -O2 build with every automatic variable
   filled with a pattern (`-ftrivial-auto-var-init=pattern`) then computes the
   pinned CRCs of all 16 Windows replays and both LAN recordings: no other
   unset local reaches the logic there.
16. *A lobby message's `Bool` of 121 or chat type of 999* was read as it came,
   which is undefined (`makeNativeLANMessageUsable`, `lanapi-inbox-order`; a type of
   message there is none of is dropped). The debug matrix also found the quit
   menu and the score screen asking the victory conditions for the player in
   slot -1; batch 50 mends that (`victory-no-local-slot`).
17. *A guest could start the match with old settings, and so out of sync from
   frame 1* (the original's bug; the `direct` test met it once): the lobby's
   loop over the received messages ends at one that changes the screen (a join
   accepted, the host gone), and the next look ends at the first empty place.
   What lay behind stayed, and was applied over newer settings once enough
   messages came together. Now what is left moves to the front and is handled
   first (`lobby` has a guest hang as it joins). That still put messages that
   came during the join before older ones; batch 49b takes each message out
   of the buffer before it is handled (`lanapi-inbox-*`).

**What is refused from a peer**, by batch 50b's rule (what the Windows game
accepts is accepted; only what would crash, hang or write over memory is not),
and what a Windows client does with it:
- a slot of 8 and more in the four commands of 6: it reads and writes past its
  arrays;
- RUNAHEAD with 0 frames a second: it divides by 0. (A run-ahead of 0 or over
  `MAX_FRAMES_AHEAD` was refused too until batch 49b. A Windows client obeys
  it, so a native one does);
- a file that is not `Maps\FOLDER\FILE` of the user's data: it writes over its
  own settings. A host sends no other (`WouldMapTransfer`);
- nothing of a lobby message: a `Bool` that is not 0 is true, as there; an
  unknown type of message does nothing, as there.

**Orders no interface can give.** Every order of a match, the local player's too,
goes through one place on the same frame at every client
(`Network::RelayCommandsToCommandList`). **No order is checked or dropped
there**: a native client that dropped an order another client carries out would
go out of sync with it. That is batch 50b's rule for replays too
(`isRecordedCommand` refuses arguments of another type only, never by value),
taken one step further: an argument of another type is not refused in a match
either. It cannot lead astray: an argument is one union, read whole, and a
missing one is 0; what it holds is a value like any other, though behind a
shorter type it may differ from client to client, as between two Windows ones.
None is needed for the values: with 256 orders (16 kinds; NaN, infinite, up to
1e30; place or angle) from one player, both games' clients live, no read or write
goes astray (Clang ASan), and GCC -O2 and Clang -O0 clients stay in step (the
test `orders`; UBSan reports the arithmetic on such numbers, in integers that
then index nothing). No correct client sends any: every order at a place is
made from a point of the terrain the mouse hit (`screenToTerrain`, checked by
each caller). A hostile player can, and then:
- a Windows client carries them out as native ones do, but an angle of 2^27 and
  more makes its `normalizeAngle` run for ever (natively mended in batch 50, and
  without that the native client hangs in the test): the others get the
  disconnect screen. For the report upstream;
- with NaN, VC6's and GCC's compares part (batch 50b), and an arm64 client turns
  NaN into other integers than x86 does: such a game may leave step.

5 to 8 and 17 are in the code shared with Windows, which still has them:
**report them upstream** (5 and 6 are reachable by anyone who can send a datagram to
a player in a match: the game looks at no sender's address).

**With Windows players** (the VC6 build of this source under Wine, in the
same private network; `lan_test.py GAME ENGINE OUT windows exe=...`, by hand,
needs the VC6 build)
- *The wire is the same.* Every lobby message and every network command both
  builds write for the same game has the same bytes: `Data/lan_vc6_packets.json`
  holds what the VC6 build sent (43 lobby messages, 83 match packets, both
  games), and `w3d_lan_wire` compares the native layout, size, text (UTF-16),
  CRC and mask with them, and reads them back in.
- *Zero Hour works*, native or Windows as host: the lobby sees both, names
  and chat with Cyrillic and Chinese both ways, joining, setup, a match with
  computer players, chat and beacons in the game, a killed Windows client
  ends in the disconnect screen and the vote. A live match with a computer
  player ran in sync to its end (it beat both after some 12800 frames, seven
  minutes), both clients on the score screen.
- *Generals refuses the join*: its host compares the executable's CRC. VC6
  and the retail patch say the retail CD executable's (a constant, with the
  version and the scripts' CRC added); every other build says the CRC of its
  own file, so native and Windows clients, and also any two different native
  builds (GCC and Clang, x86-64 and arm64), get "JOIN FAILED ... Game has
  detected a mismatch". The INI CRCs are equal (0xFEAAE3F3 in Zero Hour,
  2566556871 in Generals). Needed for a join: that native builds say the
  retail constant as the VC6 build does (`GENERALS_108_CD_EXE_CRC`). That is
  a promise to simulate as the retail game does and the maintainers' to make,
  so the check is as it was; the test sets the CRC by a test-only command and
  then plays Generals too, as host and as guest, live in sync to the end of
  a match as well (some 13500 frames).
- *Staying in sync*: native recordings of LAN matches with bots, computer
  players and a bad network are played by the VC6 build with the CRCs native
  computes at every check, to their ends: 5 of 5 in Zero Hour (125 to 180
  checks, up to 18000 frames), 2 of 2 in Generals (99 and 173), and the two
  Alpine Assault recordings of batch 40 (55 each, the trains). Two are kept as
  tests (`native_retail_*_lan_replay`).
- *Further than before*: fixes 12 to 14 also bring the Windows replays played
  on past their own mismatch far closer to the VC6 build: 4403 of the 5513
  checks of Zero Hour's ten equal VC6's (1079 before), 2157 of Generals' 2336
  (1263); every first difference is as late as before or later. One Zero Hour
  recording agrees for 1733 of 1766 checks. The pins in
  `retail_windows_replays_*_checks.txt` are refreshed.
- *Real retail 1.04 / 1.08 players*: not tried (no such build runs here). The
  VC6 build of this source itself leaves retail recordings at frames 2030 to
  8334 (batch 44), so a match against the retail executable must be expected
  to mismatch in a few minutes whatever the native build does, as one
  between the VC6 build and retail would.

**Tests** (both games, offscreen, skipping with 77 without namespaces or the
retail data)
- `native_retail_{zh,generals}_w3d_lan_*` (`lan_test.py`, `lan_net.py`, the
  client's side `Headless/w3d_lan.cpp`): `lobby` (names, chat, seeing each
  other, leaving), `match` (a bad network, bots, computer players, machines of
  different speeds, the CRCs of every frame), `games` (three players and a
  computer player, alliances, the quit menu, beacons, surrender, victory,
  score screen, a second game), `drops` (a client that freezes and comes back,
  one that dies, a dead packet router, votes), `transfer` (a user map with all its files), `direct`, `addresses`
  (several interfaces, none, Network.ini), `online`, `mismatch`, `hostile`
  (some 200 datagrams no client sends), `wire` (VC6's packets), `long` (label
  long: ten minutes of game time).
- `lan_test.py ... match other=EXE` (GCC -O2 against Clang ASan at -O0: in
  sync for ten minutes in both games) and `... windows` (VC6) are by hand.
- In assertion builds each scenario names the original's assertions it
  provokes (`ALLOWED` in `lan_test.py`); any other fails it. The CRC log of a
  client ends when it leaves the match.
- `native_retail_*_lan_replay` runs in every build. Until the rebase onto batch
  50b it was left out of debug builds, because it failed there by the engine's
  own assertions, never by a sanitizer's report or a CRC. Now those are pinned
  by text and number (`--allow-assertion TEXT=COUNT`, `engine_main.cpp`): one
  more, one less or any other fails. What they are, each from its call stack or
  its data:
  - "Couldn't find player SkirmishAmerica" (120, Zero Hour) and the "Player does
    not exist for mask" it leads to (119): `SkirmishScripts.scb` names the
    players of all sides and the match has no American computer player;
  - "We attempted to find a generic script, but couldn't" (1 in each game):
    teams of `SkirmishScripts.scb` name it as a generic script hook
    ('China Leave Transports' in Zero Hour, 'China Apply Anti Tank Attack
    Priority' in Generals), and the file holds no script of that name;
  - "isCapableOfPurchasingScience" (2, Zero Hour): the test's bot buys what it
    cannot yet; the order is ignored;
  - "this routine is not reentrant" (39, Generals): a hunting unit's search
    (`AIHuntState`) asks its filter whether a weapon reaches the target, which
    searches for collisions (`Weapon::isWithinAttackRange`). The inner search
    ends before the outer goes on; they share only the mark of what was seen,
    so the outer may look at an object twice;
  - "checkfortransitionsnum is > 20" (52, Generals): rebels that cannot move
    attack what is out of range, and go from aim to chase to approach to aim
    until the guard says failure (the loop known from the shell map).

  That this hides no fault of the port: the code that asserts is shared or the
  game's own, not native; the same frames run under ASan and UBSan without a
  report; and the VC6 build plays both recordings with equal CRCs at every one
  of their checks (180 and 173), through all these frames, so it is in the same
  states there. A Windows debug build was not run.
- `shadow_vc6_sites` pins the new arithmetic to VC6's instructions.

**Results**
On the rebased tip (909481802 with this batch):
- -O2 with `--long`: 314 of 314 passed, 0 skipped (5939 s); Clang ASan and
  UBSan: 287 of 287, 0 skipped (5297 s); the default tree: 110 of 110, 0
  skipped.
- Windows text: 2035 units in each of b23-mingw and b14-mingw-rel against
  da0d31d68, 0 differ.
- On the base before (8e2329db8), one run of the -O2 matrix had one failure:
  `native_retail_zh_w3d_saveload`, with the machine at a load of 25 to 40: a
  click on the main menu's LOAD did nothing in 60 s, and in another process
  four effects (a muzzle flash, shells, a lens flare, smoke) were there after
  the load that were not in the save, one logic frame later. The logic CRCs
  were equal. It passed the three times it was repeated under such a load, and
  in both matrices above. Nothing of this batch is in that path; the causes
  were not traced. The second looks like the check's: a unit that fires in the
  one frame between the save and the comparison. (Both were the driver's:
  batch 49b.)
- Live against the VC6 build under Wine, on the final code: Zero Hour with
  either as host and Generals, 3300 frames each with a computer player, in
  sync. The two longer ones (to some 12800 and 13500 frames) were played before
  fix 17 and the rebase; the script calls them failed, as the match was decided
  before the frame asked for (`frames=`), without a mismatch until then.

**The original's behaviour, kept**
- Zero Hour's host does not compare the INI and executable CRCs at a join
  (`#if !RTS_ZEROHOUR`, "@todo Enable CRC checks!"); Generals' does.
- The lobby's messages are sent once and not acknowledged, the game's start
  among them: a guest whose datagram is lost stays in the lobby while the
  others wait for it in the match (the tests make the network bad only when
  every player has left the lobby).
- A name holds 12 UTF-16 units: the others see a longer one, or one of more
  than six characters beyond U+FFFF, cut (at a whole character natively).
- A full game refuses the next player; a map for fewer players than are in
  does not start. The lowest address is used when none was chosen.
- Two user maps with the same name in the list hide one another; `map.str`
  is not read for the map cache's names; a map of the same folder name is
  overwritten by a received one; a player who has the same map with another
  `map.ini` is not sent it, and the match goes out of sync.
- A network game has no pause: the quit menu opens over the running game.
- Votes against a player are counted at once; without them the disconnect
  screen waits 60 s. Each time the screen closes and opens the 60 s start anew.
- "Direct Connect" with a text that is no address uses an uninitialised one.
- Generals has no starting cash in the LAN game's setup.
- GameSpy: ONLINE shows "could not connect" at once (0.7 s) without a network.
- `ConnectionManager::reset`'s loops past the end are never reached.
- Having left a decided match, a client's logic runs on without orders until
  every peer has acknowledged its last packets (`Network::isFrameDataReady` is
  true for ever once it left): with 3% loss one client ended 470 frames after
  another. Nothing depends on those frames.

**Not done, open**
- Real retail players (above), and whether native Generals builds should say
  the retail executable's CRC (the maintainers').
- (Batch 49b: all but two, 00-03-45 and 15-00-59, are gone; batch 51b: those
  too, a NaN compare, not the Scorpion's angle batch 49b named.) The
  remaining differences past the recordings' own mismatches: Zero Hour's
  15-07-24 (first at 6610), 00-03-45 (10010), 366648 (10310); Generals'
  15-00-59 (7510), 10-54-36 (7910). Only direct `x * Sin(a)` expressions and
  the rectangles were gone through, not sums and cosines VC6 keeps in
  registers across statements.
- A map whose folder has letters outside ASCII goes between native clients
  (tried by hand: UTF-8); a Windows client reads the name in its code page.
- Native and Windows clients exchanged no map (native to native only).
- arm64 played the recordings (equal CRCs, under qemu) but no live match.
- Upstream: 5 to 8, 15 and 17, the start message sent once, and that a match takes
  every type of game message from a peer (`isMessageTypeWithinNetworkRange` is
  only checked without RETAIL_COMPATIBLE_CRC).
- No real network: namespaces on one machine with delay, loss, duplicates
  and reordering; no Wi-Fi, no firewall, no router between.

## Batch 49b: review fixes for batches 49 and 50b (2026-12-20)

Branch `t3/fix-49-reviews` from f80aed257. Two independent reviews (Fable,
Astra). Native only: new files' code, shadow patches and tests; the Windows
text is unchanged.

**A. The nuclear missile.** `NeutronMissileUpdate::doAttack`'s
`trueDir.Normalize()` is compiled by VC6 with the squares added z, y, x
(`neutron-truedir-zyx`; both games' objects hold the same code). Check 95310 of
replay 12-11-35 is now VC6's ADDB2145 (native had E35E4AF7), and so are all 991
of that replay.

**B. Every other such site.** The objects of both games were gone through for
each `length()`, `normalize()`, distance, inlined `Transform_Vector` and
rotation of the logic, then for divisions by a constant (VC6 multiplies by the
reciprocal), by the audit of batch 47, a list of every call and by hand. 110
shadow patches, each read from VC6's instructions, pinned in
`shadow_vc6_sites.json`, most of them also executed: `Reference/vc6_exec`
now runs VC6's own bytes for 148 site and game pairs and gives the shadows' bits at the pins
and at 3000 random inputs each.
- The review's named sites: all patched, except `handleBounce` (the native
  expression gives the same bits) and, of `TerrainLogic::flattenTerrain`, all
  but one sine.
- Found beside them: the bridges' and scaffolds' vectors, railed transports
  and docks, production exits (the place and rally point of a built unit),
  the tensile bridge parts, spectre gunships, missiles, mines, drones, garrison
  points, supply trucks, turret pitch, jets' taxi lines, hulls' first health,
  healing, repair and drain amounts, the computer player's base grid.
- *Numbers below 2^-126* (`VC6Expr.h`, `round24`): the x87 keeps 24 bits of
  them, a float has fewer. A vehicle's tilt that decays passes through them for
  some 80 frames, and the logic CRC sees the matrix's bits, even the sign of a
  zero. Matrix products, `PhysicsBehavior::update`'s rotations and
  `applyYPRDamping` follow the x87 there (sites `... tiny`, `... tiniest`).
- *Result*: played on past their recordings' own mismatches, 14 of the 16
  Windows replays now have the VC6 build's CRC at every check to their ends.
  Zero Hour 5404 of 5513 checks (4403 before), Generals 2227 of 2336 (2157). No
  check that was equal was lost; the first-mismatch frames are as they were.
- *The two others* part at a **Scorpion tank** (00-03-45 at frame 9906,
  15-00-59 at 7406). **Corrected by batch 51b: this explanation was wrong.**
  The tank's braking force there is NaN (`m_brakingFactor` is 0/0 when it
  stands on its goal) and VC6's force clamp, `fcompp; test ah,1`, takes a NaN
  for "greater" and clamps it, where native code let the NaN through
  (`locomotor-force-clamp-nan`); both replays now hold VC6's CRC to the end.
  What follows was batch 49b's reading: `relAngle`, read before it is set,
  holds the address of the tank's `Locomotor` as a float, and an address
  above 0x3D20D97C (some 1 GB into the process) makes the tank slow down, so
  two Windows clients whose memory is laid out differently could part there.
  The angle is set at those frames. VC6 leaves it unset once in the 16
  replays (Zero Hour 15-07-24, between frames 12610 and 12710), where its
  slot holds a heap address, 0x09716ED0; the speed is 0's as long as the bits
  are at most 0x32C90FDB (about 813 MB into the process), and the slot held
  0x06B41D48 to 0x0A49AAD0 throughout. That two Windows clients could part
  there with a heap that high is still so, and still for upstream.
- *Looked at, and VC6 computes what the text says* (no patch): the functions
  `Coord3D::length` and `Vector3::Normalize` that are called and not inlined
  (findAttackPath, moveTowardsPositionOther, applyTopplingForce, Generals'
  finishAbility; getBridgeHeight, moveTowardsPositionThrust, doAttack's
  otherDir); inlined in the text's order: AIFollowWaypointPathState,
  playImpactSound, the partition's collision normals, SmartBomb,
  adjustToppleDirection, Zero Hour's Weapon.cpp 1031 and 1507, MissileAI 246,
  TurretAI 1155, Object 1931 and 1939, the guide's y axis of trains,
  ParticleUplink 558 and 600, TensileFormation 300; a constant z of 0, where
  the order cannot matter (computeNormalRadialOffset, AIGuard,
  guardSupplyCenter, DozerAI, ProjectileStream, checkForOverlapCollision,
  wave guides, DeliverPayload 212, the gunship's orbit); compares of an
  ACos, which the runtime returns at 24 bits; a weapon's recoil; threat and
  value lines. What only the client computes (particles, drawables, sound,
  picked bridges) was left.

**C. Save files holding the text "CHUNK_NativeLogicState".** The search for a
damaged native block took the name anywhere in the file, so a Windows save with
a map folder or a script of that name was refused. Now it counts only where a
block's header is (`NativeSaveState.cpp`, `hasLostBlock`): where the file's
chain of blocks (a name after its length, a size, that many bytes) leads to; or,
in a file whose chain is broken, where the block would end at the file's end by
its size or its checksum. The damaged-file driver saves complete games that hold
the name in eleven ways (a map, a script, a team, a player, and so on) and
loads them back; the damaged native saves are refused as before.

**D. The lobby's order of messages.** Reproduced: 121 messages wait, the
accepted join among them, and more come while it is handled: one line of chat
in 4194 was shown before number 141. With settings instead of chat that is a
match started with old settings. `lanapi-inbox-order` takes each message out of
the buffer before it is handled and moves the rest up, whatever receives
meanwhile. `w3d_lan_inbox` fails three times of three with batch 49's patch.

Found by the same test under AddressSanitizer: a list box that is full (the
lobby's chat after 100 lines) moved its rows up with `memcpy` over itself, and
one of its moves read an entry behind the list. Native builds use `memmove`
and the right length (`listbox-*`, three patches).

**E. The lobby's second socket.** `UDP::AllowBroadcasts` now returns FALSE
with the error code when that socket cannot be opened, `LANAPI::SetLocalIP`
with it, and the lobby shows the game's own "socket error" message as it does
for its first socket and goes back; a line on stderr names address, port and
reason. The other callers: `LANAPI::init`, before an address is chosen (the
lobby's SetLocalIP follows), and Direct Connect, which ignores the result for
the first socket as well and needs no broadcasts. Also found: an address taken away with
the lobby open was never noticed (the kernel says "network unreachable" where
WinSock says the address is not available): `udp-address-gone`,
`udp-status-address`. `w3d_lan_lobbies` has: no socket for broadcasts; the
lobby closed and opened again four times (as many sockets as before); an
address replaced with the lobby open; two clients on one machine with one
address (the second cannot have the port and says so, as on Windows) and with
two (all hear each other). Several interfaces are in `w3d_lan_addresses` since
batch 49.

**F. The save and load driver.** The causes of the failure now and then were its
own, three of them.
- The effects were compared after a logic frame had run, in which a unit may
  fire. Now no logic frame runs between the load and the comparison. "Drawables
  without an object: 1 -> 0" was a `GenericTracer` (a shot's trail, shown by a
  client random number, gone after a few frames): a save made while one is
  there passes. USA01 saved at frames 2881 (4 times), 2981 (3), 3021 and 3041
  (2): all pass; 2881 failed each time before.
- It never called `TheFramePacer->update()`, so a menu's fade took as many
  frames as the last one's time said, 30 to 800. It calls it now, at 60 frames
  a second, and waits by frames, not by the clock.
- The view comes to rest short of its goal: the zoom within 0.001 of the one
  wanted (0.52 units of the eye), the pivot within 0.1 of the ground (0.16).
  Where in there depends on the frames drawn on the way. The reference ended at
  zoom 0.8121 to 0.8124, the loaded game at 0.8114: 0.50 to 0.54 units between
  the eyes, with 0.5 allowed. This failed Generals once in three loaded runs,
  and both games in this batch's first -O2 matrix. 1.4 is allowed now, twice
  what the view leaves.
- Under heavy load (40 busy loops beside the two tests on 32 threads, load
  average 45) the tip passes 3 times of 3 in each game: Zero Hour in 680 to
  699 s, Generals in 554 to 557 s. Without load 3 of 3 each, 404 and 520 s.

**G. Tests that did not hold their fix.** Each reverted alone, in -O2 (GCC) and
in the sanitizers' tree (Clang):

| fix | fails when reverted |
|---|---|
| RUNAHEAD with a rate of 0 | -O2 and ASan (`w3d_lan_hostile`: the client dies). The command of the old test never got there: a frame whose commands are not as many as its FRAMEINFO says is dropped and asked for again, whoever sent them |
| ':' and control characters in a map's path | both (`hostile`) |
| `makeNativeLANMessageUsable` | its values: both; its call: UBSan only |
| trains, topple and collapse patches | both, since batch 49 (`shadow_vc6_sites`), and now against VC6's bytes |
| `locomotor-treads-rel-angle` | both (a new site) |
| `object-trigger-place` | both (a new case: an object 2^32 off is inside the area around 0) |
| `partition-circle-clip` | -O2 (a new time limit; it is speed only) |
| `pathfind-group-far` | UBSan only (a new case; -O2 gives the same result) |
| `scripts-condition-mismatch` | ASan tree, Zero Hour (a leak; the patch is Zero Hour's) |
| `zonemanager-equivalency` | ASan tree, Generals only (its zones overflow; one shared file) |
| `pathfind-modify-bounds` | UBSan, Zero Hour only (one shared file) |
| `path-far-step`, `pathfind-classify-end`, `partition-coi-count`, `polygontrigger-wrap-bounds`, `datachunk-data-left`, `discretecircle-wrap` | UBSan in both games; in -O2 nothing: the overflow wraps there as on Windows |

So batch 50b's "fails for all but these" was true of the sanitizers' tree for
ten of the twelve, not of `object-trigger-place`'s value, `pathfind-group-far`
and `partition-circle-clip`.

**H. The long damaged-file tests under sanitizers.** A locomotor of a refused
`map.ini` and a shroud entry of a refused save are freed
(`locomotor-template-*`, `partition-load-sighting`; each leak has a case). The
module data of a refused `map.ini` stays a suppression: `Module.h`'s macro
makes it in every module's class. The limit of a case is 1200 s in an
instrumented build, 120 s else.

**I. For upstream** (unchanged here)
- *A datagram from an address that is no player can end or stall a match*: a
  command is trusted by the player number inside it
  (`ConnectionManager::processNetCommand` and what it calls; the sender's
  address is not looked at). The check was not added: behind NAT, or with a
  router that changes the source port, it can refuse a player.
- The uninitialised angle (B above; `Locomotor::rotateTowardsPosition`'s
  `relAngle` where `rotateObjAroundLocoPivot` returns early): initialise it.
  (Batch 51b: it did not part the two replays, and with today's heaps it
  gives what 0 gives; see B.)
- The lobby's order of messages (D) and a lost address (E) are Windows' too as
  far as the shared code goes; the second socket is not.

**Results** on the branch's tip:
- `ctest_matrix.sh`: -O2 with `--long` 318 of 318, Clang ASan/UBSan 291 of 291
  (and its two `native_damaged_files_*_long`), the default tree 110 of 110, no
  skips. The first runs failed, all in tests: both `w3d_saveload` at -O2 (F,
  the view's rest) and five LAN tests in the sanitizers' tree, which had not
  run there before. Two of these were the list box (D); the others met the
  original's debug assertions, which their scenarios now name: a port refused
  on purpose, more messages than the buffer holds, a guest not yet in the slot
  list, and two computer players of one side whose scripts name the same
  buildings.
- `native_retail_movie_audio_sync` runs with its own HOME and finds the install
  by `RTS_RETAIL_ZH_DIR` only: without it in the environment it is skipped.
- Windows text: 2035 units in each of b23-mingw and b14-mingw-rel, 0 differ
  against da0d31d68.

**Not shown**: no retail Windows client was in the LAN tests of this batch, and
no real network; a run-ahead of 0 or over the limit is known to be obeyed by
Windows from its code only; the Scorpion's difference stays (batch 51b: it
was a NaN compare, and is gone).


## Batch 51: upstream's main branch merged (2026-12-21)

Branch `t3/merge-upstream-dec` from c81853506: a merge commit (20b090624) of
upstream's 023c9b3ca, 150 commits after the last merge base (afc2a103f), then
commits for what had to follow. The merge commit's message says how each of
the 36 conflicts was resolved. No switch changed: the `RETAIL_COMPATIBLE_*`
switches are on in the native, VC6 and MinGW builds, as before.

**A. The simulation did not move.** The VC6 reference was built again from the
merged tree and played all 16 Windows replays past their mismatches.
- VC6's own CRCs: equal before and after the merge at each of the 7849 checks.
  Upstream's pathfinder changes (#3714, #3715, #3716, #3669), the Overlord's
  passengers (#3668), the command center powers (#3744) and the look merge
  (#3798) are behind switches our builds have on, or do not occur in these
  replays.
- Native against VC6: equal at every check in 14 of 16, before and after. The
  two others part where they did (00-03-45 at frame 10010, 109 of 208 checks;
  15-00-59 at 7510, 109 of 183): batch 49b's "Scorpion's uninitialised
  angle", in fact a NaN compare (batch 51b). No pin of a recorded check changed. The pins of frame 0 are
  gone: since #3615 no build computes a network game's CRC there (it read 0).
- The shadows that follow VC6's code: the new objects were compared with the
  old ones by their x87 instructions. The logic's functions differ by
  `std::min` / `std::max` in place of the macros and by two changes upstream
  made on purpose (`Bridge::isPointOnBridgeRetailInit`, #3669, and Generals'
  floor in `getHeightMapHeight`, #3644); no order of operations changed at a
  shadowed site. `vc6_exec` runs all 148 site and game pairs in the new code:
  the pins and 300 random inputs each give the shadows' bits. 36 of the 38
  changed function hashes are member offsets only (Generals' Object grew).

**B. Shadow patches.** About 120 patched originals changed upstream; each
patch was compared with its original's change, not only re-applied.
- Dropped, upstream has the same: targa-palette, targa-palette-alloc,
  targa-image-size, targa-run, targa-raw (#3572); wwmath-valid-float,
  wwmath-valid-double (#3639); in Zero Hour scripts-condition-parms,
  scripts-condition-ver2, scripts-kindof-index, scripts-action-parms (#3578).
- Kept: the four script patches in Generals, which has no such checks
  upstream; NativeSaveState's restore of the AI's attack priorities, which
  overlaps #3780 but is part of the save block's layout.
- New: scripts-*-parms-none (what #3578 refuses is deleted);
  wwmath-double-bits (upstream's `unsigned __int64`, which Clang refuses
  natively, where `__int64` is `int64_t`);
  polygontrigger-v4-begin and -points (below);
  gamestate-portable-separators (below).
- Zero Hour now refuses a map whose condition or action has a parameter count
  its template does not know; the port read such maps before (batch 50b).
  This is upstream's rule, so every build does the same.

**C. Zero Hour's maps in Generals.** Upstream's #3634 makes Generals read
version 4 polygon triggers as the retail game does: as if they were version 3,
misreading the names that follow. That runs past the end of the data, where
VC6 and native would read different things. VC6 reads nothing into a
coordinate there and goes on with what was on its stack, an address; the
shadow gives the same bits, once, and stops. Checked by playing a replay on a
map converted to version 4: native has VC6's CRC at all 211 checks made.
A save has each trigger's points again, with their own number, and
`PolygonTrigger::xfer` wrote them into the map's room (polygontrigger-load-*):
a damaged save wrote past it, and a Windows save of such a game would have.

**D. Map names.** The map cache's names have the platform's separator since
#3109. Native saves and LAN messages took them over, so that a name was
`maps/foo/foo.map` on the wire and in the save, where Windows writes and
expects `maps\foo\foo.map`; and a native host found no map to send. The
portable name has backslashes again on every platform. Found by the LAN lobby
and the windowed save tests.

**E. Upstream's audio changes in the native devices.** The Miles manager and
the Win32 window are Windows only; their changes were made in the OpenAL
manager and SDL3Window too: the range fade of playing 3D sounds (#3511), the
speech lock of a stopped stream (#3600), `PlayAudioInBackground` (#3692).

**F. New upstream code natively.**
- `unichar` stays `wchar_t` (#3732 makes it char16_t off Windows). The native
  engine's wide literals and C library calls need it, and what it writes is
  UTF-16 already. So ICU4C (#3187) is not used: `Dependencies/ICU/ICU/
  utf8_native.cpp` has the converter. Tracy is off by default and not used.
  GameSpy is pinned to a newer revision by upstream (#3745): a fresh configure
  fetches that one; nothing else is new to fetch.
- `-dataDir` (#3534): works in both games, `native_retail_*_data_dir`.
- `-saveatframe` / `-saveto` (#3135), debug builds only, run by hand in a debug
  tree: a save at frames 200 and 600 in each game, loaded by a new process,
  has the uninterrupted game's CRC at every frame to 900. A refused argument
  prints its message and then aborts instead of exiting with 1: the engine's
  locks are gone when `exit` runs the last destructors. `-jobs 0` did so
  before; unchanged.
- `-ignoreReplaySyncErrors` (#3152): plays on, natively too.
- Shore waves after a load (#3493): the loaded game finds the original map's
  .wak file.

**G. Saves.** Block version stays 11: upstream adds no saved state with these
switches. Saves of c81853506 load in the merged build and the other way round,
in both games (a skirmish, two games between computer players, the USA and
China campaigns), with the reference's CRCs.

**H. Windows text: the new base.** The port was compared with upstream before
(c81853506 against afc2a103f) and after (the merge against 023c9b3ca) with
`tools/windows_epp_upstream.py`, all units of a debug and a release MinGW
tree: 1527 units have the same differences as before (271 of them none). Those whose
set changed, the same in both trees:
- 320: the order of declarations in the C library's headers
  (`stringex.h` includes `<bit>` upstream, `<wchar.h>` in the port). 7 more
  of the debug library, Usp10Loader and Download: the same, fewer than before.
- 104: one line, the port's two-byte character count in NetPacketStructs.h,
  now beside upstream's `std::min`.
- W3DWaterTracks (2): includes GameState.h now, whose port version has the
  calendar type. WorldHeightMap (2), ModuleFactory, INI (2): upstream's
  changes to lines that the port keeps in another file, where they were made
  too. PreorderCreate (2): upstream removed the code.
- 27 units are gone with the files upstream removed, 6 are new, and 12 that
  did not preprocess before (the browser's headers) do now.
- **The base for later checks is the merge, 20b090624**; da0d31d68 no longer
  applies. Every commit after it is native only. The MinGW trees of the main
  checkout (b23-mingw, b14-mingw-rel) need to be configured again first: the
  list of units changed (2016 with the two resource files).

**Results** on the branch's tip:
- `ctest_matrix.sh`: the default tree 111 of 111, Clang ASan/UBSan 293 of 293
  (on aa900e546), -O2 with `--long` 319 of 320 on 95b42a673; the one that
  failed, the replay pins' self-test (its fixture still had frame 0), passes
  in all three trees after aa900e546, which changes nothing else. No skips.
  Before: three failures at -O2 (the frame 0 pins of both games' replays,
  and the Generals long damage test: C), a Clang build error (B, wwmath),
  the windowed save and LAN lobby tests (D).
- The long damage tests under ASan (both games): pass, with no sanitizer report.
- Windows text: as in H, the same on the final tip (Tests/Native/tools/
  windows_epp_upstream.py, debug and release); every commit after the merge is
  native only.
- VC6 (docker, Wine): both games and their tools built from the merge commit
  with 0 errors, and again from the final tip (only resources relinked).

**For upstream** (unchanged here)
- `PolygonTrigger::xfer` trusts the save's number of points (C above).
- `WaterTracksRenderSystem::loadTracks` reads past the end of a .wak file that
  names more tracks than it has: at the end it finds the last track again and
  again and never leaves the `tryagain` loop. A map from elsewhere can bring
  one.
- Upstream has an AI policy now (`AI_POLICY.md`): LLM-generated code must be
  disclosed and understood by the person who submits it, and agents may not
  open pull requests or write in them.

**Not shown**: no Windows run of the merged build besides VC6's replays under
Wine; upstream's renderer changes were seen through the native client's frames
only; the retail Windows game was not given a map name or save of this build.


## Batch 51b: review fixes for batches 49b and 51 (2026-12-21)

Branch `t3/fix-51-reviews` from 899a794ee. Fable's review found the items
below; Astra's found nothing. Everything is native only (new files, native
shadow patches, `#ifndef _WIN32` code, tests), apart from the Pathfinder
files' lines (G): the Windows text differs from the base 20b090624 in one
`__LINE__` of Path.cpp, which is now upstream's.

**A. Every Windows replay equals VC6 now.** The two replays batch 49b could
not match (Zero Hour 00-03-45, Generals 15-00-59) did not part at a Scorpion's
unset turn angle. They parted at a compare that meets a NaN. VC6 tests one
flag of the x87 status word (`fnstsw ax; test ah,1`, C0; or 0x40, C3; or
0x41), and an unordered compare sets C0, C2 and C3, so VC6 reads a NaN as
"less" and "equal" at once: an `a > b` it compiles as `b < a` is true for a
NaN. Native code says false.
- The force clamp of six locomotors, `if (Fabs(accelForce) >
  Fabs(maxForceNeeded))` (treads, wheels, legs, climb, other, hover;
  `locomotor-force-clamp-nan`): `m_brakingFactor` is 0/0 when a braking unit
  stands on its goal, and VC6 clamped the NaN force where native code passed
  it on. Like it, the lift's brake distance (`locomotor-lift-brake-nan`).
- `PartitionManager`'s `testRotatedPointsAgainstRect` (`partition-rect-points-
  nan`): a sphere just above or below a box is cut to a circle of radius
  sqrt(r*r - d*d), NaN when that rounds below 0 (both builds, at precision
  24); VC6 counts the box's corners inside it.
- Each read from VC6's object code, pinned with NaN inputs in
  `shadow_vc6_sites.json`, and run in VC6's own bytes by `vc6_exec` (the
  HASHES of both games).
- **Result:** all 16 replays have the VC6 build's CRC at each of their 7849
  checks, to their ends; the 218 `native` pins are `vc6` pins.
- **The other NaNs, and why they are safe.** Two traces of the 16 replays
  (a preload that traps every relational compare on a NaN, then a copy of the
  engine with `ucomis*` made `comis*`, so that == and != trap too) found these
  NaN producers: the locomotor's 0/0 above; the sphere's sqrt above;
  `AIGroup::getCenter` and `getMinMaxAndCenter` of a group with no member
  counted (their callers skip the same members; `groupCreateFormation` would
  store NaN offsets for held members, not reached); `SpawnBehavior`'s health
  box offset and `DynamicShroud`'s decal opacity (drawing only);
  `SlowDeathBehavior`'s `Div_Safe` 0/0, which `simulationRealToInt` makes 0 as
  VC6 does; `Fast_Slerp`'s 0 x infinity in animation (VC6 runs the same C
  code; its matrices' `isTinyProduct` is NaN-safe). The compares these reach
  were read in VC6's code and give the same answer: `xy_collideTest_Circle_
  Circle` (C0, jne: false), `AIFollowWaypointPathState::update` (not close),
  the locomotor's braking factor above 5 (keeps it). No == or != met a NaN.
- `tools/vc6_x87_audit.py --kinds nan` lists every C0-only, C3-only and C0|C3
  compare of a VC6 object, for the next such hunt.
- `locomotor-treads-rel-angle` stays, with its account corrected: the angle
  is left unset in one replay only (ZH 15-07-24, frames 12610-12710), and VC6
  then reads its caller's stack slot, which holds a heap address (0x06B41D48
  to 0x0A49AAD0 in these replays). As a float that is below 0x32C90FDB, where
  it gives the speed 0 gives. Shown in a VC6 build that logs the slot and by
  a native mutant with 1.0 there (it parts at check 12710). Batch 49b's text,
  both pin files' headers and `NativeShadow.cmake` are corrected.

**B. Saves whose native block's name is damaged.** `hasLostBlock` knew the
block by a name at most 3 bytes off; with 4 or more the save loaded as a
Windows one and lost the native state silently. Now a block on the chain
whose name no Windows build writes and whose contents end in their checksum
is the native block, and so is, where the chain is broken, a header of the
native name's length whose size and checksum reach the end of the file.
`native_damaged_files_*` refuse the name with 3, 4 and 8 bytes changed (4
also after a wrong size), zeroed and in lower case, and the size one more;
an unmodified save and a Windows save still load. Block version stays 11.

**C. A freed Weapon's address (upstream's; the engine is unchanged).**
`AIAttackState::update` (ZH AIStates.cpp 5721, Generals 5508) compares the
Weapon it locked on entering with the current one, and `WeaponSet::
updateWeaponSet` (WeaponSet.cpp 337-344) deletes each slot's Weapon and makes
it again at once. The game's pools, and VC6's heap, give the new one the old
address, so the state goes on; ASan's quarantine gives another, and the
attack fails. With `ASAN_OPTIONS=quarantine_size_mb=0:thread_local_quarantine_
size_kb=0` the ASan engine has VC6's CRC at every check of 14 replays to
their ends, and of ZH 12-11-35 through check 974 of 991 (a run stopped there
by a time limit; it needs about 3.5 hours under load).
- The ASan trees now have one test per replay
  (`native_retail_<game>_windows_replay_asan_<tag>`, long), judged by the CRC
  lines and sanitizer reports, not by the debug build's assertions
  (`retail_windows_replays.sh`: `RTS_WINDOWS_REPLAY_ONLY`, `RTS_WINDOWS_
  REPLAY_CHECKS_ONLY`).
- Left out: ZH 15-07-24. `Pathfinder::moveAllies` reads a path node that a
  nested move order freed (`RETAIL_COMPATIBLE_PATHFINDING`; upstream fixes it
  only without retail compatibility). With the quarantine off the block is
  handed out again at once, and ASan reports a heap-buffer-overflow at check
  502 of 855.

**D. Generals' `Object::onDestroy` reads a freed tunnel (upstream's).** The
shadow of Object.cpp 725 reads `m_containedBy->getContain()` and its ID after
`processDestroyList` freed the tunnel (replay 20_51_02 near frame 24630;
upstream's comment calls the check "a limited workaround", which "cannot
detect reuse of the freed memory"). VC6 reads the freed pool block, and so
does native code: the pools keep the memory, and the block holds the old
tunnel until it is handed out again, and then the object that took it, in
both builds. No guard was added: one would have to choose one of those two
outcomes, and would differ from VC6 in the other. ASan with its quarantine
reports it; without, the block is the new object's and 20_51_02 holds.

**E. Targa files too large for 32 bits.** `TGAHeader::ImageBufferSize`
refuses pixels x bytes over `LONG_MAX`, 2^31 - 1 on Windows; natively long has
64 bits and a 32767 x 32767 image at 32 bits got through to malloc and to
`File_Read`'s int. The shadow `wwlib-targa-size` keeps Windows' limit;
`native_wwlib_64bit` checks four sizes at the edge, plain and run-length
encoded.

**F. Tests that were missing.**
- `native_retail_generals_v4_maps`: Zero Hour's Twilight Flame in a retail
  compatible Generals (upstream's #3634), written at test time from the Zero
  Hour install (`retail_v4_maps.py`): as shipped, and two variants with the
  area chunk last, a water area that the point read past the end of the file
  makes, and an area whose head the end of the file cuts. Each played from a
  recording made natively (`Data/generals_v4_*.rep`, 1000 frames, two
  computer players) whose ten CRC messages VC6 computes too (under Wine).
  `misreadEnd = 0` (it floods both bases from frame 100) and the catch
  removed (the map does not load) fail it. The two end-of-file stops cannot
  change a game VC6 plays: VC6 adds the point read past the end as many times
  as the misread count says (a build that logs the area showed 65536 equal
  points), and one copy makes the same area; a count it cannot hold (2^28)
  ends VC6 while it loads. Without the stop at an area's head the next read
  throws, and the catch stops there. As Zero Hour ships them, Twilight Flame
  and Whiteout change no CRC for any of the three (30 checks each).
  **Corrected in batch 51c:** the two stops did change the game's state.
  VC6 does not stop at the end of the file. It makes every area its count
  says (17 on the shipped map, where this batch made one), so the trigger
  list and every save on such a map differed from VC6's. The CRC checks
  above do not cover the trigger list. See "Batch 51c", A.
- **The stand-in address.** The point read past the end is a stack object's
  address, so it depends on where the system puts the main thread's stack.
  The shadow keeps 0x0012F900, the classic Windows layout (stack top
  0x00130000); the VC6 build under this machine's Wine reads 0x0026F8C0 there
  (the build that logs the area). Same object, same depth. On the shipped maps
  tried, every such address gives what 0 gives; a map can be made where two
  of them differ (the area test's products wrap: the first water design here
  flooded part of the map at 0x0012F900 and nothing at 0x0026F8C0), and
  there two Windows machines would part as well.
- `native_retail_{zh,generals}_saveatframe` (debug trees): the game saves
  itself with `-saveatframe 600 -saveto` (#3135), a new process loads the save
  and has the uninterrupted game's CRC at frame 600 and at every frame to
  900. The driver's save after a load keeps the loaded save's description, so
  that a save the game made round-trips. `--skirmish` takes a map in the user
  data folder by its portable name (`UserData\Maps\...`).

**G. Small items.**
- Path.cpp, PathfindLayer.cpp, PathfindCell.cpp: every line where upstream
  has it (`__LINE__` in Windows asserts). PathfindCell.cpp includes PreRTS.h
  on the blank line upstream has there: builds without precompiled headers
  need it.
- `NativeSocket`: a datagram longer than the buffer is an error (EMSGSIZE),
  as WinSock's WSAEMSGSIZE, for both of `UDP::Read`'s reads (`udp-read-
  truncated`). `receiveFirst`'s order is one function, `broadcastFirst`: a
  datagram before none, a known arrival before an unknown one (0), the
  earlier, the socket's own on a tie. The stamps are CLOCK_REALTIME's (Linux
  has no monotonic socket stamp outside hardware time stamping), so a clock
  step between two waiting datagrams can order them wrong; the header says so.
- `VC6Expr.h` `round24`: products from 2^128 keep 24 bits as the x87 does,
  not infinity (no site sees them from the game's data). Checked against the
  x87 over a million random float pairs.
- The native UTF-8 converter (`utf8_native.cpp`) combines a surrogate pair
  held as two wchar_t into one character, as Windows' converter does; lone
  and reversed surrogates stay U+FFFD (`native_wide_text`).

**For upstream** (unchanged here)
- `AIAttackState::update`'s locked-weapon compare depends on a freed Weapon's
  address being handed out again (C).
- `Object::onDestroy` in Generals reads a freed tunnel (D).
- `Pathfinder::moveAllies` with `RETAIL_COMPATIBLE_PATHFINDING` reads a freed
  path node (C).
- A Zero Hour map in a retail compatible Generals depends on a stack address
  (F); the shipped maps tried do not show it.

**Results** on the branch's tip:
- `ctest_matrix.sh`, 0 skips everywhere: -O2 with `--long` 321 of 321
  (89 min), Clang ASan/UBSan 296 of 296 (71 min), the default tree 111 of 111. The
  trees had every option on, as batch 51's (`-DRTS_BUILD_GENERALS=ON
  -DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
  -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON -DRTS_BUILD_RENDER_BACKEND=ON
  -DRTS_BUILD_RENDER_BACKEND_GL=ON -DRTS_BUILD_FFMPEG_VIDEO=ON`); the
  default tree only the foundation tests. A first ASan run failed
  `native_shadow_sources`: the record lacked TARGA.cpp and the two
  Pathfinder files' new hashes (4369db6a3).
- The ASan replay tests (C), run alone: 14 of 14 pass (43 min at -j4). With
  ASan's quarantine on, 366648 fails at check 9611 (39 of 134 checks
  differ), so the tests see the difference.
- VC6 built again at the tip (both games, docker, Wine): its CRCs are those
  of the earlier VC6 build at all 7849 checks; the native -O2 engines have
  them at all 7849, and so do arm64 engines (cross container, qemu-user;
  equal to x86-64 too).
- The three v4-map recordings: VC6 and native agree at 10 of 10 checks each.
  Mutants of the misread's handling: `misreadEnd = 0` and the catch removed
  fail the test; the two end-of-file stops survive, for the reasons in F.
- `native_retail_{zh,generals}_saveatframe` pass in the ASan (debug) tree.
- Windows text (base 20b090624, `windows_epp_upstream.py pair`): release
  2014 units, all the same; debug 2014 units, 1952 the same, 61 differ only
  in the absolute path of a dependency outside the base snapshot (gamespy,
  stb: the build's own path, not text the port changed), and Path.cpp's one
  `__LINE__`, now upstream's (G).

**Not shown**
- ZH 12-11-35 under ASan past check 974, and its ctest (`..._asan_12-11-35`,
  timeout 4 h) was never run.
- The stand-in address on a real Windows machine (measured in batch 54, F): only Wine's VC6 was run
  (F). The two end-of-file stops of #3634 are shown equivalent by argument
  and by VC6's logged area, not by a failing test.
- arm64: the 16 replays only, not a ctest matrix; no GCC ASan or TSan tree
  this batch.

## Batch 51c: review fixes for batch 51b (2026-12-22)

Branch `t3/fix-51b-reviews` from `port/64bit-review-fixes` at 1013b7ae2.
Fable's and Astra's reviews of batch 51b found the items below. Everything
is native only (new files, native shadow patches, `#ifndef _WIN32` code,
tests); the block version stays 11.

**A. Zero Hour maps in a retail compatible Generals (#3634): VC6's trigger
list.** Batch 51b's section F was wrong: the two end-of-file stops did change
the game's state. VC6 does not stop at the end of the file. Every read there
returns a stale stack value (`readInt` the stand-in address, `readByte` and
the name length 0), and VC6 goes on to make every area its count says, each
with the stand-in's points. The shipped Twilight Flame has 17 areas in VC6
(CombatZone with 524288 points, then 16 nameless areas of 1243392 points
each at 0x0012F900), where 51b made one. Saves made on such a map therefore
differed from VC6's, and so did any script that names an area by ID.
- The shadows (`polygontrigger-v4-begin`, the new `polygontrigger-v4-head`,
  `-v4-points`, `-points`, `-link`) keep VC6's list: one area per count
  left, its ID, river start and point count the stand-in, its flags and name
  length 0, its points the stand-in. A name that the end of the file cuts
  ends the list, because VC6 raises there and its catch stops. The head stop of batch 51
  is gone (the catch covers it).
- Points past the end are reserved once at their count. More than 400 MiB
  of them refuses the map (code 6). That is about 28 areas at 0x0012F900;
  the shipped map needs 245 MB. Between 400 MiB and what a 32-bit process
  can allocate, VC6 may load a map that the native build refuses.
  `native_damaged_files_*`'s "trigger areas in layers" map (an area of
  117,440,512 points, 1.4 GB) is now refused, where 51b played it.
- **Checked:**
  - `native_retail_generals_v4_maps` prints the list
    (`RTS_PRINT_TRIGGER_AREAS`) and compares it with
    `Data/generals_v4_areas.txt`. That covers the count, each area's head,
    point count, first three points, last point and the point the run starts
    from: 17, 2 and 2 areas for the shipped, water and head maps.
  - Three mutants fail the test: the head stop put back, the old one-point
    stop, and `readByte` giving 1.
  - A scratch engine with Wine's stand-in (0x0026F8C0) prints, for all three
    maps, the very lines the VC6 build logs under Wine (the logging overlay
    of 51b).
  - The ten CRC checks of each recording are VC6's as before.
  - In a build with assertions, nothing is read past the end of the file
    now, so the head map no longer raises the two reader assertions the
    test pinned in 51b. A Windows debug build would assert at each of its
    million past-end reads. The test expects none for the water and head
    maps, and one ("Read past end of chunk") for the shipped map, whose
    areas read into the next chunk.
- **Saves.** A save on the shipped map is 251,577,402 bytes, with about 1 GB
  RSS. It loads in-game, from the menu and in a fresh process: the CRC is
  equal at the load, and 200 of 200 frames after it are equal. `save_load`
  compares a save over 64 MB without its value map, because the map alone
  took 4 GB.
  - VC6's save is the same apart from the stand-in's value: 0x0012F900 here,
    0x0026F8C0 under this machine's Wine.
  - Areas found by ID: every stand-in area has the ID 0x0012F900, so
    `getPolygonTriggerByID` finds the first, as in VC6.
  - Not shown: a native save of such a map loaded by VC6.

**B. ASan replay tests with the quarantine on.** Ten of the 14 ASan replay
tests now run with ASan's quarantine (the default).
- Only ZH 00-03-45, 00-41-30 and 366648 (the freed Weapon's address, 51b C)
  and Generals 20_51_02 keep `QUARANTINE_OFF`.
- 20_51_02 also runs with the quarantine on
  (`..._asan_20_51_02_quarantine`). There the use-after-free in
  `Object::onDestroy` (51b D) must be the only report:
  `RTS_WINDOWS_REPLAY_EXPECT_REPORT="heap-use-after-free Object::onDestroy"`.
  Another kind, another function, a second report, a UBSan line or no report
  fails, and so does any check before the report that does not hold its pin.
- ZH 12-11-35 runs with the quarantine on. It holds all 991 of its pins
  with no report (1 h 56 min under load; the test's limit is 4 h).

**C. Native saves known by their place, not their checksum.**
`hasLostBlock` treats the last block of the chain as the native block when
its name has the native name's length and is no Windows block's, whatever
its contents. A native build writes that block last. Where the chain is
broken, a header of that length whose size or checksum reaches the end of
the file counts.
- So a save whose native block has a damaged name and damaged contents is
  refused. It no longer loads as a Windows save without its native state.
- `native_damaged_files_*` cover the 27 damages the review crafted (each of
  them loaded before), three after a wrong size, and the controls that still
  load:
  - Windows saves with unknown blocks in the middle, last, and of 22
    characters but not last;
  - an unknown block after the native one;
  - a version-12 block;
  - saves of block versions 5 to 11 of both games (17 files made by older
    commits).
- The format is unchanged.

**D. `NativeSocket::receiveFirst`.** It now returns the broadcast socket's
pending error (ECONNREFUSED from an ICMP port unreachable) at once and leaves
the socket's own datagram queued for the next call. Before, the peek consumed
the error and dropped it. `native_udp_loopback` checks both orders.

**E. `shadow_vc6_sites.py --random` and `partition-rect-points-nan`.** The
random states are now the ones vc6_exec can express: both rotated
coordinates NaN or neither, as the loop's start point makes them. 4000 of
4000 per game agree.

**F. NaN compares.**
- **The locomotors' braking.** The treads' and wheels' braking compares
  (`locomotor-brake-start-nan`, `-brake-stop-nan`, `-brake-half-nan`,
  `-wheels-slowdown-floor-nan`) and every locomotor's `speedDelta != 0`
  (`locomotor-speed-delta-nan`, C3) are written so that a NaN takes VC6's
  branch.
  - `slowDownDist` is 0/0 only for a tracked or wheeled unit with Braking 0
    that stands still. None ships: every retail Braking-0 locomotor is THRUST
    or HOVER, whose `calcSlowDownDist` gives infinity, not NaN.
  - Each site is pinned in VC6's bytes with NaN inputs (vc6_exec, 186 pins),
    and 8000 random inputs per site agree, 56% of them NaN.
- **The audit tool.** `vc6_x87_audit.py` missed compares whose status word
  is tested through a register (`mov ecx,1; fnstsw ax; test cl,ah`), or
  after integer instructions or jumps on other flags. It now finds 153 more
  per game: ZH 1371 (911 C0, 460 C3), Generals 1265. Four of the braking
  sites above were among the missed ones.
- **Which compares meet a NaN in play.** The NaN trap of 51b had logged
  nothing for the engine itself: the engine runs in a bwrap box where the
  log's directory is read-only. The trap now writes through an inherited
  descriptor. Run on:
  - the 16 Windows replays;
  - every other retail test of the -O2 tree (skirmishes, campaigns, saves,
    damaged files, LAN, v4 maps, far orders). That is 161 tests: the 70
    headless ones pass under the trap. The 91 W3D, client and render tests
    fail under it inside Mesa and add no logic site.

  The replays meet NaN at exactly the sites 51b named, all patched or
  answered the same by VC6:
  - the treads' braking factor 0/0;
  - the sphere's sqrt in `testRotatedPointsAgainstRect`;
  - `xy_collideTest_Circle_Circle`;
  - `AIGroup::getCenter` / `getMinMaxAndCenter`;
  - `AIFollowWaypointPathState::update`;
  - `SlowDeathBehavior`'s `Div_Safe`;
  - `SpawnBehavior`'s health box;
  - `DynamicShroudClearingRangeUpdate`'s decals;
  - `Fast_Slerp`;
  - `Matrix3D`'s NaN-safe `isTinyProduct`.

  None of the braking compares patched here is reached: the replays' braking
  distance is 0, not NaN. Beyond the replays, only two kinds of test add
  sites (each test group was re-run alone under the trap to tell them
  apart):
  - The damaged files (`native_retail_*_damaged_files*`):
    - NaN positions: batch 50b's off-map shadow, then the partition's and
      the height map's float-to-int conversions;
    - a NaN script timer (`ScriptEngine::setTimer`'s `REAL_TO_INT_CEIL`);
    - a NaN script volume (`ScriptActions::doAudioSetVolume`: VC6's C0
      compare clamps it to 0, native code passes it to the audio manager;
      sound only);
    - the script fades and a drawable's ambient sound (client);
    - Generals' `ActiveBody::setCorrectDamageState` 0/0 (same answer,
      below).
  - Zero Hour's far orders (positions near 1e19): the inf/inf shrink factor
    of `distCalcProc_BoundaryAndBoundary_3D`. VC6 computes the same, and
    no compare meets it.
- **The rest, ranked by how a NaN could reach it** (ZH; Generals is the same
  less two functions plus `MinefieldBehavior::detonateOnce`):
  1. Met in play: the list above. All are patched, or VC6 gives the same
     answer.
  2. A NaN producer inside the compared expression (a division, an acos, a
     sqrt of a difference): 68 sites in 48 functions of game logic (ZH).
     The list: `vc6_x87_audit.py --kinds nan` on the VC6 objects, the
     expressions with ` / `, `ACos` or `sqrt(… - …)`. Read so far:
     - **Patched:** the treads' and wheels' braking (51c), and
       `calcLiftToUseAtPt` (the lift brake, 51b).
     - **Guarded, or no NaN from finite inputs:**
       - `PartitionManager::getRelativeAngle2D` (`dist == 0` returns);
       - the four `hLine*` threat and value painters (the radius is at least
         2 cells);
       - `SpawnBehavior::maySpawnSelfTaskAI` (a spawn count of 0 returns);
       - `MissileAIUpdate::projectileFireAtObjectOrPosition` (`xyDist` at
         least 1);
       - `NeutronMissileSlowDeathBehavior::doBlast` (+0.01);
       - `PhysicsBehavior::update` (`TINY_DELTA` is tested first);
       - `StealthUpdate::update` (a counter of 0 skips the block);
       - the legs', climb's, thrust's and other locomotors' slow-down
         distance (`calcSlowDownDist`: 0 or more, infinity at Braking 0);
       - `tryToRotateVector3D` (acos of a clamped value).
     - **Not logic:** `LaserRadiusUpdate::updateRadius` (a client update
       module).
     - **Same answer in VC6:** `ActiveBody::attemptDamage` (the fear sound:
       with max health 0 the previous ratio is infinite or NaN, and
       `m_currentHealth > 0` decides).
     - **VC6 differs if reached:** `AssaultTransportAIUpdate::isMemberWounded`
       (`health / maxHealth < ratio`, C0: a member with max health 0 counts
       as wounded in VC6). It needs a passenger without max health, and none
       ships; not patched.
     - **Unread:**
       - `Bridge::Bridge`, `AIPlayer::buildBySupplies`,
         `AIPlayer::guardSupplyCenter`,
         `AIUpdateInterface::calculateMaxBlockedSpeed`, `alignToTerrain`,
         `makeAlignToNormalMatrix`;
       - `AssaultTransportAIUpdate::update`,
         `BridgeBehavior::createScaffolding`,
         `BridgeScaffoldBehavior::update`,
         `DozerActionPickActionPosState::update`,
         `DynamicShroudClearingRangeUpdate::update`,
         `GarrisonContain::trackTargets`;
       - `GenerateMinefieldBehavior::placeMinesAroundCircle`,
         `JetTakeoffOrLandingState::update`, `LineInRegion`,
         `NeutronMissileUpdate::doAttack`, `Object::attemptDamage`,
         `Path::computeFlightDistToGoal`;
       - `ProductionUpdate::update`, `RailedTransportDockUpdate::action`,
         `SpecialAbilityUpdate::finishAbility`, the three
         `StructureToppleUpdate` functions,
         `TerrainLogic::createCraterInTerrain`, `WaveGuideUpdate`.
  3. A compare of a function's result (`call:`): 182 sites. A NaN only if
     the callee returns one.
  4. Plain loads, products and sums: 764 sites. A NaN only if one is
     stored. The trap would show where it is made.
  5. Client, audio, GUI and network: 211 sites. They never reach the
     simulation's CRC.
- **ActiveBody.cpp 100-115** (Generals; `calcDamageState`): an object whose
  max health is 0 has a 0/0 ratio. VC6's `setCorrectDamageState` compiles
  its three compares to `test ah,0x41` (C0|C3), which a NaN fails as C++
  does, so both builds give `BODY_RUBBLE` (read in the VC6 object). The
  review saw it in China campaign maps; the trap saw it in the damaged
  files. Same answer; nothing to patch.

**G. Menu-made saves of block versions 6 and 7 refused (code 6).** These
were W3D client saves on maps with trees. The headless terrain visual skipped
112 bytes per tree where `W3DTreeBuffer` writes 113, because
`Xfer::xferMatrix3D` writes a version byte first. So the prop buffer's
version was read from the wrong byte. This was ours (batch 48's headless
device). `skipTreesAndProps` now reads the matrix as the W3D client writes
it. `w3d_saveload.sh` loads the W3D run's three saves in the headless engine
of the same build, the skirmish's with the W3D run's CRCs.

**For upstream** (unchanged here)
- A Zero Hour map in a retail compatible Generals makes every area its count
  says from a stack address, and so it depends on where that stack is (A).

**Results** on the branch's tip:
- **Final tip** `ctest_matrix.sh -j 4`, 0 skips in every tree. The trees
  had batch 51's options (GL and FFmpeg on); the default tree had only the
  foundation tests.
  - -O2 with `--long`: 321 of 321 (83 min).
  - Clang ASan/UBSan: 295 of 296. `native_retail_generals_w3d_lan_games`
    failed once: the beacon's text never reached alpha's own beacon, the
    client that typed it. No socket error was logged. It ran beside the ASan
    replays; run alone twice, it passed both times (248 s, 260 s).
  - Default: 111 of 111.
- **The first round, one commit earlier,** found what 8fb3d8e42 and
  52b9c7c79 fix:
  - `native_retail_generals_v4_maps` in the ASan tree: the head map's
    reader assertions (A);
  - `native_w3d_env_pinned` in both trees: the new
    `RTS_PRINT_TRIGGER_AREAS`.

  Also `native_retail_zh_w3d_lan_match` (ASan): upstream's
  `BuildAssistant::isRemovableForConstruction` debug check, "should not
  have gotten here", in a real-time LAN game. It passed alone.
- **The ASan replay tests (B):** 16 of 16 at -j4. ZH 12-11-35 took 8013 s
  with the quarantine on; the 20_51_02 quarantine test passed.
- **VC6:** built again from the tip (docker, `-DRTS_DEBUG_CRC_WORD_DUMP=ON`)
  and run under Wine. All 16 replays have the pinned CRC at 7849 of 7849
  checks, and the -O2 engines hold the same pins.
- **Windows text** (base 20b090624, `windows_epp_upstream.py pair`, fresh
  MinGW trees):
  - release: 2014 units, all the same;
  - debug: 1952 the same, 60 that differ only in a dependency's absolute
    path, and Path.cpp in both games (51b's `__LINE__`, now upstream's).
- **The NaN trap runs and the v4 checks:** see A and F.

**Not shown**
- A native save of a v4 map loaded by VC6, and the stand-in address on a
  real Windows machine (A).
- The ranked NaN compares of tiers 2-4 in data that reaches them (F); 25
  functions of tier 2 are unread.
- The trap's view of W3D-driven games (the W3D matches, LAN games, client
  tests): they fail under the trap inside Mesa, so only headless games were
  traced.
- arm64: nothing was run this batch.

## Batch 51d: review fixes for batch 51c (2026-12-22)

Branch `t3/fix-51c-reviews` from `port/64bit-review-fixes` at a02d07462.
Fable's and Astra's reviews of batch 51c found the items below. Everything
is native only (new files, native shadow patches, `#ifndef _WIN32` code,
tests). The native block's version is now 12.

**A. Native saves: a marker block, linear detection (block version 12).**
- **What changed.** A native save now has a second block, `CHUNK_NativeSave`
  (a version byte and 16 fixed bytes), right after `CHUNK_GameState`.
  - A Windows build skips it as an unknown block. Its save menu reads the
    blocks only up to the game state's, so it lists the save too.
  - A file with the marker is a native save. Its native block must be whole
    where the chain of blocks leads, or the save is refused as damaged.
    This catches 51c's silent case: a damaged native block followed by a
    valid extension block.
  - The marker is found either where the chain leads or by its 16 bytes
    anywhere in the file, so a damaged marker name is still caught. The
    native block need not be the last block, and its name need not be
    nearly intact.
- **Saves without the marker** (Windows saves, and native saves of block
  versions 2 to 11) are judged as in 51c, minus its guesses by a name's
  length, in one linear pass (`hasLostBlock`): no CRC of the rest of the
  file at each candidate byte.
  - Fable's 251 MB save with one damaged size byte was refused after
    303.6 s (580 MiB) at a02d07462. Now it is refused in 2.12 s.
  - A Windows save whose last block has an unknown 22-character name loads
    again; 51c refused it.
  - Kept loss (as before 51c): an old, markerless native save whose block
    name is damaged in 4 or more bytes, and its contents too, loads as a
    Windows save.
- **Old saves.** Saves of block versions 2 to 11 of both games (20 files;
  9 and 10 made from 11) load at the tip with the same CRC for each of 100
  frames as with the a02d07462 engines.
  - The other way: a02d07462's engines load the tip's version-12 saves of
    both games as Windows saves ("the block's version 12 is newer than this
    build's 11"; saveload PASS). Without the native state the game is then
    not the native load's (ZH: CRC 0xEF04E3FD at the load, against
    0x9B529F4D), as with any Windows save.
  - `save_load` reports, and does not check, the round trip of a save whose
    loaded native block is older than this build's. Saving it again writes
    version 12, with the marker and in this build's block order.
- **Tests.** `native_damaged_files_*`:
  - the 55 cases of 51c, Astra's three, and the marker cases (gone, its
    name damaged, both, its bytes and name);
  - Windows saves with unknown trailing blocks, which must load;
  - Fable's broken chain on a 64 MiB save, timed: it fails over 30 s and
    takes 0.00 to 0.11 s.
  
  `save_blocks.py` strips and damages the marker.

**B. Zero Hour (version-4) maps in a retail compatible Generals: compact
areas.**
- **The compact form.** An area that VC6 makes past the end of the file is
  kept as the points read up to there, plus one point and how often it
  repeats (`m_repeats`, `m_pastEnd`). This holds in memory and in the native
  block's side channel (version 12; v11 wrote every point).
  - `getNumPoints` and `getPoint` answer as the expanded list would.
    `getPoint` clamps to the stored last point.
  - Every edit (`setPoint`, add, insert, delete) first expands the area.
  - TerrainLogic's water-height loop sets every height at once
    (`setAllHeightsNative`).
  - Patches: `polygontrigger-h-repeats`, `-h-count`, `-add-/-insert-/
    -delete-/-set-repeats`, `polygontrigger-repeats.append`,
    `terrainlogic-water-repeats`; 51c's `-v4-*`, `-points` and `-load-*`
    were changed.
- **Engine uses.** Every use goes through `getNumPoints` and `getPoint`
  (TerrainLogic's water functions, W3DWater), so each answer equals the
  expanded list's.
  - The loops still run over the full count: up to 2.5 million iterations
    for a past-end area. On a water area only the W3D client's water drawing
    does this, as VC6 does over its real array.
- **The limit.** 51c refused a map over 400 MiB of points. That limit is
  gone. A map is now refused (code 6) only when VC6's arrays, as it
  allocates them ((points + 1) x 12 bytes each), would pass 2 GiB, which is
  all a 32-bit process has.
  - This is an approximation: VC6's real limit depends on its address space
    (fragmentation, Wine or Windows, large-address-aware or not).
  - `native_damaged_files`: a 100-area map plays (peak 215 MB) and a
    300-area map is refused.
- **Measured** (-O2, a02d07462 → tip):

  | | before | after |
  |---|---|---|
  | shipped v4 recording, playback | 1.77 s, 370 MiB | 1.49 s, 136 MiB |
  | `retail_saveload` (600 frames, save at 300) | 13.19 s, 1043 MiB, FAIL | 7.02 s, 184 MiB, PASS |
  | that save's size | 251,577,831 bytes | 6,558,253 bytes |
  | loading 51c's v11 save of it | 4.30 s, 1041 MiB | 2.94 s, 563 MiB |

  The v11 save loads with the same CRCs in both.
- **Checked:**
  - `native_retail_generals_v4_maps`:
    - The driver compares each compact area with an expanded copy: counts,
      every point in [-2, n+2), validity, radius, center, and
      `pointInTrigger` over probes. It then applies seven edits to both (set
      all heights, set the last point to itself, set a repeat to itself and
      to another point, add, insert, delete).
    - Pinned: "areas: compact 17, checks 816, differ 0" (shipped), 2/96/0
      (water) and 1/48/0 (head).
    - Each recording's 10 CRC checks are VC6's.
    - The water, head and shipped maps are saved and loaded in a fresh
      process (`retail_saveload.sh --maps`): 6.5 MB saves, PASS.
    - In a build with assertions, the shipped map raises "Read past end of
      chunk" once per read of it: 4 in the save run and 1 in each later
      run (pinned; counted in the ASan tree).
  - VC6 under Wine (the overlay method, now with one area dump per map) logs
    the same areas, line for line, as a native scratch engine with Wine's
    stand-in (0x0026F8C0). This holds for the shipped, water and head maps
    and for Red Rock (29 areas). Red Rock's recording (1000 frames) has
    VC6's 10 CRC checks.
  - **The other seven maps** (GC_LaserGeneral, MD_CHI05_END, MD_GLA02_CINE,
    MD_GLA05, MD_GLA05_END, MD_GLA05_INTRO, USA07-TaskForces) cannot be
    played in Generals by either build. Each played under Red Rock's
    recording.
    - VC6 under Wine reads a script condition with 15,363 to 18,947
      parameters (`MAX_PARMS` is 12; the overlay logs each). It runs past
      `m_parms`, takes an access violation while loading, and exits 1.
      (Corrected in batch 51e: not "a read at address 4" for all seven.
      The faulting address is each map's own and the same in every run:
      a write at 0x4 for GC_LaserGeneral, MD_CHI05_END and MD_GLA05; reads
      at 0x5 (MD_GLA02_CINE), 0x6 (USA07-TaskForces), 0x656E6E4D, which is
      text, (MD_GLA05_END) and 0x41000D04 (MD_GLA05_INTRO); the
      instruction at 0x634468 or 0x634465. `WINEDEBUG=+seh`, two runs each.)
    - The native build refuses the map at that same read (Scripts.cpp:1658,
      batch 50's check), with or without the 2 GiB limit.
    - Neither build gets as far as the trigger areas. 51c's review counted
      these maps among those its 400 MiB limit refused. Only Red Rock was
      ever playable.
- **Saves of v4 maps are not portable, in either direction.**
  - VC6's stand-in for a past-end area is a stack address. Under Wine it is
    0x0026F8C0 in `-replay` simulation, 0x0026F8D8 for a new game in the
    normal loop and 0x0026F720 in `-loadsave`. The native build uses
    0x0012F900.
  - A save names areas by their ID, so a save of such a map does not load
    across those call paths. That includes Windows loading its own save.
  - A native save of such a map does not load in VC6, and VC6's does not
    load natively.

**C. LAN tests.**
- `generals_w3d_lan_games`, the beacon text: any control bar refresh
  (`markUIDirty`: any player's finished structure, an ally's beacon) re-runs
  `populateBeacon`, which resets the edit box to the beacon's caption
  (upstream). Players meet it on Windows too.
  - The test now types the text and presses Return in the same frame (the
    new `enter` operation of `w3d_lan.cpp`).
  - It tries up to five times, each time checking that the caption arrives
    at alpha's beacon within 10 s.
- `zh_w3d_lan_match`: upstream's `BuildAssistant::isRemovableForConstruction`
  has a `DEBUG_CRASH` on `KINDOF_INERT` objects. The callers' own inert skip
  comes later (BuildAssistant.cpp:697 vs 706). The test bot's client-side
  placement probe reached it. The bot now skips a footprint that holds an
  inert object (`inertInTheWay`).
- Run 20 times each in the ASan tree, four at once, under load (load average
  38 to 44 on 32 cores): `zh_w3d_lan_match` 20 of 20,
  `generals_w3d_lan_games` 20 of 20.
- `generals_w3d_lan_long` (found by this batch's -O2 matrix): the computer
  players beat all three players at frame 17287 of 18000.
  - The host left at once. Bravo and charlie played on without orders until
    the host's last packets were acknowledged. So the match check saw one
    client gone and two still playing, and failed "alpha still plays".
  - The logic CRCs agreed at all 17252 common frames.
  - The check now waits up to 180 s for every client to leave once one has.
    One still playing after that fails as before.
  - The test passed when run again (845 s), but that run was not decided
    early, so the new wait was not exercised. Whether the bot's inert skip
    makes such defeats likelier is not known.

**D. The expected ASan report (`retail_windows_replays.sh`).**
- `RTS_WINDOWS_REPLAY_EXPECT_REPORT` is now
  `KIND|ACCESS|FUNCTION|SIZE|FREED_IN|FRAME`. The quarantine run of
  20_51_02 pins `heap-use-after-free|READ of size 8|Object::onDestroy|848|
  Object::~Object|24630`. It requires:
  - exactly one AddressSanitizer error;
  - its access line starting with `READ of size 8`, and `Object::onDestroy`
    at frame #1;
  - an 848-byte region freed in `Object::~Object`;
  - the check of frame 24630 as the last check before it;
  - no other sanitizer output, no `engine: crash` and no `engine: FAIL`.
- **Assertions:** an assertion line fails, unless
  `RTS_WINDOWS_REPLAY_CHECKS_ONLY=1`. The ASan tree is a debug build, and
  its replays print thousands of the engine's own assertions; 20_51_02
  printed 4491, four of them after the last check. A blanket "no
  assertion" rule cannot pass there. Those assertions are judged nowhere
  else in that tree either.
- `retail_windows_replays_test.sh` fails each crafted log of the 51c review
  and more: buffer-overflow, a WRITE, a READ of size 4, onDie at frame #1,
  an 840-byte region, `Other::free`, two reports, a runtime error, an
  assertion line (without CHECKS_ONLY), an `engine: FAIL` line, an ASan
  WARNING, a wrong last check, the old format, no report, and a pinned
  check that differs.
- The real run passes (388 s).

**E. `save_load` and saves over 64 MB.** 51c compared such saves without
their value map. They are now compared with it: paths are interned, so the
map no longer takes 4 GB. A v4 map's save and load round trip is in the
suite (B).

**For upstream** (unchanged here)
- The beacon caption wipe: `ControlBarBeacon`'s `populateBeacon`, run by any
  `markUIDirty` (C).
- `BuildAssistant::isRemovableForConstruction`'s `DEBUG_CRASH` on inert
  objects, which runs before its callers' inert skip (C).
- A Zero Hour map in a retail compatible Generals (51c A). Also, ZH mission
  maps crash Generals by script conditions with more than `MAX_PARMS`
  parameters (B).

**Results** on the branch's tip:
- **`ctest_matrix.sh -j 4`**, 0 skips in every tree. The trees had batch
  51's options (GL and FFmpeg on); the default tree had only the foundation
  tests.
  - -O2 with `--long` (at 2f68b5c7a): 320 of 321 (88 min). The failure,
    `native_retail_generals_w3d_lan_long`, was the decided match of C
    (fixed in dd4f06aa8). It passed when run again (845 s).
  - Clang ASan/UBSan (at dd4f06aa8): 295 of 296 (73 min). The failure,
    `native_retail_generals_v4_maps`: the shipped map's save run raised 4
    reader assertions where the test allowed 3 (B; fixed in 9a03c43ad). It
    then passed in the ASan tree (285 s) and the -O2 tree.
  - Default: 111 of 111.
  - At the final tip, the -O2 tree's tests matching `lan`: 34 of 34, both
    `_long` ones included (generals 829 s, zh 974 s).
- **ASan replays:** the 20_51_02 quarantine test passes with the exact
  report (388 s). The other ASan replay tests (long) were not run.
- **VC6** (built this batch from the working tree, `-DRTS_DEBUG_CRC_WORD_DUMP=ON`,
  under Wine): all 16 replays have the pinned CRC at 7849 of 7849 checks.
  The three v4 recordings and Red Rock's have VC6's 10 checks each.
- **Windows text** (base 20b090624, `windows_epp_upstream.py pair`, fresh
  MinGW trees at the tip and at a02d07462):
  - release: 2014 units, all the same as upstream's;
  - debug: 1952 the same, 60 that differ only in a dependency's absolute
    path, and Path.cpp in both games (the same diff as at a02d07462);
    `compare` against a02d07462's pair: 1954 unchanged, the rest the
    dependency path.
- **LAN under load:** see C (20 of 20 each).

**Not shown**
- A v4 map in a real Windows Generals; the 2 GiB rule against VC6's real
  allocation limit (B).
- The ASan replay tests other than the 20_51_02 quarantine run: the
  matrix's ASan tree runs without `--long`.
- arm64: nothing was run this batch.

## Batch 51e: review fixes for batch 51d (2026-12-22)

Branch `t3/fix-51d-reviews` from `port/64bit-review-fixes` at e515c03b7.
Fable's and Astra's reviews of batch 51d found the items below; this is the
last batch of that review cycle. Everything is native only (native shadow
patches, `NativeSaveState.cpp`, tests). The native block stays version 12.
Commits: 3e0f8ed9a (saves), 7612b2e38 (v4 maps), 06e7287db (the ASan report
test), 2fc82464c (LAN test), 8da153a24 (the v4 maps test's assertion count
in assertion builds, found by the ASan matrix), then the VC6 tools and this
record.

**A. A v4 map whose area past the end shares an earlier area's ID (Fable;
a regression of 51d).**
- A save names trigger areas by ID, and `GameLogic::xfer` loads each into
  the first area with that ID (`getPolygonTriggerByID`), which need not be
  the one saved. 51d's `polygontrigger-load-count` refused repeats for an
  area not past the end of the file, so the tip could not load its own save
  of such a map (`loadGame` returned 6).
- Now the area gets the saved points and repeats: the list VC6 reads into
  it (past its array). The range checks stay: a negative count, repeats on
  an area of no points, more than 2^31 points in all.
- `retail_v4_maps`: two new maps, "NativeV4 SameID" ("NativeArea", ID 1,
  three points; then "Second", ID 1, eight points of which the file holds
  two) and "SameID3" (a third area past the end). Their areas are pinned in
  `Data/generals_v4_areas.txt` from the native skirmish print. VC6's areas
  for these two maps were not dumped (no VC6 recording of them).
- The driver (`save_load.cpp`) knows that such a round trip moves the
  second area's points into the first. It checks the areas after the
  in-game load against that expectation (FNV hash of each area's points),
  reports the first round trip, and checks a second one: the loaded game
  saved again and loaded in a fresh process, 0 differences.
- A bad repeat count in the side channel (-1 and 2^31-1, put in by
  `save_blocks.py --side-int`, the block's checksum made anew) is refused.
- Mutants: `!m_pastEnd` back and the range check removed both fail the
  test.
- Found by the ASan matrix: the second round trip loads the map again in the
  fresh run, and the shipped map raises its "Read past end of chunk"
  assertion once per read. Its fresh run therefore raises two, against one
  allowed. `retail_saveload.sh` now has `--fresh-assertion TEXT=COUNT` for
  that run, and the shipped map passes 2. The -O2 tree compiles no
  assertions, so it did not show this.

**B. Old saves: `hasLostBlock` held by a test, and more of it (Fable,
Astra).**
- A save without the marker (Windows, or native of block versions 2 to 11)
  is judged by `hasLostBlock`. No test held it in 51d (its "never lost"
  mutant passed everything).
- New in it: where the chain is at a block whose name is 22 characters and
  no Windows build's, the end of the contents is read (versions 10 on). It
  is the native block if the offset word gives that block's size field (with
  a version byte of 10 to 12), or if the file checksum word equals the CRC
  of the file before the block with the native name in place of its own.
  Each is 32 bits that an unknown block holds by a chance of about 1 in 4
  billion. So a name damaged in 4 or more bytes plus one more damaged byte
  anywhere is still refused.
- **The exact limit** (loads as a Windows save, and in general cannot be
  told from a block a Windows build's extension wrote): an old save whose
  native block's name is damaged in 4 or more bytes and
  - whose block is of version 5 to 9 and whose contents are damaged too
    (no end words before version 10); or
  - whose contents' checksum, the file checksum word and the offset word
    (or the version byte) are all damaged; or
  - whose name's length byte is damaged too, or whose chain of blocks is
    broken before the block.
- `native_damaged_files`: old saves made from the tip's (the marker taken
  out, the end words made anew). Refused: the name with 1, 3, 4 or 8 bytes
  changed, or zeroed; the chain broken before it, alone and with 3 name
  bytes or 1 name byte and the size; and the name 4 or 8 bytes changed or
  zeroed together with each of nine second damages (the version 11 or 13,
  the side channel's size, the contents' middle or last byte, each byte of
  the checksum) or with either end word. Whole: loads, with its block. The
  name 4 bytes changed, the contents and both end words damaged: loads as
  a Windows save (the limit above). Mutant: the end check removed fails.

**C. The marker by its bytes only (Astra).**
- 51d took any block whose name was within 3 bytes of "CHUNK_NativeSave"
  for the marker, so a Windows save with an unknown block "CHUNK_NativeSafe"
  and an ordinary payload was refused.
- The marker is now known by its 16 magic bytes only. A damaged marker that
  keeps them is still refused; one without them is a Windows block.
- `native_damaged_files`: CHUNK_NativeSafe in the middle and
  CHUNK_NativeSave1 last load as Windows saves. A marker named with an `f`
  at its end, with the native block damaged, is refused (its bytes tell).
  Fable's survivor (exact name compare instead of near) is moot: the test
  decides; the near-name mutant fails it, and so does "no magic check".

**D. The compact form pinned (Fable).**
- `retail_v4_maps`, shipped map: the save must be at most 8,000,000 bytes
  (6,557,824). Each load must add at most 160 MiB of peak memory
  (`/proc/self/clear_refs` 5 and VmHWM; 137 from 85 MiB) and keep at most
  10000 of the areas' points in memory (253 of 20,418,560).
- A save in a Windows build's layout (`--windows-layout-save`: no side
  channel, the marker and native block taken out; 251,567,938 bytes, every
  point) must load as a Windows save. It must keep the areas compact (252
  points, peak 134 from 84 MiB).
- Mutants: saving every point fails (251 MB); expanding on a Windows-layout
  load fails (1,767,695 points kept, peak +97 MiB). The peak bound alone
  did not catch the second: the layout's 16 past-end areas share one ID, so
  the load puts them all into the first of them, which expanded is only
  1.24 million points. The kept-points line does.

**E. The limit: VC6's measured boundary (Astra).**
- Maps with N areas past the end (Head with the count raised), played by
  the VC6 build under Wine through the head recording: 58 play (10 of 10
  checks), 59 fail while the map loads (C++ exceptions, exit 1), every run
  (3 runs of 58/59/60). With Wine's 0x0026F8C0 points an area, the arrays
  VC6 allocates ((points + 1) x 12 bytes) total 1,776,905,448 bytes at 58
  and 1,807,541,748 at 59.
- The native limit is now 1,792,000,000 bytes (was 2 GiB), between the two
  (`polygontrigger-v4-begin.new`). It counts with the native stand-in
  0x0012F900 (14,920,716 bytes an area), so natively 120 such areas of the
  test map play and 121 are refused. On a real Windows machine the room is
  not the same (other DLLs, another stack address): the limit is
  approximate there.
- `native_damaged_files`: the 100/300 cases became 120 (plays) and 121
  (refused). A limit 15 MB off fails; the 2 GiB and 1.7 GB mutants fail.

**F. `fileCrc` (Astra).** It allocated and zeroed 1 MiB on every call: a
Windows save of a million small unknown blocks (9 bytes each) took 11.9 s to
judge at -O2. The buffer is now the size of the data up to 1 MiB: 1.0 s.
`native_damaged_files` times that case with a bound of 4 s at -O2 (x4
unoptimized, x10 under sanitizers); the 1 MiB mutant fails it.

**G. The ASan report test (Astra).** 9 of 28 script mutants of
`retail_windows_replays.sh` survived its self-test.
- The judgement is simpler: any line naming a sanitizer, a UBSan runtime
  error, `engine: crash` or `engine: FAIL` fails, except the expected
  error's own first line and its SUMMARY. A check after the report fails.
- With `RTS_WINDOWS_REPLAY_CHECKS_ONLY=1` the debug build's own assertions
  are still not judged (20_51_02 prints 4491), but an assertion whose text
  begins with "Native" (the port's own code) fails, with or without an
  expected report. The set of assertion texts per replay is not pinned.
- `retail_windows_replays_test.sh` (54 cases) adds a case for each
  survivor: a crash line; another sanitizer's ERROR or SUMMARY; the
  function at #1 of the free or the allocation stack only; the free
  function in the access or allocation stack only; names that only begin
  with the expected ones; the function without parameters or last on its
  line (passes); the access on a later line; a check after the report; a
  native assertion; a sanitizer line or UBSan error in a playback played to
  its end with CHECKS_ONLY=1.

**H. The LAN test (Astra).**
- A match decided early (the computer players beat every human) was judged
  by the recordings only. `w3d_lan.cpp` now keeps, while its player plays,
  each player's defeat frame, the human players, the local result, the end
  frame and whether a mismatch was seen (`lastGame` in the state). A human
  player's client leaves when it is defeated, so each sees the defeats up to
  its own; VictoryConditions' end frame stays 0 while two enemy AIs remain.
  `match` requires: no mismatch anywhere, the same human players, each
  client's own player defeated, and each defeat at the same frame at every
  client that saw it.
- `games` checks the same record after its surrender (end frame and
  charlie's defeat frame equal at all three), so the record is exercised
  on every run, not only when the long match happens to be decided early.
- The beacon text is entered at most three times (two retries); the count
  is noted. Both games' `games` runs needed 0 retries.

**I. `RTS_PRINT_TRIGGER_AREAS` at skirmish start (Fable).** It printed
before the map's areas existed (0 areas). It now prints after the first
logic frame of the skirmish; the sameid maps' pins come from it.

**J. Handoff notes.**
- **A Windows-layout load gives another CRC on each run** (the same file
  and engine; 0x6AB4F388, 0xFAFA8D19, 0x74344816 for the shipped map;
  Tournament Desert too). Upstream's `InitRandom()` seeds the logic's
  random numbers from `time()` at engine start (RandomValue.cpp), and the
  retail save format does not hold the logic seed, which is in the CRC.
  With a fixed `time()` (an LD_PRELOAD) two runs agree. Windows behaves
  the same; a native save holds the seed in its block, so native loads
  repeat. Not ours; not changed.
- **The seven Zero Hour mission maps** (51d, B): the faulting address
  differs by map and is the same in every run; the 51d record is corrected
  in place.

**K. The VC6 comparison as committed tools** (for whoever comes next; batches
44-51d ran it from scratch scripts). `Tests/Native/tools/vc6_wine_replay.sh`
plays one recording with the VC6 build headless under Wine, in bwrap without
network; `vc6_replays.sh VC6_BUILD_DIR OUT_DIR [JOBS]` plays the 16 replays
and the three v4 recordings and compares every check with its pin (exit 1
on any other; shown by a log with one CRC changed). At the tip: PASS, 7849
of 7849, the v4 recordings 10 of 10 each, 5.4 minutes.

**What players would notice.** Saves of a Zero Hour map in Generals whose
areas past the end share an ID now load again. A Windows build's save with
an unusual extension block no longer gets refused. Huge Windows saves with
many small unknown blocks load in a second, not twelve. A Zero Hour map
needing 1.79 to 2 GB of VC6 arrays is now refused (VC6 cannot play it
either). Nothing else changes in play.

**Results** on the branch's tip:
- Matrices (`ctest_matrix.sh -j 4`), 0 skipped in each:
  - Clang ASan/UBSan: 296 of 296, rerun whole at 8da153a24 (74 min). The
    first run failed `native_retail_generals_v4_maps` (A above).
  - -O2 `--long`: 321 of 321 (89 min).
  - Default: 111 of 111.
  - The -O2 and default runs began before 8da153a24, which changes only
    `retail_saveload.sh`'s options. Their save/load and v4 map tests were
    run again at the tip: -O2 21 of 21, default 4 of 4.
- Windows text (`windows_epp_upstream.py`, fresh MinGW trees of the tip and
  of 20b090624): release 2014 of 2014 the same; debug 1952 the same and 62
  differing as in 51d (60 by the dependency directory's path, Path.cpp in
  both games by `__LINE__` 656 vs 655).
- VC6 (both games built in the zerohour-build image with
  `-DRTS_DEBUG_CRC_WORD_DUMP=ON`, played under Wine): all 16 replays equal
  their pins at 7849 of 7849 checks; the three v4 recordings 10 of 10 each;
  `vc6_replays.sh` PASS.
- Old saves: one of each (game, block version) found in other worktrees'
  scratch runs (versions 1 to 9 of both games; none of 10 to 12 existed),
  loaded for 100 frames by the base engine (e515c03b7) and the tip: the same
  result and CRCs for all 18. 16 load: 14 pass; one challenge save at frame
  0 cannot be saved again (saveGame 7); one Generals save raises asset errors
  outside the baseline (a map's house animations), the same in both engines.
  The other 2, crafted scorch-block test saves of batch 48b, are refused by
  both.
- Versions 10 and 11: no saves of them were left anywhere, so the engines
  were built from e3071bcde^ (version 10) and 2d7d52132^ (version 11).
  - Each saved Lone Eagle (AI against AI, seed 31337) at frame 2500, in both
    games. The tip loads all four, and runs to 3000 with exactly the old
    engine's uninterrupted CRCs (`--saveload-reference`).
  - The same saves with 1, 4 or 8 bytes of the native block's name changed:
    the tip refuses all 12 ("the block is not where the file's blocks lead
    to"). So did the base, so this shows that old saves are still judged,
    not something 51e adds.
  - Version 12 is the tip's own save, which every save/load test uses.
- Mutants (each fails its test, the source restored byte for byte after):
  A `!m_pastEnd`, A range check removed, B end check removed, C near-name
  marker, C no magic check, D save every point, D expand on a Windows-layout
  load, E 2 GiB, E 1.7 GB, F 1 MiB buffer; G's nine script survivors.

**Not shown**
- VC6's area lists for the SameID maps (no VC6 recording on them).
- The VC6 limit on a real Windows machine (only Wine's).
- The `match` test's decided-early branch was not exercised by a run (the
  -O2 matrix's long LAN match decides early only sometimes); the same record
  is checked by `games` on every run.
- The set of the debug build's own assertion texts per ASan replay is not
  pinned (only native ones fail).
- The ASan replays' long tests (20_51_02 with quarantine on) were not run:
  the Clang matrix, as in batch 51, leaves out `long`.

## Batch 52: cross-platform LAN joins with a warning (2026-12-26)

Branch `t3/cross-platform-lan-warning` from `port/64bit-review-fixes` at
e8e8bb7bf. The owner decided that native clients and Windows clients should
join each other's LAN games, in both games, with a warning for now instead
of a refusal. Everything is native only: a new `NativeLANBuild.cpp` and
shadow patches of `LANAPI.cpp` and `LANAPIhandlers.cpp`; tests. Commit
847396dac (code and tests), then this record.

**What refused or hid a peer of the other platform** (read from the join
path: `LANAPI::RequestGameJoin`, `handleRequestJoin`, `handleJoinAccept` and
`handleJoinDeny`, the game list, `GlobalData::generateExeCRC`):
- Only one check: Generals' host compares the joiner's INI CRC and
  executable CRC with its own and denies with `RET_CRC_MISMATCH` ("Game has
  detected a mismatch"). Zero Hour's host compares neither (`#if
  !RTS_ZEROHOUR`, "@todo Enable CRC checks!"). Nothing hides a game: the
  LAN game list is not filtered by CRC or version, and no version string is
  compared. (GameSpy's lobby greys rooms by both CRCs, `LobbyUtils.cpp` and
  `WOLLobbyMenu.cpp`; online only, not touched.) The map's CRC and size are
  about the map. A replay's header CRCs only make a warning on playback.
- The executable CRC is the CRC of a file, then the version number, then
  `Data\Scripts\SkirmishScripts.scb` and `MultiplayerScripts.scb`. The VC6
  build starts from the retail CD executable's file CRC (a constant,
  `GENERALS_108_CD_EXE_CRC` / `GENERALSMD_104_CD_EXE_CRC`), a retail
  executable from its own file's, any other build (native, MSVC, MinGW) from
  its own file's. **The version differs too in Generals**: the VC6 build
  says 1.7, as the 1.08 CD executable does (`Generals/CMakeLists.txt`,
  `IS_VS6_BUILD`), every other build 1.8. So a native build never had a
  Windows build's executable CRC, and two native builds (GCC and Clang,
  x86-64 and arm64) not each other's either.
- Values, from the Steam installs' scripts: the CD's result is Zero Hour
  0xDA2B4B18 (what the VC6 build sent in batch 49's packets, and the header
  of every Zero Hour 1.04 replay of `GeneralsReplays`) and Generals
  0xFCD27C0E (the header of every Generals 1.08 replay there). Steam's and
  the EA app's (0xA7471E47 and 0x044645BB in Zero Hour, 0xC304ABA8 and
  0xD9FC3DD9 in Generals) are computed the same way from their constants;
  no executable of theirs was seen here.
- The INI CRC is the same for native and VC6 builds of this source (Zero
  Hour 0xFEAAE3F3, Generals 0x98FA8CC7, batch 49). The Generals 1.08
  replays of `GeneralsReplays` hold 0x772766FB. *(Corrected in batch 52b:
  the data is the same; this source's INI reader takes other bytes into the
  CRC since upstream #2143, 9be5485a4. The original reader gives 0x772766FB
  from the same Steam files. See "Batch 52b" and `docs/upstream-bugs.md`
  NET-11.)* This batch wrongly put it down to other game data: real retail
  Generals 1.08 players stayed refused by the INI rule below, as the VC6
  build of this source is refused by them.

**The rule** (native clients, both games; `GameNetwork/NativeLANBuild.h`):
1. The INI CRC must be the host's, as before. Other game data (a mod, other
   INI files) is refused.
2. The executable CRC the host's: let in as before, no warning.
3. Otherwise let in, **with a warning**, only a known build of this very
   version and these scripts:
   - one of the three retail Windows executables' CRCs, computed by the host
     from the retail file CRC constant, the retail version number (Generals
     1.7, Zero Hour 1.4) and its own two script files: the CD's (which is
     also the VC6 build's), Steam's, the EA app's;
   - another native build, recognised by its **marker** (below), whose
     Windows-equivalent CRC (the CD's, as it computes it) is the host's.
4. Anything else is refused (`RET_CRC_MISMATCH`), **also by a Zero Hour
   native host**, which until now let in anything: an unknown executable or
   other data is no longer let in silently. (A Zero Hour Windows host still
   lets in everything, as upstream.)
5. As guest: a host that refuses this client's CRCs without a marker (a
   Windows host) is asked again with each retail Windows CRC in turn (CD,
   Steam, EA app); a refusal that carries a marker (a native host) is final.
   The join request keeps everything else (name, serial).

So scripts, version and game data are still guarded: a peer let in has the
same INI data, and either the same executable or one that a retail build of
the same version with the same scripts would report.

**The warning.** Whoever finds the other build tells the whole game, two
seconds after the join (when the joiner shows the game's screen), as a
system line of the game setup's chat (`RequestChat(..., LANCHAT_SYSTEM)`),
which Windows clients show as it is, without a name:
- a native host about a guest: "wincd is running a different build
  (Windows); the game may go out of sync." ("Windows, Steam", "Windows, EA
  app"; "Linux"/"macOS" for another native build);
- a native guest of a host without a marker (a Windows host, which cannot
  tell): "Алфа is running a different build (Linux); the game may go out of
  sync." In Zero Hour this is the only way a Windows-hosted game learns of
  it, as that host compares nothing.

The text is `LAN:DifferentBuildWarning` with the build from
`LAN:BuildWindows`, `LAN:BuildWindowsSteam`, `LAN:BuildWindowsEAApp`,
`LAN:BuildLinux`, `LAN:BuildMacOS`, `LAN:BuildOtherNative`; no CSF has them,
so the English fallbacks are shown (`FETCH_OR_SUBSTITUTE*`). A chat line
holds 100 UTF-16 units: a 12-character name with "Windows, EA app" fits.
Nothing is shown when the same build joins.

**The marker.** 20 bytes at offset 429 of the 471-byte lobby message, in the
unused tail of REQUEST_JOIN, JOIN_ACCEPT and JOIN_DENY (the union's longest
member is the game list's options string; the join messages end at byte
80): "RTSNAT", version 1, platform (1 Linux, 2 macOS, 3 other), the sender's
Windows-equivalent CRC, its own executable CRC, and the engine's CRC of
those 16 bytes. Windows clients never read those bytes; the VC6 build sends
its stack there (batch 49's `_clean`), so a marker that fails its check is
taken as none (the test sends such one).

**What is kept.** The in-game CRC checks and the desync report are not
touched (`mismatch` passes); replays, saves and the network commands are
unchanged; the lobby's other refusals (full, duplicate name, game started)
as before. `lan_test.py match other=EXE` still sets the Generals CRC by the
test command; it is no longer needed between two builds of this batch.

**Tests** (`lan_test.py`, scenario `builds`; ctest
`native_retail_{zh,generals}_w3d_lan_builds`, both games, -O2 and ASan):
- The client's three Windows CRCs differ from its own; the CD's equals the
  retail recordings' (0xDA2B4B18, 0xFCD27C0E) and, in Zero Hour, the VC6
  build's own join from `Data/lan_vc6_packets.json`.
- Alpha hosts; a machine that is only the test (`lan_wire.Wire`) asks to
  join from ten addresses: the three Windows builds (let in, the warning in
  alpha's chat and as a system line to the game), the CD's CRC with another
  INI CRC (refused), an unknown executable (refused), a native marker of the
  same version (let in, "Linux"), a stale native marker (refused), a native
  marker with other data (refused), this build's own CRC (let in, no
  warning), and a Windows CRC with a marker that fails its check (let in as
  Windows). Every answer of alpha's carries its marker. Each guest let in
  leaves again.
- Alpha joins the Windows build's game (its packets from batch 49): refused
  four times without a marker, it asks with its own CRC, then the CD's,
  Steam's and the EA app's, and shows "JOIN FAILED"; refused with a marker,
  it asks once; refused twice and then let in (a Steam host), it asks three
  times, is in, and tells the game it is native; let in at once by a host
  that compares nothing (Zero Hour's), it tells the game too.
- Mutants (Zero Hour, -O2): the INI check removed and the marker never read
  each fail it.
- `windows` (by hand, a VC6 build under Wine) now checks the native host's
  warning and the native guest's line; it was **not run** (below).

**Results** at 847396dac, `ctest_matrix.sh -j 4`, 0 skips in every tree
(trees with batch 51's options; the default tree with the foundation tests
only):
- -O2 with `--long`: 323 of 323 (90 min; two more than 51e: the `builds`
  scenario of each game).
- Clang ASan/UBSan: 298 of 298 (75 min).
- The default tree: 111 of 111.
- `builds` also passed alone in both trees before the matrices, with every
  check shown; `native_shadow_sources` holds the new patched file's hash.

**Not done, not shown**
- **The live check against the VC6 build under Wine was not run** (batch
  52b ran it: both games, both directions, in sync). The VC6
  tree (`build/docker`) and its offline dependencies (min-dx8-sdk, STLport,
  zlib) were deleted with the last clean-up, and fetching them is not
  allowed in this batch; the docker image alone holds none. What stands in:
  the Zero Hour VC6 build's own REQUEST_JOIN (batch 49) carries exactly the
  CRC the native host now lets in, and in Generals the VC6 build says the
  retail CD's CRC (version 1.7), which equals the retail recordings' and is
  what the native client computes; batch 49 had already played Generals
  live in sync with the CRC set by hand. To run it:
  `lan_test.py generals ENGINE OUT windows exe=VC6_GENERALS host=native|windows`.
- **The Windows text check was not run** (batch 52b ran it) for the same
  reason (MinGW trees need min-dx8-sdk and zlib). Instead: no file a Windows build compiles or
  includes changed. The branch changes `Core/GameEngine/CMakeLists.txt`
  inside `if(NOT WIN32)`, `NativeShadow.cmake` (which returns at once for
  WIN32) and its patches, a new header and source that only native targets
  and the shadow copies name, and files under `Tests/Native`;
  `LANAPI.cpp`, `LANAPIhandlers.cpp` and every existing header are byte for byte
  e8e8bb7bf's (`git diff --stat e8e8bb7bf -- ':!Tests' ':!docs'`).
- Real retail executables (CD, Steam, EA app) were never run: Steam's and
  the EA app's CRCs are computed from upstream's constants only, and real
  retail Generals 1.08 data has another INI CRC (above; the cause was found
  in batch 52b, and the Steam constants were stale, also batch 52b).
- MSVC and MinGW Windows builds of this source say their own file's CRC
  (and Generals 1.8): a native host refuses them, as Generals' VC6 host
  does; a native client of an earlier batch (no marker) with another
  executable is refused too (new in Zero Hour).
- In a game a native client hosts, a native guest learns of a Windows guest
  only through the host's line; nothing is shown in the match itself.
- GameSpy (online) checks were not touched.

## Batch 52b: review fixes for batch 52 (2026-12-27)

Branch `t3/fix-52-reviews` from f565407fb (batch 52's tip). Two reviews of
batch 52 (Fable's, with probes on its review branch, and Astra's) found that
the rule was right in shape but wrong in several places; the owner decided
each point. Everything is native only again: `NativeLANBuild.cpp`, a new
`NativeINIRetailCRC.cpp`, shadow patches of `LANAPI.cpp`,
`LANAPIhandlers.cpp`, `INI.cpp` and Generals' `GameEngine.cpp`, tests and
docs. Commits 9dc9fedc1 (code and tests), 8a4928bca
(`docs/upstream-bugs.md`), then this record.

**A. The rule as the owner set it** (`GameNetwork/NativeLANBuild.h`):
- The INI CRC must still be the host's (in Generals: or retail 1.08's, B).
- The same executable CRC (or a marker naming it): in, no warning.
- A known Windows build of this version and scripts, or another native
  build of this version (its marker): in, with "NAME is running a different
  build (WHICH); the game may go out of sync."
- Anything else: a **Zero Hour** native host now lets it in with a stronger
  warning, "NAME is running an unknown build; the game may go out of sync."
  (`LAN:UnknownBuildWarning`), as a Windows Zero Hour host lets in anyone.
  **Generals** still refuses it, as a Windows Generals host does. A native
  marker of another version is "unknown" in Zero Hour, refused in Generals.

**B. Generals' INI CRC and retail 1.08** (`docs/upstream-bugs.md` NET-11).
Batch 52 put retail's 0x772766FB down to other game data. Fable's review
found the cause: upstream's 9be5485a4 (#2143) gave Generals Zero Hour's
`INI::readLine`. Generals' old reader turned the newline into a trailing
space in the CRC'd line (unless the line had a comment) and changed only
`isspace` characters to spaces; the merged one cuts the line at the newline
and changes every character from 1 to 31. The values parsed are the same;
the bytes CRC'd are not. So this source, its VC6 build too, says 0x98FA8CC7
on the Steam install where retail 1.08 says 0x772766FB.
- Natively Generals now computes both. `ini-retail-crc-start` and
  `ini-retail-crc-line` (in `INI::readLine`, kept on their lines) hand each
  raw line to `nativeINIRetailLine`, which CRCs it as the original reader
  gave it (`NativeINIRetailCRC.cpp`): up to a `;` or the end, the newline as
  one space, `\t \v \f \r` as spaces. `gameengine-ini-retail-begin/-end`
  open and close that second XferCRC exactly where Generals' `GameEngine`
  opens and closes `lightCRC`. `m_iniCRC`, parsing, replays, saves and
  GameSpy are unchanged; Zero Hour computes no second CRC (0).
- Result on the Steam install: **0x772766FB**, the header of all six
  Generals 1.08 replays of `GeneralsReplays` (pinned in `builds`). The 134
  INI files of the Steam archives have no byte above 127 and no other
  control character outside comments, so the two readers differ there only
  by the newline (checked file by file).
- As host (Generals): a join with retail 1.08's INI CRC is let in only from
  a known Windows build's executable CRC, with the warning naming it
  ("Windows, retail 1.08" for the CD's; Steam's and the EA app's names
  otherwise). A marker with retail's INI CRC, or an unknown executable with
  it, is refused.
- As guest (Generals): a host without a marker that refuses for the CRCs is
  asked again as each Windows build, first with this INI CRC, then with
  retail 1.08's (eight more requests at most).

**C. The Windows builds' constants** (`NativeLANBuild.cpp`, the table and
its comment).
- Steam's `Game.dat` (what Steam's `generals.exe` starts) was updated in
  February 2025: built "Feb 19 2025", it sets version 1.5 (Zero Hour) / 1.9
  (Generals) in `WinMain` and CRCs **its own file**, not upstream's
  constant. Re-derived read-only from `steamapps/common`: file CRCs Zero
  Hour 0xAE434482 (6545984 bytes), Generals 0x6736396A (12169792 bytes);
  with the version and the install's scripts the executable CRCs are Zero
  Hour **0x8F0FB815**, Generals **0x41BDE945** (Fable's values too).
  Computed, not seen on the wire: `Game.dat` does not start without Steam.
- How to take them again after another Steam update: (1) the engine's CRC
  (`crc = (crc << 1) + byte + (crc >> 31)`, from 0) over the whole
  `Game.dat` of each install; (2) the version from `WinMain`'s call to
  `Version::setVersion`: the pushes before the call whose arguments include
  the build date string (find the date string's reference, then the call; on
  this build `push 0x0c/0x28/0x09/0x01` for Generals, `0x09/0x2d/0x05/0x01`
  for Zero Hour, major and minor are the last two pushed); (3) put both in
  `WINDOWS_BUILDS` and run `builds`, which prints the four executable CRCs
  and pins them: update the pins. The STEAM row's comment says so too.
- Upstream's Steam and EA app constants (9a1b76171, #965) stay, as
  "Steam, before 2025" and "EA app", with version 1.7 / 1.4: upstream added
  them as those stores' executables; neither store's old executable is here
  to check, and they only let in a joiner that says exactly that CRC with
  this INI CRC, so keeping them costs nothing. **Unverified.**

**D. Warnings kept per slot.** Batch 52 queued a warning when the request
was accepted, and only for that moment's joiners: a refused request's
warning could be shown for the next joiner, a player who left could still
be named, and later joiners never heard of those already in the game.
Now:
- the verdict of the request being answered is kept only until the reply
  goes out, and `lanapihandlers-join-admitted` stores it for the slot the
  host fills (with its address and name); a refusal or an exact-CRC join
  leaves nothing;
- each lobby update drops an entry whose slot no longer holds that human
  with that address and name, and a new player in any slot makes the host
  tell the game the whole current list two seconds later (the joiner sees
  it too). A native guest of a host without a marker tells the game that it
  is native the same way, again on each later join;
- the table is one entry per slot (`MAX_SLOTS`), forgotten when there is no
  game, the game starts, or another game is joined. Names are copied, no
  engine string is kept in a static.

**E. The guest's retries.** A deny is now taken as the answer only when it
comes from the host asked, names that game, and arrives in the second lobby
update after the request went out or later (the lobby takes in, then sends;
an earlier deny was sent before the request). Otherwise it is ignored (a
duplicate deny no longer ends the join or leaves the host with a ghost
slot; batch 52c: it still did when the host's pair was the last one asked,
see there). The handler resets the action's expiry on each retry. The marker is
now version 2, 24 bytes, with a **direction** byte (1 request, 2 reply): a
host that echoes a request's tail is not taken for a native host. Version 1
markers are not read (an earlier native build counts as an unknown one).

**F. Lobby messages zeroed** (`docs/upstream-bugs.md` NET-12).
`lanapi-zero-msg` (17 places in `LANAPI.cpp`) and `lanapi-zero-reply` (2 in
`LANAPI.cpp`, 4 in `LANAPIhandlers.cpp`) zero every `LANMessage` where it is
declared, natively. Before, up to 308 bytes of a native `LOBBY_ANNOUNCE`
carried heap, stack and library addresses; the VC6 build under Wine sends
134 to 204 nonzero bytes in a join's tail. `NativeLANBuild.h` now says so
(batch 52 said the VC6 build sends zeros), and the marker's `exeCRC` is used:
it decides "the same build" when a native build asks again with a Windows
CRC.

**G. Tests** (`lan_test.py builds`, both games; ctest
`native_retail_{zh,generals}_w3d_lan_builds`):
- Pins: Zero Hour DA2B4B18 8F0FB815 A7471E47 044645BB (CD, Steam, Steam
  before 2025, EA app); Generals FCD27C0E 41BDE945 C304ABA8 D9FC3DD9;
  Generals' retail INI CRC 772766FB, Zero Hour's 0.
- Host (a 4-player map; the wire guests come from 10.77.0.20 on): each
  Windows build (warning with its name), the CD's CRC with another INI CRC
  (refused), a mod's executable with this INI CRC (Zero Hour: "unknown";
  Generals: refused), this executable with another INI CRC (refused), an
  unknown executable (Zero Hour in with the unknown warning, Generals
  refused), native markers (same version: "Linux"/"macOS"; stale: Zero Hour
  unknown, Generals refused; with other data: refused), this build (no
  warning, twice), garbage and a bad check in the tail (taken as none), a v1
  marker (none), a reply-direction marker in a request (none); in Generals
  also retail 1.08's INI CRC with the CD's, Steam's, an unknown executable,
  this executable and a native marker. Every answer carries a reply marker;
  every warning comes more than 1.5 s after the join and is shown.
- Stale: refused for its name, then the same build joins (no warning); a
  Windows guest leaves and this build joins under its name within 2 s (no
  warning); a later joiner hears the current list again; after the Windows
  guest leaves, the next join (into a lower slot freed before) hears
  nothing.
- Guest: refused every time (after its own CRCs all the pairs, in order:
  Zero Hour four, Generals eight, each build with this INI CRC and then
  retail's), "JOIN FAILED"; a native
  host's refusal is final; a full game's refusal is final; an echoed
  request marker is not a native host (retry, then in as the CD's); another
  host's deny is ignored; the first deny twice (Steam accepted, the second
  copy ignored, no failure, the slot taken once); a slow host (1.2 s) is
  waited for; a Generals retail 1.08 host lets in (CD, 772766FB); a native
  host's accept (alpha says nothing); a host that compares nothing (alpha
  tells, then again when another player joins).
- Every message alpha sent is zero past its fields (`lan_wire.used`), but a
  join message's marker.
- `windows` (by hand, VC6 under Wine) now also notes how many of the Windows
  client's lobby messages carry nonzero bytes past their fields and checks
  the native client's carry none.

**H. Mutants** (one substituted source compiled with the object's ninja
command, the engine relinked object-first, `builds` run on it; -O2, 38
mutants, both games). Fable's survivors of batch 52 are all covered: the
Steam/EA constants swapped or off by one (both games), the retry's reason,
sender and expiry checks, `joined-always`, the delay at 0 and the marker's
version are now **killed**; the human-slot check and the drop when the game
starts still survive (below). Also killed: the marker's magic and direction,
the duplicate-deny window at 0, the zeroing removed (each file), Zero Hour's
unknown and stale native builds refused, the admission hook removed, the
departure check removed (killed after a test change: a join into another
slot than the one the Windows guest left), the same build named again,
no tell on a later join, the same executable accepted before the INI check
(both games), and in Generals the retail INI CRC off, an unknown executable
with it let in, any executable with it, the guest's retail asks off or in
the wrong order, and the legacy line without its trailing space.
Survivors, with reasons:
- `exe-zero` (both games): `windowsBuildOf` skips an executable CRC of 0;
  none of the computed CRCs is 0. Equivalent.
- `retry-unmarked`: the retry does not mark the request again; the copied
  request already has the same request marker (the Windows CRC and its own
  executable CRC do not change). Equivalent.
- `not-human`: departure without the human test; a slot that stops being
  human always gets address 0 and another name (`GameSlot::setState`).
  Equivalent.
- `reply-keeps-verdict`, `entry-reset-off`: the verdict is cleared both
  when the reply goes out and when the next request is judged; either
  alone suffices, as every admission follows a judgement in the same
  handler. Defence in depth.
- `admit-other-ip`: the admission's address test; the judgement and the
  admission take the same sender in one handler call. Equivalent.
- `no-progress-drop`: the table kept when the game starts. Killing it needs
  a match started within the 2 s before a warning; `builds` starts none.

**I. Live check against the VC6 build under Wine** (the VC6 build of
f565407fb in the `zerohour-build` image, the declared dependencies fetched;
`lan_test.py GAME ENGINE OUT windows exe=VC6 host=native|windows`, the -O2
engines of this branch). All four pass, in sync to the end of the run:
- Zero Hour, native host: the VC6 guest is let in, "wina is running a
  different build (Windows)…" shown to the game; in sync to frame 1977.
- Zero Hour, VC6 host: alpha's own CRCs let in at once (Zero Hour's host
  compares nothing); alpha tells the game it runs Linux; frame 1972.
- Generals, native host: as Zero Hour's; frame 1991.
- Generals, VC6 host: refused once with alpha's own executable CRC
  (F6EBA7A5), asked again as the CD's (FCD27C0E, this INI CRC 98FA8CC7, the
  VC6 build's), let in; alpha tells the game; frame 1977.
- In every run all 4 of the VC6 client's lobby messages carry nonzero bytes
  past their fields (at most 250 to 263); the native client's 12 carry none.

**J. Results** at 9dc9fedc1 (the code; the docs after it), 0 skips in
every tree (trees with batch 51's options; the default tree with the
foundation tests only):
- `ctest_matrix.sh -j 4`: -O2 with `--long` 323 of 323 (91 min); Clang
  ASan/UBSan 298 of 298 (76 min); the default tree 111 of 111. The same counts as
  batch 52: no test was added, `builds` grew.
- `builds` alone before the matrices: -O2 Zero Hour 155 checks, Generals
  174; ASan both pass (400 s for the two).
- Windows text (`windows_epp_upstream.py pair`, fresh MinGW i686 trees of
  the branch's code and of 20b090624, the dependencies fetched into each
  tree): release 2014 of 2014 the same; debug 2012 the same and Path.cpp in
  both games by `__LINE__` (656 vs 655), as expected. (The dependencies in
  each tree's own `_deps` leave no path differences, unlike 51e's.)

**Not done, not shown**
- Steam's values are computed, not seen: Steam's `Game.dat` needs Steam.
  The EA app's and old Steam's constants are upstream's, unverified.
- A duplicate deny that arrives after the next request went out cannot be
  told from that request's answer; it then counts as one. (Corrected in
  batch 52c, measured by Fable: any deny taken in from the lobby update
  after the one that sent the retry counts, that is a duplicate arriving
  from about 0 to 200 ms after the retry left, not only one "delayed by more
  than about 400 ms"; and no build is skipped: the guest asks the next pair
  early. At the end of the list that made the guest give up while the last
  pair's answer was still on its way: fixed in 52c.)
- Nothing tests a game started within the two seconds before a warning:
  the table is dropped when the game starts (the warning is not shown).
- Real retail Generals 1.08 against a native client: the INI CRC is shown
  equal on the Steam data, the join is tested by wire only.

## Batch 52c: review fixes for batch 52b (2026-12-27)

Branch `t3/fix-52b-reviews` from e5d044635 (batch 52b's tip). Fable's review
of 52b found one low bug, one nit and test gaps (probes on its review
branch, `Tests/Native/review52b/`, commit fa4e52eab); Astra's found nothing
new. Native only again: `NativeLANBuild.cpp`, one new shadow patch of
`LANAPI.cpp`, tests and docs. Commits bd18a9557 (code and tests), 3e004bd3a
(the at-once duplicate case), 1cdf0e5e6 (`windows` notes the pairs asked),
edb7c8c21 (the new test's failure pattern), then this record.

**A. A late accept after a duplicate deny** (Fable's low finding). A
refusal delivered twice that arrives after the guest's next request went out
cannot be told from that request's answer, so it counts as one and the guest
asks the next pair early. 52b ended the join with "mismatch" at the refusal
that used up the list: when the host's pair was the last one asked, its
JOIN_ACCEPT then reached a guest that had given up, while the host held the
slot (Fable's `dupdeny_late`, both games). Now a CRC refusal that finds the
list used up is ignored and remembered; the join ends at its time limit
(the lobby's 5 s, which each request starts again), and `lanapi-join-timeout`
(in `LANAPI::update`'s timeout, `ACT_JOIN` only) asks
`nativeLANJoinTimedOut`, which says `RET_CRC_MISMATCH` when every pair was
refused ("Game has detected a mismatch…", as before) and `RET_TIMEOUT`
otherwise. A JOIN_ACCEPT before the limit is taken. A refusal for another
reason, or a native host's, is still final at once. The cost: a guest
refused by every build sees the refusal about 5 s after its last request
(before, at once).

**B. Generals' list of pairs** (Fable's nit). 52b asked each Windows build
with both INI CRCs (eight requests after its own). Three of those pairs
exist nowhere: Steam's (2025 `Game.dat`), Steam's before 2025 and the EA
app's executable CRC with this source's INI CRC. Checked: this source sends
only the CD constant (`GlobalData::generateExeCRC` under VC6 and
`RETAIL_COMPATIBLE_CRC`; its Steam and EA app defines are unused), and every
other Windows build that says a Steam or EA app CRC is one of EA's
executables, built from the original Generals reader: upstream's #2143
(9be5485a4, which changed the INI CRC) is from January 2026, after Steam's
`Game.dat` of February 2025. Those compute retail 1.08's INI CRC
(0x772766FB on the Steam data). The CD's CRC goes with both: the VC6 build
of this source (this INI CRC) and retail 1.08 (retail's). So Generals now
asks: its own, the CD's with this INI CRC, then the CD's, Steam's, Steam's
before 2025 and the EA app's with retail's (five after its own). Zero Hour
is unchanged (four; its reader did not change). The host side still lets in
any known Windows build with this INI CRC (harmless; a mod could, in
principle, coincide).

**C. Tests.**
- `lan_test.py builds`, guest part: the all-refused case checks the box's
  words ("mismatch") and that it comes no earlier than 4.5 s after the last
  request (measured 4.9 s); a refusal naming the host's game from another
  address, and the host's refusal naming another game's address, each alone
  half a second late, then the accept (each must be ignored); Fable's
  `dupdeny_late` four times with a host of the **last** pair answering each
  request after 1 s: the first refusal again 0 ms and 50 ms after the
  second request was heard (taken as its answer: alpha asks ahead of the
  host's answers, every pair once, and is let in), and 150 ms and 180 ms
  after the first refusal went out (on this machine 0.1 to 0.27 s before the
  retry was heard, the lobby updating every 150 to 200 ms in the test
  client: such a refusal answers nothing, so no request may be heard before
  the host's answer to the one before; the check applies only when the
  refusal really was sent more than 60 ms before the retry was heard). The
  Generals pairs follow B (the Steam and EA app hosts of the older cases are
  asked with retail's INI CRC).
- `native_ini_retail_crc` (new ctest, links the Zero Hour engine, which has
  the shadowed reader too): `nativeINIRetailLineText` on fixed lines, each
  detail alone (tab, `\v`, `\f`, CR as spaces; other control characters
  and DEL kept; NUL ends the line; bytes above 127 kept; the comment cut
  without a trailing space; the newline as one space and the end of the
  line; the last line without a newline); fixed files through `INI::load`
  against CRCs of lines written out by hand (a comment longer than 1028
  bytes split where both readers split it, 1028 bytes and a newline, CR LF,
  a NUL inside a value, a file loaded with another Xfer in between); 400
  random files through `INI::load` and 100000 in memory against the
  original Generals reader, copied verbatim from 9be5485a4^ as the oracle
  (its file read and VC6's `isspace` of a signed char replaced), also
  checking that each merged-reader piece starts where the original's line
  does. Its `findINIBlockParse` takes every block name with a parser that
  reads nothing, so any bytes load and every line reaches the CRC; the
  reader's own assertions (tabs, a full buffer) are counted by a crash
  handler in builds with assertions. A line of 1028 bytes or more with no
  `;` or NUL in it (or 1027 and its newline) has no defined retail value
  (the original's `strlen` runs past its buffer, into `m_seps`): left out of
  the random files; natively the 1028 bytes are the line.

**D. The duplicate-deny threshold** (52b's record corrected in place).
52b said a duplicate counts only when delayed by more than about 400 ms
after the next request went out, and that a build is then skipped. Fable
measured otherwise: a refusal taken in from the lobby update after the one
that sent the retry counts as the retry's answer, so a duplicate arriving
from about 0 to 200 ms after the retry left (as soon as it is on the wire)
counts, and nothing is skipped: the guest asks the next pair early and, at
the end of the list, gave up (A). `builds` now shows both sides: a
duplicate sent once the retry is on the wire counts; one sent before it
left does not.

**E. Known risk: retail Generals 1.08 games may go out of sync.** All six
Generals 1.08 recordings of `GeneralsReplays` go out of sync with this
source at their first mismatch, frames 2832 to 7512
(`Tests/Native/retail_windows_replays_generals.txt`), natively and in the
VC6 build of this source alike (equal since batch 47); the cause is open
(it needs the retail executable or Windows' `msvcrt.dll`, "Suggested next
steps", 2). So a native Generals client that joins or hosts a real retail
1.08 game, now possible with retail's INI CRC (52b, B), may part from it
mid-game, and the warning in the lobby ("…running a different build
(Windows, retail 1.08)…") is the only guard. Zero Hour's ten 1.04
recordings mismatch too (frames 112 to 9726,
`retail_windows_replays_zh.txt`, also equal to the VC6 build's; withdrawn in batch
54: that was Wine): the same
risk against retail Zero Hour 1.04, whose CD build's CRC a native host has
let in with a warning since batch 52.

**F. Mutants** (-O2; scratch scripts: each mutant compiled with the
object's own command and linked into a copy of the engine or the test, the
tree untouched).
- `builds`, 9 mutants of `NativeLANBuild.cpp` (12 runs over the two games): the answer window at
  `s_cycle + 1` (killed in both games: the 180 ms case in Zero Hour, the
  150 ms in Generals, and the at-once case in both in a second run; the
  fixed 150/180 ms offsets land before or after the window depending on the
  frame's phase, hence the third case) and at `+ 3`; the deny's sender test
  alone off, its game-address test alone off (each killed by its new case);
  52b's end at the refusal that uses up the list (killed in both games: the
  all-refused case comes too early, and the 0 ms duplicate strands the guest
  as Fable found); the time limit saying "timed out"; Generals' 52b list
  (eight pairs) and a list without the VC6 pair: all killed. Survivor:
  `refused-kept` (the all-refused flag not cleared by a new request): it is
  cleared at the time limit, a final refusal and a join as well; only a guest
  that leaves the lobby during the 5 s wait (the lobby resets its pending
  action) and then joins a host that never answers would see "mismatch"
  instead of "timed out". Kept as defence; not tested.
- `native_ini_retail_crc`, 18 mutants of the reader (`NativeINIRetailCRC.cpp`
  and the shadowed `INI::readLine`): tab, `\v`, `\f`, CR each kept; every
  control character made a space; NUL not ending the line; bytes above 127
  made spaces; the comment kept; the newline dropped, kept as `\n`, or not
  ending the line; a space added at the end of the file; the length capped
  at 1027; any Xfer taken; the line's start or length off by one in the
  patch; the merged reader's line CRC'd instead: 17 killed. Survivor:
  `isspace(c)` of the signed char in place of the four characters, the same
  in glibc's C locale (a negative char is no space there; the test runs in
  the C locale, the engine sets no other).

**G. Live check against the VC6 build under Wine** (the VC6 build of this
branch's code, `g_generals` in the `zerohour-build` image, the declared
dependencies fetched by CMake; the -O2 engine; `lan_test.py generals ENGINE
OUT windows exe=VC6 host=windows`, which now notes the pairs asked): the VC6
host refused alpha's own executable CRC (7F80442F, this tree's), alpha asked
again as the CD's with this INI CRC (FCD27C0E/98FA8CC7), was let in, told
the game it runs Linux; in sync to frame 1977; the VC6 client's 4 lobby
messages carry up to 263 nonzero bytes past their fields, the native
client's 12 none. PASS.

**H. Results** at 1cdf0e5e6 (the matrices), edb7c8c21 (the one test run
again), 0 skips in every tree (trees with batch 51's options, the default
tree with the foundation tests only):
- `ctest_matrix.sh -j 4`: -O2 with `--long` 324 of 324 (94 min); the
  default tree 112 of 112; Clang ASan/UBSan 298 of 299 (82 min): the one
  failure was `native_ini_retail_crc` itself passing (52 checks, 0 failed)
  while its failure pattern "FAIL" matched the engine log's "ASSERTION
  FAILURE" lines (the reader's own tab and full-buffer assertions, 1110 of
  them, which the test meets on purpose). Fixed in edb7c8c21 (the pattern
  is "FAIL " and "FAILED"); the test alone then passes in all three trees
  (the matrix was not run again for that one property). One test more than
  52b in each tree: `native_ini_retail_crc`. Under ASan `builds` passes in
  both games (Zero Hour 286 s, Generals 308 s).
- `builds` alone before the matrices (-O2): both pass, Zero Hour 257 s,
  Generals 280 s (about 40 s longer each than 52b's: the new cases);
  `native_ini_retail_crc` 1 s (52 checks; 400 random files loaded, 100000
  in memory, about 826000 lines).
- Windows text (`windows_epp_upstream.py pair`, fresh MinGW i686 trees of
  the branch and of a `git archive` of 20b090624, dependencies fetched into
  each tree): release 2014 of 2014 the same; debug 2012 the same and
  Path.cpp in both games by `__LINE__` (656 vs 655), as expected.

**Not done, not shown**
- A real retail Generals 1.08 or Steam/EA app executable against a native
  client: by wire and by the VC6 build only (as 52b).
- The duplicate cases are timed from outside: on another machine (another
  frame rate) the 150/180 ms duplicates may fall after the retry left (then
  the "answers nothing" check does not apply, it is skipped, not failed); the
  at-once case adapts to the measured reaction.
- A guest that leaves the lobby during the 5 s wait (F, `refused-kept`).
- The host side still accepts Steam's or the EA app's executable CRC with
  this source's INI CRC in Generals (a pair B says no build has): harmless,
  left as it was.
## Batch 53: macOS arm64 (2026-12-31)

Branch `t3/macos-arm64-port` from `port/64bit-review-fixes` at fcf5c26d5.
The first build on a Mac, and the first run on a real arm64 machine: an
Apple M3 Pro (11 cores, 36 GB), macOS 15.8.3, Apple clang 17.0.0
(clang-1700.4.4.1), the retail games read from `~/Games`. Homebrew: cmake
4.5.1, ninja 1.13.2, sdl3 3.4.22, openal-soft 1.25.2 (the only package
installed for this), mpg123 1.33.7, ffmpeg 9.1.

**A. The key check: the 16 Windows replays give VC6's CRCs.**
`native_retail_{zh,generals}_windows_replays` pass at -O2, all 7849 checks
equal to the pins, on real arm64 hardware, compiled by Apple Clang, with
Apple's libm. The simulation does reach the system's libm: the float math
goes through the C library's double functions rounded to float
(`RTS_VC6_EMULATION`), so an Apple libm result that differs from glibc's in
a double's last place shows only where the rounding to float falls the other
way. In these 16 replays it never does; nothing proves that it cannot in
another game. No pin or reference value was changed.

**B. The build.** Presets `macos-arm64-release` (-O2, both games, SDL3,
OpenAL Soft, OpenGL, FFmpeg) and `macos-arm64-asan` (Apple's ASan and UBSan,
assertions; no LeakSanitizer there). Needed: Apple's linker has no
`--start-group`, `--wrap` or version script (`w3d_display.cmake`,
`engine_tests.cmake`: the tests that wrap a call define it themselves;
`native_client_{zh,generals}_exports`, about ELF, are not registered); no
`pthread_barrier` (one in the test); a forward-compatible GL context; C++20 for the
tests with libc++; GameSpy's `gsdebug.c` in debug builds (`cmake/gamespy.cmake`).

**C. Port bugs found and fixed**
1. `gimex.h` (EAC's compression headers) took `__APPLE__` for a big-endian
   PowerPC: sizes of RefPack, BTree and Huffman data were read and written
   byte-swapped. The first compressed file crashed; a transferred map would
   have been unreadable on another machine.
2. `base64.cpp` asked `#ifdef BIG_ENDIAN`, which the C libraries define as a
   value on every machine: it encoded as on a big-endian one. By reading
   glibc's headers the same on Linux; only WWLib's `ini.cpp` uses it. New
   check in `native_wwlib_64bit` (passes on Linux: I).
3. Generals' `GameStateMap` destructor used `TheGameState` after it was
   deleted (Zero Hour's was fixed in an early batch); found by Apple's
   UBSan. Why the Linux Clang tree never reported it was not looked into.
4. `NativeSocket.cpp`: Darwin's `MSG_PEEK` leaves a socket's pending error
   in place, so an ICMP error came back at every look; the broadcast
   receiver is held to its network by `IP_BOUND_IF` (Linux:
   `SO_BINDTODEVICE`). Only run on loopback.
5. `FatalSignal.cpp`: the backtrace and registers on Darwin; macOS names no
   sender for a raised SIGFPE or SIGTRAP.
6. `GLDevice.cpp`: Apple's linker warns of every vertex output that a
   fragment shader leaves unread; counted as shader errors before.
7. User data: `$XDG_DATA_HOME` when set, else `~/Library/Application Support`.
8. `FatalSignal.cpp`: Darwin gives a raised SIGSEGV a fault's code, so the
   handler returned to let the fault repeat and the client ran on after
   reporting a fatal signal. On macOS the signal is always raised again (new
   case `raised-segv`, all platforms).

**D. The tests on a Mac.** SDL's offscreen driver has no OpenGL there (no
EGL) and there is no llvmpipe, so the tests' windows are hidden Cocoa ones on
the machine's GPU (`macos_test_windows.h`; nothing appears on the screen).
- Mouse events are in window units, two pixels each on a Retina display: the
  drivers convert (`windowUnits`).
- The reference grids were recorded at llvmpipe's detail level, Low; a GPU
  gets High. The tests name a software renderer to the detail choice
  (`detailRenderer`); the client itself gets High on the M3.
- `render_backend_gl.cpp` has tolerances of its own for Apple's renderer
  (`kAppleTolerances`; llvmpipe's are unchanged). Two differences are the
  driver's: a 16-bit target is blended at a higher precision than it stores,
  and `GL_MIRROR_CLAMP_TO_EDGE` is missing, so MIRRORONCE falls back to
  MIRROR (in the game too).
- The films' sound: FFmpeg's decoders are not bit-exact between machines, so
  arm64 macOS has its own table, `retail_movies_audio_macos_arm64.tsv`, made
  with the `ffmpeg` program and not with the test. Linux's is unchanged.
- `sandbox-exec` (`Tests/Native/tools/macos_sandbox.sh`) takes bubblewrap's
  part for the launcher and, by hand, for the whole run of ctest: writes only
  below one directory, no network but loopback.

**E. Results** (sandboxed, `HOME`, `XDG_*` and `TMPDIR` in the build tree;
the installs' listings equal before and after)
- -O2 (`macos-arm64-release`), all 323 tests: **273 passed, 50 skipped, 0
  failed**. Put together from parts at -j2 each, at most 4 jobs at once: 151
  without retail data (146 passed, 5 skipped), 153 with it (110, 43), 17
  `long` (15, 2) and the 2 `display` ones. The long ones ran before C3 and
  C8 were fixed; Generals' replays again after C3.
- Skipped: 32 LAN tests (Linux network namespaces); 13 display-mode tests
  (SDL's offscreen display, no OpenGL there); `native_headless_isolation`
  and `native_x87_compare_replay_script` (bubblewrap);
  `native_render_backend_d3d8_values` and `native_d3d8_shim_values` (MinGW);
  `native_display_window_offscreen` (as the display-mode ones). Not
  registered: the client export tests (B) and those that need the Liberation
  fonts. Inside passing tests: the trap-trace and refault cases of
  `native_fatal_signal`, run d of `w3d_match_deterministic`, a memory limit
  case of `native_render_backend` (no RLIMIT_AS).
- ASan and UBSan (`macos-arm64-asan`): the 151 without retail data 146
  passed, 5 skipped (the same); 35 chosen retail tests (init, skirmish,
  replay, saves, damaged files, coverage, W3D frame, menu, match, campaign
  and movie of both games) 35 passed. The rest was not run there.
- The first runs' failures, all explained and fixed in the tests or the port,
  are in the commits' messages.

**F. The clients.** Both games through `native_client.sh` in a real window
(1280 x 960 pixels, 700 frames, `--audio openal`, volumes 0): the main menu
over the shell map, "GL Apple M3 Pro; audio OpenAL Soft", exit 0, the
install unchanged. Then a skirmish in a visible window for each, played by
the tests' driver through the menus (USA against China, 1800 logic frames: a
power plant built, a dozer trained and moved, the score screen, back to the
setup). Nobody listened to the sound or played by hand.

**G. LAN with the Linux machine:** planned, not run:
`docs/lan-mac-linux-test.md`.

**H. What was to be checked on Linux**: done, see I. Shared files of the
Windows build touched: `gimex.h`, `base64.cpp` (both `#if` lines only), both
`GlobalData.cpp` and Generals' `GameStateMap.cpp` (native branches, line
counts kept), `endian_compat.h`, `wchar_compat.h`, `StdLocalFileSystem.cpp`.

**I. The same code on Linux x86-64** (2026-12-31, branch
`t3/macos-arm64-linux-check` from 5b3fab24b; GCC and Clang, glibc, llvmpipe).
Nothing of the port had to be changed; two test checks were made exact again.
- Windows text (`windows_epp_upstream.py pair`, fresh MinGW i686 trees of
  5b3fab24b and of a `git archive` of 20b090624): release 2014 of 2014 the
  same; debug 2012 the same and Path.cpp in both games by `__LINE__` (656 vs
  655), as before.
- `ctest_matrix.sh -j 4`, 0 skips in every tree, the counts of 52c: -O2 with
  `--long` 324 of 324 (100 min); the default tree 112 of 112 (4 min); Clang
  ASan/UBSan 299 of 299 (88 min). No test was added by batch 53: its new
  checks (base64, `raised-segv`) are in existing tests, and the tests it does
  not register are left out on macOS only.
- The Linux tests are as strict as before, by three comparisons with
  fcf5c26d5: (1) the generated `CTestTestfile.cmake` of the three trees (each
  test's command, timeout, environment, skip code and failure pattern): one
  line differs, the first fix below. (2) The preprocessed text of the 2476
  units of the Clang tree (`windows_epp_upstream.py pair` on two Linux trees):
  2181 the same, 247 Windows-only ones that preprocess in neither tree, 48
  differ (18 of 8 port files, the rest tests), each read: `windowUnits`
  divides by a density that is 1 on SDL's offscreen driver, the
  `macosTestWindows` branch is constant false, no tolerance, sandbox or skip
  changed. (3) The scripts' diffs, read: macOS's cases stand behind `uname`.
  `render_backend_gl` is stricter (every image compared after a bad one).
  Apple's tolerances go by the renderer's name: Mesa on an Apple machine under
  Linux would get them too, with `--any-driver` only (llvmpipe otherwise).
- Fixed (tests only): `native_d3d8_shim_inject_fresh_skip`'s pattern let any
  text stand after "no /proc/self/exe,": now each platform's own message;
  `raised-segv` checked only "si_code " on Linux too: now the whole line
  (-6, SI_TKILL, raised by the process itself), macOS keeps the prefix.
- What of the port changed on Linux: the base64 packet order (C2; it encodes
  RFC 4648's text now, "Many" as TWFueQ==), and Generals' `GameStateMap`
  destructor without the deleted `TheGameState` (C3). The rest compiles to
  the same behaviour.
- **To be run again on a Mac** (for the two test changes, not built there):
  `native_d3d8_shim_inject_fresh_skip` and `native_fatal_signal`.

**Not done, not shown**
- LAN: the tests need Linux's network namespaces and skip; no two native
  clients have met on a Mac, not even on loopback.
- Full screen and display changes: those tests need the offscreen driver and
  skip. The two `display` tests (a plain window) pass.
- No keyboard, mouse or ear: input is SDL events.
- No x86-64 Mac, no universal build, no app bundle or package. Homebrew's
  libraries tie the build to this macOS version.
- `GlobalMemoryStatus` answers zeros on macOS (logs only).
- TSan was not built on the Mac: weak memory ordering is exercised only by
  the tests' passing.

## Batch 53b: review fixes for batch 53 (2026-12-31)

Branch `t3/fix-53-reviews` from `t3/macos-arm64-port` at 5b3fab24b, rebased
on `t3/macos-arm64-linux-check` (batch 53 on Linux) at 077d91248.
Done on Linux x86-64; **nothing of it has run on a Mac yet** (I below).

**A. One sine, cosine and arc tangent on every platform** (high). Batch 53's
replays agreed on the Mac although the simulation called the system's libm:
most sites round the double to a float, but a dozen sites use it unrounded
(`Lib/VC6Expr.h`), and there one bit is another game.
- *Measured first.* The reviews' probe (every finite float, hashed by
  binade; four distributions of 2^31 pairs for atan2) on glibc 2.44 against
  its tables from macOS 15.8:

  | | floats that differ | doubles that differ |
  |---|---|---|
  | sin | 0 | 2.2% of a sample; 282 of 510 binades |
  | cos | 0 | 2.0%; 278 |
  | tan | 0 | 35%; 310 |
  | atan | 0 | 2.9%; 70 |
  | atan2 | 0 | 0.13 to 0.63% by distribution |

  So a match between a Mac and a Linux machine had been a matter of time.
  Two Linux machines too: glibc picks a variant by the CPU, and its FMA and
  other variants part in 35 sines, 26 cosines and 10 atan2s of the same
  sample. GCC also makes one `sincos` of a pair, Apple Clang
  `__sincos_stret`.
- *Chosen:* `Lib/VC6Trig.h`, the x87's `fsin`, `fcos`, `fptan` and `fpatan` in
  plain double arithmetic (fdlibm's polynomials, the x87's own reduction with
  pi cut to 66 bits, one rounding to the float). Against the CPU's x87 (an
  AMD Zen 5) on 394 million floats of 2^-27 to 2^20 and 268 million pairs,
  the values VC6 has:

  | | floats off | doubles off by more than 1 unit | worst |
  |---|---|---|---|
  | glibc | 4 sines, 1 cosine | 29 million | 5e7 units, near multiples of pi/2 |
  | GameMath (`gm_sin`...) | the same 5 | as glibc | the same |
  | VC6Trig.h | 0 | 0 | 0.86 units (the double nearest a 64-bit value: 0.5) |

  A C library's sine is the true one; the x87's is that of an angle reduced
  with a shorter pi. GameMath, already a dependency, would have given equal
  bits everywhere, but not VC6's.
- *Where:* every use in `VC6Expr.h`, 19 patches of the unrounded sites,
  `wwmath.h`'s Sin, Cos, Tan, Atan, Atan2, Acos, Asin and their float forms
  (acos and asin: `VC6CrtMath.h`'s, as `ACos` and `ASin` already),
  its lookup tables, and `Lib/Trig.cpp` (patches `wwmath-trig-*`,
  `wwmath-tables-*`, `trig-x87-*`). Native shadows only.
- *StealthUpdate's float tie* (sin(9830.3984375f): the x87 beb1fa5d, every
  C library beb1fa5e) goes with it: a double that lands on the middle of two
  floats is moved to the exact value's side. Shown against VC6's bytes:
  `cl /O2` makes the bare `fsin` of `(float)sin((double)x)`, and those bytes
  run on this CPU give VC6Trig.h's float at both ties and at pi. (It only
  sets an opacity.)
- *What else the logic can reach:* nothing of libm. The objects of the
  headless engines that import a function whose last bits are open are
  Drawable (wobble), FXList, ParticleSys, ProcessAnimateWindow, Statistics
  (the sound volume's log), TerrainVisual (the drawn waves; the logic's
  height map is another) and wwmath's unused `vp.cpp`; Pow, ACos and ASin are
  `VC6CrtMath.h`'s; sqrt, floor, fmod, ldexp are exact by IEEE-754. Tried as
  well: all 16 replays with a preloaded library that skews every such result by
  0.1% give the pinned CRCs.
- *Tests:* `native_no_host_trig` (both games, and `_w3d` for the renderer and
  the device layer: nm over the libraries against a list of allowed client
  objects; with a self-test), `native_vc6_trig` (2.3 million results hashed to
  one value; also compiled at -O0 and -O3; on x86 against the CPU's x87),
  `native_vc6_trig_callers` (WWMath's and Trig.cpp's functions return them).
- *Speed:* sin 10.7 ns (glibc 12.7), cos 10.8 (11.7), atan2 15.0 (15.3) with
  GCC; about the same with Clang. The headless engine on two replays (user time, three runs each, in turn with
  5b3fab24b's): 6.6 s against 6.8 s, and 16.7 against 16.6: no difference beyond the noise.

**B. A late accept of another host** (medium). `handleJoinAccept` took any
`JOIN_ACCEPT` for this machine while a join was pending: host A's, after its
join was given up, completed or ended the join to B. Now sender and game
address must be the asked host's (`nativeLANJoinAnswered`,
`lanapihandlers-join-answered`); an accept of an earlier request to the same
host still counts. LAN test `builds` (both games) has four such accepts (A
listed, A gone, each check alone) and the host's own behind its refusal.
Upstream's bug: NET-13.

**C. macOS's broadcast receiver** (medium). `IP_BOUND_IF` alone let a wildcard
socket take unicasts and what other interfaces brought. It now asks for
`IP_RECVIF` and `IP_RECVDSTADDR` and drops what is not a broadcast on its
interface, in the arrival-order look too, where the unwanted one would have
stood in front (the network's own broadcast address, x.y.z.255, counts as one:
BSD kernels may send to it instead of 255.255.255.255; then Linux's receiver,
bound to 255.255.255.255, would not hear a Mac, which only a run with two machines can show); a failing `setsockopt` closes the receiver (the lobby says
so). `NativeSocket::isBroadcastFor` decides; `native_udp_loopback` checks it and,
through Linux's `IP_PKTINFO`, the filter on `lo`.

**D. The test tools** (medium and low)
- `macos_sandbox.sh`'s probe wrote and removed a file named after its process
  ID beside the writable directory: now in a private `mktemp -d`, and only what
  it made goes (`native_macos_sandbox_script`, with stand-ins for
  `sandbox-exec`; the old script fails it).
- Loops fed by here-documents ran zero times under the sandbox (the shell
  makes a temporary file for one where it may not write) and passed: `retail_crc_pins.sh`,
  `retail_guard.sh`, `retail_coverage.sh` read from pipes and fail when nothing
  ran; `native_retail_guard` fails on a here-document in a test script.
- `ctest_matrix.sh` on macOS runs each tree in the sandbox itself (HOME and
  TMPDIR in TREE/matrix-home), or refuses.
- Apple's GPU tolerances and the missing MIRRORONCE apply on macOS only, no
  longer to every renderer named Apple (Mesa's on Asahi Linux).
  A1R5G5B5's allowance (any colour, 170 pixels) is held to the quad that
  blends with the target's alpha, 64 pixels, colours within 165;
  `testDestAlphaPatch` checks the quad on every platform.
- `save_file.cpp`'s `fcntl` reads its third argument by the command's type.
- Tests that see a revert in release trees: `GameStateMap`'s destructor
  (`native_gamestatemap_teardown` reads the source: the call through the deleted
  object reads nothing of it, so only UBSan notices it run) and the filter of
  macOS's program log (`programLogMatters`, in `native_render_backend_gl`).

**E. The LAN plan** (`docs/lan-mac-linux-test.md`): its replay check named a
command that does not work. Now `retail.sh ... replay-file` with absolute
paths, `--maps` for a user map, both recordings saved after each match (the
next overwrites them); a difference shows that the sides differ, not why.

**F. Results** (Linux x86-64, Ryzen 9 9950X3D)
- `ctest_matrix.sh -j 4`, 0 skips in each: -O2 `--long` 335 of 335 (103 min),
  default 120 of 120 (4 min), Clang ASan/UBSan 310 of 310 (91 min). In the first run
  of the last two `native_no_host_trig` and its self-test failed, the list's fault: a
  build without an optimizer, or with RTS_DEBUG, has calls that -O2 folds or
  leaves out (`SimulationMathCrc`, which nothing calls; `Transport`'s simulated latency;
  a constant in `BaseHeightMap`). "OBJECT?" in the list now says "in some
  builds"; after that the default tree ran again as a whole, in the Clang tree
  the `no_host_trig` tests only.
- The 16 Windows replays: VC6's pins at every one of the 7849 checks, no pin
  changed. The same on arm64 (cross-built, GCC 15.2, qemu-user): all 16 pass; there
  `native_vc6_trig` (also at -O0 and -O3) and `_callers` give the committed hashes, and
  `no_host_trig.sh` the same list.
- Mutants: each half of B's check removed fails its own case of `builds`, the
  whole patch removed enters A's game or shows "Unknown error"; three of A's
  `wwmath.h` patches undone fail `native_vc6_trig_callers`.

**G. The Windows text check** against 20b090624: release 2014 the same; debug
2012 the same and the two known Path.cpp ones.

**H. Not done, not shown**
- *A desync lead, not fixed:* `PartitionSolver::solve` (both games; scripts that
  load a team into transports) sorts units and transports by size with
  `std::sort`. Units of one size, the common case, come out in an order the
  library chooses: libc++ (macOS) and libstdc++ may differ, for more units
  than their insertion sorts take, and VC6's STLport may differ from both. Read in the
  source, not run (no libc++ here).
- An Intel CPU's `fsin` was not measured (Intel and AMD may differ in the last of
  64 bits); `native_vc6_trig` compares with the CPU it runs on and names any
  float that differs.
- `Cosh`, `Sinh`, `Exp`, `Log` of `wwmath.h` still call the C library: nothing
  in the engine uses them in the logic, and `native_no_host_trig` fails when that
  changes.
- LAN test `builds` failed once in five runs under a full machine at batch 52c's
  "the first refusal again 280 ms after the first refusal" (a matter of 60 ms);
  not looked into.

**I. To rerun on the Mac** (nothing above ran there; `native_vc6_trig` is the
first to look at: the same hash, or the match with Linux is off):

    cmake --preset macos-arm64-release
    cmake --build build/macos-arm64-release --target native_tests -j8
    ctest --test-dir build/macos-arm64-release -R 'native_(vc6_trig|no_host_trig|udp_loopback|macos_sandbox_script|gamestatemap_teardown|save_file|retail_guard|ctest_matrix_script|shadow|d3d8_shim_inject_fresh_skip|fatal_signal|render_backend_gl)' --output-on-failure
    sh Tests/Native/ctest_matrix.sh -j 4 --long build/macos-arm64-release

(`native_d3d8_shim_inject_fresh_skip` and `native_fatal_signal` for the check
of batch 53 on Linux, which made both stricter: "Batch 53", I.) The last one
runs itself in the sandbox and holds the replays, the GL tests
with the narrowed A1R5G5B5 tolerance (its bound comes from the software device, not
from a Mac: if `render_backend_gl` prints pixels beyond it, look there first)
and the loops of D that ran zero times before. Then the ASan tree
(`macos-arm64-asan`), and the LAN plan (E).


## Batch 54: real Windows, not Wine, is the reference; all 16 recordings play clean (2026-12-31)

Branch `t3/match-real-windows` from `t3/fix-53b-reviews` at 98a0ad0ac (batch 53c's
code; its own record was not committed yet). **Interrupted; G says what is not done.** The VC6 build of this
source plays all 16 `GeneralsReplays` recordings to the end on a real Windows
11, every recorded CRC equal, and under Wine none. Batches 44 to 53 took the
VC6 build under Wine for "VC6" and brought the native builds to its CRCs. Now
the native builds give real Windows' CRCs, which are the recordings' own: **0
mismatches in 7849 checks, both games, to the end of each recording.**

**A. The cause: `acos`, `asin` and `pow` of `MSVCRT.DLL`.** The VC6 game imports
`_CIacos`, `_CIasin` and `_CIpow` from the system's DLL and calls them with the
x87 at 24-bit precision. Windows computes them with the x87's own instructions
in that mode, Wine with musl's C code compiled for the x87. The same program
(`Tests/Native/tools/vc6_crt_probe.c`, built by VC6) run in both, share of the
arguments whose *float* differs:

| function | arguments | another float under Wine |
| --- | --- | --- |
| acos | 400,000 floats of -1..1 | 5.0% |
| asin | the same | 13.2% |
| pow(x, 2) | 200,000 | 85.9% |
| pow | 200,000 pairs in the game's range | 80.5% |
| pow, results to 2^+-1000 | 50,000 | 20.8% |
| floor, ceil, fmod, (long) | | 0 (but fmod(x, infinity) and fmod(-0, y), client only) |

- The control: the same two executables, 19 recordings (the 16 and the three v4 ones)
  on Windows 7879 of 7879 checks equal, under Wine (11.23) 1946, each of the 16 parting at
  its frame of D's first column.
- With only these three functions exchanged, the native builds went from
  mismatches at frames 2832-9726 to 10 of 16 recordings clean; the other six
  had their first mismatch thousands of frames later, from C.
- The control word is 027F at the start and 007F in the game on both. The CPU
  dispatch in D3DX8 was not measured alone: the VC6 build and the native ones
  (which have the C paths) agree at every check.

**B. What Windows computes** (by black box, on inputs and results; no Microsoft
code was read, copied or committed). `VC6CrtMath.h`'s header has the formulas:

    acos(x)    fpatan(sqrt((1 + x) * (1 - x)), x)
    asin(x)    fpatan(x, sqrt((1 + x) * (1 - x)))
    pow(x, y)  l = fyl2x(|x|, y), k = nearest integer, (f2xm1(l - k) + 1) * 2^k

- Sums, product and root at 24 bits, the transcendental instructions at 64. The
  arcs come back in st(0) rounded to a *double* (Wine leaves a float there), so a
  stored float is rounded twice; pow's result has 24 bits.
- *Does it depend on the CPU?* Not that we can see: with every 64-bit
  intermediate moved by 4 units of its last place either way, no float result
  of the 2^31 arcs and 2^31 squares changes, apart from exact powers of two, where
  an exact result was moved off itself. An Intel CPU was not measured.
- *On the Windows version?* One was measured (Windows 11 10.0.26200, `msvcrt.dll`
  7.0.26100). But the recordings come from other people's machines, by the retail
  executables (their headers: built 10 March and 10 November 2005, recorded in March 2007
  and from September 2024 to July 2026), and play clean: whatever Windows and CPUs those
  were gave the same results where the games asked.
- *Implemented* in `Lib/VC6CrtMath.h` in double arithmetic and `fma`, no 80-bit
  type, no libm: the same bits with GCC and Clang, x86-64 and arm64 (G).
  `VC6CrtMathData.h` (musl's tables) is gone. `native_vc6_crt_math` holds it to
  hashes and values from the real Windows (`Data/vc6_crt_windows.txt`, 1062
  lines), `native_vc6_crt_math_full` (long) every float.

**C. Four places where the unrounded result counts.** VC6 keeps `ACos`'s
result in the register across some inlined calls. Wine's was a float already, so
nothing showed. All 61 objects of both games that call acos, asin or `toAngle`
were read; four use the double:
- the particle uplink cannon's turn and the neutron missile's turn limit;
- `StructureToppleUpdate::doToppleDoneStuff`, the heading of a toppled
  building: the Golden replay's last mismatch (frame 57533, a tower; the find
  by per-frame word dumps on Windows against native ones);
- `BridgeBehavior::createScaffolding`'s second angle.

All four are native shadows, pinned in `native_shadow_vc6_sites` against VC6's own
bytes. `Fast_Slerp` (`quat.cpp`) has one too, used for drawables only: left.

**D. Per recording, the first mismatch** (check frame; "before" is batches 47 to
53, equal to VC6 under Wine):

| recording | before | after A | now |
| --- | --- | --- | --- |
| ZH 00-03-45 | 3812 | 18210 | none, 208 checks |
| ZH 00-31-22 | 8312 | none | none, 554 |
| ZH 00-41-30 | 3312 | 17510 | none, 370 |
| ZH 05-01-50 | 6212 | 17310 | none, 197 |
| ZH 11-25-57 (Kana) | 112 | none | none, 78 |
| ZH 12-11-35 | 4812 | none | none, 991 |
| ZH 15-07-24 | 4212 | 20910 | none, 855 |
| ZH 18-13-02 | 4512 | 30010 | none, 360 |
| ZH 366648 | 3613 | none | none, 134 |
| ZH Golden | 9726 | 57533 | none, 1766 |
| Generals 10-54-36 | 7512 | 29210 | none, 566 |
| Generals 15-00-59 | 5312 | none | none, 183 |
| Generals 20_17_41 | 6433 | none | none, 352 |
| Generals 20-49-07 | 3632 | none | none, 363 |
| Generals 20_51_02 | 2832 | none | none, 256 |
| Generals CW_050307 | 5612 | none | none, 616 |

**E. The tests hold the recordings themselves now.**
- `retail_windows_replays.sh` no longer plays on past a mismatch: every check
  must be the recording's own CRC and the pinned one, and the recording must end.
  The pins (`retail_windows_replays_<game>_checks.txt`) are written from the
  logs of real Windows. The first-mismatch baselines and the frame 0/100/200
  pins are gone with what they stood in for.
- `retail_engines_agree.sh` asks a clean playback of both engines.
- The two LAN recordings (`Data/lan_match_*.rep`, batch 49) held CRCs that native
  clients computed the way Wine does: four checks of 180 and of 173 are others on
  Windows (the games come together again after each). Those messages now hold
  what Windows computes for the same commands, and the VC6 build on Windows
  plays both clean. The far-orders, flatten and v4 recordings needed nothing.
- `Tests/Native/tools/vc6_windows_replays.ps1` plays the recordings with the VC6
  build on Windows, `vc6_replays_check.py` judges the logs.

**F. What older batches concluded, corrected**
- "The community source built by VC6 is not the retail executable, full replays
  need the retail exe or Windows' msvcrt.dll" (44), "both mismatch at the same
  check of each replay" (47 to 53): only under Wine. This source is in step with
  retail 1.08 and 1.04 on all 16 recordings.
- "The CRCs equal VC6's at 7849 checks" (47b to 53c) meant Wine's. The fixes those batches
  made to reach them were in VC6's own code (order of sums, reciprocals, x87
  registers, NaN compares, sort order), not in the DLL, and all still hold:
  without them the recordings do not play clean.
- *The risk of batch 52c, E* (a game with a retail executable parts mid-game,
  natively and with this source's VC6 build): withdrawn. What it rested on was
  Wine.
- *New, the other way round:* a Windows build run **under Wine or Proton with
  Wine's own `msvcrt.dll`** gets out of step with real Windows players and with the
  native builds, at the frames of the table's first column. That is the state of
  the VC6 build and, by its imports, of the retail game too (not run). A player on
  Linux in a mixed LAN game should use the native client.
- The four reference fixtures of `Tests/Native/Reference/reference.sh` (random
  values, XferCRC, wide characters, quoted-printable) and VC6's `std::sort` hash of batch
  53c (72e14d3c) had been captured under Wine: made again on the real Windows, all the
  same.
- *Zero Hour's maps in Generals* (51c to 51e): the stack address that VC6 reads past
  the end of the file is 0x001AF8F4 on this Windows, in every playback (Wine:
  0x0026F8C0). The head map with its count raised plays with 88 areas and ends while
  loading with 89 (twice; 90 to 130 too): room for between 1,845,446,436
  and 1,866,658,464 bytes of points, where Wine had 1.777 to 1.808 GB. The native limit
  stays at 1,792,000,000 bytes and the native address at 0x0012F900: both differ from
  machine to machine, and no CRC of the three recordings depends on them.
- *What the Wine tools still show* (`vc6_replays.sh`, `vc6_wine_replay.sh`):
  without a Windows machine, that a change of the source leaves the VC6 build's
  simulation alone up to the frames in the first column, and to the end of the
  v4 recordings; and the words behind a CRC. Nothing about acos, asin or pow.

**G. Status: stopped on 2026-12-31 before a reboot; not finished**
- *The -O2 `--long` matrix* (GCC, `build/rel`, built from 99c7f9240; `-j 4`) was stopped
  near its end. Of 346 tests **342 passed, 1 failed, 3 did not finish, 0 skipped**.
  Passed among them: both games' `windows_replays`, `engines_agree` and LAN
  recordings, the v4 maps, `native_vc6_crt_math`, `native_shadow_vc6_sites`.
  - *Failed:* `native_vc6_trig_callers`. It printed no differing function, only the
    whole's hash: a8306491d7ae0bd7, committed b89afca1d1af47e8. The hash covers
    `acos`, `asin` and `pow`, whose values this batch changed. To do: check the new hash
    with Clang and on arm64, then commit it. Not done yet, so the test fails at this tip.
  - *Not finished:* `native_engine_link_check`, `native_retail_generals_w3d_lan_long`,
    `native_vc6_crt_math_full`.
- *Not covered by that run:* the commits after 99c7f9240. They change texts, comments,
  one helper in `VC6CrtMath.h` (`toAngleUnrounded` with the game as a template
  parameter, meant to give the same code) and `native_shadow_vc6_sites`
  (`toangle-generals`; the script passed by hand). The tree must be built again.
- **Still to do:** the rebase onto batch 53c (not committed when this stopped; this
  branch is on 98a0ad0ac), the **Clang ASan/UBSan tree** and the **default tree**
  (neither built nor run), the ASan replays' settings in `gameengine.cmake`
  (`QUARANTINE_OFF`, the expected report of 20_51_02, 15-07-24 left out: chosen on the
  old simulations), the LAN recordings' `--allow-assertion` counts, a replay per
  game on arm64, and the Mac.
- *Done:* the Windows text check against 20b090624, before the last helper
  change (native only): release 2014 the same, debug 2012 and the two known Path.cpp
  ones. `native_vc6_crt_math`'s program on arm64 (GCC, qemu-user) at -O0, -O2 and -O3: Windows' values.
- The VM `gamewin` still has this batch's worktree `C:\src\b54` and scratch `C:\src\b54p`. The
  installs' `generalszh.exe` and `generalsv.exe` are word-dump builds; the ones before
  are in `C:\src\b54p\oldexe`. The v4 maps (`NativeV4 *`) and recordings lie in the account's
  user data. `C:\src\b54\GeneralsReplays` is a junction into the clone: remove it
  with `rmdir` before the worktree.

## What has NOT been verified (be honest about this)

- Anything on a real Linux arm64 machine (macOS arm64 is one since batch
  53): batch 45 built for aarch64 and
  ran the whole matrix under qemu-user on x86-64 (no weak memory ordering,
  no GPU, no timing; see "Batch 45: Linux arm64").
- macOS: built, tested and run on one Apple Silicon Mac in batch 53 ("Batch
  53: macOS arm64" lists what is not: LAN, full screen, real input, x86-64
  Macs, other macOS versions). The CI jobs in
  `.github/workflows/linux-foundation.yml` have never run.
- MSVC builds, a full MinGW link of the plain Windows configuration, the
  Windows builds' interface. The VC6 build has run on a real Windows 11 headless, playing
  recordings (batch 54). Otherwise Windows safety is checked by MinGW i686
  `-fsyntax-only` and `-E -P` comparisons of every unit against the pre-change tree,
  plus reasoning about VC6.
- The retail Windows executables themselves: never run here. What stands for them
  are 16 recordings made with them, which the native builds and the VC6 build on
  Windows play with every CRC equal (batch 54). One Windows version and one
  CPU (AMD) were measured for the C runtime's functions.
- Anything that needs a GPU, a real audio device, real input, a window on
  a screen or a peer on a real network. LAN games have run between clients in
  network namespaces of one machine, and against a VC6 build under Wine there
  (batch 49), never against a retail game or over a real link.
  (The renderer runs natively over the shim's
  software device and, since batch 37, the GL device on llvmpipe in a hidden
  window on SDL's offscreen driver: one retail model compared with the
  software device, one retail map drawn by W3DDisplay and compared with
  its own llvmpipe reference grid since batch 37b, not with the software
  device; NVIDIA and radeonsi run by hand: the model outside llvmpipe's
  tolerances by rounding, the map within 0.3 of the grid). The SDL3 and OpenAL devices (batch 26) ran only
  under SDL's dummy video driver and OpenAL Soft's loopback and null
  backends; no real display, keyboard, mouse, sound card or input method was
  used, the mixed output was never compared with Miles', and no client entry
  point drives them. Since batch 38 the native client (`generalszh-native`,
  `generals-native`) drives SDL3 input and ran on a real Wayland display
  (NVIDIA) to the main menu; still unverified there: real input devices
  and input methods (tests push SDL events), the OS cursor's look, sound
  through a device (OpenAL only with its null backend), movies, full
  screen on a display (batches 43 and 43b ran display modes on SDL's offscreen driver only).
- Saving and loading through the native client's menus on a real display
  with real input devices: batch 48 drives them by SDL events offscreen. A
  VC6 save was loaded natively, and a native one by VC6, by hand under Wine
  (batch 46); none since, and the Challenge campaign's saves were not tried.

## Open items from reviews

- Shared-code hooks for native diagnostics must not add lines to Windows
  units: `__LINE__` reaches Windows debug builds through the memory pools'
  `NEW` and the assertions. Batch 25's `#ifndef _WIN32` blocks did, and its
  release-tree `-E` comparison missed it; the merges replaced them with
  macros on existing lines (empty on Windows). Compare a debug MinGW tree.
- Reviews: batches 12-16 (Astra, Fable), 16, 18 and 20 (findings fixed in
  18, 20 and 21), 21-22 (Fable 5.2, Astra; fixed in batch 23), 23 (Fable 5.2,
  Astra; fixed in batch 24), 26 (Fable 5.2, Astra, on its branch; fixed
  there, d25c9540a..c0996b977), the merges of 25 and 26 with what followed
  them to 07e0d8ee4 (Fable 5.2, Astra; their findings were in batch 25's
  dump and oracle, batch 26's Miles script and table check, and the docs;
  fixed in batch 27), 28 (Fable 5.2; fixed in batch 29). Not reviewed:
  batch 27 (`git log 07e0d8ee4..` up to its docs commit), batch 29
  (`git log 467a4f9eb..` on `t3/renderer-backend-design`), batch 32
  (`git log 06e25d135..`; batch 30 was reviewed by Astra, fixed in 31;
  batch 31 by Fable, fixed in 32), batch 34 (on `t3/native-d3d8-compat-shim`,
  after its merge commit; batch 33 was reviewed by Fable and Astra, fixed
  in 34; batch 34 by Fable and Astra, fixed in 34b), batch 34b
  (`git log 2ef93f43c..336f51e23` on this branch), batch 35b (batch 35 was
  reviewed by Fable 5.2 and Astra, fixed in 35b) and the merge of 35/35b
  (`git log 336f51e23..`); how much of batches 24-26 beyond
  the findings that review read is not recorded here.
- Clang's ASan `strict_init_order` fires before main in every engine-linked
  test (cpudetect.cpp's static `_CPU_Detect_Init` reaching wwstring.cpp's
  `StringClass::m_Mutex`, whose `std::atomic_flag` constructor is not
  constexpr, so Clang initializes it dynamically). Real, pre-existing and
  benign (zeroed storage is a cleared flag), but it makes a Clang strict
  init-order run say nothing about those tests; GCC's passes. A constexpr
  constructor on mutex.h's non-VC6 branch would fix it (shared code; not
  done).
- MilesAudioManager's AudioFileCache keeps `m_eventInfo` pointers that
  reset() can delete (freeEnoughSpaceForSample reads `m_priority` through
  one); fixed in the OpenAL device (batch 26), not in Windows code: an
  upstream fix.
- TSan reports a data race whenever the engine runs over retail data (seen
  in batch 24's runs of the Windows replays in the TSan tree, outside the
  matrix, which runs only the `thread` label there): `TheGameResultsQueue` is
  assigned after its constructor already started the worker thread that
  polls it (GameResultsThread.cpp:227). Upstream code; not fixed.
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
  The headless W3DModelDraw is a port of W3DModelDraw's logic part, not
  shared code: `native_headless_model_draw_upstream` fails when a ported
  W3DModelDraw.cpp function changes upstream.
- Retail-compatible pathfinding reads freed memory in Pathfinder::moveAllies
  (upstream fixes it only without RETAIL_COMPATIBLE_PATHFINDING); ASan reports
  it in one Windows replay, so the Windows replay tests are not run in ASan
  builds.
- `WeaponStore::newOverride` (both games): a map.ini weapon `Override`
  makes a copy of the template that nothing registers or frees, so the
  override has no effect and leaks (LeakSanitizer at the end of a campaign
  run in the ASan trees, batch 46f). The copy shares the original's
  `m_extraBonus` and has the original as its next template, so deleting it
  frees the original. An upstream fix makes the override take effect, which
  changes the game.
- A debug build with a third AI of China or America (`--third-ai`) raises
  retail assertions (`UI_AllCheerSound` player restrictions, a second
  `ChinaCommandCenter` name) outside save and load (batch 46f).
- `BitFlags::toHexString` (non-retail-compatible CRC logging only, not built
  natively in this configuration) still formats with `%I64X`, which glibc does
  not know.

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
`linux-arm64-release`, `linux-arm64-asan`, `linux-arm64-play` and
`linux-arm64-experimental` (batch 45: the -O2 one built by
`cmake/toolchains/linux-aarch64-cross.cmake` and tested under qemu-user,
`scripts/linux-arm64/Dockerfile.cross`), `macos-arm64-release` and
`macos-arm64-asan` (batch 53), `macos-arm64-experimental` and
`macos-x86_64-experimental` (never run), `mingw-w64-i686*`, `vc6*`. The batch
matrix uses those presets with `-DRTS_BUILD_GENERALS=ON
-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON -DRTS_BUILD_RENDER_BACKEND=ON` in
`build/b31-asan`, `b31-clang`, `b31-rel` and `b31-tsan` (`-L thread`), plus
a default-options tree, `build/b31-default`, to show the options off change
nothing (since batch 34b; earlier batches used b14-*/b26-default and
side-branch worktrees). Build them with `cmake --build TREE --target
native_tests` (TSan: `native_thread_tests`): `all` includes Windows-only
libraries and fails natively.

**Skipped tests.** The retail tests skip (exit 77, reported by ctest as
"Skipped", not failed) without the retail installs, without the
`GeneralsReplays` submodule, or without a working bwrap
(`RTS_HEADLESS_ISOLATION=off` runs them with the path guards only), and the
isolation and script tests skip without bwrap. ctest's "100% tests passed, 0
tests failed out of N" does not count skips separately; run the matrix with
`sh Tests/Native/ctest_matrix.sh [-j N] [--long] BUILD_DIR...`, which prints passed,
skipped (named) and failed per tree, and report all three. Tests labelled
`long` (the Windows replays, the fuzz's long run) run only with `--long`
(since batch 32; before, the matrix ran them by default).

**Windows text check.** The "all units identical" check: in a MinGW i686
debug tree and a release tree (here build/b23-mingw and
build/b14-mingw-rel), `python3 -I Tests/Native/tools/windows_epp_hash.py
TREE/compile_commands.json OUT.tsv` at the base commit and at the new one,
then diff the two files: -E -P of every unit, one sha256 each; only
the two WinMain units may differ, by `__TIME__`. The base is the merge of
batch 51, 20b090624 (2014 units; before it, da0d31d68 and 2035), and the two
trees must be configured from it. resources/gitinfo.cpp has to be generated
first (`cmake --build TREE --target check_git`); it holds the commit, so
generate it once and hash both commits against that one file. Check that the
trees' compile_commands.json did not change (a reconfigure after a CMake
change): a unit added or dropped on Windows is a difference too.

From a worktree (batches 39-39b), the preprocessed text holds the source
path (`__FILE__`), so hashes of another checkout cannot be reused: take
the main checkout's MinGW trees' compile commands (with their response
files and rewritten PCH headers), swap the source root once for a `git
archive` snapshot of the base commit and once for the worktree, preprocess
both with `__TIME__` / `__DATE__` fixed and replace the roots before
hashing (the batch's scratch `epp_all.py`; about 7 minutes for both trees
at 3-4 jobs). A native-only edit inside `#ifndef _WIN32` still changes the
Windows text when it adds lines: `__LINE__` after it moves (batch 39b's
WWLib/thread.cpp: same size, another hash in the debug tree); put such an
edit on lines that already exist.

Across an upstream merge the hashes all change; `tools/windows_epp_upstream.py`
compares the differences between the port and upstream before and after it
(batch 51).

Standalone suites: `Tests/Memory`, `Tests/Unicode`, `Tests/LZHL`. Wine
references: `sh Tests/Native/Reference/reference.sh <scratch-dir>` (needs
MinGW i686 and Wine). The x87 reference: configure a MinGW i686 tree with
`-DRTS_REFERENCE_X87=ON`, build `z_generals`, then
`sh Tests/Native/Reference/x87/compare_replay.sh NATIVE_DEBUG_ENGINE generalszh.exe INSTALL GeneralsReplays/GeneralsZH/1.04 REPLAY LAST_FRAME WORK`
(Linux with a bwrap that has `--bind-fd` and allows nesting; everything it
runs writes only in a new WORK/run.XXXXXX, pinned by descriptor, and it
creates that and a probe directory in WORK; its header lists exactly what is
enforced; exit 0 complete agreement, 1 a difference, 3 incomplete, 2 setup
errors or a failed isolation probe). Progress metric for engine porting:
`native_engine_compile_coverage` -> `docs/native-compile-coverage.md`. Link
health: `native_engine_link_check` (a ctest) and `native_engine_link_diagnostic`.

Practical notes: /tmp is a shared 32 GB tmpfs here; full `-E` outputs of both
MinGW trees (about 20 GB) belong on disk (`build/`), not in /tmp. A script
that runs Wine must set HOME (wineboot links the prefix's Documents to
$HOME/Documents). Batches 24-27 ran the whole matrix with HOME and XDG_* in a
scratch directory (`build/b26-runs/env.sh`, batch 27's `build/b27-runs/env.sh`, set them and the installs); the retail tests then need the installs named
(`RTS_RETAIL_ZH_DIR`, `RTS_RETAIL_GENERALS_DIR`), else they look under the
scratch HOME and skip. A Clang -O2 tree (`linux-amd64-release` configured
with clang/clang++, `-DRTS_BUILD_GENERALS=ON`) is in build/b24-clang-rel
(engine targets only), used to check the pinned CRCs.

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

1. Phase 0: finish the headless target (retail data and the device library
   are done; the replay CRC comparison against Windows is open).
2. Phase 1: platform layer, renderer independent: SDL3 window and input,
   an OpenAL Soft or miniaudio audio manager, the FFmpeg video device;
   each tested next to the existing Windows devices first (SDL3 input and
   OpenAL audio follow the Windows devices since batch 26, behind
   `RTS_BUILD_SDL3_DEVICE` / `RTS_BUILD_OPENAL_AUDIO`; no client drives them;
   FFmpeg video waits on the Bink handle blocker).
3. Phase 2: the backend interface (batch 28: `rb::Device` at the D3D8
   device-call level, see renderer-backend-design.md), then the native D3D8
   compatibility header and adapter over it (no Windows text), then the
   first backend (OpenGL 3.3 core).

## Suggested next steps

0. The native client (batch 38, branch `t3/native-interactive-client`,
   reviewed; its fixes batch 38b, merged; batch 39, branch
   `t3/native-skirmish-crash-fixes`, to be reviewed and merged;
   renderer-backend-design.md, section 13, "Next step"): a skirmish played
   by hand on the display (the scripted one runs both games through the
   menus into a match and out), TrueType glyphs behind the shim's GDI calls
   (stb_truetype with the Liberation fonts; the layout is Arial's since
   batch 39, the glyphs still the bitmap font's), the adapter's chipset
   class (the detail level is Low natively), the FFmpeg video player with
   an OpenAL movie stream, OpenAL as the default audio once heard, full
   screen and high-density windows (batch 43: headless-milestone.md; batch 41 did the TrueType glyphs and
   the chipset class: renderer-backend-design.md, section 14; still open
   there: hinting, a CJK face for the alternate Unicode font, Windows'
   GDI numbers). A crash of the client now prints the
   signal, its si_code and a backtrace (stderr) and still ends with that
   signal (batch 39b: a watchdog, bounded writes, per-thread alternate
   stacks), and the launcher says a signal ended it only when the client's
   report recorded one. The Windows capture of GDI's text metrics
   (`Tests/Native/tools/gdi_text_reference.cpp`) is waiting for a Windows
   machine: commit its output as `Tests/Native/Reference/gdi_text_windows.txt`
   and `native_gdi_windows_reference` compares the shim with it. Two engine
   leaks and the shroud's double initialization are recorded for an
   upstream report (`headless-milestone.md`, batch 39b, finding 9).
   Run it: `sh Tests/Native/tools/native_client.sh BUILD_DIR` (see its
   header; `--generals`, `--audio openal`, `--hidden`; since batch 38b the
   whole file system but the scratch directory is read-only for the game,
   and without bwrap only a read-only install runs). The visible-display
   tests (`native_retail_*_client_display`, label `display`) run only with
   `ctest_matrix.sh --display` or `ctest -L display`.
   Earlier: renderer: batches 36c and 37 are merged into this branch
   (`headless-milestone.md`, "Batches 36c and 37 merged"); the findings of
   Fable 5.2's and Astra's reviews of batch 37 are fixed in batch 37b
   (branch `t3/w3d-frame-review-fixes`, to be reviewed and merged: a
   fast-forward while this branch has not moved). Unreviewed: batches 32,
   34b, 35b, 36b, 36c, 37b and the 35/35b merge (`git log 336f51e23..` for
   that merge's own commits). Then,
   on the client (renderer-backend-design.md, section 12, "Next step"):
   input events: `SDL3Window` adopting the shim's GL window
   (`D3D8Shim/GLWindow.h`) so that its events reach the SDL3 keyboard and
   mouse the native `W3DGameClient` creates (today only the window's size
   events are pumped), and with them the cursor decision (W3DMouse derives
   from `Win32Mouse`: a `Win32Mouse` fed by SDL events, or a W3D cursor
   over SDL3Mouse, section 12); Generals' client (only Zero Hour's
   `native_w3d_engine` exists); a real display: a native entry point
   (WinMain's role: the window, `CreateGameEngine`, the main loop) and a
   first run on a screen, with the OpenAL audio manager in
   `W3DNativeGameEngine.cpp`. Also: a TrueType rasterizer behind the GDI
   calls (stb_truetype); the texture filter from GlobalData; the map frame
   through the mirror device (GL against software) at a small resolution;
   a GL state cache measured on the client's frames. A test of the
   engine's free-and-retry on `D3DERR_OUTOFVIDEOMEMORY` through the real
   `DX8Wrapper` is still missing (driven by hand only: a second refusal
   asserts).
   Tests with the GL option: configure with `-DRTS_BUILD_RENDER_BACKEND_GL=ON`
   (llvmpipe through SDL's offscreen driver; a program creating many GL
   devices holds `SDL_GL_LoadLibrary`); the W3D client needs
   `RTS_BUILD_SDL3_DEVICE` too (`native_w3d_engine`,
   `native_retail_zh_w3d_frame` and `_300`: the PNG, the observed grid
   `w3d_frame_grid.txt` and the loading-screen fixture stay in the run
   directory; after a deliberate change to the frame, look at the PNG and
   copy the grid over `Tests/Native/Data/w3d_frame_reference_<frames>.txt`
   keeping its header; `RTS_W3D_ANY_DRIVER=1` with glvnd's vendor file runs
   it on a hardware driver).
   After any change, keep the mutation scripts' patterns current (a mutant
   whose pattern no longer matches must be updated, not dropped):
   `python3 -I Tests/Native/tools/render_backend_mutants.py` (the backend),
   `d3d8_shim_mutants.py` (the shim; `--check` without a build),
   `ww3d2_native_mutants.py` (Registry.cpp, WWMathD3D.cpp; `--check`) and
   `gl_backend_mutants.py` (the GL device and its program generator; `--check`).
   When an upstream merge changes an engine file with a native shadow,
   `native_shadow_sources` says so (look at the patch, record the hash).
1. Review batch 27 (a fresh read-only review: the dump's file creation and
   the driver's dump directory handling, the debug options' link check,
   miles_lengths.sh's box, the new tests), and batch 24 if the merge review
   did not cover it (the comparison script's sandbox and verdicts, the CRC
   pins).
2. The Windows replay desync: **solved in batch 54** (all 16 recordings play
   clean natively; the last cause was Wine's `acos`, `asin` and `pow`, taken for
   Windows'). Left of it: the x87 sites that no recording reaches and that batch 47's
   audit lists (`headless-milestone.md`, batch 47); more recordings, above all of
   factions and maps the 16 do not have, would find what is left.
   What follows is the state before batch 44, for the record.
   With native and the x87 reference agreeing
   through frame 111 on two replays, and (batch 40) the W3D engine and the
   headless engine agreeing on every CRC of all 16 replays, the cause lies
   in what both GCC builds share and the device layer does not decide: get a per-frame CRC log from a VC6 build (or VC6 under Wine) of one
   replay, which would name the first differing frame and object; without
   one, test the remaining shared candidates one at a time in the reference:
   VC6's code generation for the logic's float expressions (register
   allocation, spills to 32-bit memory at PC=24) and the real MSVCRT's
   `_CIacos`/`_CIasin`/`_CIpow`/`_CIfmod` (needs a Microsoft msvcrt.dll).
   (Batch 25 found that logic only looks hash maps up and uses std::sort only
   in PartitionSolver, transport loading, so hash order and sort ties are
   unlikely before the first check.) Batch 25's list of what is not
   excluded: (a) a multi-word
   numeric difference in the moving units (locomotor, pathfinding, the
   dozers' initial placement and drift) and the shroud, which the oracle
   cannot enumerate; (b) VC6 codegen effects the reference does not model
   (exponent range and denormals of register-held intermediates); (c)
   STLport behaviour not covered (allocation-order dependence, invalidated
   iterators; `Pathfinder::moveAllies`' use-after-free is not hit before the
   first check of 366648 or Derky); (d) map-load items beyond what MSan, the
   object-ID oracle and the frame-0 diff cover (waypoints, bridges and roads,
   partition setup, team and build lists, script engine start). A VC6 build
   writing the same word dump (`CRCWordDump`'s hooks in XferCRC::addCRC and
   getCRC's markers) would name the first differing word directly.
3. Save/load over retail data: done in batch 46, through the client's menus
   in batch 48 (reviewed, 48b and 48c). Left: report upstream the save that a
   particle system waiting for its slave makes unloadable (batch 48, bug 3;
   Windows builds have it) and the saves' gaps that batch 48c lists; a committed check
   against a Windows build (VC6's was by hand); more setups (each new one
   found a gap until the last round).
4. Delete the duplicated terrain height code.
5. macOS arm64: done in batch 53 (its "Not done" list is what is left; next
   the LAN test of `docs/lan-mac-linux-test.md`). Linux arm64 passed under qemu-user
   (batch 45); still to do there: a real arm64 machine (weak memory
   ordering, a GPU, timing), an ASan / TSan arm64 tree, arm64 packages.
6. Phase 1 proper, from batch 26: (a) a native client entry point (WinMain's
   role) creating SDL3Window, SDL3Keyboard/Mouse and OpenALAudioManager, then
   a run with a real display, sound card and an input method; (b) the game's
   .ANI cursors as SDL cursors; (c) samples' portions and loops still start
   up to a frame late (completion is polled in update; streams have a refill
   thread); (d) FFmpeg video, after agreeing a movie audio stream with the
   OpenAL device (the Bink handle blocker above); (e) if scripted maps that
   wait on speech matter, answer Miles' lengths in the native headless layer
   (OpenALAudioDecoder::getMilesLengthMS works without a device; batch 25
   showed the Windows replays' first check does not depend on it); (f) the
   AudioEventInfo-pointer fix for MilesAudioManager's cache, upstream; (g) a
   constexpr FastCriticalSectionClass constructor (mutex.h, non-VC6 branch)
   so Clang's strict init-order checking can be used on engine-linked tests.
   Then the `Renderer` interface work.

## How the work was run (so it can be continued the same way)

Work proceeded in numbered batches, each one an agent with a written brief
and each ending with updated docs. Every batch: commit after each finished
item, run `ctest -R '^native_'` under GCC and Clang with sanitizers, -O2 and
TSan (reporting skips), `-fsyntax-only` and `-E -P` comparisons with MinGW
i686 on touched Windows-visible files (a line added to a shared header shifts
`__LINE__` in that header's own Windows debug asserts: keep each branch's line
count), and say plainly what was not verified. Every second batch or so a
separate read-only review caught real problems the builder missed (arm64
timer faults, thread use-after-free, missing macOS headers, tests that
enforced nothing, scripts that wrote outside their directories). Keep that
separation. The `-E` comparison against the pre-change tree is the main
protection for Windows behavior.

## State of the port (2026-12-31, after batch 54)

*Batch 54 was interrupted: its matrices are not complete ("Batch 54", G).*

Read this section alone first. The batch records above are the history and
the evidence; the section names below point into them.

**What it is.** TheSuperHackers' GeneralsGameCode (Generals 1.08 and Zero
Hour 1.04) built as a 64-bit native Linux and macOS program, with the Windows 32-bit
builds (VC6, MSVC, MinGW) kept as they were. Branch
`port/64bit-review-fixes` and the batch branches on top of it; never pushed
to upstream, never run on hosted CI.

**What works on Linux x86-64** (and arm64 under qemu-user, batch 45)
- The headless engine of both games over the retail Steam installs: the
  shell map, skirmishes against the AI to their end, the campaigns' maps,
  replays recorded and played with every CRC check, saves made and loaded.
- The playable client (`generalszh-native`, `generals-native`; batches
  36-43): an SDL3 window, the game's renderer over an OpenGL 3.3 core device
  (through a D3D8 compatibility shim), the game's cursors, TrueType text
  (Arial or the Liberation fonts), display modes and full screen, OpenAL
  sound, the Bink movies through FFmpeg, and the menus (skirmish, save and
  load, options, LAN). It has run on a real Wayland display (NVIDIA) and on
  llvmpipe; real input devices and a sound card were never used by a test.
- LAN games between native clients (each in its own network namespace) and
  against the VC6 build under Wine (batch 49). Since batch 52 a native
  client lets in, and joins, a Windows build of the same version (the
  retail CD's, which is also the VC6 build's, today's Steam build's, and
  upstream's older Steam and EA app values) and another native build, with
  a warning in the game setup's chat. The INI data must be the same; in
  Generals retail 1.08's INI CRC is accepted too (this source computes
  another since upstream's #2143). An unknown executable is let in with a
  stronger warning by a Zero Hour host, refused by a Generals host, as
  their Windows hosts do ("Batch 52b", A-E). A native guest refused by a
  Windows host asks again as each Windows build (Generals: the CD's with
  this INI CRC, then each build with retail's), takes a late accept of its
  last request, and shows a refusal by every build at the join's 5 s time
  limit ("Batch 52c", A-B). The simulation is in step with
  retail 1.08 and 1.04 on all 16 recordings (batch 54), so the risk that batch
  52c named is withdrawn; a live game against a retail executable has still not
  been played, and the warning stays. A Windows build under Wine or Proton with Wine's
  `msvcrt.dll` does part from Windows and native players ("Batch 54", F).
- Saves: native saves carry the original blocks plus a native block (version
  12) and a marker; Windows saves load natively, and VC6 loads native saves
  as Windows saves (batch 46 on; 51d/51e for the detection of damage).
- Damaged and hostile files: maps, `map.ini`/`map.str`, `MapCache.ini`,
  replays and saves are refused or played, never crash (batches 50-50b).
- Zero Hour maps in Generals (version 4 trigger areas, upstream's #3634):
  read as VC6 reads them, past the end of the file, kept compact (51c-51e).

**macOS arm64** (batch 53: one M3 Pro, macOS 15.8, Apple Clang; batch 53b's
fixes have not run there yet: "Batch 53b", I)
- Both engines, both clients and the test suite build and run; the 16
  Windows replays gave the CRCs then pinned (Wine's) at all 7849 checks on real
  arm64 hardware; batch 54's functions have not run there yet.
  The clients draw through Apple's OpenGL 4.1 (the system's deprecated one),
  sound opens through OpenAL Soft.
- No simulation result comes from the system's libm on any platform since
  batch 53b: sine, cosine and arc tangent are the x87's, in `Lib/VC6Trig.h`
  ("Batch 53b", A). A new site takes them from there; `native_no_host_trig`
  fails otherwise.
- Not run: LAN (`docs/lan-mac-linux-test.md` is the plan for a game against
  a Linux machine), full screen, real input by hand. No app bundle.

**What matches Windows, and how that is proven.** The reference is real Windows:
recordings made by the retail executables, and the VC6 build of this source on
a Windows 11 (batch 54). Until batch 53c it was the VC6 build under Wine.
- The 16 Windows recordings of the `GeneralsReplays` submodule (10 Zero Hour,
  6 Generals): the native engines play each to its end with **every recorded
  CRC, 7849 checks, no mismatch**, and so does the VC6 build on Windows. Held by
  `native_retail_<game>_windows_replays` (label long), which allow none, and pinned in
  `Tests/Native/retail_windows_replays_<game>_checks.txt`.
- `acos`, `asin` and `pow` are Windows' `msvcrt.dll`'s, bit for bit as floats
  (`Lib/VC6CrtMath.h`; `native_vc6_crt_math` against results from Windows). The
  x87 sites are pinned against VC6's own bytes
  (`Tests/Native/shadow_vc6_sites.py`, `native_shadow_vc6_sites`).
- The three Generals v4 recordings (`Data/generals_v4_*.rep`), the far-off
  orders and flatten replays and the LAN recordings (batch 49) hold the CRCs that the
  VC6 build computes on Windows. 338 of 358 synthetic maps (batch 50b) gave VC6's
  under Wine; not repeated on Windows.
- Windows' own text is checked instead of run: every Windows unit
  preprocessed (MinGW i686, debug and release) equals upstream's at
  20b090624, apart from the known differences (below).

**Known differences from Windows** (each deliberate, with its reason)
- Where Windows crashes, hangs or reads outside its arrays, native refuses
  the file or plays on: the list "Where native and Windows still differ,
  and why" in batch 50b, with what batches 51b-51c changed (the NaN compares
  that play meets now take VC6's branch).
- Zero Hour maps in Generals: VC6's stand-in for the bytes past the end of
  the file is a stack address (Windows 11: 0x001AF8F4 in a replay; Wine:
  0x0026F8C0, 0x0026F8D8 for a new game, 0x0026F720 loading a save); native uses 0x0012F900. A map
  whose game depends on that address can part two Windows machines too.
  Saves of such maps are not portable in either direction (51d B). The
  "too many points" limit is VC6's measured room under Wine (51e E); a Windows
  11 has 3% more (batch 54, F).
- A save loaded in the Windows layout (no native block) gives another CRC on
  each run, as on Windows (time-seeded logic random numbers; 51e J).
- A native Zero Hour LAN host refuses other INI data, where a Windows host
  lets everyone in (an unknown executable gets a warning); a native client
  marks its join messages in their unused tail and zeroes the rest of every
  lobby message, where Windows sends stack bytes (batches 52, 52b). A
  native guest refused for its CRCs by a Windows host asks again as the
  Windows builds and, refused by all, says so about 5 s after its last
  request; a Windows guest says so at once (52c).
- `WideChar` is 4 bytes natively and crosses files and the wire as UTF-16
  (`WideCharWire.h`); INI integers of 2^32 or more are refused natively.
- Debug-only: Windows units' `__LINE__` in the debug tree differs at
  Path.cpp (both games) only.

**Upstream bugs found** (in Windows builds too; none reported yet. Upstream's
`AI_POLICY.md` bars autonomous agents from pull requests and from comments in
issues: a person has to report them). The maintained list, each entry checked
against upstream's 023c9b3ca, is `docs/upstream-bugs.md`; add new finds there.
- Saves: a particle system waiting for its slave makes a save no load
  accepts; the loaded train's car ring (endless `getPulled`); the endless
  draw of a halted game (batch 48b, "Batch 48b"'s list and 48's bug 3); the
  script groups of Generals' saves, the train cars' producer, the carrier
  saved before its first update, `AICommandParmsStorage::doXfer`'s type
  written twice (batch 48c); a save's lookups trusted with assertions only
  (batch 50b, B); `PolygonTrigger::xfer` trusts the saved number of points
  (batch 51).
- Files: the EAC decoders (RefPack, BTree, Huffman) not bounded, LZHL's
  tables checked by assertions only, and the rest of batch 50's list;
  a river's negative start (batch 50b); `WaterTracksRenderSystem::loadTracks`
  never ends on a short `.wak` (batch 51); Zero Hour mission maps crash
  Generals by script conditions past `MAX_PARMS` (51d B; 51e's addresses).
- Network: a datagram is trusted by the player number inside it; the lobby's
  order of messages and a lost address (batch 49b, I); `normalizeAngle`
  never ends on an angle of 2^27 and more (batch 49); Generals' INI CRC is
  no longer retail 1.08's since #2143, and lobby messages broadcast
  uninitialised stack bytes (batch 52b, NET-11 and NET-12); a join takes any
  host's late accept (batch 53b, NET-13).
- Logic: `Locomotor::rotateTowardsPosition`'s uninitialised `relAngle`
  (49b I); `AIAttackState::update` compares a freed weapon's address,
  Generals' `Object::onDestroy` reads a freed tunnel,
  `Pathfinder::moveAllies` reads a freed path node with
  `RETAIL_COMPATIBLE_PATHFINDING` (batch 51b); `WeaponStore::newOverride`'s
  copy that does nothing and leaks; the `TheGameResultsQueue` start race;
  MilesAudioManager's cache pointers ("Open items from reviews").
- Interface: the beacon caption wiped by any `markUIDirty`;
  `BuildAssistant::isRemovableForConstruction`'s `DEBUG_CRASH` on inert
  objects before its callers' skip (51d C); two engine leaks and the
  shroud's double initialization (`headless-milestone.md`, batch 39b,
  finding 9).

**Open leads**
- Cross-platform LAN against real retail executables: today's Steam build's
  CRCs are computed from its file (it does not start without Steam), the EA
  app's and old Steam's are upstream's, unverified; retail Generals 1.08's
  INI CRC is shown equal on the Steam data, the join tested by wire only
  ("Batch 52b", not done). A Steam update changes the Steam values ("Batch
  52b", C, says how to take them again). Upstream's #2143 INI CRC change
  (NET-11) needs a person to report it. A live game
  against a retail executable was never played.
- Real Windows beyond one machine: another Windows version, an Intel CPU, a VC6 save of a
  v4 map loaded by VC6, live games. (The v4 stand-in address and the area limit are
  measured since batch 54.)
- Saves: a committed check against a Windows build (VC6's was by hand,
  batch 46); more setups (each round found a gap until 46f); the Challenge
  campaign's saves.
- The client on real hardware: input devices and methods, a sound card,
  other GPUs ("What has NOT been verified").
- macOS: batch 53b's reruns, the LAN game with a Linux machine, full screen,
  a package ("Batch 53", not done). A real arm64 Linux machine. An Intel CPU's
  `fsin` against `Lib/VC6Trig.h` (`native_vc6_trig` says; only an AMD one was
  measured).
- `PartitionSolver::solve` (scripts that load teams into transports) sorts by
  size with `std::sort`: units of equal size may come out in another order from
  libc++ than from libstdc++, so another unit may board which transport on a
  Mac than on Linux ("Batch 53b", H).
- Duplicate terrain height code; memory-pool sizes for 64-bit objects.
- The debug build's own assertion texts in the ASan replays are not pinned
  (51e G).

**How to run things**
- *The play build*: `cmake --preset linux-amd64-play` then
  `cmake --build build/linux-amd64-play --target native_tests -j8` (or
  `--target native_client_zh native_client_generals`), and
  `sh Tests/Native/tools/native_client.sh build/linux-amd64-play`
  (`--generals`, `--audio openal`; the install is read-only for the game,
  user files go to a scratch directory). Needs SDL3, OpenAL Soft, libmpg123
  and FFmpeg's development packages.
- *macOS* (Apple Silicon; `brew install cmake ninja pkgconf sdl3 openal-soft
  mpg123 ffmpeg`): `cmake --preset macos-arm64-release`, `cmake --build
  build/macos-arm64-release --target native_tests -j8`, `sh
  Tests/Native/tools/native_client.sh --audio openal build/macos-arm64-release`
  (the default installs are ~/Games'; the window is in pixels, so on a Retina
  display give `-- -xres 1600 -yres 1200` or so). The tests: `sh
  Tests/Native/ctest_matrix.sh -j 4 [--long] build/macos-arm64-release`, which
  runs each tree in `macos_sandbox.sh` (HOME, XDG_* and TMPDIR in the tree, no
  file outside it written, no network reached; batch 53b). In the `macos-arm64-asan` tree set
  `ASAN_SYMBOLIZER_PATH` to an llvm-symbolizer (Homebrew's `llvm`): Apple's
  runtime otherwise starts `atos`, which waits for ever for a debugger's
  permission when a report is printed. Tests that crash on purpose leave
  reports in ~/Library/Logs/DiagnosticReports (the system's, outside any
  sandbox).
- *The matrix*: trees configured with
  `-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
  -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON -DRTS_BUILD_RENDER_BACKEND=ON
  -DRTS_BUILD_RENDER_BACKEND_GL=ON -DRTS_BUILD_FFMPEG_VIDEO=ON` from the
  presets `linux-amd64-release` (-O2), `linux-amd64-clang-asan` and
  `linux-amd64-experimental` (the default tree: the foundation tests only),
  built with `--target native_tests`; then
  `sh Tests/Native/ctest_matrix.sh -j 4 [--long] TREE...` with HOME, XDG_*
  and TMPDIR in a scratch directory, `RTS_RETAIL_ZH_DIR` and
  `RTS_RETAIL_GENERALS_DIR` set, and DISPLAY and WAYLAND_DISPLAY unset.
  Report passed, skipped and failed for each tree; 0 skips is the norm. -O2
  with `--long` about 95 min, ASan about 80 min at -j 4. At batch 53b's tip: -O2
  `--long` 335 tests, ASan 310, default 120. Assertion counts
  (`--allow-assertion`) are checked only in builds with assertions (ASan,
  default), so run a changed retail test in the ASan tree too. Give a
  backgrounded matrix a long enough time limit; a stopped run counts for
  nothing.
- *The Windows text check*: configure MinGW i686 trees (`--preset
  mingw-w64-i686-debug` and `mingw-w64-i686`) from the tip and from a
  `git archive` of 20b090624, build `check_git` in each, then
  `python3 -I Tests/Native/tools/windows_epp_upstream.py pair TIP_TREE TIP_SRC
  BASE_TREE BASE_SRC OUT 6` for each pair (about 2.5 min each). Expected:
  release all the same; debug the same but Path.cpp (both games) and units
  whose dependency paths differ (deps under the tip's source root).
  Offline, give `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` and
  `-DFETCHCONTENT_SOURCE_DIR_<DX8|GAMESPY|STB|STLPORT|GAMEMATH>=…`, and copy
  lzhl and zlib into the tree's `_deps` first (51e's record).
- *The VC6 comparison, on Windows* (the reference; for a Windows 10 or 11 with VC6 SP6,
  CMake, Ninja and Git; `scripts/windows-vm/setup.ps1`, commit 1428ea467, installs them): in a checkout, inside VC6's environment, `cmake --preset vc6
  -DRTS_DEBUG_CRC_WORD_DUMP=ON`, `cmake --build build\vc6 --target z_generals
  g_generals`, then
  `Tests\Native\tools\vc6_windows_replays.ps1 -Build build\vc6 -Out logs -Zh INSTALL
  -Generals INSTALL [-V4 DIR]` (about 6 minutes with 6 at once on 8 cores), and here
  `python3 Tests/Native/tools/vc6_replays_check.py LOG_DIR`: every check must be the recorded
  and the pinned one. `vc6_crt_probe.c` beside it says what the C runtime gives.
- *The VC6 build under Wine* (no Windows needed; shows only what "Batch 54", F
  says): `scripts/docker-build.sh` builds VC6 into
  `build/docker` (the image `zerohour-build`; the first configure fetches
  the dependencies); configure it again with `-DRTS_DEBUG_CRC_WORD_DUMP=ON`
  and build `z_generals g_generals` (the command is in
  `vc6_replays.sh`'s header; offline, as in 51e, with
  `-DFETCHCONTENT_FULLY_DISCONNECTED=ON`, the `FETCHCONTENT_SOURCE_DIR_*`
  and `LZHL_SOURCE_DIR` of local copies, and zlib's URL redirected by
  `GIT_CONFIG_*`). Then, with the installs named,
  `sh Tests/Native/tools/vc6_replays.sh build/docker OUT_DIR 5`: the 16
  replays and the three v4 recordings under Wine in bwrap without network,
  judged by what is known of Wine's runs (about 5 minutes at 5 at once on 32 cores;
  `vc6_wine_replay.sh` plays one recording).
