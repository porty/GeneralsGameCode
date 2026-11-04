# Native platform status

The native (non-Windows) port targets 64-bit Linux and macOS on x86_64 and arm64.
The portable foundation (debug/profile/WWLib libraries, allocator, LZHL,
Unicode and engine-boundary tests) and a headless startup slice build natively.
`native_headless_main` runs the production startup order through the command
line, the archive file system and the GlobalData INI load, and stops before the
Water/Weather INI; it is not a playable game
([headless milestone](headless-milestone.md)). Windows 32-bit (VC6, MSVC, MinGW)
remains the reference build.

| Host | Preset | Foundation tests | Status |
| --- | --- | --- | --- |
| Linux x86_64 | `linux-amd64-experimental` + `-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON` | GCC with ASan/UBSan, Clang | Verified locally and in CI |
| Linux arm64 | `linux-arm64-experimental` | CI job only | Not yet run |
| macOS arm64 | `macos-arm64-experimental` | CI job only | Not yet run |
| macOS x86_64 | `macos-x86_64-experimental` | CI job only | Not yet run |

The new presets enable the foundation tests and build `native_tests`:

```sh
cmake --preset macos-arm64-experimental -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON
cmake --build --preset macos-arm64-experimental
ctest --preset macos-arm64-experimental
```

Clang currently rejects the forced-include headers placed in front of a
precompiled header (a `va_list` mismatch), so Clang builds, including Apple
Clang, should disable precompiled headers until that is fixed.

## Per-OS leaves

- Thread ids (`Utility/thread_compat.h`): Linux `gettid`, macOS
  `pthread_threadid_np` (low 31 bits), otherwise a process-local counter.
- Executable path (`Utility/executable_path.h`): `/proc/self/exe`,
  `_NSGetExecutablePath`, `GetModuleFileNameA`.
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
- Assertions: `RTS_ASSERT_POLICY=abort|log|ignore`, default `abort`. See
  [Linux amd64](linux-amd64.md).
