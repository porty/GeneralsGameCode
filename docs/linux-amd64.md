# Experimental native Linux amd64

See the [implementation plan](linux-amd64-plan.md) for staged work, ABI requirements and acceptance gates. Linux arm64 and macOS presets for the portable foundation are described in [platform status](platform-status.md).

This is port development infrastructure, not a working game release. The preset selects Zero Hour and disables the authoring tools. It does not use vcpkg or select a Windows toolchain.

On Linux x86-64, provide CMake 3.28 or newer, Ninja, a native C and C++ compiler, Git, and `file`. Configuration may download dependencies and therefore needs network access. No packages are installed by the check. Use a fresh build directory when changing compilers or toolchains.

```sh
cmake --preset linux-amd64-experimental
cmake --build --preset linux-amd64-experimental --parallel 2
```

Alternatively, configure, validate the compiler probe and build in a separate directory:

```sh
./scripts/linux-amd64-check.sh
JOBS=4 BUILD_DIR=build/my-linux-check ./scripts/linux-amd64-check.sh
```

The script defaults to two build jobs and accepts 1–64 via `JOBS`. It checks that the compiler ABI probe is 64-bit x86-64 ELF. After a successful build it also checks that `GeneralsMD/generalszh` is an x86-64 ELF executable. This check expects the default empty output suffix. That probe is a compiler test, not a game artifact; a successful probe or configure does not establish that a game executable was built or runs.

The investigation found Windows platform and DirectX dependencies in the game build, as well as Linux LP64, Unicode serialization, alignment, networking and determinism concerns. Work is ongoing and builds may fail. Milestones are native foundation and ABI checks, a headless Zero Hour executable, rendered gameplay, feature coverage, and separately validated multiplayer and compatibility. Retail compatibility is not established. See `build/linux-amd64-investigation/REPORT.md` when available for the investigation details.

## Foundation implemented

The native `core_debug` and `core_profile_legacy` library targets build independently of the game. Native logging supports stderr (`con` and `ods`), flat/split files, bounded ring buffers, timestamps, log copying, and current-stack traces with module/symbol names. Debug addresses and numeric formatting preserve 64-bit values. Native assertions terminate with a diagnostic by default; `RTS_ASSERT_POLICY=log` continues past every hit ("ignore once") and `RTS_ASSERT_POLICY=ignore` continues and skips that site afterwards ("ignore always"). Unset or unknown values abort, which is what CI and the tests rely on. The policy covers `DASSERT`/non-fatal `DCRASH` in the debug library and `DEBUG_CRASH` in `Lib/Debug.cpp`; Windows keeps its dialog. Fatal errors (`DCRASH_RELEASE`) flush bounded logs and exit regardless of the policy.

High-level profile counters, ranges and elapsed-time blocks use steady-clock nanoseconds. The old function-entry instrumentation, Windows named-pipe logger, interactive console input, Windows exception-context decoding and source-line symbol resolution are unavailable. Native faults use the operating system's normal core/debugger handling. Memory dumps require readable input buffers. Legacy profiling block display scaling and labels are unchanged.

The targeted Linux tests can be built without building the game or fetching Google Test:

```sh
cmake --preset linux-amd64-experimental -B build/linux-foundation \
  -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON \
  -DRTS_BUILD_OPTION_DEBUG=ON -DRTS_BUILD_OPTION_PROFILE=ON
cmake --build build/linux-foundation --target native_tests --parallel 2
ctest --test-dir build/linux-foundation --output-on-failure -R '^native_'
```

`native_tests` builds every executable defined in `Tests/Native`, plus the allocator (`Tests/Memory`) and LZHL (`Tests/LZHL`) suites, which this gate adds as subdirectories with `native_memory_` and `native_` test-name prefixes. `native_lan_wire_layout` regenerates the packed `LANMessage` probe with `Tests/Native/lan_wire_layout.py` and compiles it with the configured compiler. Both suites remain usable standalone with their original test names.

