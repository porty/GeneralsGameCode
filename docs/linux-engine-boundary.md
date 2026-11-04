# First native simulation slice

> Startup status and the current link closure now live in
> [headless-milestone.md](headless-milestone.md); sections below are history.

The direct-call inventory is in linux-client-inventory.md. It is a bounded inventory,
not a complete transitive client separation proof. GameClient.h's headless contract
explicitly retains the Display asset manager, terrain and bridge model state.
LaserUpdate::update uses findDrawableByID for parent/target state; destruction and
save restoration of drawable IDs (GarrisonContain, PrisonBehavior) require stable
identity and ownership. GameLogic::setFrame updates client time. Object movement
notifies terrain state. These are not renderer calls that can safely disappear.
Scorch and preload requests are presentation candidates, pending downstream audit.

## Selected boundary and evidence

native_simulation_spatial compiles the actual Core DiscreteCircle.cpp. PartitionManager.cpp
uses it at lines 4048, 4176, 4202, 4235, 4268 and 4301 for spatial cell traversal.
The header now declares its vector and integer dependencies. Windows retains PreRTS;
Linux does not consume that Windows precompiled umbrella. Multiplication replaces
one negative signed shift without changing the Bresenham recurrence.
This target supports circle edge generation and scanline callbacks only. Engine
startup, devices, maps and replay execution are unavailable; there is no engine main.

GNU 14.2 build initially diagnosed missing Utility/compat.h and then missing Int
when using Lib/BaseType.h. The correct defining header is Precompiled/BaseTypes.h.
The completed static archive's nm -u output contains only C++ allocation/exception
and memcpy/memmove runtime imports, no GameClient, Windows or renderer imports.
The linked test runs radii 0..32, checks center inclusion and reflected callback
coverage, including the radius-zero single cell. This is not a bounded game update.

Reproduce with RTS_BUILD_NATIVE_FOUNDATION_TESTS=ON, build target
native_simulation_spatial_test with -j2, then ctest -R '^native_simulation_spatial$'.

## Startup graph and remaining blockers

Main selects WinMain.cpp; z_gameengine links corei_gameengine_private,
corei_gameengine_public, zi_always and publicly z_wwvegas. The core device interface
injects device sources and corei_main, with optional FFmpeg. This is not yet a
portable simulation target graph. PreRTS includes shlobj, snmp, vfw, wininet,
winreg and dinput unconditionally. A full engine compile remains blocked there.
CommandLine::parseHeadless still changes DX8Wrapper window state. Existing
headless branches select dummy radar/ghost/window services and omit keyboard,
mouse and scenes; they do not remove the client model/asset dependency.

GameEngine::init creates filesystem and name keys before local filesystem,
then archive filesystem (explicit ordering requirement), then loads GameData,
Water, Weather, Science and Multiplayer configuration. Its destructor calls
TheSubsystemList->shutdownAll before deleting filesystem and remaining managers.
A native entry must also preserve WinMain memory setup, command-line/version
setup and teardown ordering; none has been extracted here.

## Assets and roots

Assets become necessary at archive filesystem initialization and the subsequent
GameData loads in GameEngine.cpp:438-448, before client initialization or a frame.
Actual requested logical directories include Data/INI/Default/GameData,
Data/INI/GameData, Data/INI/Default/Water, Data/INI/Water,
Data/INI/Default/Weather, Data/INI/Weather, Data/INI/Default/Science,
Data/INI/Science and multiplayer counterparts. These may resolve through archives;
creating empty directories or synthetic INI files is not a valid startup test.
The required set is Zero Hour data matching the selected source/config version;
no exact retail patch compatibility or complete archive manifest is established.
Model assets remain necessary even headless. Maps/replays add workload-specific data.

Propose an explicit read-only installation asset root for archive/loose lookup,
with a separate writable user root for options, saves, replays and logs. This is a
proposal, not implemented path routing: current relative paths and Windows user
folder discovery still need auditing, including case sensitivity and archive
precedence. No proprietary files were copied. Unicode serialization integration,
real BIG/loose-file validation, complete initialization/shutdown and deterministic
simulation remain gates. Existing allocator/compression/foundation tests do not
satisfy them. A complete transitive client symbol inventory, exact version/asset
manifest and full engine compiler diagnostics remain follow-up work.

## Current production boundary (supersedes earlier probe diagnostics)

