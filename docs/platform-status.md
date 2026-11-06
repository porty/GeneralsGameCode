# Native platform status

The native (non-Windows) port targets 64-bit Linux and macOS on x86_64 and arm64.
The portable foundation (debug/profile/WWLib libraries, allocator, LZHL,
Unicode and engine-boundary tests) and a headless startup slice build natively.
`native_headless_main` runs the production startup order through the command
line, the archive file system, GlobalData, GameLOD, Water/Weather, GameText,
the science, multiplayer, terrain and road INI, GlobalLanguage, a
device-free audio manager, the function lexicon and module factory (headless
registries), the message stream, the sides list, the rank, player template
and upgrade stores with the INI CRC, then the team factory and player list
(the game client, AI and logic are skipped), and stops before the recorder;
it is not a playable game ([headless milestone](headless-milestone.md)).
Windows 32-bit (VC6, MSVC, MinGW) remains the reference build. Progress
towards a native game build is measured by
[native compile coverage](native-compile-coverage.md): 638 of 778 game units
compile natively (batch 10), which says nothing yet about linking or running
them.

"Run" below means the native tests were executed on that host and passed;
"compiled" means only compilation (or cross-compilation) was checked. No CI
runner has executed any of these jobs, so the CI matrix is not evidence.

| Host | Preset | What was checked | Status |
| --- | --- | --- | --- |
| Linux x86_64 | `linux-amd64-experimental` + `-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON` | `ctest -R '^native_'` with GCC (ASan+UBSan, and release with the real allocator) and Clang (debug), with and without precompiled headers; Tests/Memory, Tests/LZHL, Tests/Unicode standalone under ASan+UBSan | Run locally |
| Linux arm64 | `linux-arm64-experimental` | Clang cross build (Debian arm64 sysroot) of `native_cpu_detect_test` and its libraries, run under qemu-aarch64 user mode (batch 6) | One test run under emulation; the rest not built |
| macOS arm64 | `macos-arm64-experimental` | `clang --target=arm64-apple-darwin -c` of the architecture-specific headers (intrin_compat.h, SimulationFloatingPoint.h) with freestanding stand-in headers; no macOS SDK | Compiled (headers only); never run |
| macOS x86_64 | `macos-x86_64-experimental` | as above with `--target=x86_64-apple-darwin` | Compiled (headers only); never run |
| macOS universal | `CMAKE_OSX_ARCHITECTURES="x86_64;arm64"` | configure check accepts the list (tested with `cmake -P`); code is selected per architecture by predefined macros | Never configured on macOS |
| Windows i686 | MinGW-w64 toolchain | `-fsyntax-only` of the touched engine units; `-E` output compared with the previous batch; object symbol sets for split units; the Windows references in `Tests/Native/Reference` (original code and, where rewritten, the new Windows branch) run under Wine | Compiled (syntax only) and reference code run under Wine; no full Windows link or game run; VC6 and MSVC not available here |

The new presets enable the foundation tests and build `native_tests`:

```sh
cmake --preset macos-arm64-experimental
cmake --build --preset macos-arm64-experimental
ctest --preset macos-arm64-experimental
```

Precompiled headers with Clang: Clang 19 with libstdc++ fails any unit that
includes `<string>` after a PCH containing `<stdlib.h>` but not `<string>`
("reference to '__builtin_va_list' is ambiguous", then `__va_list_tag *`
conversion errors; `-fsyntax-only` passes). This is independent of the
forced includes. `Precompiled/precompiled.h`, the first entry of every PCH
here, now includes `<string>` under Clang with libstdc++; Linux Clang builds
with PCH pass the native tests. Apple Clang uses libc++ and was not tested;
if it fails, configure with `-DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON`.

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
- Process arguments before main (`Utility/process_arguments.h`, CommandLine's
  native source for `__argc/__argv`): `/proc/self/cmdline`, `_NSGetArgc/_NSGetArgv`
  (macOS path not compiled yet).
- Timed mutex locks: `pthread_mutex_clocklock` where available, otherwise
  `pthread_mutex_timedlock`; macOS polls `trylock` against a steady deadline.
- Simulation floating point (`Common/SimulationFloatingPoint.h`): x87 control
  word and MXCSR on x86, FPCR/FPSR on arm64, a compile error elsewhere. This makes
  one architecture repeatable; it does not make results bit-identical across
  architectures, and no test compares them.
- Symbol exports for `dladdr` stack names: executables opt in with
  `rts_export_debug_symbols()` (CMake `ENABLE_EXPORTS`).

## Native runtime policies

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
  character is a surrogate pair. Remaining 4-byte paths (DataChunk map
  strings, LanguageFilter, the wide File methods, GameSpy text) are listed in
  the [headless milestone](headless-milestone.md) (batch 9).
- Dict pairs: natively the pair array is aligned after its 6-byte header
  (Windows keeps the original, misaligned layout; it is never serialized).
- macOS specifics fixed by inspection only (never built): `timeGetTime` uses
  `CLOCK_MONOTONIC` (no `CLOCK_BOOTTIME`), WWMath/WWLib link without a RESCAN
  group, INI Reals use sscanf with libc++ (no float `from_chars` before LLVM 20
  or on older deployment targets).
- `native_headless_main` takes the client instance (exit 3 when another
  single-instance client runs) and fails on any assertion after the startup
  parse that the test did not declare.
- Instance lock: `$XDG_RUNTIME_DIR/<guid>.lock`, else `$TMPDIR` (or `/tmp`)
  `/<guid>-<uid>.lock`.
