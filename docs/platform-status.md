# Native platform status

The native (non-Windows) port targets 64-bit Linux and macOS on x86_64 and arm64.
The portable foundation (debug/profile/WWLib libraries, allocator, LZHL,
Unicode and engine-boundary tests) builds natively, and so does the whole
Zero Hour engine library: every `z_gameengine` unit compiles and links into
one native archive (`native_engine`) with a headless device layer in place of
the W3D, Win32 and Miles devices. `native_headless_engine` runs the production
`GameEngine::init` over synthetic data (all 46 subsystems, the game client
over null display, input and audio devices) and, with `--map`
(`native_headless_map`), loads a synthetic map through
`GameLogic::startNewGame`, spawns its objects (with null draw modules under
the W3D names) and runs 30 frames. Over **retail data** (batch 13) it mounts the
BIG archives of Zero Hour and vanilla Generals, runs `GameEngine::init` and the
shell map, plays a skirmish on a retail map against a brutal AI to its end, and
records and plays back a replay with the recorder's CRC check; the CRCs agree
across GCC, Clang, debug and optimized builds. No Windows-recorded replay was
available, and projectile launch positions still differ from Windows (no W3D
models natively). It draws nothing and plays no sound; it is not a playable
game ([headless milestone](headless-milestone.md)). Since batch 37 a
second build of the same driver (`native_w3d_engine`, with
`RTS_BUILD_RENDER_BACKEND_GL` and `RTS_BUILD_SDL3_DEVICE`) runs the engine
with the real W3D device layer, the linked renderer, the D3D8 shim and the
OpenGL backend in a hidden SDL3 window and draws a retail skirmish map
(terrain, objects, shroud, control bar, radar) to a PNG, compared since
batch 37b with a committed reference grid, its logic CRCs equal to the
headless engine's; no input reaches it yet (but an SDL quit), it has no
sound and no W3D cursor, and it has only run hidden (SDL's offscreen video
driver; llvmpipe, and by hand NVIDIA and radeonsi). The
renderer (`z_ww3d2`, Direct3D 8) does not build natively; the options are
studied in [renderer strategy](renderer-strategy.md), and the chosen backend
interface is designed in [renderer backend design](renderer-backend-design.md)
(batch 28: `rb::Device` and an offscreen software reference backend, tested,
not yet wired to the renderer; batch 29: the review's fixes). Windows 32-bit (VC6,
MSVC, MinGW) remains the reference build. Progress is measured by
[native compile coverage](native-compile-coverage.md) (692 of 801 engine and
WWVegas units, all of them without the precompiled header too; the device
layers and WinMain 0 of 122, counted separately; batch 12) and the link
closure of the engine library (20 device symbols, none engine-internal).

"Run" below means the native tests were executed on that host and passed;
"compiled" means only compilation (or cross-compilation) was checked. No CI
runner has executed any of these jobs, so the CI matrix is not evidence.