Both actual `native_probe_GameEngine` and `native_probe_GameLogic` compile with
GNU native C++ in build/linux-amd64-check, with -j2. No executable is linked.
The complete demangled undefined object imports, grouped by subsystem, are in
[the link inventory](probes/native-link-inventory.md). Grouping is a navigation aid;
imports shared between subsystems still require their actual implementation.

GameEngine's window-title helper, its ClientInstance include and invocation are
Windows-only. Windows retains both ANSI and Unicode title updates and instance
suffix behavior. Native headless has no window and emits a diagnostic that desktop
instance management and title updates are disabled; it supplies no instance IDs,
mutex handles or successful OS substitutes. The unused HWND extern was removed.
ClientInstance owns Windows named mutex acquisition and closure. Other consumers
remain Debug initialization/log suffixes, OptionPreferences filenames, CommandLine
multi-instance flags and IPEnumeration address selection. Those paths still need
explicit native policy before they can join a native startup target. Disabling the
window helper does not implement those services or authorize shared writable roots.

Next minimal link target: an excluded-from-ALL diagnostic executable linking these
two actual objects plus production foundation libraries (core_libraries,
core_profile_legacy, core_debug, core_config, deps_utility and Threads), with a
clearly diagnostic entry point. Capture the residual linker errors before adding
actual subsystem implementations in initialization order. It must not be presented
as an engine: filesystem/archive/configuration, subsystem lifecycle, client/model,
network/replay and simulation imports remain. No model or asset contracts were
removed. A real startup entry must preserve allocator and shutdown ownership.

Foundation, spatial, exhaustive key-code, floating-point and timestamp tests pass
(5/5). Builds used at most two jobs. Full Windows GameEngine compile remains
unavailable here because ATL is absent; the guarded title body is unchanged.
Archive initialization is not runnable yet and assets are not requested.

## Retained production link diagnostic

`native_engine_link_diagnostic` is now excluded from ALL and explicitly includes
both production object units and the production foundation libraries. Its entry
retains volatile member pointers to GameEngine::update and GameLogic::update;
these references keep their method sections live even with section GC. It does
not initialize or run a headless game. Build with `cmake --build
build/linux-amd64-check --target native_engine_link_diagnostic -j2`.
The entry compiles; the executable link fails on real engine dependencies.
The failing link is expected current diagnostic behavior, not a successful
executable validation. Raw linker transcripts are not committed (they are
ignored under `docs/probes/*.log`); regenerate one by redirecting the build
output above, and see probes/native-link-inventory.md for the summarized imports.
The five focused foundation/spatial/key-code/floating-point/timestamp regressions
passed after this addition. No subsystem implementation or asset runtime has
been validated by this diagnostic. Filesystem/name-key/archive startup and root
routing remain unfinished; assets are not the current blocker.

## Real startup string/name slice

native_startup_strings builds production AsciiString, UnicodeString, UTF conversion,
GameMemory, NameKeyGenerator and SubsystemInterface. Windows retains PreRTS.
Native explicit includes avoid rendering; the unused Xfer umbrella was removed.
The test registers real critical sections and the application's allocator callbacks,
including a factory-owned NameKeyBucketPool. It scopes strings and names before
shutdownMemoryManager; the production allocator retains its process-lifetime policy.
No name/string/allocator implementations or globals are substituted.

native_startup_strings_test checks repeated IDs, case-sensitive separation,
canonical lowercase lookup, reverse lookup, exact polynomial hash collisions,
ASCII copy-on-write and Unicode copy/concatenation through the real allocator.
CTest and check_native_startup_strings run it. The library takes the engine's
core_config, so RTS_BUILD_OPTION_ASAN (with UBSan from CMAKE_CXX_FLAGS) instruments
it like the rest of the build and selects GameMemoryNull.cpp. Builds used -j2. CI builds the new runnable target.
Hidden library visibility allows section collection despite the project's
export-dynamic flag; uncalled INI parsing still requires production INI at integration.

The engine diagnostic includes this library and its link still fails;
probes/native-strings-symbol-delta.md summarizes the unique imports resolved
relative to the prior (uncommitted) transcript. This is no engine executable.
Next filesystem closure requires FileSystem.cpp, LocalFileSystem.cpp/LocalFile.cpp,
ArchiveFileSystem.cpp, BIGFileSystem.cpp, ArchiveFile.cpp and StreamingArchiveFile.cpp,
plus a chosen real device backend (StdLocalFileSystem/StdLocalFile versus Win32).
INI loading and archive precedence/root routing remain integration dependencies.
Assets are not needed for this test. Windows PreRTS compilation remains unverified
in this slice because the existing full Windows boundary requires ATL.