`RTS_BUILD_NATIVE_FOUNDATION_TESTS` independently enables these native tests; it does not require `RTS_BUILD_OPTION_TESTS`, which controls the separate general test suite.

The tests cover integer widths, thread identity, sleep/clock progression, 64-bit log formatting and stack addresses, bounded log output, profiling counters and range append, elapsed timing, and fatal-log flushing. The common logger test covers callbacks, concurrent output, file rotation, shutdown/reinitialization, ignored crashes and abort behavior. Each foundation test run preserves its logs in a unique `/tmp/generals-foundation-test-*` directory.

For AddressSanitizer and UndefinedBehaviorSanitizer, add `-DRTS_BUILD_OPTION_ASAN=ON -DCMAKE_CXX_FLAGS=-fsanitize=undefined -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=undefined` when configuring, rebuild the test targets, and run CTest with `ASAN_OPTIONS=detect_leaks=0`. Leak detection is excluded because these legacy libraries intentionally retain process-lifetime registrations and buffers; this is not a leak-clean claim. Address and undefined-behavior checks remain enabled.

Validation of this foundation passed with native GCC 14.2, with debug/profile features enabled under ASan/UBSan, and with debug/profile features disabled in Release. The two library targets also cross-compiled for Windows i686 with MinGW; a Windows runtime and VC6 regression pass remain outstanding. The common `Lib/Debug.cpp` logger now supports native console/file output, executable-relative log paths, recursive locking and crash callbacks. WWDebug has native diagnostics and system-error formatting; WWMath keeps Direct3D conversions Windows-only. `core_libraries`, `core_wwdebug`, `core_wwmath`, `core_wwlib` and `core_compression` compile natively. Compilation alone does not establish runtime correctness: WWLib still contains pre-existing Unix thread lifecycle stubs, and compression needs LP64 and file-format compatibility checks (LZHL defaults its 32-bit types to `long`).

The native game build now reaches failures in the Direct3D renderer (`d3d8.h`), MiniDumper (`DbgHelpLoader.h`), WWDownload (Winsock, process APIs and registry), and the engine precompiled header (`atlbase.h`). The next substantial milestone is separating Windows renderer/platform dependencies from a headless engine target, with real native threading and services. No native game executable has been produced; the full-game check is currently expected to fail at the documented dependencies.

At the earlier common-library validation stage, the then-existing three native tests passed with debug/profile enabled under ASan/UBSan (leak detection excluded as above), and with both disabled. The changed common logger, WWDebug and Direct3D matrix-conversion translation units also compiled for Windows i686 using MinGW. That pass initially hit a GameMath SSE compiler-option mismatch (resolved for the library CI gate below with explicit SSE2 flags); Windows runtime and VC6 validation are still outstanding. Validation logs are retained under `build/linux-amd64-investigation/common/` when available.

## Native synchronization and linking

Windows Direct3D, DbgHelp, Miles and Uniscribe link dependencies are now conditional in the common WWVegas interface. This allows native consumers of the portable libraries to link; it does not port the renderer or audio backends.

WWLib `MutexClass` and `CriticalSectionClass` now use recursive pthread mutexes on Unix. Mutex acquisition supports nonblocking, timed and indefinite waits; unexpected pthread errors terminate with a diagnostic. Named mutexes remain process-local on Unix, and timed waits use a monotonic deadline when pthread_mutex_clocklock is available; otherwise pthread_mutex_timedlock uses a realtime deadline that can be affected by wall-clock changes. Thread creation, stopping and scheduling in `ThreadClass` still need implementation.

At the subsequent synchronization validation stage, all five then-current native tests passed with debug/profile enabled under ASan/UBSan and with both disabled. The changed mutex source also cross-compiled for Windows i686. The synchronization test links the actual `core_wwlib` archive and checks exclusion, recursive locking, timeouts, RAII release and acquisition from other threads. The WWDebug test checks bounded system-error messages, errno, assertion callbacks and abort behavior.

## Next headless milestone