| Host | Preset | What was checked | Status |
| --- | --- | --- | --- |
| Linux x86_64 | `linux-amd64-asan`, `linux-amd64-clang-asan`, `linux-amd64-release`, `linux-amd64-tsan` (or `linux-amd64-experimental` with the same options) | batch 13: `ctest --preset` (63 tests, including `GameEngine::init`, the synthetic map and the 3 retail Zero Hour tests) under GCC 16 ASan+UBSan and Clang ASan+UBSan without precompiled headers, the same set at GCC -O2 (RelWithDebInfo, no RTS_DEBUG) and in `linux-amd64-experimental`; the `thread` label under TSan (one run). Batch 12 ran the then 58 tests with GCC 14 / Clang 19 and hand-set sanitizer options. Tests/Memory and Tests/LZHL are in the set; Tests/Unicode standalone under ASan+UBSan (batch 11) | Run locally |
| Linux x86_64, retail data | `native_retail_*` (label `retail`; `RTS_RETAIL_ZH_DIR`, `RTS_RETAIL_GENERALS_DIR` or Steam's default library, skipped without) | Zero Hour and vanilla Generals (`RTS_BUILD_GENERALS`): init over the BIG archives, a skirmish recording a replay, its playback with CRC checks; long games (to the AI's win) compared across builds | Run locally (batch 13); no Windows replay compared |
| Linux x86_64, platform devices | the presets with `-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON` (SDL3, OpenAL Soft, libmpg123) | `native_platform_devices`, `native_sdl3_input` (SDL's dummy video driver: real focus, enter/leave, resize and warp events, pushed input, an engine for the focus and close handling), `native_openal_audio` (an OpenAL Soft loopback device whose output the test mixes and measures, crafted and 60000 mutated files through the decoders, then the null backend in real time), `native_openal_audio_threads` (label `thread`, the streams' refill thread under TSan), `native_retail_{zh,generals}_audio` (every retail audio file decoded, its getFileLengthMS compared with the retail Miles' measured answer; a 2D, a 3D, a speech and a music event played) | Run locally (2026-11-17, review fixes 2026-11-18); no real display, input device, sound card or input method; mixed output not compared with Miles' |
| Linux x86_64, render backend | the presets with `-DRTS_BUILD_RENDER_BACKEND=ON` (no dependency; the D3D8 value check needs `i686-w64-mingw32-g++`) | `native_render_backend` (the software reference backend's D3D8 fixed-function semantics case by case, a composite scene's image and command stream pinned), `native_render_backend_d3d8_values` (the interface's enumerators and structs against MinGW's `<d3d8.h>`, formats against `WW3DFormat`), `native_retail_{zh,generals}_render` (a retail W3D model and its DXT5 texture from the archives, drawn and pinned), since batch 29 hostile-argument cases, `native_render_backend_no_libm`, `native_retail_{zh,generals}_render_links`, `native_retail_render_dds_levels` | Run locally (batches 28-29, GCC/Clang ASan+UBSan, GCC -O2); no GPU, no comparison with Direct3D 8 output; not wired to the renderer |
| Linux x86_64, OpenGL backend | the presets with `-DRTS_BUILD_RENDER_BACKEND=ON -DRTS_BUILD_RENDER_BACKEND_GL=ON` (SDL3; a GL 3.3 core context through SDL's offscreen driver, else the tests exit 77) | `native_render_backend_gl` (every scene on the software device and on GL in both depth conventions, images compared under documented tolerances, GL-only checks, lockstep answers, an image fuzz, refused transfers, context loss and recovery), `_release` (debug checking off), `_threads` (label `thread`: locks written from another thread, a recovery with locks outstanding), `_tsan_planted`, `_long`, `native_d3d8_shim_composite_gl`; `gl_backend_mutants.py` | Run locally (batches 36-36c, and at the merge with 37) on llvmpipe; on NVIDIA 615.78.08 and radeonsi (Mesa 26.2.5) only rounding checks fail (batch 36c's record); no display, no real driver reset, not wired to the renderer |
| Linux x86_64, the engine on a GL window (native W3D client) | the OpenGL backend's options (row above) and `-DRTS_BUILD_SDL3_DEVICE=ON` (SDL3, EGL, Mesa's llvmpipe through glvnd) | batch 37: `native_retail_{zh,generals}_ww3d2_render_gl` (the real DX8Wrapper frame on GL and the software device through a mirror device, within the tolerance, llvmpipe pinned), `native_d3d8_shim_gl_window` (the shim's SDL3 / GL window: present, resizes, reset, lost context), `native_retail_zh_ww3d2_render_window`, `native_retail_zh_w3d_frame` and `_300` (W3DDisplay drawing Tournament Desert after 1500 / 300 frames and the control bar's slide-in, against a committed grid of per-cell means; the logic CRCs against the headless skirmish's; the GL device's report asserted), `_no_gl` (a clean skip), `native_render_mirror`, `native_shadow_particle_angle` (batch 37b) | Run locally (batch 37, its merge after 36c, batch 37b: GCC/Clang ASan+UBSan, GCC -O2) on SDL's offscreen driver with llvmpipe; NVIDIA and radeonsi run by hand (the hydrant: rounding outside llvmpipe's tolerances; the map frame: within 0.3 of the llvmpipe grid; no GL error); no display, no input but an SDL quit, no Windows comparison |
| Linux x86_64, the interactive native client | as the row above (and `RTS_BUILD_OPENAL_AUDIO` for the audio flag) | batch 38: input end to end through SDL3Window over the GL window (`checkInput` in the frame tests: clicks on units, the radar and the command card, wheel, keys, text as GWM_IME_CHAR, focus, resize; `native_sdl3_input`), the game's .ANI cursors (`W3DNativeMouse`, `checkCursor`, `native_ani_cursor`, `native_retail_ani_cursors`), the Generals client (`native_retail_generals_w3d_frame{,_300}`), the main menu over the shell map (`native_retail_{zh,generals}_w3d_menu`), the executables `generalszh-native` / `generals-native` through `Tests/Native/tools/native_client.sh` (`native_retail_{zh,generals}_client`, hidden; `_client_display`, label `display`); batch 38b (the review fixes): the engine active from the start and the quit menu, motion coalesced, positions on a stretched window, held keys released on focus loss, the minimised wait (logic and CRCs), the OS cursor's drawn fallback, the game's version, screenshots, cgroup memory limits, the launcher's sandbox (`native_client_launcher`), the .ANI reader's 64-bit cycle and strict RIFF layout | Run locally (batches 38 and 38b, offscreen driver and llvmpipe in ctest); both games run by hand on a Wayland display (Hyprland, NVIDIA RTX 3090): the main menu, a clean exit; no real input device, input method, sound device, movie or full screen; the minimised state and the focus only by pushed SDL events; batch 43: display modes, full screen and run-time resolution changes through the options menu on SDL's offscreen driver only (`native_retail_*_w3d_display_*`) |
| Linux x86_64, the native client into a match (batch 39) | as the row above | `native_retail_{zh,generals}_w3d_match` (from the main menu into a skirmish by pushed clicks at the engine's windows and objects: the setup, START, a structure ordered from the dozer's command card, placed and built, a unit trained, a unit moved, 5400 logic frames, the in-game menu's EXIT GAME, the score screen, back to the main menu; U+1F600 typed into a name), `native_retail_{zh,generals}_w3d_campaign` (the USA campaign's first mission from the menus, 1800 logic frames, out), `native_retail_zh_w3d_match_stretched` (a stored 2560 x 1440 resolution in an 800 x 600 window), `native_quoted_printable_generals` (Generals' QuotedPrintable shadow against the Windows reference), `native_retail_{zh,generals}_client_signal_{6,11}` (the fatal-signal report and the launcher's line), the shim's GDI text with Arial's metrics (`native_d3d8_shim_win32`, `native_ww3d2_link_*`) | Run locally (batch 39, offscreen driver and llvmpipe in ctest; GCC/Clang ASan+UBSan, GCC -O2); not yet played by hand on a display after the fix (the report's crash reproduced and fixed by the scripted run); no movies, no sound by default |
| Linux x86_64, the headless engine against the W3D engine (batch 40) | as the row above | `native_retail_zh_flatten_replay_{2202,3802}` (two W3D-recorded Zero Hour matches played headless with the recorder's CRC check: they mismatched at those frames while the headless terrain visual left the ground under a new structure unflattened), `native_retail_{zh,generals}_w3d_match_replay` (each match test's own recording played headless), `native_retail_{zh,generals}_engines_agree` (label `long`: a Windows replay to its end in both engines, every logic CRC equal), `native_headless_map`'s terrain visual checks | Run locally (batch 40; GCC/Clang ASan+UBSan, GCC -O2): all 16 Windows replays give the same CRCs in both engines from frame 0 to their ends (7975 CRCs), so the Windows desync is not in the device layer; still different: maps with a water grid (`WaveGuide1`, not ported), the heights in a headless save |
| Linux x86_64, the review fixes of batch 39 (batch 39b) | as the row above | `native_retail_{zh,generals}_w3d_match_{usa,china,gla}` (the setup's factions, start positions and seed chosen; each action proved by the new objects' IDs, builder and producer and the unit's arrival at the clicked point; a pick check before each unit click), `native_retail_zh_w3d_match_random`, `native_retail_zh_w3d_match_drop_{select,place,train,move}` (click-dropping mutants that must fail their check), `native_retail_zh_w3d_match_deterministic` (lockstep: equal logic CRCs hidden, shown, 1024 x 768, with extra client frames), the campaign tests' exact leak expectations (`lsan_expect.py`), `native_fatal_signal` (signals, real faults, re-fault, stack overflows on created threads, closed and full stderr, the malloc arena and the loader's lock held), `native_retail_zh_client_signal_{segv,fpe,ill,stack_thread,exit139}`, `native_client_{zh,generals}_exports`, `native_wide_text` (tokenizer, LocalFile's wide I/O, MSVC wide formats), `native_gdi_reference_selftest` | Run locally (batch 39b; GCC/Clang ASan+UBSan, GCC -O2, TSan, default); every match test 10 times at -O2 (90 of 90); GDI metrics against Windows: the capture tool exists, not yet run on Windows |
| Linux x86_64, TrueType text and the native detail level (batch 41) | as the row above, and the Liberation fonts (or Microsoft's core fonts) installed; none: the bitmap font | `native_d3d8_shim_truetype` (stb_truetype behind CreateFont / GetTextMetrics / GetTextExtentPoint32W / ExtTextOutW: the face's file, the search order and override, the bitmap fallback, damaged files, metrics and every ASCII advance against the files' tables, glyphs, bold, limits, threads), `checkMenu`'s options-menu text overlap and detail-level checks (`native_retail_{zh,generals}_w3d_menu`), the frame tests' arrow-key checks in frames, `d3d8_shim_mutants.py`'s 'ttf' mode | Run locally (batch 41; GCC/Clang ASan+UBSan, GCC -O2, TSan, default), Liberation 2.1.5; the detail level High by hand on an RTX 3090; macOS's font directories and Arial.ttf not run; Windows' GDI numbers not captured; unhinted glyphs (softer than Windows' at small sizes); no CJK face for the alternate Unicode font |
| Linux arm64 | `linux-arm64-experimental` | Clang cross build (Debian arm64 sysroot) of `native_cpu_detect_test` and its libraries, run under qemu-aarch64 user mode (batch 6) | One test run under emulation; the rest not built |
| macOS arm64 | `macos-arm64-release`, `macos-arm64-asan` (`macos-arm64-experimental`: the foundation only) | batch 53: the whole native suite of both games with Apple Clang (handoff.md, "Batch 53: macOS arm64"): the headless and W3D engines over the retail installs, the 16 Windows replays, the clients | Run on an Apple M3 Pro (macOS 15.8.3, Apple clang 17): every CRC of the 16 replays equalled the pins of batch 53 (VC6 under Wine; batch 54's, real Windows', have not run there yet); both clients to the main menu and through matches on Apple's OpenGL 4.1. Not run: LAN between machines (`docs/lan-mac-linux-test.md`), full screen and display changes, real input by hand, other macOS versions |
| macOS x86_64 | `macos-x86_64-experimental` | as above with `--target=x86_64-apple-darwin` | Compiled (headers only); never run |
| macOS universal | `CMAKE_OSX_ARCHITECTURES="x86_64;arm64"` | configure check accepts the list (tested with `cmake -P`); code is selected per architecture by predefined macros | Never configured on macOS |
| Windows i686 | MinGW-w64 toolchain | `-fsyntax-only` of the touched engine units; `-E` output compared with the previous batch; object symbol sets for split units; the Windows references in `Tests/Native/Reference` (original code and, where rewritten, the new Windows branch) run under Wine | Compiled (syntax only) and reference code run under Wine; no full Windows link or game run; VC6 and MSVC not available here |

Native Linux presets (configure, build and test presets; all enable the
native tests and build `native_tests`, the TSan one only the thread tests):

| Preset | Compiler, build type | Engine options | Sanitizers (CMake options) | Test environment |
| --- | --- | --- | --- | --- |
| `linux-amd64-asan` | GCC, Debug | `RTS_BUILD_OPTION_DEBUG` | `RTS_BUILD_OPTION_ASAN`, `RTS_BUILD_OPTION_UBSAN` | `ASAN_OPTIONS=halt_on_error=1:detect_leaks=0`, `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1` |
| `linux-amd64-clang-asan` | Clang, Debug, `CMAKE_DISABLE_PRECOMPILE_HEADERS` | as above | as above | as above |
| `linux-amd64-tsan` | GCC, Debug | `RTS_BUILD_OPTION_DEBUG` | `RTS_BUILD_OPTION_TSAN` (GameMemory off, as with ASan) | `TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1`; label `thread` |
| `linux-amd64-release` | GCC, RelWithDebInfo (-O2 -g -DNDEBUG) | release (no RTS_DEBUG) | none | - |

Leak detection is off: the engine keeps process-lifetime singletons and
statics until exit by design (as on Windows), which LeakSanitizer reports.
Initialization-order checking is off too (no `check_initialization_order` or
`strict_init_order`): the debug library's `Debug::Instance` is used by other
units' static initializers (`Debug::AddCommands` from profile.cpp) before its
empty constructor runs, on purpose (`Debug::PreStaticInit`), which ASan reports
as an initialization-order fiasco in every test that links core_debug. The
one real dependency it found, AudioEventRTS's default constructor copying
`AsciiString::TheEmptyString`, was removed.
`RTS_BUILD_OPTION_UBSAN` and `RTS_BUILD_OPTION_TSAN` are GCC/Clang only;
TSan cannot be combined with ASan.

The macOS and arm64 presets enable the foundation tests and build
`native_tests`. On an Apple Silicon Mac, with the libraries of Homebrew
(`cmake ninja pkgconf sdl3 openal-soft mpg123 ffmpeg`; batch 53):

```sh
cmake --preset macos-arm64-release
cmake --build build/macos-arm64-release --target native_tests -j8
sh Tests/Native/tools/native_client.sh --audio openal build/macos-arm64-release
```

The tests: "How to run things" in handoff.md.

Precompiled headers with Clang: Clang 19 with libstdc++ fails any unit that
includes `<string>` after a PCH containing `<stdlib.h>` but not `<string>`
("reference to '__builtin_va_list' is ambiguous", then `__va_list_tag *`
conversion errors; `-fsyntax-only` passes). This is independent of the
forced includes. `Precompiled/precompiled.h`, the first entry of every PCH
here, now includes `<string>` under Clang with libstdc++; Linux Clang builds
with PCH pass the native tests. Apple Clang 17 (libc++) builds with PCH
(batch 53).

## Intentional changes that also apply to Windows

These are deliberate, not native-only, and change what some malformed data
does on Windows builds too:

- INI integers (`INI::scanInt`, `scanUnsignedInt`) with a magnitude of 2^32 or
  more are `INI_INVALID_DATA` on every compiler that takes the `std::from_chars`
  path: MSVC, MinGW, GCC and Clang. Before, they wrapped through `Int64` or
  saturated past it. Magnitudes up to 2^32 - 1 still convert modulo 2^32, as
  sscanf did (`2147483648` is `INT_MIN`, `-1` as unsigned is `UINT_MAX`). VC6
  keeps the sscanf path and its behaviour.
- A 32-bit INI bit-name list (`INI::parseBitString32`) rejects a name past bit 31
  (`INI_INVALID_NAME_LIST`, after a DEBUG_CRASH) on every compiler, VC6 included.
  The old `1 << index` was undefined there; on x86 it set bit `index % 32`.
  No retail flag list has more than 32 names.
- Floating point INI values (`INI::scanReal`) use `std::from_chars` where the
  standard library has the full feature (MSVC STL, libstdc++ 11+, as before),
  and the legacy sscanf path with libc++ (Apple Clang, LLVM before 20). Both
  accept the same tokens in `native_startup_ini` and
  `native_startup_ini_float_fallback`.

## Per-OS leaves

- Tick counter (`Utility/intrin_compat.h` `_rdtsc`): RDTSC on x86 (rate
  calibrated by CPUDetectClass), CNTVCT_EL0 on arm64 (fixed rate CNTFRQ_EL0),
  CLOCK_MONOTONIC elsewhere. CPUID probing runs on x86 only.
- Thread ids (`Utility/thread_compat.h`): Linux `gettid`, macOS
  `pthread_threadid_np` (low 31 bits), otherwise a process-local counter.
- Executable path (`Utility/executable_path.h`): `/proc/self/exe`,
  `_NSGetExecutablePath`, `GetModuleFileNameA`.
- Memory status (`Utility/sysinfo_compat.h`, debug logs only): `sysinfo` on
  Linux; zero elsewhere (macOS not implemented). Computer and user names:
  `gethostname` (cut at the first dot) and `$USER`/`getlogin`.
- Process arguments before main (`Utility/process_arguments.h`, CommandLine's
  native source for `__argc/__argv`): `/proc/self/cmdline`, `_NSGetArgc/_NSGetArgv`
  (run on macOS since batch 53).
- Timed mutex locks: `pthread_mutex_clocklock` where available, otherwise
  `pthread_mutex_timedlock`; macOS polls `trylock` against a steady deadline.
  ThreadSanitizer builds use `pthread_mutex_timedlock` (GCC 14's libtsan does
  not intercept `clocklock`).
- INI `Real` parsing (`INI.cpp`): `std::from_chars` where the standard library
  advertises floating point support (`__cpp_lib_to_chars`: libstdc++ 11+, MSVC
  STL), otherwise the legacy `sscanf` path, which the original game used on
  every platform. libc++ (macOS, Clang with libc++) and older libstdc++,
  including MinGW toolchains with GCC 10 or earlier, therefore keep `sscanf`
  for Reals (integers still use `std::from_chars`); both paths are built by the
  native tests. Define `USE_STD_FROM_CHARS_FLOAT_PARSING` to force one.
- Simulation floating point (`Common/SimulationFloatingPoint.h`): x87 control
  word and MXCSR on x86, FPCR/FPSR on arm64, a compile error elsewhere. This makes
  one architecture repeatable; it does not make results bit-identical across
  architectures, and no test compares them.
- Symbol exports for `dladdr` stack names: executables opt in with
  `rts_export_debug_symbols()` (CMake `ENABLE_EXPORTS`).

## Native runtime policies

- Simulation Real to Int conversions that can see NaN or out-of-range values
  (`Common/SimulationRealToInt.h`, so far SlowDeathBehavior's overkill
  modifier): the CRT `_ftol`'s result on every CPU (0 for NaN, infinities and
  values outside the 64-bit range, else the low 32 bits of the truncated value).
  VC6 normally compiles such a cast as a call to `_ftol`; the values were taken
  from Wine's msvcrt `_ftol`, and Windows 11's gives the same (batch 54).
  What the retail executable does at this call site is not verified (its code
  could not be inspected on disk). Other such
  conversions are still the compiler's; Clang's UBSan (float-cast-overflow)
  finds them.
- Veterancy flags: natively `LEVEL_REGULAR` is bit 31, as the x86 shift gives
  (`veterancyLevelBit`); Windows keeps the original functions.
- Name keys: the headless device layer creates the name keys the W3D device
  creates during init (W3DFunctionLexicon's tables, W3DModelDraw's INI
  parsers), so science and upgrade name key IDs match the Windows client;
  `native_retail_*_init` checks it in debug builds (RETAIL_COMPATIBLE_CRC).
- Null allocator (`DISABLE_GAMEMEMORY`, the sanitizer builds): stays usable
  after `shutdownMemoryManager`, for exit-time destructors.
- `ClientInstance::release()` (native only) lets a launcher process hand the
  instance to the process it starts.
- Vanilla Generals' user data folder: `$XDG_DATA_HOME` (or
  `~/.local/share`, `~/Library/Application Support` on macOS) plus
  GameData.ini's `UserDataLeafName`, as Zero Hour uses its registry leaf.

- Platform devices (phase 1, `Core/GameEngineDevice/PlatformDevices.cmake`,
  off by default; no client uses them yet). SDL3: keys as DirectInput scan
  codes from SDL scan codes (key codes as a fallback), the engine's own
  modifiers and repeats (queued keys dropped on a focus change); WndProc's
  focus (the window's focus at creation included), activation, mute,
  enter/leave, resize and close handling (one quit per close); Win32Mouse's cursor and capture rules (capture
  through SDL's mouse grab; SDL system cursors, the .ANI cursors not loaded);
  committed text to the IME manager's attached window as GWM_IME_CHAR, SDL
  text input on only while a text gadget is attached, its area the gadget's,
  Enter during a composition left to the input method (no real input method
  tried). KEY_KANJI has no SDL scan code.
  OpenAL Soft: MilesAudioManager's logic over OpenAL sources, WAVE (PCM, IMA
  ADPCM) decoded natively and MP3 through libmpg123, sample completion polled
  each update (the next portion or loop of a sound starts up to a frame late;
  permanent single-file loops loop on the source), streams refilled by a
  thread of their own, OpenAL's inverse distance clamped rolloff (not
  compared with Miles'), PitchShift on 3D samples only (as Miles), file
  lengths by Miles' measured rules, speaker type kept but not applied, no
  "Mono Delay" filter. Movies (batch 42): getHandleForBink() is the manager's
  movie output (rtsmovie::AudioDevice) for the native video player's
  channels (headless-milestone.md, batch 42); upstream's FFmpegVideoPlayer
  `RTS_USE_OPENAL` path, defined by no build, stays unused.
- Headless audio lengths: the native headless AudioManagerDummy answers 0 for
  file lengths, which scripts turn into logic frames; Windows' `-headless`
  (MilesAudioManagerDummy) answers Miles' lengths. Both answer FALSE for
  music loops. Not changed (batch 25: no replay asks for a length before its
  first check); the OpenAL decoders now give Miles' exact lengths if needed.
- Headless device layer (`Core/GameEngineDevice/Source/HeadlessDevice/`, batch 14; it moved from `Tests/Native/Headless/device/`): what a native process
  supplies instead of the W3D, Win32 and Miles devices and WinMain. It
  implements engine interfaces (GameEngine, GameClient, GameLogic,
  TerrainLogic, ModuleFactory, Display, TerrainVisual, InGameUI,
  SnowManager) with no device and defines the renderer/device globals with
  their no-device values; it stands in for no engine code. With `-headless`
  (how the native drivers run) `GameClient::init` creates no keyboard and uses
  the engine's dummy window manager, font library, display string manager and
  mouse, so the layer's keyboard, mouse and window manager overrides are not
  reached. Since batch 12 it also has the W3D half of `WorldHeightMap` without
  textures, a terrain logic answering ground height, cliff and line-of-sight
  queries over the logic height map (the W3D render object's arithmetic), and
  null draw modules registered under the 19 W3D draw module names (any field
  accepted, ConditionState blocks skipped).
- Map files: their Unicode strings are UTF-16 units (DataChunk), decoded
  through `Common/WideCharWire.h` natively; directory listings name files as
  Win32LocalFileSystem does (the directory as given, backslashes), which
  MapCache relies on.
- Replay simulation workers: posix_spawn with a non-blocking output pipe; no
  job object, so a worker outlives an abruptly killed parent.
- Sockets: BSD sockets under the WinSock names (`Utility/socket_compat.h`);
  WinSock error codes are the errno values. Ping uses unprivileged ICMP
  datagram sockets (Linux: within `net.ipv4.ping_group_range`). The local
  chat address comes from a connected UDP socket (Windows: SNMP MIB-II). DNS
  lookups that Windows runs on a thread (patch check, FTP) are synchronous.
- No input method editor (a null IME manager), no embedded web browser (the
  URL table only), no tool DLLs (DebugWindow/ParticleEditor probes go through
  dlopen and find nothing), no Win9x font fallbacks, no keyboard layout probe
  (French key names follow the game language only), no World Builder launch.
- Save, replay and date display: directory listings through the local file
  system (extensions match without case, as FindFirstFile), dates through
  strftime (`%x`, 24-hour `%H:%M`), the desktop is `$HOME/Desktop`.
- WWDownload's registry, like the engine's, reports nothing natively.

- `ThreadClass::Stop` timeout: the worker is detached and logged (Windows
  force-kills it). See [thread lifecycle](linux-thread-lifecycle.md).
- `ThreadClass::running` lives in the control block shared with the worker,
  so a detached worker may keep reading it after its object is deleted.
- A ThreadClass deleted while a detached worker of it still runs keeps its
  memory until that worker returns (the worker frees it); the destructor logs
  this. The worker calls Thread_Function through a pointer the owner resolved
  in Execute, so it never loads the vptr of an object being destroyed.
- Assertions: `RTS_ASSERT_POLICY=abort|log|ignore`, default `abort`, read once
  at the first assertion. See [Linux amd64](linux-amd64.md).
- Allocator alignment: the largest of `alignof(std::max_align_t)`,
  `__STDCPP_DEFAULT_NEW_ALIGNMENT__` and `__BIGGEST_ALIGNMENT__` (16 on x86_64
  and arm64 Linux and macOS; more with -mavx2/-mavx512f). Windows keeps 8.
- WideChar on the wire: `wchar_t` is 4 bytes natively, 2 on Windows. Replays
  (WIDECHAR GameMessage arguments, header strings), network chat text and
  Zero Hour's quoted-printable strings (preferences, map cache) are written
  and read as UTF-16 units through `Common/WideCharWire.h` (as Xfer strings
  and the LAN wire already are), so the bytes match Windows; a non-BMP
  character is a surrogate pair. Map file strings (DataChunk) and the
  language filter's word list use UTF-16 units too since batch 12. Remaining
  4-byte paths (the wide File methods, GameSpy text) are listed in the
  [headless milestone](headless-milestone.md) (batch 9).
- Dict pairs: natively the pair array is aligned after its 6-byte header
  (Windows keeps the original, misaligned layout; it is never serialized).
- macOS specifics (fixed by inspection, built and run since batch 53): `timeGetTime` uses
  `CLOCK_MONOTONIC` (no `CLOCK_BOOTTIME`), WWMath/WWLib link without a RESCAN
  group, INI Reals use sscanf with libc++ (no float `from_chars` before LLVM 20
  or on older deployment targets).
- `native_headless_main` takes the client instance (exit 3 when another
  single-instance client runs) and fails on any assertion after the startup
  parse that the test did not declare.
- Instance lock: `$XDG_RUNTIME_DIR/<guid>.lock`, else `$TMPDIR` (or `/tmp`)
  `/<guid>-<uid>.lock`.
