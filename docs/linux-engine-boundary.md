# First native simulation slice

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

## CURRENT: production unit diagnostic probes

`native_probe_GameEngine` and `native_probe_GameLogic` are excluded-from-ALL
object targets for the actual Zero Hour sources, without service substitutions.
Their non-Windows dependency entry is Common/PortableEngineDependencies.h;
Windows retains PreRTS. This is a diagnostic boundary, not a completed portable
engine. No object or link-import inventory exists yet because compilation fails.
View.h no longer includes camera.h: it uses PlaneClass and collision constants
from its remaining explicit headers, and declares no CameraClass dependency.
All view/client contracts remain present.

Reproduce (GNU native compiler):

```sh
cmake -S . -B build/linux-amd64-check -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
cmake --build build/linux-amd64-check --target native_probe_GameEngine -j2
cmake --build build/linux-amd64-check --target native_probe_GameLogic -j2
cmake --build build/linux-amd64-check --target native_foundation_test native_simulation_spatial_test -j2
ctest --test-dir build/linux-amd64-check -R '^(native_foundation|native_simulation_spatial)$' --output-on-failure
```

Both probes still fail truthfully. KeyDefs now declares the historical scan-code
values numerically, preserving all 113 KEY-to-DIK mappings and the Windows
DirectInput include path. Audit found no direct DIK uses in the remaining
GeneralsMD GameEngine sources. The native key-code test asserts every numeric
mapping; compiling the same test with x86_64-w64-mingw32-g++ also asserts each
mapping against the installed real dinput.h. Both pass.

The pinned Gamespy FetchContent checkout contains include/gamespy/gp/gp.h;
its production gsinterface target supplies both include roots and SDK compile
definitions. Both probes now consume that interface rather than fabricated SDK
headers or networking exclusions.

GameEngine now stops at Core GameNetwork/WOLBrowser/WebBrowser.h:46, atlbase.h.
This requires a deliberate browser-service boundary around its ATL/COM contract.
GameLogic passes the Gamespy include and exposes missing fundamental Real/Bool
in Lib/BaseFunctions.h and RealRange.h, followed by further transitive type and
container diagnostics. Neither production unit has compiled successfully; these
are diagnostic object targets, not runtime or startup validation. Foundation,
spatial and exhaustive key-code regression tests pass (three CTest tests).
No startup ordering changed and no assets are needed for these compile checks.

Next asset verification must identify the installation edition, language, retail
patch and source compatibility (not yet established), enumerate BIG archives and
loose overrides with sizes and hashes, and check archive precedence and filename
case against every startup INI request listed above. A complete required manifest
cannot yet be asserted. Actual archive opening and required model lookup must pass
before claiming startup; maps/replays need separate workload manifests. No assets
or synthetic INIs were used in these compile probes.

## Follow-up production probe audit

GameEngine.cpp includes WebBrowser only on Windows now. Its only browser creation
line (638 before subsequent edits) is commented out; no active browser requests,
update or shutdown calls exist in this unit. The Windows ATL module declarations,
constructor Init and destructor Term are Windows-only too. Native probes therefore
exclude COM lifecycle without providing COM substitutes. This is only the native
production-unit diagnostic boundary, not a runnable offline engine feature or a
browser-request API. Unsupported request reporting in UI/browser consumers remains
unimplemented; those consumers are outside these object targets. Windows retains
its original include and module lifecycle. Client model state is unchanged.

BaseFunctions now consumes existing BasePrecomp types and declares cmath;
RealRange receives Real/Bool through that contract. View explicitly declares
ViewportClass and UnicodeString declares cwchar. Both actual probes were rerun
with -j2 after these changes and still fail. Larger boundaries now visible:
GameState.h:247-248 and Recorder.h:146 expose SYSTEMTIME in save/replay contracts;
ClientInstance.h:51 exposes HANDLE; GameEngine.cpp's window title path exposes
HWND/SetWindowText. LANAPI.h:272 rejects native LANMessage size, requiring a wire
layout audit rather than disabling its assertion. GameLogic.cpp:215-223 requires
Windows floating-point reset/status/precision controls: preserving simulation
precision needs an explicit platform implementation and determinism validation.
ZoneBlock.h:50-51 uses __fastcall. Gamespy gsplatform.h:427 conflicts with
Utility/string_compat.h's C++ linkage for _strlwr. AsciiString.h:523,530 still
requires _stricmp compatibility. These diagnostics preclude object/link success;
no startup, archive or simulation execution is claimed.

MinGW C++20 syntax validation of RealRange (transitively BaseFunctions) passes
with the production forced precompiled header and utility include roots. Native
foundation, spatial and exhaustive key-code tests pass. Full Windows GameEngine
validation still requires ATL, unavailable in MinGW. No assets used.

## Floating-point setup follow-up

Zero Hour GameLogic now calls a narrow Linux amd64 helper, with checked fenv
reset and hardware control readback; failure aborts instead of continuing with an
unknown environment. Windows retains its original code (isolated function compiled
with i686 MinGW). The old CHOP comment is misleading: active code selects nearest,
24-bit x87 precision after _fpreset. The Linux contract clears flags, masks all
exceptions, selects nearest in both units, resets the x87 stack, and uses gradual
underflow (SSE FTZ/DAZ off). Controls affect the calling thread only. x87 precision
does not change SSE precision or establish retail deterministic compatibility.
Existing reset call sites remain in initialization, update/load and reset paths;
SimulationMathCrc also calls setFPMode but still has a Windows-only _fpreset tail.
Original Generals is outside this change.

The new native_simulation_floating_point test perturbs rounding, flags and FTZ/DAZ,
checks hardware controls and repeated reset, and verifies child-thread changes do
not modify the parent. It passes normally and with ASan/UBSan. Foundation, spatial
and key-code tests pass. A full CTest attempt also found nine other executables
unbuilt in this directory; that attempt is not a full-suite pass.

Both production probes were rerun, and neither compiles yet. Shared blockers:
AsciiString _stricmp, incomplete ViewportClass in View.h, SYSTEMTIME in GameState
and Recorder. GameLogic additionally exposes __fastcall in ZoneBlock. GameEngine
exposes HANDLE in ClientInstance, gameTitle, HWND/ApplicationHWnd and additional
Windows startup dependencies. These require real type/service ownership decisions,
not aliases hiding unsupported functionality. No assets are needed for these probes.

## Header follow-up

AsciiString now calls POSIX strcasecmp on native platforms; View includes the
actual WW3D2 camera definition required for its default ViewportClass argument.
ZoneBlock consumes a narrow compiler compatibility header preserving Windows
compiler calling conventions. The Gamespy _strlwr declaration now agrees with
the utility inline function's C linkage. Both actual probes were rerun with -j2;
remaining exact diagnostics are in probes/native-header-followup.log.
The timestamp migration inventory and distinct replay/save field orders are in
probes/timestamp-usage.txt. No timestamp alias or window service stub was added.
Foundation, spatial, key and FP CTests pass (4/4). The standalone
CompilerStringCompatibilityTest compiles and runs with native GCC and compiles
with i686 MinGW. FP CRC cleanup remains pending because the simulation helper's
24-bit precision is not the trailing CRT reset's default precision contract.