Create a separate native entry point and a bounded simulation target rather than reusing `WinMain.cpp`. The existing `-headless` command-line option still touches DX8 state and relies on parts of `GameClient`; it is not an independent server build. Split the simulation source/dependency set in `GeneralsMD/Code/GameEngine/CMakeLists.txt`, separate the Windows headers in `Core/GameEngine/Include/Precompiled/PreRTS.h`, and exclude the COM browser, WWDownload and Windows crash dumper at both their targets and callers. Real native thread lifecycle, filesystem/assets, timing and subsystem initialization must be established before claiming a working simulation update or map/replay execution.

## Review fixes and current validation

The integrated suite now has nine tests (eight executables, with the foundation executable also exercising `default.dbgcmd`). All nine passed with debug/profile ON under ASan/UBSan and with debug/profile OFF. Leak detection remains excluded as described above. Tests now cover startup commands after static registration, a known exported stack frame, thread-service fail-fast behavior, HRESULT width, recursive common logging, failed unlimited-log writes, copy collisions, native filename expansion and assertion aborts.

GCC applications must call `Debug::Initialize()` after command-group registration; relevant existing entrypoints have been updated. Initialization is idempotent. Native executable symbol exports allow `dladdr` to identify exported application frames, but hidden/stripped symbols, inline frames and source-line resolution remain limitations.

Native flat-log `*e` intentionally expands to the executable basename, placing default logs in the working directory; Windows retains its full-module-path behavior. The common `Lib` logger retains executable-relative logs and now reports open failures to stderr. Installed programs should select writable paths explicitly rather than assume their installation directory is writable. A failed native flat-log stream reports its I/O error once; lost unlimited output is discarded safely so later writes cannot overrun the buffer.

The foundation CI workflow includes Linux debug/profile ON and OFF sanitizer jobs and a MinGW i686 library compile job. Local MinGW compilation uses `-msse2` for GameMath. Windows legacy profiling must remain OFF under MinGW because it uses MSVC inline assembly; this does not disable high-level profiling in the native Linux checks. Hosted CI has not run and no changes have been pushed. Windows runtime, VC6, complete game linking and Windows x64 remain unverified.

The native thread execution fail-fast stub has now been replaced by the bounded
[lifecycle implementation](linux-thread-lifecycle.md). A Stop timeout detaches
the worker and logs (Windows force-kills); non-owner lifecycle calls deliberately
abort; nonzero priorities remain unsupported. This
supersedes the historical thread-stub statements above, without expanding the
native engine or headless support boundary.

## Allocator lifecycle gate

The standalone allocator tests exercise the production allocator with always-active checks, including in Release. Run the release and sanitizer configurations in separate directories:

```sh
cmake -S Tests/Memory -B build/allocator-release -DCMAKE_BUILD_TYPE=Release
cmake --build build/allocator-release --parallel 2 --target check_allocator
cmake -S Tests/Memory -B build/allocator-sanitizers -DCMAKE_BUILD_TYPE=RelWithDebInfo -DALLOCATOR_SANITIZERS=ON
cmake --build build/allocator-sanitizers --parallel 2 --target check_allocator
```

The foundation workflow runs both configurations. Hosted workflow execution remains unverified.

## Compression regression verification

At base commit `a45e163d0ad1c06026aafff7c94512a8a6bdfbc0`, `core_compression` and the current foundation test targets rebuilt successfully with debug/profile ON and OFF, both with ASan and UBSan; all 11 native CTest cases passed in each configuration (leak detection disabled as above). The standalone allocator `check_allocator` target passed all eight tests in Release and in RelWithDebInfo with ASan/UBSan. The standalone LZHL compatibility and Nox decompression tests passed with ASan/UBSan, including the 21 Windows fixture comparisons and plaintext checks.

Concurrent, uncommitted Unicode changes to engine Xfer sources were present during this verification, so the worktree was not a pristine snapshot of that commit. Compression and allocator sources were unchanged. This is a local Linux result, not a Windows runtime or hosted CI result.
