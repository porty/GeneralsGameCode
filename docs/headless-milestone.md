# Headless native Zero Hour startup milestone

Goal: a native (Linux/macOS, 64-bit) process that runs the production Zero Hour
startup sequence headless, using production subsystem code, as far as the
ported closure allows. Probes and inventories are not progress unless a linked,
tested target grows.

Measure: `native_engine_link_diagnostic` (`build/linux-amd64-check`),
unique unresolved symbols, counted by `Tests/Native/link_diagnostic_count.py`.
Until batch 10 it linked the GameEngine.cpp + GameLogic.cpp objects plus the
ported slices: 608 at batch 3 ([delta](probes/native-strings-symbol-delta.md)),
594 after batch 4, 593 after batch 5, 575 after batch 7, 548 after batch 8,
603 after batch 9. Since batch 11 it links **every z_gameengine object**
without the headless device layer: **19** unresolved, all owned by the
renderer, the W3D/Win32 devices or WinMain, none by engine code (batch 11);
**20** in batch 12 (`build/linux-amd64-release`, -O2: WorldHeightMap's map data
moved into the engine, which now names the device half's destructor/vtable and
lighting chunk). With the device layer the whole engine links
(`native_engine_link_check`, a CTest test since batch 12),
`native_headless_engine` runs the production `GameEngine::init`, and
`native_headless_map` loads a synthetic map and spawns objects (batch 12).

## Startup order to reproduce

From `GeneralsMD/Code/Main/WinMain.cpp`, `Common/GameMain.cpp` and
`GameEngine::init`. Status: **linked** = built into a runnable native target
and tested; **compiles** = production object compiles natively but is not in a
linked target; **open** = not attempted or blocked.

| # | Step | Production source | Status |
|---|------|-------------------|--------|
| 1 | `Debug::Initialize`, four critical sections, `GameDebugInit` | core_debug, CriticalSection.h, Debug.cpp | linked (production Debug.cpp since batch 7) |
| 2 | `initMemoryManager` + pool/DMA tables | GameMemory.cpp, GameMemoryInit.cpp, CriticalSection.cpp | linked |
| 3 | `CommandLine::parseCommandLineForStartup` -> `createGlobalData` | CommandLine.cpp, GlobalData.cpp, WorkingDirectory.cpp, ClientInstance.cpp | linked |
| 4 | Window/minidump/ClientInstance | WinMain.cpp | skipped headless (Windows-only by design) |
| 5 | `TheVersion` | version.cpp | linked |
| 6 | `GameMain`: `TheFramePacer`, `CreateGameEngine` | GameMain.cpp, FramePacer.cpp, a native GameEngine subclass | linked and run: `headless::GameEngine` (Headless/device/) since batch 11 |
| 7 | `TheSubsystemList`, `InitRandom` | SubsystemInterface.cpp, RandomValue.cpp | linked |
| 8 | `TheFileSystem = createFileSystem()` | FileSystem.cpp | linked |
| 9 | `TheNameKeyGenerator` | NameKeyGenerator.cpp | linked |
| 10 | `TheCommandList` | MessageStream.cpp | linked (messages since batch 9) |
| 11 | `XferCRC` | Xfer.cpp, XferCRC.cpp | linked (UpgradeCenter native since batch 8); GameState map paths are an unported owner |
| 12 | `TheLocalFileSystem` | LocalFileSystem.cpp, LocalFile.cpp, StdLocalFileSystem.cpp, StdLocalFile.cpp | linked |
| 13 | `TheArchiveFileSystem` (after 12) | ArchiveFileSystem.cpp, ArchiveFile.cpp, BIGFileSystem.cpp, RAMFile.cpp, StreamingArchiveFile.cpp, registry.cpp | linked |
| 14 | GlobalData INI (`Data\INI\Default\GameData`, `Data\INI\GameData`) | INI.cpp, INIGameData.cpp, GlobalData.cpp | linked, into the INI CRC |
| 15 | `parseCommandLineForEngineInit`, `loadMods`, `GameLODManager` | CommandLine.cpp, BIGFileSystem.cpp, GameLOD.cpp | linked |
| 16 | Water/Weather INI, GameText, Science, Multiplayer, Terrain, Roads, GlobalLanguage | INIWater, Water, Snow, GameText, LanguageFilter, Science, GlobalLanguage | linked (Multiplayer, Terrain, Roads since batch 8) |
| 17 | Audio (headless dummy), FunctionLexicon, ModuleFactory, MessageStream, SidesList | GameAudio.cpp + AudioManagerDummy, FunctionLexicon.cpp, ModuleFactory.cpp, MessageStream.cpp, SidesList.cpp | TheAudio linked (batch 8); FunctionLexicon and ModuleFactory with headless registries, MessageStream, SidesList linked (batch 9); CaveSystem open |
| 18 | Templates and stores (Rank..ThingFactory, Upgrade) | GameLogic/Common | Rank, PlayerTemplate, Upgrade linked (batch 8); particle..armor stores, BuildAssistant, ThingFactory open |
| 19 | GameClient (headless), AI, GameLogic, teams, players, recorder, radar dummy | GameClient/GameLogic, Team.cpp, PlayerList.cpp | linked and run in `native_headless_engine` (batch 11): the production GameClient over the headless device classes, AI, GameLogic, crates, recorder, RadarDummy |
| 20 | MetaMap, ActionManager, GameState, GameResultsQueue | various | linked and run (batch 11) |

Batch 11: `native_headless_engine` runs every step above through the
production `GameEngine::init` (steps 7-20, all 46 subsystems) over synthetic
data, three `GameEngine::update` frames and the teardown. The table's
per-step "linked" entries for steps 1-18 referred to the startup slices;
since batch 12 every test (including `native_headless_main`) links the
engine library itself and the slices are gone.

Teardown mirrors this: `~GameEngine` resets, `shutdownAll`, deletes the
non-subsystem singletons, then WinMain deletes `TheVersion` and calls
`shutdownMemoryManager` before clearing the critical sections.

## Batch 4 scope

1. Split `PreRTS.h` into `PreRTSPortable.h` (no Windows/ATL/STLport
   assumptions) and `PreRTSWindows.h`; `PreRTS.h` remains the Windows umbrella.
2. Link steps 8, 12 and 13 into a native library with the real Std device
   backend and test them against synthetic `.big`/`.ini` fixtures written by
   the test (no retail assets).
3. Add `native_headless_main`: steps 1, 2, 7, 8, 9, 12, 13 in WinMain/GameEngine
   order and the reverse teardown, with `--selftest`.
4. Re-measure the 608 baseline and rank the next blockers.

Step 14 (INI + GlobalData) is the next gate: it is the first point where the
closure jumps from "engine foundation" to "every data-driven subsystem".

## Batch 4 results

Targets (all in `native_tests`, run by the Linux Foundation CI job):

- `native_startup_filesystem` (library): steps 8, 12, 13 plus registry.cpp.
- `native_startup_runtime` (objects): GameMemoryInit.cpp, CriticalSection.cpp.
- `native_headless_startup` (objects): the step ordering
  (`Tests/Native/Headless/headless_startup.cpp`) and `unported_owners.cpp`
  (now `Headless/unported/`, a static library),
  which holds the null globals whose owners are not linked yet
  (`TheSubsystemList`: GameEngine.cpp; `TheAudio`: GameAudio.cpp;
  `TheWritableGlobalData`: GlobalData.cpp).
- `native_startup_filesystem_test`: synthetic BIG and loose fixtures written to
  a scratch root; archive lookup, case folding, loose-over-archive precedence,
  token reading, seek, merged listings, file info and writes.
- `native_headless_main`: steps 1, 2, 7 (list only), 8, 9, 12, 13 and the
  teardown. `--selftest` passes over a synthetic `INIZH.big`; `--root DIR`
  exits 1 when `Data\INI\Default\GameData.ini` does not resolve (tested).

Native policies introduced: registry lookups report "not found" (defaults
apply); BIGFileSystem logs rather than asserts when the Generals install path
is unknown; `MemoryPools.ini` is read from `Data/INI` next to the executable.

Closure: `native_engine_link_diagnostic` now also links the file-system slice
and runtime objects: **594** unique unresolved symbols (was 608). Resolved:
FileSystem ctor/doesFileExist/getFileInfo, `GetRegistryLanguage`, the three
file-system globals, the four critical-section globals and the three user pool
callbacks. GameEngine.cpp references little of the file layer directly; the
drop is small because most of the closure is behind INI-driven stores.

Top remaining owners by referencing functions in GameEngine.cpp/GameLogic.cpp
(`ld` "in function" count; one function can need several symbols):

| Owner | Dependents | Symbols | Recommendation |
|-------|-----------:|--------:|----------------|
| GameNetwork/Network.cpp (`TheNetwork`) | 12 | 1 | Stub: headless needs only the null global; move it to a portable TU, keep Winsock/GameSpy Windows-only |
| GameLogic/Object/Object.cpp | 12 | 15 | Port with Thing/ThingFactory/PartitionManager as one simulation block, after INI |
| Common/FramePacer.cpp | 10 | 12 | Port next (242 lines, needed by GameMain); it includes View.h, GameLogic.h and NetworkInterface.h, so measure its closure first |
| GameLogic/AI/AI.cpp | 10 | 4 | Port with the simulation block |
| GameLogic/ScriptEngine/ScriptEngine.cpp | 9 | 12 | Port with the simulation block |

Next after these: TerrainLogic (9), Thing (9), ThingFactory (8),
MessageStream (7, also step 10), Mouse (7: stub, headless has no input),
Recorder (7), GameClient/Drawable/InGameUI/Display (DX8/WW3D2: stub through a
headless client, do not port), GameAudio (Miles: port GameAudio.cpp and add a
non-Miles dummy AudioManager; `MilesAudioManagerDummy` derives from the Miles
manager), GUI window manager/ControlBar (stub). Bink is not in this closure.

The critical path is not the largest owner: GameEngine::init stops at step 14.
INI.cpp alone has 172 imports because `theTypeTable` names every block parser,
and GlobalData.cpp needs WW3D2 headers through View.h. Next batch: make INI.cpp
link (split the block table out of the tokenizer/field parsers, or link the
stores it names), then GlobalData.cpp and CommandLine.cpp, which completes
WinMain step 3 and GameEngine step 14.

### Known gaps (batch 4; resolved or restated in batch 5)

- The slices did not link `core_config` (fixed in batch 5).
- The `-fno-sanitize=vptr` exemption: see batch 5.
- `native_headless_main` opens no retail data in tests; real-asset startup is
  unverified. Clang-built tests pass; macOS and arm64 are CI-only.

### 32-bit assumptions in touched code

Fixed: `GameMemoryInit` pool-name `sscanf` was unbounded. Listed, not changed:
- `LocalFile::seek/size/position` and `File` use `Int`; `ftell` (`long`) is
  narrowed. BIG offsets/sizes are 32-bit by format (retail reads 2 GB max).
- `StdLocalFileSystem::getFileInfo` splits a 64-bit size correctly, but its
  timestamp is a `file_clock` count, not Windows FILETIME (existing TODO).
- Pool and DMA counts in `GameMemoryInit*.inl` are tuned for 32-bit object
  sizes; 64-bit objects are larger, so the tables need re-measuring (capacity,
  not correctness).
- No pointer/int casts or size-dependent structs were found in the file layer;
  the BIG header structs are pinned by `static_assert` (16 and 8 bytes).

## Batch 5 results

Commits: build configuration, INI split, GlobalData + command line,
FramePacer/TheNetwork, pool report (this document is the sixth).

### Build configuration

The slices link `core_config` and `core_libraries` like `corei_always`
(`rts_native_startup_slice` in `Tests/Native/startup_strings.cmake`), so
`RTS_BUILD_OPTION_DEBUG`, the logging/crashing switches, memory-pool options and
`RTS_FLAGS` reach them; ASan comes from `RTS_BUILD_OPTION_ASAN` and UBSan from
`CMAKE_CXX_FLAGS`. ASan builds select `GameMemoryNull.cpp` as the engine does.
`NATIVE_STARTUP_SANITIZERS` is gone. `Headless/game_debug_native.cpp` provides
`GameDebugInit` (production's needs the DX8 window, input and client instance):
console logging, asserts per `RTS_ASSERT_POLICY`.

UBSan's vptr check stays off for the slices (`-fno-sanitize=vptr`, any
compiler). Tried and measured: defining key functions of unported classes so
their typeinfo exists. It works for classes with empty production destructors
(AudioEventRTS, Xfer) under GCC, but:
- Clang (ASan+UBSan, `build/b5-clang-asan`): live code calls virtuals on Xfer
  (`INI::readLine`) and AudioManager (BIGFileSystem); the key-function stand-in
  emits a vtable that names every virtual, so it needs Xfer.cpp (ScienceStore,
  UpgradeCenter, GameState) and GameAudio.cpp.
- GCC with ASan keeps every UBSan type descriptor of a linked unit alive, so
  each unit needs typeinfo of every class it names, called or not; GlobalData's
  closure added Player, PlayerList, GameLogic, ScriptEngine, DisplayString,
  PlayerTemplateStore, GameInfo, ObjectModule and AcademyStats.
Re-enable for Clang once Xfer.cpp and GameAudio.cpp are native.

### INI

`INI.cpp` is the reader (line handling, block dispatch, primitive field
parsers). `INIBlockTable.cpp` holds `theTypeTable` and `findINIBlockParse`
(moved verbatim; MinGW i686 objects: same 62 table relocations in the same
order, same INI symbols plus `findINIBlockParse`). `INIStoreFields.cpp` holds
the field parsers that resolve names through stores. Natively each executable
supplies `findINIBlockParse`: `Headless/ini_block_table.cpp` lists `GameData`;
`native_startup_ini_test` uses synthetic blocks. Fixed:
`getNextQuotedAsciiString` read `buff[-1]` after a lone opening quote (ASan
stack-buffer-underflow, reproduced by the test).

### GlobalData and the command line

`native_headless_main` parses the production command line in both phases
(`CommandLine::setProcessArguments` replaces the CRT `__argc/__argv` natively),
always with `-headless`; `--root DIR` is `-setCwd DIR` (default: the
executable's directory, as on Windows). It creates `TheVersion`, `TheFramePacer`,
then loads `Data\INI\Default\GameData` and `Data\INI\GameData` through
`initSubsystem`, `parseCustomDefinition`, `GameDataDebug` (RTS_DEBUG, required as
in production), `parseCommandLineForEngineInit` and `loadMods`. `--selftest`
checks a default value, an override, `-win`, `-xres` applied after INI, the
frame limit reaching the pacer, and a user data folder inside the fixture.

Native policies: user data folder `$XDG_DATA_HOME` or `~/.local/share`
(macOS `~/Library/Application Support`) plus the registry-default leaf;
double-click time 500 ms; exe CRC over `getExecutablePath`; working directory
via getcwd/chdir; ClientInstance's named mutex is a flock on
`$XDG_RUNTIME_DIR/<guid>[-n].lock`, else `$TMPDIR/<guid>[-n]-<uid>.lock` (batch 6: per user); IPEnumeration uses BSD sockets without WSAStartup;
FrameRateLimit counts `steady_clock` nanoseconds. Production splits:
`WeaponBonus.cpp` (from Weapon.cpp), `texturefiltermode.cpp` (from
texturefilter.cpp), `NetworkInterface.cpp` (`TheNetwork`, from Network.cpp).
Null owners/aborting members in `Headless/unported/` (batch 6: the
`native_unported_owners` static library, one member per owner): TheAudio,
TheGameLogic, TheScriptEngine, TheTacticalView, `GameLogic::isGamePaused`,
`ScriptEngine::isTimeFast`, and RTS_DEBUG option globals.

Not done: the INI CRC (`XferCRC`, step 11) is not computed, so multiplayer INI
checks are meaningless natively.

### Closure

`native_engine_link_diagnostic` now also links the INI, GlobalData and
FramePacer slices: **593** unique unresolved symbols (594 at batch start, 592
after the build-configuration commit, 605 after GlobalData, 593 after
FramePacer). The total falls slowly because each newly linked unit exposes its
own imports (22 for the GlobalData closure: Money -> AcademyStats/audio,
OptionPreferences -> GameLOD/map lookups, INI -> random variables and damage
names). Imports made directly by GameEngine.cpp/GameLogic.cpp fell from 317
to **296**.

Next blockers on the GameEngine::init path (direct import counts):

| # | Owner | Symbols | Recommendation |
|---|-------|--------:|----------------|
| 1 | Xfer.cpp + XferCRC.cpp | 5 | Port; Xfer's virtual xferScienceType/xferUpgradeMask/xferMapName need ScienceStore and UpgradeCenter (port, they are INI stores on the path anyway) and GameState's map-path helpers (split or stub) |
| 2 | RandomValue.cpp (`InitRandom`), MessageStream.cpp (`TheCommandList`) | 2 + 2 | Port (steps 7 and 10) |
| 3 | GameLOD.cpp (`GameLODManager`, `parseReallyLowMHz`) | 3 | Port; OptionPreferences already references it |
| 4 | GameText.cpp, GlobalLanguage.cpp; Water/Weather blocks | 2+ | Port with a native file-backed GameText; add WaterSet/Weather to the native block table (step 16) |
| 5 | Object, Player, PlayerList, Thing, PartitionManager | 15, 11, 8, 4, 5 | The simulation block (unchanged recommendation), after the INI stores |

### 64-bit audit of touched code

Fixed: `BOGUSPTR` cast pointers to `unsigned int` (did not compile for 64-bit
with DEBUG_CRASHING). Checked, no change needed: `parseBitInInt32` already
casts user data through `uintptr_t`; `FieldParse::offset` (Int) holds
`offsetof`; no `long`, pointer/int casts or size-dependent structs in the
touched units; CRC, FrameRateLimit (Int64) and IPEnumeration (4-byte check)
are width-safe. Listed, not changed:
- `INI::scanInt/scanUnsignedInt` parse into Int64 and narrow with
  `static_cast`: out-of-range values wrap (`2147483648` -> INT_MIN, `-1` as
  unsigned -> 4294967295) on every platform. VC6's sscanf path is not
  bit-identical for out-of-range input; retail data has none known.
- `INI::parseBitString32` shifts `1 << bitIndex`, undefined for flag lists
  longer than 32 names (not 64-bit specific).
- Native `_MAX_PATH` is 260: longer working directories or executable paths
  fail `getcwd`/`getExecutablePath` and fall back as on Windows errors.
- `-mod` used `stat` on the engine path, which could contain backslashes
  natively (fixed in batch 6: backslashes are normalized).
- The exe CRC is of the native binary, so it never matches a Windows build.
- Memory pools: counts in `GameMemoryInitPools_*.inl` are per-object, sizes are
  `sizeof` at creation, so 64-bit only grows initial blocks. `--pool-report`
  writes the production usage CSV; the headless startup touches about a dozen
  pools, so re-tuning needs a real-data session (deferred).

### Unverified

macOS and arm64 (CI only), VC6 (MinGW i686 `-fsyntax-only` and object
comparisons only; no MSVC build here), a full Windows link, and startup over
real Zero Hour data.

## Batch 6 (review fixes)

Fixes from a review of batches 1-5; see [platform status](platform-status.md)
for what was run and what was only compiled.

- arm64 `_rdtsc` reads CNTVCT_EL0, not the PMU cycle counter; CPUID probing
  is x86 only. `native_cpu_detect` passes under qemu-aarch64.
- Allocator alignment follows `__STDCPP_DEFAULT_NEW_ALIGNMENT__` (16 on arm64
  macOS, where `max_align_t` is 8) and `__BIGGEST_ALIGNMENT__`; Tests/Memory
  checks the compiler's value, not the production constant.
- `initMemoryManager` ends the native bootstrap window before
  `GAME_DEBUG_INIT`, so an allocating `GameDebugInit` no longer aborts
  (DebugW3D reproduces it). Production `Common/System/Debug.cpp` is still
  not linked natively: its `GameDebugInit` parses the command line from the
  first allocation, before `main` can pass the arguments natively (see
  `Headless/game_debug_native.cpp`). It compiles natively once its window,
  message-box and stack-dump calls are guarded; that change is not committed.
- `ThreadClass::running` moved into the shared control block, and Execute
  has a started handshake.
- `PreRTSConfig.h` selects the STLport allocator before either PreRTS half,
  and the Windows umbrella no longer includes the 13 portable C headers a
  second time. The original PreRTS.h claimed a token-identical result, which
  held for MinGW preprocessing only because of include guards; the include
  list itself now matches the original.
- NOXLZH trailing input: empty blocks followed by a block with data are
  rejected; padding is still accepted.
- Hygiene: `native_unported_owners` static library (per-owner members); a
  per-user instance lock with a clear error; the user data folder created
  with its parents; `-mod` backslashes normalized; `RTS_ASSERT_POLICY` read
  once; `headless::Startup` frees its argument copies before the memory
  manager shuts down (found by the new `native_startup_paths`).
- Universal macOS architectures are accepted; Clang precompiled headers work
  with libstdc++ (see platform status).

Deferred: a native GameDebugInit that matches production (needs
OS-provided process arguments before `main`), arm64 and macOS runs, VC6/MSVC
builds.

## Batch 7 results

Commits: INI CRC (Xfer/XferCRC), RandomValue, MessageStream + GameLOD,
water/weather/text/science/language, production Debug.cpp, vptr re-measure,
INI 32-bit fixes; this document is the eighth.

`native_headless_main --selftest` now runs GameEngine::init through
TheGlobalLanguageData (steps 1-16 above except the multiplayer, terrain and
road INI) and computes the INI CRC over GlobalData, Water, Weather and Science.

### Windows references (`Tests/Native/Reference`)

As in Tests/Unicode: `extract_original.py` copies the original EA definitions
verbatim from the initial source drop (`3d0ee53a0`), the captures compile them
with i686 MinGW (C++98) and `reference.sh` runs them under Wine and diffs the
committed output. No retail data.
- `xfer_crc_windows.txt`: original XferCRC, Xfer typed members and
  INI::readLine over synthetic inputs (`xfer_crc_inputs.h`): raw tails of
  length 0..9, typed values, the 16-byte upgrade mask, INI files and the
  selftest's startup sequence. `native_xfer_crc` compares the production code
  (INI files through the real INI::load); `--selftest` requires the reference
  "startup" CRC (0xF7C49578).
- `random_windows.txt`: original generator, seeding, Int/Real draws of the
  logic, client and audio streams, a 200000-draw run and the seed CRC, with the
  x87 control word setFPMode sets (24-bit, nearest), built at -O0 and -O2 (same
  output). `native_random_value` matches it bit for bit on x86_64 (SSE),
  including Real draws and the seed that carries through all six words.
  Client/audio draws with lo >= hi changed upstream (they return hi without
  drawing), so only lo < hi is compared for those streams.

### Production code now native

Xfer.cpp, XferCRC.cpp, Science.cpp, KindOf.cpp, INIStoreFields.cpp,
RandomValue.cpp, MessageStream.cpp, GameLOD.cpp, INIWater.cpp, Water.cpp,
Snow.cpp, GameText.cpp, LanguageFilter.cpp, GlobalLanguage.cpp, Debug.cpp.
New null owners/aborting members: TheUpgradeCenter (+ firstUpgradeTemplate,
findUpgrade; Upgrade.cpp holds AudioEventRTS members and caches images),
TheGameState (+ the map path helpers), TheGameClient, TheTerrainVisual,
ThePlayerList, TheDisplay, TheKeyboard (+ resetKeys), TheMouse. The
game_text owner is gone. Headless implementations: `testMinimumRequirements`
(CPU/memory via CPUDetectClass, no chipset) and WinMain's globals
(`main_globals.cpp`).

### GameDebugInit and the command line

Production Debug.cpp replaced `game_debug_native.cpp`. Its GameDebugInit
parses the startup command line from the first allocation, which precedes main
in RTS_DEBUG builds with the game allocator (`linux-foundation`). CommandLine
now reads the arguments from the OS when main has not set them
(`Utility/process_arguments.h`: `/proc/self/cmdline`, `_NSGetArgc/_NSGetArgv`;
malloc'd, never the game allocator; `native_process_arguments`), and
`setProcessArguments` re-parses a startup phase that already ran.
Consequences, all production behaviour: the environment is read at process
start (GlobalData's user data folder), GameDebugInit takes the client instance
lock and opens `DebugLogFile*.txt` next to the executable, and asserts are
ignored once `-headless` is parsed (RTS_ASSERT_POLICY still applies to tests
without -headless). `native_headless_main` is therefore a launcher: it prepares
the game command line and fixture environment and runs itself with `--run`;
`native_startup_paths` runs each case as a new process; `native_startup_strings`
keeps a minimal GameDebugInit (its pool table has no GlobalData pools).

### UBSan vptr

Re-measured on Clang (b5-clang-asan) with the exemption removed: Xfer's
typeinfo now links, but UpgradeTemplate/UpgradeCenter, Player/PlayerList,
GameState, GameLogic, ScriptEngine, AudioManager, GameClient, TerrainVisual,
View, Mouse and Keyboard typeinfo is still missing. The exemption stays for
both compilers (comment in `startup_strings.cmake`).

### Closure

`native_engine_link_diagnostic` (`build/linux-amd64-check`): **575** unique
unresolved symbols (593 at batch start, re-measured on `c89050460` with the
same count); imports made directly by GameEngine.cpp/GameLogic.cpp: **263**
(296). 37 resolved, 19 newly exposed, mostly store lookups named by
INIStoreFields.cpp (Armor, DamageFX, FXList, OCL, ParticleSystem,
SpecialPower, Weapon, Anim2D, MappedImage), AudioEventRTS,
UpgradeCenter/GameState members and `Player::hasScience`.

Direct imports by owner: Object 15, Player 11, PlayerList 8, Dict 7,
GameInfo 6, then PartitionManager, SidesList, ScriptEngine, Recorder,
Pathfinder, ControlBar 5 each.

Next blockers on the GameEngine::init path:

| # | Owner | Recommendation |
|---|-------|----------------|
| 1 | MultiplayerSettings, TerrainTypes, TerrainRoads (the skipped CRC'd INI) | Port; completes the INI CRC order up to the language |
| 2 | GameAudio.cpp + a non-Miles headless AudioManager; AudioEventRTS.cpp | Port (step 17: TheAudio; unblocks Upgrade.cpp and Clang vptr for AudioManager) |
| 3 | Upgrade.cpp (UpgradeCenter) | Port after 2; needs TheMappedImageCollection (null owner is enough headless) |
| 4 | PlayerList/Player | Port with the simulation block; GameMessage (TheCommandList) and Science prerequisites need it |
| 5 | FunctionLexicon, ModuleFactory, then the template stores (Rank..ThingFactory: Object, Thing, PartitionManager) | The simulation block, as recommended since batch 4 |

Recommended batch 8: items 1-3 (multiplayer/terrain/road INI, a headless
AudioManager with GameAudio.cpp and AudioEventRTS.cpp, Upgrade.cpp), then
re-measure the Clang vptr exemption and start the store block (FunctionLexicon,
ModuleFactory, RankInfoStore, PlayerTemplateStore).

### 32/64-bit audit of touched code

Fixed:
- XferCRC loaded 4-byte blocks through a misaligned `UnsignedInt*` (UB; INI
  lines and strings): memcpy, same values.
- RandomValue: `hi - lo + 1` and `+ lo` overflowed Int for the full range and
  lo > hi (UBSan): unsigned arithmetic, same values (reference-tested);
  InitRandom() narrows time_t explicitly to its low 32 bits.
- GameText read UTF-16 CSF strings into the WideChar buffer (4 bytes
  natively): decoded via LegacyUnicode, surrogate pairs become one wchar_t;
  lengths and label counts bounded; `static_assert(sizeof(CSFHeader) == 24)`.
- INI integers (listed in batch 5): magnitudes up to 2^32 - 1 convert modulo
  2^32 as before; larger ones (wrapped through Int64 or saturated by strtoll)
  are INI_INVALID_DATA. The sscanf path (VC6) is unchanged.
- `parseBitString32` (listed in batch 5): `1u << index`; a name past bit 31 is
  an invalid name list.
- GetRegistryLanguage's cached string is never destroyed (its static
  destructor freed through a null allocator after shutdown with
  DISABLE_GAMEMEMORY).

Checked, no change: Xfer's typed members use fixed-width types; the
RETAIL_COMPATIBLE_CRC upgrade mask hashes the first 16 bytes of
`bitset<512>`, byte-identical for 32- and 64-bit words on little-endian
(reference-tested); XferCRC is endian-neutral; GameLOD's MemValueType is 64-bit
except VC6; CRC (crc.cpp) is byte-wise.

Listed, not changed:
- `GameMessageArgumentType::wChar` is WideChar, 4 bytes natively: Recorder.cpp
  writes `sizeof(arg.wChar)` into replays and NetPacketStructs.cpp sizes
  wide-char arguments with `sizeof(WideChar)`, so native replays and packets
  with wide-char arguments differ from Windows. Fix with the recorder/network
  port (write 2-byte units).
- Static engine objects holding AsciiStrings (e.g. `WaterSettings[]`) are
  destroyed after shutdownMemoryManager. The game allocator survives this by
  initializing before main; with the null allocator the frees go through a null
  TheDynamicMemoryAllocator. The headless startup resets `WaterSettings[]`;
  the general pattern remains (Generals' registry.cpp has the same cache).
- Real draws match the MinGW x87 reference; VC6 code generation itself was not
  run.

### Verified / not verified

Run here: `ctest -R '^native_'` (42 tests) under GCC ASan+UBSan
(`linux-amd64-experimental`), Clang ASan+UBSan (`b5-clang-asan`), GCC debug
with the game allocator and pre-main init (`linux-foundation`) and GCC release
options (`linux-amd64-check`), no UBSan reports in the logs; the Windows
references rebuilt under Wine. MinGW i686 `-fsyntax-only` of every touched
engine unit; MinGW debug and release `-E` output identical to batch start
(file names and line numbers aside) except the intended XferCRC, RandomValue,
GameText, INI and registry changes.
Not verified: VC6/MSVC builds and a Windows run of the changed units, macOS
(the `_NSGetArgv` path was not compiled), arm64 for this batch, startup over
real Zero Hour data. Tests/Memory and Tests/LZHL ran inside the `^native_`
set (11 tests) in both sanitizer builds; Tests/Unicode standalone passed with
UNICODE_SANITIZERS under GCC and Clang, and its Wine reference still matches.

## Batch 8 results

Commits: multiplayer/terrain/road INI, GameAudio with a headless audio
manager, upgrade/rank/player template stores, vptr re-measure, WideChar wire
boundary, two follow-up fixes (block table for two tests, RTS_DEBUG-only
override), and this document.

`native_headless_main --selftest` now runs GameEngine::init through
TheUpgradeCenter: steps 1-16, TheAudio, TheRankInfoStore,
ThePlayerTemplateStore and TheUpgradeCenter, reporting FunctionLexicon,
ModuleFactory, MessageStream, SidesList, CaveSystem and the particle..armor
stores, BuildAssistant and ThingFactory as skipped. The INI CRC covers
GameData, Water, Weather, Science, Multiplayer, Terrain, Roads, Rank,
PlayerTemplate and Upgrade and must equal the Windows reference "startup"
value (0x1D59F5DF, regenerated under Wine from the original code).

### Production code now native

MultiplayerSettings, TerrainTypes, TerrainRoads and their parsers
(INIMultiplayer, INITerrain, INITerrainRoad, INITerrainBridge); GameAudio,
AudioEventRTS, AudioRequest, DynamicAudioEventInfo, GameMusic, GameSounds,
INIAudioEventInfo, INIMiscAudio and WWMath (`native_startup_audio`);
RankInfo, PlayerTemplate, Handicap, Upgrade, INIUpgrade, GameCommon and
AcademyClassification (`native_startup_stores`).

- `AudioManagerDummy` (`Common/AudioManagerDummy.h`, not in any Windows
  target; Windows keeps `MilesAudioManagerDummy`): no device, accepts every
  request and releases it on update, nothing ever plays. Its update does not
  place the listener (no view), and until a player list exists only music and
  ST_EVERYONE events play locally. The selftest loads AudioSettings,
  [Default\]Music, SoundEffects, Speech, Voice and MiscAudio and adds/removes
  events.
- `TheAcademyClassificationTypeNames` moved from AcademyStats.cpp to
  AcademyClassification.cpp (added to the Core engine list); MinGW `-E` of
  AcademyStats differs only by that array (and `NEW` line numbers).
- `Utility/math_compat.h`: `_isnan` natively (compat.h is native-only).
- New null owners/aborting members: TheControlBar, TheMappedImageCollection
  (+ findImageByName), ThePartitionManager (+ shroud status),
  `rts::getObservedOrLocalPlayer`, `Player::isPlayerActive/getRelationship`,
  `PlayerList::getNthPlayer`, `Object::getControllingPlayer`. The UpgradeCenter
  stand-in is gone. (Batch 9 replaced the player, player list and
  GameUtility stand-ins with the production units.)

### UBSan vptr

Re-measured with `-DRTS_NATIVE_SLICE_VPTR_CHECK=ON` (new option): AudioManager,
Xfer and UpgradeCenter typeinfo now link, but Clang still misses 17 classes
(Player, GameLogic, PlayerList, View, Thing, GameClient, Object, GameState,
Drawable, ControlBar, ...) and GCC+ASan those plus DisplayString, Display, the
Thing/template stores, RecorderClass and AcademyStats. The exemption stays for
both (lists in `startup_strings.cmake`).

### WideChar wire boundary (decision)

Decision: WideChar stays `wchar_t` in memory (UTF-32 natively); every
serialization boundary carries UTF-16 units, through `Common/WideCharWire.h`
(on LegacyUnicode, like the Xfer strings and LANWireString). On Windows each
helper is the identity on the units, so bytes are unchanged; a non-BMP
character natively is a surrogate pair on the wire. Done:
- GameMessage WIDECHAR arguments: one UTF-16 unit, 2 bytes in
  NetPacketStructs (size, write, read) and in both games' replay recorder;
  beacon text is sent as units (ControlBarCallback) and joined
  (GameLogic::onSetBeaconText).
- Chat and disconnect chat packets: the length byte counts units (max 255),
  `network::read/writeStringWithoutNull` encode/decode.
- Replay header strings (name, version, build time): `writeUnicodeString`
  writes units + 0 unit (the old `writeFormat(L"%s")` was also a narrow `%s`
  for glibc); `readUnicodeString` reads units, keeps at most 1023, and no
  longer writes past its buffer on unterminated input.
- Tested: `Reference/wide_wire_capture.cpp` (MinGW, Wine) records the
  original bytes for chat, arguments and header strings (incl. the 255 unit
  cut through a surrogate pair) and checks WideCharWire.h writes the same on
  Windows; `native_wide_char_wire` writes the same text natively through
  WideCharWire.h and the production NetPacketStructs.h helpers and reads it back.

Remaining 4-byte paths (not changed in batch 8; each needs the same treatment):
- `QuotedPrintable.cpp`: fixed for Zero Hour in batch 9 (see there); the
  Generals copy is unchanged.
- `DataChunk.cpp` (both games) `DataChunkOutput::writeUnicodeString` /
  `DataChunkInput::readUnicodeString`: `len * sizeof(WideChar)` (map files:
  Dict unicode values, script text).
- `LanguageFilter.cpp`: reads the bad-words file `sizeof(WideChar)` at a time.
- `LocalFile`/`RAMFile` `readWideChar`, `writeFormat(const WideChar*)`,
  `writeChar(const WideChar*)`: `sizeof(WideChar)`; no game caller left after
  this batch, but the API still implies 2 bytes.
- GameSpy (peer/chat/buddy) text conversions: not audited.
- Save games and CRC: already UTF-16 (Xfer, batch 2).

### Closure

`native_engine_link_diagnostic` (`build/linux-amd64-check`): **548** unique
unresolved symbols (575 at batch start, re-measured on `289882576` with the
same count): 32 resolved, 5 newly exposed (`Dict::getReal`,
`ImageCollection::findImageByName`, `PartitionManager::getShroudStatusForPlayer`,
`Player::getRelationship`, `rts::getObservedOrLocalPlayer`). Direct
GameEngine.cpp/GameLogic.cpp imports: **264**, against 265 at batch start by
this batch's counting script (batch 7's method reported 263 for the start; the
one resolved is `typeinfo for AudioEventRTS`). Most direct imports are the AI
state classes GameLogic.cpp names (141).

Unresolved symbols by owner (all referencing units): Object 15, Player 13,
Dict 9, PlayerList 8, GameInfo 6, ScriptEngine 6, Pathfinder 6,
PartitionManager 6, SidesList, RecorderClass, ControlBar 5 each.

Next blockers on the GameEngine::init path:

| # | Owner | Recommendation |
|---|-------|----------------|
| 1 | PlayerList/Player (+ Team, Dict) | Port as one block: GameMessage (TheCommandList), audio locality, science prerequisites and three aborting stand-ins need it |
| 2 | FunctionLexicon, ModuleFactory | Port (step 17); ModuleFactory registers every module type, so measure its closure first and split the registry if it pulls the simulation |
| 3 | MessageStream (TheMessageStream), SidesList, CaveSystem | Port with 1 (SidesList is the map side list players are built from) |
| 4 | Template stores: ParticleSystemManager (headless dummy), FXList, Weapon, OCL, Locomotor, SpecialPower, DamageFX, Armor, BuildAssistant | Port in INI order; most are INI stores whose lookups INIStoreFields already names |
| 5 | ThingFactory/ThingTemplate (+ Object, Thing, PartitionManager) | The simulation block; after 4 |

Recommended batch 9: PlayerList/Player/Team with Dict and SidesList (removing
the batch 8 stand-ins), FunctionLexicon and ModuleFactory (measured first),
TheMessageStream, so GameMessage can be created natively and the replay
recorder's argument path can be tested end to end; then fix
QuotedPrintable's WideChar handling (it is already linked natively).

### 32/64-bit audit of touched code

Checked, no change needed: MultiplayerSettings `0xFF << 24` (defined from
C++14 as the value is representable unsigned; VC6 as before), color count
`size()` to Int; RankInfo's signed/unsigned rank comparisons (guarded by
`rank < 1`); PlayerTemplate counts; Upgrade `xferUser(&m_status,
sizeof(UpgradeStatusType))` (enum with Int underlying type, 4 bytes everywhere);
the upgrade mask (batch 7); audio handles (UnsignedInt), mute bits
(`1u <<`), DynamicAudioEventInfo xfer (fixed-width members); no pointer/int
casts in the touched units. Fixed: the WideChar boundaries above.
Listed: the remaining WideChar paths above; replay header strings of 1024 or
more characters (the original `vswprintf` into 1024 units failed; now they are
written whole).

### Verified / not verified

Run here: `ctest -R '^native_'` (43 tests, Tests/Memory and Tests/LZHL
included) under GCC 14 ASan+UBSan (`linux-amd64-experimental`), Clang 19
ASan+UBSan (`b5-clang-asan`), GCC debug with the game allocator
(`linux-foundation`) and GCC release options (`linux-amd64-check`), no
sanitizer reports; Tests/Unicode standalone with UNICODE_SANITIZERS under GCC
and Clang; `Reference/reference.sh` (xfer CRC, random, wide wire) under Wine.
MinGW i686 `-fsyntax-only` of every touched engine unit (including Recorder.cpp
of both games, NetPacketStructs, ControlBarCallback, GameLogicDispatch, the
new AcademyClassification.cpp and AudioManagerDummy.cpp); MinGW debug `-E`
identical to batch start for the PreRTS-guarded units except `NEW` line
numbers; the WideChar units differ in tokens, and their Windows bytes are
shown identical by the Wine capture, not by a Windows run.
Not verified: VC6/MSVC builds, a full MinGW link (the build directory was not
reconfigured for AcademyClassification.cpp), a Windows run of changed network,
replay or beacon code, Generals (vanilla) beyond syntax, macOS and arm64,
startup over real Zero Hour data, and a native replay or packet round trip
through the Recorder/NetPacket code itself (not linked natively).

## Batch 9 results

Commits: the player block, FunctionLexicon/ModuleFactory, TheMessageStream,
QuotedPrintable, the vptr re-measure, and this document (with
`link_diagnostic_count.py`, the counting script batches 8 and 9 used).

`native_headless_main --selftest` now runs GameEngine::init through
TheAudio, TheFunctionLexicon and TheModuleFactory (headless registries),
TheMessageStream, TheSidesList, the rank and player template stores,
TheUpgradeCenter, then (with TheGameClient, TheAI and TheGameLogic reported as
skipped) TheTeamFactory and ThePlayerList, and stops before TheRecorder. It
sends one message through the stream to TheCommandList and checks the neutral
player is local. The INI CRC is unchanged (no new INI is loaded).

### Production code now native

- Player block (`native_startup_players`): Dict, SidesList, Team, Player,
  PlayerList, and what a Player owns or calls: Energy, MissionStats,
  ScoreKeeper, AcademyStats, Squad, TunnelTracker, ResourceGatheringManager,
  GameUtility, CRCDebug. `Headless/well_known_keys.cpp` instantiates the
  well-known Dict keys (the engine does it in the W3D device's
  WorldHeightMap.cpp). Batch 8's ThePlayerList, Player, PlayerList and
  GameUtility stand-ins are gone.
- `native_startup_factories`: FunctionLexicon.cpp and ModuleFactory.cpp.
- MessageStream.cpp was already linked; TheMessageStream is now created and
  GameMessage can be constructed (it reads the local player).
- New null owners/aborting members (`Headless/unported/`, one member per
  owner): TheAI and AIPlayer (computer players; its two constructors are
  defined by their Itanium ABI names, as a C++ stand-in would need the
  vtable), Drawable, TheGameInfo/GameSlot, TheInGameUI, Pathfinder, TheRadar,
  Script/ScriptList, TheTerrainLogic, Thing, TheThingFactory/ThingTemplate,
  TheVictoryConditions, TheRecorder; more members of Object, ControlBar,
  PartitionManager and ScriptEngine. Every member aborts; the tests reach none.

What the player block can and cannot do natively (blocker for this step):
- Runs: the player list (all slots, the neutral player local), the sides
  list (add, find, `validateSides` repairing a missing default team),
  `Player::initFromDict` (templates, colors, UTF-32 display names, handicap,
  per-player state), player relationships, local player changes, reset.
- Does not run: **team creation**. Every `Team` constructor calls
  `TheScriptEngine->AppendDebugMessage`, so `TeamFactory::initFromSides`, and
  with it `PlayerList::newGame` and `Player::setDefaultTeam`, need
  ScriptEngine.cpp (10.4k lines: its debug-window DLL hooks, ~15
  `GetProcAddress` sites, and the `SPECIAL_SCRIPT_PROFILING` timers are
  Windows-only; its vtable names script execution, so ScriptActions and
  ScriptConditions would be owners). Also blocked: money deposits and energy
  (`AcademyStats::recordIncome` and `Energy` read `TheGameLogic->getFrame()`),
  a player acquiring a science (`TheScriptEngine->notifyOfAcquiredScience`)
  and computer players (`TheAI->getAiData()`, AIPlayer). The tests therefore
  use human sides and templates without starting sciences, and call
  `initFromDict` as `newGame` would. Map files are not read: the sides are
  synthetic dictionaries (SidesList's chunk parser needs DataChunk).

### FunctionLexicon and ModuleFactory (measured, then split)

`FunctionLexicon::init` loads seven tables naming 242 GUI callbacks (every
menu, gadget and window callback); `ModuleFactory::init` registers 205
module classes, whose creation procs name the constructor and vtable of every
behavior, update, body, draw and client module. Neither list can be linked or
stubbed natively short of porting the GUI and the object simulation; the
lookup and the factory name none of it. As INIBlockTable.cpp was split from
INI.cpp, the lists moved verbatim to `FunctionLexiconTables.cpp` and
`ModuleFactoryRegistry.cpp` (Zero Hour only); the MinGW i686 objects of the
two halves define and import exactly the original unit's symbols (232/283
and 4632/864). Natively the headless startup supplies both inits
(`Headless/function_lexicon_tables.cpp`: no tables, validation only;
`Headless/module_registry.cpp`: no module classes yet). `native_factories`
tests the lookup with a device lexicon's tables (device table first for
TABLE_ANY, duplicate addresses rejected, reset) and the factory with a test
module (interface mask per module type, module data from an INI block with
its tag).

### TheMessageStream

`native_message_stream`: typed messages for the local player, an inserted
message, three translators (priority order, attach order for equal
priorities, one destroying a message), the survivors and their arguments in
TheCommandList, translator removal. Beacon text crosses the WideCharWire
boundary as production sends and joins it: one WIDECHAR argument per UTF-16
unit (U+1F600 is a surrogate pair: six units for five native characters),
joined back with `decodeUnits`.

### QuotedPrintable (WideChar)

Zero Hour's `QuotedPrintable.cpp` now defines its Unicode forms over UTF-16LE
units: on Windows the string's own memory, as before; natively the units of
the text (non-BMP characters as surrogate pairs) and back. The byte loops are
unchanged. Memory safety on both platforms, without changing any output the
original produced within its buffers: the encoder's static buffer holds the
up to 1027 characters it could write (its bound was checked once per unit),
and the two decoders, which never advanced their counter, stop at the end of
their buffers. The odd-length Unicode decode still runs on into what an
earlier call left in the static buffer, as on Windows.
Reference: `Reference/quoted_printable_capture.cpp` runs the Windows code as
of `c6be01695` (upstream had made its byte reads unsigned after the initial
drop) and, in its own namespace, the checked-out code's Windows branch, under
Wine; they write the same, and `native_quoted_printable` matches all 39
reference lines natively (accented, CJK, surrogate pair, lone surrogate, zero
low bytes, punctuation, the longest output that fits, malformed and
odd-length input), plus the overflowing inputs and a non-BMP round trip.
Generals' copy is unchanged.

### UBSan vptr

Re-measured with `-DRTS_NATIVE_SLICE_VPTR_CHECK=ON`: every slice executable
still fails to link. Player, PlayerList and Team typeinfo now link, but the
player block names more of the simulation: Clang 19 misses 34 classes
(Object, GameLogic, Thing, ScriptEngine, AIPlayer, ThingTemplate, Script,
ControlBar, ...), GCC 14 with ASan 61. The exemption stays for both (lists in
`startup_strings.cmake`).

### Closure

`native_engine_link_diagnostic` (`build/linux-amd64-check`): **603** unique
unresolved symbols (548 at batch start: batch 8's log of the same code,
recounted with the committed script): 62 resolved (Dict, Player, PlayerList, SidesList, Team,
TheMessageStream, FunctionLexicon/ModuleFactory members, ...), 117 newly
exposed by the player block and the factories: AIPlayer and computer
players, Object members, DataChunk (SidesList and PlayerList map chunks),
ControlBar, ScriptEngine, AI states the Squad/Team code names, and the two
registry inits (`FunctionLexicon::init`, `ModuleFactory::init`, deliberately
not linked into the diagnostic).

Direct GameEngine.cpp/GameLogic.cpp imports: **264** by batch 8's script,
unchanged. That script counts a reference only when its own ld line names a
probe object, which misses every reference ld reports with a source line, so
none of the player block's direct imports was in its 264. Counting each
reference by its "in function" object, direct imports fell from **518** to
**461** (57 resolved). Both are printed by `link_diagnostic_count.py`; use the
second from now on.

Unresolved symbols by group (direct imports in parentheses): AI states and
AIGroup 209 (204), Object/Thing/modules 105 (60), client (ControlBar,
InGameUI, Drawable, DisplayString, ...) 39 (27), ScriptEngine/Scripts 22
(15), AI/AIPlayer/Pathfinder 22 (10), DataChunk 17 (4), PartitionManager 13
(6), GameInfo 6.

Next blockers:

| # | Owner | Why | Recommendation |
|---|-------|-----|----------------|
| 1 | ScriptEngine.cpp + Scripts.cpp | Every Team constructor; `newGame`, default teams, sciences | Port the engine core: guard the debug-window DLL hooks and profiling timers as Windows-only, ScriptActions/ScriptConditions as owners |
| 2 | DataChunk.cpp (with its UTF-16 fix) | Map side/team lists (`SidesList::ParseSidesDataChunk`), Dict chunks | Port with WideChar strings as UTF-16 units (WideCharWire), then load a test-written map chunk into `newGame` |
| 3 | GameLogic (frame, `isInGame`) | Money deposits, Energy, AcademyStats, CRCDebug | GameLogic.cpp is the probe itself (461 direct imports); measure whether its frame/state members can be reached without the AI states, else defer |
| 4 | AI block: TheAI (AIData INI, CRC'd), AIPlayer/AISkirmishPlayer, AIStates (204 direct imports), Pathfinder | Computer players; GameLogic.cpp's largest import group | After 1-3, as one simulation block with Object/Thing |
| 5 | Template stores in INI order, ThingFactory, Object/Thing/PartitionManager | ParticleSystem..Armor stores, BuildAssistant; Object is 51 symbols | Unchanged from batch 8 (#4, #5) |

Recommended batch 10: ScriptEngine.cpp and Scripts.cpp natively (Windows-only
debug hooks guarded, ScriptActions/ScriptConditions as owners) so teams can be
created, then DataChunk.cpp with its WideChar strings as UTF-16 units, and an
end-to-end `PlayerList::newGame` over a sides/teams chunk written by the test
(`SidesList::ParseSidesDataChunk`, default teams, relationships between
teams). Then measure GameLogic's frame dependency before starting the AI
block.

### Known deferrals

- DataChunk (`DataChunkOutput::writeUnicodeString`/`readUnicodeString`:
  `len * sizeof(WideChar)`; map Dict unicode values and script text): not
  linked natively yet; fix when ported (batch 10 candidate).
- LanguageFilter (linked natively): reads the bad-words file
  `sizeof(WideChar)` at a time, so natively it reads 4-byte units of a 2-byte
  file. Not reached by the tests (no bad-words file); fix next to DataChunk.
- `LocalFile`/`RAMFile` `readWideChar`, `writeFormat(const WideChar*)`,
  `writeChar(const WideChar*)`: still `sizeof(WideChar)`; no game caller.
- GameSpy (peer/chat/buddy) wide text: not audited; not built natively.
- Generals (vanilla): QuotedPrintable, FunctionLexicon and ModuleFactory are
  unchanged (the native milestone builds Zero Hour only).

### 32/64-bit audit of touched code

Fixed:
- Dict stored its pairs right after a 6-byte header, misaligning every pair
  (8-byte aligned natively; UBSan reported it on the first Dict). Natively the
  header is aligned to the pairs; Windows keeps the original layout (never
  serialized). `DictPairKeyType`, which holds `key << 8 | type`, has a fixed
  32-bit underlying type where C++11 allows (it exceeded its enumerators'
  range; same size everywhere).
- QuotedPrintable's 4-byte WideChar handling and buffer overruns (above).
- CRCDebug used `CreateDirectory`/`DeleteFile` unconditionally (Windows only
  now; natively the local file system and `std::remove`).
- `__max`/`__min` (MSVC CRT macros used by Player and simulation units) in
  the native-only `math_compat.h`.

Checked, no change needed: the player block's xfer of `TeamID`,
`TeamPrototypeID`, `Relationship`, `ScienceType`, `ObjectID` (32-bit typedefs
or enums with an `Int` underlying type) and `Bool` arrays (`bool`, 1 byte
everywhere); score/mission statistics as `Int` arrays; AcademyStats passes
`this` as callback user data (pointer, no narrowing); FunctionLexicon stores
function pointers as `void*` (same size on every target); GameMessage
WIDECHAR arguments go through WideCharWire (batch 8).

Listed, not changed:
- `ModuleFactory::makeDecoratedNameKey` copies a module name into a 256-byte
  stack buffer with `strcpy` (overflows for names of 255 characters or more;
  not 64-bit specific).
- CRCDebug's `DebugStrings` is a 62.5 MB static array in DEBUG_CRC builds (as
  on Windows).
- Team.cpp's debug dumps print IDs with `%d` (UnsignedInt; values fit).

### Verified / not verified

Run here: `ctest -R '^native_'` (47 tests: Tests/Memory and Tests/LZHL
included) under GCC 14 ASan+UBSan (`linux-amd64-experimental`), Clang 19
ASan+UBSan (`b5-clang-asan`), GCC debug with the game allocator
(`linux-foundation`) and GCC release options (`linux-amd64-check`), no
sanitizer reports in the logs; Tests/Unicode standalone with
UNICODE_SANITIZERS under GCC and Clang; `Reference/reference.sh` (xfer CRC,
random, wide wire, quoted-printable) under Wine. MinGW i686 `-fsyntax-only`
of every touched engine unit; MinGW debug `-E` of the player block units
identical to batch start except `NEW`/`__LINE__` line numbers, the Dict
enum's fixed type and CRCDebug's added `<cstdio>`; the split units' object
symbol sets equal the originals'; QuotedPrintable differs by design (its
Windows output is the Wine capture's evidence).
Not verified: VC6/MSVC builds and a full MinGW link (the split adds two
units to the Zero Hour engine library), a Windows run of the changed units
(QuotedPrintable's Windows branch ran only inside the Wine capture), Generals
(vanilla), macOS and arm64, startup over real Zero Hour data, team creation
and `PlayerList::newGame` (blocked, above).

## Batch 10 results

Commits: four macOS fixes, the ThreadClass lifetime policy, the client
instance and assertion hook in `native_headless_main`, reference provenance
and smaller review fixes, then the compile coverage metric and the shims it
pointed at, and this record.

### Review fixes (batches 6-9)

- macOS, by inspection only (no macOS SDK here): `timeGetTime` falls back to
  `CLOCK_MONOTONIC` where `CLOCK_BOOTTIME` is missing (Darwin's monotonic clock
  counts sleep; the fallback branch was compiled and run on Linux with the
  macro removed); the WWMath/WWLib `RESCAN` link group is GNU-only and Apple
  links the two plainly (no other `LINK_GROUP`, `--start-group` or `-Wl,--`
  use outside `if(APPLE)` branches); INI Reals use `std::from_chars` only where
  the library advertises `__cpp_lib_to_chars` and is not libc++, else the
  legacy sscanf path (`native_startup_ini_float_fallback` runs it on Linux;
  MinGW keeps from_chars, preprocessing unchanged); `_NSGetExecutablePath`
  no longer assumes `PATH_MAX`. A grep for `sched_*`, `pthread_*_np`,
  `prctl`, `/proc`, `strchrnul`, `<malloc.h>`, `execinfo` and similar found
  each already behind a per-OS branch.
- `letoh` converted 4- and 8-byte values (and float/double) with `le16toh`,
  which truncates on glibc and Darwin: BIGFileSystem's archive size was cut to
  16 bits natively. `native_endian` covers every width (it fails on the old
  header). Windows' `leNNtoh` are identities.
- ThreadClass: see [thread lifecycle](linux-thread-lifecycle.md). A deleted
  object whose detached worker still runs keeps its memory until the worker
  returns; Execute resolves the Thread_Function overrider on the owner thread,
  so no vptr is read during destruction. ASan tests: `Execute(); Stop(0);
  delete` and a worker writing its object after `Stop(10); delete` (GCC and
  Clang x86_64, arm64 under qemu).
- `native_headless_main` calls `ClientInstance::initialize` where WinMain does
  (exit 3 and "already running" for a second single-instance client;
  `-replay` or `RTS_DEBUG_MULTI_INSTANCE` run as the next instance), tested
  with `--hold-instance` (`native_headless_main_second_instance`,
  `native_headless_main_multi_instance`). `setProcessArguments` no longer
  re-parses identical arguments (it duplicated `-replay`'s replay and asserted).
- Assertions after the startup parse go to a crash handler and fail the run
  unless declared with `expectAssert`. The three the selftest fired were its
  own negative probes and are now declared: a player sound without an owning
  player (AudioManager), `Player::getDefaultTeam` before a game, and the
  unknown module name `AutoHealBehavior`.
- Reference files carry provenance lines; `reference.sh` no longer claims the
  wide-wire "original" is extracted code (it is the capture's model of the
  byte layout) and says both WideChar checks are MinGW builds.
- `readUnicodeString` at end of file returns the original's U+FFFF padding
  (Windows' WEOF never equalled EOF); CSF strings up to `m_tbuffer`'s size
  load again (the selftest loads 15001 units); an empty command line counts as
  absent; `runSelf` has no path length limit.
- docs/platform-status.md lists the INI range and bit-name rejections that
  apply on Windows as well.

### Compile coverage (the progress metric from now on)

`Tests/Native/compile_coverage.py` (target `native_engine_compile_coverage`)
compiles every unit of `z_gameengine` and the WWVegas libraries the game links
with its target's native command (`-c`) and classifies the first error;
[native-compile-coverage.md](native-compile-coverage.md) is the generated
report. Excluded and listed: the GameSpy services directory and units
including the SDK, the WOL browser, the PCH unit; device code and Miles
(`z_wwaudio`) are outside the measured targets.

| Step | Compiled of 778 |
| --- | ---: |
| Baseline (all of `z_gameengine` stopped at `<atlbase.h>`) | 83 |
| `PreRTS.h` includes `PreRTSWindows.h` on Windows only | 622 |
| `__int64`, performance counter, `itoa`, `_wtoi`, `iswascii` shims | 632 |
| D3DX math subset for the Bezier code; `VK_RETURN`, `DeleteFile` | 638 |

`z_gameengine` compiles 555 of 583 units. Remaining: `z_ww3d2` on `<d3d8.h>`
(109, the renderer), and 28 engine units on Win32 APIs (file finding, OS
version, date formatting, registry, `CreateProcess` in WorkerProcess, WinSock
in udp/Transport/FirewallHelper and WWDownload, the WOL browser's ATL, IME).
Compiling is not linking or running: these units have not been executed
natively. No new owner stubs were added.

### Verified / not verified

Run here: `ctest -R '^native_'` (51 tests) under GCC 14 ASan+UBSan, Clang 19
ASan+UBSan and the release-options GCC build (`linux-amd64-check`), no
sanitizer reports; Tests/Memory (allocator-sanitizers), Tests/Unicode (GCC and
Clang) and Tests/LZHL standalone; `reference.sh` under Wine; the thread test
on arm64 under qemu. MinGW i686 `-fsyntax-only` of INI.cpp, thread.cpp,
CommandLine.cpp, Recorder.cpp, GameText.cpp, FrameRateLimit.cpp,
BIGFileSystem.cpp, XferCRC.cpp, wwprofile.cpp and the Bezier units; `-E` of
INI.cpp, Color.cpp (PreRTS.h) and the Bezier units identical, of thread.cpp
and CommandLine.cpp identical but for `__LINE__`.
Not verified: anything on macOS (no SDK: the Darwin branches of time_compat,
executable_path and the CMake link are unbuilt), libc++'s float fallback
under libc++ itself, VC6/MSVC, a full Windows link or run, Recorder.cpp
natively (not built), the empty-command-line path (Linux 6.12 inserts an
empty argv[0]).

Recommended batch 11: drive the remaining 28 `z_gameengine` units to compile
with per-file portable branches (file enumeration and dates through the
engine's local file system, `OSVERSIONINFO`/`MEMORYSTATUS` users,
WorkerProcess on posix_spawn, a socket shim for udp/Transport/WWDownload),
then link `z_gameengine` natively and re-base the link diagnostic on it;
decide the renderer path for `z_ww3d2` (null device versus a DX8-on-Vulkan
layer) before porting it.

## Batch 11 results

Commits: the remaining engine units compiled natively in groups (file, date,
OS version and IME units; WorkerProcess; WinSock and WWDownload; the web
page URL table; ScriptEngine; the GameSpy engine units), MapObject and the
well-known keys moved into the engine library, the whole engine linked with a
headless device layer, the production `GameEngine::init` run natively, the
ASan/UBSan and Clang fixes it needed, and this record.

### Compile coverage

[native-compile-coverage.md](native-compile-coverage.md), regenerated:
**690 of 799** units compile (batch 10: 638 of 778; the measured set grew by the 18 GameSpy units, WebBrowser.cpp and the two new engine units); `z_gameengine` **604 of 604** (batch 10: 555 of 583). Every unit of `z_gameengine`,
`z_wwdownload` and the WWVegas libraries compiles; the 109 failures are all
`z_ww3d2` (the Direct3D 8 renderer, stopping at `<d3d8.h>`). The GameSpy
engine units are measured now (the SDK builds natively, so they compile
against it); only `PreRTS.cpp` (no code) is excluded. Remainder by class:
renderer 109; tools, device code (W3D, Win32, Miles, Bink devices) and
`z_wwaudio` (Miles) are outside the measured targets; nothing else.

| Group | Units | Native approach |
| --- | --- | --- |
| File enumeration, dates, OS version | GameState, GameStateMap, Image, PopupPlayerInfo, Keyboard, GameClient, Recorder, PopupReplay, ReplayMenu, LANAPI, MiniLog, GadgetListBox, SimulationMathCrc, SkirmishGameOptionsMenu, InGamePopupMessage | `TheLocalFileSystem` listings (extensions now match without case natively, as FindFirstFile); strftime dates; Win9x checks and the keyboard layout probe Windows-only; `Utility/fileapi_compat.h` (CopyFile, FormatMessage over errno) and `Utility/sysinfo_compat.h` (GlobalMemoryStatus, GetComputerName, GetUserName) |
| IME, stack dump | IMEManager, StackDump | a null IME manager natively; StackDump.cpp is Windows-only by design (empty natively) |
| Worker processes | WorkerProcess, ReplaySimulation | posix_spawn, a non-blocking pipe, waitpid/SIGKILL; `native_worker_process` runs it |
| WinSock, WWDownload | udp, Transport, FirewallHelper, DownloadManager, DownloadMenu, Download, FTP, registry | `Utility/socket_compat.h` (BSD sockets under WinSock names), `Utility/hresult_compat.h`; `native_udp_loopback` runs udp.cpp |
| Web browser | INIWebpageURL, WOLLadderScreen, WOLLoginMenu, WebBrowser | the URL table without the ATL/COM dispatch; no browser is created on any platform |
| Script engine | ScriptEngine | `Utility/dynlib_compat.h`: the tool DLL probes over dlopen (find nothing) |
| GameSpy engine units | PingThread, StagingRoomGameInfo, MainMenuUtils, PeerDefs, PeerThread, GameResultsThread, MainMenu, WOLWelcomeMenu, ... | ICMP echo over a datagram socket; the local chat address from a connected UDP socket; synchronous DNS; the SDK's min/max macros undefined after its headers |

### Link

`native_engine_link_diagnostic` links every `z_gameengine` object (the game
target's own build) without a device layer. Unresolved: **19** symbols with
release options (`linux-amd64-check`), 26 in debug builds (`linux-amd64-experimental`); **0 engine-internal**.

| Owner (not built natively) | Symbols |
| --- | --- |
| W3D device | `testMinimumRequirements` (W3DShaderManager), `MOTDSystem` (W3DMOTD), `ReloadAllTextures`, `doSkyBoxSet`, `oversizeTheTerrain`, `addIcon`, `TheProjectedShadowManager`, `TheSmudgeManager`; debug builds: `TheMousePos`, `StatDebugDisplay` (W3DDisplay), four `Total_*` asset timers (W3DAssetManager) |
| WW3D2 renderer library | `DX8Wrapper_IsWindowed`, `DX8Wrapper_PreserveFPU`, `WW3D::SyncTime`, `WW3D::PreviousSyncTime`, `WW3D::Get_Texture_Reduction`, `TextureFilterClass::TextureFilterModeString`, `getTextureFilterMode` (the last two: the portable `texturefiltermode.cpp`, linked as is) |
| Win32 device | `OSDisplaySetBusyState` |
| WinMain | `CreateGameEngine`, `g_strFile`, `g_csfFile`; debug builds: `gAppPrefix` |
| Audio device (Miles), video (Bink), network SDK (GameSpy) | none: the engine names no Miles or Bink symbol, and the GameSpy SDK links natively |

Before the move, 112 more were engine-internal: `MapObject` (8 members) and
the `TheKey_*` instances, which the W3D device's WorldHeightMap.cpp defined.
They are now `Common/MapObject.cpp` and `Common/WellKnownKeys.cpp` in the
engine library (moved verbatim; the MinGW i686 objects of WorldHeightMap.cpp,
MapObject.cpp and WellKnownKeys.cpp define exactly the original
WorldHeightMap.obj's symbols for Zero Hour and Generals, plus the ATL module
globals every engine object carries). `Headless/well_known_keys.cpp` is
deleted.

The headless device layer (`Tests/Native/Headless/device/`, library
`native_headless_device`) supplies those 19 (26): `headless::GameEngine`
(Win32GameEngine's role: Std file system, BIG archives, the engine's
GameLogic, ModuleFactory, ThingFactory and FunctionLexicon, RadarDummy,
ParticleSystemManagerDummy, AudioManagerDummy, no web browser),
`headless::GameClient` (null Display, TerrainVisual, InGameUI and
SnowManager, and a null keyboard that a `-headless` run never creates: see the
batch 12 corrections; the engine's GameWindowManagerDummy, FontLibraryDummy,
DisplayStringManagerDummy, MouseDummy, NullVideoPlayer), the renderer and
device globals with their no-device values, `CreateGameEngine`, WinMain's
globals and the headless `testMinimumRequirements`. With it the whole engine
links (`native_engine_link_check`). Natively `z_gameengine` no longer links
the browser dispatch, minidumper, Direct3D 8 and dbghelp interfaces, and
`z_wwvegas` no longer links `z_ww3d2` (both `if(WIN32)` splits).

Not done: the startup slices and their tests (including `native_headless_main`)
still link `Headless/unported/` (28 owner stand-ins); every owner now exists in
the engine library, but the slices are subsets of it with headless registries
(function lexicon, module factory, INI block table), so they cannot link the
library without duplicate definitions. No engine target uses the stand-ins.

### GameEngine::init natively

`native_headless_engine` (`Headless/engine_main.cpp`) is WinMain plus GameMain
over the whole engine: critical sections, the memory manager, the startup
command line (`-headless -setCwd <fixture>`), `TheVersion`, `TheFramePacer`,
`CreateGameEngine`, the production `GameEngine::init`, three
`GameEngine::update` frames, then the production teardown. The synthetic
fixture is the INI CRC reference's data plus empty template stores and client
INI and one object (`ThingFactory::reset` reads the first template's ID, as
retail data always has one); the files were found by running init until it
stopped at the next missing one.

Result (GCC "release options" -- an unoptimized Debug build without RTS_DEBUG,
see the batch 12 corrections -- and GCC and Clang ASan+UBSan): all **46**
`GameEngine::init` subsystems are created in order through
`TheGameResultsQueue`, init returns, three frames run, and the engine shuts
down without a sanitizer report. Debug builds assert 7 times over the empty
client data (no control bar scheme; `setControlCommand` on dummy windows);
release builds do not assert. A crash handler reports how far init got when it
stops (`engine: N of 46 ... last/next`).

Found and fixed on the way: `GameStateMap`'s destructor called
`TheGameState->getSaveDirectory()` after GameState was deleted (on every
platform; now a static member), three pathfinder units did not include
PreRTS.h, the static `WaterSettings[]` strings outlive the memory manager
(released by the driver before shutdown, as the slice startup does), and the
water transparency setting is deleted by the null terrain visual as by the W3D
water renderer.

Next blockers:

| # | Blocker | Why |
| --- | --- | --- |
| 1 | Map and terrain loading | `GameLogic::startNewGame` loads a map through the terrain logic and WorldHeightMap (W3D device, Direct3D types); the map chunk parsing must be split from the height map renderer, as MapObject was |
| 2 | Real data | Retail INI defines objects with W3D draw modules (W3DModuleFactory registers them); the headless module factory has only engine modules. Needs a headless draw module set or a null draw module registration |
| 3 | The GUI | `GameWindowManagerDummy` creates no real windows, so the shell and control bar cannot be driven (the debug assertions above); a headless window manager over the engine's GameWindow would be needed for menus |
| 4 | Slice tests | Move them onto the engine library (one object library, test-local registries only where a test needs them) and delete `Headless/unported/` |

### 32/64-bit audit of touched code

Fixed: FTP.cpp read IPv4 addresses as `unsigned long` (8 bytes natively, an
over-read): 4 bytes natively. HRESULT is `int32_t` natively (Windows `long`).
The native MEMORYSTATUS fields saturate at 32 bits. Socket lengths are
`socklen_t` natively. WorkerProcess exit codes are 32-bit.

Listed, not changed (Windows-side, 64-bit Windows only): GameClient's preload
memory log prints `SIZE_T` fields with `%d`; `IMEManagerInterface::serviceIMEMessage`
takes WPARAM/LPARAM as `Int`; StagingRoomGameInfo's SNMP code stores addresses
in `unsigned long` (32-bit on Win64, fine); FTP's `MyIPAddress` returns the
address as `unsigned long` (natively 8 bytes holding a 4-byte value; callers
format it bytewise).

### Verified / not verified

Run here: `ctest -R '^native_'` (54 tests, including `native_headless_engine`,
`native_engine_link_check`, `native_worker_process`, `native_udp_loopback`)
under GCC 14 ASan+UBSan (`linux-amd64-experimental`), Clang 19 ASan+UBSan
without precompiled headers (`b5-clang-asan`) and GCC release options
(`linux-amd64-check`), no sanitizer reports (Tests/Memory and Tests/LZHL are
in that set); Tests/Unicode standalone with UNICODE_SANITIZERS under GCC and
Clang. MinGW i686
`-fsyntax-only` of every touched engine and WWDownload unit; MinGW `-E -P`
comparison with batch start: identical for Transport, FTP, Download,
registry, IPEnumeration, DownloadManager, WorkerProcess, ReplaySimulation,
MainMenu, the GameSpy units and GameEngine/GameLogic (up to `__LINE__`);
udp.cpp differs only in type spellings (`int`/`BOOL` vs the same types under
new names), StdLocalFileSystem and LANAPI in equivalent declarations; object
symbol sets for the MapObject split.
Not verified: VC6/MSVC and a full MinGW link (MapObject.cpp and
WellKnownKeys.cpp join both engine libraries); the Windows branch of
WebBrowser.h with the generated EABrowserDispatch header (absent from the
MinGW tree before and after); macOS (posix_spawn, ICMP datagram sockets,
`sysinfo` is Linux-only so macOS reports zero memory, dlopen) and arm64 for the
engine library; WWDownload's FTP, the GameSpy threads, PingThread's ICMP and
the LAN/Transport layer beyond udp.cpp were compiled, not run.

Recommended batch 12: split WorldHeightMap's map chunk parsing (and the
terrain logic's height queries) from the W3D renderer so `startNewGame` can
load a synthetic map headless; register null draw modules for the W3D module
names; move the slice tests onto the engine library and delete
`Headless/unported/`; then decide the renderer path for `z_ww3d2`.

## Batch 12 results

Commits: the review fixes of batches 10-11 (ThreadClass lifetime and
allocation, TSan and sanitizer options, FTP's non-blocking connect, the
headless driver's verdict and the link check test, pointer formats), the
WorldHeightMap split and a synthetic map loaded headless with the native
fixes it needed, the slice tests moved onto the engine library, the compile
coverage passes, the renderer study, and this record.

### Review fixes (batches 10-11)

| Finding | Fix | Evidence |
| --- | --- | --- |
| `ThreadClass::operator delete` unlocked a lifetime mutex after the erase that could free it | holds a reference until both locks are released | TSan: 16 of 60 runs failed before; 0 of 1,240 runs of the thread tests after (`linux-amd64-tsan`), 0 of 1,960 under ASan+UBSan except one run without a sanitizer report, status not captured, while a parallel -O2 build loaded the 2-core host (1,320 later runs passed) |
| A detached worker returning after `shutdownMemoryManager` freed through a null allocator | natively the worker is a POSIX thread and the object, control blocks, held-object table and start arguments use `malloc` | `native_thread_after_shutdown` with the real GameMemory.cpp (heap-use-after-free before) |
| `defined(__has_feature) && __has_feature(...)` in one `#if` | nested `#if` | preprocessed with `g++ -U__has_feature` (GCC before 14), GCC 14, Clang (x86_64, arm64e-apple, aarch64 `-fptrauth-calls`) |
| FTP's non-blocking connect failed on EINPROGRESS natively | treated as pending (native branch only) | `native_ftp_connect` (loopback server, production `Cftp::ConnectToServer`; failed before) |
| `native_headless_engine` gated on output only | exit status: 46 of 46 subsystems and exactly the declared assertions (debug: 6 `setControlCommand` assertions during init, 1 more when a game starts, all from the engine's GameWindowManagerDummy under `-headless`, the same on Windows; release: none); the fixture gained a ControlBarScheme | both configurations |
| `native_engine_link_check` was no test | CTest runs the link through the build system, runs the result, and fails if the engine defines `close`/`ioctl`/`open`/`read`/`write`/`socket` | see the `close()` clash below |
| Sanitizer presets claimed but not real; "release options" were an unoptimized Debug build | `RTS_BUILD_OPTION_UBSAN`, `RTS_BUILD_OPTION_TSAN`, presets `linux-amd64-asan`, `-clang-asan` (no PCH), `-tsan` (CTest label `thread`), `-release` (RelWithDebInfo, -O2) with test environments | all four run (below) |
| `%X` of pointers, `(void*)` of an IP, `int` timer | `%p`, `uintptr_t`, `time_t` | MinGW `-E`: only those lines |
| Old MinGW without float `from_chars` | documented in platform-status (sscanf path, as libc++) | - |

### WorldHeightMap's map data in the engine

`Core/GameEngine/Source/Common/WorldHeightMapData.cpp` holds, moved verbatim
from the W3D device's WorldHeightMap.cpp: both constructors, the chunk
parsers (height map, size only, blend tiles and texture classes, world dict,
objects), the height/cliff/flip/seismic state, the tile bitmap readers and
`setupAlphaTiles`, and the texture class and terrain name lookups. TileData.cpp
and both headers moved to the engine too (`Common/WorldHeightMap.h`,
`Common/TileData.h`; the W3DDevice headers forward). The device keeps the
destructor (the class's key function, so the vtable stays there), the lighting
chunk (it sets the W3D shadow color) and the terrain textures and UV mapping.
MinGW i686 objects for Zero Hour and Generals: the three new units define
exactly the old WorldHeightMap.obj and TileData.obj symbols plus the ATL module
globals every engine object carries; `-E` of the device unit and the moved code
is otherwise unchanged. One change in moved code: `ParseObjectDataChunk` called
a member through `file.m_userData`, which nothing sets (a null `this`, undefined
behaviour that UBSan's vptr check faults on); it uses the parse's `userData`,
the same height map.

The renderer's "terrain height queries" are not WorldHeightMap's: the ground
height, normal, cliff and line-of-sight answers W3D gives the logic come from
the height map render object (BaseHeightMap.cpp) reading the terrain visual's
logic height map. The headless device layer repeats that arithmetic in
`headless::TerrainLogic` (W3DTerrainLogic's role) over the logic height map its
terrain visual loads, as W3DTerrainVisual does; the render object stays
renderer code. Moving these queries into the engine for Windows too is the
upstream "logic-client separation" work its comments name; not done here.

### A synthetic map headless

`native_headless_map` (driver `--map`) writes `Maps/NativeTest/NativeTest.map`
in the DataChunk format (a 16x16 height ramp with a 2-cell border, blend tile
data with one cliff cell, the world dict, two sides and two teams, a vehicle,
a prop and two linked waypoints, the global lighting) and starts it as
GameEngine::init starts a `-file` map. `GameLogic::startNewGame` runs to the
end: map cache, terrain logic and visual, sides, teams and players, the map's
objects through the thing factory, scripts, the first frames. Checked against
the file after 30 frames: in a game; extent and height range; ground heights
and normals at three points (exact on the ramp); the cliff cell; line of sight
along and above the ramp; 4 map objects with 2 waypoints and their link; 3
sides and players with the human player; the vehicle (W3D tank draw, body,
weapon, armor, locomotor, AI, physics) and the prop spawned, standing on the
ground, the vehicle owned by the human player, both with drawables. Clean under
GCC and Clang ASan+UBSan (halt on error) and at -O2.

Null draw modules: the headless module factory (W3DModuleFactory's role)
registers a null draw module under each of the 19 W3D draw module names; its
data accepts any field (the INI wildcard field entry) and skips ConditionState,
DefaultConditionState and TransitionState blocks, so retail-style definitions
load. The fixture gained retail-like weapon, armor, locomotor and object
definitions (and PhysicsBehavior's crash weapons).

Found and fixed on the way (all in production code):
- `StdLocalFileSystem` listed loose files with native separators and dropped
  the parent directory below one recursion level; MapCache's
  `name\name.map` match failed. Natively it now lists as Win32LocalFileSystem
  (`native_startup_filesystem` checks a nested directory).
- DataChunk Unicode strings (every map's player names) were read and written
  with `sizeof(WideChar)`, 4 bytes natively; now UTF-16 units through
  WideCharWire. The language filter's word list likewise.
- The GameSpy SDK defines `closesocket` as `close` on Unix; where its header
  came first, socket_compat.h's `closesocket` became a recursive `close()` with
  C linkage that replaced libc's `close` in the whole engine. A second instance
  closing its lock file overflowed the stack. The compat functions are now only
  defined without those macros; the link check guards it.
- MapUtil's world dict and boundaries and PartitionManager's debug
  `theObjName` were file statics freed at exit after the memory manager was
  gone (all platforms); released with their owners now.
- `-file` is debug-only; the driver starts the map itself so release builds run
  the same test.

### The slice tests on the engine library

Every test that linked a startup slice now links `native_engine`: one archive
of all z_gameengine objects and the headless device layer (now an object
library), so the linker resolves engine and device against each other and each
test sees the production INI block table, function lexicon tables, module
classes and owners. Deleted: the slice libraries (four .cmake files),
`Headless/unported/` (28 stand-ins), the headless INI block table, module
registry and function lexicon tables, and `fp_mode.cpp`; with them the UBSan
vptr exemption the slices needed. Kept and documented: the INI reader tests
(`native_startup_ini`, its float fallback twin, `native_xfer_crc`,
`native_factories`) parse test block types through their own
`findINIBlockParse`, the only symbol of INIBlockTable.cpp, so that member is not
linked into them; the float fallback test compiles its own INI.cpp. The two
drivers stay separate: `native_headless_main` is the step-by-step WinMain and
startup driver (instance lock, INI CRC, pool report, no-assets failure),
`native_headless_engine` the whole GameEngine::init with `--map`. Test
expectations that described the empty headless registries now check the
engine's. The slices did not link at -O2 (missing members the unoptimized
builds dropped); the engine library does.

### Compile coverage

`Tests/Native/compile_coverage.py` gains a pass without the forced
precompiled header (`-fsyntax-only`, as `CMAKE_DISABLE_PRECOMPILE_HEADERS`
builds compile) and a hollowness pass (the share of a compiled unit's own code
lines that are inactive natively under a Windows conditional), compiles the
device layers and WinMain separately from the headline, and states its scope
(Zero Hour only). Results ([native-compile-coverage.md](native-compile-coverage.md)):
**692 of 801** headline units compile (batch 11: 690 of 799; +2 for
WorldHeightMapData.cpp and TileData.cpp), `z_gameengine` **606 of 606**; the
109 failures are all `z_ww3d2` at `<d3d8.h>`. Without the precompiled header:
**692 of 692** compile (no unit relied on an include the PCH supplied; GCC,
`-fsyntax-only`; Clang without PCH builds the engine too, `b5-clang-asan`). The
device layers and WinMain, now counted: **0 of 122** compile with their own
target flags (`z_gameenginedevice` 103, `z_wwaudio` 18, `z_generals` 1: the
device target's precompiled header includes `windows.h`, and WWAudio needs
Miles; the StdDevice units do compile with the engine's flags in the headless
device layer). All Zero Hour game units: 692 of 923. Hollowness: 3,866 of
274,344 code lines (1.4%) of the compiled headline units are inactive natively
under a Windows conditional; units at 25% or more are listed (StackDump.cpp and
WWLib's Except.cpp 100%, IMEManager.cpp 97%, the two registry.cpp 87% and 70%,
WorkerProcess.cpp 48% (its Windows half; the native half is posix_spawn),
WebBrowser.cpp 46%, WWMath's matrix4.cpp 42%, StagingRoomGameInfo.cpp 34%,
wwdebug.cpp 31%, PingThread.cpp 29%, ClientInstance.cpp 27%).

### Configurations run

| Configuration | What ran | Result |
| --- | --- | --- |
| GCC 14 ASan+UBSan, debug (`linux-amd64-experimental` with `RTS_BUILD_OPTION_ASAN` and `-fsanitize=undefined`: the options of `linux-amd64-asan`, whose configure and compile flags were checked separately) | `ctest -R '^native_' -j2`, `ASAN_OPTIONS=halt_on_error=1:detect_leaks=0`, `UBSAN_OPTIONS=halt_on_error=1` | 58 of 58 (Tests/Memory and Tests/LZHL included) |
| Clang 19 ASan+UBSan, debug, no PCH (`b5-clang-asan`: the options of `linux-amd64-clang-asan`, likewise checked) | the same | 58 of 58 |
| GCC 14 -O2 release (`linux-amd64-release`, RelWithDebInfo, no RTS_DEBUG) | `ctest --preset linux-amd64-release` | 58 of 58 |
| GCC 14 TSan (`linux-amd64-tsan`) | `ctest --preset linux-amd64-tsan` (label `thread`: 5 tests), thread tests 300+ times | 5 of 5; 0 of 1,240 |
| MinGW i686 | `-fsyntax-only` and `-E` against batch start of every touched Windows-visible unit (both games where shared); symbol sets of the WorldHeightMap split | as above |

Leak detection stays off in the presets (`detect_leaks=0`): the engine's
process-lifetime singletons and statics are not released at exit by design
(as on Windows); turning it on reports those, not regressions.
Tests/Unicode standalone (`Tests/Unicode/ci/run.sh`, UNICODE_SANITIZERS) under
GCC and Clang ASan+UBSan: 2 of 2 each.

Not verified: VC6 and MSVC (no compiler here), a full MinGW link and a
Windows run of the split units; macOS (pthread-based ThreadClass, the
GameSpy macro guard and the null draw modules are compiled only on Linux);
arm64; retail data (the map and objects are synthetic; the null draw modules
accept any field, so retail INI was not proven to load); bridges and roads
(W3DTerrainLogic::newMap loads them through the render object; the headless
terrain logic has none); Generals (the headless device layer is Zero Hour
only).

### 32/64-bit audit of touched code

Fixed: PeerThread's `%X` of pointers, LANAPICallbacks' IP-to-pointer cast,
FTP's `int` copy of `time(nullptr)`, DataChunk and LanguageFilter's
`sizeof(WideChar)` file formats. Checked: the map writer and the chunk reader
use 32-bit fields throughout; WorldHeightMapData.cpp has no pointer
truncation (the `Int` sizes are map-format limits, validated by
`isValidTotalMapSize`).

Next blockers:

| # | Blocker | Why |
| --- | --- | --- |
| 1 | Retail data | BIG archives and retail INI under the null draw modules; data that names client-only INI the fixture lacks; the 2-player retail maps with bridges and roads (the headless terrain logic has no bridges) |
| 2 | Replay determinism | run a Windows-recorded replay natively and compare the logic CRC per frame; the floating point mode and `GetGameLogicRandomValue` paths are ported but never compared on a real game |
| 3 | The headless device layer's home | it lives in `Tests/`; a dedicated server or replay checker needs it as a supported device library |
| 4 | Logic-side terrain queries | the ground height/cliff/line-of-sight arithmetic exists twice (render object, headless terrain logic) until upstream moves it into the engine |

Recommended batch 13: retail-data loading and replay CRC comparison
(blockers 1 and 2) with the headless device layer moved to a supported
library; then the first renderer milestone of
[renderer-strategy.md](renderer-strategy.md) (`z_ww3d2` compiling against
DXVK-native's D3D8 headers).

### Corrections to batch 11

- "headless::GameClient (null ... Keyboard ...)": with `-headless`
  `GameClient::init` creates no keyboard and uses the engine's dummy window
  manager, font library, display string manager and mouse; the device layer's
  overrides of those are never instantiated by the drivers.
- "GCC release options (`linux-amd64-check`)" was a Debug (unoptimized) build
  without RTS_DEBUG, not an optimized one; batch 12 adds `linux-amd64-release`
  (-O2) and runs the suite in it.
- "GCC and Clang ASan+UBSan" referred to hand-configured flags
  (`RTS_BUILD_OPTION_ASAN` plus `CMAKE_CXX_FLAGS=-fsanitize=undefined`), not to
  presets; batch 12 adds the options and presets.
- `native_engine_link_check` was a build target, not a test; it is a test now.

## Batch 13: retail data (2026-11-07)

First runs over real game data: the Steam installs of Zero Hour (`Command &
Conquer Generals - Zero Hour`, with its `ZH_Generals` base archives, registry
version 1.04) and vanilla Generals (`Command and Conquer Generals`). Machine:
32 cores, GCC 16.2, Clang (ASan/UBSan, TSan). The installs were only read: runs
point `-setCwd` at the install (or a reflink copy under `build/retail/`) and
put the user data elsewhere; a file listing (names, sizes, mtimes) of the copy
was unchanged afterwards.

### What runs

| Run | Zero Hour | Generals |
| --- | --- | --- |
| BIG archives mounted, `GameEngine::init` (46 of 46 subsystems), shell map frames | yes, ~2 s (non-debug) | yes |
| INI CRC at the end of init (`m_iniCRC`) | 0xFEAAE3F3 | 0x98FA8CC7 |
| Retail INI CRC checkpoint (`RETAIL_COMPATIBLE_CRC`, before TheUpgradeCenter) | 0x6209AF6E matched: the name key check ran | 0xD9A74E13 matched: the name key check ran |
| Next name key ID there (retail expects) | 2265 (2265) | 1586 (1586) |
| Object templates, player templates, maps in the map cache | 2115, 15, 150 | 1312, 5, 55 |
| Skirmish on Tournament Desert (idle local player vs brutal AI, seed 12345) | runs until the AI wins after logic frame 9152 | runs until logic frame 9857 |
| Logic CRCs of that game, identical across builds | GCC debug+ASan, GCC non-debug, Clang debug+ASan (92 CRCs) | GCC debug, GCC debug+ASan (99 CRCs) |
| Replay recorded natively, played back (`--replay`), recorder's per-CRC check | no mismatch; also across builds (recorded in one, played in another) | no mismatch |

The BIG file system needed no change: `BIGFileSystem` (portable since
upstream) reads the archives through `StdLocalFileSystem`, whose
case-insensitive path walk resolves the engine's `Data\INI\...` names, and
`getFileListInDirectory` recurses into `ZH_Generals`, so the Steam Zero Hour
layout mounts the base Generals archives without the registry's install path
(as the Steam build does on Windows). Archive offsets are 32-bit in the
format; the largest retail archive is 333 MB.

The negative check works: flipping one recorded CRC in a copy of a replay
makes the playback stop with "CRC Mismatch in Frame 900" and the driver fail.

### Windows-recorded replays: none

No `.rep` exists on the machine: not in the Steam install directories, not in
the Proton prefixes under `~/.local/share/Steam/steamapps/compatdata` (the
Zero Hour prefix has only `Options.ini`, an empty `Maps` and `Save`), not
anywhere else on the filesystem. The comparison against Windows CRCs has not
been made. Two reasons it would mismatch today even with a replay:
1. projectile launch positions (below, known gap);
2. the configure step says it: GCC is "not CRC-compatible with retail. Retail
   builds need the VC6 SP6 compiler"; native x86-64 uses SSE arithmetic, the
   retail game x87 with its own code generation. Matching retail CRCs needs the
   floating point work done upstream for non-VC6 Windows builds first, or a
   replay recorded by a non-VC6 Windows build of this tree.

### Fixed

| Problem | Where | Fix |
| --- | --- | --- |
| `1UL << (level - 1)` for `LEVEL_REGULAR` is a shift by -1: bit 31 on x86, lost natively (64-bit `unsigned long`), so no DieModule ever applied to a regular unit | `GameCommon.h` veterancy flags (found by UBSan on the first retail INI load) | `veterancyLevelBit`: `1 << ((level - 1) & 31)`, the x86 result everywhere; `native_startup_ini` checks the bits |
| Name key IDs 159 short of the Windows client before TheUpgradeCenter (science types and upgrade keys are name key IDs and travel in replays) | headless device layer | the headless function lexicon loads W3DFunctionLexicon's table names (no functions); the null draw modules of the W3DModelDraw family create the keys its parsers create; `native_headless_lexicon_names` keeps the names in sync |
| 4 name keys too many in retail compatible Generals | null draw modules | the 4 modules W3DModuleFactory leaves out there are not registered |
| NaN converted to `Int` (0 / 0 for an InactiveBody's overkill), undefined; SSE and 32-bit fistp give INT_MIN, arm64 0, the CRT's `_ftol` (VC6's usual cast; probed in Wine's msvcrt) 0. Corrected in batch 14: natively `_ftol`'s result; the retail result is not verified | `SlowDeathBehavior::getProbabilityModifier` (both games; Clang UBSan float-cast-overflow in a long game) | `simulationRealToInt` (`SimulationRealToInt.h`), natively; `native_real_to_int` |
| Exit-time destructors of function-local statics (`static AudioEventRTS ...`) freed into a deleted null allocator after a real game | `GameMemoryNull.cpp` (sanitizer builds) | natively the null allocator stays published after shutdown (the game allocator effectively does the same) |
| GCC 16 -O2 folded GameMemory's operator link probe to 0 (`-fassume-sane-operators-new-delete`) | `verifyLinkTester` (RTS_DEBUG at -O2, Tests/Memory `debug_w3d`) | volatile counter and probe natively |
| Every vanilla Generals engine unit compiling natively (16 did not) | `Generals/Code/GameEngine` | the Zero Hour port's changes carried over; Generals' user data path uses GameData.ini's leaf natively |
| The headless engine and its tests for Generals | `Tests/Native/gameengine.cmake`, device layer | `native_headless_engine_generals` and its retail tests with `RTS_BUILD_GENERALS` |

Review findings on batch 12, fixed as separate commits: `strict_init_order`
in the ASan presets (AudioEventRTS's default constructor copied
`AsciiString::TheEmptyString` during static initialization; the debug
library's `Debug::Instance` is used before its constructor by design, so the
presets no longer check init order), PeerThread's `%p` for an `int`, and
`Cftp::m_findStart` back to `int` on Windows (identical layout). Also found
by this batch's MinGW comparison: PerfTimer.h's include of GameCommon.h had
been guarded by an always-true `NO_PERF_TIMERS`; it is unconditional again.
(Correction, batch 14: with the forced precompiled header both
W3DAssetManager.cpp units still compiled, as the header brings GameCommon.h
in; they only failed without the precompiled header, which is how the
comparison compiled them. Commit eb9de6bc6's message overstates this.)

### Data assertions (debug builds)

The driver allows, over retail data only, the assertions the data or
upstream's `-headless` path raise identically on Windows (`kRetailAssertions`
in `engine_main.cpp`): the control bar's window type check; `GeometryIsSmall`
objects with a radius of 12 (crates, MOAB, nukes); Zero Hour's
SkirmishScripts.scb naming a "Tech Center" template no object defines (every
frame); "EXE is different" when playing a replay another build recorded;
AI scripts' doCommandButton for an owned upgrade; and for Generals,
ParticleSystem.ini's X/Y rotation fields (compiled out by
`PARTICLE_USE_XY_ROTATION`), 23 command buttons without
`NEED_SPECIAL_POWER_SCIENCE`, a generic script named with a stray "1", and the
load screen Generals' `-headless` never initializes.

### Known gap: model bones (corrected in batch 14)

As first written this section named only projectile launch bones; the gap
was wider. Logic reads W3D model bones through the drawable's draw modules in
about 16 units (Weapon, Object, TransportContain, ParachuteContain,
GarrisonContain, DockUpdate, ChinookAIUpdate, ParkingPlaceBehavior, ...), and
the null draw modules answered none of it: launch positions were the
launcher's origin, dock, exit and parking points the object's position.
Only two of these assert, so the counted `engine: KNOWN GAP` (projectile
launch positions) understated it, and the runs to the game's end were not
clean: a Zero Hour skirmish to the end under GCC ASan+UBSan had 124 gap
assertions and 3 unexpected ones (`garrisonPoints are not inited` twice,
`Could not get bone!` once), Generals 683 gap assertions. The garrison one is
not a bone gap but the retail call order in OpenContain::addToContain, which
Windows debug builds assert too. Batch 14 loads the bones (W3DModelDraw's
logic part over WW3D2's hierarchy code): 0 gap assertions in both games, and
a native gap now fails a retail run. See "Batch 14".

### Tests added

`native_retail_zh_init`, `native_retail_zh_skirmish` (1500 frames, records a
replay) and `native_retail_zh_replay` (plays it back); the same three for
Generals when `RTS_BUILD_GENERALS` is on. They use `$RTS_RETAIL_ZH_DIR` /
`$RTS_RETAIL_GENERALS_DIR` or Steam's default library and are skipped (exit
77) when neither exists. Label `retail`. Also `native_real_to_int`,
`native_headless_lexicon_names`, `native_headless_engine_generals`. The
driver: `native_headless_engine --data DIR [--skirmish MAP] [--replay FILE]
[--frames N] [--root HOME]`.

### Configurations run (this batch)

| Configuration | Result |
| --- | --- |
| `ctest --preset linux-amd64-asan` (GCC 16 ASan+UBSan) | 63 of 63 (retail tests included) |
| `ctest --preset linux-amd64-clang-asan` | 63 of 63 |
| `ctest --preset linux-amd64-tsan` (thread label) | 5 of 5 (one run, not the 1,240-run soak) |
| `linux-amd64-release` (-O2) | 63 of 63 |
| `linux-amd64-experimental` | 63 of 63 |
| Generals + Zero Hour, GCC debug with the game allocator (`build/gen-native`) | 66 of 67: `native_headless_main_multi_instance` fails (it assumes the launcher takes no instance before main, which the game allocator's pre-main GameDebugInit does; no preset runs this configuration) |
| Generals ASan+UBSan (`build/gen-asan`) | retail skirmish (to the game's end) and replay without sanitizer reports (the native gap assertions were counted, not failed; see below) |
| Wine references (`Tests/Native/Reference/reference.sh`) | all four match |
| MinGW i686 debug, every unit of both games (1767 compilations) | `-fsyntax-only` passes except `WWLib/strtok_r.cpp`, which also fails on the pre-port tree (MinGW 16 declares `strtok_r`); `-E` against this batch's start: only the veterancy helpers (every unit) and ftp.h's restored `int m_findStart` differ, plus the per-commit changes listed in the commit messages |

### Not verified

No Windows build was linked or run; Windows safety rests on the MinGW
`-fsyntax-only`/`-E` comparisons and reasoning about VC6 and MSVC (the
veterancy mask adds an `and` with 31 that x86 compilers fold into the shift).
No Windows-recorded replay was available. Retail data only on Linux x86-64;
not on arm64 or macOS (the NaN fix matters most there and was not run there).
The skirmishes used one map, one seed and an idle local player. Memory pool
sizes were not re-measured on retail data (pools grow by overflow blocks, so
64-bit object sizes cost memory, not correctness).

### Next

1. Projectile launch bones without the renderer (W3D hierarchy loading), then
   a replay recorded by a non-VC6 Windows build of this tree, played natively.
2. More retail coverage: several maps and seeds, AI against AI, campaign
   maps, save/load over retail data (Xfer of the full game state).
3. The headless device layer out of `Tests/` into a supported library (it now
   carries name key compatibility, so a dedicated server or replay checker
   needs it).

## Batch 14: model bones, device library, retail coverage, platform devices (2026-11-07)

Same machine as batch 13 (32 cores, GCC 16.2, Clang); retail Steam installs of
Zero Hour and Generals (read only; runs use an overlay, see below). The
`GeneralsReplays` submodule (upstream's Windows-recorded replays, 10 Zero Hour
1.04 and 6 Generals 1.08, with their custom maps) was not checked out in batch
13; `git submodule update --init GeneralsReplays` makes it available.

### Review fixes (batch 13), one commit each

| Finding | Fix |
| --- | --- |
| P1: the driver `remove_all`ed `--root` before relating it to `--data` | nothing the driver did not create is deleted: `--root` is a parent, each run gets `run-XXXXXX`; an overlapping `--root`/`--data` is refused before any mutation (`native_headless_root_guard`) |
| P1: the engine ran with the install as its working directory (debug `-logAssets` truncates `PreloadedAssets.txt` there; reproduced) | runs use an overlay of the install (clones, else copies; only BIG/BIK may be links); `retail.sh` fails if a listing of the install (path, size, mtime) changed; init tests pass `-logAssets` |
| P2: `veterancyLevelBit` was a new Windows symbol | Windows keeps the original functions; the masked versions are native only (MinGW -E identical to 6aa86d1e1) |
| P2: `GetRegistryLanguage`'s heap string on Windows too (both games) | `#ifdef _WIN32` keeps the original static |
| P2: missing replay skipped the replay test | only missing data skips |
| NaN to Int: "x86 gives INT_MIN" unproven for VC6 | VC6 casts through the CRT's `_ftol` (64-bit fistp, low 32 bits); Wine's msvcrt `_ftol` gives 0 for NaN/inf, verified here with a MinGW probe; natively `_ftol`'s result, documented as inferred (the retail executable's code was not readable) |
| Low: SimulationRealToInt.h header, RequiredScience name keys, PerfTimer wording, `main` not untouched, gap section | fixed; the name keys are checked by count, not order (documented) |

### Model bones without the renderer (the batch 13 KNOWN GAP)

WW3D2's hierarchy code builds natively unchanged (HTreeClass, the animation
classes and motion channels, the tree and animation managers, W3DFileSystem);
`HeadlessW3D` defines WW3DAssetManager's loading natively and answers the
render object questions W3DModelDraw asks (`w3d::Model`); `HeadlessModelDraw`
is W3DModelDraw's logic part taken over (parse, state choice, bone caching,
the queries, the client state `getBarrelCount` reads). W3DLaserDraw's width
(LaserUpdate) is answered too.

| Skirmish to the game's end, GCC debug ASan+UBSan | before | after |
| --- | --- | --- |
| Zero Hour: KNOWN GAP assertions | 124 (+3 unexpected) | 0 |
| Generals: KNOWN GAP assertions | 683 | 0 |
| Game end (logic frame), ZH / Generals | 9152 / 9857 | 9158 / 9846 |
| .w3d files / models loaded, ZH / Generals | none | 275 / 897, 276 / 1787, none missing |

Cross-check: ChinaTankBattleMaster's pristine launch offset (NVBtMstr,
MUZZLE01) from the engine is (24.685175, -0.000000, 9.035413), the same to six
decimals as an independent Python evaluation of `nvbtmstr.w3d`'s hierarchy.
`native_headless_map` writes synthetic .w3d files and checks the launch bone
through a turned turret, the turret pivot, a public bone found as a
sub-object and a bare mesh without bones. A native gap assertion now fails a
retail run.

Found on the way: WWMath's Float_To_Int_Chop/Floor shift by 32 or more (0.0
included) and overflow a mask, undefined in C++ (UBSan stopped the first
animation runs); native builds mask the counts as x86 does (same bits,
Windows text unchanged). ThingTemplate leaves `m_assetScale` to zeroed memory
(0 without `Scale =`), which scales bones to the origin on Windows too.
Retail data assertions W3DModelDraw raises (missing bones and animations in
the .w3d files, ambiguous state matches) and GarrisonContain's retail-order
"garrisonPoints are not inited" are listed with their causes.

### The device layer as a library

`Core/GameEngineDevice/{Source,Include}/HeadlessDevice` with
`Core/GameEngineDevice/HeadlessDevice.cmake` (`rts_add_headless_device(TARGET
ENGINE GAME)`); Tests/Native builds from it. The terrain height arithmetic
stays duplicated: sharing it would move float code the VC6 build compiles to
x87, which cannot be checked here; `native_headless_terrain_height` keeps the
copy token-equal to the renderer's.

### Retail coverage

`native_retail_{zh,generals}_coverage`: Tournament Desert, Alpine Assault,
Bitter Winter (snow), Dark Night (night) and Lone Eagle AI against AI for Zero
Hour; Winter Wolf instead of the last two for Generals; per-case seeds, 2000
frames, every recording played back with the CRC check, the first case run
twice (same CRCs). `retail_crc_compare.sh` compares the CRC files across
build trees (results below). Windows replays: every one mismatches natively
at the first CRC check (logic frame 112-164), as a GCC build against VC6 x87
clients is expected to; played on to their ends (`--continue-after-mismatch`,
`native_retail_*_windows_replays`, label `long`, not in ASan builds), they run
up to 178,496 frames. Under ASan one Zero Hour replay hits a use after free in
Pathfinder::moveAllies (a nested move order frees the path being walked);
upstream's fix is compiled only without RETAIL_COMPATIBLE_PATHFINDING, so
retail-compatible builds read freed pool memory on Windows as well.

### Platform devices (phase 1 skeletons)

Options `RTS_BUILD_SDL3_DEVICE`, `RTS_BUILD_OPENAL_AUDIO`
(`Core/GameEngineDevice/PlatformDevices.cmake`, off by default): SDL3Window,
SDL3Keyboard (DirectInput codes), SDL3Mouse (Win32Mouse's events),
OpenALAudioManager (device, providers, listener; no sound playback of the
game's events yet). `native_platform_devices` runs them with SDL's dummy
video driver and OpenAL Soft's null backend.

### Configurations run (this batch)

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan (`build/b14-asan`, Generals and both platform devices on) | `ctest -R '^native_'` 72 of 72 (retail, coverage, platform devices included; Windows replay tests not built, see above) |
| Clang debug ASan+UBSan, no PCH (`build/b14-clang`, same options) | 72 of 72 |
| GCC -O2 (`build/b14-rel`) | 72 of 72 (without the two Windows replay tests), and those 2 of 2 (16 Windows replays played to their ends, 16 minutes) |
| TSan (`build/b14-tsan`, thread label) | 5 of 5, each repeated 20 times |
| Logic CRCs of the 9 coverage cases, GCC debug ASan vs Clang debug ASan vs GCC -O2 | identical (`retail_crc_compare.sh`) |
| MinGW i686 debug, every unit of both games (2026), against d2274fa2c | `-fsyntax-only`: the same 24 units fail in both trees (generated files not built in the comparison tree, `strtok_r.cpp`); `-E`: see "MinGW comparison" below |
| Wine references | not rerun this batch (no touched code in their scope) |

### MinGW comparison

`-E` of all 2026 MinGW i686 debug units against d2274fa2c (this batch's
start), grouped by their changed lines: 1363 units differ only in the
veterancy functions (their original text again on Windows, c72cd6102), the
two registry.cpp units in that and the original static string (bf7d0898d);
nothing else in game or library code. WWMath's float-to-int change and the
W3DFileSystem include guard produce no -E difference (the guard keeps the
line count). The remaining groups are build-directory sources (`_deps`,
lzhl) whose `__FILE__` paths the comparison script normalizes on one side
only, not source changes. SlowDeathBehavior's native comment had shifted
Windows debug `__LINE__` values by one; eeb34e854 restores them (its message
names cbbe864c0 for the NaN commit; the commit is cbb6b664c).

### Not verified

No Windows build linked or run. The headless W3DModelDraw was checked
against synthetic models, one retail model's hierarchy computed
independently, and the absence of gap assertions; animated pristine poses
(infantry, aircraft) and the client state behind `getBarrelCount` were not
compared with a Windows run. Windows replays mismatch from their first CRC
check; why within 100 frames is not known. The platform devices ran only
with SDL's dummy driver and OpenAL's null backend. macOS and arm64 not run.

### Next

1. The first-100-frames mismatch against Windows replays: record a replay
   with a non-VC6 Windows build of this tree (MinGW under Wine is available
   here), then compare per-frame CRC logs.
2. A test that keeps HeadlessModelDraw.cpp in step with W3DModelDraw.cpp's
   logic part (like the terrain height test).
3. Save/load over retail data; campaign maps.
4. Phase 1 proper: a native client entry point using SDL3Window,
   SDL3Keyboard/Mouse and OpenALAudioManager (sound playback), then FFmpeg
   video; then the Renderer interface work.

## Batch 15: the Windows replay desync, review fixes (2026-11-08)

Same machine and installs as batch 14 (installs only read).

### The first-CRC desync against Windows replays

Method: a Windows build of this tree's logic as a reference. MinGW-w64 i686
(GCC 16) builds both games (`-msse2` for the C sources only, the link inside
`--start-group`/`--end-group`, three link stubs, a stub `d3dx8d.dll`) and
plays the replays under Wine with `-headless`; a local option
(`RTS_REFERENCE_X87`, never committed) gives it VC6's math: the C math
functions as x87 instructions (`fsin`, `fcos`, `fptan`, `fpatan`, `fsqrt`)
with one rounding to float, and `-fexcess-precision=fast`. (Precision
control does not affect those instructions: Fable measured 24- and 64-bit
control bit-identical for them; it affects `fsqrt` and the arithmetic.) Both builds then write per-frame CRC logs
(`-DebugCRCFromFrame 0 -LogObjectCRCs -SaveDebugCRCPerFrame`, debug builds),
compared frame by frame (matrices dumped per object when a transform
differed).

Root causes found, fixed natively (Windows text unchanged):

| Cause | Effect | Fix |
| --- | --- | --- |
| Bridges were not created headless (W3DBridgeBuffer creates the map's bridge objects in the renderer) | frame 0: missing GenericBridge objects and towers, every later CRC | c5aaa1b8c: HeadlessTerrain::newMap ports the bridge loading (the bridge port's corner coordinates equal the reference's, checked per bridge) |
| glibc's `sinf`/`cosf`/... differ from VC6's `(float)sin((double)x)` (VC6's <math.h> defines the float functions as inline casts; x87 rounds once) in about 1.3% of inputs | frame 0: trees' and other objects' orientation matrices (Lib/Trig `Cos`/`Sin` in Thing::setOrientation) 1 ulp apart | c81d5b6a8: native builds call the double functions and round (matched x87 in 2,000,000 of 2,000,000 random inputs) |

With both, the native build (GCC x86-64, SSE) and the x87 reference produce
the same per-frame CRC logs for every frame up to the first CRC check (frames
0-111 of `00-31-22_2v2_Derky_DESKTOPJ_HardAI_HardAI.rep`: objects, partition
manager, players, AI, the random seed). That shows nothing 64-bit-specific
(pointer size, integer width, SSE against x87 arithmetic) acts in that span;
it does not clear what both builds share. In particular both are `-headless`
runs, and neither ever calls doDrawModule, WW3D::Sync or the model state
progression, which the client that recorded the replay ran every frame (see
the first candidate below).

"The double function rounded to float" matches x87 only where the double
function is accurate to the x87 result: `fsin` of large arguments (1e20f,
say) reduces with a 66-bit pi and gives a different value from glibc's
exact reduction, so this is not a general x87 emulation; the measured
agreement is for the game's range of arguments.
(Since batch 53b the native builds take these functions from `Lib/VC6Trig.h`,
which reduces as the x87 does; `docs/handoff.md`, "Batch 53b", A.)

The replays still mismatch at the first CRC check: 14 of 16 at logic frame
112, `_Golden_Replay__1` at 113, the Generals 1v1v1v1v1v1 replay at 166
(GCC -O2, played to their ends). So 0 of 16 pass. As both GCC builds agree,
the remaining difference is in what VC6's build computes differently from
GCC on any platform, or in what a rendering client does that `-headless`
does not, neither of which this machine can run. Candidates, none verified:

- The rendering client's model state: the recording client draws every
  frame, so W3DModelDraw::doDrawModule completes transitions (allowed-to-
  finish animations, transition states) by animation time and
  `getBarrelCount` and the bones logic reads follow the drawn state;
  `-headless` (Windows and native) never does. Emulating that in the
  reference (driving doDrawModule from the logic time) is the next test.
- WWMath's `_FastSinTable` and arc tables (F1, fc3f3fae6, now built as VC6
  does): the first mismatches did not move.

- `acos`, `asin`, `pow`, `fmod`: the retail Game.dat imports them from the
  system's MSVCRT.DLL (`_CIacos`, `_CIasin`, `_CIpow`, `_CIfmod`; `sin`,
  `cos`, `tan`, `atan2`, `sqrt` are inline x87 instructions), so their last
  bit depends on the Windows the replay was recorded on. The reference
  models them in double precision (SSE2 msvcrt); in 24-bit x87 precision it
  differed from native at frame 0 (one bridge's angle, `acos` of
  0x3F4A2AB5). Native builds use the double functions rounded to float.
- VC6's register allocation: values kept on the x87 stack keep the 80-bit
  exponent range between statements (24-bit mantissa under setFPMode).
- The C++ library: VC6's STL against libstdc++: `std::sort` with equal keys
  (PartitionSolver) and hash_map/unordered_map iteration orders.
- INI float parsing: the INI reader's `atof`/`sscanf` in VC6's CRT against
  glibc's (the CRT's conversion is not known to be correctly rounded).

A reference-side artifact found on the way: GCC on x87 evaluates float
constants in long double precision under its default
`-fexcess-precision=standard` (`angle > PI` against 3.14159265359, not the
float), which VC6 does not; the reference uses `=fast`.

Not done: a VC6 build, or a Windows run writing per-frame CRC logs for a
recorded replay, would give the first differing frame and object directly.

### Review fixes (batch 14), one commit each

| Finding | Fix |
| --- | --- |
| S1: a caller's `-setCwd`/`-useCwd` could move the engine into the install | refused before anything runs (214d2f1d3, `native_headless_root_guard`) |
| S2: the wrappers wrote before relating ROOT to the install | `retail_guard.sh` (shared) checks first, in all three scripts (bb0f9bbe7) |
| S3: retail_coverage's second run was not judged | every run needs exit 0, `engine: PASS` and no sanitizer or crash report (36a112be8) |
| S4: `retail.sh`'s stat fallback was dead | the stat flavour is detected; an empty or failed listing fails (bb0f9bbe7) |
| C1: WWMath Float_To_Int_Chop/Floor overflowed `int` | the sign is folded in unsigned arithmetic (99a47fa0c, `native_wwmath_float_to_int`, which fails on the old code under UBSan) |
| C2: HeadlessModelDraw queued `m_nextState` and never used it | doDrawModule's progression ported (b553b0194; see below) |
| C3: ASSET ERROR patterns were accepted in any number; the missing-model check ran only in coverage runs; a contradictory comment; the Battlemaster offset was not re-derivable | `--asset-baseline` (046360edb, aeb04d772): every distinct asset error and every model name without a prototype must be in `Tests/Native/retail_asset_errors_<game>.txt` (62 Zero Hour entries, none for Generals), in every retail run; the comment corrected; `retail_battlemaster_bone.py` (`native_retail_zh_battlemaster_bone`) re-derives MUZZLE01 = (24.685175, -0.000000, 9.035413) from NVBtMstr.w3d |
| D1, D2 | fixed after the batch 14 report, before this batch's other work (ce8b2fef5, 21ff25c05) |
| D3: playReplay failed a playback that ended early after a mismatch | reported, not failed (7bea4e495); without a mismatch it still fails |

The asset-baseline part of the engine (driver option, HeadlessW3D's missing
names) went into 046360edb together with the Battlemaster test by a staging
mistake; aeb04d772 completes it.

The model-draw progression: `w3d::Model::progressAnimation` is
Animatable3DObjClass::Compute_Current_Frame by WW3D's logic time, and
`ModelDraw::doDrawModule` makes the queued state current once the animation
is complete, as W3DModelDraw::doDrawModule does. Windows advances that time
in W3DDisplay::draw, which under `-headless` draws no drawables, so there as
here nothing calls doDrawModule in a headless run: the replays behave as
before. `native_headless_map` checks the progression on a synthetic object
(one barrel bone, a transition state with a 10-frame ONCE animation, then a
two-barrel state: 1, 1, 1 after 100 ms, 2 after 1000 ms; 1 at the end
without the port). It counts the current model's barrel bones:
`getBarrelCount` reads a per-state cache that only a logic update fills.
`headless_model_draw_upstream.py` (`native_headless_model_draw_upstream`, named `_sync` until batch 15's review) compares
the module data (18) and condition state (24) field tables of the two files
and fingerprints the 42 W3DModelDraw.cpp functions the port follows; a
change there fails it until the port is brought in step.

### Found by the sanitizer runs

| Problem | Fix |
| --- | --- |
| LeakSanitizer: audio requests left when drawables (the bridges, new this batch) stop their ambient sounds during GameLogic::reset, after the last audio update | AudioManagerDummy (native only) releases them in its destructor, as MilesAudioManager::reset does (979c0bc34) |
| LeakSanitizer (Generals): LaserUpdateModuleData parses ParentFireBoneOnTurret (retail FactionUnit.ini: Yes) with INI::parseAsciiString into a Bool: the string's pointer lands on the Bool and its padding (8 bytes on 64-bit), the Bool is the pointer's low byte, the string leaks | native builds parse it into the Bool (true for any value); on Windows the table entry expands to INI::parseAsciiString as before (e7611dbc4, MinGW -E identical) |

### Corrections to batch 14

- The first mismatches were observed at logic frames 112, 113 and 166, not
  "112-164" (the same after this batch's fixes).
- `m_assetScale`: ThingTemplate's constructor does not set it; retail
  templates get `Scale = 1.0` from DefaultThingTemplate (copied into each
  new template by ThingFactory::newTemplate) or their own `Scale`. The
  synthetic fixture has no DefaultThingTemplate, so its objects set `Scale`;
  without either the value is what the allocator left (zero from the null
  allocator of sanitizer builds, the debug fill pattern from GameMemory.cpp),
  not a value Windows is known to share.
- ModelDrawModuleData (headless) has no `crc`/`xfer`; W3DModelDrawModuleData's
  writes the cached bone data. It reaches the logic CRC only in debug builds
  with `-crcModuleDataFromLogic`/`-crcModuleDataFromClient` (DEBUG_CRC,
  GameLogic::getCRC), where native CRCs therefore differ; never in release
  CRCs or saves (ModuleFactory is not a save block).
- TSan builds also drop the game allocator (the null allocator is used under
  every sanitizer), so allocator-internal races are not covered there.

### Review fixes (batch 15: Astra, Fable), one commit each

| Finding | Fix |
| --- | --- |
| S5: `retail_guard.sh` appended missing path components without resolving `..` (`BASE/out/missing/../../install` passed) | missing components applied lexically, unresolvable paths fail closed; ROOT checked against both installs and Steam's tree (b7ea51d09) |
| S6: retail_coverage / retail_windows_replays wrote predictable names in the caller's ROOT (a link there was written through) | outputs in a new `mktemp -d` directory below ROOT, printed; retail.sh's listings too (b7ea51d09). `native_retail_guard` (fake install and Steam tree) covers S5 and S6 and fails with the old guard |
| S7: launch() kept XDG_RUNTIME_DIR/TMPDIR (the instance lock file); `--run` skipped the `-setCwd` refusal; only `--data` was protected | every path variable (HOME, XDG_*, TMPDIR, TMP, TEMP, TEMPDIR) points into the run directory; `--run` refuses unless started by launch() with its `-headless -setCwd` and all paths inside the run directory; the driver protects Steam's tree and both installs whatever `--data` is (1617e9406, `native_headless_root_guard`) |
| F1: WWMath's `_FastSinTable`/arc tables used the float overloads | built from the double functions natively (fc3f3fae6); first mismatches unchanged |
| F2: asset errors after a mismatch, and in release builds, were never recorded; a baseline was optional; `RTS_ASSET_BASELINE_RECORD=0` recorded | the port's checks record their messages in every build (HeadlessW3D), the driver judges those; a judged retail run needs a baseline; record mode is `=1` only; baselines re-derived from ASan and -O2 runs including the Windows replays to their ends (90 Zero Hour entries) (38ffdf55b) |
| F3: doDrawModule progressed unconditionally | pausing by `getShouldAnimate(AnimationsRequirePower)` and the movement-speed rate ported; tested unpowered (6db5bc81f) |
| F4: the bridge section prefix length was cached | re-evaluated per sub-object as W3DBridgeBuffer does; synthetic three-section fixture (6c58c5c51) |
| F5: the sync test only sees upstream drift | renamed `native_headless_model_draw_upstream`; the port's behaviour tested in `native_headless_map` (animation modes, loop duration, pausing, transitions) (ae554a705) |
| MinGW handler dropped all warning-severity exceptions | only 0x40010006 and 0x406D1388 skipped (6c7cbb5c4). This (like e19fe556e before it) changes the Windows MinGW build's behaviour on purpose: MinGW only, the MSVC/VC6 branch is untouched |
| Windows replay summary claimed "played to their ends" | counts the replays that stopped early after their mismatch (4d42e1d7c) |
| Docs | the desync notes corrected (what frames 0-111 show; x87 emulation limits; precision control); handoff refreshed (9817481ea) |

### The desync, continued

Further native differences from the VC6 build found and changed to the
VC6 behaviour (the Windows builds' code paths unchanged), none of which moves the first
mismatch (the 2v2 Derky replay's CRCs at frames 0, 100, 200, 300 are the
same before and after each):

| VC6-only code path | Other compilers did | Commit |
| --- | --- | --- |
| WWMath::Inv_Sqrt_Legacy: Intel's x87 fast inverse square root (estimate and three Newton steps; in the retail Game.dat) | 1/sqrt (2 -> 0x3F3504F3, VC6 0x3F3504F2) | 3842fab69; its float emulation matched the x87 sequence on 2,000,000 inputs of ordinary size but not where intermediates leave float's exponent range (corrected in batch 16, 9b63a9c3d) |
| WWMath::Float_To_Long: fistp, ties to even | truncation | 3842fab69 |
| AIPlayer::onUnitProduced's uninitialized `supplyTruck` emulated as VC6 leaves it (true) | false: the dozer branch resets the AI's build timers | 00fa6473f |
| fast_float2long_round (REAL_TO_INT_CEIL/FLOOR, the terrain cell index): fistp, ties to even | lroundf, ties away from zero | 9908ffb3e |

Driving every drawable's doDrawModule each frame by the logic time (a
local experiment emulating the recording client's drawing) leaves the CRCs
of frames 0-300 unchanged, so the drawn model state is not what differs
there. The replay's own CRC for frame 100 of the 2v2 Derky replay is
0xD8A198C0; native (and the x87 reference) compute 0xD9C721A5.

### Configurations run (after the batch 15 review fixes, at 9908ffb3e)

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan (`build/b14-asan`) | `ctest -R '^native_'` 76 of 76 |
| Clang debug ASan+UBSan, no PCH (`build/b14-clang`) | 76 of 76 |
| GCC -O2 (`build/b14-rel`) | 77 of 78: `native_headless_root_guard`'s new lock-file check assumed a lock every build takes; rewritten (fdfb6dd92), then passed in -O2 and ASan; the Windows replay tests passed (first mismatches 112 x14, 113, 166) |
| TSan (`build/b14-tsan`, thread label) | 5 of 5, repeated up to 20 times |

### Configurations run (this batch, at aff66b065)

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan (`build/b14-asan`) | `ctest -R '^native_'` 75 of 75 (retail with the asset baselines, the Battlemaster bone, the transition fixture) |
| Clang debug ASan+UBSan, no PCH (`build/b14-clang`) | 75 of 75 |
| GCC -O2 (`build/b14-rel`) | 77 of 77, with both Windows replay tests (16 replays to their ends; first mismatches 112 x14, 113, 166) |
| TSan (`build/b14-tsan`, thread label) | 5 of 5, each repeated up to 20 times until failure (none failed) |
| MinGW i686 `-E` of the touched Windows units (Trig.cpp, WWMath users, Generals LaserUpdate.cpp) against their previous text | identical; wwmath.h only moves the `__LINE__` of its debug-only `assert()`s |
| MinGW i686 + Wine x87 reference (`RTS_REFERENCE_X87`, local) | per-frame CRC logs equal to native for frames 0-111 of one Zero Hour replay |

### Not verified

No VC6 or Windows build was run; the x87 reference is GCC under Wine with
the game's precision control emulated, not the shipped compiler or CRT
(its `acos`/`asin` model is an assumption, see above). The model-draw
progression was checked on a synthetic object only, not against a Windows
client's animation timing. The per-frame comparison covered one replay's
first 112 frames; the other replays were compared only at their recorded
CRCs. Debug (assertion) builds of the Windows replay runs meet assertions
before the first CRC check on custom maps (`Failed to find thing template
Supply Lines - Buildings`, duplicate script names, a science purchase, a
missing script team, a string token); the replay tests run in release
builds, where they do not arise, and these were not classified.

### Next

1. A per-frame CRC log of one Windows replay from a VC6 build (or a VC6
   build of this tree under Wine), to find the frame and object the 112/113/
   166 mismatches start at; then test the candidates above (MSVCRT's
   `_CIacos`/`_CIpow`, STL ordering, INI float parsing).
2. Save/load over retail data; campaign maps.
3. Phase 1 proper (native client entry point, sound playback, video).

## Batch 16: review fixes (2026-11-08)

Same machine; installs only read. New commits only, one per finding.

| Finding | Fix |
| --- | --- |
| S8: `--run` trusted a forged environment (run directory = working directory = HOME = ... = the install ran the engine there) | `--run` also checks the run directory itself: refused when protected (Steam's tree and both installs under the account's home from getpwuid and under $HOME, the RTS_RETAIL_* overrides, any path with a `steamapps` component, `/`), when not named run-XXXXXX, and on Linux when the parent process is not this executable (957634ab3; root_guard: a forged run directory in a fake Steam library, a forged run-XXXXXX from a shell) |
| S9: a link hidden behind a missing component and `..` (`scratch/missing/../link/out`) passed both guards | `..` after a missing component is refused in the driver and the scripts; the run/output directory is re-resolved after creation and must lie directly below ROOT, unprotected, not a link (957634ab3, 5eb40c75c) |
| S10: the Steam tree came from $HOME | the account's home (getpwuid; getent/~user in the scripts) as well as $HOME, both installs, the overrides (957634ab3, 5eb40c75c) |
| S11: `ROOT=/` passed retail_check_root | refused; trailing slashes stripped in the patterns (5eb40c75c) |
| N1: the native inverse square root lacked the x87 exponent range (0x7f000000: 0x1FB504F4 against 0x1FB504F2) | steps in double, each rounded to 24 significant bits: 0 of 21,966,046 sampled normal and 0 of 645,278 denormal inputs differ from the x87 sequence; native_wwmath_float_to_int compares 521,858 on x86 hosts (9b63a9c3d). It assumes the 24-bit precision control setFPMode sets (GameLogic.cpp; at 53 or 64 bits the x87 differs in about 50.5% of inputs, as Fable measured; the review also found 0 differences over all 2.1e9 positive floats at 24 bits) and positive finite inputs |
| N2: the fistp emulations returned LP64 values fistp cannot | the 32-bit integer indefinite (INT_MIN) out of range, for infinities and NaN, in fast_float2long_round and both Float_To_Long; boundary tests (1e6127c4a) |
| M1: the supplyTruck condition made native and the MinGW reference diverge | `RTS_EMULATE_RETAIL_UNINITIALIZED` (BaseDefines.h): on for VC6 and native, settable for the reference; the evidence for VC6's value is upstream's PRs #820 and #3379, not checked here; handoff corrected (1354745ae) |
| D | the MinGW handler change is a deliberate MinGW behaviour change (noted above); the inverse square root's caveats (above) |

Asset baselines: a run fails on an asset error not in the baseline; a
baselined error raised any number of times, or by other objects than when
it was recorded, is accepted (the baseline lists messages, not counts).

Configurations run (at 1354745ae, all of batch 16's code):

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan (`build/b14-asan`) | `ctest -R '^native_'` 76 of 76 |
| Clang debug ASan+UBSan, no PCH (`build/b14-clang`) | 76 of 76 |
| GCC -O2 (`build/b14-rel`) | 78 of 78, with both Windows replay tests (16 replays to their ends; first mismatches 112 x14, 113, 166: unchanged) |
| TSan (`build/b14-tsan`, thread label) | 5 of 5, repeated up to 20 times |

Not verified: the account-home Steam protection against the real Steam tree
(testing it would mean pointing a run at that tree; the tests use fake trees
and the code path is shared), macOS (`/proc` parent check is Linux only),
any Windows or VC6 build.


## Batch 17: the replay's CRCs as an oracle (2026-11-08)

Method: the recording client's CRC at the first checked frame is in the
replay (2v2 Derky replay: frame 100 recorded 0xD8A198C0, native 0xD9C721A5;
printed by a local instrumentation of RecorderClass::handleCRCMessage). The
first CRC the replays carry is frame 100's; frame 0 is not checked, so no
replay tells about the state before the first 100 frames. A hypothesis wins
if, made native, the frame-100 CRC becomes the recorded one. Each was a local,
environment-switched experiment (not committed, reverted), on GCC -O2.

What the replay headers say (the debug "EXE is different" assertion):

| | Zero Hour (10 replays) | Generals (6 replays) |
| --- | --- | --- |
| INI CRC, ours (native and the MinGW reference under Wine, same install) | 0xFEAAE3F3 | 0x98FA8CC7 |
| INI CRC, recorded | 0xFEAAE3F3 in 9; 0xB859D2F9 in `!Golden Replay #1` (the one at 113) | 0x772766FB in all 6 |
| EXE CRC, recorded, against VC6's fake CRC (CD constant + version + our SkirmishScripts.scb / MultiplayerScripts.scb, recomputed here) | 0xDA2B4B18: equal (CD constant, 1.04) | 0xFCD27C0E: equal (CD constant, 1.07) |

So for Zero Hour the INI data and the AI and multiplayer scripts are the
recording clients' (9 replays); that the remaining difference is in what
the code computes is a working hypothesis (the headers do not cover the W3D
archives). For Generals the INI CRC differs (0x98FA8CC7 against 0x772766FB),
but that says nothing about the logic: the six Generals replays are from
1.07 clients (header version number 0x10007), the install and upstream's CI
data are 1.08, and upstream's CI plays exactly these replays with VC6
builds on trimmed 1.08 data, -headless, and expects them to pass (corrected
in batch 20; an earlier version of this paragraph said they could not pass
with this install). Generals fails at the same first check as Zero Hour,
for the same unknown reason.

Hypotheses tried against the oracle (Zero Hour, 2v2 Derky). None changed
this tested checkpoint to the recorded value, which does not exclude any
of them (a real cause can fail to reach the recorded CRC alone, when there
is more than one):

| Hypothesis | Experiment | Frame-100 CRC |
| --- | --- | --- |
| Uninitialized stack reads | builds with `-ftrivial-auto-var-init=pattern` and `=zero` (GCC -O2) | identical to each other and to the normal build for frames 0-1100: native's own uninitialized locals do not reach the CRC. That does not show VC6 reads no garbage that native does not emulate (onUnitProduced's supplyTruck was of that kind). Heap: the game allocator zeroes `operator new` and pool blocks on Windows as natively |
| MSVCRT's `acos`/`asin` (imported by the retail Game.dat) as x87 code at 24-bit precision | `fpatan(sqrt(1 - x*x), x)` and `fpatan(sqrt((1-x)(1+x)), x)` in float steps: guesses at the formula, not demonstrated reproductions of the real MSVCRT | changes (frame 0 too, a bridge's angle) but not to the recorded value |
| MSVCRT's `pow` as x87 code at 24-bit precision (WWMath::Pow, used for threat values and build placement) | `fyl2x`, then the fraction and `f2xm1 + 1` rounded to 24 bits; and x*x rounded to 24 bits | unchanged (no pow reaches the CRC by frame 100) |
| `sqrt` rounding | `sqrtf` for float, double sqrt rounded to float | unchanged (as expected: sqrt rounded through double equals sqrtf) |
| Zero Hour loading the Generals install's archives (Windows reads its InstallPath) | the Generals install mounted after Zero Hour's | unchanged (this Steam install has them in `ZH_Generals/`, loaded already) |
| The recording client's drawing (batch 15) | doDrawModule every frame | unchanged |

Not tested: STL behaviour (VC6's library against libstdc++: logic iterates
lists, not hash maps, and sorts only in PartitionSolver and its own
SimpleObjectIterator; no instance found to emulate), INI float parsing
(the INI CRC covers text, not values; a conversion difference would need
VC6's `_atoflt` to round a short decimal differently, which needs a
value within 2^-40 of a float tie), and x87 exponent-range effects of VC6's
register allocation. The 32-bit MinGW reference agreeing with native on
every object CRC excludes only differences between those two GCC builds
(64-bit layout among them), not anything both do differently from VC6.

## Batch 18: safety by isolation (2026-11-08)

The batch 16 numerics were verified clean by review (N1: 0 differences over
all 2.1e9 positive floats; N2, M1, Windows -E). The remaining findings were
safety ones; the fixes:

| Finding | Fix |
| --- | --- |
| A: root_guard.sh and retail_guard_test.sh began with `rm -rf` of the caller's path | each works in its own `mktemp -d` directory below it and removes only that (273862e47) |
| B: bind mounts and other aliases passed the path-string checks | identity checks (device and inode) of the candidate and its ancestors against each protected path and the reverse, in the driver and (`-ef`) in the scripts (0dd6eb0b2, 15d4aa914) |
| C: check-after-mutate, a swapped parent, cleanup following links | the run directory is made through a descriptor of its parent opened with O_NOFOLLOW at every component (mkdirat for missing ones), exclusively and 0700, re-checked by identity; removal is descriptor-relative, never follows links, stays on one file system and leaves others' files (0dd6eb0b2) |
| D: `//`, dangling links, output-directory options | `//` is the root (refused); a dangling link in ROOT is refused; -saveStats, -saveAllStats, -SaveDebugCRCPerFrame must name an absolute directory inside --root (0dd6eb0b2, 15d4aa914) |
| E: the guards are only string checks | on Linux the engine runs under bubblewrap with the whole file system read-only except --root, verified before each run; `native_headless_isolation` shows the engine cannot create a file in a fake install under it and can without it (0dd6eb0b2) |

What protects the installs now: on Linux with bwrap, the kernel (a
read-only bind of everything but --root); the path and identity guards are
advisory, best effort. Without bwrap the driver warns and relies on the
guards (`RTS_HEADLESS_ISOLATION=require` refuses instead). macOS has
neither the isolation nor the /proc parent check: there the guards are all
there is. The retail scripts write only inside ROOT, but nothing stops a
ROOT inside the git work tree (the CTest roots are in build/, inside it);
Fable, running a guard script with the repository as working directory and
a relative ROOT, created and removed an untracked `out/` there.

Process note: the shared scratchpad under /tmp/claude-... was wiped midway
through the batch 16 review (old build trees there filled the tmpfs quota
and were removed to let the matrix build); a reviewer's working files there
may have gone with them.

Configurations run (at 9f0fd6e30):

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan (`build/b14-asan`) | 77 of 77 (bwrap isolation in every engine run) |
| Clang debug ASan+UBSan, no PCH (`build/b14-clang`) | 77 of 77 |
| GCC -O2 (`build/b14-rel`) | 78 of 79: `native_retail_guard` failed once inside the parallel matrix run (its output was not kept), then passed 5 serial reruns, 6 repeats in parallel with the other guard and coverage tests, and 40 runs 8 at a time; not explained. Both Windows replay tests passed (first mismatches 112 x14, 113, 166: unchanged) |
| TSan (thread label) | 5 of 5, repeated up to 20 times |

## Batch 19: what the replays expect, and a minimal replay (2026-11-08)

Upstream's replay CI (`.github/workflows/reusable-check-replays.yml`) runs a
VC6 build as `generalszh.exe -jobs 4 -headless -replay *.rep`, with trimmed
retail data: INIZH.big, MapsZH.big, W3DZH.big and Data/Scripts (MultiplayerScripts.scb,
Scripts.ini, SkirmishScripts.scb), the Generals install (English.big, INI.big,
Maps.big, W3D.big) found through the registry's InstallPath, the replays and
custom maps in the user data folder. Its configuration is the headers'
defaults (`RTS_BUILD_OPTION_RETAIL_COMPATIBLE_GAME` DEFAULT: every
RETAIL_COMPATIBLE_* at 1, the PRESERVE_* switches as in GameDefines.h), the
same as the native builds here (and the MinGW reference, which agreed with
native).

| Check | Result |
| --- | --- |
| Native run with exactly that archive set (links to this install's INIZH, MapsZH, W3DZH, scripts, and ZH_Generals' English, INI, maps, W3D) | CRCs at frames 0-300 identical to the full install's: the extra archives (PatchZH.big's Avenger models, textures, audio) do not matter |
| Each replay's map (file CRC and size in the header's game options, the CRC as MapUtil's calcCRC computes it) against this install's MapsZH.big or the custom map | equal for all 10 Zero Hour replays |
| INI CRC, scripts (batch 17) | equal for 9 of 10 |

So 9 of the Zero Hour replays (not the Golden one, whose INI CRC differs) and
this install agree on every input the headers record; the headers do not
attest the W3D or other archives. The replay with the least going on is `366648.rep`: two human
players and an observer on a custom map, no AI, and it too mismatches at its
first CRC (frame 112; the CRC of frame 100). Its commands before frame 100
(local instrumentation of RecorderClass::appendNextCommand, reverted): a unit
queued (MSG_QUEUE_UNIT_CREATE) at frame 39, 44, 49 and 58, selections from 48,
moves (MSG_DO_MOVETO) at 61, 82, a dozer construction (MSG_DOZER_CONSTRUCT)
at 62, retaliation mode at 61 and 71. AI is therefore not needed for the
divergence; production, building placement (BuildAssistant) and pathfinding
in the first 100 frames are what this replay exercises.

## Batch 20: corrections, the first checked CRC, safety follow-ups (2026-11-08)

Corrections to batch 17 (made in place above): its experiments "did not
change this tested checkpoint", they do not rule the candidates out; the
x87 formulas tried for MSVCRT's acos/asin/pow are guesses, not
reproductions; the auto-var-init result covers native's own uninitialized
reads only; the native/MinGW agreement excludes only differences between
those two builds; and the Generals statement is retracted (1.07 clients,
1.08 data, which upstream's CI plays with VC6 and expects to pass).

Which CRC is checked first: the first MSG_LOGIC_CRC the recording carries is
executed at frame 111 (the Golden replay 112, the Generals 1v1v1v1v1v1 one
165), the CRC of frame 100 (99, 164); the CRC of frame 0 is not compared
(RecorderClass::CRCInfo::addCRC skips the first multiplayer CRC). So the
divergence can lie anywhere in frames 0-100, map load included.

Safety follow-ups (the threat model is accidents, not a same-user adversary;
on Linux the bwrap isolation is the guarantee):

| Finding | Fix |
| --- | --- |
| 1: a bind of a protected subdirectory (install/Data on an alias) passed the identity checks; with isolation=require bwrap then bound it writable | the driver resolves physical locations from /proc/self/mountinfo (the covering mount's device and root, joined with the rest), the scripts with findmnt (MAJ:MIN, FSROOT); an overlap on one device is refused; both guard tests add the case (1aafca089, d2aafc68b) |
| 2: "account home is read-only" was --run evidence anyone could produce | an ancestor counts by /proc exe, else by /proc comm equal to this process's and only with every existing protected path read-only (1aafca089). This is an accident guard, not authentication: comm can be set by anyone (PR_SET_NAME with PR_SET_DUMPABLE 0, writing /proc/<pid>/comm) and is cut to 15 characters, so the two games' engines match each other (corrected in batch 21) |
| 3: cleanup could follow a swapped run directory | its identity at creation is kept and checked before cleanup; each directory opened while removing is checked (1aafca089) |
| 4: a silent fallback could hide in the retail tests | where bwrap works at configure time they run with RTS_HEADLESS_ISOLATION=require (34a0e98c5); bwrap gets --unshare-net |
| 5: relative SCRATCH | the test scripts resolve their scratch directories |

Found by the isolation: the engine process opened its debug log in the
caller's working directory (before -setCwd applies; DebugLogFileD.txt in
build/.../Tests/Native); it now starts in its run directory.

What bwrap leaves exposed: /dev is a private minimal devtmpfs; the pid
namespace is shared; the network is unshared (loopback only); the whole
--root is writable (without --root, the whole temporary directory the driver
uses for its own run directory); everything else is read-only.

The flaky native_retail_guard of batch 18: not reproduced here in 25
parallel repeats of the -O2 suite, 8 more, 23 rounds of the guard tests run
alongside the long retail tests, nor by the reviewers (~800 runs); the
matrix now keeps output on failure (--output-on-failure, --output-log) and
repeats the guard tests.


Frame-0 oracle (Fable's idea): the commands recorded before the first CRC
name object IDs. A local instrumentation of RecorderClass::appendNextCommand
(reverted) printed, during native playback, each referenced object's
template, owner and position, for every Zero Hour replay's first 130
frames: 52 references, every one to an existing object owned by the player
who gave the command, of a plausible kind (the 2v2 Derky replay: player 2
selects 859, Nuke_ChinaCommandCenter, at frame 61; player 3 selects 862, an
Infa_ChinaVehicleDozer, at 76; 860 and 861 likewise; 366648: 218 a
ChinaCommandCenter of player 3, 221 a Slth_GLAInfantryWorker of player 4),
apart from INVALID_ID (0) arguments of a special-power command. The object
IDs the players' starting units got natively are those the recording
clients gave them, so map load created the same number of objects before
them, in an order that ends the same way: no divergence in the object count
or ID allocation at map load is visible this way. Limits (Astra): the check
uses native playback state; it shows the count and the order's end state,
not two objects of one template swapping IDs, nor positions or health; and
the batch 20 sampling ran to frame 130, past the first checked CRC (the
committed tool, Tests/Native/tools/replay_object_check.py, stops at 110).

Framing (Fable): upstream's cmake/config-retail.cmake says any compiler but
VC6 SP6 is not CRC-compatible with retail, and upstream's replay CI runs only
the vc6 presets.

INI real parsing: the batch 20 experiment replaced INI::scanReal's sscanf
branch, which native builds do not compile (they parse with std::from_chars,
USE_STD_FROM_CHARS_FLOAT_PARSING), so it tested nothing; and its variants
were all glibc's correctly rounded conversions, which say nothing about
MSVCRT's _atoflt/__strgtold12 anyway (corrected in batch 21). Batch 21's
test instead: every real token the INI parser sees in a Zero Hour run (init
and a replay's map load: 116,603 tokens, 6,378 distinct, logged locally and
reverted) against the float rounding ties. The closest is "3.926", 2^-31.9
relative from a tie; none lies within 2^-40. A conversion accurate to better
than about 2^-33 relative (VC6's goes through a 64-bit-mantissa long double)
therefore yields the correctly rounded float for every one of them: INI real
parsing is excluded as a cause, for the tokens of this data. std::sort/qsort tie order: the logic sorts only in
PartitionSolver (transport loading) and its own SimpleObjectIterator; not
tried.

Configurations run (at a2f120eda; output kept on failure, the guard tests then
repeated until failure up to 5 times in each tree):

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan | 77 of 77, guard tests 5 of 5 repeats |
| Clang debug ASan+UBSan, no PCH | 77 of 77, guard tests 5 of 5 repeats |
| GCC -O2 | 79 of 79 (retail tests with RTS_HEADLESS_ISOLATION=require), guard tests 5 of 5 repeats; Windows replays: first mismatches 112 x14, 113, 166 |
| TSan (thread label) | 5 of 5, repeated up to 20 times |

## Batch 21: the reference committed, sensitivity probes (2026-11-08)

The x87 reference build is now an option (`RTS_REFERENCE_X87`,
cmake/reference-x87.cmake; da129cc37) with a comparison script
(Tests/Native/Reference/x87/compare_replay.sh). For 366648.rep (no AI; a GLA
worker's moves, a human dozer construction: other code than the 2v2 Derky
replay) the reference, which also mismatches the recording at its first
check, and native wrote identical per-frame logs for frames 0-111: 57 files
(only frames with debug output get one), of which only two, frames 0 and 100
(the logic CRC checkpoints; frame 100's CRC is the one the replay checks
first), hold the object CRC lines; the other 55 hold incidental debug lines
(pathfinding, AI group creation). So every object's CRC was compared at
frames 0 and 100, and the frames between only through those incidental lines;
the upgrade mask was masked out (corrected in batch 23, which also compares
the mask). So for this replay too the divergence is in what both GCC builds
do alike: the CRT/STL/VC6-codegen class, or an emulation both share (in
batch 21 the reference still shared the native emulations of the inverse
square root and fistp; batch 23 removed that). No Microsoft
msvcrt.dll exists on this machine (Proton prefixes and ~/.wine have Wine's
builtin), so the real _CIacos/_CIpow/sscanf/qsort could not be run.

Experiments (local, reverted), the 2v2 Derky replay and 366648.rep:

| Experiment | Result |
| --- | --- |
| 24-bit rounding (as x87 at PC=24 does) of the double-typed intermediates at the logic's double-promotion sites on the early paths (-Wdouble-promotion over Locomotor, PhysicsUpdate, AIPathfind, AIStates, PartitionManager and others: AIPathfind.cpp:5205/5206 `(cellX+0.05)*CELL`, :5778/5792 `radius*0.98`, AIStates.cpp:2830, Locomotor.cpp:1847 `pos.z-0.1`, PhysicsUpdate.cpp:1742 `2.25*d*d`) | CRCs at frames 0-300 unchanged in both |
| acos, four more forms (2·atan(sqrt((1-x)/(1+x))) in 24-bit and double steps, pi/2 - asin in 24-bit steps, 64-bit precision) | Derky's CRCs change (not to the recorded value); 366648's never change: acos is not reached (or has no effect) in that replay before frame 100, so it cannot be 366648's cause |
| Sensitivity of 366648's frame-100 CRC (one function's result nudged by one ulp, or the build time by one frame) | Lib/Trig Sqrt, ACos and ThingTemplate::calcTimeToBuild: no effect; Sin, Cos and WWMath::Inv_Sqrt_Legacy: the frame-0 CRC already changes, through the map objects' transforms (every terrain-aligned prop: fences, barrels, supply piles, rocks, oil derricks; makeAlignToNormalMatrix normalizes the terrain normal and builds the matrix from Cos/Sin of the angle) |
| UBSan-only build (-fsanitize=undefined,float-cast-overflow, no ASan) playing 366648 and the Derky replay to frame 121 | no runtime error; CRCs as in the other builds |

What this narrows, for 366648: its first checked CRC does not depend on
production timing, distances (Lib/Trig Sqrt) or acos by frame 100, but does
depend on the map load's object transforms, which use the terrain normals
(the headless terrain logic's port of the height and normal code, kept
token-equal to the renderer's), Cos/Sin and the inverse square root. Those
are the computations a VC6 difference would have to be in, if the worker's
and dozer's few actions before frame 100 are not; checking the emulations of
these (fsin/fcos of the map's angles, the inverse square root of the normals'
lengths, the normal arithmetic itself under VC6's register allocation) is the
next step.

Configurations run (at 11c49ca18): GCC ASan+UBSan 77 of 77, Clang ASan+UBSan
77 of 77, GCC -O2 79 of 79 (retail tests requiring the isolation; Windows
replays: first mismatches 112 x14, 113, 166), TSan 5 of 5 repeated up to 20
times; the guard tests 5 of 5 repeats in each of the three trees. Not done
from the batch 21 list: tracing Pathfinder::moveAllies' path lifetime before
frame 100, and dumping the production, locomotor and BuildAssistant
intermediates of 366648's frames 39-100 (the sensitivity probes above came
first and point at map load instead).

## Batch 22: the map-load path audited (2026-11-08)

Correction to batch 21: that nudging Sin, Cos or the inverse square root
changes 366648's frame-0 CRC shows that the map objects' transforms (which
use them) are in the CRC, not that they differ from the recording; it does
not by itself point at map load.

The terrain-alignment path (Thing::setOrientation -> TerrainLogic::
alignOnTerrain -> getLayerHeight with the normal -> makeAlignToNormalMatrix),
read against what VC6 at the game's 24-bit precision control computes:

| Step | What could differ | Finding |
| --- | --- | --- |
| The map object's angle (WorldHeightMap::ParseObjectData) | a binary float read, normalizeAngle with the float PI (BaseMacros.h 3.14159265359f) | the same operations both ways |
| The terrain normal (HeadlessTerrain heightMapHeight, the renderer's code) | `deltaZ_X_Left*(1.0-fy)` and `deltaZ_Y_Left*(1.0-fy)`: a double literal, so natively a double product added in double, at PC=24 two 24-bit roundings | emulated in float (local, reverted): CRCs of both replays at frames 0 and 100 unchanged (the heights are bytes and the products exact) |
| Normalized_Cross_Product, x.normalize, y.normalize | Vector3::Normalize uses Inv_Sqrt_Legacy (the x87 sequence, emulated bit for bit); makeAlignToNormalMatrix's Coord3D::normalize uses Sqrt | as VC6 (batch 16 emulation, verified against the x87 code) |
| Cos/Sin of the angle (Lib/Trig) | VC6's inline (float)cos((double)x), i.e. fcos with one rounding | emulated (batch 15) |
| GeometryInfo's bounding sphere (Geometry.cpp:510), on the same path for every box object | `WWMath::Sqrt(sqr(maj)+sqr(min)+sqr(h*0.5))` in double natively, 24-bit steps at PC=24 | emulated in float (local, reverted): unchanged |

Other double-promotion sites the -Wdouble-promotion scan of the map-load
files found (TerrainLogic, Thing, Object, GameLogic, WorldHeightMapData,
MapObject, PartitionManager, AIPathfind, TerrainRoads, ThingFactory,
ScriptEngine, Team, Player, PlayerList, SidesList, Drawable, the headless
model draw and W3D loader, Geometry, ActiveBody) are logging, colours or
comparisons with exact constants, apart from the ones batch 21 tried.

Ablation: dropping every recorded player command (local instrumentation of
RecorderClass::appendNextCommand, reverted) leaves the 2v2 Derky replay's
frame-100 CRC unchanged (0xD9C721A5: its commands before frame 100 are
selections), so in that replay the divergence lies in what runs without the
players: map load, the two Hard AIs and the objects' own updates. In
366648 (no AI) the commands do change the frame-100 CRC (0x0499BFC7
against 0x496ACB6C without them), so there the players' moves and
construction are in it. A cause common to both would be in map load or the
objects' autonomous updates.

## Batch 23: review fixes for batches 21-22 (2026-11-17)

Two reviews (Fable 5.2, Astra) of batches 21 and 22. One commit per finding
(`git log e11be4cdb..HEAD`); each fix has a test that failed before it
(shown by running the test against the previous code) and passes after.

| Finding | Fix | Verified by |
| --- | --- | --- |
| A1 (high): compare_replay.sh never checked WORK and followed links in it (WORK/zh-wine -> INSTALL overwrote the installed exe, WORK/native-root -> INSTALL made cleanup delete INSTALL/crc, swapped INSTALL/WORK created directories in the install) | sources retail_guard.sh; INSTALL must be a Zero Hour install (INIZH.big), WORK and every directory the run makes pass retail_check_root; everything goes into a new WORK/run.XXXXXX (retail_output_dir) whose subdirectories are created exclusively; an install copy holding links is refused; only the run's own copy and prefix are removed (5b5136dec) | native_x87_compare_replay_script (mock runners, fake Wine tools, a fake install): links in WORK, WORK linking the install, swapped arguments; the install's listing unchanged in every case. The previous script overwrote the fake install in every case |
| A2 (high): Wine was not isolated: wineboot linked the prefix's Documents to the real ~/Documents, where the reference wrote replays and CRCAfter*Maps.dat on Nov 7-8 | wineboot, winepath and the game run under bwrap (read-only except the run directory, private /tmp with PATH directories under /tmp bound back read-only, no network, own pid namespace), HOME and XDG_* inside the run directory; a prefix user folder linking outside the run directory is refused (bound: the run directory, stricter than WORK) | the same test (a wineboot that links Documents outside is refused; nothing written there); real runs below wrote nothing outside their run directories |
| A3 (high): failed or partial comparisons reported success | both runners' exit statuses and markers checked (native: "replay: played N" past LAST, no crash or sanitizer, no FAIL but the debug-data assertions; reference: "Simulating Replay", "Elapsed Time", exit 0 or 1); a frame file on one side only is a difference unless the other runner failed; every checkpoint frame (0, 100, ... <= LAST) must exist on both sides; frames after the reference's stop at its own mismatch with the recording (the replay's next MSG_LOGIC_CRC) are not compared and make the comparison incomplete; the summary names the range and the checkpoints compared; exit 0 complete agreement, 1 difference, 3 incomplete | the test: two runners exiting 9 with frame 0 only give exit 3 "INCOMPLETE" (the previous script: exit 0); frame 50 on one side, a differing line at 100, a stopped reference |
| A4: the comparison masked m_objectUpgradesCompleted, which native logs printed as garbage (%I64X with the 512-bit BitFlags through varargs: glibc reads a width of 64 and an int) | native builds print the mask's low 64 bits (the bytes the CRC takes, which VC6 and the MinGW reference print) with %llX (#ifdef _WIN32 keeps the Windows line; c8f6cd95b); the sed mask is gone | the real comparisons below compare the field (0 for every object at frames 0 and 100 on both sides); MinGW -E -P unchanged |
| A5: batch 21 said native and the reference "agree on every logged frame through 111 (57 frames)" | corrected in place: 57 frame files, object CRCs only at frames 0 and 100, the others incidental debug lines | build/b21-work/crc{M,N} |
| B: replay_object_check.py required every object argument to belong to the commanding player | replay_list.py --objects prints each object argument's index and ordinal; roles from GameLogicDispatch.cpp (selections, special power sources, rally point buildings and exiting units controlled [corrected in batch 24: a selection of one object may be anyone's, SelectionXlat.cpp selects a single enemy, neutral or allied object and the dispatch checks no owner; only selections of several objects must be the player's]; attack, enter, guard, dock, repair, heal, combat drop, surrender, special power targets and objects in the way are targets: must exist, any owner); an unknown command or argument fails (14bb38c47); samples regenerated (57095daf7) | native_replay_object_check: a frame-10 attack on player 2's object passes (failed before); a selection of a nonexistent or another player's object and another player's special power source fail [batch 24: a single-object selection of another player's object passes; one of several objects that is another player's fails] |
| C: the driver's bwrap verification was vacuous without --data (probe /usr, unwritable anyway): a no-op bwrap first on PATH passed RTS_HEADLESS_ISOLATION=require; one that ran nothing passed even with --data (its status 0 taken as success) | the driver makes a directory of its own outside --root (mkdtemp in the temporary directory, /var/tmp, /tmp or the account's home; before launch() points TMPDIR into the run directory), writable outside, and requires it (and the install with --data) read-only and --root writable inside, answered by a status only the check script gives (73) (e51cb4153) | native_headless_isolation: a fake bwrap that execs the command unisolated and one that exits 0, with require and no --data, are rejected (both passed before) |
| D: the x87 reference compiled the native C++ emulations (round24 Inv_Sqrt_Legacy, lrintf fistp), so its agreement there was self-agreement; its sin/cos/tan/sqrt/atan2 returned (double)(float)r; acos/asin ran long double C arithmetic between control word changes | reference only: Tests/Native/Reference/x87/x87ref.h (force-included by cmake/reference-x87.cmake) gives GNU x87 assembly (volatile, memory clobbers) for the MSVC Inv_Sqrt_Legacy sequence and fld/fistp, which wwmath.h and BaseFunctions.h use when RTS_X87_* is defined; x87math.c's functions are naked x87 functions leaving the unrounded result in st(0), acos/asin inside one assembly body with the control word changed and restored (e3ea69bdd). Each shared-header branch keeps its line count (a first version shifted `__LINE__` in wwmath.h's Windows debug asserts; caught by the -E comparison) | under Wine at PC=24: the assembly Inv_Sqrt_Legacy equals the native emulation for 2,000,000 random positive floats, fistp the native conversions, the functions inline fsin/fcos/fptan/fsqrt/fpatan bit for bit (unrounded), acos/asin the previous code; MinGW -E -P byte-identical |
| E1: the Windows replay tests passed whatever the first mismatch frame | committed baselines (retail_windows_replays_zh.txt, _generals.txt: 14 replays at 112, the Golden one at 113, Generals' 1v1v1v1v1v1 at 166, as measured); an earlier first mismatch or a replay without a line fails, a later one or none passes and asks for the baseline to be raised (5137bf1d8) [corrected in batch 24: every baseline is the replay's first recorded MSG_LOGIC_CRC frame plus one, and a mismatch can only be seen when a recorded check runs, so this gate cannot fire on any committed replay; the native CRCs of frames 0, 100 and 200 are pinned since] | native_retail_windows_replays_baseline (a fake engine and install): earlier mismatches and a missing line fail (the previous script passed them); the -O2 run below: all 16 at their baselines |
| E2: retail tests skip (77) without bwrap, and "79 of 79" can hide that | Tests/Native/ctest_matrix.sh prints passed, skipped (named) and failed per tree (3e75e67cc); handoff.md says to report all three | the counts below |
| E3: handoff.md stale | rewritten (state, batches 13-23, reviews, test counts, skips, next steps) | |
| E4: --dump-objects-at N dumped after logic frame N-1 by the driver's own "crc: frame" labelling; bad values dumped nothing silently | dumps after logic frame N (getFrame() == N + 1), prints "objects: after logic frame N", fails if the playback ends first; the value must be a whole number >= 0 and needs --replay, else exit 2 before anything is created (05024c2da). Old --dump-objects-at 1 = new 0 (the regenerated samples list the same objects at the same positions) | native_headless_driver_args (each refusal was accepted before) |
| E5: BaseDefines.h's RTS_EMULATE_RETAIL_UNINITIALIZED comment ran into RTS_VC6_EMULATION's | moved above its own #ifndef (662381b27) | MinGW -E -P byte-identical |

Windows: MinGW i686 `-E -P` of all 2035 units of a debug tree (2012 that
preprocess; 23 need generated headers absent there, the same before and
after) and of all 2035 units of a release tree, against e11be4cdb: identical,
apart from `__TIME__` in the two WinMain units of the release tree.

The reference with its own x87 code (D), native GCC ASan debug build,
compare_replay.sh, LAST 111:

| Replay | native vs new reference | new vs batch-21 reference | the reference's mismatch with the recording |
| --- | --- | --- | --- |
| 366648 | no difference, complete: 57 frame files, object CRC checkpoints 0 and 100 (the upgrade mask compared) | identical frame files | unchanged: reported as frame 110, stops at the check in frame 111 |
| 2v2 Derky | no difference, complete: 110 frame files, checkpoints 0 and 100 | identical | unchanged (the same) |

So running the x87 instructions themselves changed no CRC and no frame of
either replay, and the first mismatch is unchanged. What the reference now
verifies independently of native: the inverse square root, fistp and the
inline transcendental and square root functions (their x87 results at the
game's precision control, as VC6's code computes them). What it still shares
with native and so cannot check: the C++ code itself, GCC's code generation
(VC6 keeps intermediates in 80-bit registers and spills them by its own
register allocation; GCC at -O0 with -fexcess-precision=fast does not do the
same), libstdc++ and MinGW's CRT (sort and hash orders; acos/asin/pow/fmod are
modelled, not Microsoft's msvcrt.dll), and the -headless device layer. Both
replays agree through frame 111 with the reference, so the
divergence from VC6 is in that shared remainder.

~/Documents: Wine runs of the batch 15-21 reference (before A2) left these in
place, untouched now: in "Command and Conquer Generals Zero Hour Data/",
CRCAfter0Maps.dat and CRCAfter1Maps.dat (Nov 8 17:30), CrashDumps/ (empty,
Nov 7), Maps/ (MapCache.ini, tansooo, [RANK] Arctic Arena ZH v1) and
Replays/ (the 10 GeneralsReplays Zero Hour replays, Nov 7 and 366648.rep Nov
8, and native_Alpine_Assault/Bitter_Winter/Tournament_Desert.rep, Nov 7); in
"Command and Conquer Generals Data/", CRCAfter0Maps.dat and CRCAfter1Maps.dat
(Nov 8 10:20-21), Maps/ (MapCache.ini, Defcon6, Tournament Desert [2024]) and
Replays/ (10-54-36_2v4_1_02_HardAI_HardAI_HardAI_HardAI.rep). Process note:
demonstrating that the previous compare_replay.sh fails the new test ran it
with the account's HOME, and it wrote r.rep (the test's synthetic replay)
into the Zero Hour Data Replays folder and two links into ~/Documents (the
very bug of A2); these three, made in this batch, were removed, and the test
now sets HOME inside its scratch directory. Also: full `-E` outputs of both
MinGW trees (about 20 GB) filled the shared /tmp tmpfs once; they live in
build/b23-epp now.

Disagreements and deviations: A2's bwrap binds the run directory rather than
all of WORK (stricter); E4 follows the CRC labelling, so 0 is a valid frame
(the state after logic frame 0) and only negative or non-numeric values are
refused, not values below 1; the native comparison runner's own verdict
fails a debug run over a Windows replay on data assertions it does not
expect ("Couldn't find the token in its own string", 5 times in 366648), which
the script lists but does not count against the comparison.

Configurations run (code at 5137bf1d8; `Tests/Native/ctest_matrix.sh`, which
counts skips; the presets with `-DRTS_BUILD_GENERALS=ON` in build/b14-*):

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan (`linux-amd64-asan`) | 81 tests: 81 passed, 0 skipped, 0 failed (the Windows replay tests are not registered in ASan builds) |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 81: 81 passed, 0 skipped, 0 failed |
| GCC -O2 (`linux-amd64-release`) | 83: 83 passed, 0 skipped, 0 failed; retail tests with RTS_HEADLESS_ISOLATION=require; Windows replays: first mismatches 112 x14, 113 (Golden), 166 (Generals 1v1v1v1v1v1), each at its baseline |
| TSan (`linux-amd64-tsan`, thread label) | 5: 5 passed, 0 skipped; repeated until failure up to 20 times: none |
| Guard, isolation and script tests (7) in the three trees | 5 of 5 repeats each |

Not verified: the comparison script and isolation on a machine without bwrap
(the script refuses to run there; the tests skip), macOS, any VC6 or MSVC
build; the reference's x87 code against a VC6 binary (only against the
instruction sequences VC6's source names).

## Batch 24: review fixes for batch 23 (2026-11-18)

Two reviews (Fable 5.2, Astra) of batch 23 (`git log e11be4cdb..04e89f4d8`).
Each fix has a test that fails against the previous code (shown by running
the new test against it) and passes after (`git log 04e89f4d8..HEAD`).

| Finding | Fix | Verified by |
| --- | --- | --- |
| 1 (Astra P1, Fable #3): compare_replay.sh verified bwrap by running /bin/true under it, which a pass-through fake (exec what follows `--`) or an exit-0 fake satisfies; wineboot and wine then ran unisolated | before any Wine tool, copy or setup, a probe through the same wrapper must write a token into the run directory, must fail to create a file in a new directory made next to it in WORK, and must answer 73; else exit 2 (2eda08487) | native_x87_compare_replay_script: both fakes from isolation_test.sh are refused, and the fake Wine tools, which each try to create a file in an outside directory, wrote nothing. The previous script accepted the exec fake (exit 0, wineboot and wine wrote outside) and refused the exit-0 fake only by accident ("no Wine user folder") |
| 2 (Astra P1): the install copy ran outside isolation; a zh-wine swapped for a link between its check and the copy sent the install elsewhere, and the later link check rejected only after the write | the run directory is opened (fd 9) as soon as it is made and checked to be it; every write after that runs under bwrap with only that directory writable, bound from the descriptor (`--bind-fd`): subdirectories, the install copy, the reference exe, the d3dx8 stub, wineboot, the prefix checks, the native engine (nested: it isolates itself again), the reference, the cleanup. The host's own writes go through /proc/PID/fd/9. A bwrap without `--bind-fd` fails the probe, so nothing runs (2eda08487) | the test's hook (RTS_COMPARE_TEST_HOOK, run between the subdirectories and the copy): zh-wine swapped for a link outside: the copy fails read-only inside the sandbox, nothing outside; the run directory swapped for a link: bwrap refuses to mount on it (exit 2). The previous script with the same hook copied the install into the outside directory in both cases |
| 3 (Astra P2): "complete" needed only the substring "CRC at start of frame"; the reference's end marker was any "Elapsed Time:" line, which ReplaySimulation also prints every 10 game minutes | a checkpoint record must be complete: "CRC at start of frame K", an object CRC, then "CRC after objects", "after partition manager", "after PlayerList", "after AI for frame K", in that order (GameLogic::getCRC's lines). The reference's end: exit 1 with "CRC Mismatch in Frame N" and a later final "Elapsed Time" line (the loop breaks after the mismatch, so nothing but the final line follows it), or exit 0 with the last "Elapsed Time" line showing game time = the replay's length (ReplaySimulation prints no other termination marker for a single replay) | identical files holding only the opening lines for frames 0 and 100: exit 3 (before: 0); a reference whose only "Elapsed Time" line is a progress line (10:00/20:00), exit 0: exit 3 (before: 0) |
| 4 (Astra P2, Fable #4): exit 1 accepted unexplained; the frame loop stopped at the first one-sided frame when a runner failed; LAST=08 read as octal; exit-2 paths left the install copy and the prefix | native exit 1 only with "engine: FAIL: K unexpected assertion(s)" as its only failure, the reference's exit 1 only with its mismatch line; a one-sided frame of a failed runner is skipped and listed, later frames still compared; leading zeros dropped (at most 9 digits); an EXIT trap removes the copy and the prefix (inside the sandbox) on every exit once setup has begun | native exit 1 without the line, reference exit 1 without the mismatch: exit 3 (before: 0); a difference at frame 100 after a skipped frame 50: exit 1 (before: 3, nothing reported); LAST 08: compared 0-8 (before: an arithmetic error, exit 1); after the Documents-link refusal the copy and the prefix are gone (before: left) |
| 5 (Astra P2, Fable #6): ctest_matrix.sh trusted its parsed lines only | ctest's nonzero exit fails the tree; a parsed count other than the announced K/N total fails it; names are the word after "#N: " (a4c0e698e) | native_ctest_matrix_script (mock ctest): one pass then exit 8, 3 announced and 2 printed, "***Exception: SegFault" named native_c, not SegFault; the previous script failed all three |
| 6 (Fable #1): replay_object_check.py required a selected object to be the commanding player's | SelectionXlat.cpp selects one enemy, neutral or allied object on its own (selectEnemies/Civilians/Friends append one object) and GameLogic::onCreateSelectedGroup / onRemoveFromSelectedGroup check no owner: a selection or deselection of one object must exist but may be anyone's; one of several objects must be the player's. replay_list.py --objects prints the object count (ffb23b178); batch 23's row B corrected in place; samples regenerated (same objects, now "selected alone") | native_replay_object_check: a single selection and deselection of player 2's object pass (failed before); several objects with one foreign, and a single nonexistent one, fail |
| 7 (Fable #2): the first-mismatch baselines are exactly the first recorded MSG_LOGIC_CRC frame plus one (111 -> 112, Golden 112 -> 113, Generals 165 -> 166): a mismatch is only seen when a recorded check runs, so the gate cannot fire on any committed replay | said so in both baseline headers, in E1 above and in handoff.md; the native CRCs of frames 0, 100 and 200 are pinned per replay (retail_windows_replays_<game>_crcs.txt, judged by retail_crc_pins.sh): any difference, either direction, fails, with a message on what to do when a fix changes them; the test writes the observed values in the same format (crc_pins_observed.txt in its output directory), the regeneration path (99bc70a47) | native_retail_windows_replays_baseline: a changed pinned CRC with the first mismatch still at its baseline, a log without a pinned frame's CRC, a replay without pins: each fails (the previous script passed all three). The values are identical in five builds (below) |
| 8 (Fable #5): a trailing `--dump-objects-at` with no value was ignored (`--frames 1 --dump-objects-at` ran and passed) | the option is matched alone and a missing value refused, exit 2 before anything is created (25c9de5c8) | native_headless_driver_args: two new cases; before, the run went ahead and created its root |

Pinned frames (7): the reviewer asked for frame 100 and, for the Generals
replay, the frame before its first check (164). A replay computes its CRC
only every 100 frames (GameLogic: `m_frame % getCRCInterval() == 0`), so
there is no native CRC of frame 164 to pin without adding a CRC computation
to the playback; frame 200 is the first native CRC after every replay's first
check, and frame 0 localizes a change to map load. The values of all 16
replays at frames 0, 100 and 200 (played to frame 201) are identical in GCC
ASan+UBSan debug, Clang ASan+UBSan debug, GCC TSan debug, GCC -O2 and Clang
-O2 (a `linux-amd64-release` tree configured with Clang, build/b24-clang-rel)
builds, and the -O2 test run wrote observed files equal to the committed
ones.

What compare_replay.sh enforces now (its header says the same): writes after
the run directory is pinned happen only in that directory, whatever its path
or the paths below it are swapped for; the remaining path-based writes are
the run and probe directories' creation in WORK (after WORK passed
retail_check_root) and the probe directory's removal. Wine's and the native
engine's /tmp is a private tmpfs. The native engine now runs inside the
script's sandbox, which needs nested bwrap (unprivileged user namespaces
inside the sandbox); verified on this machine only. The exit-0 rule for the
reference (game time = replay length) has not met a real run: every
committed Windows replay mismatches, so the reference always ends with exit 1;
if a whole playback ever ended a second short of the header's length, it
would be reported incomplete (the safe direction).

A real comparison with the new script (366648, LAST 111, the b21-ref
reference, GCC ASan debug native): no difference, complete, 57 frame files,
checkpoints 0 and 100; both frame-file sets byte-identical to batch 23's; the
install copy and prefix removed; ~/Documents unchanged (a listing taken
before this batch's runs compared after them).

Found, not fixed: running the retail replays under TSan (outside the matrix,
which runs only the `thread` label there) reports one data race per run:
GameEngine::init's initSubsystem assigns `TheGameResultsQueue` on the main
thread while the GameResultsQueue's worker thread, started in its
constructor, already polls the global (GameResultsThread.cpp:227). Upstream
engine code; the worker only dereferences it once set.

Windows: no file a Windows build compiles changed (all changes are under
Tests/Native, built only with RTS_BUILD_NATIVE_FOUNDATION_TESTS, OFF in every
MinGW tree here), so there was no `-E -P` comparison to make.

Configurations run (code at 2eda08487; `Tests/Native/ctest_matrix.sh` with
its new checks, HOME and XDG in a scratch directory, the retail installs
given by RTS_RETAIL_ZH_DIR / RTS_RETAIL_GENERALS_DIR; presets with
`-DRTS_BUILD_GENERALS=ON` in build/b14-*):

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan (`linux-amd64-asan`) | 82 tests: 82 passed, 0 skipped, 0 failed |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 82: 82 passed, 0 skipped, 0 failed |
| GCC -O2 (`linux-amd64-release`) | 84: 84 passed, 0 skipped, 0 failed; Windows replays at their baselines and pins (observed = committed) |
| TSan (`linux-amd64-tsan`, thread label) | 5: 5 passed, 0 skipped; repeated until failure up to 20 times: none |
| The changed script tests, guard and isolation tests (8) in the three trees | 5 of 5 repeats each |

Deviations: items 1-4 are one commit (they rewrote the same script's flow);
the run directory swapped for a link is refused by bwrap (exit 2) rather than
followed into the pinned directory, and the cleanup cannot run then (bwrap
refuses that mount too), so the moved directory keeps its empty
subdirectories; demonstrating the old script's failures ran it with HOME and
XDG inside the test's scratch directory, and in six of the twenty cases the
old script failed only because its mock native runner (which it did not
sandbox; the real driver isolates itself) wrote outside.

Not verified: the comparison script on a bwrap without `--bind-fd` or without
nested user namespaces (it refuses, or reports the native runner incomplete),
macOS, any VC6 or MSVC build.

## Batch 25: a CRC oracle, uninitialized memory, the port's own diff (2026-11-17)

Written on a side branch (port/replay-desync-batch23, from e11be4cdb, in
parallel with batches 23 and 24 above, where it was called batch 23) and
merged after batch 24. Its "previous text" and "HEAD" are that branch's.

Same machine and installs (only read). Outcome: no cause found; the first
mismatch of all 16 Windows replays is unchanged (table below). What this
batch adds is a way to test a hypothesis against a replay's recorded CRC
without a VC6 build, the exclusions it and the other experiments gave, and a
narrower list of what is left.

### Tools (committed)

- `RTS_CRC_DUMP_PREFIX=<path inside --root>` and `RTS_CRC_DUMP_FRAME=<N>`
  (native only, `Common/CRCWordDump.h`): every 32-bit word that
  GameLogic::getCRC adds in the logic update of frames 0..N is written in order
  to `<prefix>.f<frame>.words`, with `<prefix>.f<frame>.ctx` naming the word
  index of each section marker, object (ID, template), snapshot type and the
  random seed (base seed and seed CRC). Only the XferCRC that getCRC opened is
  dumped. [Batch 27: the files are created new, never through a link; a
  frame's k-th dump is `<prefix>.f<frame>.<k>`; the frame must be a plain
  number and the directory must exist; see that batch.]
  `RTS_REPLAY_CRC_LOG=1` prints every replay check as
  `crc check: frame N computed X recorded Y` (both games; N is the check's
  frame, 110 for 366648.rep, not the compared CRC's frame, 100). Windows text: MinGW
  i686 `-E -P` of XferCRC.cpp, both GameLogic.cpp and Recorder.cpp and
  GameState.cpp identical to the previous text. [Corrected at the merge: in
  a release tree only. The `#ifndef _WIN32` blocks added lines to both
  GameLogic.cpp and Recorder.cpp, which moved the `__LINE__` the memory
  pools' `NEW` takes in Windows debug builds (Recorder.cpp's
  `new(__FILE__, 1814)` became 1821). The hooks are now the `CRC_DUMP_*`
  macros, written on existing statement lines and empty on Windows
  (CRCDebug.h); see batch 26's merge notes.]
- `Tests/Native/tools/crc_oracle.c`. XferCRC's update is
  `crc = rotl(crc, 1) + word`, starting at 0, and each step can be undone; run
  forwards from 0 and backwards from the recorded CRC, the stream gives, for
  every position, the one word that would make the CRCs equal with every other
  word as native has it. Modes: `single` (any word within an integer/ulp delta
  or 1-2 bit flips), `seed` (the seed word the recorded CRC needs, searched
  among the logic RNG's states from the replay's base seed), `object` (every
  combination of up to ±RANGE ulps on chosen words of each object block), each
  printing its expected number of false hits; `selftest` on a synthetic
  stream. `crc_sections.py` diffs two dumps by section and object.
- Tests: `native_crc_oracle` (self-test) and `native_retail_zh_crc_words`
  (retail label): 366648.rep's frame-100 dump must reproduce the CRC the engine
  computed (nothing reaches the CRC past the dump); the oracle's verdicts are
  printed, not judged.

Object block layout in the stream (both games): word 0 the status byte, 1-12
the transform rows (translation at 4, 8, 12), 13 the ID, 14-15 the upgrade
mask, then the experience tracker, health, weapon bonus, damage scalar and
weapons.

### The oracle on all 16 replays

Each replay's first checked CRC is native's frame-100 CRC, the Golden and
Generals 1v1v1v1v1v1 replays' too: their recorded CRC messages arrive later
(frames 112 and 165, the CRC interval being 100 in both, so with more
latency), the checks print as 111 and 164, but the dump that reproduces the
computed value is frame 100's in both. This corrects batch 20, which read
99 and 164 as the CRCs' frames.

| Replay | computed / recorded | single word (±4096, 1-2 bits) | seed only (≤ 20M calls) | one object's translation (±30 ulps) |
| --- | --- | --- | --- | --- |
| ZH 2v6 PC03 | EEE4775F / 4980E3E5 | 0 hits | excluded (native at 664 calls) | 0 hits |
| ZH 2v2 Derky | D9C721A5 / D8A198C0 | 0 | excluded (202) | 0 |
| ZH 2v2 Nic | 1139CD34 / 6CA04683 | 0 | excluded (247) | 0 |
| ZH 2v2 amoor123 | 70F7A91A / 3C95AE7A | 0 | excluded (243) | 0 |
| ZH 2v2 Kana | 072A3BB4 / 52616B65 | 0 | excluded (238) | 0 |
| ZH 2v2 babai | 7B70054D / 2565A42E | 0 | excluded (232) | 0 |
| ZH 2v2v2 Emkill | DFF456EB / 389C2514 | 0 | excluded (490) | 0 |
| ZH 3v3 Supremacy | 77637EAB / 6B22F37E | 0 | excluded (432) | 0 |
| ZH 366648 | 0499BFC7 / 659E2F68 | 0 | excluded (48) | 0 |
| ZH Golden | 871365BE / D95AD196 | 0 | excluded (132) | 0 |
| Gen 2v4 | 4DA6C9A3 / 2EC035F0 | 0 | excluded (322) | 0 |
| Gen 2v6 AKAKIY | F3925C0B / 10739A1E | 0 | excluded (435) | 0 |
| Gen 1v1v1v1v1v1 | 1258BFC1 / 762314C3 | 0 | excluded (107) | 0 |
| Gen 1v1v1v1v1v1v1 | DC18AFFB / 49536FA6 | 0 | excluded (151) | 0 |
| Gen 2v2v2 | E9F77166 / CD9C7DC2 | 0 | excluded (97) | 0 |
| Gen CW OoE | 1BFED852 / AE9B0FCB | 0 | excluded (60) | 0 |

Expected false hits per replay: about 0.1-0.5 (single word), 0.005-0.05
(object). So in none of the 16 does the recorded CRC differ from native's by
one slightly-off value, by the number of logic random calls alone (with
everything else equal), or by one object's position within 30 ulps. The
difference at frame 100 is spread over several words (most likely moving
units and the shroud cells their looking changes), which the oracle cannot
enumerate; it needs the recording build's words (below).

What changes between frames 0 and 100 natively (`crc_sections.py`, frame-0
against frame-100 dump): in every replay the starting dozers/workers'
transforms (human dozers move a few units from where they were placed
without any command, e.g. 602.51,2412.65 to 600.5,2410.5; AI dozers move
about 40 units), the seed, a few hundred shroud
words of the partition manager, two pathfinder queue words of the AI section
and, with AI, the player list; objects created and destroyed (each Hard AI's
starting Command Center replaced by its build list's at frame 0, its barracks
at frame 1, script-made SpySatellitePing objects at frame 1, a tree cleared by
an AI barracks); in 366648 also six AvalancheChunk objects (random orientation
at creation); in the Kana replay civilian cars. Object IDs after frame 100
still match the recordings: in the Derky replay the human players later
select 877, 878, 883, 885 (native: their new dozers, created at 463-1004) and
set rally points on 879/880 (native: their barracks), so object creation
order and timing follow the recorded game through frame 1500. The difference
is numeric, not behavioural.

### Uninitialized memory: excluded on the logic paths of two replays

Batch 17's zero/pattern initialization does not exclude a VC6 leftover that
acts unlike both 0 and the 0xFE pattern (a large positive float, say). A
Clang MemorySanitizer build (local, not committed: `-fsanitize=memory
-fsanitize-recover=memory -fsanitize-memory-track-origins=2`, the game's own
zero-filling allocator linked in with `-fno-sanitize-link-c++-runtime`, the
sscanf INI float path because libstdc++'s compiled `from_chars` is not
instrumented, and an ignorelist for the file system code whose
std::filesystem calls are) played 366648 and the Derky replay to frame 112.
Every stack-origin report is in fonts, file listing, INI string buffers,
replay-header parsing or the stealth detector's client-side bone lookup;
none is on a value that reaches logic state, and the CRC (which MSan would
have reported when printed, poison propagating through arithmetic) was never
uninitialized. So no uninitialized stack or heap read takes part in these
two replays' first 112 frames. The MSan build's CRCs equal GCC's
(0xC779E86B/0x0499BFC7 and 0xA1DC627A/0xD9C721A5): Clang and GCC agree on
these replays. Statically, `clang -Wsometimes-uninitialized
-Wconditional-uninitialized` over the logic units gives ten candidates, none
on the early paths (one to note: with RETAIL_COMPATIBLE_CRC
`ScriptActions.cpp` getHumanPlayerMask ANDs into an uninitialized mask, as
retail did, for reveal/shroud-at-waypoint actions without a player).

### Other exclusions

| Candidate | Finding |
| --- | --- |
| VC6's for-loop scope (a for-init variable lives on in the enclosing block, shadowing an outer one) | `clang -Wshadow` on the logic units: 16 for-init declarations shadow a local; in none is the name used after the loop in that block |
| hash_map iteration order (STLport against libstdc++) | logic only looks hash maps up; nothing iterates one into state |
| sort ties, heaps, shuffles | std::sort only in PartitionSolver (transport loading); no random_shuffle, partition, heap or merge algorithms in logic; list::sort is stable in both libraries |
| two logic-random calls in one expression (unspecified order) | none on one line; GCC and Clang (different argument orders) agree on these CRCs |
| native NullTerrainVisual::getTerrainTile returns null (Windows -headless returns the tile, for RestrictConstruction) | the retail INI has one RestrictConstruction, `= No` |
| random factions | each human's resolved faction (random ones included) matches what that player builds |
| INI integer parsing (from_chars against VC6's sscanf) | `+` and 32-bit wrapping are handled as sscanf does; INI loading calls setFPMode first, so load-time arithmetic is at PC=24 in VC6 too |
| `(Real)u * theMultFactor` in GetGameLogicRandomValueReal (VC6 keeps fild's exact integer) | theMultFactor is exactly 2^-32: the same result |
| CRC::computeCRC's VC6 asm, fast_float_trunc's asm | equal to their C branches (shl/adc; same masked shift); Matrix3D::Multiply's and Fast_Slerp's asm are `#if 0` |
| wall-clock time in logic | profiling only |
| the port's own changes to shared code | MinGW i686 `-E -P` of all 826 engine/WWMath/Lib translation units, origin/main (the merge base) against HEAD: 807 differ, almost all through added system and compat headers; the logic units' own differences are `__LINE__` arguments, equivalence-preserving rewrites (RandomValue's range arithmetic without overflow, XferCRC's memcpy loads, DiscreteCircle's `<< 1` as `* 2`), moved code (WeaponBonus, the module registrations) and `#ifndef _WIN32` blocks. A full token-level review of the 51 units with unit-specific differences was not done |

### Audio lengths and music completion (a lead from the SDL3/OpenAL work)

The lead: scripts turn audio lengths into logic frames
(ScriptEngine::isSpeechComplete/isAudioComplete through
AudioManager::getAudioLengthMS) and ask AudioManager::hasMusicTrackCompleted;
native's AudioManagerDummy answers 0 and FALSE, while the recording clients
ran Miles. Windows `-headless` (upstream's replay CI) uses
MilesAudioManagerDummy, which keeps MilesAudioManager::getFileLengthMS (its
override is commented out) and answers FALSE for music completion. Measured
natively with local logging (reverted) on all 16 replays:

| Question | Finding |
| --- | --- |
| Are speech/audio-length conditions evaluated? | never, in any replay, through frame 3000: getAudioLengthMS is not called |
| Music completion | evaluated from frame 0 (29 calls a frame in Zero Hour, 23 in Generals, the multiplayer music scripts), FALSE every time natively; real Miles answers TRUE only after a playing track has looped the asked number of times, which no track does in 3.3 s, and Windows -headless answers FALSE |
| Does audio draw logic randomness before the check? | no logical audio event is added and no audio filename choice draws from the logic RNG (GameLogicRandomValueUnchanged advances it under RETAIL_COMPATIBLE_CRC) before frame 112 in any replay, so whether audio is switched on (Miles turns it off when mss32.dll fails to load) does not matter there either |

Experiments (env-switched, reverted), all 16 replays to frame 400: the
headless manager reporting 5000 ms for every file, and
hasMusicTrackCompleted forced TRUE (an upper bound no build produces that
early: the music scripts only start the next track). Every frame-100 CRC and
first mismatch is identical to the baseline (112 x14, 113, 166). A length
table read from the archives (and the IMA ADPCM question, the fact chunk's
sample count against the last block's padding) was not built: no length is
asked for before frame 3000, so any value gives the same result. [Built
since, on the parallel device branch: batch 26, "Miles' file lengths,
measured", every retail file's length as the retail mss32.dll answers it;
the native headless layer still answers 0.] The lead is
excluded for the first check of all 16 replays; it can matter later in games
or on maps whose scripts wait on speech.

### What remains, and what a VC6 log would add

Not excluded: (1) a multi-word numeric difference in the moving units
(locomotor, pathfinding, the dozers' initial placement and drift) and the shroud,
which the oracle cannot enumerate; (2) VC6 codegen effects the x87
reference does not model: exponent range and denormals of register-held
intermediates, which depend on where VC6 spills; (3) STLport behaviour that
the above does not cover (allocation-order dependence, undefined behaviour on
invalidated iterators). The retail pathfinder's moveAllies use-after-free is
not hit before the first check in 366648 or the Derky replay: the debug ASan
build (malloc-based null allocator) plays both to frame 112 without a report
and with the same CRCs, so neither heap misuse nor the allocator takes part
there; (4) the map-load items of the
list from batch 21 beyond what MSan, the object-ID oracle and the frame-0
diff cover (waypoints, bridges and roads, partition setup, team and build
list setup, script engine start).

A VC6 build that writes the same word dump for one replay's frame 100 (the
hook needs no more than XferCRC::addCRC and getCRC's markers; it is native
only here because Windows text must not change) would turn the oracle into a
direct comparison: the first differing word names the section, object and
field, and two dumps of frames 0 and 100 would say whether map load already
differs. A VC6 per-frame CRC log (`-DebugCRCFromFrame 0 -LogObjectCRCs
-SaveDebugCRCPerFrame`, debug builds) would give the first differing frame
and object, as batch 15 did against the MinGW reference.

### Configurations run (at d75f5152f plus these docs)

| Configuration | Result |
| --- | --- |
| GCC 16 debug ASan+UBSan (`linux-amd64-asan`, Generals on) | `ctest -R '^native_'` 77 of 77 (the new retail test is not registered in debug builds; its first run there failed on the custom map's debug assertions, which is why) |
| GCC -O2 (`linux-amd64-release`, Generals on) | 80 of 80, with both Windows replay tests (first mismatches 112 x14, 113, 166) and native_retail_zh_crc_words |
| Clang MSan (local, not a preset) | 366648 and the Derky replay to frame 112: no report on logic state; CRCs as GCC's |
| MinGW i686 `-E -P`, touched Windows-visible files against HEAD | identical |

Not run: Clang ASan, TSan, the x87 reference under Wine (no change to the
simulation; the dump hooks are native only).

## Batch 26: phase 1 devices, SDL3 input and OpenAL audio behaviour (2026-11-17)

Written on a side branch (t3/sdl3-openal-device-behavior, from e11be4cdb, in
parallel with batches 23-25, where it was called "Phase 1 devices") and
merged after batch 25; its test counts are that branch's, before the
merges (the merged tree's are in handoff.md).

The batch 14 skeletons (`RTS_BUILD_SDL3_DEVICE`, `RTS_BUILD_OPENAL_AUDIO`,
still off by default) now follow the Windows devices' logic (WinMain's
WndProc, Win32Mouse, DirectInputKeyboard, MilesAudioManager) case by case.
That is what was compared: the code paths, and the engine-side results under
SDL's dummy video driver and OpenAL Soft's loopback and null backends. The
mixed output was not compared with Miles', and nothing ran on a real display,
input device or sound card. The review fixes of 2026-11-18 (next section)
corrected several places where they did not follow Windows.
Only native-only files changed (`Core/GameEngineDevice/{Include,Source}/
{SDL3Device,OpenALDevice}`, `PlatformDevices.cmake`, `Tests/Native`); no file
a Windows target compiles was touched, so there was nothing for a MinGW `-E`
comparison to compare.

### SDL3 window, keyboard and mouse

- Keyboard: every KeyDefs.h key but KEY_KANJI has an SDL scan code (keypad,
  the Japanese keys, F13-F15, the Windows and media keys under their DIK
  values; KEY_KANJI is NEC PC-98's DIK_KANJI and has no SDL scan code;
  KEY_CIRCUMFLEX is 0x90, also DIK_PREVTRACK, and is reached only through the
  media previous-track key, while a Japanese keyboard's ^ key is the '=' key's
  position, KEY_EQUAL, as under DirectInput; not tried with a real Japanese
  keyboard); the ISO
  key left of Enter shares DIK_BACKSLASH with the US backslash key, as under
  DirectInput. An event without a scan code falls back to its key code
  (printable ones by their US layout key); against SDL's own key map the
  fallback agrees for all 118 keys both name (the ISO `#` key excepted).
  Modifiers and repeats stay the engine's (Keyboard::updateKeys,
  checkKeyRepeat); caps lock's state comes from the events.
- Mouse: Win32Mouse's rules (cursor untouched without focus, hidden for NONE or
  invisible, restored on focus), the engine's capture rules carried out with
  SDL's mouse grab, window pixels, X1/X2 ignored, precise wheels scaled to
  WHEEL_DELTA. The game's .ANI cursors are not loaded: engine cursors map to
  SDL system cursors.
- Window: WinMain's WndProc case by case (focus: keys reset, mouse focus and
  capture, GameEngine::setIsActive, audio mute; enter/leave; move/resize;
  close: MSG_META_DEMO_INSTANT_QUIT or setQuitting; motion dropped while
  inactive or outside, wheel outside).
- Text: natively nothing delivered characters to text gadgets before (they
  take characters only as GWM_IME_CHAR, which on Windows comes from WM_CHAR
  through the IME manager; the native IME manager is a null one). SDL3Window
  now sends each committed character (32 and up) and Enter to the window the
  IME manager is attached to, with SDL text input on only while one is
  attached; compositions (SDL_EVENT_TEXT_EDITING) are ignored, so an input
  method's UI is never drawn, only its committed text arrives.

`native_sdl3_input` (SDL_VIDEO_DRIVER=dummy): the dummy driver makes real
focus, enter/leave, resize and warp-motion events (hiding and showing the
window, SDL_SetWindowSize, SDL_WarpMouseInWindow); keys, buttons, wheels and
text are pushed into SDL's queue. It checks the engine side: Keyboard::update's
key states and modifiers, the engine's 333 ms repeat, caps lock and printable
characters, MSG_RAW_KEY_DOWN / MSG_RAW_MOUSE_* on the message stream,
Mouse::update's absolute positions, the capture state machine against SDL's
grab, the cursor rules, the audio mute, and GWM_IME_CHAR through a window of
the dummy window manager.

### OpenAL audio

- Decoders (`OpenALAudioFile`): RIFF WAVE PCM (8, 16 bit) and IMA ADPCM, MP3
  through libmpg123 (now required with `RTS_BUILD_OPENAL_AUDIO`), over the
  engine's File (BIG archives) or memory. Against ffmpeg, on files taken from
  the retail archives: IMA ADPCM mono (bairatta.wav), stereo (cbusroll.wav)
  and speech (dxxoc001.wav) identical sample for sample; an MP3 track
  (CHI_10.mp3) of the same length, differing by at most 1 (different MP3
  decoders). ffmpeg also decodes the padding of an ADPCM file's last block
  (up to a block, a few ms) where this decoder stops at the `fact` chunk's
  count. Miles reported neither (measured since, next section).
- `OpenALAudioManager` is an AudioManager of its own (no longer
  AudioManagerDummy's): MilesAudioManager's request, playing and fading list
  logic over OpenAL sources (2D and 3D pools of SampleCount2D/3D, portions,
  loops, limits, priority kills, the sample cache within AudioFootprintInBytes
  with Miles' eviction rules (unused files first, then lower priority files
  in use; oldest first within each, where Miles walks a hash map in its own
  order), music and speech streams through a buffer
  queue, getEffectiveVolume per category, pause/resume, the fade over
  TimeToFadeAudio, forced sounds, OpenAL's inverse distance clamped rolloff
  (the law Miles' providers document; their output was not compared), an EFX
  low pass for off-screen 3D sounds with LowPassCutoff, file lengths by
  Miles' rules since the review fixes). Sample completion is polled in
  update(), so the next portion or loop of a sound starts at the next update
  (a gap of up to a frame), except permanent single-file loops, which loop on
  the source; since the review fixes a refill thread keeps the streams fed.
  Stereo files asked for as 3D sounds are refused, as Miles refused them.
  `setLoopback()` renders through ALC_SOFT_loopback instead of a device.

`native_openal_audio`: the decoders against an IMA ADPCM encoder written in
the test (the decoder must reproduce the encoder's reconstruction exactly)
and a 2.5 KB MP3 fixture (`Tests/Native/Data`, the ffmpeg command in the
test); then the manager as TheAudio over audio INI files and a BIG archive on
a loopback device, mixing the output itself between updates: levels, centred
2D sounds, 3D panning both ways, the distance rolloff (an eighth of the level
at 8 times MinRange), gains per category, pause (AL_PAUSED, silence), mute,
music loops counted (hasMusicTrackCompleted), nextMusicTrack, the fade
falling frame by frame, uninterruptible speech, loops and portions, limits,
priority kills, the cache's eviction and refusal, lengths, forced sounds,
reset; then the same manager on OpenAL Soft's null backend in real time (a
0.25 s sound ends after 0.26 s).

`native_retail_{zh,generals}_audio` (label `retail`, `retail_audio.sh`): the
retail guard (skip 77 without the install or a working bwrap, root checks,
the install's listing compared after the run) and a verified read-only bwrap;
the test links the install's archives (Zero Hour: and ZH_Generals', loaded
after, as Windows loads the InstallPath archives) into its run directory and
decodes every file the audio INI names. Zero Hour: 6508 names, 3274 PCM,
3094 IMA ADPCM, 55 MP3, 85 not in the data, none failing (7.2 hours of audio
in about 12 s); vanilla Generals: 4860 names, 50 not in the data, none
failing. Then the GUI click, AirRaidSiren placed to the right, a speech line
to its end and an MP3 track (5 s, then its 2 s fade) on a loopback device.

### Findings for the logic

- Script conditions turn audio lengths into logic frames (ScriptEngine.cpp,
  the "has the speech / audio completed" checks via getAudioLengthMS) and one
  asks whether a music track has looped (hasMusicTrackCompleted). Windows'
  `-headless` uses MilesAudioManagerDummy, which opens Miles to answer real
  file lengths (Caball009's bugfix note) and answers FALSE for music
  completion, as the native headless AudioManagerDummy does: only the lengths
  differ (native answers 0). Scripted maps that wait on speech can therefore
  run differently in native headless runs. This is NOT the cause of the
  Windows replays' desync: batch 25 (a986b4661, branch
  `port/replay-desync-batch23`, "Audio lengths and music completion") logged
  all 16 replays natively: getAudioLengthMS is never called through frame
  3000, and with every length reported as 5000 ms or music completion forced
  TRUE every frame-100 CRC and first mismatch stayed the same. The OpenAL
  decoders now answer Miles' lengths without a device (next section); that is
  not wired into the headless layer (deliberately, not on this branch).

### Configurations run

All three presets configured with `-DRTS_BUILD_GENERALS=ON
-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON` (GCC 16, Clang 23, SDL 3.4.18, OpenAL
Soft 1.25.2, libmpg123 1.33.7), retail data present, bwrap isolation on:

| Configuration | Result |
| --- | --- |
| `linux-amd64-experimental` (GCC debug), `ctest -R '^native_'` | 83 of 83 (the 79 before plus `native_sdl3_input`, `native_openal_audio`, `native_retail_{zh,generals}_audio`), Windows replay tests included |
| `ctest --preset linux-amd64-asan` (GCC ASan+UBSan) | 81 of 81 (77 before plus the 4): the full run passed 80, failing `native_openal_audio` on a use after free in the test itself; after the fix the device tests were run again (5 of 5) |
| `ctest --preset linux-amd64-clang-asan` (Clang ASan+UBSan, no PCH) | 81 of 81, the same way (80 in the full run, the fixed test passing after) |
| The device tests and `native_startup_strings` with `ASAN_OPTIONS=...:check_initialization_order=1:strict_init_order=1` | GCC: 6 of 6. Clang: every one fails before main, in WWLib's static CPUDetectInitClass reaching StringClass's mutex (cpudetect.cpp:1166 -> wwstring.cpp:88), `native_startup_strings` too: a pre-existing initialization-order report outside the devices (explained in the next section: real but benign, and it makes Clang's strict init-order run say nothing about engine-linked tests) |
| TSan, -O2, MinGW, Wine references | not run (no thread, release or Windows-visible code changed) |

### Not verified

- Anything with a real display, keyboard, mouse or sound card: only SDL's
  dummy video driver and OpenAL Soft's loopback and null backends ran. No
  input method was used (compositions are ignored by design). macOS and arm64
  not built.
- How the mixed output compares with Miles' (levels, panning law, rolloff
  beyond the minimum range, the speaker types, Miles' "Mono Delay" filter).
- The game's own cursors (.ANI), a native client entry point using these
  devices (the engine still runs with `-headless` devices everywhere).

## Batch 26, continued: the phase 1 devices' review fixes (2026-11-18)

Two reviews of the branch (Fable 5.2, Astra) found real defects and
overclaims. Fixed on `t3/sdl3-openal-device-behavior`, one commit (or two)
each, every fix with a test; "before" is what the new test reported against
the code before the fix (built and run that way, not inferred). Still only
native-only files changed (the device folders, `Tests/Native`, docs).

| Item | Fix | Test, and what it showed before |
| --- | --- | --- |
| A (Astra P1) cache entries kept the loading event's AudioEventInfo pointer; reset() deletes a map's own infos (removeLevelSpecificAudioEventInfos) while the file stays cached; a later hit kept the dangling pointer and an eviction read it | the priority is kept by value | a map's sound, reset, the file reused by an INI sound, then a higher priority file evicting it in use: before, ASan heap-use-after-free in freeCacheSpace |
| B (Astra P2, Fable L6) WAVE/MP3 size arithmetic | RIFF walk and frame counts in 64 bits; at most 2^31 - 1 frames; a chunk past the end of the file refuses the file (it was clamped); negative read counts read nothing; openSample refuses a file over AudioFootprintInBytes from its header (MP3: a frame scan) before decoding and decodes at most that much; forced sounds at most 64 MiB | a virtual 1.5 GiB IMA ADPCM file and an odd chunk ending at 2^31 - 1 (before: UBSan signed overflows), chunks past the end (before: clamped), read(-1) on an MP3 (before: ASan heap-buffer-overflow in mpg123_decode), a file over the footprint not decoded first; and 60000 mutated WAVE/MP3 files through every decoder entry point (about 2 s under ASan+UBSan, clean in GCC and Clang) |
| C (Astra P2) a key queued just before a focus change was replayed after Keyboard::resetKeys | SDL3Keyboard::clearPending on every focus change (before resetKeys): the queue dropped, caps lock read from SDL until the next key event (DirectInput's buffer goes with its device) | control down and focus lost in one pump: before, control replayed and caps lock stale |
| D (Astra P2) music passes were counted per buffer holding a loop end, after that buffer played | every end of a pass recorded at its frame, counted once the source's offset passes it | a 1000-frame track: exactly samples/1000 passes after each frame (before: 0 after 2 frames); the 0.5 s MP3 has 3 passes at 1.83 s (before: 0) |
| E (Fable #2) SDL_EVENT_WINDOW_CLOSE_REQUESTED and the SDL_EVENT_QUIT that follows it for the last window both appended MSG_META_DEMO_INSTANT_QUIT | a quit after our close request in the same pump is that close's | the test now has an engine (a GameEngine in static storage): one click, one message (before: 2); a lone quit, one; two pumps, two; outside a match, setQuitting |
| F (Fable #3) streams refilled only in update(): 0.74 s of queue at 44.1 kHz | a refill thread (every 10 ms, as Miles' timer thread streamed): it touches only the streams, their files read into memory at start (at most 64 MiB), OpenAL, under one lock; update() pumps under the same lock and handles completion | a 4 s speech line mixed 3 s in real time without update(): heard throughout (before: silent from 1.5 s, 44 of 90 frames); `native_openal_audio_threads` (label `thread`) runs it under TSan: clean (the null backend part is left out: OpenAL Soft's own mixer thread is uninstrumented and TSan reports its ring buffers, 4 reports with and without the refill thread) |
| G (Fable #4) pause marked an ended-but-unpolled sample paused and resume restarted it | only AL_PLAYING sources pause, only AL_PAUSED ones resume; a dry stream is held | pause/resume of an ended sample: before, it played again |
| H (Fable #5) completed()/startNextLoop() closed the ended portion with its buffer still on the source; evicting it failed alDeleteBuffers, and the alGetError() before alGenBuffers discarded the error | the buffer detached first; errors pending before an operation are counted (checkError), not discarded | three portions in a one-file cache: before, 3 live buffers for 1 cached file |
| I (Fable #1) getFileLengthMS was the decoded length | Miles' rules, measured (below) | `native_retail_{zh,generals}_audio` against the measured table: before, 8 the same, 6415 different (Zero Hour) |
| J.a (Fable #6) 2D PitchShift | 2D samples play unshifted, 3D shifted, as Miles: measured, MilesAudioManager::playSample's AIL_set_sample_file resets the rate set before it (16537 set, 22050 after the file) | PitchShift 50%: 2D pitch 1, 30 frames for 1 s (before: 1.5, 20 frames); 3D 1.5, 20 frames |
| J.b (Fable #6) m_focus started TRUE: the first focus-gained event was dropped and the engine never became active; an unfocused window never deactivated or muted | create() applies SDL's focus flag as a focus event (optional SHOWN to create hidden); setInput gives a mouse the window's lost focus | first pump: engine active (before: inactive); a hidden window: inactive, muted, mouse unfocused, then shown: active, unmuted |
| J.c (Fable #6) the wheel undid SDL_MOUSEWHEEL_FLIPPED and rounded each event | SDL's value as it is (natural scrolling kept, as Windows' WM_MOUSEWHEEL); fractions summed, whole WHEEL_DELTA units sent | a flipped notch stays -120 (before +120); ten 0.005 steps and three -0.004 give 6 up, 1 down (before 10) |
| J.d (Fable #6) getHandleForBink() returns null | not changed (shared FFmpeg code): a blocker for the video phase, see below | none |
| J.e (Fable #6) SDL_SetTextInputArea never called; Enter during a composition | the area is the attached gadget's rectangle and follows it (caret offset unknown: 0); Enter while composing is the input method's | area (120, 340, 200 x 24) and following (before: unset); Enter during a composition: only the committed character (before: 0x0D too). No real input method was used |
| K (both) overclaims | wording here and in the comments; a delayed loop tested; the rolloff check relabelled (OpenAL's model, not Miles') | delayed loop: first pass after 6 frames, second 0.1 s + 200 ms later, playing in between |

### Miles' file lengths, measured

`Tests/Native/Reference/miles_lengths/miles_lengths.sh` runs an i686 MinGW
probe (`milesprobe.c`) that loads a copy of the retail Zero Hour mss32.dll
(sha256 441b290e...) and its MSS folder under Wine 11.20. Isolation: bwrap
with the file system read-only except the scratch directory, a private /tmp,
no network, HOME, XDG_* and WINEPREFIX in scratch, no display; Miles needs a
waveOut device, which Wine's ALSA driver gives over an ALSA "null" PCM
(ALSA_CONFIG_PATH), so no sound server is used and nothing is heard. The
probe asks, as MilesAudioManager::getFileLengthMS does, AIL_open_stream then
AIL_stream_ms_position's total, for every .wav and .mp3 in every BIG of both
installs (8620 distinct path/size pairs, 6196 files in the first run; a sample
handle's AIL_sample_ms_position agreed for all 6140 WAVE files). Rerunning
the script from a fresh prefix gives the same table
(`Tests/Native/Data/miles_lengths.tsv`).

The rules that reproduce every measured value:

- WAVE, PCM and IMA ADPCM: the data chunk's bytes * 1000 / the fmt chunk's
  nAvgBytesPerSec (as written in the header). For PCM this equals the frames'
  milliseconds rounded; for IMA ADPCM it is neither the fact chunk's count
  nor the padded blocks: of the first run's 845 IMA ADPCM files, the fact
  count's milliseconds (rounded) match Miles for 9, the padded blocks' for
  704 (the others are 1 ms off).
- MP3: the file's bytes, ID3 tags included, * 8 / the first frame's bit rate
  in kbit/s: an estimate, not the decoded length (Miles is about 48 ms longer
  than libmpg123's gapless length for most tracks, 144 ms for Silence60.mp3).
- Rounded to nearest, ties to even: one MP3 (CHI_05.mp3, 195992.5) is an
  exact tie and Miles answered 195992; no WAVE file is within 0.001 ms of a
  tie.

Not known: VBR or free-format MP3s (none in retail; the rule takes the first
frame's bit rate), WAVE ties, files with a data chunk past the end (none in
retail; the decoder refuses them), and whether Miles computed in float
(every retail value matches exact arithmetic). The lengths are NOT wired into
the native headless layer (AudioManagerDummy still answers 0); the batch 25
audit shows that does not affect the Windows replays' first check.

`native_retail_{zh,generals}_audio` compare getFileLengthMS with the table for
every file the audio INI names: Zero Hour 6423 the same, Generals 4810, none
different, none missing.

### Known, not changed here

- MilesAudioManager has item A's flaw: its AudioFileCache entries keep
  `m_eventInfo` pointers (MilesAudioManager.cpp, freeEnoughSpaceForSample
  near line 3247 reads `m_eventInfo->m_priority`), and reset() deletes a map's
  level-specific infos while their files stay cached. Windows code is not
  changed on this branch; it needs its own fix upstream.
- Video: FFmpegVideoPlayer.cpp (around line 316, under `RTS_USE_OPENAL`)
  casts `TheAudio->getHandleForBink()` to an `OpenALAudioStream*` and
  dereferences it. This OpenALAudioManager returns null and has no such
  stream class; no build defines `RTS_USE_OPENAL` today, so it is dormant,
  but it is a BLOCKER for the video phase: the video player and this device
  must agree on a movie audio stream before FFmpeg video is enabled with
  OpenAL. Shared code was not changed here.
- Clang's `strict_init_order`: the report (cpudetect.cpp:1166's static
  `_CPU_Detect_Init` constructor reaching wwstring.cpp:88's `StringClass::
  m_Mutex`, a FastCriticalSectionClass whose `std::atomic_flag Flag{}` has a
  non-constexpr constructor, so Clang initializes it dynamically) is real and
  pre-existing, and benign: before its dynamic initialization the zeroed
  storage is a cleared flag, what the constructor would make. But it fires
  before main in every engine-linked test, so a Clang strict init-order run
  proves nothing for them. A `constexpr` constructor on the non-VC6 branch of
  mutex.h would make it constant-initialized and silence it; that is shared
  code and separate work.
- Untested: the EFX low pass of off-screen 3D sounds (the tests have no
  tactical view, so every position is on screen), the stop of a 3D sound
  whose object died (needs game objects), anything heard on a sound card.

### Configurations run (after the review fixes)

At the last code commit (c0996b977), all presets configured with
`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON` (GCC 16, Clang 23, SDL 3.4.18, OpenAL
Soft 1.25.2, libmpg123 1.33.7), retail data present (`RTS_RETAIL_*_DIR`),
bwrap isolation on. ctest counts a skipped test as passed: skips are counted
separately here (there were none). HOME and XDG_* pointed into the build's
scratch directory for every run.

| Configuration | Passed | Failed | Skipped |
| --- | --- | --- | --- |
| `linux-amd64-experimental` (GCC debug), `ctest -R '^native_'`, Windows replay tests included | 84 of 84 | 0 | 0 |
| `ctest --preset linux-amd64-asan` (GCC ASan+UBSan) | 82 of 82 | 0 | 0 |
| `ctest --preset linux-amd64-clang-asan` (Clang ASan+UBSan, no PCH) | 82 of 82 | 0 | 0 |
| `ctest --preset linux-amd64-tsan` (label `thread`, now with `native_openal_audio_threads`) | 6 of 6 | 0 | 0 |

New since the phase 1 run: `native_openal_audio_threads` (84 = 83 + 1;
82 = 81 + 1). The Miles measurement ran once from the scratch prefix used
during development and once from a fresh one: the same table. Not run: -O2,
MinGW, the Wine reference fixtures (no Windows-visible file changed), and
the 60000-mutation fuzz beyond its 2 s default run in each sanitizer build.


## The merges of batches 25 and 26 (2026-11-18)

Both side branches started at e11be4cdb, in parallel with batches 23-24, and
both called their work "batch 23" (25) or "Phase 1 devices" (26). Merged
into `port/64bit-review-fixes` with `git merge --no-ff`, history kept
(1203b9325, bfa179f20); their sections above were renumbered, and so were
the code comments that point at them. Conflicts were only in the docs and
Tests/Native/gameengine.cmake (both sides added a test after the ZH Windows
replay test: both kept). No test or target names collide.

What the merges needed (one commit each, after them):

| Item | Fix | Verified by |
| --- | --- | --- |
| Batch 25's hooks shifted Windows debug line numbers: its `#ifndef _WIN32` blocks in both GameLogic.cpp and Recorder.cpp added lines, moving every later `__LINE__` (the memory pools' `NEW`: Recorder.cpp's `new(__FILE__, 1814)` became 1821). Batch 25 had compared a release tree | the hooks are `CRC_DUMP_*` macros on the existing statement lines, no semicolon of their own; natively CRCDebug.h includes CRCWordDump.h (braced statements), on Windows CRCDebug.h defines them empty; the replay check's print is `CRCWordDump::replayCheck` (ddf25013a). Including CRCWordDump.h on Windows (a first version) added a blank line to the -E output of every XferCRC.h user, hence CRCDebug.h | MinGW i686 `-E -P` of all 2035 units of a debug tree (b23-mingw; 2012 preprocess, the same 23 fail on both sides for generated headers) and all 2035 of a release tree (b14-mingw-rel), against 2f002959d: identical, apart from `__TIME__` in the release tree's two WinMain units. Before the fix: 4 debug units differed. Natively the dump is unchanged: 366648's frame-100 words reproduce 0499BFC7, recorded 659E2F68, 48 random calls, as in batch 25 |
| `RTS_CRC_DUMP_PREFIX` reached the engine unchecked (the driver refuses `-SaveDebugCRCPerFrame` outside --root, but the dump writes where the environment says; with `RTS_HEADLESS_ISOLATION=off` or on macOS nothing stopped it) | the driver refuses, before creating anything, a prefix that is not absolute, has no file name, or whose directory is not inside --root or is protected (3d979d51f) | native_headless_driver_args: five refused prefixes, one accepted |
| Batch 26's retail_audio.sh probed bwrap with a check answering 0, so a bwrap that ran nothing passed: the finding batch 23 fixed in the driver | the check answers 73 and also needs a directory of the script's own outside the run directory to be read-only inside (bfbe86389) | a fake bwrap exiting 0 (passed the old check) and one running the command unisolated: both refused |

Checked and fine: the replay CRC log prints `crc check: frame ...`, which
the Windows replay scripts' `^crc: frame` parsing does not match; the
pinned frame-100 CRCs of 366648 and the Derky replay (batch 24) equal batch
25's computed values; retail_guard.sh did not change on main, so the audio
tests use the same guards as the others; the batch 26 device tests set HOME
and XDG_DATA_HOME into the build tree themselves.

### Configurations run (after the merges, at bfbe86389)

`ctest -R '^native_'` through `Tests/Native/ctest_matrix.sh`, HOME and
XDG_* in build/b26-runs/home, the installs named by `RTS_RETAIL_*_DIR` (only
read), bwrap isolation on. The four matrix trees with
`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON`
(build/b14-*), and a default-options tree (`linux-amd64-experimental` with
only `-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON`: devices and Generals off,
build/b26-default):

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC 16 debug ASan+UBSan (`linux-amd64-asan`) | 88 of 88 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 88 of 88 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`), both Windows replay tests (pins and baselines held) and native_retail_zh_crc_words | 91 of 91 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (GCC, no sanitizer, `RTS_BUILD_OPTION_DEBUG` off), the ZH Windows replay test included | 79 of 79 | 0 | 0 |

88 = batch 24's 82 + native_crc_oracle + the five device tests; 91 = 84 +
the oracle, native_retail_zh_crc_words (not registered in debug builds) and
the five; 6 = 5 + native_openal_audio_threads. The default tree builds no
device code and registers no device test. Not run: the Wine reference
fixtures and the x87 comparison (no simulation change), Clang's
strict_init_order run (still blocked, see batch 26), anything on a real
display or sound card.


## Batch 27: review fixes for batches 25-26 and the merges (2026-11-18)

Fable 5.2 and Astra reviewed the merges of batches 25 and 26 (07e0d8ee4).
Every finding fixed, one commit (or two) each, each with a test that failed
on the code before the fix (built and run that way, not inferred) and passes
after. HOME and XDG_* pointed into build/b27-runs/home for every run; the
installs were only read.

| Item | Fix | Test, and what it showed before |
| --- | --- | --- |
| 1 (Fable #1, Astra; both reproduced) the CRC dump opened `<prefix>.f<frame>.{words,ctx}` with fopen("wb"): a symbolic link planted at the name was followed (isolation off: a file outside --root overwritten, through the real replay driver too), and under bwrap a hard link inside --root to a file elsewhere on the same file system was written through; the driver checked only the prefix's directory | the files are made by the new native-only `CRCWordDump.cpp`: the name unlinked (which removes a link, not its target), then `open(O_WRONLY \| O_CREAT \| O_EXCL \| O_NOFOLLOW, 0600)` and fdopen (f6768e74b). The driver requires the prefix's directory to exist and be the account's own, and removes the prefix's old dumps before the run by name through the directory's descriptor (f0414fe87). XferCRC.cpp's native block keeps its line count | `native_crc_word_dump` (the hooks through the production XferCRC, no driver): before, 18 of its 20 checks failed (symbolic, hard and dangling links written through or created). `native_headless_crc_dump_links` (the driver on the synthetic map for 120 frames, dumping the logic CRC of frame 100, which every build computes: frame 0's only non-debug builds do; symbolic, hard and dangling links at the dump's names; isolation off and bwrap): against a default-options build of 07e0d8ee4, all four cases wrote through (with bwrap only the hard link's target) |
| 1, the wording | "the installs and Steam's tree cannot be written whatever the engine or a bug in the path guards does" (engine_main.cpp, isolationPrefix) is now what is enforced: nothing outside --root through a path outside it; a hard link inside --root to a file outside is writable through bwrap's writable mount (inside the box link() across the mounts fails with EXDEV, so only links planted before the run matter); the run directory is new and the install overlay clones or copies | none (a comment) |
| 1, the same class (found here) | -saveStats, -saveAllStats and -SaveDebugCRCPerFrame name a directory the engine writes with plain fopen (shared code): the driver now refuses one holding a symbolic link or a file with more than one name (bae2055a4) | `native_headless_driver_args`: a symbolic link under a -saveStats directory, a hard link under a -SaveDebugCRCPerFrame one; before, both runs went ahead |
| 2 (Fable #2) a dump that could not be opened failed silently; files were keyed by frame only, so a later CRC of the same frame overwrote the earlier; RTS_CRC_DUMP_FRAME took -1 (strtoul: all frames), 5x, '' | the k-th dump of a frame (k >= 2) is `<prefix>.f<frame>.<k>`; RTS_CRC_DUMP_FRAME is digits only, at most 4294967295, in the engine (one stderr line per refused value) and in the driver (refused before anything runs, as is one of the two variables without the other); a file that cannot be created is one stderr line; a missing dump directory is a driver error (the driver does not create it). CRCWordDump.h says which CRC a dump holds (its .ctx's last line, "end crc") and that the replay log's `crc check: frame N` is the check's frame as the mismatch message gives it (110 for 366648.rep), not the CRC's (100) | `native_crc_word_dump`: before, no `.f0.2`, the first dump overwritten, every bad value accepted or silent, a missing directory silent. `native_headless_driver_args`: before, the bad values and the missing directory ran the engine |
| 2, measured | which CRC: a retail Tournament Desert skirmish (30 frames, dump frame 0), GCC ASan debug: `sk.f0` 67492 words, 147 objects, end crc 68BCB52F (what the driver reports as frame 0), `sk.f0.2` 753 words, no objects, BAF41A0C: debug builds' DeepCRCSanityCheck::reset (GameEngine.cpp, CRCAfter<N>Maps.dat) computes it after the game's objects are gone, which is what overwrote the first. The -O2 build computes only the first (same CRC, the skirmish to 1500 frames and its replay too) | as above |
| 3 (Fable #3) crc_oracle.c leaked the stream in single, seed and object (LeakSanitizer exits 1 under Clang ASan, so native_retail_zh_crc_words would fail in any non-debug sanitizer tree); the self-test wrote to a hard-coded /tmp path; no sanitizer tree ran the dump hooks or the retail word test | the stream freed in every mode (and on a short read; objectSearch opens its ctx before allocating; a seed marker past the stream refused); `crc_oracle selftest DIR` writes its synthetic stream into DIR (72d59b076). The sanitizer trees now run the hooks in `native_crc_word_dump` and `native_headless_crc_dump_links`, and `native_retail_zh_crc_words_2v2` runs the retail word test on the 2v2 Derky replay in every build (an official map: no data assertions in debug builds; 366648.rep's custom map asserts there, so it stays a non-debug test); retail_crc_words.sh fails on a sanitizer report from the engine run or the oracle (2e9c7f5d7) | `native_crc_oracle` now runs the self-test and each mode on the stream it leaves, LeakSanitizer on (`ASAN_OPTIONS=detect_leaks=1`; the matrix runs ctest without the presets' `detect_leaks=0`): the previous oracle leaked in all three modes under Clang ASan, in seed under GCC ASan (GCC's run kept the pointer reachable in single and object). `native_retail_zh_crc_words_2v2` with the previous oracle (Clang ASan): FAIL on the leak. GCC ASan debug: Derky's frame-100 dump reproduces D9C721A5 (the pinned CRC), recorded D8A198C0 |
| 4 (Fable #4) miles_lengths.sh mounted `--tmpfs /tmp` after `--bind SCRATCH`, hiding a SCRATCH under /tmp; HOME, XDG_* and WINEPREFIX were set only by bwrap --setenv and bwrap was not probed, so a pass-through bwrap ran wineboot against the account's HOME | the private tmpfs before the bind; HOME, XDG_*, WINEPREFIX and TMPDIR exported into SCRATCH by the script itself; the box verified before anything runs (a directory of the script's own next to SCRATCH not writable inside, SCRATCH writable with a file made outside visible, HOME SCRATCH's, status 73 only from the check; exit 3 otherwise) (0e3162d58) | `native_miles_lengths_isolation` (stand-ins for wine, wineboot, wineserver and MinGW, fake installs, HOME a stand-in home): the two fake bwraps of isolation_test.sh are refused and the home stays empty; a real bwrap run with the tmpfs over SCRATCH's parent (`MILES_LENGTHS_TMPFS`, the same order problem without a scratch under /tmp) completes. Before: the pass-through bwrap ran the stand-in wineboot in the stand-in home; with the old mount order restored, the box check fails |
| 5 (Fable #5) the Miles check was `milesDifferent == 0 && milesSame > 1000`: a table that lost rows passed | every audio file must be in the table, and `--miles-files` pins the count (retail_audio.sh: Zero Hour 6423, Generals 4810), all equal; retail_audio.sh takes an optional table (bcb5f4ad5) | `native_retail_zh_audio_lost_rows`: the Zero Hour audio test with a copy of the table missing every 50th row must fail on the table alone; before, it passed (6294 the same, 0 different, 129 not in the table) |
| 6 (Fable #6) handoff's commit count stale; the Windows check's generated headers not documented; driver_args_test.sh's ".." case refused only because --root was missing | the handoff says how to compute the count; the generated headers and how to make them are in the handoff and in `Tests/Native/tools/windows_epp_hash.py` (11d6721aa), the hashing used here; driver_args_test.sh adds cases that exist on disk: root/../elsewhere, root/sub/../../elsewhere, root/words/../../elsewhere, a directory in root linked out of it, a sibling root2 sharing root's name as a prefix, for the dump prefix and for -SaveDebugCRCPerFrame | these refusals passed on the previous driver as well (guardedCanonical resolves ".." and links, pathWithin compares whole components): they are coverage the old test lacked, not a fix |

### Windows text

MinGW i686 `-E -P` of every unit of a debug tree (build/b23-mingw) and a
release tree (build/b14-mingw-rel), 2035 each, at 07e0d8ee4 and at the last
code commit, the trees' compile_commands.json unchanged by the reconfigure
(CRCWordDump.cpp is added only when not WIN32): all 2035 preprocess in both
trees (the debug tree's 23 that need generated files were generated first:
`cmake --build build/b23-mingw --target check_git core_browserdispatchwin
core_browserenginewin`), and all are identical apart from the two WinMain
units of each tree, whose only difference is `__TIME__` (two runs a second
apart differ the same way; nothing under */Code/Main changed). The new
driver and tests are native only.

### Configurations run

`ctest -R '^native_'` through `Tests/Native/ctest_matrix.sh`, HOME and XDG_*
in build/b27-runs/home, the installs named by `RTS_RETAIL_*_DIR` (only
read), bwrap isolation on, at 7fe3c4b90 (the TSan run at bae2055a4: since
then only crc_dump_links_test.sh changed, which is not in the `thread`
label; the default-options tree's run began before that script's last
change, and `native_headless_crc_dump_links` was rerun there alone after it:
passed). The four matrix trees with `-DRTS_BUILD_GENERALS=ON
-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON` (build/b14-*), and the
default-options tree (build/b26-default):

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC 16 debug ASan+UBSan (`linux-amd64-asan`) | 93 of 93 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 93 of 93 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`), both Windows replay tests (pins and baselines held) and both retail word tests | 96 of 96 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (GCC, no sanitizer, devices and Generals off), the ZH Windows replay test included | 83 of 83 | 0 | 0 |

93 = 88 + native_crc_word_dump, native_headless_crc_dump_links,
native_miles_lengths_isolation, native_retail_zh_crc_words_2v2 and
native_retail_zh_audio_lost_rows; 96 = 91 + the same five; 83 = 79 + the
first four (the lost-rows test needs the OpenAL device). The first run of
the debug trees failed native_headless_crc_dump_links: the synthetic map
computes its frame-0 logic CRC in the logic update only in non-debug
builds, so nothing was dumped there (7fe3c4b90 dumps frame 100 instead).
Not run: the Wine reference fixtures and the x87 comparison (no simulation
change: the pinned CRCs held), Clang's strict_init_order run, the real
miles_lengths.sh measurement (its isolation test uses stand-ins for Wine).

### Disagreements and what is left

- Item 2's description (Fable): the object-less 753-word stream came from
  debug builds' DeepCRCSanityCheck::reset, computed after the game's own
  frame-0 CRC; the game's CRC was the first, not the second. Numbering
  keeps both; the -O2 build computes only the game's.
- The driver does not create a missing dump directory (one of the two
  options the brief gave): creating it would be a second path-based write
  next to the run directory; the tests create it.
- Hard links are refused or replaced only where the driver or the dump
  knows the names (the dump, the debug options' directories). A hard link
  planted anywhere else in --root is still writable under bwrap, and the
  engine's other output (user data, replays) goes to the new run directory,
  where nothing can be planted before the run.
- The driver_args ".." and link cases Fable asked for already passed on
  the previous driver (they were refused, for the right reason); they are
  added as coverage.

## Batch 28: the renderer backend interface, phase 3a (2026-11-18)

The renderer's way to the GPU inventoried, the backend seam chosen, the
interface and an offscreen software reference backend implemented and tested
behind the default-off `RTS_BUILD_RENDER_BACKEND`. Design, measurements,
emulation list, backend recommendation and the first wiring step:
[renderer-backend-design.md](renderer-backend-design.md). HOME and XDG_* in
build/b28-runs/home for every run; the installs were only read.

| Item | What | Evidence |
| --- | --- | --- |
| Inventory | `Tests/Native/tools/d3d8_usage.py ROOT D3D8_H` (comments stripped, both WW3D2 directories, the W3D device): 2,471 `DX8Wrapper::` sites, 193 methods; 220 device accesses in 24 files; 54 of 94 `IDirect3DDevice8` methods and 11 of 13 `IDirect3D8` methods called; 53 render states, 27 stage states, 17 of 26 combiner operations; `LOCALVIEWER`, `VERTEXBLEND`, `WRAP1-7` and the clip plane only in commented-out code | the script's output, section 1 of the design |
| Seam | the D3D8 device calls, not the `DX8Wrapper` API (D3D types in its signatures and in the resources, 220 bypassing sites, half its methods not GPU work) nor upstream's `Renderer` facade (21 lifecycle methods) | section 2 |
| Interface | `Core/Libraries/Source/RenderBackend`: `rb::Device` (one method per D3D8 call used, D3D8 numeric values, WW3DFormat formats, handles), `rb::Recorder` (deterministic command stream, resource and state digests, draw records), `rb::createSoftwareDevice` (D3D8 fixed-function on the CPU, deterministic, unemulated work counted) (e519f49b7) | the tests below |
| Tests | `native_render_backend` (56 checks and a pinned composite), `native_render_backend_d3d8_values` (MinGW static_asserts against `<d3d8.h>` and `WW3DFormat`, with a negative self-test), `native_retail_{zh,generals}_render` (PMFireHydrt(2).W3D and its DXT5 texture from the archives through the engine's file system, pinned) (cd7162e30) | a `CULL_CCW` mutation of the retail test fails 4 checks (4599 pixels differ from the unculled image); the composite's digests are the same from a standalone `-O1` ASan build and every matrix tree |
| Backend | OpenGL 3.3 core first (D3D8-like dynamic state, run-time GLSL for generated fixed-function programs, llvmpipe for GPU-less CI, Linux and macOS 4.1), SDL3 GPU second | section 5 |

Decisions worth keeping: the unbound stage's `TEXTURE` argument answers
opaque white (D3D8 leaves it unspecified; W3D's untextured shaders select
`DIFFUSE` or disable stage 0, `shader.cpp`); `ZBIAS` is 256/2^24 per unit;
the software backend never loses resources on `reset`; vertex and pixel
shaders are stored, never run, and caps report version 0 so
`W3DShaderManager::getChipset` picks the fixed-function paths.

### Windows text

Only new files and `Tests/Native/CMakeLists.txt` (one `include`, native test
tree only) changed. MinGW i686 `-E -P` of all 2035 units of a debug tree
(build/b28-mingw, `mingw-w64-i686-debug`) and a release tree
(build/b28-mingw-rel, `mingw-w64-i686`), both with Generals, generated files
made once (`check_git core_browserdispatchwin core_browserenginewin`), at
47d33b783 and at cd7162e30 in the same directory: all preprocess, all
identical apart from the two WinMain units of each tree (same sizes,
`__TIME__`); compile_commands.json unchanged.

### Configurations run

`Tests/Native/ctest_matrix.sh` at cd7162e30 (code; the docs commit after it
changes no unit), HOME and XDG_* in build/b28-runs/home, installs named by
`RTS_RETAIL_*_DIR`, bwrap on. Matrix trees build/b28-{asan,clang,rel,tsan}
with `-DRTS_BUILD_RENDER_BACKEND=ON -DRTS_BUILD_GENERALS=ON
-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON`; build/b28-default with every option
off. Before the change (47d33b783) the same trees gave 93, 93, 96, 6 and 83
of the same, 0 skipped.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC 16 debug ASan+UBSan (`linux-amd64-asan`) | 97 of 97 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 97 of 97 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 100 of 100 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 83 of 83 | 0 | 0 |

97 = 93 + native_render_backend, native_render_backend_d3d8_values,
native_retail_zh_render and native_retail_generals_render; 100 = 96 + the
same four. The image and stream pins are the same in all three trees with
the option on (GCC debug and -O2, Clang). None of the new tests is in the
`thread` label (the backend is single-threaded).

### Not done, and what is next

- Nothing is wired to the renderer. The first step (a native D3D8
  compatibility header over the `rb` types, driving `z_ww3d2`'s 109
  `<d3d8.h>` failures to 0) and the second (the adapter over `rb::Device`,
  rendering the same fire hydrant through WW3D's real mesh path against this
  batch's pin) are in the design's section 8, with their risks.
- No GPU backend, no comparison with real Direct3D 8 output; the
  unspecified D3D8 behaviors chosen above are unverified.
- Not reviewed. (Reviewed after: batch 29 fixes the findings and corrects
  this section's inventory: 52 device methods, not 54; 212 device accesses
  in 23 files; "109 failures to 0" was not measured.)

## Batch 29: the review fixes for batch 28, the renderer backend (2026-11-18)

Fable 5.2 reviewed batch 28 (e519f49b7..467a4f9eb) and reproduced most of
its findings (the memory errors under ASan/UBSan). All twelve are fixed or
answered here, each with a check that fails on the batch 28 code (the
failing output of each is kept in build/b29-runs/prefix-*.log; where a check
uses a name that did not exist before, it could not compile there, said
below). New files, Tests/Native and docs only; HOME and XDG_* in
build/b29-runs/home for every run; the installs were only read.

| # | Finding | Fix | Check failing before |
| --- | --- | --- | --- |
| 1 | Texture matrices and `TCI` generation applied to `XYZRHW` vertices (and a test asserting it) | pretransformed vertices take their set as given; the `PROJECTED` divide stays; the third-row test moved to `XYZ` vertices (fd284d518) | three `XYZRHW` checks: matrix not applied, `TCI_CAMERASPACEPOSITION` ignored, `COUNT3 \| PROJECTED` divides |
| 2 | Lighting without a normal passed vertex colors through | lights with N = 0 (emissive + ambient) (fd284d518) | lit, no normal, no lights, ambient 0, red vertex: black (was ffff0000); a light's ambient term remains |
| 3 | Vertex fog on signed eye z (no fog for W3D's right-handed camera); table fog always on 1/rhw | \|z\|; table fog on w for a perspective projection, on z for an affine one (D3D8's w-/z-based fog; Wine fogs pretransformed vertices on z always, the documentation by the projection: the documentation's rule is implemented) (fd284d518) | right-handed camera at z = -5, fog 0..10: ff808080; affine projection, table fog on z = 0.5: ff808080 (was white) |
| 4 | FVF codes and shader handles share `SetVertexShader`'s DWORD; handle ids equal FVF codes | `vertexShaderCode` = `(id << 1) \| 1`, `isVertexShaderCode`, `vertexShaderFromCode`, `setVertexShaderCode`; the design corrected (1bb37637a) | new names (did not compile before); handles 2 and 4 encode to odd codes no FVF equals; static_asserts against `<d3d8.h>` |
| 5 | `D3DFORMAT` cannot carry the `rb` values (FourCCs cast from files; formats without an `rb::Format`) | the design says "type change" for states only; the shim keeps `D3DFMT_*` and translates with formconv.cpp's tables; unsupported formats: `CheckDeviceFormat` false, `CreateTexture` `D3DERR_INVALIDCALL`; no `rb::Format` added (docs) | none (a documentation correction) |
| 6 | "109 failing units to 0" unsupported; what lies behind `<d3d8.h>` | `d3d8_stub_probe.py` measures it in stages; the design's section 8 rewritten from its numbers; the D3DX count (9, cube and volume textures live), the window code above the seam, the texture loader's cross-thread locks (verified in the source) (ca2d33551, docs) | the measurement replaces the claim: 0 of 110 with the PCH today (43 without it, none of which uses D3D8); 86 of 110 with real D3D8/D3DX declarations plus the two `_WIN32`-only `To_D3DMATRIX` guards and `osdep.h` answered; the 24 left listed by first error |
| 7 | Unvalidated arguments: stride < FVF, `primitiveVertexCount` wrap, viewport x >= 2^31, RHW near 3e9, volume front/back, `createSoftwareDevice(0,0)`, 8192x8192 back buffer; the retail test's over-claiming `.dds` | refused or clamped as the D3D8 runtime would (`stats().invalidDraws`), 64-bit counts and viewport math, a 2^24-pixel setup range, lock and creation checks, failed reset keeps the buffers; the `.dds` level count capped and every lock checked (602aacf3c) | `--hostile` cases stride, primitive-count, viewport, rhw-range, volume-lock, device-size, indexed, copy, recorder-draws: ASan heap-buffer-overflow / SEGV / allocation-size, UBSan signed overflow, libstdc++ `__n < size()` assertions, failed checks; `native_retail_render_dds_levels`: UBSan null `memcpy`, SEGV |
| 8 | d3d8_usage.py and the design disagreed (54 vs 52 device methods, "10 of 12" vs "11 of 13", per-method counts) | calls counted by receiver, live code only (`#if 0`, `#ifdef PRE_TRANSFORM_VERTEX` dropped), MinGW's padded names matched, D3DX listed, vanilla Generals measured (same method sets); the design's section 1 regenerated from it (bcf033342) | the old script printed 54 device methods (`Reset` 22, `Clear` 11 from other classes' methods) and 10 of 12 |
| 9 | DXT interpolation truncated | the SDK's rounding (90cbba33f) | a DXT1 block and DXT5 eight- and six-alpha blocks whose palettes differ between rounding and truncation |
| 10 | Recorder: shadow state kept through `reset` and `destroyShader`; 512 state queries and read locks per draw; `DISCARD` digests | its own buffer copies (locks hand them out, unlocks copy to the target) and state (from the target once, at construction and after `reset`); `DISCARD` zero-fills; clip planes in the state digest (057ce0530) | over a GPU-like target: a read lock taken; two targets' stale bytes giving different streams; the draw after `reset` recorded with the old FVF, texture and geometry; a destroyed shader recorded as bound |
| 11 | retail_render.sh: unquoted bind list (spaces), outputs written straight into OUT (write-through with isolation off; a hard link even under bwrap) | quoted binds; outputs in a new `retail_output_dir` below OUT; `--update` refuses a linked golden file; `writePpm`/`Recorder::write` create new files (393758906) | `native_retail_*_render_links`: all four cases fail (victims written with isolation off; "the isolation did not verify" on the space); native_render_backend's planted links at its own outputs |
| 12 | `BOTHSRCALPHA` did not override `DESTBLEND`; `Caps` lacked fields the engine reads; pins depended on libm; layout checks were sizes only | override (fd284d518); `textureFilterCaps`, `maxTextureAspectRatio`, `colorWriteEnable`, `fullscreenGamma`, `nPatches`, `wFog` (1bb37637a); `DetMath.h` (log2, exp, pow, cos without libm), the tests' tan/sin as constants (efefb615d); every field offset (1bb37637a) | the two `BOTH*` blend checks; `native_render_backend_no_libm` (the library referenced cosf expf log2f powf); the caps checks and offsets are new names / new asserts (a wrong offset must fail: the second self-test) |

### Pins

| Pin | Before | After | Why |
| --- | --- | --- | --- |
| composite | 69054d2d8f30298b 22e0c063eb956135 | unchanged | R5G6B5, no DXT; the libm-free log2 moved no quantized pixel; the recorder rewrite left the stream byte-identical |
| retail_zh_PMFireHydrt | cd1e6cda3e28a4fc 0d8bc54eda6b9d18 | e3380c8614ff579f d832cf2cfb1bce49 | DXT rounding (item 9): 1235 of 16384 pixels differ, each channel by one step at most (corrected in batch 30: 166 of them in two or three channels, not "in one channel at most"); the stream differs only in its readPixels line, which carries the image hash |
| retail_generals_PMFireHydrt2 | 98ef7a5beeb71538 d822a1f0b2eb5208 | 9f5d99f8a7f91daa 408c8b50aa4b5aab | the same: 689 pixels, each channel by one step at most (57 in two or three channels) |

No other change moved a pin; the bit patterns of the deterministic math
at six arguments are pinned in native_render_backend (new).

### Not changed, or changed differently from the review's words

- Table fog (3): implemented D3D8's documented rule (w-based for a
  perspective projection, z-based otherwise, decided by the projection
  matrix also for pretransformed vertices); Wine differs for pretransformed
  vertices (z always). Which one real drivers follow is not verified.
- `TCI` bits on `XYZRHW` vertices (1): the coordinates of the set the low
  word names are used; Wine treats such an index as no coordinates at all.
  The engine sets no `TCI` mode with pretransformed vertices that this was
  seen to matter for.
- libm (12): the device was made libm-free instead of adding a test that
  detects a different libm; `native_render_backend_no_libm` and the pinned
  bit patterns of `DetMath` are the detection. The fan in
  native_render_backend's fill-rule case still uses `std::cos`/`std::sin`
  for its vertices (no pin depends on it).
- GDI in render2dsentence.cpp (6): 17 call sites of 14 GDI functions by
  this count (the review said 13 call lines); the difference is which
  functions count as GDI.
- Texture locks in the recorder (10): a texture lock is still the target's
  memory and its unlock digest reads what the caller left there (not a
  read lock of the target; a `DISCARD` texture lock is zero-filled first).
  Only buffers have recorder-side copies.
- Formats (5): no `rb::Format` was added; the shim translates.

### Windows text

Only new files, Tests/Native and docs changed. MinGW i686 `-E -P` of all
2035 units of the debug and release trees (build/b28-mingw,
build/b28-mingw-rel, generated files from batch 28, compile_commands.json
unchanged after reconfiguring at 949cd0cc4) at 949cd0cc4 against the
47d33b783 hashes of batch 28: all preprocess, all identical apart from the
two WinMain units of each tree (same sizes, `__TIME__`).

### Configurations run

`Tests/Native/ctest_matrix.sh` at ca2d33551 (the last code commit but
949cd0cc4, which changes header comments only; the render tests were re-run
at 949cd0cc4 in the ASan tree, 8 of 8), the batch 28 trees rebuilt
(build/b28-{asan,clang,rel,tsan} with the render backend, Generals, SDL3
and OpenAL on; build/b28-default with every option off), HOME and XDG_* in
build/b29-runs/home, installs named by `RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 101 of 101 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 101 of 101 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 104 of 104 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 83 of 83 | 0 | 0 |

101 = batch 28's 97 + `native_render_backend_no_libm`,
`native_retail_{zh,generals}_render_links`, `native_retail_render_dds_levels`;
104 = 100 + the same four. The pins and the `DetMath` bit patterns are the
same in the three trees with the option on (GCC debug and -O2, Clang).

### Not done, and what is next

- Not reviewed.
- Nothing is wired to the renderer yet; the next step is in the design's
  section 8 (real D3D8 headers, the two `_WIN32` guards, `osdep.h`; then the
  24 units the probe lists; then the adapter).
- No GPU, no Direct3D 8 reference images; arm64 not run.

## Batch 30: the review fixes for batch 29, the renderer backend (2026-11-18)

Fable 5.2 reviewed batch 29 (467a4f9eb..c41b7f48b, merged as 15155a7a1),
and Astra's partial review (cut off) independently found three of the same
memory-safety problems (compressed render targets, the projected texcoord
count, the overlapping same-texture copy). All fourteen findings are fixed
or answered here, each with a check that fails on the code before it (the
failing output of each new hostile case on the batch 29 library, under GCC
and Clang ASan+UBSan and GCC -O2, is kept in build/b30-runs/prefix/). New
files, Tests/Native and docs only; HOME and XDG_* in build/b30-runs/home for
every run; the installs were only read. Commits ac515881c..6d3e46df5.

| # | Finding | Fix | Check failing before |
| --- | --- | --- | --- |
| 1 | `TTFF` count byte unchecked into the `PROJECTED` divide (`coord[count - 1]` of a `float[4]`) | counts 5-255 are `DISABLE`, the `PROJECTED` bit kept (D3D8 defines `COUNT1`-`COUNT4`) (21dfdfc8b) | `--hostile ttff-count`: UBSan "index 254 out of bounds for type 'float [4]'" (GCC, Clang); SEGV at -O2 (not "stack smashing" here, the same overflow) |
| 2 | `vertexRangeFits` multiplied an unchecked 32-bit stride into a wrapping product | `Source/Validation.h`, shared by device and recorder: strides above the new `caps().maxStreamStride` (256; the largest FVF vertex is 184 bytes) refused, ranges compared by division, indexed scratch sized by the index count, never `vertexCount`; an index buffer as the stream, a vertex buffer as indices, an index whose vertex leaves the buffer refused (8a3149858) | `--hostile stride-wrap`: ASan heap-buffer-overflow (GCC), UBSan pointer overflow (Clang), SEGV at -O2 (the review's three probes in sequence); each alone (prefix/stride3-prefix-*.log): heap-buffer-overflow, heap-buffer-overflow, ASan out of memory allocating 0xcbffffff34 bytes; refused now |
| 3 | render targets of any format, type and with `USAGE_DEPTHSTENCIL` created and bound | `createTexture`: a render target is 2D, of a format `canEncode` writes, never also a depth surface; a depth surface is 2D of a supported depth format; `setRenderTarget` refuses a non-target, a colour texture as depth, a depth surface smaller than the target; `clear` and draws check the target (`renderable()`) (21dfdfc8b) | `--hostile render-target-format`: ASan stack-buffer-overflow (GCC, Clang), SEGV at -O2 |
| 4 | `copyTexture` onto its own level: memcpy with overlap | refused (CopyRects copies between two surfaces; another level of the texture still works) (21dfdfc8b) | `--hostile copy-overlap`: ASan memcpy-param-overlap; the check fails at -O2 |
| 5 | the device returned from `drawPrimitiveUP` before unbinding stream 0; the recorder always unbound | the device unbinds first, whatever becomes of the draw (8a3149858) | `--hostile up-unbinds`: the device drew from the old buffer after a line, an invalid and an empty UP draw (all three builds) |
| 6 | the recorder's second buffer lock erased (refused) or overwrote (nested) the first lock's state | buffer locks nest in device and recorder (a stack per buffer, each unlock ends the innermost); a refused lock changes nothing (8a3149858) | `--hostile recorder-nested-locks`: the unlock digested nothing, the device never got the bytes |
| 7 | destroy: the recorder unbound any id, the device returned early for ids beyond its table | a destroy unbinds its handle wherever bound, whether or not it names a resource, in both (8a3149858) | `--hostile recorder-destroy-unbound`: the device sampled the texture later created under that number (red, not the unbound white) |
| 8 | the recorder digested n * stride, the device read (n - 1) * stride + the FVF's size | both use (n - 1) * stride + the FVF's size (Device.h states it: D3D8 documents no size; Wine's d3d8 copies n * stride from a UP pointer, so portable callers provide that) (8a3149858) | `--hostile padded-stride`: ASan heap-buffer-overflow in fnv1a64 (GCC, Clang); geometry 0 for a draw the device took (-O2) |
| 9 | the recorder's texture lock key collided for level >= 256; `DISCARD \| READONLY` zero-filled the copy without copying back; the state digest left out the depth-stencil target and shaders | full (texture, face, level) keys, only granted locks stored; a texture level locked once at a time in the device (Wine: "already mapped"); `DISCARD \| READONLY` refused by the device; a `DISCARD` buffer lock zero-fills only its range; the digest covers depth-stencil target and shader bindings, `DrawRecord` carries them and stream, stride, indices, base vertex (8a3149858) | `--hostile recorder-lock-keys`: face 1's unlock digested nothing |
| 10 | d3d8_stub_probe.py counted CMake's PCH unit; the design's "109 plus the one it excludes for Miles" and attribution of the last 24 | the PCH unit left out; section 8 rewritten: 42/42/44/44 and 85 of 109 (release and default trees; 83 with `RTS_BUILD_OPTION_DEBUG`, GCC or Clang); five of the 24 are the stubs' gaps (9f69dd4f7, docs) | the old script printed 86 of 110 at stage 4 |
| 11 | DetMath.h claimed the same bits on every IEEE-754 platform; cos 72.8 ulp off at -39086.125 | `#error` unless `FLT_EVAL_METHOD` is 0; cos reduced by quadrant (Cody-Waite) beyond [-pi, pi], within half an ulp of `cosl` for every float with \|x\| <= 1.6e6 (exhaustively), bounded beyond (`fmod`) (ac515881c, 871387351) | native_render_backend's new check (cos(-39086.125) is `cosl` rounded, huge arguments in [-1, 1]) fails on batch 29's DetMath and on ac515881c's (UBSan float-cast-overflow, found by the fuzz test) |
| 12 | render_backend_no_libm.sh's pattern missed asinh, acosh, atanh, erf, gamma | an allowlist of the IEEE-exact functions over the names libm exports; `native_render_backend_no_libm_self_test` (d85ea4280) | the old script passed a library calling asinh, acosh, atanh, erf, lgamma, tgamma (exit 0) |
| 13 | `setClipPlane(i, nullptr)`, `readPixels(t, nullptr, ...)` SEGV | refused; the recorder logs a null plane and does not read null or out-of-register-file shader constants (21dfdfc8b) | `--hostile null-pointers`: UBSan null load (GCC), null to memcpy (Clang), SEGV at -O2 |
| 14 | wording and test hygiene | batch 29's pins table corrected (below); the recorder's queries listed (Recorder.cpp, design section 6) instead of "reads nothing back"; retail_render.cpp checks readPixels and both writes, render_backend.cpp's `read()` checks readPixels (6d3e46df5) | none (wording; the checks are new) |

### The fuzz test

`native_render_backend_fuzz` (`Tests/Native/render_backend_fuzz.cpp`,
295c37bee): 200 seeds of 5000 calls, each seed's sequence fixed by
splitmix64, every `rb::Device` method with random and hostile arguments
(the wrapping strides and counts above, huge offsets, levels, faces and
extents, null pointers, unknown enumerators, nested and outstanding locks,
locks of destroyed textures) mixed with drawable state, run in lockstep on
a bare software device and on a `Recorder` over a second one. Checked: no
ASan/UBSan report (the test sizes every pointer as Device.h requires;
user-pointer vertices are heap arrays of exactly the bytes a draw reads);
at every draw the `DrawRecord`'s bindings, render and stage states against
the device's (`SoftwareDevice::bindings()`, new) and geometry 0 exactly
when the device refused the draw; the two devices' answers call by call
and their stats after every call, their images at the end; a coverage
floor. Per run: 140,305 draws (35,476 with geometry, 102,161 refused),
10,437 triangles rasterized, 130,118 pixels written, 22,435 locks granted,
147,808 refused; 1 s at -O1, 3 s with ASan+UBSan at -O1, about 6 s in the
debug ASan tree. A buffer lock left outstanding across a draw is the
caller's error (the bare and recorded devices differ there by design: the
recorder's copy reaches its target at the unlock), so the test unlocks
those before each draw.

Reverting one batch 30 fix at a time (build/b30-quick/mut/, GCC
ASan+UBSan, all 200 seeds):

| Reverted | Result |
| --- | --- |
| `TTFF` count | UBSan index out of bounds |
| stride cap | ASan global-buffer-overflow |
| render target formats (`createTexture` only) | passes: `setRenderTarget`'s own check still refuses them |
| render target formats, both checks | ASan heap-buffer-overflow |
| overlapping copy | ASan memcpy-param-overlap |
| `drawPrimitiveUP` unbinding | seed 1, call 222: the record's bindings differ from the device's |
| destroy of a not-yet-created handle | seed 3, call 195: bindings differ |
| the recorder's lock stack | seed 30: a refused draw recorded with geometry |
| the recorder's n * stride digest | ASan heap-buffer-overflow |
| per-index check | ASan heap-buffer-overflow |
| `DISCARD \| READONLY` | seed 4: a refused draw recorded with geometry |
| null clip plane | UBSan null load |
| a second texture lock granted | passes: a rule, no memory effect (the hostile case checks it) |
| the recorder forgetting locks of destroyed textures | passes: not observable (its own queries answer an empty extent for a destroyed texture, so its unlock reads nothing) |

Its first run of the finished library found an overflow in batch 30's own
cos (a light's theta of 1e30: `int64_t(k)`; Clang's UBSan, GCC's does not
check float-to-integer casts by default), fixed in 871387351.

### Pins

| Pin | Before | After | Why |
| --- | --- | --- | --- |
| composite | 69054d2d8f30298b 22e0c063eb956135 | 69054d2d8f30298b bbe4fb0ed67ee0c9 | the state digest covers the depth-stencil target and shaders (item 9): the stream differs only in its four draws' `state=` lines; the image is byte-identical |
| retail_zh_PMFireHydrt | e3380c8614ff579f d832cf2cfb1bce49 | e3380c8614ff579f 52aa0279d3912821 | the same: one `state=` line |
| retail_generals_PMFireHydrt2 | 9f5d99f8a7f91daa 408c8b50aa4b5aab | 9f5d99f8a7f91daa cc2cfaad9ec1d023 | the same |

No image pin moved; the `DetMath` bit patterns at the six pinned arguments
did not move (cos keeps its [-pi, pi] path). Batch 29's table said its DXT
rounding changed pixels "by one step in one channel at most"; batch 28's and
batch 30's images compared channel by channel: Zero Hour 1235 pixels, 1069
in one channel, 162 in two, 4 in three; Generals 689, 632, 53, 4; every
channel by one step at most (corrected in that table).

### Not changed, or changed differently from the review's words

- x87 (11): the review said cos differs under `g++ -m32` (x87) even on
  [-10, 10]. Not reproduced: every 7th float in [-10, 10] (312 million)
  gave the same cos bits under GCC -m32 at -O0 and -O2 (`FLT_EVAL_METHOD`
  2), with -std=c++17 and gnu++17, Clang -m32 with and without
  `-mfpmath=387 -mno-sse`, and x86-64; samples of log2, exp2, exp, cos over
  [-200, 200] and pow on a grid agreed too, and batch 29's composite pin
  held under GCC -m32. The `#error` stays: nothing established the claim
  there, and double rounding can differ.
- drawPrimitiveUP (5): the review said D3D8's DrawPrimitiveUP unbinds stream
  0 and the index buffer. The D3D8 documentation says stream 0 for
  DrawPrimitiveUP; the index buffer is unbound by DrawIndexedPrimitiveUP,
  which the interface does not have (the engine does not call it). Device
  and recorder unbind stream 0.
- Padded strides (8): the rule chosen is (n - 1) * stride + the FVF's size
  (what the device reads), not n * stride: with it the recorder never reads
  past what the device reads, and the review's reproducing array (exactly
  the bytes the device reads) stays a valid caller.
- Destroy (7): the device unbinds any nonzero handle (rather than the
  recorder asking the device whether a handle is live).
- Locks (6, 9): buffers nest (as D3D8 and Wine count them), texture levels
  lock once (Wine refuses a mapped sub-resource); the recorder follows
  both.
- The probe (10): "compiler-dependent" is configuration-dependent: a Clang
  release tree gives 85 like GCC's; both ASan trees give 83 because
  `RTS_BUILD_OPTION_DEBUG` compiles assertion bodies. One of those,
  `sphereobj.cpp:1673` (`WWASSERT(((int)out) == ((int)(tri_poly +
  face_ct)))`), truncates pointers on 64-bit debug builds; not changed
  (Windows text).
- Null pointers (13): the interface's void methods refuse silently (no
  state change); there is no `HRESULT` to return.

### Windows text

Only new files (`Source/Validation.h`, the fuzz and libm-probe tests),
files of the default-off render backend, Tests/Native and docs changed.
MinGW i686 `-E -P` of all 2035 units of the debug tree (build/b23-mingw)
and the release tree (build/b14-mingw-rel), both reconfigured at 15155a7a1
with the generated files made once (`check_git core_browserdispatchwin
core_browserenginewin`), hashed at 15155a7a1 and at 6d3e46df5 in the same
trees: all preprocess, all identical apart from the two WinMain units of
each tree (same sizes, `__TIME__`); compile_commands.json unchanged after
reconfiguring at 6d3e46df5.

### Configurations run

`Tests/Native/ctest_matrix.sh` at 6d3e46df5 (the last code commit; the docs
commit after it changes no unit) in new trees build/b30-{asan,clang,rel,tsan}
(`linux-amd64-asan`, `linux-amd64-clang-asan`, `linux-amd64-release`,
`linux-amd64-tsan` with `-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON`) and build/b30-default
(`linux-amd64-experimental`, every option off but the foundation tests);
HOME and XDG_* in build/b30-runs/home, installs named by
`RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 103 of 103 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 103 of 103 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 106 of 106 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 83 of 83 | 0 | 0 |

103 = batch 29's 101 + `native_render_backend_fuzz` +
`native_render_backend_no_libm_self_test`; 106 = 104 + the same two. The
pins are the same in the three trees with the option on.

Outside ctest: every new hostile case on the batch 29 library and on each
intermediate commit (quick GCC/Clang ASan+UBSan and GCC -O2 builds of the
library and the test, build/b30-quick and build/b30-runs/commit/); cos
exhaustively against `cosl` (build/b30-quick/detmath/); the stub probe in
the GCC ASan, Clang ASan, GCC release, default and a configure-only Clang
release tree (build/b30-runs/probe/).

### Not done, and what is next

- Not reviewed.
- Nothing is wired to the renderer yet; the next step is unchanged (the
  design's section 8: real D3D8 headers, the two `_WIN32` guards,
  `osdep.h`; then the nineteen units; then the adapter).
- No GPU, no Direct3D 8 reference images; arm64 not run.

## Batch 31: the review fixes for batch 30, the renderer backend (2026-11-18)

Astra reviewed batch 30 (6d3e46df5, docs 4431ca342) and found three issues
in `Core/Libraries/Source/RenderBackend/Source`, with reproducers. All three
are fixed, each with permanent hostile-argument cases that fail before and
pass after under GCC and Clang ASan+UBSan and GCC -O2, and the fuzz test's
generator now covers all three. New files, Tests/Native and docs only;
HOME and XDG_* in build/b31-runs/home for every run; the installs were only
read. Commits cd1cabe6e..717c9be37 and this docs commit.

| # | Finding | Fix | Check failing before |
| --- | --- | --- | --- |
| P1 | Shader tokens read out of bounds: the device read word 65,537 of a 65,536-word array without an END before checking its limit (SoftwareDevice.cpp:563), the recorder dereferenced before checking and hashed n + 1 words (Recorder.cpp:449), and it scanned a declaration the target refused | the arrays' lengths are in the interface: `createVertexShader(decl, declTokens, fn, fnTokens)`, `createPixelShader(fn, fnTokens)` (Device.h, Recorder.h, the device, tests, design section 3); `Validation.h` parses within the length, checking each index before the read (declarations skip `D3DVSD_CONST` and extension data, functions check the version token and skip comments, so an END inside data is not taken for the END); refused without an END, above `MAX_SHADER_TOKENS` (65,536), null, or of the wrong kind; the recorder digests tokens only for a shader the target created (cd1cabe6e) | `--hostile shader-tokens` uses the new signatures, so it cannot compile on batch 30; build/b31-quick/p1-prefix.cpp (the old API, unterminated arrays in exact-size heap blocks) on batch 30: ASan heap-buffer-overflow at SoftwareDevice.cpp:563 (device) and Recorder.cpp:449 (recorder, the refused declaration) for 17 and 65,536 tokens, GCC and Clang; SEGV at -O2 for 17 (build/b31-runs/prefix/p1-*.log) |
| P2 | Indexed geometry digests omitted the vertices the device renders (Recorder.cpp:694): 4 vertices, indices {1,2,3}, minIndex 0, vertexCount 1: validation accepts it, the recorder digested vertex 0, the device rendered 1-3 | the digest covers exactly what the device reads: the indices, then each vertex they name in index order, the FVF's size of each; non-indexed and UP draws each vertex's FVF-sized bytes (not the padding to the stride; equal to the old digest when the stride is the FVF's size). Such draws stay valid (below) (d9fa2c0c7) | `--hostile indexed-digest` on cd1cabe6e: 4 failures (GCC, Clang, -O2): the indexed digest did not change with the rendered vertices and changed with vertex 0 and with padding; the non-indexed digests changed with padding |
| P3 | `createBuffer({size = UINT32_MAX})` tried 4 GiB and `std::bad_alloc` escaped under a 256 MiB address-space limit; the recorder allocated a second copy | a memory budget per device (`createSoftwareDevice(w, h, caps, budget)`, `DEFAULT_MEMORY_BUDGET` 256 MiB), every creation charged in checked 64-bit arithmetic before any allocation (texture storage and every level's texel cache up front, depth surfaces, buffers, shader tokens, bookkeeping, 8 bytes per handle number); creation transactional (no handle number consumed by a failure, a failed reset's colour buffer given back); `std::bad_alloc` caught at every method boundary (`stats().budgetRefusals`, `allocationFailures`); draws transformed 4096 triangles at a time in scratch reserved with the device; buffer locks at most 16 deep; the recorder's `RecorderLimits` (copy budget, staged before forwarding; record budget, then `truncated()` with `hash()` still whole) (91aae0927) | build/b31-quick/p3-probe.cpp (names the P2 library has) on d9fa2c0c7: the 4 GiB buffer and a 4096^2 A8R8G8B8 texture accepted (GCC, Clang, -O2); `std::bad_alloc` escaped the injection sweep (all three); under `RLIMIT_AS` + 256 MiB the 4 GiB buffer and the caps' largest valid draw (640 MiB of scratch) aborted with an uncaught `std::bad_alloc` (-O2); the same probe passes on the fix (build/b31-runs/prefix/p3-*.log) |
| tidy | DetMath.h's `FLT_EVAL_METHOD` guard does not enforce the rounding mode or prohibit `-ffast-math` | documented precisely in DetMath.h and the design (round-to-nearest assumed, not checked; FTZ/DAZ runtime state, set by `crtfastmath.o` when any object was built with `-ffast-math`; `-ffast-math` leaves `FLT_EVAL_METHOD` 0); a second `#error` refuses `__FAST_MATH__` / `__FINITE_MATH_ONLY__` in units including the header (GCC and Clang checked) (85125ee34) | none (documentation; the new `#error` fires with `-ffast-math` and `-ffinite-math-only`, not without) |

New hostile cases (25 now): `shader-tokens`, `indexed-digest`,
`memory-budget` (4 GiB buffers through device and recorder, the caps'
largest textures, extents of 2^32 - 1 under caps without limits, a 64 KiB
budget filled and freed, shaders and a reset beyond the budget, lock depth,
a recorder copy budget below its target's, a 4 KiB record budget),
`large-draws` (strips, fans and lists of 9000 triangles equal the same
triangles in 1000-triangle draws, the images checked unsaturated; the caps'
0xfffff-triangle draw from a 48 MiB buffer), `alloc-failure` (the test's
`operator new` fails each of a creation/lock/draw/read/reset/destroy
sequence's 69 allocations in turn: no exception escapes, no handle number
is consumed, the device's accounting returns to its start plus 8 bytes per
number issued, the recorder holds no copies), `address-space` (the review's
256 MiB `RLIMIT_AS` in a forked child; it cannot work under ASan or TSan,
whose shadow memory needs the address space, so there it prints "skipped"
and `alloc-failure` covers the same paths).

### The contract chosen for indexed draws (P2)

The review offered two: refuse indices outside [minIndex, minIndex +
vertexCount), or digest the vertices actually referenced. D3D8 documents
the range as "the vertices used during this call" and leaves other indices
undefined; as far as remembered (not verified here: no Windows run) its
retail runtime does not check them, debug runtimes may warn, hardware
vertex processing reads the vertex an index names, and software vertex
processing transforms only the range. Refusing would make
the backend refuse draws that render on Windows hardware, which the engine
may issue unnoticed; so the draws stay valid, the device reads the named
vertex (as before), and the digest now covers exactly those vertices.
Every named vertex must still lie in the vertex buffer, as before.

### The fuzz test

`native_render_backend_fuzz` (cd4ea9843) now generates: random shader
token arrays (declaration and function tokens with their data, version
tokens of either kind, END tokens anywhere or nowhere; 1 to 65,537 tokens,
mostly short, each in a heap block of exactly its length; prefixes, null
arrays, counts beyond the maximum over a one-token array), checked against
an independent parse in the test and the recorder's line; exact geometry
digests (after 30% of the draws the device took, one byte of the vertex
memory is flipped, on both sides, and the draw repeated: the digest must
change exactly when the byte is in the FVF-sized part of a vertex the draw
reads, for indexed draws a vertex its indices name, in their range or not);
every seed under a 4 MiB budget (devices and recorder copies), buffer
sizes up to 2^32 - 1, texture extents up to 2^32 - 1 under caps without
limits on every fourth seed, locks nested around the limit, strips over
every vertex of a large buffer; after every call both devices must hold the
same memory, within budget, and the test's `operator new` flags any single
allocation above 16 MiB. Per run: 139,400 draws (46,800 with geometry),
14,500 triangles, 184,000 pixels, 4,300 shaders created and 16,000 refused,
2,800 budget refusals, 7,200 bytes read and 3,400 not read checked, 880
indexed draws naming vertices outside their range, 47 whole-buffer strips.
[Corrected in batch 32: the test printed 139,399 draws (46,086 with
geometry), 459,018 triangles rasterized and 3,503,168 pixels written; the
triangle and pixel figures above were an earlier generator's. Since batch
32 the design document quotes the default run's summary lines and the test
checks them (`--doc`).]
Run time, 200 seeds of 5000 calls: 18 s GCC ASan+UBSan -O1, 14 s Clang
ASan+UBSan -O1, 5 s GCC -O2 (build/b31-quick; batch 30's was 3 s / 1 s);
in the matrix trees see below.

Each batch 31 fix reverted alone (build/b31-quick/mut/, GCC ASan+UBSan,
200 seeds, the final test; summary-final.txt):

| Reverted | Result |
| --- | --- |
| function token parse reads one past the length | ASan heap-buffer-overflow |
| declaration token parse reads one past the length | ASan heap-buffer-overflow |
| the recorder digests a refused shader's tokens | the shader line check fails |
| indexed digest over the minIndex/vertexCount range | a byte of a named vertex changed, the digest did not |
| non-indexed digest including the padding | a byte not read changed the digest |
| the device's buffer budget | an allocation above 16 MiB flagged |
| the recorder's copy budget before forwarding | the devices' stats and memory differ (the guard's refusal) |
| the lock depth in the device | the devices grant nested locks differently |
| the texture budget | memory beyond the budget |
| the draw batches | an allocation above 16 MiB flagged |

Before the large-strip and allocation-guard additions, the recorder copy
budget and the batch revert were not caught (the first only cost time and
memory: the oversized copy was freed when the target refused); both
additions were made for that.

### Pins

| Pin | Before | After | Why |
| --- | --- | --- | --- |
| composite | 69054d2d8f30298b bbe4fb0ed67ee0c9 | 69054d2d8f30298b deac513c4d98649e | P2: only the indexed draw's `geometry=` differs (indices 0 1 2 0 2 3: six vertices in index order instead of the range's four); the image is byte-identical |
| retail_zh_PMFireHydrt | e3380c8614ff579f 52aa0279d3912821 | e3380c8614ff579f f1b69c191f66e5e8 | the same: one `geometry=` line (78 indices over 52 vertices); image byte-identical (cmp against build/b30-rel's output) |
| retail_generals_PMFireHydrt2 | 9f5d99f8a7f91daa cc2cfaad9ec1d023 | 9f5d99f8a7f91daa 6616450cc02a4e7e | the same |

The draw batching moved no pixel (transformVertex depends only on the
vertex bytes and the state), and the UP digests of the composite (stride =
the FVF's size) did not move.

### Not changed, or changed differently from the review's words

- P2: digest the referenced vertices rather than refuse (above). The
  digest also drops the padding of non-indexed and UP draws, so "covers
  exactly the bytes the device reads" holds for every draw kind.
- P1: beyond the lengths, the function's version token is checked (vertex
  vs pixel) and a vertex shader needs a valid declaration (D3D8 requires
  one); D3D8's null-function vertex shaders (fixed-function processing of a
  declared layout) are refused: the engine passes a function in every
  `CreateVertexShader` call found (W3DShaderManager.cpp:3088). The adapter
  will measure the engine's arrays by D3D8's own rule (to the END), which
  is where the trust D3D8 places in its caller remains.
- P3: the decoded texel cache (16 bytes a texel) is charged at creation
  for every level, conservatively, so that no draw can exceed the budget
  later; with the 256 MiB default a 4096 x 4096 32-bit texture with
  mipmaps does not fit (85 MiB of texels, 341 MiB of cache). A software
  device for real game content will need a larger budget, or a cheaper
  cache. Other policies added: buffers of an unknown kind are refused;
  buffer locks nest at most 16 deep (D3D8 has no limit; the engine never
  nests); handle numbers are charged 8 bytes each for good (the tables keep
  destroyed slots), so a device at the default budget can issue about 32
  million; a recorder whose copy budget is below its target's forwards a
  buffer beyond it and destroys the target's buffer again, which consumes
  that handle number in the target (documented: give the recorder at least
  the target's budget, the default). The record's growth is bounded
  (64 MiB by default, then `truncated()`), not unbounded as before.
- The rlimit test is skipped (printed, inside the passing
  `native_render_backend`) in the sanitizer trees, where `RLIMIT_AS`
  cannot work; the injection sweep runs everywhere.
- DetMath: beyond documenting, `__FAST_MATH__` and `__FINITE_MATH_ONLY__`
  are refused at compile time; the rounding mode and FTZ/DAZ are runtime
  state and are not checked.

### Windows text

Only files of the default-off render backend, Tests/Native and docs
changed. MinGW i686 `-E -P` of all 2035 units of the debug tree
(build/b23-mingw) and the release tree (build/b14-mingw-rel), reconfigured
at 717c9be37 (compile_commands.json unchanged against batch 30's copies),
hashed against batch 30's hashes of 6d3e46df5 (the starting HEAD 4431ca342
changed docs only): all preprocess, all identical apart from the two WinMain
units of each tree (same sizes, `__TIME__`).

### Configurations run

`Tests/Native/ctest_matrix.sh` at 717c9be37 (the last commit before this
docs commit) in new trees build/b31-{asan,clang,rel,tsan}
(`linux-amd64-asan`, `linux-amd64-clang-asan`, `linux-amd64-release`,
`linux-amd64-tsan` with `-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON`) and build/b31-default
(`linux-amd64-experimental`, every option off but the foundation tests);
HOME and XDG_* in build/b31-runs/home, installs named by
`RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 103 of 103 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 103 of 103 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 106 of 106 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 83 of 83 | 0 | 0 |

The same tests as batch 30 (the new cases are inside
`native_render_backend` and `native_render_backend_fuzz`). Inside the
passing `native_render_backend`, the `address-space` case ran in the -O2
tree and printed "skipped" in the two sanitizer trees (above).
`native_render_backend_fuzz` took 43 s in both debug ASan trees and 5.6 s
at -O2 (batch 30: about 6 s in the debug ASan tree). The pins are the same
in the three trees with the option on.

Outside ctest: the before/after probes (build/b31-quick/p1-prefix.cpp,
p3-probe.cpp; indexed-digest built on cd1cabe6e) in quick GCC/Clang
ASan+UBSan and GCC -O2 builds, logs in build/b31-runs/prefix/; the reverts
in build/b31-quick/mut/.

### Not done, and what is next

- Not reviewed.
- Nothing is wired to the renderer yet; the next step is unchanged (the
  design's section 8), now with the adapter's two new duties: measure
  shader token arrays to their END as D3D8 does, and give the software
  device a budget sized for the game's textures.
- No GPU, no Direct3D 8 reference images, no Windows check of the
  out-of-range index behaviour; arm64 not run.

## Batch 32: the review fixes for batch 31, the renderer backend (2026-11-18)

Fable reviewed batch 31 (cd1cabe6e..06e25d135) and found no memory-safety
defect, but seven issues, the first that the tests could not fail on the
errors they were written for. All seven are addressed, each with a check
that fails on the code before it (the probes: the review's scratch probes
fz.cpp and batchcmp.cpp were read for the cases, the permanent checks are in
`native_render_backend` and the fuzz test); changes only in
`Core/Libraries/Source/RenderBackend/{Include,Source}`, Tests/Native and
docs; HOME and XDG_* in build/b32-runs/home for every run; the installs were
only read. Commits a766b5874..22b892ded and this docs commit.

| # | Finding | Fix | Check failing before |
| --- | --- | --- | --- |
| 1 (medium) | The tests could not fail on batch-boundary or digest errors: fan vertices shifted by one in every batch after the first, a list skipping a triangle there, odd strip triangles taking the wrong flat-shading vertex, the indexed digest ignoring baseVertex all passed both tests (largeDrawImage coloured one vertex in 7, a fan's one in 97, so a triangle duplicated or dropped at 4095/4096/8999 was black; whole and piecewise draws shared the strip's provoking rule; every indexed draw used base 0) | `large-draws` rewritten: every vertex its own colour (a 24-bit bijection), `SRCALPHA`/`INVSRCALPHA` so the order shows, 4095, 4096, 4097, 8193 and 9000 triangles (a batch's last triangles are what the image shows), from user memory, a vertex buffer and an indexed buffer with base 1, compared (image, pixels written, triangles rasterized and culled) with each triangle drawn alone as a one-triangle list by D3D8's rules, all three vertices its provoking vertex's colour; a flat strip of four triangles (two odd) and a fan of four worked out by hand, with the odd triangles' winding; `indexed-digest` through base 1; the fuzz binds half its indexed draws with a base of 1-3 (its byte flips then check the digest through the base); valid shaders refused for the budget digest nothing (e03b6b7c9). `Tests/Native/tools/render_backend_mutants.py` (35528651f): the table below | each of the review's four mutants fails `native_render_backend` (table) |
| 2 (low-medium) | Recorder.cpp:442-449: a buffer beyond the copy budget, which the recorder destroys in the target, stayed bound in the recorder's shadow (stream and indices bound to #2 before #2 existed: the device had #0, the record #2) | the shadow's stream and indices cleared as `destroyBuffer` clears them; the recorder destroys nothing else on its own (textures and shaders it only forwards) (25bc21714) | `memory-budget`'s new check (the review's case) on the batch 31 recorder; the fuzz, whose every fifth seed now has a copy budget below the target's: seed 27 fails on it (both at -O2, build/b32-quick/pre2) |
| 3 (low-medium) | SoftwareDevice.cpp:317-335: reset created the new buffers before destroying the old: a 3840x2160 device (197.8 MiB of 256) could not reset to its own mode | the old buffers' charge credited while the new ones are created; the old ones kept until both new ones exist (a failure changes nothing, consumes no handle number) (30b08f7c3) | `reset-budget` (4K to its own mode twice, to 1080p and back; a 1080p device with 4 KiB to spare to its own mode, refused for 1920x1200 at its depth buffer and 2560x1440 at its colour buffer with the old buffers kept and drawing): both checks fail on batch 31 |
| 4 (low) | SoftwareDevice.cpp:413: `std::length_error` escaped `createTexture` (budget `UINT64_MAX`, caps without limits, a 0x60000000^2 depth surface: the charge fits, `depth.assign` throws) | textureCharge refuses any array above PTRDIFF_MAX bytes (depth, stencil, a level's storage, its texel cache, where w * h * d may exceed 2^64); every catch in the device and the recorder takes `std::exception` (e1da9569a) | `huge-arrays` (that surface, and a 1-byte volume whose cache would exceed PTRDIFF_MAX: batch 31 tried a 2^59-byte storage allocation) and the fuzz's third, unbounded device (every fourth seed): "no exception leaves createTexture" at seed 4 on batch 31 |
| 5 (low) | Validation.h:230,235: the function parse was not instruction-aware: ps.1.1 `def c0, 0.9999999, ...` (0x3F7FFFFE) read as a comment of 16,255 tokens refused a valid shader; a float of bits 0x0000FFFF ended the shader early | a `def` (0x51, bit 31 clear) skips its register and four floats (refused when they run past the length); a comment is an instruction token, bit 31 clear (a766b5874) | `shader-def` (the review's shader, a vs.1.1 def holding 0x0000FFFF, a def cut by the length, a parameter token 0x800FFFFE): three failures on batch 31; the fuzz, which now generates defs with such floats against its own reference parse |
| 6 | Docs: batch 31's per-run fuzz figures (14,500 triangles, 184,000 pixels, 46,800 draws with geometry) were not what the test printed (459,018, 3,503,168, 46,086); the design said 128 checks, the test made 157 (156 under the sanitizers); the recorder's 217 MiB copy for a buffer a 16 MiB target refused was not mentioned | batch 31's figures corrected in place (marked); the design's figures checked by the tests: `native_render_backend --doc` fails unless the design states its number of checks, `native_render_backend_fuzz --doc` unless the design quotes its two summary lines verbatim; a check a build cannot make is printed as `skip` and counted, so the number is the same in every build (171); the recorder's staging within its own budget documented (22b892ded) | the two `--doc` checks fail against the design as batch 31 left it |
| 7 | The fuzz took 42-43 s in the debug ASan trees | 50 seeds by default; `native_render_backend_fuzz_long` (label `long`, seeds 51-300); `ctest_matrix.sh` leaves `long` out unless `--long` (0cb6c7056, 22b892ded) | `ctest_matrix_test.sh`'s five new label cases (the batch 31 script passed no label options) |

### The mutants

`python3 -I Tests/Native/tools/render_backend_mutants.py [--config
asan|clang|o2]` copies the library into build/render-backend-mutants-CONFIG,
applies one change per mutant (a literal replacement, asserted to match
exactly as often as listed), builds the library and both tests, and runs
`native_render_backend` (without `--doc`) and the fuzz at its default 50
seeds. Each mutant names the tests expected to kill it; the script fails
when one survives, when an expected test does not kill it, when a pattern
no longer matches, or when the unmutated copy fails. The review's sixteen
(m01-m17; it had no m12), batch 31's ten fixes reverted alone (the review's
m17 is one of them) and batch 32's seven, 32 in all; GCC ASan+UBSan -O1
(build/b32-runs/mutants-asan-first.txt; -O2 in mutants-o2-first.txt, the
same verdicts but for the two read-past mutants, which there the fuzz's
reference parse kills and the main test cannot see):

| Mutant | Change | `native_render_backend` | fuzz (50 seeds) |
| --- | --- | --- | --- |
| m01-fan-batch-shift | fan vertices shifted by one in every batch after the first | TRIANGLEFANs of 4095 to 9000 triangles (up to three batches; user memory, a vertex ... | passed |
| m02-list-batch-skip | a list skips one triangle in every batch after the first | ASan heap-buffer-overflow | passed |
| m03-texture-no-refund | destroyTexture keeps the charge | a 3840x2160 device resets to its own mode twice, to 1920x1080 and back, within the ... | seed 1: the devices and the recorder's copies stay within their budgets, the record ... |
| m04-reset-consumes-number | a failed reset consumes a handle number | 1920x1080 with 4 KiB to spare: its own mode resets; larger modes fail with the old ... | passed |
| m05-recorder-leaves-target-buffer | the recorder keeps the target's buffer beyond its copy budget | beyond the recorder's copy budget (smaller than the target's): the target's buffer is ... | seed 7: the draw record's bindings are the device's |
| m06-indexed-digest-no-base | the indexed digest ignores baseVertex | indexed (baseVertex 1): a vertex it does not read and the padding beyond the FVF's ... | seed 5: a byte the draw does not read changed the geometry digest |
| m07-decl-const-skip | D3DVSD_CONST data skipped short | constant data and comments are skipped: an END among them is data; the digests cover ... | seed 1: the recorder's shader line digests the tokens up to the END (nothing for a ... |
| m08-no-version-check | the version token not checked | lengths 0, null arrays, a pixel version in a vertex shader and the reverse are ... | seed 1: a shader token array the reference parse refuses was accepted |
| m09-no-cache-charge | the texel cache not charged | 4096x4096 A8R8G8B8 with mipmaps, a 4096 DXT1 cube, a 256^3 volume: refused by the ... | passed |
| m10-texture-slot-not-charged | a texture's handle number not charged | a 3840x2160 device resets to its own mode twice, to 1920x1080 and back, within the ... | passed |
| m11-shader-refund-short | destroyShader refunds too little | afterwards the device holds its back buffers and 8 bytes per handle issued; the ... | passed |
| m13-up-digest-short | the UP digest skips the last vertex | composite command stream hash equals the pin | seed 1: a byte of a vertex the draw reads changed, the geometry digest did not |
| m14-record-never-truncates | the record budget never truncates | a 4 KiB record keeps its beginning and says so; hash() still digests the whole stream | passed |
| m15-hash-only-kept-lines | hash() covers only the lines kept | a 4 KiB record keeps its beginning and says so; hash() still digests the whole stream | passed |
| m16-strip-flat-provider | odd strip triangles take the wrong flat-shading vertex | a flat strip: triangle i (even or odd) takes vertex i's colour; the four cover the ... | passed |
| m17-lock-depth | the device's buffer lock depth unlimited (the recorder's kept) | 16 nested buffer locks are granted, a 17th is refused (device and recorder) | seed 1: both devices grant nested buffer locks alike |
| b31-function-read-past | the function parse reads one token past the length | ASan heap-buffer-overflow | ASan heap-buffer-overflow |
| b31-declaration-read-past | the declaration parse reads one token past the length | ASan heap-buffer-overflow | ASan heap-buffer-overflow |
| b31-digest-refused-shader | the recorder digests a refused pixel shader's tokens (the fuzz needs a valid array refused for the budget: rare) | valid shaders the target's budget refuses: the recorder's lines digest no tokens | passed |
| b31-range-digest | the indexed digest over the minIndex/vertexCount range | indexed (indices outside minIndex/vertexCount): the digest changes with the vertices ... | seed 1: a byte the draw does not read changed the geometry digest |
| b31-padding-digest | the non-indexed digest includes the padding | drawPrimitive: a vertex it does not read and the padding beyond the FVF's size leave ... | seed 3: a byte the draw does not read changed the geometry digest |
| b31-device-buffer-budget | the device's buffer budget | a 4 GiB buffer is refused by the default budget before any allocation; the refusal ... | seed 1: no allocation larger than 16 MiB (an argument-sized one past the budget) |
| b31-recorder-copy-budget | the recorder's copy budget before forwarding | beyond the recorder's copy budget (smaller than the target's): the target's buffer is ... | seed 1: both devices have the same stats and hold the same memory after the call (op ... |
| b31-texture-budget | the texture budget | 1920x1080 with 4 KiB to spare: its own mode resets; larger modes fail with the old ... | seed 1: the devices and the recorder's copies stay within their budgets, the record ... |
| b31-draw-batches | draws transformed whole (no batches) | TRIANGLESTRIPs of 4095 to 9000 triangles (up to three batches; user memory, a vertex ... | seed 45: no allocation larger than 16 MiB (an argument-sized one past the budget) |
| b32-def-not-skipped | a def's register and floats parsed as instructions | ps.1.1 def c0, 0.9999999 (0x3F7FFFFE), ...: accepted, all 11 tokens digested (not a ... | seed 1: a valid shader token array was refused (not for the budget) |
| b32-comment-bit31 | a parameter token taken for a comment or a def | a def cut short by the length is refused (its floats are not an END); a parameter ... | seed 1: a valid shader token array was refused (not for the budget) |
| b32-no-array-limit | arrays beyond PTRDIFF_MAX bytes not refused | budget 2^64 - 1, caps without limits: a 0x60000000^2 depth surface and a volume with a ... | seed 4: a texture whose arrays exceed PTRDIFF_MAX bytes is refused before any ... |
| b32-catch-bad-alloc-only | only `std::bad_alloc` caught (equivalent: survives, as documented) | passed | passed |
| b32-reset-no-credit | reset charges the new buffers on top of the old | a 3840x2160 device resets to its own mode twice, to 1920x1080 and back, within the ... | passed |
| b32-reset-destroy-first | reset destroys the old buffers first (a failed reset leaves none) | the render target reads back | seed 21: the draw record's bindings are the device's |
| b32-recorder-shadow-keeps | the recorder's shadow keeps a buffer it destroyed in the target | a buffer beyond the copy budget, destroyed again, is unbound in the recorder's shadow ... | seed 7: the draw record's bindings are the device's |

All the review's mutants and every fix's revert are killed by
`native_render_backend` itself, so none depends on the fuzz's seed count
(the review found m04 only at seed 187 of the fuzz; the main test's
`reset-budget` and its earlier reset checks kill it directly). The fuzz
kills 20 of the 31 at 50 seeds; it has no reference image, so the
large-draw mutants (m01, m02, m16) are the main test's alone.
`b32-catch-bad-alloc-only` survives by design: with arrays held below
PTRDIFF_MAX no standard library call in the device throws anything but
`std::bad_alloc`, and a replaceable `operator new` may throw only that, so
no test can inject another exception; it stays in the list so that a
change making it killable shows up.

### The fuzz test

Seeds 1-50 by default (`native_render_backend_fuzz`), seeds 51-300 under
the label `long`. Batch 32 adds: `def` instructions with floats that look
like an END, a comment or a def, and parameter tokens with the low word
0xFFFE (against the reference parse, rewritten for them independently);
half the indexed draws through a base vertex; every fifth seed a recorder
copy budget below the target's (4 KiB to 3 MiB; both sides are recorders
there, with the same limits, so the lockstep holds, and the draw records
are still compared with the device); on every fourth seed a third device
with a budget of 2^64 - 1 given depth surfaces above 2^61 pixels and
volumes above 2^59 texels. The default run prints (the same lines at -O2,
GCC and Clang ASan+UBSan, and in the matrix trees; the design document
quotes them and the test checks the quote):

```
fuzz: seeds 1..50, 250000 calls: 35341 draws (11211 with geometry, 26074 refused as invalid), 12821 triangles rasterized, 85454 pixels written, 4573 buffer and 649 texture locks granted, 37235 refused, 254 target switches
fuzz: 979 shaders created, 3912 refused (3912 token arrays invalid); 649 creations refused by the budget; digests exact: 1791 bytes read changed the digest, 844 bytes not read left it (186 indexed draws naming vertices outside minIndex/vertexCount, 134 through a base vertex); 6 draws of a whole large buffer; 507 textures beyond PTRDIFF_MAX refused; 10 seeds with a copy budget below the target's, 492 buffers the recorder destroyed again
```

Seeds 51-300: 175,144 draws (57,857 with geometry), 307,875 triangles,
4,415,861 pixels, 2,524 buffers undone, 556 flips through a base vertex.
Run time of the default run: 1.0 s at -O2, 2.5 s GCC ASan+UBSan -O1,
2.2 s Clang (build/b32-quick); in the matrix trees 6.1 s GCC debug
ASan+UBSan, 5.6 s Clang, 1.1 s -O2 (batch 31's 200 seeds: 43 s, 43 s,
5.6 s); the long run 45 s, 46 s, 6.3 s.

The review's own fuzz (its scratch fz.cpp: lockstep and unlocked modes,
odd budgets and recorder limits, random allocation failures), 400 seeds of
3000 calls at -O2: 13 failures on batch 31 (the shadow's stale indices,
seed 366, among them); on batch 32 two, both its reference shader parse
accepting or refusing by batch 31's rule; with that parse given the `def`
rule (a copy, one line changed), 0 failures.

### Pins

None moved: the composite's and the two retail models' image and stream
digests are batch 31's (no change touched what the pinned scenes draw or
record).

### Not changed, or changed differently from the review's words

- 1: the comparison is against a per-triangle reference renderer, as the
  review offered, *and* under an order-sensitive blend with every vertex
  its own colour; the device's counts (pixels written, triangles
  rasterized and culled) are compared too, which see a triangle dropped or
  duplicated anywhere in the draw, not only in the last layers the image
  shows. The reviewer's other twelve mutants were re-created from their
  descriptions in its scratch tools (the patterns adjusted where batch 32
  moved the text: m05, whose line now has the unbinding after it).
- 2: the odd-budget seeds run both sides as recorders (a bare device would
  keep the buffers the recorder undoes, and the lockstep compares handles
  and memory): those seeds check the recorder against its own device, not
  a bare one.
- 3: the credit is the old buffers' charge only; their handle numbers stay
  charged (8 bytes each, never released), so a device filled to its last
  byte cannot reset forever: each reset issues two numbers.
- 5: beyond the review's words, a `def` whose data runs past the length is
  refused (batch 31 accepted the review's case of a def's register
  followed by an END), and the rule applies to vertex shaders' `def` too.
- 6: the 217 MiB staging copy is documented, not changed: the recorder
  wraps any device and a GPU target's `availableTextureMemory()` is an
  estimate, so the recorder cannot know the target's budget; the design now
  says to give it the target's.
- 7: the `long` label already marked the two Windows replay tests (minutes
  at -O2), which the matrix ran by default until now; it now leaves them out
  unless `--long`, as for the fuzz's long run. This batch ran it with
  `--long`.
- Seen while writing the flat-shading checks, not changed: the depth of a
  pixel is l0 * z0 + l1 * z1 + l2 * z2, so two triangles of one plane of
  constant z can differ by one unit where z * 16777215 lies at a rounding
  tie (z = 0.5: 8388607.5); a second triangle at z = 0.5 failed the default
  `LESSEQUAL` at 2 of 64 pixels (the test clears the depth buffer between
  its scenes now). Interpolating z0 + l1 * (z1 - z0) + l2 * (z2 - z0) would
  make constant planes exact; it would move the image pins, so it is left
  for a batch of its own, with a check.

### Windows text

Only files of the default-off render backend, Tests/Native and docs
changed. MinGW i686 `-E -P` of all 2035 units of the debug tree
(build/b23-mingw) and the release tree (build/b14-mingw-rel), reconfigured
at 22b892ded (compile_commands.json unchanged), hashed against batch 31's
hashes of 717c9be37 (the starting HEAD 06e25d135 changed docs only): all
preprocess, all identical apart from the two WinMain units of each tree
(same sizes, `__TIME__`).

### Configurations run

`Tests/Native/ctest_matrix.sh --long` at 22b892ded (the last commit before
this docs commit) in the batch 31 trees, reconfigured and rebuilt
(build/b31-{asan,clang,rel,tsan,default}: `linux-amd64-asan`,
`linux-amd64-clang-asan`, `linux-amd64-release`, `linux-amd64-tsan` with
`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON`; `linux-amd64-experimental` with every
option off but the foundation tests); HOME and XDG_* in
build/b32-runs/home, installs named by `RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 104 of 104 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 104 of 104 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 107 of 107 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 83 of 83 | 0 | 0 |

One test more than batch 31 in each tree with the render backend on
(`native_render_backend_fuzz_long`). With `--long` the counts include the
`long` tests; without it the matrix now runs 103, 103, 104 and 82 (the
fuzz's long run left out, and the Windows replays where registered: two in
the -O2 tree, one in the default tree). The default tree's run took 35
minutes, nearly all of it its Windows replay test, unoptimized. Inside the passing `native_render_backend` (171 checks in every
tree), the `address-space` check ran at -O2 and printed `skip` in the two
sanitizer trees. The pins are the same in the three trees with the option
on.

Outside ctest: the mutant runs (build/b32-runs/mutants-{asan,o2}-first.txt,
logs in build/render-backend-mutants-{asan,o2}); the before/after builds of
each fix in build/b32-quick (base = 06e25d135's library, pre2..pre5 the
library before each fix with the new tests); the review's fz.cpp above.

### Not done, and what is next

- Not reviewed.
- The next step is unchanged (the design's section 8).
- No GPU, no Direct3D 8 reference images, no Windows check of the
  provoking-vertex rules or the out-of-range index behaviour; arm64 not run.

## Batch 33: the native D3D8 compatibility shim, phase 3b stage 1 (2026-11-18)

The native Direct3D 8 compatibility shim, and `z_ww3d2` / `g_ww3d2`
compiled against it (renderer-backend-design.md, section 9, is the full
account: wiring, headers, the adapter's semantics, coverage, measurements,
where the design was wrong, risks, the next step). New files, the
default-off option's CMake, Tests/Native and docs only; on a side branch
(`t3/native-d3d8-compat-shim`, from 06e25d135); HOME and XDG_* in
build/s1-runs/home for every run (the worktree's `build/`); the installs
were only read. Commits 6feba487d..487f948b5 and this docs commit.
(Recorded as batch 32 on its branch, written in parallel with the batch 32
above; renumbered 33 when batch 34 merged the two.)

| Commit | What |
| --- | --- |
| 6feba487d | `d3d8_stub_probe.py`: `--target` (z_ww3d2 / g_ww3d2), `--max-errors`, `--log-dir`; stage 0 in a tree with the option measures the shim |
| 4a57f9905 | `Core/Libraries/Source/RenderBackend/D3D8Shim`: the D3D8 / D3DX / Win32 headers and the adapter over `rb::Device` (IDirect3D8, the device, every resource interface, D3DX's nine functions and an assembler, `LoadLibrary("D3D8.DLL")`); `D3D8Shim.cmake` puts its include directory first on the renderer targets, force-including its `windows.h` where precompiled headers are off |
| eaf7f4db0 | `native_d3d8_shim` (unit), `native_d3d8_shim_composite`, `native_d3d8_shim_wrapper` |
| 23b152b56 | three renderer units left out natively: `animatedsoundmgr.cpp`, `soundrobj.cpp` (Miles), `dx8webbrowser.cpp` (Internet Explorer through COM) |
| 39f5ef986 | `native_d3d8_shim_values` (against MinGW's headers), `native_d3d8_shim_formconv` (against `formconv.cpp`), `native_d3d8_shim_z_ww3d2` / `_g_ww3d2` (the units' compile, pinned per unit) |
| f2a94102c | depth textures `D3DERR_NOTAVAILABLE` (what `_Create_DX8_ZTexture` handles) |
| 487f948b5 | the compile checks pin each library's unit count |

### Results

- **WW3D2 units compiling natively** (`-fsyntax-only`, the trees' own
  flags): Zero Hour's `z_ww3d2` from 0 of 109 (42 without the precompiled
  header) to 106 of 109 in a GCC release tree, 105 in the GCC and Clang
  debug ASan trees; Generals' `g_ww3d2` from 0 of 108 (43) to 105 / 104.
  The 3 not compiled in every tree are the units excluded natively; the 1
  more in debug trees is `sphereobj.cpp:1673`, a `WWASSERT` casting pointers
  to `int` (engine text: a 64-bit error no header can answer; the fix is a
  Windows-text change, left for upstream). In the release tree both
  `libww3d2.a` build (`-c`, 216 units).
- **Link closure** (not required this stage, measured): Zero Hour's
  `libww3d2.a` still lacks 47 symbols in seven groups (window management 9,
  GDI text and gamma 12, VfW 8, the excluded units' classes 6,
  `RegistryClass` 6, the W3D memory pool 3, WWMath's `To_D3DMATRIX` /
  `To_Matrix4x4`), each with a plan in the design's section 9.
- **API coverage:** the 52 device methods the engine calls, all; 83 of the
  94 (11 not provided, none called by the engine: state blocks, patches,
  `ProcessVertices`, `DrawIndexedPrimitiveUP`); `IDirect3D8` 13 of 13 (the
  11 the engine calls); every resource method; the 9 D3DX functions (plus
  `D3DXCheckTextureRequirements`).
- **The composite scene through the shim** equals native_render_backend's
  pinned image, and its pinned command stream once the single `setIndices
  #0` D3D8 requires before a bound index buffer can be released is taken
  out: the shim adds and drops no backend call. No pin changed.

### Tests and what each catches

Seven new tests (with the option on): `native_d3d8_shim` (213 checks),
`native_d3d8_shim_composite`, `native_d3d8_shim_wrapper`,
`native_d3d8_shim_values` (1044 values, offsets and sizes, 12 GUIDs;
skipped (77) without the cross compiler; its own wrong-value self-check
must fail), `native_d3d8_shim_formconv` (297 conversions),
`native_d3d8_shim_z_ww3d2`, `native_d3d8_shim_g_ww3d2`. Each enforces what
it claims; checked by breaking the shim on purpose in a scratch tree
(build/s1-quick; build/s1-runs/mut), every break caught:

| Break | Caught by |
| --- | --- |
| two DXT entries of the format table swapped | `native_d3d8_shim_formconv`: 4 conversions differ |
| the order states' defaults written to the backend at reset (one extra backend call) | `native_d3d8_shim_composite`: the stream no longer equals its pin |
| `SetTexture` holding no reference | `native_d3d8_shim`: three reference-count checks |
| `Reset` ignoring live default-pool resources | `native_d3d8_shim` (2 checks), `native_d3d8_shim_wrapper` (2) |
| `DrawPrimitiveUP` keeping stream 0 bound | `native_d3d8_shim` (2 checks) |
| `sphereobj.cpp` dropped from the expected failures | `native_d3d8_shim_z_ww3d2` in a debug tree |
| a compiling unit listed as an expected failure | `native_d3d8_shim_z_ww3d2`: "compiles now" |
| two excluded units dropped from `--excluded` | the unit count (added in 487f948b5 after this case passed unnoticed) |

The values test found two errors in the first headers
(`D3DVSD_TOKENTYPEMASK` overflowing `int`; missing `D3DORDER_QUADRATIC` and
the GetInfo identifiers), the unit test three in the first test program
(its expectations, not the shim: a failing call nulls its out pointer, the
software caps do report hardware T&L, a token count), and the design
review two gaps written up in section 9 (depth textures, cube-face copies).

### Windows text

Only new files, the default-off option's CMake (`RenderBackend.cmake`,
`D3D8Shim.cmake`, which returns on `WIN32`), Tests/Native and docs changed.
MinGW i686 `-E -P` of all 2035 units of a debug tree
(`mingw-w64-i686-debug`, build/s1-mingw-dbg) and a release tree
(`mingw-w64-i686`, build/s1-mingw-rel), both with Generals on and the
generated files made once (`check_git core_browserdispatchwin
core_browserenginewin`), hashed at 06e25d135 and at HEAD in the same trees:
all 2035 units of each tree preprocess, all identical apart from the two
WinMain units of each tree (same sizes: `__TIME__`); compile_commands.json
unchanged between the two commits.

### Configurations run

`Tests/Native/ctest_matrix.sh` at f2a94102c (487f948b5 changes the probe
and its expectation file only; the two compile checks were rerun at
487f948b5 in the GCC release, GCC ASan and Clang ASan trees, as expected)
in new trees build/s1-{asan,clang,rel,tsan} (`linux-amd64-asan`,
`linux-amd64-clang-asan`, `linux-amd64-release`, `linux-amd64-tsan` with
`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON`) and build/s1-default
(`linux-amd64-experimental`, every option off but the foundation tests);
HOME and XDG_* in build/s1-runs/home, installs named by
`RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 110 of 110 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 110 of 110 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 113 of 113 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 83 of 83 | 0 | 0 |

110 = batch 31's 103 + the seven shim tests; 113 = 106 + the same seven
(counted before the merge of batch 32, see batch 34).
The default tree has none of them (the option off: the renderer targets get
no shim there, checked in its compile_commands.json). The shim's tests also
ran clean with `ASAN_OPTIONS=detect_leaks=1` in the GCC ASan tree.

### Not done, and what is next

- Not reviewed.
- Not linked: the renderer's 47 missing symbols (above); the real
  `DX8Wrapper` has not run over the shim (its call sequence is replayed by
  hand in `native_d3d8_shim_wrapper`). Next: link it (the design's section
  9, "Next step"), then the retail fire hydrant through WW3D's mesh path
  against `native_retail_zh_render`'s pin; the W3D device's 23 files
  against the shim after that (not measured).
- No D3D8 runtime was run: return codes and defaults are the
  documentation's and Wine's as remembered; `D3DRS_POINTSIZE_MIN`'s default
  (the backend's 0, Wine's 1.0f) is open.
- The main branch moved while this ran (a766b5874: `Validation.h` skips
  `D3DSIO_DEF`'s floats in shader token arrays); the shim measures tokens with
  that parse and gains the fix on merge; no file overlaps.

## Batch 34: batch 32 merged into the shim's branch; the review fixes for batch 33 (2026-11-18)

Astra and Fable 5.2 reviewed batch 33 (the native D3D8 shim). This batch
merges batch 32 into the shim's side branch and addresses every finding,
each with a check that fails before the fix; on `t3/native-d3d8-compat-shim`
(not merged into `port/64bit-review-fixes`, not pushed); changes only in
`Core/Libraries/Source/RenderBackend/D3D8Shim`, Tests/Native and docs. HOME,
XDG_* and TMPDIR in build/s34-runs/home (the worktree's `build/`); the
installs were only read; Wine 9.0's d3d8 sources and tests were fetched
read-only into build/s34-runs/wine-9.0-ref as a reference (nothing from them
was run or copied). Commits 3b49dc8ec..a61cb0bc5 and this docs commit.

### The merge

3b49dc8ec: `git merge --no-ff port/64bit-review-fixes` (c89e81d5b) into the
shim's branch (dc43f46de). Only the three documents conflicted, and both
sets of notes are kept: `headless-milestone.md` has batch 32 (the batch 31
review fixes) and then the shim's record, recorded as batch 32 on its branch
and renumbered 33 here; `handoff.md` keeps both status paragraphs, test
counts, review lists and next steps; the design document's status names
both. Where the shim's text said "batch 32" for itself it now says 33. The
code merged without conflicts (the shim measures shader tokens with batch
32's corrected `Validation.h` parse); the merged tree built and the shim's
and the backend's tests passed in the GCC ASan tree before any fix.

### The findings and their fixes

| Finding | Fix (commit) | Check (fails before the fix) |
| --- | --- | --- |
| A1 (Astra P1): `SetPrivateData(D3DSPD_IUNKNOWN)` read the object's first word as the interface pointer; the tests passed `&pointer` | the data is the pointer (Wine's `test_private_data`); the new object referenced before the tag's old one is released; a failed set keeps the old data; unknown tags `D3DERR_NOTFOUND` first (da9595827) | the corrected calls and Wine's private-data cases: ASan SEGV in `PrivateData::set` before |
| F2 (Fable): reference counts included bindings | counts are the application's; the binding reference internal, a bound resource released to 0 lives until unbound; a `Release` past 0 answers 0 (e6b86e32c) | nine checks (Wine's `test_refcount` counts; `GetTexture` of a bound-only texture) fail before |
| A3 (Astra P1): another device's texture bound, released, its device released, unbound: use-after-free in `~TextureStorage` | another device's resources refused before any state change in all eight methods that take one (20ce68525) | that sequence and each method: ASan heap-use-after-free before |
| A2 (Astra P1), Fable #3: `GetBackBuffer`, `LockRect`, `Reset` freed the locked allocation | `Reset` answers `D3DERR_DEVICELOST` while the application holds (or has locked) an implicit surface or a default-pool resource, `D3DERR_INVALIDCALL` for invalid parameters, both leaving `DEVICENOTRESET`, refusing before any binding or the backend is touched; bound-only resources do not block it; the back buffer's lockability follows the new flags (7c5033ae3) | Wine's `test_reset` cases: ASan heap-use-after-free through the lock pointer before; the `--wrapper` sequence expected `DEVICELOST` |
| F1 (Fable, High): `SetStreamSource(1, null, 0)`, which `Apply_Render_State_Changes` issues on every vertex buffer change, failed (a `WWASSERT` in debug builds) | streams 0-15 accept a null buffer (no backend call where the backend has no stream), a buffer only on the backend's; unbinding keeps the reported stride (Wine's `test_set_stream_source`) (3291aa65a) | `streams` over a recorded device and the `--wrapper` sequence with the stream-1 unbinds: both fail before |
| A4 (Astra P1), Fable #5: 32-bit DXT rounding and unchecked products (`levelBytes` 0 for 2^32 - 1 and 2^31 squares), `std::length_error` out of `D3DXCreateTextureFromFileExA`, a `.tga`'s 17 GB buffer allocated before its size check | `levelBytes` in 64 bits, saturating; level sizes compared without sums; images over the caps refused; a `.tga`'s claim checked against its bytes before allocating; files over 512 MiB not read; every D3DX entry point turns exceptions into HRESULTs (03b0df34d; the claim "leaving no lock or reference behind" made here did not hold: a texture whose construction threw kept its device referenced, and D3DXAssembleShader let std::bad_alloc out; corrected in batch 34b) | `D3DX: image files` with an `operator new` that records and can refuse large requests: `std::length_error` terminated the test before |
| A5 (Astra P1), Fable #8: `mov r4294967296, c99999` assembled; out-of-range registers, `def_sat`, contradictory shifts accepted | numbers parsed without narrowing; ranges per version; operand classes; `def`; one shift, one `_sat`, the version's modifiers (99598bebb) | 26 sources refused (all assembled before) |
| F4 (Fable): budget refusals of managed and system-memory creations were `E_OUTOFMEMORY` (no engine retry); 1 GiB held 38 1024 x 1024 chains | `D3DERR_OUTOFVIDEOMEMORY` in every pool (8c1a2a38d); the retail textures measured and the default set to 12 GiB (3d52fde7a) | `creations beyond the backend's memory budget` (four failures before); `the default software budget` (38 created before); `native_retail_{zh,generals}_texture_footprint` fail against 1 GiB |
| F8 (Fable): 2D texture lock rectangles validated (D3D8 does not); a failed surface lock left the struct; dynamic managed buffers accepted | Wine's `test_lockrect_invalid` rules (2D levels unvalidated, refused only where a span would leave the level's memory; surfaces and cube faces validated and zeroed; unlock of an unlocked 2D level `D3D_OK`); dynamic managed buffers refused (a22892de2) | `lock rectangles` and the buffer creation checks: seven failures before |
| F7 (Fable): `POINTSIZE_MAX` default pinned at 64; `POINTSIZE_MIN` open | `POINTSIZE_MAX` answers the caps' `MaxPointSize` until set (no backend call); `POINTSIZE_MIN` 0 pinned (1d8c7dbfe) | the defaults table fails before (166: 64.0, expected 1.0) |
| F7 (Fable): the shim and `Utility/dynlib_compat.h` / `d3dx8math_compat.h` share linker names; a unit including the shim's `windows.h` and `dynlib_compat.h` compiled | namespaces of the shim's own (using-declarations; an inline namespace for the math) (ad80714ee) | new `native_d3d8_shim_clash`: five failures before (GCC and Clang) |
| F6 (Fable): 30 of 69 single-change mutants survived | hand-worked checks and `Tests/Native/tools/d3d8_shim_mutants.py` (a61cb0bc5) | the mutation run below |
| F7 (Fable): the documents' claims | section 9 of the design document rewritten where they were wrong (this docs commit): what is tested, where the shim issues its own backend calls and drops calls, 211 objects (not 216 units), 83 of 94 with `GetRasterStatus` / `GetInfo` named, `POINTSIZE_MIN`, the header risks, the draw-validation risk | (documents) |

### The mutation run

`python3 -I Tests/Native/tools/d3d8_shim_mutants.py` (new; logs in
build/s34-runs/mut): 62 single-change mutants, 31 of the kinds the review
found surviving (Reset not clearing shim-kept state or the scene, clip planes
and gamma not forwarded, `CopyRects`, D3DX's mip clamp and encoders, the
file readers' flip and offsets, the assembler's modifiers, caps bits,
adapter ids, stencil clears, `Present`'s rectangles, `MulDiv`, `lstrcpyn`,
and a few more) and 31 reverting batch 34's fixes one at a time; one is
documented as equivalent (`std::length_error` caught only by the
`std::exception` handler: no length error is reachable once sizes are
checked, and a replaceable `operator new` can throw only `std::bad_alloc`).
The reviewer's own 69 mutants were not available; these are written from the
review's list. Before = the tests at 1d8c7dbfe (every fix, no hand-worked
block); after = a61cb0bc5.

| Mutant | What | Before (tests at 1d8c7dbfe) | After, ASan | After, -O2 |
| --- | --- | --- | --- | --- |
| r01-reset-keeps-lights | Reset keeps the lights set | survived | killed (unit) | killed (unit) |
| r02-reset-keeps-material | Reset keeps the material | killed (unit) | killed (unit) | killed (unit) |
| r03-reset-keeps-clip-planes | Reset keeps the clip planes | survived | killed (unit) | killed (unit) |
| r04-reset-keeps-vs-constants | Reset keeps the vertex shader constants | survived | killed (unit) | killed (unit) |
| r05-reset-keeps-ps-constants | Reset keeps the pixel shader constants | survived | killed (unit) | killed (unit) |
| r06-reset-keeps-scene | Reset leaves a scene open | survived | killed (unit) | killed (unit) |
| r07-clip-plane-not-forwarded | SetClipPlane not forwarded | survived | killed (unit) | killed (unit) |
| r08-gamma-not-forwarded | SetGammaRamp not forwarded | survived | killed (unit) | killed (unit) |
| r09-copyrects-origin | CopyRects without destination points copies to (0, 0) | survived | killed (unit) | killed (unit) |
| r10-copyrects-same-surface | CopyRects of a surface onto itself allowed | survived | killed (unit) | killed (unit) |
| r11-d3dx-no-mip-clamp | D3DX's mip count not clamped to the chain | survived | killed (unit) | killed (unit) |
| r12-a4r4g4b4-alpha | the A4R4G4B4 encoder drops alpha | survived | killed (unit) | killed (unit) |
| r13-dxt5-endpoints | DXT5 alpha endpoints swapped | survived | killed (unit) | killed (unit) |
| r14-tga-no-flip | a bottom-up .tga not flipped | killed (unit) | killed (unit) | killed (unit) |
| r15-dds-level-offset | every .dds level read from the first level's offset | killed (unit) | killed (unit) | killed (unit) |
| r16-asm-sat | _sat not encoded | killed (unit) | killed (unit) | killed (unit) |
| r17-asm-bx2 | _bx2 not encoded | killed (unit) | killed (unit) | killed (unit) |
| r18-asm-complement | 1- not encoded | killed (unit) | killed (unit) | killed (unit) |
| r19-caps-zbias | D3DPRASTERCAPS_ZBIAS whatever rb | survived | killed (unit) | killed (unit) |
| r20-caps-fog | D3DPRASTERCAPS_FOGTABLE never | survived | killed (unit) | killed (unit) |
| r21-caps-stencil | a stencil operation missing from StencilCaps | survived | killed (unit) | killed (unit) |
| r22-adapter-vendor | the adapter's vendor id not passed | survived | killed (unit) | killed (unit) |
| r23-adapter-device | the adapter's device id not passed | survived | killed (unit) | killed (unit) |
| r24-clear-stencil-no-bits | Clear of stencil on a depth surface without stencil | survived | killed (unit) | killed (unit) |
| r25-present-rects-discard | Present's rectangles accepted under DISCARD | survived | killed (unit) | killed (unit) |
| r26-muldiv-truncates | MulDiv truncates | survived | killed (unit) | killed (unit) |
| r27-lstrcpyn-overruns | lstrcpyn copies n characters | survived | killed (unit) | killed (unit) |
| r28-lightenable-no-default | LightEnable of an unset light sets no default light | killed (unit) | killed (unit) | killed (unit) |
| r29-up-keeps-stream | DrawPrimitiveUP leaves stream 0 bound | killed (unit+composite) | killed (unit+composite) | killed (unit+composite) |
| r30-texture-not-held | SetTexture keeps no binding reference (a bound texture released by the application is destroyed while bound) | killed (unit) | killed (unit) | killed (unit) |
| r31-viewport-unchecked | a viewport outside the render target accepted | killed (unit) | killed (unit) | killed (unit) |
| b34-a1-first-word | D3DSPD_IUNKNOWN data read as IUnknown ** | killed (unit) | killed (unit) | killed (unit) |
| b34-a1-release-first | the old object released before the new one is referenced | survived | killed (unit) | killed (unit) |
| b34-f2-binds-counted | AddRef counts the bindings | survived | killed (unit) | killed (unit) |
| b34-f2-destroyed-while-bound | a bound resource destroyed by the application's last Release | killed (unit) | killed (unit) | killed (unit) |
| b34-a3-foreign-texture | another device's texture accepted | killed (unit) | killed (unit) | killed (unit) |
| b34-a3-foreign-buffer | another device's vertex buffer accepted | killed (unit) | killed (unit) | killed (unit) |
| b34-a3-foreign-surface | another device's surface accepted | killed (unit) | killed (unit) | killed (unit) |
| b34-a2-implicit-not-checked | Reset while the application holds the back buffer | killed (unit) | killed (unit) | killed (unit) |
| b34-a2-invalidcall | Reset with live default-pool resources answers D3DERR_INVALIDCALL | killed (unit+wrapper) | killed (unit+wrapper) | killed (unit+wrapper) |
| b34-f1-stream1-refused | a null buffer on stream 1 refused | killed (unit+wrapper) | killed (unit+wrapper) | killed (unit+wrapper) |
| b34-f1-stride-cleared | unbinding takes the stride GetStreamSource reports | killed (unit) | killed (unit) | killed (unit) |
| b34-a4-levelbytes-32bit | DXT block rounding in 32 bits | killed (unit) | killed (unit) | killed (unit) |
| b34-a4-levelbytes-wraps | level sizes wrap | killed (unit) | killed (unit) | killed (unit) |
| b34-a4-tga-claim-unchecked | a .tga's claim allocated before it is checked | survived | killed (unit) | killed (unit) |
| b34-a4-no-caps-extent | a .dds larger than the caps decoded | survived | killed (unit) | killed (unit) |
| b34-a4-exception-escapes | std | killed (unit) | killed (unit) | killed (unit) |
| b34-a4-locked-on-failure | a failed allocation leaves the level locked | survived | killed (unit) | killed (unit) |
| b34-a4-no-length-error | std::length_error not caught on its own (equivalent: unreachable) | survives (equivalent) | survives (equivalent) | survives (equivalent) |
| b34-a5-number-wraps | register numbers narrowed | killed (unit) | killed (unit) | killed (unit) |
| b34-a5-no-range | register ranges not checked | killed (unit) | killed (unit) | killed (unit) |
| b34-a5-no-class | destination classes not checked | killed (unit) | killed (unit) | killed (unit) |
| b34-a5-two-shifts | two shifts accepted | killed (unit) | killed (unit) | killed (unit) |
| b34-a5-def-modifier | def_sat accepted | killed (unit) | killed (unit) | killed (unit) |
| b34-f4-e-outofmemory | budget refusals answer E_OUTOFMEMORY | killed (unit) | killed (unit) | killed (unit) |
| b34-f4-small-budget | the 1 GiB default budget | killed (unit) | killed (unit) | killed (unit) |
| b34-f8-2d-validated | 2D texture levels validate rectangles | killed (unit) | killed (unit) | killed (unit) |
| b34-f8-span-unchecked | a 2D rectangle reaching outside the level accepted | killed (unit) | killed (unit) | killed (unit) |
| b34-f8-not-zeroed | a failed surface lock leaves the struct | killed (unit) | killed (unit) | killed (unit) |
| b34-f8-unlock-refused | unlocking an unlocked 2D level refused | killed (unit) | killed (unit) | killed (unit) |
| b34-f8-dynamic-managed-vb | dynamic managed vertex buffers accepted | killed (unit) | killed (unit) | killed (unit) |
| b34-f7-pointsize-max | D3DRS_POINTSIZE_MAX answers the backend's 64 | killed (unit) | killed (unit) | killed (unit) |

Before: 26 of the 61 non-equivalent mutants survived (21 of the 31 review
kinds; 5 fix reverts the batch's own checks did not see: two hidden behind
another check, the caps limit refusing the hostile files before their claim
checks mattered, and three no check observed: `AddRef`'s return while bound,
an object only private data holds, a level left locked by a failed D3DX
allocation). After: all 61 killed under ASan and at -O2.

### The retail texture footprint

`native_retail_{zh,generals}_texture_footprint` (label `retail`; skip 77
without data): every texture in `Art/Textures` and `Art/Terrain` (the `.dds`
where a `.tga` of the same name exists, as the loader picks), created as the
shim creates them (the file's format, a `.tga` as A8R8G8B8, the full chain,
managed) on a software device, one at a time, its charge read from
`memoryUsed()`: Zero Hour with its Generals base archives 7153 textures
(6602 `.dds`, 551 `.tga`), 384.9 Mtexels at level 0, 8377.2 MiB; Generals
3982 (3615, 367), 286.6 Mtexels, 6278.3 MiB; the largest texture 1024 x 1024
in both. The new default, 12 GiB, holds every texture at once with 47% to
spare. A map loads a subset; a per-map figure needs the engine's map load
(not measured).

### Windows text

Only the default-off option's files (D3D8Shim, which `D3D8Shim.cmake` keeps
from `WIN32`), Tests/Native and docs changed. MinGW i686 `-E -P` of all 2035
units of the debug and release trees (build/s1-mingw-{dbg,rel}), hashed at
port/64bit-review-fixes' tip (c89e81d5b) and at a61cb0bc5 in the same trees
(build/s34-runs/epp): every unit preprocesses, all identical but the two
WinMain units of each tree (same sizes: `__TIME__`); compile_commands.json
identical between the two commits.

### Configurations run

`Tests/Native/ctest_matrix.sh --long` at a61cb0bc5 (this docs commit
changes only documents) in the batch 33 trees, reconfigured and rebuilt
(build/s1-{asan,clang,rel,tsan}: `linux-amd64-asan`,
`linux-amd64-clang-asan`, `linux-amd64-release`, `linux-amd64-tsan` with
`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON`; build/s1-default, `linux-amd64-experimental`
with every option off but the foundation tests, so the render backend and
the shim off); HOME and XDG_* in build/s34-runs/home, installs named by
`RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 114 of 114 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 114 of 114 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 117 of 117 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 83 of 83 | 0 | 0 |

114 = batch 32's 104 + batch 33's seven shim tests + `native_d3d8_shim_clash`
+ the two texture footprint tests; 117 = 107 + the same ten. With `--long`
the counts include the `long` tests (the fuzz's long run; the Windows
replays where registered). The default tree's run took 33 minutes, nearly
all of it its Windows replay test. No pin changed.

### Where this batch differs from the reviews

- Fable #3 said Windows also fails `Reset` for bound-but-released
  default-pool resources. Wine's `test_reset` ("Test with DEFAULT pool
  resources bound but otherwise not referenced", no `todo_wine`, run on
  Windows) shows the opposite: with a vertex buffer, an index buffer and a
  texture all bound and released, `Reset` succeeds; it fails only while the
  texture is still referenced. The shim follows the test.
- A2 asked for the refusal before bindings are released. Done; Windows
  appears to drop the state even on a failed reset (Wine's test: a
  `GetIndices` after it "crashes on Windows"), which nothing the engine does
  can observe.
- F8: D3D8 hands out a pointer for any rectangle on a 2D level; the shim
  refuses one whose span would reach outside the level's memory (memory
  safety over fidelity), and refuses images larger than the caps where D3DX
  scales them down (A4).
- F4 asked for a real map's footprint: what was measured is every texture
  of the archives at once, which bounds any map's; a per-map figure was not.
- The buffer unlock without a lock stays `D3DERR_INVALIDCALL` (Wine answers
  `D3D_OK`, but no Wine test pins it on Windows).

### Not done, and what is next

- Not reviewed.
- Not checked: any D3D8 runtime (Wine's tests are the reference); TSan on the
  shim (no shim test is labelled `thread`).
- The next step is unchanged: link the renderer and run the real
  `DX8Wrapper` over the shim (the design's section 9, "Next step").

## Batch 34b: the review fixes for batch 34, the D3D8 shim (2026-11-18)

Fable 5.2 and Astra reviewed batch 34 (the D3D8 shim's review fixes,
merged into `port/64bit-review-fixes` at 2ef93f43c). This batch fixes every
finding, each with a check that fails before the fix, on
`port/64bit-review-fixes` itself (not pushed); numbered 34b so as not to
collide with the stage-2 work (linking WW3D2 over the shim) going on in
parallel on another branch. Changes only in
`Core/Libraries/Source/RenderBackend/D3D8Shim`, Tests/Native and docs; HOME,
XDG_* and TMPDIR in build/s34b-runs/home (`build/s34b-runs/env.sh`); the
installs were only read. Commits 7430c853b..669e75c93 and this docs commit.

| Commit | What |
| --- | --- |
| 7430c853b | `Tests/Native/alloc_inject.{h,cpp}`: a reusable allocation-failure injection harness (below); `native_d3d8_shim_test` uses it for its size-claim checks |
| 48bc9b137 | findings 1 and 2: failed constructions give back their references; no exception leaves the API; `native_d3d8_shim_inject` |
| cbdee173c | finding 4: private data takes an entry out of its store before releasing its object |
| f9ec2b270 | finding 5: a `.dds` FourCC checked as an integer before it becomes a `D3DFORMAT` |
| d8a2d0798 | finding 3: checks for the review's surviving mutants, the two hostile files; D3DX's cube edge within both caps limits; files over 512 MiB refused by their size |
| 9cd61766e | finding 6: the assembler's per-instruction source rules, empty masks, ps.1.4 selectors, `c[n]`; its operand table and fuzz; `native_retail_d3d8_shim_shaders` |
| 195da1226 | finding 7: the budget a share of the available memory (`D3D8Shim/Budget.h`), a per-resource cap; the footprint tests against the policy |
| 707b09a9f | finding 8: the OpenAL stalled-update check hands off to the refill thread |
| 669e75c93 | finding 3: the review's 70 mutants and batch 34b's reverts in `d3d8_shim_mutants.py`; the p10 check on a recorded device |

### The findings and their fixes

| Finding | Fix | Check (fails before the fix) |
| --- | --- | --- |
| 1 (Medium, Fable): failed construction leaked references: a texture registered with its device in `ResourceCore`'s constructor, then its storage threw: the device stayed referenced, a default-pool one blocked `Reset` for good (the three texture creations in every pool, the D3DX creators, `D3DXCreateTextureFromFileExA`, `CreateAdditionalSwapChain`); `Device8`'s constructor referenced its `IDirect3D8` before the implicit surfaces, which may throw (6 of 20 points), and leaked the back buffer's object | `~ResourceCore` gives back the constructor's registration when the object dies still holding its initial reference; `Device8` references its parent last and holds the implicit surfaces in `unique_ptr` (a `TextureStorage` `ownsHandle` flag: the backend's buffers are not the storage's) | `native_d3d8_shim_inject` (below): before, 47 of its 55 scenarios fail (GCC ASan), e.g. "CreateTexture, default pool: allocation 9 failing: the device's reference count is 2, was 1"; "CreateDevice: IDirect3D8 releases to 1, not 0" |
| 2 (Medium, Fable): `std::bad_alloc` left the API from `CreateVertexBuffer` / `CreateIndexBuffer` and `createStorage` (the backend's buffer or texture leaked), the three surface creations, `CreateAdditionalSwapChain`, `Reset` gaining an automatic depth surface (after the backend had reset), `SetTransform` / `MultiplyTransform` of `D3DTS_WORLDMATRIX(n)`, shader creation (the backend's shader leaked), the first `GetSurfaceLevel` / `GetCubeMapSurface` / `GetVolumeLevel`, `D3DXAssembleShader` at every allocation | D3DX's `guarded()` moved to `Objects.h` and put on all of them; backend handles destroyed when the object owning them was not made; `Reset` makes the depth surface's object before it changes anything (`replace()` allocates nothing for one level); a shader the backend refuses after the shim's own parse is `D3DERR_OUTOFVIDEOMEMORY`; the documents' wrong claims corrected (`renderer-backend-design.md` "Every D3DX function...", batch 34's "leaving no lock or reference behind") | the same test: "an exception left the call" in 20 scenarios before (the buffers, surfaces, swap chain, transforms, parts, the assembler at every point); the shaders answered `D3DERR_INVALIDCALL` |
| 3 (Medium, Fable): 25 of the review's 70 independent mutants survived under ASan (26 at -O2), two of them real heap overflows with hostile files | checks per surviving mutant (`testMutationSurvivors`, `testHostileFiles`, the assembler table); two code changes they found: D3DX's cube requirements squared to the larger clamped size (beyond the caps where their limits differ: now the smaller), and a file over 512 MiB was read up to the limit before being refused (now refused by its size first); `d3d8_shim_mutants.py` gains the 70 and batch 34b's reverts, says what it covers, and checks its patterns (`--check`) | the mutation run below: every non-equivalent mutant killed |
| 4 (Low, Fable): `PrivateData::free` released before erasing (a level surface holding its own texture: ASan heap-use-after-free at Resources8.cpp:130; a re-entrant object freeing another tag: the wrong entry erased, a dangling pointer released later, :140); `clear()` and `set()` likewise | `take()` moves the object out and erases the entry; the object is released last, nothing of the store touched after; `clear()` empties the store first; `set()` puts the new entry in before the old object goes | 'private data: the entry out of the store before its object is released': ASan heap-use-after-free before; at -O2 (that case left out) five failures |
| 5 (Low, Fable): a `.dds` FourCC at or above 0x80000000 converted to `D3DFORMAT` (UBSan at D3DX8.cpp:588, GCC and Clang) | compared as an integer first (`<= D3DFMT_FORCE_DWORD`) | FourCC 0x80000001 and 0xffffffff files: "runtime error: load of value 2147483649" before |
| 6 (Low, Astra #3 and Fable): sources not checked per instruction (`texld r0, c0`, `texbem t0, t1`, `mov r0, t0` in ps.1.4 ...), empty write masks accepted, valid ps.1.4 selectors refused | the D3D8 pixel shader reference's rules (`D3DXAssemble.cpp`'s header lists them; renderer-backend-design.md section 9); empty masks refused; selectors `.xyz` / `.xyw` with `_dz` / `_dw`; two- and three-component swizzles replicate their last (vs.1.1: the retail `wave.vso` encodes `.xy` as x y y y); `c[n]` | a table of 43 sources: 25 of the first 42 failed before (the 43rd, vs.1.1's two-component swizzles, added later, is refused by the old code: "invalid swizzle"); the fuzz; `native_retail_d3d8_shim_shaders`: 18 compiled shaders validate, 17 sources assemble to the retail tokens word for word (`wave.nvv` refused before: its `.xy` swizzles and `c[n]`) |
| 7 (Note, Fable): the 12 GiB budget is a ceiling on charges, not memory: `CreateVertexBuffer(0xffffffff)` zero-filled 4 GiB; a host with less memory is killed rather than answered | a device's budget is 50% of `MemAvailable` at its creation, within 1 GiB and 12 GiB (`D3D8Shim/Budget.h`, `softwareBudgetFor`; `Config::budgetPercent` 0 for a fixed budget; `RTS_D3D8_SHIM_BUDGET_MIB` overrides); no single resource over `Config::maxResourceBytes`, 256 MiB (the engine's largest buffer: 65535 vertices of at most 256 bytes, 16 MiB; the largest texture the caps allow: 85.3 MiB) | 'the budget policy and the per-resource cap': hand-worked policy values, the override, `CreateVertexBuffer(0xffffffff)` on a 12 GiB budget refused with nothing large requested, the cap's edges (six failures with the cap disabled) |
| 8 (Low, Fable): `native_openal_audio_threads` failed once in the Clang ASan tree under load | the stalled-update check waits, after each frame, until the refill thread has requeued the played buffers (up to 10 s; no further waits after a timeout) | 50 consecutive runs under load passed (below); the original failure was not reproduced |

### The injection harness

`Tests/Native/alloc_inject.h` / `.cpp` replace a test executable's
`operator new` / `delete` (link into one executable, never a library):
they count live allocations (operator new minus delete: a leak check that
works at -O2, not only under LeakSanitizer), refuse single requests above a
limit and record the largest (what `d3d8_shim.cpp`'s own operator new did),
and fail the Nth allocation made inside `Injector::call` with
`std::bad_alloc`. `injectEach(scenario)` runs the scenario once as a warm-up
(statics), once unarmed (N = 0: it must succeed), then with N = 1, 2, ...
until a run in which no injected failure happened, so every allocation the
calls under test make fails once, in its own run, with fresh objects (the
scenario creates its `IDirect3D8` and device unarmed each time). A run fails
when the scenario says so, when an exception left a call, or when it left
an allocation live. `native_d3d8_shim_inject`'s scenarios check after each
run: the call answered `D3D_OK` or an out-of-memory code (a few name
another, e.g. `Reset` `D3DERR_INVALIDCALL` when the backend's reset fails),
with its out pointer null on failure and no answer but `D3D_OK` unarmed;
what it made releases to 0; the device's count is unchanged; `Reset` to the
device's parameters succeeds (no default-pool count left); the backend's
`memoryUsed()` is back within 256 bytes (8 bytes per handle number are
charged for ever); the device and its `IDirect3D8` release to 0. 55
scenarios, 670 injection points: `Direct3DCreate8`, `CreateDevice` (with and
without a depth buffer), the three texture types in four pools/usages and a
render target texture, both buffers in three pools, the three surface
creations, a swap chain, two `Reset`s, the two world-matrix transforms, both
shader kinds, the three first part accesses, private data, a palette,
`Clear` with rectangles, `GetFrontBuffer`, the D3DX creators in two pools,
four `D3DXCreateTextureFromFileExA` loads, `D3DXFilterTexture`,
`D3DXLoadSurfaceFromSurface`, `D3DXAssembleShader` on four sources.

### The mutation run

`python3 -I Tests/Native/tools/d3d8_shim_mutants.py --config asan|o2 -j 6`
(logs in build/s34b-runs/mut-asan, mut-o2; p10 and p16 rerun after the last
commit in mut-*-fix): 158 mutants: batch 34's 62, Fable 5.2's 70 (the
review's `mymut.py` / `mymut2.py`, their patterns brought up to the current
source where this batch changed it) and 26 reverting this batch's fixes
one at a time. "Before" is the review's own run of its 70 against the tests
at 2ef93f43c (ASan; at -O2 n06 survived too). Documented survivors:
`b34-a4-no-length-error` (as in batch 34), `n26` (the read loop's limit:
behind this batch's size check, which `b34b-3-file-size-unchecked` removes),
`p16` (UpdateTexture's level count: behind the extents check, where the
wrapped level skip compares level 0 with a level past the chain, 0 x 0),
`b34b-4-clear-in-place` (the store's destructor re-entered: no API sequence
reaches it), and `b34b-5-fourcc-cast` at -O2 (UBSan only).

| Mutant | Before (the review's run, ASan) | After, ASan | After, -O2 |
| --- | --- | --- | --- |
| r01-reset-keeps-lights | - | killed (unit) | killed (unit) |
| r02-reset-keeps-material | - | killed (unit) | killed (unit) |
| r03-reset-keeps-clip-planes | - | killed (unit) | killed (unit) |
| r04-reset-keeps-vs-constants | - | killed (unit) | killed (unit) |
| r05-reset-keeps-ps-constants | - | killed (unit) | killed (unit) |
| r06-reset-keeps-scene | - | killed (unit) | killed (unit) |
| r07-clip-plane-not-forwarded | - | killed (unit) | killed (unit) |
| r08-gamma-not-forwarded | - | killed (unit) | killed (unit) |
| r09-copyrects-origin | - | killed (unit) | killed (unit) |
| r10-copyrects-same-surface | - | killed (unit) | killed (unit) |
| r11-d3dx-no-mip-clamp | - | killed (unit) | killed (unit) |
| r12-a4r4g4b4-alpha | - | killed (unit) | killed (unit) |
| r13-dxt5-endpoints | - | killed (unit) | killed (unit) |
| r14-tga-no-flip | - | killed (unit) | killed (unit) |
| r15-dds-level-offset | - | killed (unit) | killed (unit) |
| r16-asm-sat | - | killed (unit) | killed (unit) |
| r17-asm-bx2 | - | killed (unit) | killed (unit) |
| r18-asm-complement | - | killed (unit) | killed (unit) |
| r19-caps-zbias | - | killed (unit) | killed (unit) |
| r20-caps-fog | - | killed (unit) | killed (unit) |
| r21-caps-stencil | - | killed (unit) | killed (unit) |
| r22-adapter-vendor | - | killed (unit) | killed (unit) |
| r23-adapter-device | - | killed (unit) | killed (unit) |
| r24-clear-stencil-no-bits | - | killed (unit) | killed (unit) |
| r25-present-rects-discard | - | killed (unit) | killed (unit) |
| r26-muldiv-truncates | - | killed (unit) | killed (unit) |
| r27-lstrcpyn-overruns | - | killed (unit) | killed (unit) |
| r28-lightenable-no-default | - | killed (unit) | killed (unit) |
| r29-up-keeps-stream | - | killed (unit+composite) | killed (unit+composite) |
| r30-texture-not-held | - | killed (unit) | killed (unit) |
| r31-viewport-unchecked | - | killed (unit) | killed (unit) |
| b34-a1-first-word | - | killed (unit+inject) | killed (unit+inject) |
| b34-a1-release-first | - | killed (unit) | killed (unit) |
| b34-f2-binds-counted | - | killed (unit) | killed (unit) |
| b34-f2-destroyed-while-bound | - | killed (unit) | killed (unit) |
| b34-a3-foreign-texture | - | killed (unit) | killed (unit) |
| b34-a3-foreign-buffer | - | killed (unit) | killed (unit) |
| b34-a3-foreign-surface | - | killed (unit) | killed (unit) |
| b34-a2-implicit-not-checked | - | killed (unit) | killed (unit) |
| b34-a2-invalidcall | - | killed (unit+wrapper) | killed (unit+wrapper) |
| b34-f1-stream1-refused | - | killed (unit+wrapper) | killed (unit+wrapper) |
| b34-f1-stride-cleared | - | killed (unit) | killed (unit) |
| b34-a4-levelbytes-32bit | - | killed (unit) | killed (unit) |
| b34-a4-levelbytes-wraps | - | killed (unit) | killed (unit) |
| b34-a4-tga-claim-unchecked | - | killed (unit) | killed (unit) |
| b34-a4-no-caps-extent | - | killed (unit) | killed (unit) |
| b34-a4-exception-escapes | - | killed (unit+inject) | killed (unit+inject) |
| b34-a4-locked-on-failure | - | killed (unit+inject) | killed (unit+inject) |
| b34-a4-no-length-error | - | survives (documented) | survives (documented) |
| b34-a5-number-wraps | - | killed (unit) | killed (unit) |
| b34-a5-no-range | - | killed (unit+inject) | killed (unit+inject) |
| b34-a5-no-class | - | killed (unit) | killed (unit) |
| b34-a5-two-shifts | - | killed (unit) | killed (unit) |
| b34-a5-def-modifier | - | killed (unit) | killed (unit) |
| b34-f4-e-outofmemory | - | killed (unit) | killed (unit) |
| b34-f4-small-budget | - | killed (unit) | killed (unit) |
| b34-f8-2d-validated | - | killed (unit) | killed (unit) |
| b34-f8-span-unchecked | - | killed (unit) | killed (unit) |
| b34-f8-not-zeroed | - | killed (unit) | killed (unit) |
| b34-f8-unlock-refused | - | killed (unit) | killed (unit) |
| b34-f8-dynamic-managed-vb | - | killed (unit) | killed (unit) |
| b34-f7-pointsize-max | - | killed (unit) | killed (unit) |
| n01-over-release-underflows | survived | killed (unit) | killed (unit) |
| n02-regained-holds-no-device | killed | killed (unit+wrapper) | killed (unit+wrapper) |
| n03-regained-default-pool-not-counted | survived | killed (unit) | killed (unit) |
| n04-unbind-never-destroys | killed | killed (unit) | killed (unit) |
| n05-part-surface-not-bound | survived | killed (unit) | killed (unit) |
| n06-old-depth-not-unbound | killed under ASan, survived at -O2 | killed (unit) | killed (unit) |
| n07-reset-ignores-backbuffer-lock | survived | killed (unit) | killed (unit) |
| n08-reset-ignores-held-depth | killed | killed (unit) | killed (unit) |
| n09-invalid-reset-not-notreset | killed | killed (unit) | killed (unit) |
| n10-reset-keeps-lockable | killed | killed (unit) | killed (unit) |
| n11-stream1-buffer-accepted | killed | killed (unit) | killed (unit) |
| n12-getstream-any-returns-0 | survived | killed (unit) | killed (unit) |
| n13-foreign-indices-as-null | killed | killed (unit) | killed (unit) |
| n14-foreign-texture-as-null | killed | killed (unit) | killed (unit) |
| n15-foreign-depth-as-null | killed | killed (unit) | killed (unit) |
| n16-foreign-cursor | killed | killed (unit) | killed (unit) |
| n17-foreign-frontbuffer-dest | killed | killed (unit) | killed (unit) |
| n18-foreign-update-source | survived | killed (unit) | killed (unit) |
| n19-foreign-copyrects-source | survived | killed (unit) | killed (unit) |
| n20-failed-set-frees-old | killed | killed (unit) | killed (unit) |
| n21-get-object-no-addref | killed | killed (unit) | killed (unit) |
| n22-clear-keeps-objects | killed | killed (unit+inject) | killed (unit+inject) |
| n23-volume-size-no-depth | survived | killed (unit) | killed (unit) |
| n24-tga-height-over-caps | survived | killed (unit) | killed (unit) |
| n25-dds-height-over-caps | survived | killed (unit) | killed (unit) |
| n26-file-limit-ignored | survived | survives (documented) | survives (documented) |
| n27-rle-packet-overruns | survived | killed (unit) | killed (unit) |
| n28-tga-raw-claim-unchecked | killed | killed (unit) | killed (unit) |
| n29-unvalidated-pointer-not-moved | killed | killed (unit) | killed (unit) |
| n30-2d-part-failed-lock-zeroed | killed | killed (unit) | killed (unit) |
| n31-cube-failed-lock-not-zeroed | killed | killed (unit) | killed (unit) |
| n32-pointsize-max-set-ignored | killed | killed (unit) | killed (unit) |
| n33-reset-keeps-pointsize-max-flag | survived | killed (unit) | killed (unit) |
| n34-up-keeps-stride | killed | killed (unit) | killed (unit) |
| n35-reset-keeps-strides | survived | killed (unit) | killed (unit) |
| n36-dynamic-managed-ib | killed | killed (unit) | killed (unit) |
| n37-vb-refusal-e-outofmemory | killed | killed (unit) | killed (unit) |
| n38-ib-refusal-e-outofmemory | killed | killed (unit) | killed (unit) |
| n39-surface-refusal-e-outofmemory | killed | killed (unit) | killed (unit) |
| n40-implicit-holds-no-device | killed | killed (unit+wrapper) | killed (unit+wrapper) |
| n41-device-keeps-bindings | killed | killed (unit) | killed (unit) |
| n42-held-never-releases | killed | killed (unit+inject) | killed (unit+inject) |
| n43-asm-ps11-six-temps | killed | killed (unit) | killed (unit) |
| n44-asm-vs-c96 | killed | killed (unit) | killed (unit) |
| n45-asm-output-as-source | killed | killed (unit) | killed (unit) |
| n46-asm-dz-before-14 | survived | killed (unit) | killed (unit) |
| n47-asm-sat-twice | killed | killed (unit) | killed (unit) |
| n48-asm-vs-dest-modifier | killed | killed (unit) | killed (unit) |
| n49-asm-x8-before-14 | killed | killed (unit) | killed (unit) |
| n50-levelbytes-depth-wraps | survived | killed (unit) | killed (unit) |
| n53-unlock-unlocked-surface-ok | killed | killed (unit) | killed (unit) |
| n54-cube-unvalidated | killed | killed (unit) | killed (unit) |
| p01-refused-reset-not-notreset | killed | killed (unit+wrapper) | killed (unit+wrapper) |
| p02-reset-keeps-render-target-binding | survived | killed (unit) | killed (unit) |
| p03-moredata-size-not-updated | killed | killed (unit) | killed (unit) |
| p04-backbuffer-index-unchecked | killed | killed (unit) | killed (unit) |
| p05-buffer-lock-at-end-accepted | killed | killed (unit) | killed (unit) |
| p06-cube-requirements-not-square | survived | killed (unit) | killed (unit) |
| p07-load-surface-no-colorkey | killed | killed (unit) | killed (unit) |
| p08-swapchain-not-default-pool | killed | killed (unit) | killed (unit) |
| p09-setlod-not-clamped | survived | killed (unit) | killed (unit) |
| p10-rt-depth-smaller-accepted | survived | killed (unit) | killed (unit) |
| p11-private-get-null-size | survived | killed (unit) | killed (unit) |
| p12-asm-empty-statement-number | survived | killed (unit) | killed (unit) |
| p13-dds-claims-more-levels | survived | killed (unit) | killed (unit) |
| p14-tga-idlength-ignored | survived | killed (unit) | killed (unit) |
| p15-getfrontbuffer-smaller-dest | killed | killed (unit) | killed (unit) |
| p16-updatetexture-fewer-source-levels | survived | survives (documented: equivalent) | survives (documented: equivalent) |
| p17-createdevice-two-vp-modes | killed | killed (unit) | killed (unit) |
| p18-implicit-release-destroys | killed | killed (unit+wrapper) | killed (unit+wrapper) |
| b34b-1-registration-kept | - | killed (inject) | killed (inject) |
| b34b-1-parent-first | - | killed (inject) | killed (inject) |
| b34b-2-vb-handle-leaked | - | killed (unit+composite+wrapper+inject) | killed (unit+composite+wrapper+inject) |
| b34b-2-storage-handle-leaked | - | killed (unit+wrapper+inject) | killed (unit+wrapper+inject) |
| b34b-2-transform-unguarded | - | killed (inject) | killed (inject) |
| b34b-2-shader-invalidcall | - | killed (inject) | killed (inject) |
| b34b-2-shader-leaked | - | killed (inject) | killed (inject) |
| b34b-2-parts-unguarded | - | killed (inject) | killed (inject) |
| b34b-2-assemble-unguarded | - | killed (inject) | killed (inject) |
| b34b-2-reset-depth-unguarded | - | killed (inject) | killed (inject) |
| b34b-4-release-before-erase | - | killed (unit) | killed (unit) |
| b34b-4-clear-in-place | - | survives (documented) | survives (documented) |
| b34b-5-fourcc-cast | - | killed (unit) | n/a (sanitizer only) |
| b34b-6-texaddress-class | - | killed (unit) | killed (unit) |
| b34b-6-texaddress-order | - | killed (unit) | killed (unit) |
| b34b-6-14-arith-t | - | killed (unit) | killed (unit) |
| b34b-6-texld-class | - | killed (unit) | killed (unit) |
| b34b-6-empty-mask | - | killed (unit) | killed (unit) |
| b34b-6-phase2 | - | killed (unit) | killed (unit) |
| b34b-6-selectors-refused | - | killed (unit) | killed (unit) |
| b34b-6-c-brackets | - | killed (unit) | killed (unit) |
| b34b-7-no-cap | - | killed (unit) | killed (unit) |
| b34b-7-no-share | - | killed (unit) | killed (unit) |
| b34b-7-no-override | - | killed (unit) | killed (unit) |
| b34b-3-cube-max | - | killed (unit) | killed (unit) |
| b34b-3-file-size-unchecked | - | killed (unit) | killed (unit) |

### The retail shaders

The 18 compiled shaders of the archives (Zero Hour's `ShadersZH.big`: 8;
Generals' `shaders.big`: 10) and the repository's 24 sources: all 18 pass
the shim's token parse; 17 of the sources with a compiled counterpart
assemble, after a small preprocessor (`#define`, `#ifdef`, each variant
tried), to the retail tokens word for word (`wave.pso` with
`DO_WATER_ALPHA_TEXTURE` undefined); `Trees.nvv` uses relative addressing
(`c[a0.x + 8]`, not accepted) and is not compared. This also confirms, from
Microsoft's own tool's output, the replicate-last rule for short swizzles
the ps.1.4 selectors follow.

### The budget

What the policy means for the retail data (the footprint tests, this
host): every texture of Zero Hour's archives at once (8377 MiB) needs
16.4 GiB available, Generals' (6278 MiB) 12.3 GiB; this host had about
10.3 GiB available while the tests ran: a 5.2 GiB budget, a subset of the
textures at once (the engine frees unused textures and retries on
`D3DERR_OUTOFVIDEOMEMORY`; not driven through the real `DX8Wrapper` yet).
Not counted by the footprint tests (the review's figures): power-of-two
rounding (+172 MiB) and 189 localized and map textures (+586 MiB).

### The OpenAL test under load

`native_openal_audio_threads` 50 times in a row (`ctest --repeat
until-fail:50`) in the Clang ASan tree with the test and 32 busy loops
confined to CPUs 0-15 (load average 45-66): 50 passed. Not reproduced:
the original failure (the old test passed under the same load, and with
the test's other threads in SCHED_IDLE beside duty-cycled busy loops;
CFS still serviced the refill thread within about 25 ms).

### Windows text

Only `Core/Libraries/Source/RenderBackend/D3D8Shim` (which `D3D8Shim.cmake`
keeps from `WIN32`), Tests/Native and docs changed; the only CMake change is
in `Tests/Native/d3d8_shim.cmake`, inside the shim's target. MinGW i686
`-E -P` of all 2035 units of a debug tree (build/b23-mingw) and a release
tree (build/b14-mingw-rel), both reconfigured and hashed at 2ef93f43c (the
generated files made there, once) and at 669e75c93 in the same trees
(build/s34b-runs/epp): every unit preprocesses, all identical but the two
WinMain units of each tree (same sizes: `__TIME__`); compile_commands.json
identical between the two commits.

### Configurations run

`Tests/Native/ctest_matrix.sh --long` at 707b09a9f in the batch 31 trees of
this checkout, reconfigured and rebuilt (`--target native_tests`; TSan
`native_thread_tests`): build/b31-{asan,clang,rel,tsan} (`linux-amd64-asan`,
`linux-amd64-clang-asan`, `linux-amd64-release`, `linux-amd64-tsan` with
`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON`) and build/b31-default
(`linux-amd64-experimental`, every option off but the foundation tests);
HOME, XDG_* and TMPDIR in build/s34b-runs/home, installs named by
`RTS_RETAIL_*_DIR`, bwrap on. 669e75c93 changes `d3d8_shim.cpp` (the p10
check) and the mutant script after it: the shim's twelve tests and the
footprint tests were rerun at 669e75c93 in the GCC ASan, Clang ASan and
-O2 trees (12 of 12 each), and the whole matrix without `--long` too
(115, 115, 116 of as many).

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 116 of 116 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 116 of 116 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 119 of 119 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 83 of 83 | 0 | 0 |

116 = batch 34's 114 + `native_d3d8_shim_inject` + `native_retail_d3d8_shim_shaders`
(label `retail`); 119 = 117 + the same two. The default tree has neither
(the option off). The default tree's run took 48 minutes, nearly all of it
its Windows replay test. No pin changed.

### Where this batch differs from the review

- Finding 7 asked for 50% of `MemAvailable` within a 1 GiB floor and the
  12 GiB ceiling: done, with `Config::budgetPercent` 0 for a fixed budget
  (tests) and an environment override; the per-resource cap applies to
  textures and surfaces too (their level storage over every face and
  level), though the caps already keep every texture below it.
- Finding 6: the ps.1.4 selectors are encoded replicating their last
  component (`.xyz` x y z z, `.xyw` x y w w), the rule Microsoft's
  assembler applies to vs.1.1's short swizzles (the retail `wave.vso`); not
  checked against Microsoft's ps.1.4 output (no such compiled shader in the
  archives). Which modifier goes with which register in ps.1.4 (`_dw` on
  `t` only) follows the reference as recalled; `_dz` is accepted on `t` and
  `r` sources. The ps.1.0-1.3 write-mask restriction (`.rgba`, `.rgb`, `.a`)
  was not added (not asked; no engine shader would notice).
- Finding 8: the fix is a deterministic handoff in the test; the device's
  pump counter is not exposed (the device is outside this batch's
  directories).
- Two mutants are documented as surviving rather than killed: p16
  (equivalent behind the extents check) and the store's `clear()`
  re-entered (not reachable through the API).
- The review's mutant files under /var/tmp/rv34f are gone from this
  machine; their content is in the script.

### Not done, and what is next

- Not reviewed.
- Not checked: any D3D8 runtime; the budget policy with the real engine on
  a host short of memory; TSan on the shim (no shim test is labelled
  `thread`).
- The next step is unchanged: link the renderer and run the real
  `DX8Wrapper` over the shim (the other branch's stage 2); its merge will
  meet this batch's `Device8.h` / `Objects.h` changes (the implicit
  surfaces as `unique_ptr`, `guarded()`, the budget fields).

## Batch 35: the renderer linked natively; the real DX8Wrapper over the shim (2026-11-18)

Phase 3b stage 2 (renderer-backend-design.md, section 9, "The link of the
renderer", "The real renderer over the shim", "The W3D device layer"): the
47 symbols batch 33 measured are closed, `z_ww3d2` and `g_ww3d2` link
natively over the D3D8 shim, and the retail fire hydrant is drawn by WW3D2
itself (WW3D::Init, Set_Render_Device, WW3DAssetManager through
W3DFileSystem, a scene, a camera, Begin_Render / Render / End_Render,
Present) through the real `DX8Wrapper`, the shim and a recorded software
device, compared with the synthetic render in the same process. On the
side branch `t3/link-ww3d2-native-render` from 2ef93f43c (not merged, not
pushed); HOME, XDG_* and TMPDIR in build/s35-runs/home; the installs were
only read (isolated by bwrap through retail_render.sh).

| Commit | What |
| --- | --- |
| a73925f77 | D3D8Shim: native Win32 window calls (`D3D8Shim/Window.h`), GDI with a built-in bitmap font, an AVI writer |
| e1c2d81a3 | WW3D2Native: WWMath's D3D conversions, `RegistryClass`, `DX8WebBrowser`; `animatedsoundmgr.cpp` compiled natively against empty WWAudio stand-ins |
| a461b5274 | HeadlessDevice: the renderer's globals in an archive member of their own (`HeadlessWW3DGlobals.cpp`) |
| bb0e85cae | `ThreadClass` natively: a lowered priority is a stored hint (the texture loader's -4 aborted) |
| 5e84f00d2 | WWLib `ObjectPoolClass`: objects after the whole block link on 64-bit targets |
| a53c6ef9d | `ddsfile.h`: the 124-byte DDS header on 64-bit targets |
| 5d7bd71bf | the renderer libraries natively with `-fno-strict-aliasing` |
| 8e74b59db | `native_retail_{zh,generals}_ww3d2_render`, `native_d3d8_shim_win32`; new pins |
| 3fcaec3fe | `native_ww3d2_link_{zh,generals}` |
| 756da18e6 | WWLib `Buffer`: the char array deleted, not a `void *` |
| 5ca3a3df3 | debug builds: `sphereobj.cpp` left out, a stand-in sphere loader |
| b533bee90 | the renderer tests under the sanitizers (UBSan suppressions by type, assertions fail them) |
| c8acb21d1 | D3D8Shim: `d3dx8math.h` includes `d3dx8.h`, as the SDK's |
| ff8b8750d | the W3D device layer measured and pinned (`native_d3d8_shim_{z,g}_gameenginedevice`) |
| 606951266 | `d3d8_shim_mutants.py`: the Win32 additions (a `win32` mode) |
| 6598c1a04 | the engine-text fixes keep Windows' line numbering (`#line`) |
| (this commit) | the probe force-includes the shim's `windows.h` for units without a PCH (Clang trees); docs |

### The link closure

Measured as batch 33 did (each `libww3d2.a` linked whole with the shim, the
backend, WWLib, WWMath, WWDebug, the core libraries) and now pinned by
`native_ww3d2_link_{zh,generals}` (`$<LINK_LIBRARY:WHOLE_ARCHIVE>`; the
link is the check): 47 undefined symbols at 2ef93f43c, 0 now, in both
games.

| Group | Symbols | Closed by |
| --- | ---: | --- |
| WWMath's D3D conversions | 3 | `WW3D2Native/WWMathD3D.cpp`: `matrix4.cpp`'s / `matrix3d.cpp`'s `_WIN32`-only bodies, compiled into the renderer natively (their Windows text unchanged) |
| The W3D memory pool | 3 | the game engine's `GameMemory.cpp` (the hydrant test links the engine), WWStub's `wwallocstub.cpp` (the link test) |
| `RegistryClass` | 6 | `WW3D2Native/Registry.cpp`: a process registry with `registry.cpp`'s rules; batch 35 backed it by an INI file (`RTS_REGISTRY_INI`), which the review showed unfaithful and crashing: batch 35b replaced it (`RTS_REGISTRY_FILE`, a format of its own) |
| The excluded units' classes | 6 | `AnimatedSoundMgrClass` (4): `animatedsoundmgr.cpp` itself, natively, against empty `WWAudio/WWAudio.h` / `AudibleSound.h` stand-ins (`-iquote`, that unit only; it uses only `SoundLibraryBridgeClass`); `DX8WebBrowser` (2): `WW3D2Native/DX8WebBrowser.cpp`, no browser (`Initialize` false) |
| Video for Windows | 8 | `D3D8Shim/Source/Vfw.cpp`: an uncompressed AVI writer (FrameGrabClass's failure path frees an uninitialized pointer, so the calls must succeed; natively nothing feeds frames: `WW3D::Update_Movie_Capture` is Windows-only) |
| Window management | 9 | `D3D8Shim/Source/WinUser.cpp` over windows `d3d8shim::createWindow` makes: no non-client area, one monitor of the adapter's mode |
| GDI text and gamma | 12 | `D3D8Shim/Source/WinGdi.cpp`: memory DCs, fonts, 24/32-bit DIB sections; text by a built-in 5 x 9 bitmap font (`BitmapFont.cpp`, written for the port), scaled by whole pixels, binary coverage; `SetDeviceGammaRamp` kept for the platform layer |

The font decision: FreeType is a system library here, not a project
dependency, and its glyphs depend on the font file and the library's
version. stb_truetype *is* available: `cmake/stb.cmake` fetches the pinned
stb repository (TheSuperHackers' fork, for the screenshot writer) in every
build, and it holds `stb_truetype.h` (this paragraph first said it was not
in the tree: corrected in batch 35b). The real constraint is the font file:
the tree ships none, and the image tests need text that is the same on
every platform without one. A built-in bitmap font is deterministic and
needs no file; it is not the game's look (GDI's antialiased Arial). The
real client's step (batch 35b's decision): stb_truetype behind the same GDI
calls over a freely licensed, Arial-metric font shipped as game data
(Liberation Sans, SIL OFL 1.1), with the bitmap font kept for the tests.

### The real renderer over the shim: what it took

The harness (`Tests/Native/ww3d2_render.cpp`, renderer flags; its engine half
`ww3d2_render_engine.cpp` and `retail_render.cpp` built as a library, engine
flags) links `z_ww3d2` / `g_ww3d2`, the shim and the native engine archive.
Getting the first frame found six bugs, each with a check that failed first:

| Found | Cause | Fix (Windows text unchanged) | Check that failed before |
| --- | --- | --- | --- |
| `Set_Render_Device` aborts | `TextureLoader::Init` asks `ThreadClass::Set_Priority(-4)`; the port's native ThreadClass aborted on any nonzero priority | lowered priorities stored, not applied; raising still aborts (`thread.cpp`'s native branch) | `native_thread_services` (new cases) |
| every texture is the magenta "missing texture" | `ddsfile.h`'s `LegacyDDSURFACEDESC2` has DX7's `void *lpSurface`: 8 bytes natively, so the struct exceeds the file's 124-byte header and `DDSFileClass` rejects every `.dds` | a 32-bit slot natively (never used), a `static_assert` on 124 | the harness: "the texture is created from the file's DXT5 data" |
| the light's diffuse colour arrives as zero (the model 0.38x dark) | `DX8Wrapper::Set_Light_Environment` stores a `Vector3` through a reference into a zeroed `D3DLIGHT8`; GCC -O2's type-based aliasing drops it | `-fno-strict-aliasing` on the renderer libraries natively (the MinGW builds pass it too: "type-punning issues with DX8/COM") | the harness: "the D3D light carries the light environment's diffuse colour" (it failed with the flag removed) |
| a crash at exit | WWLib `ObjectPoolClass` places objects one `uint32` after a block's start, where an 8-byte link pointer lives: the first object overlaps it (and every object is misaligned) | objects `sizeof(uint32 *)` in, natively | `native_wwlib_object_pool` (segfaulted) |
| ASan: alloc-dealloc mismatch in every `INIClass::Load` | WWLib `Buffer` deletes its `void *` with `delete []` (GCC emits the scalar delete) | the char array deleted natively | `native_ww3d2_link_*` (`Load_Registry`) in the ASan tree |
| W3DWater's `D3DXAssembleShader` undeclared | the shim's `d3dx8math.h` did not include `d3dx8.h` as the SDK's does | the include, at the end | the device measurement |

(Batch 35b replaced the `#line` edits below by native shadows: the files
are upstream's again; see its section.) The engine-text changes
(`thread.cpp`'s native branch, `mempool.h`, `buff.cpp`, both `ddsfile.h`)
keep the Windows lines under `#ifdef _WIN32` and restore Windows' line
numbering with a `#line` after each `#endif`: the
first Windows comparison showed 878 debug units differing because their
assertions embed `__LINE__` (the release units were identical: `-P`
squeezes the blank lines); `thread.cpp`'s branch keeps its line count.

Harness-level findings (no engine change): WW3D2's static object pools free
their blocks with the global delete during static destruction, so the
harness leaves the engine's memory manager up and clears the critical
section pointers (`headless::Startup`'s are static objects destroyed
first); Generals' `SimpleSceneClass` lights through
`DX8Wrapper::Set_Light(LightClass)`, which takes a directional light's
direction from its spot direction (Zero Hour's light environment uses the
transform's Z axis), so the harness sets both; debug builds of WW3D2 write
`asset_report.txt` into the current directory at shutdown (under bwrap the
test's directory is read-only, so nothing is written).

Found and not fixed (engine text; suppressed by type for the renderer tests
only, `Tests/Native/Data/ubsan_ww3d2.supp`): WWLib's intrusive `List<T>`
casts its sentinel nodes to `T` in `First()` / `Next()` (UBSan vptr: every
`INIClass` walk), and `DX8MeshRendererClass`'s file-scope instance empties
file-scope `DynamicVectorClass` / `MultiListClass` objects already
destroyed (static destruction order in `dx8renderer.cpp`).

### The real path against the synthetic render

`native_retail_{zh,generals}_ww3d2_render` render both ways in one process
(the synthetic render must still give its own pin there) and write
`KEY.diff.txt`. Zero Hour (Generals the same but where stated):

| | Synthetic (`retail_render.cpp`) | Real WW3D2 path |
| --- | --- | --- |
| Draws | 1: indexed triangle list, 26 triangles, 78 vertices, FVF XYZ\|NORMAL\|TEX1, stride 32 | the same |
| Textures | DXT5 32 x 32, the file's 6 levels | WW3D's 128 x 128 A8R8G8B8 missing texture (made at init, unused) and the DXT5 32 x 32 with 4 levels (TextureLoader stops a DXT chain at 4 x 4) |
| Render states differing at the draw | | 6: `FOGEND`, `RANGEFOGENABLE`, `FOGVERTEXMODE` (fog off in both), `AMBIENT` alpha 00 (unused), `NORMALIZENORMALS` 0 (unit normals, identity world), `SPECULARMATERIALSOURCE` (specular off) |
| Stage states differing | | 7: stage 0 `MIPFILTER` POINT (synthetic LINEAR): **the one that changes pixels**; `ALPHAOP` MODULATE (alpha unused: opaque shader), `ALPHAARG2`, `BUMPENVMAT00/11` and stage 1 `BUMPENVLSCALE` 1.0 (DX8Wrapper's defaults; no bump op), stage 1 `TEXCOORDINDEX` 0 (stage disabled) |
| Transforms | view (lookAt), projection | view within 9.5e-7 (W3D's camera inverse), projection identical, world identity set explicitly |
| Lighting | material 1, ambient ff404040, one directional light | material diffuse/ambient 1 from the W3D vertex material, ambient 00404040, light 0 directional (0.85, 0.85, 0.8), direction (-0.3994, 0.4993, -0.7689) (normalized), specular colour 1 with specular off |
| Stream | 48 lines | 128 (Generals 116): DX8Wrapper's default states at device creation (24 RS, 39 TSS lines), its dynamic index buffers, 9 `setTexture` (unbinds), 2 `setViewport`; no `reset` line (the device is created with its parameters) |
| Statistics | 26 submitted, 10 culled, 16 rasterized, 5122 pixels written | identical; 0 invalid, unsupported or refused |
| Image | 4599 model pixels | silhouette identical (IoU 1.0); 1109 pixels differ, by at most 30 per channel (Generals 1119, 45); mean model colour (94.1 86.8 20.2) against (93.9 86.7 20.1) |

A second frame of the same scene with `WW3D::Set_Texture_Filter(TRILINEAR)`
(W3DDisplay sets the filter from GlobalData; the harness leaves WW3D's
default for the pinned frame) equals the synthetic image **exactly**, in
both games: the whole difference is WW3D's default point mip filter. The
real path reaches the software backend with sane commands; no shim or
backend bug showed in the comparison.

New pins (`Tests/Native/Data/render_backend_golden.txt`):
`retail_zh_ww3d2_PMFireHydrt` (image b8ab717e71dc4eb5, stream
1673a19aef97fb4b) and `retail_generals_ww3d2_PMFireHydrt2` (ef5faeaf6a2af481,
86f10c57517c832c): the default-filter frame, which is WW3D's own behaviour.
Checked independently of them, every run: one indexed textured clockwise-
culled depth-tested draw per mesh with its triangles; the texture created
from the file's DXT5 data; nothing refused or unsupported; culling
removes some triangles and the rest rasterize; the clear colour; the
silhouette against the synthetic one (IoU at least 0.95); at least 32
distinct model colours (the texture); at most 3% of the model's pixels
outside the synthetic silhouette; the light's diffuse colour; and the
trilinear frame equal to the synthetic image. The synthetic pins did not
move.

### The DX8Wrapper debug path

In the GCC debug ASan tree (WWDEBUG, `RTS_BUILD_OPTION_DEBUG`) the same
sequence runs with no assertion: `SetStreamSource(1, nullptr, 0)` (batch
34) is accepted, and no `DX8CALL` fails. `sphereobj.cpp`'s pointer-to-int
`WWASSERT` is left out of native debug builds (D3D8Shim.cmake's exclusion
list, debug only) with `WW3D2Native/SphereLoaderDebug.cpp` registering a
sphere loader that refuses sphere prototypes. The renderer tests fail on
"ASSERTION FAILURE" (what WWASSERT and a failing DX8CALL print); one
assertion did fire while writing them, in the test (a reference-counted
`FontCharsClass` destroyed on the stack), and was fixed there. The real-path
pins are the same in the GCC -O2 and GCC debug ASan trees.

### The W3D device layer (measured)

`d3d8_stub_probe.py --shim` compiles each unit of `z_gameenginedevice` /
`g_gameenginedevice` (not built natively) with its own flags and the shim
first; `native_d3d8_shim_{z,g}_gameenginedevice` pin the outcome
(`Data/w3d_device_expected.txt`).

| | Zero Hour | Generals |
| --- | --- | --- |
| At first (the shim as batch 34 left it) | 86 of 103 (W3DDevice 82 of 93) | 86 of 103 |
| Now (GCC release and debug, no-PCH) | **96 of 103** (W3DDevice 92 of 93) | 96 of 103 |

What was cheap and is done: the SDK's `d3dx8math.h` include (W3DWater); the
process heap, `GetLocalTime`, the interlocked pointer exchanges and
`CreateDirectory` inline with Windows' semantics (W3DShaderManager,
W3DScreenshot); `IsIconic` and `GetModuleFileName` defined (W3DDisplay);
a types-only `dinput.h` (W3DGameClient.h includes Win32DIKeyboard.h: five
units); declared only, as link gaps of the device layer that the platform
layer answers: `GetAsyncKeyState` and the VK codes (W3DWaterTracks' debug
keys), `SetCursor` / `GetCursorPos` / `ScreenToClient` (W3DMouse),
`CreateThread` / `CloseHandle` (W3DScreenshot's saving thread). The seven
left, by class: W3DWebBrowser (COM/ATL: no browser natively, as
`dx8webbrowser.cpp`), MilesAudioManager (Miles, DirectSound: the OpenAL
device's), and Win32GameEngine, Win32LocalFileSystem, Win32OSDisplay,
Win32DIKeyboard, Win32Mouse (the Win32 device: the headless / SDL3 / Std
devices' jobs). The plan: build the W3D device units natively as a library
beside the headless device (the browser out, a native `W3DGameClient`
creating the SDL3 keyboard and mouse), then measure its link against the
renderer as this batch did WW3D2's.

### Tests

New (with the option on; Generals ones with `RTS_BUILD_GENERALS`):
`native_ww3d2_link_{zh,generals}`, `native_retail_{zh,generals}_ww3d2_render`
(label `retail`), `native_d3d8_shim_win32`,
`native_d3d8_shim_{z,g}_gameenginedevice`; in every native tree:
`native_wwlib_object_pool`; extended: `native_thread_services` (the
priority rules), `native_d3d8_shim_{z,g}_ww3d2` (unit counts 113 / 112).

Mutation check (`d3d8_shim_mutants.py`, a new `win32` mode, GCC ASan): 26
mutants of the shim's window, GDI, font, AVIFile and WinBase additions, all
killed after one test change (v04, the AVI frame time ignoring the scale,
survived at scale 1); the 62 earlier mutants still killed. Not
mutation-checked: `Registry.cpp`, `WWMathD3D.cpp` (their checks are in
`native_ww3d2_link_*`, which needs the whole renderer per mutant), the
harness.

### Windows text

MinGW i686 `-E -P` of all 2035 units of a debug and a release tree
(build/s35-mingw-{dbg,rel}, Generals on, the generated files made once),
hashed at 2ef93f43c and at 6598c1a04 in the same trees (build/s35-runs/epp):
every unit preprocesses; all identical but the two WinMain units of each
tree (same sizes: `__TIME__`); compile_commands.json identical between the
two commits. Batch 33's rule "new files only" no longer holds: four engine
files changed (above), each Windows-invisible.

### Configurations run

`Tests/Native/ctest_matrix.sh --long` at the final commit's sources (only
documents changed after) in new trees build/s35-{rel,asan,clang,tsan}
(`linux-amd64-release`, `linux-amd64-asan`, `linux-amd64-clang-asan`,
`linux-amd64-tsan` with `-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON`) and build/s35-default
(`linux-amd64-experimental`, every option off but the foundation tests: the
render backend, the shim and their tests off); HOME and XDG_* in
build/s35-runs/home, installs named by `RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC -O2 (`linux-amd64-release`) | 125 of 125 | 0 | 0 |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 122 of 122 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 122 of 122 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 84 of 84 | 0 | 0 |

125 = batch 34's 117 + the eight new tests (`native_ww3d2_link_{zh,generals}`,
`native_retail_{zh,generals}_ww3d2_render`, `native_d3d8_shim_win32`,
`native_d3d8_shim_{z,g}_gameenginedevice`, `native_wwlib_object_pool`); 122 =
114 + the same eight; 84 = 83 + `native_wwlib_object_pool` (the only new
test registered without the option). The Clang tree's first run failed the
two device measurements: its units have no precompiled header (which brings
`<windows.h>`), and the probe now force-includes the shim's `windows.h` for
such units, as D3D8Shim.cmake does for the renderer (rerun: 122 of 122).
The real-path pins are the same in the GCC -O2, GCC debug ASan and Clang
debug ASan trees; no earlier pin moved.

### Not done, and what is next

- Not reviewed.
- Not mutation-checked: `Registry.cpp`, `WWMathD3D.cpp`, the harness (above).
- No D3D8 runtime was run; the real path was compared with the synthetic
  render, not with a Windows capture.
- The game's text: the built-in bitmap font is not GDI's Arial (a TrueType
  rasterizer is the client's step).
- Next: build the W3D device layer natively over the shim and the linked
  renderer (the seven units above out or replaced) and draw a map's
  terrain and objects through W3DDisplay; in parallel, review this batch.

## Batch 35b: the review fixes for batch 35 (2026-11-19)

The batch 35 review (Fable 5.2, Astra partial) found eleven problems; each
fix below has a check that fails on the code before it. Same side branch
(`t3/link-ww3d2-native-render`, on top of 50df9d07f, not pushed); named 35b
so as not to clash with the GL batch's number. HOME, XDG_* and TMPDIR in
build/s35b-runs; the installs only read.

| Commit | What |
| --- | --- |
| a2dd89a11 | `RegistryClass` natively: a backing file of its own (`RTS_REGISTRY_FILE`), atomic, parents, limits; `native_ww3d2_registry` |
| 556e976bb | D3D8Shim AVI writer: reference counts, new files never through a link, the 4 GiB limit |
| e54edba02 | `ThreadClass`: a raised priority is a hint (said once), no abort |
| cb863c912 | `ubsan_ww3d2.supp`: exactly three mangled type names |
| 45a963361 | `d3d8_stub_probe.py`: a compiler killed by a signal retried, then an infrastructure error |
| 81e5eafde | native shadows of engine text (`Core/Libraries/Source/NativeShadow`) instead of the `#line` edits |
| cc486b5bd | `-fno-strict-aliasing` for every native unit |
| af5d2e547 | tests: the harness's printed claims asserted, the GDI / window survivors |
| 9c55d0ad1 | native shadows of `TARGA.h`, `wwmath.h`, `FramGrab.cpp` |
| dac71f355 | `ww3d2_native_mutants.py` (Registry.cpp, WWMathD3D.cpp) |
| (this commit) | docs |

### The findings, the fixes, the checks

| # | Finding | Fix | Failed before |
| --- | --- | --- | --- |
| 1 | An INI with no section crashed at first registry use (`List::First()` of an empty list is its end sentinel, cast to `INISection`): empty, comment-only, directory, non-INI files, `Load_Registry` of an empty file; the backing file rewritten in place after each change | the backing file is no longer INI (2); `Load_Registry` stops at `!Is_Valid()` and reads files of 64 MiB at most; every write is a new file (`mkstemp` beside the target, `fsync`) renamed over the old one | `native_ww3d2_registry`: against the old `Registry.cpp` (its variable renamed) 45 FAIL lines, two phases aborted (signal 6) |
| 2 | The INI backing altered or lost values (';', end spaces, empty strings, >1023 characters, binaries cut, wide characters as '?', keys without values, deletes of the last value), let a value's line breaks make keys, aborted debug builds on long values and duplicates, never had parent keys, loaded quadratically | a versioned line format of its own (below), every field escaped, binaries in hex, keys listed with or without values; a hash per key (linear load); creating a key creates its parents (RegCreateKeyEx), the root always exists; handles on a deleted key reach nothing; RegSetValueEx's limits (names 16383, values 1 MiB, key components 255); a file it cannot read (another format or version, a link, not a regular file, a malformed line) is never written | the same test: each lifetime a process of its own (write, read, delete, read): every value back exactly, 200 000 values in one key load in 1.7 s under ASan |
| 3 | `-fno-strict-aliasing` on the renderer only | every native unit (`cmake/compilers.cmake`, not WIN32) | `native_strict_aliasing_flags` (compile_commands.json): 364 of 2394 units with the flag in a tree configured before |
| 4 | the `#line` edits make native line numbers wrong and are fragile | native shadows: the four files upstream's again (below) | `native_shadow_sources`; `native_wwlib_object_pool` with the shadow's patch made a no-op |
| 5 | UBSan suppressions as substrings ('Node', 'VectorClass') | `11GenericNode`, `21GenericMultiListClass`, `11VectorClassI7Vector3E` | each removed alone fails the GCC ASan renderer tests |
| 6 | AVI writer: use after free when the file is released first; `fopen("wb")` follows links and truncates; 32-bit offsets unchecked | reference-counted file and stream; `O_CREAT|O_EXCL|O_NOFOLLOW` after removing a file or link at the name (a directory refused); a frame past 4 GiB - 1 refused, the file left valid | `native_d3d8_shim_win32`: six FAIL lines (-O2), a heap-use-after-free (ASan) |
| 7 | surviving mutants (Registry, window, font / GDI), printed-only claims, dead code, a clock-dependent check, RGB-only "exactly" | tests and two mutant scripts (below); the harness asserts the statistics and the 13 differing states; `GetLocalTime` against the C library's local time; the trilinear frame compared in alpha too | the mutants, and the alpha comparison: the trilinear frame is equal in RGB everywhere and in alpha on the model; the background's alpha differs (WW3D clears it to 0, the synthetic render to 255): batch 35's "exactly" held for RGB only |
| 8 | the next 64-bit bugs: (a) `TARGA.h`'s footer and extension 34 / 511 bytes natively (26 / 495 in a file), every `.tga` refused; (b) `FrameGrabClass::ConvertFrame` indexes 32-bit pixels as `long`; (c) `WWMath::Is_Valid_Float` / `Is_Valid_Double` read through `unsigned long *` | native shadows: `int` fields (static_asserts 18 / 26 / 495); 32-bit pixels and rows 0 to height - 1 (the Windows text writes rows 1 to height, one row past its bitmap, on every platform); the value's own bytes | `native_wwlib_64bit` (sizes 34 / 511, every Targa load refused; an ASan stack-buffer-overflow in `Is_Valid_Float`); `native_ww3d2_link_*` (ASan heap-buffer-overflow in `ConvertFrame`); `native_retail_*_ww3d2_render` (retail `.tga` textures through Targa: error -1, and the missing texture from WW3D's loader) |
| 9 | raising a thread priority aborted natively | stored, said once on stderr | `native_thread_services`: exit 17 |
| 10 | docs: stb_truetype "not in the tree"; "five 64-bit bugs"; the registry text | corrected (below, and in the batch 35 section, the design document, the handoff) | |
| 11 | the device probe counted a compiler killed by a signal as a unit that does not compile | the unit compiled again up to 3 times, then an infrastructure error naming it; units counted once each by path | `native_d3d8_stub_probe_signals` (a launcher that SIGKILLs the compiler): the old probe said "does not compile" |

The registry's file (documented in `Registry.cpp`): a header line `RTS
native registry 1`, then `K <path>` per key in increasing order of the
lowercase path, `D <name> <8 hex>`, `S <name> <string>`, `B <name> <hex>`
for its values; in every field a character from '!' to '~' other than '%'
is itself, any other code up to 0xff is `%XX`, a wide character above 0xff
`%uXXXXXXXX`. A zero-length file is an empty registry. `Save_Registry` /
`Load_Registry` keep `registry.cpp`'s INI (the format other tools read):
`Save_Registry` writes only what `Load_Registry` reads back unchanged and
names on stderr what it leaves out; `Load_Registry` reads files with
INIClass as Windows does (a duplicated entry still asserts in a debug
build, as on Windows). Writing the whole registry after every change is
linear in its size per change: right for the handful of values the engine
keeps. `RTS_REGISTRY_INI` is gone (nothing set it).

### Native shadows (finding 4)

The alternative the review proposed, evaluated: a shadow directory first on
the include path cannot win by include guards here, because all four files
use `#pragma once` (per file, not per macro) and a quoted include looks in
the includer's own directory first (`SLNODE.h`'s `#include "mempool.h"`
finds WWLib's). What works: generate, at configure time, the patched file
*and* the closure of same-directory files that include a shadowed file by
bare name (copied unchanged but for their includes of the directory's other
files, which name the originals by absolute path), then put each shadow
directory just before its original on every target that has it, and swap
the `.cpp` files in the targets' sources. Closures: `mempool.h` and
`buff.cpp` bring `SLNODE.h`, `SLIST.h`, `multilist.h`, `slnode.cpp`,
`multilist.cpp`; `TARGA.h` brings `TARGA.cpp`, `tgatodxt.cpp`; `ddsfile.h`
brings `ddsfile.cpp` (each game); `wwmath.h` brings 68 of WWMath's files
(of its 78 sources and headers; nearly every unit includes it by bare
name): generated, so no hand
duplication. The duplication is the patches: 11 small text pairs and 3 appended lines in
`Core/Libraries/Source/NativeShadow/patches`, each line for line (native
line numbers are the originals').

Drift: configure fails when a patch's text does not occur as declared;
`native_shadow_sources` fails when a patched original's SHA-256 differs from
the one recorded (`Tests/Native/Data/native_shadow.txt`), and when any object
of the tree depends on an original that has a shadow (Ninja's dependency
log). Shown to bite: a changed hash; the WWVegas include mapping removed
(an object reported against `mempool.h`); and once by accident: adding the
WWMath shadows left 1484 objects compiled against the original `wwmath.h`
(a shadow newly appearing earlier on the include path is no change Ninja
sees), so the shadow set's hash is now a compile definition
(`RTS_NATIVE_SHADOWS`), and any change of the set compiles everything again.

Upstream identity: `git diff origin/main` is empty for `buff.cpp`,
`mempool.h`, both `ddsfile.h`, `TARGA.h` and `FramGrab.cpp`; `wwmath.h`
carries earlier port changes (142 lines, unchanged by this batch);
`thread.cpp`'s change is inside its native-only branch with that branch's
line count. Windows: MinGW i686 `-E -P` of all 2035 units of a debug and a
release tree (build/s35-mingw-{dbg,rel}, Generals on, the generated files
as batch 35 made them), hashed at the branch tip before this batch
(50df9d07f) and after the last code commit (dac71f355), in build/s35b-runs/
epp: every unit preprocesses; all identical but the two WinMain units of
each tree (same sizes: `__TIME__`); the same against batch 35's hashes of
2ef93f43c; both trees' compile_commands.json unchanged by a reconfigure
(the shadows and the aliasing flag are native-only CMake).

Keyed on the build (not on `_WIN32`): a 64-bit Windows build would compile
the originals and keep these bugs, and so would the `#line` edits' `_WIN32`
keys; none is configured (`cmake/mingw.cmake` refuses x86_64; MSVC presets
are 32-bit).

### -fno-strict-aliasing everywhere (finding 3)

The CRC pins did not move: with the flag on every native unit (and the
shadows), the GCC -O2 tree's whole `--long` matrix passed but for the two
renderer tests' alpha check (finding 7, then corrected): the CRC oracle,
the word dumps, the retail init / skirmish / replay tests and both games'
Windows replays (`native_retail_{zh,generals}_windows_replays`, 420 s and
170 s). The matrix below repeats it in every tree.

### Item 8's sweep

`long`-typed file or structure fields and `(long *)` / `(unsigned long *)`
casts of pointers to floats or pixels in WWLib, WW3D2 (both games), WWMath,
W3DDevice and GameEngineDevice: beyond the three fixed, the casts are in
Windows-only units (`Except.cpp`, `registry.cpp`, `dx8webbrowser.cpp`); the
`long` fields hold in-process values (`bfiofile.h`'s positions, WWLib
`CRCEngine`'s running value, `ww3d.h`'s statistics, `FrameGrabClass`'s
counter, `texturethumbnail.h`'s date, written nowhere) or are copied
element by element into 32-bit vertex colours (`render2d.h`); `RandomClass`'s
`unsigned long` seed yields the same bits 16-30 at 64 bits. Not 64-bit but
found on the way (upstream, Windows the same, left): `RawFileClass::Raw_Seek`
returns `fseek`'s 0 rather than the position, so `Targa::Save` writes the
extension's offset as 0; `FrameGrabClass::ConvertFrame` writes one row past
its bitmap on Windows.

### Mutation runs (GCC ASan)

| Script | Mutants | Before (batch 35's tests, per the review) | Now |
| --- | ---: | --- | --- |
| `ww3d2_native_mutants.py` (new): Registry.cpp | 20 | 9 survivors (the review's kinds r01-r09); the rest are batch 35b code | 20 killed (one survivor in the first run, b04 the file read through a link: a check added) |
| `ww3d2_native_mutants.py`: WWMathD3D.cpp | 4 | not mutation-checked | 4 killed |
| `d3d8_shim_mutants.py`, win32 mode | 37 | 26 killed, the review's 8 window / font / GDI kinds survived | 37 killed (the 26, the 8, the 3 AVI fixes reverted alone) |

The other modes' 62 mutants (unit, composite, wrapper) were not rerun: their
tests and the shim's D3D8 units did not change.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` at dac71f355's sources (only
documents changed after) in batch 35's trees, reconfigured and rebuilt
(build/s35-{rel,asan,clang,tsan,default}, the same options; no new tree);
HOME, XDG_* and TMPDIR in build/s35b-runs, installs named by
`RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC -O2 (`linux-amd64-release`) | 130 of 130 | 0 | 0 |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 127 of 127 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 127 of 127 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 87 of 87 | 0 | 0 |

130 = batch 35's 125 + `native_ww3d2_registry`, `native_d3d8_stub_probe_signals`,
`native_shadow_sources`, `native_strict_aliasing_flags`, `native_wwlib_64bit`;
127 = 122 + the same five; 87 = 84 + the three registered without the render
backend (`native_shadow_sources`, `native_strict_aliasing_flags`,
`native_wwlib_64bit`). The CRC pins and the real-path image and stream pins
are unchanged in every tree. The unoptimized default tree's Zero Hour
Windows replays took 2439 s. No compiler was killed by a signal in these
runs (the probe would have said so).

### Not done, and what is next

- Not reviewed.
- The device probe's ASan signal death was not reproduced; the retry is
  checked with a launcher that kills the compiler.
- `Load_Registry` of a hostile INI still asserts in debug builds on
  duplicated entries (INIClass, as on Windows); the engine never calls it.
- The real client's text: stb_truetype over Liberation Sans (decided, not
  done).
- Next, as batch 35 said: the W3D device layer natively over the shim.

## Batches 35 and 35b merged after 34b (2026-11-19)

Batch 34b (the shim's review fixes, on this branch) and batches 35/35b
(the renderer linked natively, on `t3/link-ww3d2-native-render` from
2ef93f43c) were written in parallel from the same base; 35/35b were
merged into this branch after 34b (`git merge --no-ff`, 28 commits). The
numbers stay as they were: 34b, then 35 and 35b, then this merge. Batch 36
(the OpenGL backend, `t3/opengl-render-backend`) is not merged yet and
will follow as its own record. HOME, XDG_* and TMPDIR in build/s35m-runs;
the installs only read.

| Commit | What |
| --- | --- |
| 99e6badc2 | the merge |
| 5051791bc | tests: the real renderer's device gets the shim's budget policy; `native_retail_zh_ww3d2_render_floor` |
| 014af0b79 | `ww3d2_native_mutants.py --check`; its default tree build/b31-asan |
| ff6666c9b | D3D8Shim's Win32 calls: no exception leaves them; seven `native_d3d8_shim_inject` scenarios |
| 1d880e83a | the design document |
| (this commit) | docs |

### The merge

Code merged cleanly but for `Tests/Native/tools/d3d8_shim_mutants.py`:
34b added the `inject` mode (and `alloc_inject.cpp` to the test's build)
and the `Budget.h` / `Objects.h` paths, 35 the `win32` mode (the
`d3d8_shim_win32.cpp` program) and the Win32 units' paths; resolved with
all five modes run per mutant and five result columns, the table of both
sides kept (195 mutants, `--check`: every pattern as the table says).
`Tests/Native/d3d8_shim.cmake` and `retail_render.cpp` merged without a
conflict (34b's inject and shader tests and footprint policy beside 35's
Win32 test, probes and the renderer as a library). Documents: the design
document's status line and section 10 (35b, 35, then 34b, newest first),
these records (34b, then 35, then 35b), the handoff's header.

### The interactions, checked

| Where the two sides meet | Found | Done |
| --- | --- | --- |
| Test and target names | none collide: configure is clean, 34b's two tests and 35/35b's thirteen all registered | nothing |
| 34b's `Device8.h` / `Objects.h` (implicit surfaces in `unique_ptr`, `guarded()`, the budget fields) against WW3D2Native and the new shim units | no new unit uses `Device8`'s internals; `WinUser.cpp` reads `Config` only for the modes; the real `DX8Wrapper` over 34b's device draws both hydrants to the unchanged pins | nothing |
| 34b's rule that no exception leaves the shim's API, against 35's Win32 calls | it did not hold: a failed allocation threw out of `createWindow`, `CreateFontA`, `CreateCompatibleDC`, `GetDC`, `CreateDIBSection` (after handing out its bits) and every AVIFile call, the finishing release included (the file leaked) | fixed (ff6666c9b); seven injection scenarios, all seven failing before the fix (exceptions out of the calls) |
| The allocation-failure harness against the real `DX8Wrapper` path | the harness replaces operator new in one executable; the engine-linked renderer tests do not link it (the engine has its own allocator) | nothing; the out-of-memory path of the real wrapper was driven through the budget instead (below) |
| 34b's budget policy against the hydrant test | `ww3d2_render.cpp`'s factory gave its device `Config::softwareBudget`, 34b's ceiling (12 GiB whatever the host), not the policy's budget | the policy's budget (`softwareBudgetNow`), printed and checked against `RTS_D3D8_SHIM_BUDGET_MIB` when set; a second Zero Hour run at the 1 GiB floor |
| Shadow sources against files 34b touched | 34b touched no engine file; `native_shadow_sources` passes in every tree | nothing |
| `ww3d2_native_mutants.py` | no `--check` (the brief asked for one), and its default tree was the stage-2 worktree's | `--check` added (a broken pattern and a repeated name shown to fail it); default build/b31-asan |

The budget on this host: 50% of about 52 GiB available, so the 12 GiB
ceiling, as before the change; the floor run gets 1024 MiB. Driven by hand
with `RTS_D3D8_SHIM_BUDGET_MIB` (GCC ASan tree, Zero Hour): 1024, 64 and 4
MiB give the pinned frame; at 1 MiB the real `_Create_DX8_Texture` gets
`D3DERR_OUTOFVIDEOMEMORY` for a 64 x 64 texture, frees unused textures,
retries, gets it again and ends in `DX8_ErrorCode`'s assertion
(`dx8wrapper.cpp:210`): the retry helps only when unused textures hold the
budget, and a second refusal is fatal in a debug build, as on Windows. Not
pinned by a test.

### Windows text

`Tests/Native/tools/windows_epp_hash.py` over all 2035 units of
build/b23-mingw (debug) and build/b14-mingw-rel at 336f51e23 and at the
merge (99e6badc2), and again at ff6666c9b: identical but the two WinMain
units (`__TIME__`, the same lengths); both trees' compile_commands.json
identical to 336f51e23's (`build/s35m-runs/epp`). Native-only by
construction since the merge: `NativeShadow.cmake` is included only when
not WIN32, and the shim's units are not in a Windows build.

### The mutation scripts

`d3d8_shim_mutants.py --check`: 195 mutants, 0 patterns wrong (34b's 158 +
35's 26 win32 + 35b's 11), after the merge and after ff6666c9b (whose AVI
writer changes keep every pattern). `ww3d2_native_mutants.py --check`: 24
mutants, 0 wrong. Run end to end on the merged
code (GCC ASan): `d3d8_shim_mutants.py --only` the 37 mutants expected in
the `win32` mode (the code ff6666c9b changed) and three of 34b's `inject`
mutants, the unmutated copy passing all five modes: 40 of 40 as expected;
`ww3d2_native_mutants.py` whole (build/b31-asan): 24 mutants, 0
unexpected. The other 155 shim mutants were not rerun (their code did not
change in the merge; their patterns are checked).

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` at 1d880e83a (only documents
changed after) in the batch 31 trees of this checkout, reconfigured and
rebuilt (`--target native_tests`; TSan `native_thread_tests`; every unit
recompiled once, for 35b's `-fno-strict-aliasing`): build/b31-{asan,clang,
rel,tsan} with Generals, SDL3, OpenAL, the foundation tests and the render
backend on, build/b31-default with the options off; no new tree. HOME,
XDG_* and TMPDIR in build/s35m-runs/home, installs named by
`RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | 130 of 130 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | 130 of 130 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | 133 of 133 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | 6 of 6 | 0 | 0 |
| Default options (render backend, devices and Generals off) | 87 of 87 | 0 | 0 |

130 = batch 34b's 116 + batch 35/35b's 13 (`native_d3d8_shim_win32`,
`native_ww3d2_link_{zh,generals}`, `native_retail_{zh,generals}_ww3d2_render`,
`native_d3d8_shim_{z,g}_gameenginedevice`, `native_ww3d2_registry`,
`native_d3d8_stub_probe_signals`, `native_shadow_sources`,
`native_strict_aliasing_flags`, `native_wwlib_64bit`,
`native_wwlib_object_pool`) + `native_retail_zh_ww3d2_render_floor`; 133 =
119 + the same 14; 87 = 83 + the four registered without the render backend
(`native_shadow_sources`, `native_strict_aliasing_flags`,
`native_wwlib_64bit`, `native_wwlib_object_pool`). The CRC pins hold
(`retail_crc_pins.sh` inside the Windows replay tests: frames 0, 100 and
200 of every replay in the -O2 tree, both games, and the default tree, Zero
Hour; the observed files equal the committed ones), as do the image and
stream pins (the synthetic and the real-path hydrants) in every tree. The
hydrant's device got 12288 MiB in every default run (about 52 GiB
available) and 1024 MiB in the floor runs. The unoptimized default tree's
Zero Hour Windows replays took 2428 s; the -O2 tree's 338 s.

### Not done, and what is next

- Not reviewed: batch 34b, batch 35b and this merge.
- No test drives the engine's free-and-retry on `D3DERR_OUTOFVIDEOMEMORY`
  through the real `DX8Wrapper` (by hand only, above).
- The shim's whole mutation run (195 mutants) was not rerun; 40 were.
- Batch 36 (the OpenGL backend) merges next; then, as batch 35 said, the
  W3D device layer natively over the shim.

## Batch 36: the OpenGL 3.3 core backend, phase 3c (2026-11-18)

`rb::Device` on OpenGL 3.3 core through SDL3 (renderer-backend-design.md,
section 11, is the full account: contexts on this machine, how it works,
the tests and the image statistics, where the design was wrong, the next
step). On the branch `t3/opengl-render-backend` from 195da1226 (the tip of
`port/64bit-review-fixes` then, with batch 35's shim commits
7430c853b..195da1226, recorded separately); new files under
`Core/Libraries/Source/RenderBackend/GL`, `Include/RenderBackend/GL.h`,
`RenderBackend.cmake`'s include of `GL/GL.cmake`, Tests/Native and docs.
The new option `RTS_BUILD_RENDER_BACKEND_GL` is off by default and needs
`RTS_BUILD_RENDER_BACKEND` and SDL3. HOME, XDG_* and TMPDIR in
build/b36-runs/home for every run; the installs were only read. Commits
f6d8ec66d..c8f26018d and the docs commits.

### Results

- **GL contexts here** (nothing installed): SDL's offscreen driver over EGL
  gives GL 3.3 core contexts on NVIDIA (RTX 3090, 615.78.08), radeonsi (Mesa
  26.2.5), llvmpipe (LLVM 23.1.3) and softpipe; SDL's dummy driver has no GL.
  The tests use llvmpipe and exit 77 without a context.
- **Coverage:** every `rb::Device` method, with the software device's
  decisions for every argument (the same refusals, handles, defaults, lock
  rules and budget charges); the fixed-function pipeline in generated GLSL
  (section 4's rows: FVF fetch with XYZRHW, D3D8 lighting with all three
  light types, specular and material sources, TCI generation and texture
  transforms, PROJECTED, the 8-stage combiner with all 26 operations,
  TEMP and bump mapping, vertex and table fog in three modes and range fog,
  the alpha test, ZBIAS) and GL state for blending (13 factors, 5
  operations), depth, stencil, culling, clip planes, the D3D viewport and
  depth range, colour write masks; textures of every format (DXT through
  S3TC or decoded), cube and volume maps, all address modes, mipmaps with
  the software device's analytic level of detail; render targets of all
  seven formats in their own bits, depth-stencil surfaces, `readPixels`,
  copies, locks valid across frames and threads, dynamic buffers with
  DISCARD / NOOVERWRITE; `present()` into a window of the caller's. Beyond
  the software device: points with size, scale and sprites, lines,
  wireframe and point fill. Not emulated, counted as the software device
  counts them: vertex and pixel shaders, vertex blending, WRAPn, cubic
  filters.
- **Image differences against the software device** (llvmpipe): identical
  in the flat scenes (the software test's cases, fog modes, cube and volume
  maps, bump mapping, every texture format, DXT decoded); one 8-bit step in
  the lit, filtered and blended ones (blending in 8 bits, fixed-point filter
  weights, GLSL `pow`); one step of a 16-bit target's own precision in
  16-bit targets (llvmpipe truncates when packing); the composite 648 of
  9216 pixels, 607 by 1, 1 by 2 and 40 at texel-boundary ties of its
  point-sampled ring. The table with each scene's tolerance and reason is in
  section 11. The composite's recorded command stream equals the software
  device's (96 lines, readPixels digests aside).
- **Findings** (section 11): with `ARB_clip_control`'s upper-left origin,
  Mesa's rasterizer gives top-edge pixel centres away (so clip control is
  used for the 0..1 depth range only and the programs flip y); the software
  device's 1/16-pixel snap and analytic LOD had to be reproduced in the
  programs to bring edges and far mip levels to it (1151 differing composite
  pixels before, 648 after); SDL's offscreen EGL setup is refused after 188
  load cycles in one process; Mesa validates the draw framebuffer in
  `glReadPixels`; the software device adds `MAXMIPLEVEL` to the computed
  level where D3D8 documents a clamp (left as it is, GL follows it).

### Tests

Four new ctests with the option on (Tests/Native/render_backend_gl.cmake,
d3d8_shim.cmake):
`native_render_backend_gl` (498 checks: the differential scenes in both GL
conventions, the composite's stream, GL-only features, 12 x 1500 lockstep
calls, the cross-thread lock, the window), `native_render_backend_gl_threads`
(label `thread`: the cross-thread lock alone, for the TSan tree) and
`native_render_backend_gl_long` (label `long`: 100 x 3000 lockstep calls)
and `native_d3d8_shim_composite_gl` (the composite as D3D8 calls through the
shim onto a GL device: the software run's backend calls, the image within
tolerance). LeakSanitizer suppressions for the GL stack's own allocations
(Mesa, LLVM, glvnd, EGL, SDL: Data/render_backend_gl.lsan.supp; the tests
hold SDL's GL library so that Mesa is still loaded, and nameable, when
LeakSanitizer looks) and ThreadSanitizer suppressions for llvmpipe's and
LLVM's own synchronization (Data/render_backend_gl.tsan.supp: without
them TSan reported pthread_mutex_destroy / pthread_cond_destroy of
llvmpipe's fences racing with its rasterizer threads in 7 of 20 runs of the
`thread` test, then an LLVM JIT lock-order inversion; with them 20 of 20
clean, and a mutant writing the locked texels from the main thread while
the writer thread writes them is still reported, in the test's own frame). The software device's
`native_render_backend` is unchanged (171 checks, the pins): its helpers and
composite scene moved into `render_backend_scenes.h`, shared with the GL
test.

What the checks caught while this was written (each fixed, then the check
passed): the upper-left origin's fill rule (4 pixels of the fill-rule
triangle, 15 of the shading scene, 6 of the culling scene), the 1/16 snap
and the analytic LOD (above), a test bug drawing random arguments per
device, a readPixels of a locked level (undefined; the software device
answers from its decoded cache), a copy carrying rendered pixels into a
compared texture, Mesa's STATIC_DRAW performance warning on lockable
buffers (all buffers are DYNAMIC_DRAW now), the framebuffer validation
above, SDL's EGL limit (found by a segfault in the long run, then ASan:
the test did not check device creation).

### Windows text

Only new files, the default-off option's CMake (`RenderBackend.cmake`'s
include of `GL/GL.cmake`, which returns unless the option is on and fails
on `WIN32`), Tests/Native and docs changed. MinGW i686 `-E -P` of all 2035
units of a debug and a release tree with Generals on (`mingw-w64-i686-debug`,
`mingw-w64-i686`; generated files made, `check_git
core_browserdispatchwin core_browserenginewin`), configured from this
worktree at c8f26018d and from a copy of 195da1226 (`git archive` into
/var/tmp, configured there with the same `gitinfo.cpp`), every unit hashed
with each checkout's source and build directories replaced by placeholders
(`__FILE__` expands to absolute paths; `Tests/Native/tools/windows_epp_hash.py`
over rewritten commands mixed the two checkouts through the precompiled
header, so the comparison script was build/b36-runs/epp/compare.py): all
2035 units of each tree identical but one WinMain unit per tree, by
`__TIME__` (the same size; identical when preprocessed again within one
second); no compile command names Tests/Native or RenderBackend. The trees
were deleted afterwards.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`) in trees made
for this batch, two at a time and deleted after their runs (build/b36-asan,
-rel, -clang, -tsan: `linux-amd64-asan`, `linux-amd64-release`,
`linux-amd64-clang-asan`, `linux-amd64-tsan` with `-DRTS_BUILD_GENERALS=ON
-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON -DRTS_BUILD_RENDER_BACKEND=ON
-DRTS_BUILD_RENDER_BACKEND_GL=ON`; build/b36-default,
`linux-amd64-experimental` with every option off but the foundation tests,
so the render backend and GL off); builds `-j8`; HOME, XDG_* and TMPDIR in
build/b36-runs/home, installs named by `RTS_RETAIL_*_DIR`, bwrap on.

| Configuration | Commit | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| GCC debug ASan+UBSan (`linux-amd64-asan`) | abb8a9be4 | 120 of 120 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH (`linux-amd64-clang-asan`) | abb8a9be4 | 120 of 120 | 0 | 0 |
| GCC -O2 (`linux-amd64-release`) | abb8a9be4 | 123 of 123 | 0 | 0 |
| TSan (`linux-amd64-tsan`), label `thread` | c8f26018d | 7 of 7 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | c8f26018d | 83 of 83 | 0 | 0 |

The trees with the option on have four tests more than without it
(`native_render_backend_gl`, `_threads`, `_long`, `native_d3d8_shim_composite_gl`);
TSan's `thread` label one more (`native_render_backend_gl_threads`).
c8f26018d after abb8a9be4 changes only the GL tests' environment (the TSan
suppression file); the three trees run at abb8a9be4 were not rerun.
The default tree's matrix run was stopped by the session's 30-minute limit
for background commands after 81 of its 83 tests (all passed); the two left,
`native_engine_link_check` and `native_retail_zh_windows_replays` (2566 s,
unoptimized), were run alone afterwards and passed. A configure with
`RTS_BUILD_RENDER_BACKEND_GL=ON` and the backend off fails with "needs
RTS_BUILD_RENDER_BACKEND=ON". The GL tests pass with the same image
statistics at -O1, -O2 and under both ASan builds (llvmpipe is
deterministic run to run); `native_render_backend_gl` takes 1.8 s at -O2,
20 s under GCC ASan; the long lockstep 7 s and 155 s.

### Not done, and what is next

- Not reviewed.
- Not verified: a display (the window path ran under SDL's offscreen
  driver), any Windows or Direct3D 8 run, performance (no GL state cache),
  the hardware drivers' images within the llvmpipe tolerances (they pass the
  GL error checks; 31 and 24 of 478 checks fail on NVIDIA and radeonsi for
  rounding and point placement).
- Next: an SDL3 window and this backend under the real W3DDisplay (the
  shim's factory returning a GL device on the window; section 9's link
  groups first), and before that the shim's wrapper sequence over a GL
  device (the composite already runs there).

## Batch 36b: batch 36 merged after 35/35b; the batch 36 review fixes (2026-11-19)

On the side branch `t3/opengl-render-backend`: `port/64bit-review-fixes`
at c897d0933 (batches 34b, 35 and 35b, and their merge) merged into the
GL branch with `git merge --no-ff`, then the findings of Fable 5.2's and
Astra's reviews of batch 36 fixed, each with a check that fails before
the fix. Not pushed.

### The merge

Only the three documents conflicted (`handoff.md`, `headless-milestone.md`,
`renderer-backend-design.md`); both sides were kept: the batch records in
the order 34b, 35, 35b, their merge, 36, 36b (the "Batch 36 not merged
yet" placeholder of the 35/35b merge dropped for 36's own record); the
design document's section 10 with batch 36's paragraph before the 35/35b
merge's (newest first), section 11 after it; the handoff's batch list and
its step 0 rewritten as one current document (the GL merge done). No
source file conflicted: 36 added files under `RenderBackend/GL`, its
tests and one `include` in `RenderBackend.cmake`; 35/35b touched the shim,
WW3D2 and the test CMake beside them.
The merged tree was built (GCC -O2 and debug ASan+UBSan trees, the GL
option on) and its tests run before anything changed: 133 of 133
non-long tests in the -O2 tree, the GL tests (`native_render_backend_gl`,
`_threads`, `_long`, `native_d3d8_shim_composite_gl`) in both.

### The findings and their fixes

Each with the check that failed before the fix (the new test against the
previous commit's device code, or that code with only a test hook added;
logs in build/b36b-runs while the batch ran):

- **F1 (and Astra #2): `MAXMIPLEVEL` / `SetLOD` were added to the level**,
  in both backends, and the GL device kept them in the texture object's
  `GL_TEXTURE_BASE_LEVEL`, which every stage the texture is bound to
  shares. Decided from Wine's source (wined3d at d66f0c918e on
  gitlab.winehq.org, read only: `sampler_desc_from_sampler_states`,
  `texture_gl_apply_base_level`): the base is `min(max(MAXMIPLEVEL,
  SetLOD), last)`, SetLOD's alone when `MIPFILTER` is `NONE` (Wine ignores
  `MAXMIPLEVEL` then: both backends follow it), and GL measures the level
  from the base: magnified at or below it, else level `max(lod, base)`.
  The software device does that; the GL device per stage in the program
  (a uniform base; the level of detail the program's for every texture
  type, cube and volume maps through the software device's analytic
  derivatives too; a second sampler per stage, units 8-15, where the
  magnification and minification kernels differ; `textureGrad` with the
  sampler's `MIN_LOD` at the base for anisotropic stages); a texture's GL
  base level stays 0. Checks: the 64x64 ladder (64, 32, 16, 8 pixels; every
  mip mode; hand-computed levels) in `native_render_backend` (7 checks
  failed before) and in `native_render_backend_gl` on both backends with
  one texture on two stages, the review's red / green two-stage scene (all
  256 pixels green on GL before), kernels apart, mipmapped cube and volume
  maps (27 checks failed before).
- **F2: `NORMALIZENORMALS` was ignored with lighting off** (GL). Now
  outside the lighting block. `sceneNormalizeAndPower`: a world scale of
  1/4, camera-space normals through a `COUNT2` matrix, lighting on and off,
  normalization on and off (hand-worked columns 7 and 6): GL's unlit
  normalized image failed before. In the image fuzz and the lockstep's
  random states too.
- **F3: the cross-thread lock test could not fail on its bug.** It now
  holds two locked textures (A8R8G8B8, which the driver copies; R5G6B5,
  which the backend decodes) bound over the frames and requires the upload
  counter not to move; the review's mutant (upload while locked) is killed
  (gl_backend_mutants.py `f19`, survived before). The TSan suppressions
  keep only `called_from_lib` for libgallium and libLLVM and LLVM's lock
  order: no `race:` pattern by library (those matched a frame of either
  stack and could hide a race on the backend's memory reached through the
  driver). `native_render_backend_gl_tsan_planted` (TSan trees, label
  `thread`) plants a race on texel storage (a test-only hook decoding a
  level another thread writes) and passes only when TSan reports it under
  the suppressions. The driver's own copies of the backend's memory remain
  invisible to TSan (uninstrumented, or a libc call from it): the counters
  are the check there; the design document no longer says the backend's
  memory "is still checked" without saying how.
- **F4: a `DISCARD` lock of a region of a render target lost the rest.**
  Only a whole-level `DISCARD` skips the read-back. `sceneLocks` (a target
  cleared to 0x123456, a 2x2 `DISCARD` region written, sampled: 60 pixels
  kept; GL 0 before) and the GL-only read-back counter check.
- **F5: draws with a locked index buffer drew GL's stale copy.** D3D8 lets a
  locked buffer be drawn (undefined content; Wine draws the mapped buffer),
  so both backends draw the bytes as they are: GL uploads the outstanding
  locks' ranges first, and with the index buffer locked both backends copy
  the draw's indices once and check and draw that copy (memory-safe even
  with a writer on another thread). Device.h says so. `sceneLocks`: indices
  rewritten under a lock and through a `READONLY` lock, indices for a
  smaller vertex buffer, vertices recoloured under a lock (indexed and not)
  (all failed on GL before).
- **F6: even-sized points were placed by the driver's tie-breaking.**
  Points move 1/32 pixel up-left after the 1/16 snap. testGLOnly's 4x4
  point failed on radeonsi before; passes on radeonsi, NVIDIA and llvmpipe.
- **F7: specular at material power 0** was skipped by both backends;
  Wine's D3D8 lighting has no such exception (its `shininess > 0` is
  ddraw's legacy lighting only). Hand-worked 0x40 at power 0 (failed on
  both before) and 0x2a at power 8.
- **F8 (and Astra #3): program creation's GL names.** A scope object owns
  the shader and program names until the cache entry exists, shaders are
  detached before deletion, the cache entry is made before the program is
  ever current (a deleted program stays alive while current: found by the
  new check), failed programs' draws are counted (`failedProgramDraws`).
  Test-only `injectAllocationFailure` sweeps program creation's five
  allocation points; `testProgramNames` counts names with `glIsProgram` /
  `glIsShader`: before, 10 shaders alive for 5 programs and a program leaked
  at the log and cache points.
- **F9:** minified mipmapped cube and volume maps (623 pixels within
  llvmpipe's trilinear rounding with the analytic level; the scene found
  the cube-clamp difference below); anisotropic stages through
  `textureGrad` with analytic gradients (a scene with the measured
  tolerance, by design); context loss: reset notification asked for,
  `status()` reports a driver reset, `reset()` rebuilds every GL object
  from the CPU storage (test-only `loseContext`); a run with
  `GLDeviceOptions::debug` off (`native_render_backend_gl_release`); 16-bit
  targets held to one step of each channel's own precision; the render
  target scene's second quad and the point-mip variant moved off ties (192
  and 8 software pixels flipped under a 1/1024 and 1/128 nudge before, none
  after).
- **A1: a nested `DISCARD` unlock read the whole buffer** while an outer
  lock was outstanding. Closed locks accumulate a dirty range (and the
  orphaning), uploaded when the last lock closes or a draw reads the buffer
  (Wine: "Delay loading the buffer until everything is unmapped").
  testTransfers (counter: failed before) and the thread test (a worker
  writing the outer range while the inner closes).
- **A4: refused transfers were counted as done.** Uploads and read-backs
  report success; a refused one keeps its dirty flag and fails what needed
  it. Test-only `injectGLError`; testTransfers (texture upload, read-back,
  buffer upload refused: all failed before).
- **A5: the composite's 48 ties were an unrestricted count.** Ties are now
  identified: the software device renders the composite with the ring's
  coordinates nudged by -1/1024, 0, +1/1024 in u and v independently, and a
  pixel beyond the channel bound passes only where an alternative differs
  and GL is within the bound of it (llvmpipe: 40 of 160 tie pixels drawn
  the other way, NVIDIA and radeonsi 0). `testTieRestriction` moves red by
  128 on 7 identical and on 7 tie pixels: both rejected (the review's
  mutant passed before). `native_d3d8_shim_composite_gl` the same way.
- **Found on the way: cube faces clamp.** Wine creates D3D8 cube textures
  with `WINED3DUSAGE_LEGACY_CUBEMAP`, "always set to clamp, regardless of
  the sampler state", without seamless filtering; the software device had
  wrapped a face's bilinear footprint (85 off at face edges). Both clamp;
  a hand check of a face edge under `WRAP` failed on the software device
  before.
- **Found, not done:** Wine notes that native D3D uploads a whole
  non-managed buffer on any write map (applications write outside the
  range they lock); this device uploads the locked ranges. Recorded in the
  design document's section 11.

### Test strength

`Tests/Native/tools/gl_backend_mutants.py` (new; patterned after
d3d8_shim_mutants.py: a fixed list, `--check` validates the patterns
without a build, `--list`, equivalents documented): 137 mutants of
`GLDevice.cpp` and `GLShaderGen.cpp` (the kinds Fable 5.2's 96 mutants left
alive, each 36b fix reverted, the other decisions of the generator and the
device), built and run with ASan+UBSan on llvmpipe, 4 at a time (14
minutes). Before the new scenes (the fixes in, the scenes for the
survivors not yet): 98 killed, 33 survived, 6 equivalent. After: 128
killed, 0 survived, 9 equivalent: `b36b-f6-point-nudge` (llvmpipe places
even points the same either way; radeonsi does not),
`b36b-f5-snapshot-not-drawn` (differs only with a writer racing the draw),
`b36b-cube-wraps` (llvmpipe clamps a cube face whatever the wrap mode),
`g-depth-without-surface`, `g-alphafunc-always-included`,
`g-clear-depth-unclamped` (GL clamps it), `g-texture-lod-unclamped`
(clamped where used), `g-decode-truncates` (every decoded texel is k /
255), `g-split-sampler-mag` (GL's c = 0.5 switch-over, not applied by
llvmpipe). The scenes that killed the survivors: `sceneStateEdges`,
`sceneCurrentAlpha`, `sceneTurnedView`, the GL-only point checks, the
lock cases, the ladder's cube major axis of 2 and the volume's varying w.

The image fuzz (`testImageFuzz`): random scenes image against image, 24
by default, 400 in `native_render_backend_gl_long` (worst 15 of 1024
pixels beyond 8; the first version found its own ties: camera-space
normals with equal y and z, coordinates exactly 1.0). The lockstep's
random states include `NORMALIZENORMALS`, `MAXMIPLEVEL`, `MAGFILTER` and
`MIPMAPLODBIAS`.

### Drivers

`native_render_backend_gl --any-driver` (813 checks) through SDL's
offscreen driver, from the Clang ASan tree (leak detection off for the
hardware drivers' libraries): llvmpipe 813 of 813; NVIDIA (RTX 3090,
615.78.08) 34 failed and radeonsi (Mesa 26.2.5) 16, each a scene's check in
both conventions, every one rounding: one 8-bit step on more pixels than
llvmpipe's tolerances, NVIDIA's hand-worked fog and lighting values 0x7f
for 0x80, one 4-bit step on more 4444 pixels (NVIDIA), two S3TC palette
pixels; none for a GL error, a level of detail, a point's placement (F6:
radeonsi's failed before), a lock or a transfer. All three grant reset
notification. (Batch 36 had 31 and 24 of 478 failing.)

### Windows text

Only Tests/Native, the GL backend's sources, the software device
(`SoftwareDevice.cpp`, `Device.h`: native-only libraries) and docs changed
on top of the merge. MinGW i686 `-E -P` of all 2035 units of a debug and a
release tree with Generals on, configured from this worktree with the
main checkout's cache settings (generated files made, `check_git
core_browserdispatchwin core_browserenginewin`; the base tree's
`gitinfo.cpp` copied in), against the main checkout's own MinGW trees at
c897d0933 (build/b23-mingw, build/b14-mingw-rel there, only read), each
unit's text with its checkout's source and build directories replaced by
placeholders (batch 36's compare.py): debug: 2035 units, 0 differ, 0 failed
or missing; release: 2035, 0 differ, 0 failed or missing (the release
tree first configured without the main tree's `CMAKE_C_FLAGS=-msse2`
differed in the GameSpy C units: the comparison sees a flag).
The two worktree trees were deleted afterwards.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`) in trees made
for this batch, at most two at a time, each deleted after its run
(build/b36b-*): `linux-amd64-asan`, `-release`, `-clang-asan`, `-tsan` with
`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON -DRTS_BUILD_RENDER_BACKEND_GL=ON`; the -O2 tree
again with `RTS_BUILD_RENDER_BACKEND_GL=OFF` (the render backend on); the
default tree (`linux-amd64-experimental`, every option off but the
foundation tests). Builds `-j8`; HOME, XDG_* and TMPDIR in
build/b36b-runs/home; the retail installs named by `RTS_RETAIL_*_DIR` and
only read.

| Configuration | Commit | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | c15c60c1c | 135 of 135 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | c15c60c1c | 135 of 135 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | c15c60c1c | 138 of 138 | 0 | 0 |
| GCC -O2, GL off (render backend on) | c15c60c1c | 133 of 133 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 4cc9246de | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 4cc9246de | 87 of 87 | 0 | 0 |

The GL-on trees have five tests more than with GL off (the four of batch
36 and `native_render_backend_gl_release`); the TSan tree's `thread` label
two more than batch 34b's six (`native_render_backend_gl_threads`,
`native_render_backend_gl_tsan_planted`); the -O2 tree has three the
debug sanitizer trees do not (`native_retail_{zh,generals}_windows_replays`,
`native_retail_zh_crc_words`). c15c60c1c to
4cc9246de changes only `native_thread_tests`' dependencies (the TSan
tree's build) and docs. Also: `native_render_backend_gl_threads` 20 of 20
clean under the narrowed suppressions; the planted race reported (in
`decodeLevel`, against the test's writer thread); the long GL test alone:
1,090,676 lockstep answers per convention, 400 image scenes, 989 checks
(12 s at -O2, 47 s under ASan); `native_render_backend_gl` 10 s under GCC
ASan. The -O2 Windows replays and CRC pins pass in that tree (part of the
138), the default tree's Zero Hour replays in 2559 s for the whole run;
the image, stream and hydrant pins hold in every tree
(`native_render_backend` 179 checks, its composite pin unchanged).

### Not done, and what is next

- Not reviewed: batch 36b.
- Not verified: a display, a Windows or Direct3D 8 run (Wine's source was
  read, never run), a real driver reset (simulated), the hardware drivers'
  images within the llvmpipe tolerances (rounding only, above), performance.
- Not done: whole-buffer uploads for non-managed buffers (above).
- Next: as batch 36 said: an SDL3 window and this backend under the real
  W3DDisplay (the shim's factory returning a GL device), after section 9's
  link groups; the merge of this branch back into `port/64bit-review-fixes`
  once 36b is reviewed.

## Batch 36c: the review fixes for batch 36b (2026-11-19)

On a worktree branched from `port/64bit-review-fixes` at 6f45ee534 (the
OpenGL backend after batch 36b). Fable 5.2's and Astra's reviews of the 36b
fix round found one medium error, five low ones and test gaps; each is fixed
with a check that fails with the fix reverted (gl_backend_mutants.py and
render_backend_mutants.py carry each revert). Only `RenderBackend/`,
`Tests/Native/` and docs changed. Not pushed; written while batch 37 (the
SDL3 window over GL) went on in another worktree, so the GLDevice.cpp
changes are in small commits.

### The findings and their fixes

- **A (Astra P1; Fable 3 and 7): a recovery that failed looked like one
  that succeeded.** `contextUp()` logged a GL error in its own objects and
  returned true: with `glGenBuffers` refused, `reset()` answered true and
  `status()` OK with the user-pointer buffer 0, and the next
  `drawPrimitiveUP` crashed in llvmpipe under ASan (`glGenVertexArrays`
  likewise). Every device object is required now (errors counted from the
  setup's start: the old cumulative count also re-reported an earlier
  error), and a texture, depth surface or buffer GL refuses fails the
  recovery too; a failed recovery deletes what it made and leaves the device
  lost. `reset()` checks its parameters first (a 0x0 reset of a lost device
  had left `status()` OK) and clears the loss only when the whole reset
  succeeded. While lost no GL call is made: draws (counted in the new
  `GLStats::lostDraws`), clears and presents are dropped, creations keep
  their CPU storage, locks and read-backs see what the CPU last held (a draw
  after a failed recovery had been "issued" against a buffer without
  storage). `usesResetNotification()` requires `glGetGraphicsResetStatus`.
  Checks: testContextLoss refuses each of eleven recovery objects in turn
  (reset fails, the device stays lost, two draws dropped with no GL error,
  the next reset draws the first image), the 0x0 reset, a context with
  `glGetGraphicsResetStatus` hidden (test-only `hideEntryPointForTest`).
- **B (Astra P2): a refused user-pointer upload redrew the previous
  vertices.** `drawPrimitiveUP` checks its `glBufferData` as a transfer:
  refused, the draw is abandoned and counted in `transferFailures`, the
  upload not counted. testTransfers, with debug checking on and off
  (`native_render_backend_gl_release`).
- **C (Astra P2, Fable 2): the recovery read outstanding locks.** It handed
  GL every buffer's bytes and every S3TC level's, locked ones included.
  Objects are now made empty (`glBufferData` / `glCompressedTexImage2D`
  with null data; S3TC levels at creation too) and their contents go up
  through the deferred paths (buffers marked for a whole upload through
  `flushBuffer`). The upload counters could not see the old read (it was
  never counted), so the check also searches the context's buffers and
  compressed textures for a marker written through the locks (GL 4.5's
  named reads, which bind nothing): testRecoveryAcrossLocks, part of the
  cross-thread test (`_threads`, TSan), with a buffer range and a DXT1 level
  locked and written by another thread across the reset: no counter moves,
  no GL object holds the marker (both found before), drawn after the
  unlocks.
- **D (Fable 1, medium): anisotropic stages took a level too small for
  magnified pixels with a positive `MIPMAPLODBIAS`.** Their magnified branch
  sampled `textureLod(u_tex, c, u_base)` through the minification sampler,
  which carries the bias for `textureGrad`, and GL adds a sampler's bias to
  an explicit level too (ff404000 for the software device's ff800000 on
  llvmpipe and NVIDIA). `FILTER_ANISOTROPIC` now always comes with
  `FILTER_MAG_SPLIT` (Fable's proposal, verified): magnified pixels go
  through the magnification sampler. `sceneAnisotropicLadder` (exact, both
  conventions): the review's ladder cases (bias +1, 0, -1 under
  `MAXMIPLEVEL` and `SetLOD`), a 2x magnification with mip LINEAR and bias
  0.5 for MAGFILTER LINEAR and ANISOTROPIC, and a 3-level texture with
  `MAXMIPLEVEL` 2 on a quad squashed 8:1 (the driver's anisotropic level
  clamped to the base). The image fuzz picks `ANISOTROPIC` minification on
  a third of its linear 2D and volume stages with a mip filter other than
  POINT, at `MAXANISOTROPY` 1 (an isotropic footprint, so the software
  device's LINEAR stays the reference); its biases were already non-zero.
  The random draw comes after the scene's other choices, so the other
  scenes are unchanged; 400 scenes on llvmpipe: worst 15 of 1024 pixels
  beyond 8, as before. Not on cube maps (`textureGrad`'s level is GL's own
  projection of the direction's derivatives: seed 10 failed) nor with a
  POINT mip filter (the hardware drivers round a level near k + 0.5
  otherwise: default seed 9 failed on NVIDIA and radeonsi).
- **E (Fable 4): a draw into a locked render target** was kept by the
  software device and lost on GL at the unlock. D3D8 leaves it undefined;
  both backends now refuse a draw or a clear while level 0 of the current
  target is locked and count it (`lockedTargetDraws`, appended to both
  stats structs); Device.h says so at `lockTexture`. `sceneLocks` (both
  backends, exact) and the software test.
- **F (Fable 5): the software device's 36b decisions were pinned only by
  the GL test** (off by default). `native_render_backend`'s
  testReferenceDecisions checks the cube-face clamp, specular at power 0
  (0x40; 0x2a at power 8), magnification at the base (SetLOD(1), a 40-pixel
  quad: level 1's checker point-sampled) and the locked target by hand; 184
  checks.
- **G (Fable 6, Astra): seven review mutants survived.** Killed now: x01,
  x02 (the anisotropic scene), x03 (a render target drawn after its last
  read-back reads what the CPU last held after a recovery), x08 (a refused
  upload of the indices' checked copy), x22 (a rectangle clear after its
  target's upload was refused), x13 (`MAXMIPLEVEL` 9 on a 3-level texture
  minified past its last level, `sceneMipKernels`; only the long run's image
  seeds killed it before). The 'draw the checked copy' mutant, listed as
  equivalent in 36b, is timing-dependent: the test-only
  `betweenIndexReadsForTest` hook rewrites the locked indices between the
  check's read and GL's, and GL must draw the checked copy.
- **H (Fable 7): documents.** The design document's check count (now 915),
  the tie self-test (it moves red by 128), the `ProgramKey`'s filter bits;
  the code fix of `usesResetNotification()` is under A.

### Test strength

Mutation runs (ASan, llvmpipe, 4 at a time). The same tables against the
batch 36b test files (`before`) and this batch's (`after`):

| Script | Mutants | Before (6f45ee534's tests) | After |
| --- | --- | --- | --- |
| `gl_backend_mutants.py` | 154 (137 of 36b, the review's six survivors as `r36b-*`, 11 reverts of 36c's fixes as `c36-*`) | 128 killed, 18 survived (the six, `b36b-f5-snapshot-not-drawn`, the eleven), 8 equivalent | 146 killed, 0 survived, 8 equivalent |
| `render_backend_mutants.py` | 37 (5 new: the three 36b reference decisions, the locked target drawn and cleared) | 31 killed, 5 survived (the five), 1 equivalent | 36 killed, 1 equivalent |

The eight GL equivalents are 36b's nine less the reclassified snapshot
mutant; the software one is batch 32's `b32-catch-bad-alloc-only`. Fable's
`x27` (the anisotropic-only magnified branch) has no pattern any more: the
generator lost that branch; `c36-d-aniso-magnified-through-minification`
restores 36b's code instead.

### Drivers

`native_render_backend_gl --any-driver` (915 checks) through SDL's
offscreen driver from the Clang ASan tree (leak detection off): llvmpipe
915 of 915; NVIDIA (RTX 3090, 615.78.08) 34 failed and radeonsi (Mesa
26.2.5) 16, as in batch 36b, the same checks (rounding: the lights' and
fog's hand-worked values, one 8-bit step on more pixels than llvmpipe's
tolerances, one 4-bit step on the 4444 targets on NVIDIA, two S3TC palette
pixels); no new class: none of the new checks (context loss, recovery
across locks, transfers, the anisotropic ladder, the locked target) fails
on either. Before the POINT-mip exclusion above, both failed 4 more (fuzz
seed 9). The 400-scene fuzz on the hardware drivers (not part of 36b's
report): with 36b's test NVIDIA fails seed 59 (a cube map, POINT mips, no
anisotropy), radeonsi none; with 36c's NVIDIA also 149 and 190, radeonsi
149 and 190: anisotropic stages with LINEAR mips, where the driver's own
level of detail on the `textureGrad` path differs from llvmpipe's (the
tolerances are llvmpipe's; anisotropic filtering is the driver's).

### Windows text

Only `Core/Libraries/Source/RenderBackend/`, `Tests/Native/` and `docs/`
differ from 6f45ee534 (`git diff --stat 6f45ee534 HEAD` outside them:
empty); the GL CMake file refuses Windows and the software device is a
native-only library. `Tests/Native/tools/windows_epp_hash.py` over a MinGW
i686 debug and a release tree configured in this worktree with the main
checkout's cache settings (generated files made once: `check_git
core_browserdispatchwin core_browserenginewin`), at HEAD and with
6f45ee534's `RenderBackend/` and `Tests/Native/` checked out in the same
tree (then restored): debug 2035 units, release 2035, none failed to
preprocess; in each only the two WinMain units differ, with equal byte
counts (`__TIME__`). The trees were deleted afterwards.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`) in trees made
for this batch, two at a time, each deleted after its run (build/b36c-*),
with the 36b options (`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON`, GL on unless said); builds `-j8`; HOME,
XDG_* and TMPDIR in build/b36c-runs/home; the retail installs only read.

| Configuration | Commit | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 54b4663fe (GL tests again at 60fad0e60: 5 of 5) | 135 of 135 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 54b4663fe (GL tests again at 60fad0e60: 5 of 5) | 135 of 135 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 60fad0e60 | 138 of 138 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 60fad0e60 | 133 of 133 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 60fad0e60 | 8 of 8 | 0 | 0 |
| Default options (`linux-amd64-experimental`, foundation tests on) | 60fad0e60 | 87 of 87 | 0 | 0 |

54b4663fe to 60fad0e60 changes only render_backend_gl.cpp (the image fuzz's
POINT-mip exclusion). Test counts are 36b's: no ctest was added. Also:
`native_render_backend_gl_threads` 10 of 10 clean under TSan (it now
includes the recovery across locks); the planted race reported; the GL test
915 checks (5 s at -O2), its long run 1091 (13 s at -O2);
`native_render_backend` 184.

### Not done, and what is next

- Not reviewed: batch 36c.
- Not verified: a display, a Windows or Direct3D 8 run, a real driver
  reset (simulated by `loseContext`), the hardware drivers' images within
  the llvmpipe tolerances (rounding, and the anisotropic fuzz scenes'
  levels on NVIDIA and radeonsi: above), performance.
- Not done: whole-buffer uploads for non-managed buffers (36b); the
  software device's index-snapshot mutant (`locked index buffer drawn live`)
  remains equivalent on one thread there (the between-reads hook is the GL
  device's only).
- Next: the merge with batch 37 (the SDL3 window over GL, another worktree:
  GLDevice.cpp is touched by both); then as batch 36b said.

## Batch 37: the engine's rendering path on GL in an SDL3 window (2026-11-19)

On the side branch `t3/engine-gl-window-render`, from
`port/64bit-review-fixes` at 6f45ee534 (batch 36b merged), in parallel
with batch 36c (above, the same base); merged after it (below). The goal: from
"the GL device passes its own tests" to "the real engine's rendering path
drives a GL device in an SDL3 window", step by step, each step with tests
that fail before it. All three steps were done; no design decision blocked
one (the one taken, the SDL3 keyboard and mouse in `W3DGameClient`, was the
handoff's; its alternative is written up in renderer-backend-design.md,
section 12). Not pushed, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| 964e58d04 | Step 1: `render_mirror.h`, `ww3d2_render.cpp --gl`, `native_retail_{zh,generals}_ww3d2_render_gl`, the llvmpipe pins |
| 01441623f | Step 2: `D3D8Shim/GLWindow.h`, `Window.h`'s listener and client size, `native_d3d8_shim_gl_window`, `--window` and `native_retail_zh_ww3d2_render_window` |
| d919b1cc5 | Step 3: the device library over the shim, `W3DGameClient.h`'s native shadow, `W3DNativeGameEngine.cpp`, `WinPlatform.cpp`, `native_w3d_engine`, `native_retail_zh_w3d_frame` |
| 0536bd625 | The native client's unit outside the device library; the device probes count the native exclusions |
| 71ed02dc9 | `WinPlatform.cpp`'s calls tested (a surviving hand mutant); the tie images must differ |
| 70eeee500 | The engine's nothrow `operator new` / `delete` (a native shadow append); the W3D client's sanitizer findings; docs drafts |
| 56fbf2c03 | The W3D client's two Clang float-cast-overflow findings suppressed by function (engine text) |
| 942c55f3a | Docs: this record, the matrix, Windows text, section 12, the handoff |

(Eight commits; the table had six until batch 37b.)

### Step 1: the real DX8Wrapper hydrant frame over GL

`native_retail_{zh,generals}_ww3d2_render_gl`: the hydrant test of batch
35 with the shim's device a mirror (a GL device, the software device under
its own recorder, ten nudged software devices). The software side still
gives both software pins (image and stream) and every batch 35 check; the
GL stream equals it but for `readPixels`' digests; the GL frames are within
2600 pixels, 2 per channel, 0 ties of the software frames (measured: Zero
Hour 2244 and 2341 of the model's 4599 pixels, Generals 1686 and 1841, at
most 2; nothing outside the model); a planted-pixel self-test; the llvmpipe
frame pinned (`retail_zh_ww3d2_gl_PMFireHydrt` 4b74370c991d52c8,
`retail_generals_ww3d2_gl_PMFireHydrt2` 38f4c829ab81b135; the same hash in
the -O2 and ASan trees). Before: the test had no `--gl` (the pins and
checks did not exist; the first run failed on the missing pin, then on a
1-step tolerance it did not meet: the measured differences set it, with
the why per pixel class in the design document's table). Hardware drivers
(not in ctest): NVIDIA 2646 pixels, at most 4, 9 unexplained; radeonsi six
level-boundary pixels up to 54, identified with a 1/256 level-of-detail
nudge; both outside the llvmpipe tolerance, no GL error
(renderer-backend-design.md, section 12).

### Step 2: the shim's SDL3 / OpenGL window

`GLWindow` and `glDeviceFactory` (`rts_d3d8_shim_gl`), the window listener
and client size in the shim's `Window.h`, `WinPlatform.cpp` (the
declared-only Win32 input, cursor-position and thread calls over SDL3 and
POSIX threads). `native_d3d8_shim_gl_window` (44 checks): presenting into
the window, resizes both ways, a reset to the new size, the stretched
windowed present, a lost context recovered, the Win32 calls.
`native_retail_zh_ww3d2_render_window`: the hydrant by WW3D2 into the
window, shown exactly; a lost context recovered by `WW3D::Begin_Render`'s
own `Reset_Device`, the next frame equal to the one before. Found: SDL
3.4's offscreen driver keeps a window's EGL pbuffer at its creation size
(the image of a window resized at run time cannot be checked there).

### Step 3: the W3D device layer natively, a retail map drawn

`z_gameenginedevice` builds natively (95 of 103 units; 8 excluded); its
link with the engine, the renderer, the shim and GL lacked 25 symbols in
six groups, all closed (the design document's table). `native_w3d_engine`,
the headless driver built with `RTS_NATIVE_W3D_CLIENT` (`-win -nologo`,
the GL window before `CreateGameEngine`), and `native_retail_zh_w3d_frame`:
Tournament Desert, 1500 frames, the last frame as a PNG in the run
directory and checked for structure. The first runs found: the frame after
the skirmish's checks is the post-game screen (the capture moved before
them); with the intro on, The Super Hackers' screen is drawn over the
first frames (`-nologo`, as `-headless` implies); after 300 frames (4 s at
-O2) the control bar has not slid in (a timer of real time), after 1500
(15 s) it has. The full list of what the frame lacks (input, cursor,
fonts, audio) is the design document's, section 12.

Each `native_retail_zh_w3d_frame` run leaves its `w3d_frame.png` in its
run directory (build/.../retail_zh_w3d_frame/run-*/); not committed.

### What the sanitizer trees found

The first GCC ASan run failed four tests (the three hydrant GL tests and the
W3D frame); none of them in -O2:

- **The engine's replaced `operator new` set is incomplete.** In sanitizer
  builds the engine replaces `operator new` / `delete` with malloc and free
  (`GameMemoryNull.cpp`), but not the nothrow forms. Mesa's LLVM (loaded in
  the process by the GL backend) allocates with nothrow `new` and frees with
  plain `delete`: under ASan the allocation was ASan's own nothrow `new`, the
  release the engine's `free`, reported as an alloc-dealloc mismatch.
  (Without a sanitizer libstdc++'s nothrow `new` calls the replaced one, so
  the -O2 trees never saw it.) Fixed natively: a native shadow appends the
  four nothrow forms to `GameMemoryNull.cpp` (`patches/gamememorynull.append`;
  Windows text unchanged); the three hydrant tests pass under ASan with it
  and failed without.
- **Mesa unloaded before LeakSanitizer looked**: the W3D client destroys its
  window with the engine, SDL unloads its GL library, and Mesa's
  process-lifetime allocations appear from an "unknown module" the
  suppressions (by library) cannot name: the driver now holds SDL's GL
  library to the end, as the other GL tests do.
- **Three engine-text UBSan findings on the W3D paths** (never run before):
  `TRoadPt`'s implicit copy reading Bool fields `W3DRoadBuffer::addMapObjects`
  leaves unset (an uninitialized bool, 255), `LightEnvironmentClass::
  InputLightStruct`'s implicit assignment reading unset `DiffuseRejected` /
  `m_point` (112, 190), `GadgetListBoxSetListLength`'s `memcpy` from a null
  list of zero rows. Reads of values, the same machine code on Windows;
  suppressed by function for that test only
  (`Tests/Native/Data/ubsan_w3d_client.supp`, each explained), not fixed
  (engine text).
- **Two more in the Clang tree** (Clang's `-fsanitize=undefined` includes
  float-cast-overflow, GCC's does not): `W3DPowerDraw` converts
  `logN(production)` to `Int` with no power production yet (log 0 = -inf:
  INT_MIN on x86, as VC6's `__ftol`; no bar drawn), and
  `W3DParticleSystemManager::doParticles` converts a negative particle angle
  times 255 / 2 pi to `uint8` (x86 keeps the low byte of the int, as VC6).
  Suppressed by function in the same file. The particle one is the only
  finding that could change pixels if a compiler exploited the undefined
  conversion; none was seen to.
- **An MSVC `%hs` in a debug log** (`CountUpTransition::init`, the money
  counter's transition, which only a display runs): ASan's printf
  interceptor warns once; that check is off for the W3D client test.

The debug run's assertions are the retail data's own, the ones the
headless skirmish expects (`kRetailAssertions`): "Failed to find thing
template Tech Center" once a frame (1500) and three "doCommandButton ...
not implemented"; none from the W3D device layer, the renderer or the
shim. The debug ASan run of the W3D frame takes 50 s (15 s at -O2).

### Test strength

Ten hand mutants of the new code, each applied to the source, built
(-O2) and run against the window and hydrant tests, then reverted
(build/s37-runs/mut/run.sh): the window listener not called, the client
size not set, the factory without the window, the mirror's texture copy
and buffer copy dropped, the nudge ignored, the SDL window not resized,
`CloseHandle` accepting any handle, `ScreenToClient` not subtracting, the
thread routine's parameter lost. All killed; `CloseHandle`'s survived the
first round (nothing called `WinPlatform.cpp`), which 71ed02dc9's checks
kill. The four mutation scripts' patterns still match (`--check`: shim
195, GL 137, WW3D2-native 24, backend unchanged).

### Windows text

Changed for Windows: nothing. Native-only files (the shim, `NativeShadow`,
new files under `Core/GameEngineDevice/{Include,Source}/W3DNativeDevice`),
`Tests/Native` and docs. MinGW i686 `-E -P` of all 2035 units of a debug
and a release tree (Generals on), configured in this worktree with the
main checkout's cache options (equal, checked), the generated headers made
and the base trees' `gitinfo.cpp` copied in, against the main checkout's
build/b23-mingw and build/b14-mingw-rel at 6f45ee534 (only read), each
unit's text with its source and build directories replaced by placeholders
(batch 36's compare.py, absolute paths for both trees): debug 2035 units,
0 differ; release 2035, 0 failed, the two WinMain units differing by
`__TIME__` only (preprocessed again: identical). The worktree's MinGW trees
were deleted afterwards.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three runs)
in trees made for this batch from the presets, at most two at a time, each
deleted after its run (build/b37-*): `linux-amd64-asan`, `-clang-asan`,
`-release` and `-tsan` with `-DRTS_BUILD_GENERALS=ON
-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON -DRTS_BUILD_RENDER_BACKEND=ON
-DRTS_BUILD_RENDER_BACKEND_GL=ON`; the -O2 tree again with
`RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests only). Builds `-j8`
(one -O2 rebuild `-j6` after a compiler was killed for memory while an ASan
run was going); HOME, XDG_* and TMPDIR in build/s37-runs/home; the retail
installs named by `RTS_RETAIL_*_DIR` and only read.

| Configuration | Commit | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 70eeee500 | 140 of 140 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 56fbf2c03 | 140 of 140 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 70eeee500 | 143 of 143 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 56fbf2c03 | 133 of 133 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 56fbf2c03 | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 56fbf2c03 | 87 of 87 | 0 | 0 |

Five tests more than batch 36b with GL on
(`native_retail_{zh,generals}_ww3d2_render_gl`,
`native_retail_zh_ww3d2_render_window`, `native_d3d8_shim_gl_window`,
`native_retail_zh_w3d_frame`), none with GL off or in the TSan and default
trees. The first GCC ASan run (at 71ed02dc9) failed four of them (the
nothrow `new` and the sanitizer findings above); the first Clang run (at
70eeee500) failed `native_retail_zh_w3d_frame` alone (the two
float-cast-overflow findings); 70eeee500 to 56fbf2c03 changes only that
test's suppression file and docs. The -O2 tree's Windows replays and CRC
pins pass (part of its 143); every pin holds in every tree, the new
llvmpipe GL pins with the same hash at -O2 and under both sanitizers.

### Not done, and what is next

- Not reviewed: batch 37.
- Not verified: a display (everything hidden on SDL's offscreen driver),
  input, sound, a resized window's presented image (the offscreen driver),
  the map frame against the software device or Windows, Generals' client,
  a real driver reset, performance.
- Next: renderer-backend-design.md, section 12, "Next step" (SDL3Window
  adopting the GL window, OpenAL in the client, a native entry point, the
  cursor decision, TrueType text, the map frame through the mirror, a GL
  state cache); the merge of this branch into `port/64bit-review-fixes`
  once reviewed.

## Batches 36c and 37 merged (2026-11-19)

Batch 36c (the 36b review fixes) and batch 37 (the engine's rendering path
on GL in an SDL3 window) were written in parallel, both from 6f45ee534 (the
OpenGL backend after 36b, merged into this branch there). 36c was put on
this branch first (55142472d); batch 37's branch `t3/engine-gl-window-render`
(eight commits, 964e58d04..942c55f3a) was merged after it with
`git merge --no-ff`. The numbers stay as they were: 36c, then 37, then
this merge. HOME, XDG_* and TMPDIR in build/m37-runs/home; the retail
installs only read. Not pushed. Fable 5.2's and Astra's reviews of
batch 37 ran against the unmerged branch; their findings are fixed on top
of this merge, later.

| Commit | What |
| --- | --- |
| e1e80b5f0 | the merge |
| 0e447eb01 | batch 36c's lost-device and locked-target rules checked on batch 37's paths |
| (this commit) | docs |

### The merge

No code file was changed by both sides: 36c changed `RenderBackend/` (the
GL and software devices, `Device.h`, `GL.h`), the GL and software tests and
the two mutant scripts; 37 the D3D8 shim (`GLWindow`, `WinPlatform.cpp`,
`Window.h`), `NativeShadow`, `W3DNativeDevice`, `GL.cmake` and its own
tests. Only documents conflicted: these records (36c, then 37, kept whole;
37's opening line says it ran in parallel with 36c), the handoff (its
header, the batch list, step 0, now "batches 36c and 37 merged" with the
open items after them) and platform-status.md (the OpenGL backend row is
36c's; batch 37's row, which had folded both together, is now the engine
on a GL window). renderer-backend-design.md merged without a conflict
(sections 10, 11 with 36c's changes, 12); its status line and section 10
now name both batches and this merge.

### The interactions, checked

36c changed what a lost GL device does: nothing reaches GL until a reset
recovers it (draws dropped and counted in `lostDraws`, clears and presents
dropped, uploads refused), a reset checks its parameters before it
recovers, and a recovery GL refuses leaves the device lost. Draws and
clears into a locked render target are refused on both devices
(`lockedTargetDraws`). Batch 37's paths against those rules:

| Where the two sides meet | Found | Done |
| --- | --- | --- |
| The shim's `Present` / `TestCooperativeLevel` / `Reset` over a lost GL device (`GLWindow`, `native_d3d8_shim_gl_window`) | agrees: `Present` answers `D3DERR_DEVICELOST` before the device, `Reset` checks its parameters before the device's `reset()`; the test's lost frame was drawn but nothing checked where it went | the test requires the lost frame's draw counted in `lostDraws` and the window still showing the frame before the loss (the back buffer made to differ first, so that a present would show). Reverting the device's draw drop fails it; the present is gated three times (the shim's `Present`, the device's `present()`, its refused back buffer upload) and only with all three removed does the window check fail |
| The engine's own recovery (`WW3D::Begin_Render` -> `Reset_Device`, `native_retail_zh_ww3d2_render_window`) through the mirror device | agrees: the engine asks `TestCooperativeLevel` before it draws, so it draws nothing on the lost device; the mirror's software devices reset with the GL one | the test requires `lostDraws` and `lockedTargetDraws` 0 after the recovery |
| The W3D client's frame (`native_retail_zh_w3d_frame`) under the locked-target refusal | the engine locks no render target while it draws Tournament Desert (0 refused) | `w3dnative::DeviceReport` carries `lostDraws` and `lockedTargetDraws`; the frame requires both 0 |
| `GL.h`'s new test hooks (`hideEntryPointForTest`, `betweenIndexReadsForTest`) against batch 37's devices | no batch 37 class derives from `rb::GLDevice` (the mirror is an `rb::Device`) | nothing |
| Test and target names, mutant scripts | none collide; `gl_backend_mutants.py --check` 154 mutants, `render_backend_mutants.py --check` 37, `d3d8_shim_mutants.py --check` 195, `ww3d2_native_mutants.py --check` 24: 0 patterns wrong | nothing |

### Windows text

Changed for Windows: nothing (36c: `RenderBackend/`, `Tests/Native/`;
37: native-only files; the merge's fix: `W3DNativeDevice`, native only,
and `Tests/Native`). `Tests/Native/tools/windows_epp_hash.py` over a MinGW
i686 debug and a release tree (Generals on) configured in this worktree
with batch 36c's cache settings (generated files made once: `check_git
core_browserdispatchwin core_browserenginewin`), at 0e447eb01 and with
55142472d's versions of the 13 code files that differ from it checked out
in the same trees (then restored; batch 37's 18 new files left in place,
which no base unit names): debug 2035 units, release 2035, none failed to
preprocess; in each only the two WinMain units differ, with equal byte
counts (`__TIME__`: the same unit preprocessed twice two seconds apart
differs in that one line). The trees were deleted afterwards.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three runs)
at 0e447eb01 in trees made for the merge from the presets, at most two at
a time, each deleted after its run (build/m37-*), with batch 37's options
(`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON -DRTS_BUILD_RENDER_BACKEND_GL=ON`); the -O2
tree again with `RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j8`.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 140 of 140 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 140 of 140 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 143 of 143 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 133 of 133 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 87 of 87 | 0 | 0 |

Batch 37's counts: 36c added no ctest. The -O2 tree's Windows replays and
CRC pins pass (Zero Hour 342 s, Generals 130 s; the default tree's Zero
Hour replays 2434 s); the pins (images,
streams, the llvmpipe GL pins) hold in every tree.

### Not done, and what is next

- Not reviewed: batch 36c, this merge; batch 37's reviews (Fable 5.2,
  Astra) are pending, their findings to be fixed on top of this merge.
- The GL mutation run (`gl_backend_mutants.py`, about 15 minutes) was not
  repeated on the merged code: no file it mutates changed in the merge
  (its patterns are checked); batch 37's hand mutants neither.
- Next: the review findings of batch 37; then the handoff's step 0 (input
  events and the cursor decision, Generals' client, a real display).

## Batch 37b: the review fixes for batch 37 (2026-11-19)

On a worktree branched from `port/64bit-review-fixes` at 09b2adfb3
(batches 36c and 37 merged), branch `t3/w3d-frame-review-fixes`. Fable 5.2's
and Astra's reviews of batch 37 (run against the unmerged branch) found four
medium and six low findings; each is fixed with a check that fails on the
old code (a planted negative fixture, the old file, or a hand mutant of the
fix: build/r37-runs/mut, each applied, built at -O2, run, reverted). Only
native-only files (the D3D8 shim, the GL device, `W3DNativeDevice`, native
shadow patches), `Tests/Native` and docs changed. HOME, XDG_* and TMPDIR in
build/r37-runs/home; the retail installs only read. Not pushed.

### Commits

| Commit | What |
| --- | --- |
| d2946c8bf | Native shadows: the particle angle through `Int`, the money counter's `%hs` as `%s`; `ubsan_w3d_client.supp` cleaned, ASan's printf check on |
| 03a5ac857 | The shim's GL window: position from SDL, quit requests, joinable threads, a device must not outlive its window |
| 5a406cdc2 | The mirror's getters compared; the hydrant GL test's trilinear and background self-tests |
| a5692bad9 | The W3D frame test: reference grid, the control bar waited for, CRCs against the headless skirmish, the device report asserted, quit, adapter size, the screenshot thread |
| a4507e625 | A skip without GL exits 77 (it aborted); hardware drivers inside the isolation |
| 9f3cb77f8 | Docs drafts |
| 9dbb5cfa8 | The CRC file's summary lines say `crc-file:` / `crc-reference:` (the first Clang matrix: `retail_coverage.sh` compares the `^crc:` lines of two runs, and one held the run directory) |
| 3780e8210 | The GetLocalTime check reads the time as GetLocalTime does (failed once in the Clang matrix at a second boundary: glibc's `time()` is the coarse clock) |
| 280ffe9ea | `native_retail_zh_w3d_frame_no_gl` with the client's UBSan / LSan options (GCC ASan: the renderer's suppressed vptr reports at exit leaked UBSan's demangled names) |
| a04611d3e and this commit | Docs: this record's results, section 12, the handoff, platform status |

### The findings and their fixes

1. **(Fable medium, Astra P2) The frame check passed nearly anything but a
   flat frame.** `w3d_frame.cpp` now compares the frame with a committed
   grid of 16 x 12 per-cell means (`Tests/Native/Data/
   w3d_frame_reference_{1500,300}.txt`, 50 x 50 pixels a cell): every
   compared cell within 12 per channel on llvmpipe, 24 on any other driver
   (documented in the file). Masked (a cell more than half masked is not
   compared): the debug frame counter and wall clock at the top left, the
   clock at the top right, and the general's star button. The last one is
   the 984 pixels in rows 400-499 Fable saw differ between two runs: the
   button blinks once a second of client frames (`ControlBar::getStarImage`
   adds the frame pacer's update time, which the driver never advances: a
   fixed 1/30 s a frame), so its phase follows the number of client frames,
   which the control bar's wait (below) makes depend on real time. With the
   masks two runs are identical (largest cell difference 0.0), at full speed
   and slowed (one llvmpipe thread on one core at nice 19). A permanent
   self-test inside the check rejects nine frames, each with many cells out
   (300 frames: gradient 192 of 192 cells, R/B swapped 176, inverted 192,
   mirrored 68, upside down 164, noise 192, the control bar's band replaced
   by the terrain rows above it 62, the UI missing (the band at the clear
   colour) 64, and a real frame of the map's loading screen 192: kept by a
   window-service hook at the 20th loading step,
   `w3dnative::setServiceHook`). Before: the old check accepted all of these
   but the loading screen (Fable's and Astra's measurements); hand mutants of
   the new check (tolerance 1000, every pixel masked) are killed.
2. **(Fable medium, Astra) The control bar's slide-in raced the frame
   count.** After its frames the driver pauses logic
   (`GameLogic::setGamePaused`; the logic frame, and so the CRCs and the
   units, stay those of the frames: checked) and updates the client until
   the bar is shown and its `AnimateWindowManager` reports the slide
   finished, at most 120 s (`RTS_W3D_UI_WAIT_SECONDS`) and 20,000 client
   frames (`RTS_W3D_UI_WAIT_FRAMES`), then draws one more frame. At 300
   frames at -O2 the bar is still sliding when the frames end; the wait
   takes 571 client frames (4.0 s). A second ctest,
   `native_retail_zh_w3d_frame_300`, runs 300 frames with its own reference;
   both pass at full speed and slowed (above), and with the bar hidden
   (`RTS_W3D_FRAME_HIDE_CONTROL_BAR=1`, wait 5 s) the run fails twice: the
   bar never reported finished, and 149 cells differ (without the bar the 3D
   view takes the whole height). Mutants killed: no wait (the image check),
   no pause (logic moved from 299 to 829 while waiting), readiness ignoring
   the animation.
3. **(Fable medium) The W3D client's logic CRCs were printed, not
   compared.** Both drivers write a skirmish's "crc: frame N" lines to
   `RUN_DIR/crc.txt`; `--crc-reference PATH` (a file, or the newest crc.txt
   below a directory) makes the engine fail on any line that differs, any
   frame missing from the reference, or fewer than 3 compared. The frame
   tests take the headless skirmish's (`native_retail_zh_skirmish`, now also
   the setup of fixture `retail_zh_skirmish_crcs`): 15 of 15 equal (frames
   0-1400) and 3 of 3 (0-200). A deliberate render-dependent logic change
   (W3DDisplay::draw taking one logic random value a frame) fails at frame 0
   (0xB5979434 against 0x68BCB52F).
4. **(Fable medium) The particle angle's undefined conversion.**
   `(uint8)(angle * 255.0f / (2.0f * PI))` with a negative angle is
   undefined; a native shadow patch (`w3dparticlesys-angle`, Windows file
   unchanged, its hash recorded in `Data/native_shadow.txt`) converts
   through `Int`: VC6's `__ftol` and x86's value (angle -pi: 129) on every
   target. `native_shadow_particle_angle` (every tree) compiles the shadow's
   and the original's expression with `-fsanitize=float-cast-overflow` over
   17 angles (negative, zero, positive, whole turns, -4000.5): the shadow
   gives the x86 / VC6 byte for each with no report; the original is
   reported (checked: with the shadow equal to the original the test fails).
   Its suppression is gone from `ubsan_w3d_client.supp`; with the patch
   reverted the Clang ASan run reports `-1.28275 is outside the range of
   representable values of type 'unsigned char'` (W3DParticleSys.cpp:274).
   The other four suppressions were re-verified by removing each: in the
   Clang tree `GadgetListBoxSetListLength` (null source, GadgetListBox.cpp:
   2507) and `W3DPowerDraw` (-inf to int, W3DControlBar.cpp:168 and 249)
   fail without theirs; `TRoadPt` and `LightEnvironmentClass::
   InputLightStruct` are GCC-only (Clang copies the trivially copyable
   structs without loading the bools): GCC ASan tree, below. The
   float-to-integer casts of the 95 native W3D units (`(uint8)`,
   `(UnsignedByte)`, `(BYTE)`, `(WORD)`, `(UnsignedShort)`, `(UnsignedInt)`
   of a float expression; 106 casts to narrow or unsigned types looked at):
   W3DShroud's nine (level 0-255 times a colour over 255: in range),
   W3DDisplay's two `(UnsignedInt)(seconds * 62500)` (constant positive
   windows), W3DDisplay.h's `(UnsignedShort)ticks` (an integer, clamped
   first); only `W3DTreeBuffer::xfer`'s `(UnsignedInt)tree.m_sinkFramesLeft`
   (a Real that can be negative: a toppled tree's sink count decrements
   past 0) can be out of range, on the version-1 save path only, where the
   value is overwritten by the load (no effect; not changed).
5. **(Fable low, Astra P2) The device report was printed, not asserted.**
   `reportProblems` is the verdict: every attempted draw issued, none
   invalid, unsupported or with unsupported states, lost or refused into a
   locked target, no budget refusal or allocation failure (added to
   `DeviceReport`), no GL error, debug message, shader log, failed program
   or refused transfer, one device for the window and Direct3DCreate8's
   16 x 16. A permanent self-test gives it 15 spoiled reports, one counter
   each (among them 500 attempted, 0 issued, 500 unsupported): all
   rejected. Mutants dropping the issued, unsupported-state, budget,
   allocation or adapter-size test are killed by it.
6. **(Fable low, Astra P2) The mirror answered getters from GL alone.**
   `render_mirror.h` compares renderState, textureStageState, transform,
   viewport, backBuffer, depthBuffer, renderTarget, depthStencil,
   textureDesc, textureLevels, levelExtent, bufferDesc and status across its
   devices (a mismatch line with both values); exempt and listed: identity,
   caps, display modes, formats, available memory, and the primary's own
   context loss (a secondary reporting a loss the primary does not is a
   mismatch). `native_render_mirror` (software devices only, every tree with
   the render backend) has a lying secondary per getter and Astra's case
   ("renderState(7): primary 1 (0x1), secondary 3735928559 (0xdeadbeef)");
   against the old header 14 of its checks fail. The hydrant GL tests pass
   with the comparison (no backend-independent answer differs between GL
   and software); the message at ww3d2_render.cpp names what is compared.
7. **(Fable low) The hydrant GL test's promised self-test.** The planted
   model pixels are planted in the trilinear frame too, a background pixel
   moved by 1 in either frame must be seen outside the model, and the
   trilinear frame's ten tie images must each differ from it. Mutants of
   the outside count (default frame only, trilinear only) are killed.
8. **(Fable low, Astra P2) ScreenToClient ignored the window's position.**
   The HWND starts at the SDL window's position and follows its moves
   (`SDL_EVENT_WINDOW_MOVED`, and what SDL answers at each pump: SDL 3.4
   sends a hidden window no move event) without calling its listener
   (`d3d8shim::setWindowPosition`); `ScreenToClient` for a GL window's HWND
   asks SDL at the call. Before: SDL_SetWindowPosition(window, 123, 45),
   then SDL's origin converted gave (-357, -315) here (the HWND still at
   its first position), now (0, 0); `native_d3d8_shim_gl_window` checks it
   before and after a pump, a point inside, and a pushed move event (the
   listener not called). Mutants killed: the shim position only, no sync,
   the move through SetWindowPos.
9. **(Fable low) Quit dropped.** `GLWindow::handleEvent` counts
   SDL_EVENT_QUIT and the window's close request (`quitRequests`); the
   native engine's `serviceWindowsOS` turns a new one into WndProc's
   WM_CLOSE (MSG_META_DEMO_INSTANT_QUIT in a match, else quitting). Checked
   in the window test (pushed quit; a close request for the window counts,
   one for another window does not) and at the end of the frame tests (no
   request during the run; a pushed quit gives MSG_META_DEMO_INSTANT_QUIT).
   No other input is wired (the next batch).
10. **(Fable low) Smaller.**
    - The GL device keeps a foreign `SDL_Window *` without owning it:
      GL.h and GLWindow.h say the device goes first, `rb::glDevicesOnWindow`
      counts holders and `~GLWindow` aborts with a message while one holds
      it (checked by a forked child; mutants of the count killed).
    - Direct3DCreate8's adapter device was desktop-sized: the desktop mode is
      now the configuration's mode list and the adapter device 16 x 16 (the
      frame tests assert it: references unchanged).
    - `ubsan_w3d_client.supp`: its own header, only the client's entries;
      the renderer's vptr entries are read from `ubsan_ww3d2.supp` (the test's
      file is the two concatenated at configure time).
    - `ASAN_OPTIONS=check_printf=0` is gone: the money counter's debug log
      (`CountUpTransition::init`) prints `%s` natively (a shadow patch,
      `transitions-countup-log`); with the patch reverted ASan warns
      ("AddressSanitizer: WARNING: unexpected format specifier in printf
      interceptor: %hs") and the test fails.
    - `w3dgameclient-devices.new` no longer says SDL3Window feeds the mouse.
    - CreateThread's threads are joinable: `d3d8shim::joinPlatformThreads`
      (the native client's window teardown, before the memory manager goes;
      an atexit handler too), finished ones joined as new ones start. The
      frame tests take a screenshot before the teardown and require its
      thread joined and its file written after it; without the join the
      file was not yet written there (0 found, 1 thread left).
    - WW3D2's `asset_report.txt` (debug builds, at exit, to the working
      directory): the link tests run in their scratch directories; the W3D
      driver's launching process reports nothing (it loads no asset). After
      the tests no `asset_report.txt` outside the tests' scratch
      directories.
    - The batch 37 record's commit table listed six of its eight commits.
11. **Found while fixing: a skip without GL aborted.** The driver returned
    77 with the memory manager and WinMain's state still set up; the
    exit-time destructors aborted (134), so a machine without GL failed the
    test instead of skipping it. Fixed (WinMain's teardown first);
    `native_retail_zh_w3d_frame_no_gl` requires 77 under SDL's dummy driver.
12. **Found: W3DScreenshot's path natively.** The screenshot is written as
    `<user data>/Screenshots\sshot_<time>.png`, a file name with a
    backslash (engine text builds the path with `\\`; `CreateDirectory`
    made nothing). Not changed (engine text, a later step of the platform
    layer); the test looks for the file by name.

### Drivers

`RTS_W3D_ANY_DRIVER=1 SDL_VIDEO_DRIVER=offscreen` with glvnd's vendor file
(the -O2 tree): with it the driver's bwrap box now binds the GPU's device
nodes (`/dev/dri`, NVIDIA's; before, NVIDIA's EGL found no device inside the
box). Both frame tests pass on NVIDIA (RTX 3090, 615.78.08; largest cell
difference 0.3 against the llvmpipe grid) and radeonsi (Mesa 26.2.5, the
Ryzen 9 9950X3D's iGPU; 0.2): within llvmpipe's own 12, far within the
other drivers' 24. llvmpipe: 0.0.

### Test strength

Hand mutants of the new code (build/r37-runs/mut/set_*.py, each built at -O2
or in the Clang ASan tree, run, reverted): the GL window 9 (one survived
until the test pushed a move event), the hydrant self-tests 2, the CRC
comparison 1, the frame test 10, the native engine 3 (the thread join
survived until the frame tests took a screenshot), the suppressions and
shadows 6 (2 equivalent in Clang: GCC-only findings, checked in the GCC
tree): all killed. The mutation scripts' patterns: `--check` render
backend 37, D3D8 shim 195, WW3D2-native 24, GL 154, 0 wrong. Two files the
scripts mutate changed (`WinUser.cpp`, a new function; `GLDevice.cpp`, the
window-holder count), so both were run again (GCC ASan): D3D8 shim 195
mutants, PASS (every one killed by its expected modes, the documented
equivalents surviving); GL 154 mutants, 146 killed, 8 equivalent survived
as documented, PASS. The WW3D2-native script's files did not change.

### Windows text

Changed for Windows: nothing (the D3D8 shim, the GL device,
`W3DNativeDevice`, native shadow patches and `NativeShadow.cmake`, all
native-only; `Tests/Native`; docs). `Tests/Native/tools/windows_epp_hash.py`
over a MinGW i686 debug and a release tree (Generals on) configured in this
worktree with the merge's cache settings (`build/r37-runs/r37-mingw*-init.cmake`,
the toolchain path changed; generated files made once: `check_git
core_browserdispatchwin core_browserenginewin`), at 280ffe9ea and with
09b2adfb3's versions of the 25 code files that differ from it checked out in
the same trees (then restored; the 8 new files left in place, which no
Windows unit names), one tree at a time after the matrix: debug 2035 units,
release 2035, none failed to preprocess; in each only the two WinMain units
differ, with equal byte counts (`__TIME__`: the release z_generals WinMain
preprocessed twice with `__TIME__` fixed gives the same text). The trees
were deleted afterwards.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three runs)
in trees made for this batch from the presets, at most two at a time, each
deleted after its run (build/r37-*), with batch 37's options
(`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON -DRTS_BUILD_RENDER_BACKEND_GL=ON`); the -O2
tree again with `RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j8`.

| Configuration | Commit | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 280ffe9ea | 144 of 144 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 3780e8210 | 144 of 144 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 280ffe9ea | 147 of 147 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 280ffe9ea | 135 of 135 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 280ffe9ea | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 280ffe9ea | 88 of 88 | 0 | 0 |

Four tests more than the merge with GL on (`native_shadow_particle_angle`,
`native_render_mirror`, `native_retail_zh_w3d_frame_300`, `_no_gl`), two
with GL off, one in the default tree (`native_shadow_particle_angle`). The
Clang tree's run at 3780e8210 differs from 280ffe9ea only in `_no_gl`'s
sanitizer options (it passed there without them: Clang's UBSan has no vptr
check). The first Clang run (at 9f3cb77f8)
failed both `native_retail_*_coverage` tests (the `crc:` summary line,
fixed in 9dbb5cfa8), the second `native_d3d8_shim_win32` once (the
GetLocalTime flake, fixed in 3780e8210: 20 repeats pass); the first GCC
ASan run of `_no_gl` leaked (fixed in 280ffe9ea). The -O2 tree's Windows
replays and CRC pins pass; every pin holds in every tree. After the runs
no `asset_report.txt` lies outside the tests' scratch directories (the link
tests' own directories hold theirs); the mutation scripts leave Python
caches (`Tests/Native/__pycache__`, `tools/__pycache__`, ignored by git),
removed.

### Not done, and what is next

- Not reviewed: this batch.
- Not verified: the map frame against the software device, Generals'
  client, a display, input (only quit is taken), sound.
- Next: the handoff's step 0 (input events and the cursor decision,
  Generals' client, a real display).

## Batch 38: an interactive native client (2026-11-19)

On the worktree branch `t3/native-interactive-client`, from
`port/64bit-review-fixes` at 73e299244 (batches 36c, 37 and 37b merged).
The goal: from "the engine draws a retail map in a hidden window" to "a
native client a player can look at and click on", step by step, each step
with tests that fail before it. Not pushed, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| 9e1cabcb1 | Step 1: `SDL3Window::adopt` and an event forward; the native engine's event loop through it; `Headless/w3d_input.cpp` (`checkInput`); the hidden-gadget text-input rule |
| c55512705 | Step 2: the game's .ANI cursors: `AniCursor`, `W3DNativeMouse` (the W3DGameClient.h shadow creates it), `checkCursor`, `native_ani_cursor`, `native_retail_ani_cursors` |
| 29f682598 | Step 3: the Generals client (`native_w3d_engine_generals`), its frame tests and reference grids |
| 7b309dd8e | Step 4: the executables `generalszh-native` / `generals-native` (`W3DNativeMain.cpp`), the launcher `Tests/Native/tools/native_client.sh`, OpenAL by a runtime flag |
| 705a7e1ee | Step 5: cpudetect's memory natively (a shadow; the shell map was off), `checkMenu` and `native_retail_{zh,generals}_w3d_menu`, `client_smoke.sh` and `native_retail_{zh,generals}_client[_display]`, `ctest_matrix.sh --display` |
| b4cfb7657 | Tests: the double-click hints, W3DMouse's per-draw cursor rule, the tooltip, OpenAL in the client smoke run (checks the hand mutants showed missing) |
| a428e8a5f | Tests: the scroll cursor's direction and the cursor texture's channel order (the two surviving hand mutants); a hung client fails in 300 s |
| 4e5360dc9 | Fixes from the first GCC ASan run: no draw outside a frame, the arrow-key stop for debug speed, the matrix script's own test |
| 3f3271635 | The shell maps' debug assertions (the retail list; `kShellMapAssertions` for menu runs) |
| cdde26168 | `disableUVAnimations`' mapper cast suppressed (GCC vptr); a leak suppression found unneeded and removed |
| 4c1a15ad1 | The menu test waits by real time (NVIDIA) |
| f5c222fe9 | `GadgetVerticalSliderSystem`'s NaN conversion suppressed (Clang float-cast-overflow) |
| 9b7e5124d and the next | Docs: this record, design section 13, the handoff, platform status |

### Step 1: input

`SDL3Window` (batch 26's platform-layer window, which already followed
WinMain's WndProc case by case: keys, buttons, motion, wheel, text as
GWM_IME_CHAR, focus, enter/leave, resize, close) gained `adopt(SDL_Window*)`
(a window made elsewhere, not owned: `destroy()` forgets it) and an event
forward (each pumped event first to a callback). `W3DNativeGameEngine`
creates one over the shim's GL window in `createAppWindow`, forwards every
event to `GLWindow::handleEvent` (its sizes, moves, quit count) and pumps
through it in `serviceWindowsOS`, binding the engine's keyboard and mouse
(the SDL3 devices of W3DGameClient.h's shadow) at each pump. WM_CLOSE is
SDL3Window's (`onClose`: MSG_META_DEMO_INSTANT_QUIT in a match, else the
engine quits); before, the engine's factory turned GLWindow's quit count
into it.

The test (`checkInput`, in `native_retail_{zh,generals}_w3d_frame{,_300}`
after the frame check, logic paused) pushes SDL events into the hidden
window's queue (`SDL_PushEvent`) and checks the engine's state and the
frames: focus gained makes the engine active; a motion to (400.5, 300.5)
puts the engine's mouse at (400, 300); a left click on the local dozer
selects it alone, the dozer drives the control bar's context, the command
card changes from the command center's 4 buttons to the dozer's 11
construction buttons, and the frame's command-card region changes (mean
88.3 per channel) while the terrain at the top does not (0.0); a right click
on the ground deselects (classic mouse settings); a left click on the radar
moves the camera to the radar's world point (exactly, (255, 2025)); two
wheel notches away from the user lower the camera by 20 and one towards
raises it by 10 (LookAtTranslator's 10 per notch); the right arrow held 10
frames scrolls right and stops when released; SDL's text input reaches the
chat's text entry as GWM_IME_CHAR (UTF-8 "gg é": 4 characters), a key typed
gives one character (SDL's key down goes to the keyboard, its text to the
entry, which takes characters only from GWM_IME_CHAR) and backspace edits; a
pixel-size event reaches the application HWND (`GetClientRect`) through
the forward; focus lost makes the engine inactive and motion is ignored.
The chat is shown with `ShowInGameChat` (a skirmish has no chat:
CommandXlat opens it in multiplayer games only).

Found by the test: the engine keeps the IME manager's attachment on the
in-game chat's entry after `HideInGameChat`; SDL3Window kept SDL's text
input on, so an input method would compose the player's hot keys. Text
input is now on only while the attached gadget and its parents are shown
(characters committed meanwhile still go to the attached gadget, as WM_CHAR's
do on Windows); `native_sdl3_input` checks it, and `SDL3Window::adopt`.

Retail input semantics, and how they are matched (most were batch 26's,
now exercised end to end):

| Windows (WinMain's WndProc, Win32Mouse, DirectInputKeyboard) | Native |
| --- | --- |
| Keys: DirectInput scan codes, buffered; the engine's own key repeat (`Keyboard::checkKeyRepeat`) and modifier state (`Keyboard::updateKeys`) | SDL scan codes translated to the DirectInput codes (`SDL3Keyboard`); SDL's repeat events dropped (the engine repeats); modifiers from the key events |
| Text: WM_CHAR through the IME manager as GWM_IME_CHAR (Enter too) | SDL text input (UTF-8 to code points; control characters dropped; Enter as 0x0D), on while a shown gadget holds the attachment |
| Buttons: WM_xBUTTONDOWN/UP; WM_xBUTTONDBLCLK for the second click within GetDoubleClickTime (500 ms) and SM_CXDOUBLECLK x SM_CYDOUBLECLK (4 x 4 pixels); the window class has CS_DBLCLKS | SDL's click count: even counts are double clicks (down, double, down, double, as Windows); SDL's hints set to 500 ms and radius 2 (default priority: the environment's own setting wins). X1/X2 ignored, as on Windows |
| Wheel: WHEEL_DELTA (120) per notch, positive away from the user, in the user's direction setting | SDL's value times 120; fractions of a notch accumulate to whole units |
| Positions: client pixels, absolute | SDL window coordinates times the pixel density, floored |
| Motion while inactive or outside the window dropped; capture by ClipCursor | the same rules; SDL's window mouse grab |

Not matched or not verified: SDL's own double-click detection applies only
to device events (pushed events carry their click count), so the timing
was not exercised by a test, only the hints; a real keyboard, mouse or
input method was not used (no injected input on the user's desktop).

### Step 2: the cursor (a decision, made and written down)

Retail always runs `W3DMouse` in `RM_WINDOWS`: `GlobalData::m_winCursors`
is TRUE by default in both games and nothing calls `setRedrawMode`, so
`Win32Mouse` loads each cursor's `.ANI` file from `Data\Cursors` (a mod's
first; directional cursors one file per direction) and the OS draws it
(`SetCursor`, animated by the OS); W3DMouse picks the cursor and its
direction once per drawn frame (a `setCursor` between frames is only
recorded, against flicker) and draws the cursor text and the tooltip.
W3DMouse's RM_W3D, RM_POLYGON and RM_DX8 modes are unreachable in the retail
game and not ported.

`W3DNativeMouse` (new native files `W3DNativeDevice/W3DNativeMouse.{h,cpp}`
and `AniCursor.{h,cpp}`; the shadow of W3DGameClient.h creates it instead
of SDL3Mouse) keeps that: the .ANI files decoded natively (RIFF ACON,
CUR/ICO frames of 1-32 bits with the AND mask, `rate` and `seq ` chunks,
every offset checked), W3DMouse's per-frame choice and direction, the
cursor text and tooltip (SDL3Mouse drew neither), and two ways to show the
image:

- OS (the default on a display): each cursor and direction an SDL animated
  colour cursor (`SDL_CreateAnimatedCursor`, the file's frames and timing),
  set with `SDL_SetCursor`: the OS draws it at the display's rate, as on
  Windows. Chosen as the default because the retail game renders at 30
  frames a second: a cursor drawn into the frame lags up to a frame behind
  the hand, which the OS cursor of the retail game never did.
- DRAWN: the OS cursor hidden (`SDL_HideCursor`) and the current frame drawn
  by the engine over the frame at the mouse position minus the hot spot
  (`TheDisplay->drawImage` with an A8R8G8B8 texture, point sampled). The
  brief's recommendation; used where SDL can show no cursor (its offscreen
  and dummy drivers: the tests) and by `RTS_NATIVE_CURSOR=drawn`.

Tests: `checkCursor` (both games' frame tests): the 44 cursor files
Mouse.ini names decode; over the ground (Arrow), the dozer (Select), the
ground with the dozer selected (Move) and the control bar (Arrow) the
cursor drawn is the engine's, its hot spot on the pushed position, 100 % of
its opaque pixels found in the frame there (0-1 % with the mouse away),
the images differ; invisible: none drawn; a cursor set between frames shows
from the next draw; a tooltip is drawn beside the cursor; in the OS display
SDL's current cursor is that file's SDL cursor, shown, none drawn.
`native_ani_cursor` (synthetic files of each bit depth, the mask, hot
spots, sequences and rates, timing, twelve malformed files refused with a
reason, every truncation of a valid file refused) and
`native_retail_ani_cursors` (both games ship the same 52 files: 296 frames,
all 32 x 32, 325 steps, 38 animated, and an FNV-1a digest of every frame's
hot spot and RGBA equal to an independent Python decoder's, a1cf9a946c6cf868;
no retail cursor uses an inverting pixel).

### Step 3: Generals

`w3d_display.cmake` builds the client per game; Generals needed no source
change (g_gameenginedevice, g_ww3d2 and the Generals shadow of
W3DGameClient.h already built natively). `native_retail_generals_w3d_frame`
(1500) and `_300` pass against their own llvmpipe grids
(`Data/w3d_frame_reference_generals_*.txt`, the Zero Hour masks), the
control bar's wait, the input and cursor checks, and the logic CRCs equal
to the Generals headless skirmish's (15 of 15 lines). What differs from Zero
Hour: Generals' own Tournament Desert (the dozer elsewhere, other terrain),
no special-power shortcut button at the top right, the command card's
layout; fewer draws (2482 frames presented and 194,988 draws for 300 frames
and the wait, against Zero Hour's 3177 and 295,832 for 1500), 15 generated
programs (17), 1360 texture uploads (3553), 270 MiB (328).

### Step 4: a real executable

`Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeMain.cpp` is WinMain's
role natively: the critical sections, the memory manager, the process's
command line (CommandLine.cpp, as on Windows), the shown GL window (800 x
600 until W3DDisplay sets the resolution), the version, the single-instance
lock, the engine's own `GameMain()` (frame pacer, `CreateGameEngine`,
init, the main loop), the teardown. Built as `generalszh-native` and
`generals-native` (`native_client_{zh,generals}`, in Tests/Native/
w3d_display.cmake beside the device objects they share with the test
driver). Environment hooks: `RTS_NATIVE_AUDIO=openal` (the OpenAL Soft
manager in a build with `RTS_BUILD_OPENAL_AUDIO`, else the device-free one;
`-noaudio` keeps the latter), `RTS_NATIVE_CURSOR`, `RTS_NATIVE_HIDDEN_WINDOW`,
`RTS_NATIVE_CLIENT_FRAMES=N` (a close request after N frames) and
`RTS_NATIVE_CLIENT_SCREENSHOT=N` (the engine's screenshot at frame N).

`Tests/Native/tools/native_client.sh [options] BUILD_DIR [-- game options]`
runs one from the install: `-setCwd INSTALL` (the engine otherwise starts
in its executable's directory, as on Windows; the first attempt without it
threw at `Data\INI\Default\GameData`), `-win` unless `--fullscreen`, under
bwrap with the whole file system as it is but the install bound read-only
over itself and the scratch directory writable, HOME / XDG_* / TMPDIR in
the scratch directory, Wayland's socket made an absolute WAYLAND_DISPLAY
(the compositor's socket stays in the real runtime directory), the
install's listing compared before and after. Options: `--generals`,
`--install`, `--scratch`, `--audio openal`, `--cursor os|drawn`, `--frames`,
`--screenshot`, `--hidden`, `--fullscreen`, `--no-sandbox` (refused while
the install is writable). 77 without a display (unless `--hidden`) or the
install.

Intro movies: the native video player is `BinkVideoPlayer` over
`BinkLoader`, which finds no `binkw32.dll` and opens nothing; the intro
sequence (the EA logo, the sizzle movie) then plays no stream and the
engine goes on to the shell: the runs below reach the menu in under 600
frames from the start with the intro on (no `-nologo`). Needed for movies:
the FFmpeg video player with an audio stream agreed with the OpenAL device
(the handoff's Bink-handle blocker), not done.

Real display: this machine has a Wayland session (Hyprland, a 3840 x 2160
monitor at scale 1.5, NVIDIA RTX 3090). `native_client.sh` (default OS
cursor, no audio) ran both games visibly: the window opened on the
`wayland` video driver as an 800 x 600 floating window, the GL renderer
"NVIDIA GeForce RTX 3090/PCIe/SSE2", the intro skipped as above, the main
menu over the shell map, 30 frames a second (the engine's limit), the
engine's own screenshot written into the scratch user data, a clean exit 0
on the close request after 600 frames, the install unchanged. Screenshots
of the screen itself (grim) were not possible: grim waits for the
compositor's screen-capture permission (stopped, not pursued). What was not
done on the display: real mouse and keyboard input (nothing was injected
into the user's session), the OS cursor's look (only its bookkeeping is
checked, under the offscreen driver), sound (OpenAL selected only with
OpenAL Soft's null backend: `RTS_NATIVE_AUDIO=openal` ran 600 frames, the
client reporting "OpenAL Soft"), full screen.

### Step 5: the main menu natively

The main menu works: the shell map's battle behind it, the menus' windows,
buttons highlighted under the mouse, SOLO PLAY's group and back, the
options menu, EXIT GAME. `checkMenu` (`native_retail_{zh,generals}_w3d_menu`,
the driver's init mode with the shell map on, 300 frames) checks each by
pushed SDL events and writes `w3d_menu*.png`. With the shell map the menu
waits hidden for a mouse move of more than 20 pixels or a key
(`MainMenuInput`, retail behaviour), which the test does first.

What blocked or degrades the main menu natively, by priority, with the
evidence:

1. **Fixed: the shell map was off.** `CPUDetectClass::Init_Memory` left the
   memory figures 0 natively (`#warning FIX Init_Memory()`), so
   `GameLODManager`'s 256 MB check failed and set `m_shellMapOn` FALSE: the
   menu showed over its static background, game mode GAME_NONE, 0
   drawables (`checkMenu`'s report before the fix: "shell map off ...
   memory passed 0 ... RAM 0 bytes"). A native shadow of cpudetect.cpp (one
   line replaced, `patches/wwlib-cpudetect-memory`, the definition appended,
   `wwlib-cpudetect.append`) takes them from sysconf, sysinfo and
   /proc/meminfo; `native_cpu_detect` checks the total against sysconf
   (failed before). After: GAME_SHELL, 357-386 drawables, the background
   moving.
2. **The detail level is Low.** The options menu shows Detail "Low" and
   `GameLODManager`'s static level is LOW: `W3DShaderManager::getChipset`
   finds no known chipset through the shim's adapter identifier, and
   `getGPUPerformanceIndex` assumes the lowest for an unknown one. A player
   can raise it in the options; the recommendation would need the shim to
   report a chipset class (or the GL device's capabilities mapped to one).
   Not changed.
3. **Text is the shim's bitmap font.** Readable in the menus, but wider
   than GDI's Arial: in the options menu "Alternate Mouse Setup" runs into
   "Double Click Guard". A TrueType rasterizer behind the GDI calls
   (stb_truetype) is the fix (section 12's list). Not done.
4. **No sound by default.** OpenAL is selectable at run time; not listened
   to.
5. **No movies** (above): the intro and the menus' movie windows stay
   empty.
6. **"MISSING: 'GUI:CustomMission'"** in SOLO PLAY's group: a string the
   engine's code asks for that the retail string tables lack; the same
   with retail data on Windows (not a native gap).
7. **Windowed only**; on a scaled Wayland output the 800 x 600 window is
   scaled by the compositor (no high-density back buffer).

The engine's errors on the way to the menu, from the debug sanitizer trees
(assertions compiled; release builds print none), are the retail data's
(init's INI warnings, e.g. Generals' `AngleX` / `AngularRateX` fields its
particle table compiles out) and, on the shell maps, besides the asset
kinds the skirmish already raised: W3DModelDraw's missing sub-objects (Zero
Hour: `SubObject bombbike not found (GLAVehicleCombatBike)` 515 times,
`turretfx01` of `Lazr_AmericaTankCrusader`; Generals: `turret` and
`turretup01` of `GLARocketBuggyFullDebris`), LaserUpdate's missing
`WeaponA01` bone of the Chinook (139), Drawable::validatePos's position
mismatch for `PatriotBinaryDataStream` (112) and StateMachine's
`checkfortransitionsnum is > 20` (26). The first two are data (added to the
retail list); the last two are allowed in menu runs only
(`kShellMapAssertions`, counted and reported: 60-132 a run), since nothing
here shows whether a Windows debug build raises them too (open). Two
engine-text sanitizer findings, both reads, the same machine code on
Windows, suppressed for the client tests by name: GCC's vptr check in
W3DGhostObject's `disableUVAnimations` (every texture mapper cast to
`LinearOffsetTextureMapperClass` before its ID is asked; a ghost object with
an `EnvironmentMapperClass`) and Clang's float-cast-overflow in
`GadgetVerticalSliderSystem` (the options menu's empty list boxes: 0 / 0
ticks converted to Int).

### Test strength

Hand mutants of the new code (build/b38-runs/mut/set_b38.py, each applied
to the source, built at -O2, the tests that should see it run, reverted),
23, all killed: the event loop (pumped through GLWindow only, which is
step 1's fail-first: focus and motion never reach the engine; input not
bound; the GL window's forward dropped; Windows' double-click radius
replaced by SDL's; text input on for a hidden gadget; an adopted window
destroyed; the forward skipped in SDL3Window), the cursor (no hot spot; the
cursor changed between frames; shown while invisible; the texture's R and B
swapped; the OS cursor not set; the direction ignored; no cursor text or
tooltip), the cursor files (the mask ignored, rows not flipped, the hot
spot's x and y swapped, a step boundary off by one, chunk sizes and
sequence steps unchecked), the entry point (no close request: the client
smoke test fails at its 300 s limit; RTS_NATIVE_AUDIO ignored) and the
memory figures (0 again: `native_cpu_detect` and the menu test fail). Two
survived the first round and got checks: the R/B swap (the cursors the
engine shows over the map are white and green, alike in R and B: the
attack cursor's texture is now read back against its file) and the
direction (no scroll was tested: a right-button drag now checks the scroll
cursor of its direction); before that round, the tooltip and the per-draw
rule had no check either (added from reading the mutant list). The
four mutation scripts' patterns still match (`--check`: render backend 37,
D3D8 shim 195, WW3D2-native 24, GL 154, 0 wrong); none of the files they
mutate changed in this batch, so they were not run again.

### Windows text

Changed for Windows: nothing. New native-only files
(`W3DNativeDevice/AniCursor`, `W3DNativeMouse`, `W3DNativeMain`), native-only
platform files (`SDL3Window`, `W3DNativeGameEngine.cpp`, the shim's
`GLWindow.h`), native shadow patches and `NativeShadow.cmake` (the
cpudetect.cpp shadow: cpudetect.cpp itself unchanged), `Tests/Native`,
docs. `Tests/Native/tools/windows_epp_hash.py` over a MinGW i686 debug and a
release tree (Generals on), configured in this worktree from batch 37b's
cache settings (`build/b38-runs/b38-mingw*-init.cmake`, the toolchain path
changed; the generated files made once), at f5c222fe9 and with 73e299244's
versions of the 19 modified code files checked out in the same trees (then
restored; the new files left in place, which no Windows unit names), one
tree at a time with no other build or test running
(`build/b38-runs/epp.sh`): debug 2035 units, release 2035, none failed to
preprocess; in each only the two WinMain units differ, with equal byte
counts (`__TIME__`: the release z_generals WinMain preprocessed twice
differs, twice with `__TIME__` fixed is identical). The trees were deleted
afterwards.

### Drivers

`RTS_W3D_ANY_DRIVER=1 SDL_VIDEO_DRIVER=offscreen` with glvnd's vendor file,
the -O2 tree: `native_retail_{zh,generals}_w3d_frame_300` (the frame, input
and cursor checks) pass on NVIDIA (RTX 3090, 615.78.08; the largest cell
difference from the llvmpipe grid 0.3) and radeonsi (Mesa 26.2.5; 0.2);
`native_retail_{zh,generals}_w3d_menu` pass on both after the menu's waits
became real-time bounded (NVIDIA drew 3000 frames before the menu's fades
ended: 4c1a15ad1). `native_retail_{zh,generals}_client_display` (label
`display`) pass on the session's Wayland display (NVIDIA).

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three runs)
in trees made for this batch from the presets, at most two at a time, each
deleted after its run (build/b38-*), with batch 37's options
(`-DRTS_BUILD_GENERALS=ON -DRTS_BUILD_SDL3_DEVICE=ON
-DRTS_BUILD_OPENAL_AUDIO=ON -DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON
-DRTS_BUILD_RENDER_BACKEND=ON -DRTS_BUILD_RENDER_BACKEND_GL=ON`); the -O2
tree again with `RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j8`
(`-j6` beside another build); HOME, XDG_* and TMPDIR in
build/b38-runs/home; the retail installs named by `RTS_RETAIL_*_DIR` and
only read. The label `display` is left out by the script unless
`--display` (above).

| Configuration | Commit | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | cdde26168 | 152 of 152 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | f5c222fe9 | 152 of 152 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 4c1a15ad1 | 155 of 155 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 4c1a15ad1 | 137 of 137 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | f5c222fe9 | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 9b7e5124d | 90 of 90 | 0 | 0 |

Eight tests more than batch 37b with GL on (`native_ani_cursor`,
`native_retail_ani_cursors`, `native_retail_generals_w3d_frame` and `_300`,
`native_retail_{zh,generals}_w3d_menu`, `native_retail_{zh,generals}_client`;
the two `_client_display` tests are labelled `display`), two with GL off and
in the default tree (the cursor-file tests). Between the commits: cdde26168
to f5c222fe9 changes the menu test's waits (4c1a15ad1; the GCC ASan tree's
two menu tests passed again at it) and a UBSan suppression GCC does not use
(f5c222fe9); the -O2 trees have no assertions or sanitizers, so the
assertion lists and suppressions after 4c1a15ad1 do not reach them. The
first GCC ASan run (at 4e5360dc9) failed seven tests: the matrix script's
own test (the `display` label, fixed), the four frame tests (a check that
drew outside a frame: 32 assertions; an arrow-key stop too tight for a
debug build), the two menu tests (the shell maps' assertions, the vptr
finding); the first Clang run failed the two menu tests (the
float-cast-overflow finding). Every pin holds in every tree; the -O2
tree's Windows replays and CRC pins pass (the cpudetect shadow touches no
logic: the replay CRCs did not move).

### Not done, and what is next

- Not reviewed: this batch.
- What works end to end for a player (on this machine, by hand): starting
  either game from the launcher, the intro skipped (no movies), the main
  menu over the live shell map, the menus' buttons, highlights and
  sub-menus, the options menu, EXIT GAME and the window's close button;
  in a skirmish started by the test driver: selecting units with the
  mouse, the command card, the radar, the wheel, the arrow keys, the
  game's own cursors and tooltips. What does not, or was not tried: a
  skirmish started from the menus by hand and played with a real mouse
  and keyboard (only pushed events were used), text typed through an input
  method, sound (no audio by default; OpenAL only into its null backend),
  movies, full screen, high-density windows, the detail level (Low), the
  retail font (the bitmap font's labels overlap in the options menu).
- Not verified: real input devices, the OS cursor's look (SDL's animated
  cursor on the display: its bookkeeping only), a screen capture of the
  display (the compositor's permission), whether a Windows debug build
  raises the two shell-map assertions in `kShellMapAssertions`, macOS,
  Windows.
- Next: renderer-backend-design.md, section 13, "Next step" (TrueType
  text, the chipset class, FFmpeg movies with OpenAL, OpenAL by default,
  full screen and high density, a skirmish by hand).

## Batch 38b: the review fixes for batch 38 (2026-11-19)

On the worktree branch `t3/native-client-review-fixes`, from batch 38's tip
11a483d8a (`t3/native-interactive-client`). Fable 5.2 and Astra reviewed
batch 38; every finding is fixed, each with a check that failed on the old
code first (the failing runs' logs were kept in the run directory while the
batch was made; the numbers are quoted below). Not pushed, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| 05d7e56b3 | G: `AniCursor`: cycle times summed in 64 bits, the RIFF layout strict (the retail files' length convention kept), `planOsCursor` (the OS cursor's frame and hot spot) |
| 86e23a97e | B: `SDL3Mouse`: motion coalesced as WM_MOUSEMOVE |
| 1de22ede5 | G: `W3DNativeMouse`: the drawn cursor when SDL cannot make or set one, recorded once; SDL 3.4 required |
| fe7dae148 | A: the native `CreateGameEngine` tells the engine the window's focus |
| d14f07ec6 | J: keys held when the focus goes are released |
| d50898028 | I: `IsIconic` from the event loop; `Win32GameEngine::update`'s minimised wait ported |
| bf5076526 | F: mouse positions in the back buffer's pixels on a stretched window |
| 63fec097e | H: the cpudetect shadow's memory within the process's cgroup limits |
| 9e0612b1f | E: the game's version in the client and the test driver |
| 58c98c07f | D: the screenshot's folder (a native shadow of W3DScreenshot.cpp) |
| 57ca587d0 | C: the launcher: a read-only root, the scratch directory checked first, no output paths from the environment |
| c9fa3d5ef | K: two UBSan suppressions replaced by native shadows (the slider's float-to-Int, the ghost object's mapper) |
| bce1d0b18 | K: the shell maps' two assertions pinned to their traced causes |
| adc0a64ae | K: the cursor's channels through the renderer, the menu's waits in seconds, the hidden client on llvmpipe |
| 15d67cd82 | I: the shim's IsIconic test, the D3D8 mutation table's IsIconic mutants |
| 7beb7b9cb | Tests from the hand mutants (the fallback in the frame SDL fails in, one retry guard, a signed cgroup value) |
| 8063c4229 | Fixes from the first GCC ASan matrix run (a platform test's motion count, the held-arrow decay in debug trees, the client keeps the GL library loaded) |
| def66d646 | C: the compositor's socket found in the session's runtime directory (the display runs had fallen back to X11) |
| the next | Docs: this record, design section 13, the handoff, platform status |

### The findings and their fixes

**A. The engine never told it is active (Fable 1).** `SDL3Window::adopt`
records the window's focus before the engine exists, and SDL sends no event
for a focus the window already has; WinMain's `CreateGameEngine` calls
`engine->setIsActive(isWinMainActive)`, the native one did not, so a client
whose window had the focus from the start stayed inactive and
`canOpenQuitMenu()` kept the in-match quit menu closed (Fable's gdb run of
the client: `hasFocus()` 1, `isActive()` 0 at frame 300). Fixed: the
native `CreateGameEngine` sets it from `g_input->hasFocus()`. Check: the
300-frame frame tests of both games now run with the window shown
(`RTS_W3D_SHOWN_WINDOW=1`; SDL's offscreen driver: nothing on a display),
focused from its creation; `checkInput`'s focused path requires the engine
active from the start and Esc to open and close the quit menu. Old code:
"focus 1, active 0", the menu never opened (both games). The 1500-frame
runs keep the hidden window's path (the focus gained by an event).

**B. Motion floods dropped buttons (Fable 2).** Every motion took one of
`SDL3Mouse`'s 256 queue slots and a full queue dropped what followed;
Windows coalesces WM_MOUSEMOVE. Fixed: a motion replaces a motion queued
last (never passing a button or wheel event). Check (`native_sdl3_input`):
300 motions, a press, two motions and a release in one pump arrive as 4
events, the press second and the release fourth (old code: 256 events, no
press or release). Its older check of `Mouse::update` now expects the three
motions before a press coalesced (2 events, not 4).

**C. The launcher (Fable 3, 4; Astra 2, 3, 4).** `--dev-bind / /` left
everything but the install writable; the scratch directory was made
(`mkdir -p`) before the check that it is not inside the install; links in
the scratch directory carried the setup's writes out of it; output paths
from the environment reached the game; `--no-sandbox` tested only the
install directory and `Data`. Now (`Tests/Native/tools/native_client.sh`):
`--ro-bind / /` with a new `/dev` and `/proc`, the GPU's nodes (`/dev/dri`,
`/dev/nvidia*`) and the scratch directory bound writable, nothing else;
the compositor's socket (absolute `WAYLAND_DISPLAY`), X11's (`DISPLAY`,
`XAUTHORITY` set to the real `~/.Xauthority` when unset, since `HOME`
moves) and the sound server's (`PULSE_SERVER`, `PIPEWIRE_RUNTIME_DIR` at
the real runtime directory) stay reachable read-only (connecting to a
socket on a read-only mount is allowed); `RTS_CRC_DUMP_PREFIX`,
`RTS_REGISTRY_FILE` and the driver's `RTS_HEADLESS_RUN_DIR`,
`RTS_ISOLATION_TEST_WRITE`, `RTS_ASSET_BASELINE_RECORD` refused (exit 2;
found by reading every `getenv` of the engine, the device layers and the
driver), the libraries' cache and log paths (`MESA_SHADER_CACHE_DIR`,
`MESA_GLSL_CACHE_DIR`, `__GL_SHADER_DISK_CACHE_PATH`, `ALSOFT_LOGFILE`)
and every other inherited `RTS_*` variable left out; the scratch directory
resolved (`realpath -m`) and checked both ways against the install before
anything is made, its `home/` folders refused when they are links, and
made inside the same sandbox; without a usable bwrap (none, or
`--no-sandbox`) the client runs only when `find INSTALL -writable` finds
nothing (and every part of the install can be listed).
`native_client_launcher` (new; a stand-in client script in place of
`generalszh-native`): 19 checks, among them a write outside the scratch
directory and into the install fail with EROFS, a client exiting 5 on that
makes the launcher exit 5, paths with spaces reach the client intact (its
working directory, `HOME`, `TMPDIR`, its arguments), an install-local
scratch directory (also through a link) refused with nothing created,
`scratch/home` and `scratch/home/data` links out of it refused with nothing
written where they point, `RTS_CRC_DUMP_PREFIX` refused before the client
runs, an inherited `RTS_*` variable left out, a partly writable install
refused before the client runs with `--no-sandbox` and without bwrap
(`RTS_NATIVE_CLIENT_BWRAP` names a missing one), a read-only install run
both ways. The batch 38 launcher fails 11 of the 19.

**D. Screenshots (Fable 5).** `W3DScreenshot.cpp` appends `"Screenshots\\"`:
natively a folder `Screenshots\` and a file `Screenshots\sshot_...png` beside
it. A native shadow patch (`w3dscreenshot-folder`) writes `/` instead (the
shim's `CreateDirectory` and stb_image_write's file name both take the
path); the Windows file is unchanged. Checks: `client_smoke.sh` requires
`Screenshots/sshot_*.png` and no name with a backslash in the user data,
the driver's screenshot check (frame tests) the file in a folder named
`Screenshots`; old code: none found, two backslashed names.

**E. The client's version (Fable 6).** `W3DNativeMain.cpp` and the test
driver made `TheVersion` without WinMain's `setVersion`: 1.0 (number
0x00010000) for both games. Both now call it with the game's `VERSION_*`
(the `BuildVersion.h` and `GeneratedVersion.h` the game's
`Main/CMakeLists.txt` writes into the build tree;
`rts_native_game_version`): Zero Hour 1.4.601 (0x00010004), Generals 1.8.601
(0x00010008; a VC6 build of this tree writes 1.7.601). Checks: the driver
prints and checks the version after init; `client_smoke.sh` the client's
(both failed on the old code). The replays and pins hold: the version goes
into the replay header and the executable CRC, not into a logic CRC; the
-O2 tree's `native_retail_{zh,generals}_windows_replays`, the replay, CRC
word and baseline tests passed unchanged with it.

**F. Mouse positions on a stretched window (Fable 7).** The GL device
presents the back buffer stretched over the window's pixels; `SDL3Mouse`
delivered window pixels. The event loop now gives `SDL3Window` the presented
size (the GL device's back buffer) at each pump; `SDL3Mouse` scales positions
to it and the text input area is scaled back the same way (stretched both
ways, no letterbox). Check (`checkInput`, both window paths, both games):
the window resized to 1200 x 900 by `SDL_SetWindowSize`: a motion to
(600.75, 450.75) is the engine's (400, 300), a click where the radar's point
shows moves the camera to that point exactly; back at 800 x 600, 1:1. Old
code: (600, 450), the click missed the radar.

**G. The cursor files and the OS cursor (Fable 8; Astra 1, 5, 6, 8).**
`AniCursor::cycleMs()` summed in 32 bits: Fable's case (256 steps at the
0xFFFFFF ms clamp and 16 of one jiffy) and Astra's (256 rates of
UINT32_MAX, one of 15, six of 0) sum to 2^32 and wrapped to 0, a division
by zero in `stepAt`. Now 64 bits, a zero cycle guarded. The RIFF reader
clamped a declared length past the data and ignored trailing bytes: now the
chunks must tile the file exactly (pad bytes included, partial chunk and
icon headers refused) and the RIFF length must be the standard one (size -
8) or, as every one of the 52 retail cursors of both games declares it,
the whole file's size (refusing that would refuse the retail files).
A one-step sequence naming frame 1 showed frame 0 at frame 0's hot spot in
the OS display: `planOsCursor` now gives the step's frame and hot spot, and
refuses an animation whose frames have different hot spots (one SDL cursor
has one); all 52 retail files plan. `native_ani_cursor`: both 2^32 ms cases
(their steps found across the wrap), seven RIFF layouts, every truncation
of a retail-length file, three OS plans (9 failures on the old code).
When SDL could not make a cursor, `applyCursor` hid the OS cursor, recorded
the cursor as shown and drew nothing, and tried again every frame;
`SDL_SetCursor`'s failure was ignored. Now such a cursor is drawn by the
engine (the OS display's fallback), the failure recorded in its slot, not
retried. Check (`checkCursor`): creation and `SDL_SetCursor` failures
injected (`W3DNativeMouse::injectOSFailure`): the cursor drawn (100 % of its
pixels in the frame), no further attempt in 10 frames, the OS cursor back
when SDL works (old code: nothing drawn, 6 creations, 10 more in 10 frames).
SDL 3.4: `find_package(SDL3 3.4 REQUIRED CONFIG)` and a compile-time check
in `W3DNativeMouse.cpp`; no static-frame fallback is kept (the decision:
the animated OS cursor is the retail look, and 3.4 is what this machine and
current distributions ship).

**H. Memory and cgroups (Astra 7).** The cpudetect shadow's figures ignored
cgroup limits. Now the total is the smaller of the RAM and the smallest
limit of the process's cgroup and its ancestors (v2 `memory.max`; v1
`memory.limit_in_bytes` of the memory hierarchy, 2^62 and more being none),
the available part at most what that cgroup's limit leaves after its use;
unreadable files, `max`, 0 and non-numbers are no limit.
`native_cpu_detect`: nine fixture trees (v2 constrained, nested, unlimited,
a namespace's root, unreadable and absurd values, no cgroup file, v1
constrained and unlimited, use past the limit), the host's 66,963,169,280
bytes kept exactly when unlimited; and the process's own figure against
its limits read independently. The old code failed that under
`systemd-run --user --scope -p MemoryMax=3G` (and in this machine's agent
slice, limited to 62,668,201,984 bytes). The detail level stays Low
natively (the chipset, not the memory).

**I. Minimised (Fable 9).** The shim's `IsIconic` was always FALSE and
`SDL3Window::isMinimized` had no consumer, so a single player game kept
running minimised. The event loop sets the HWND's minimised state after
each pump (`d3d8shim::setMinimized`), `IsIconic` answers it, and
`W3DNativeGameEngine::update` ports `Win32GameEngine::update`'s wait (the
LAN serviced; LAN and Internet games and a quitting engine go on; the
volume set again afterwards). Check: the 1500-frame frame tests of both
games minimise the window at engine frame 600 by a pushed
`SDL_EVENT_WINDOW_MINIMIZED` and restore it after 30 service passes
(`RTS_W3D_MINIMIZE_AT`): logic stays at frame 600 over the passes (old
code: 600 to 629), and the skirmish's CRC lines still equal the headless
run's (15 of 15). `native_d3d8_shim_win32` checks `IsIconic` against
`setMinimized`.

**J. A key held across a focus change (Astra).** `SDL3Window::onFocus`
dropped the queued key events and `Keyboard::resetKeys` released only the
modifiers; LookAtTranslator keeps its own arrow state, so an arrow down,
the focus lost and back without the release kept the view scrolling. Now
`SDL3Keyboard::releaseHeldKeys` puts a key-up message on the stream for
every key the engine holds down (the modifiers are `resetKeys`' own) when
the focus goes. Checks: `checkInput` (both games): the arrow held across
the focus round trip: the view stops (old: still scrolling, 13.9 moved in
10 frames); `native_sdl3_input`: the left arrow and W held when the focus
goes give one key-up each (none on the old code).

**K. The tests (Fable 10).**
- The shell maps' assertions: `kShellMapAssertions` allowed two messages by
  substring, any number. Fable traced both to retail logic: the Patriot's
  assisted-targeting laser (`AssistedTargetingUpdate` makes the laser
  object at the requesting Patriot; `LaserUpdate` moves its drawable to the
  laser's parent, the assisting Patriot; `validatePos` compares exactly),
  and an immobile unit attacking a target out of range (aim -> chase ->
  pursue, whose `computePath` fails and returns success for an immobile
  unit -> approach, success since `canPursue` -> aim) until StateMachine's
  re-entrancy guard returns STATE_FAILURE. That return is game logic in
  every build (the release build too: only the assertion is compiled out),
  so the allowance does not change logic; what is pinned is that each
  occurrence is that logic: a laser object at one Patriot battery whose
  drawable stands at another; the unit whose update raised the loop
  (GameLogic's current update module, read through an explicit
  instantiation, its object found among the objects' behaviour modules)
  immobile and attacking. Every occurrence is counted by kind, unit and
  logic frame and reported; a self-test raises the loop's assertion outside
  any update and must see it refused (the substring rule accepted it).
  GCC ASan: Zero Hour's shell map 52 to 78 a run (Patriot lasers 40-58;
  loops by the Humvees 276 and 277 and the Paladin 275, from logic frame
  391); Generals' shell map raised neither.
- The hidden client smoke test: glvnd chose NVIDIA's EGL despite
  `LIBGL_ALWAYS_SOFTWARE` (the runs reported "GL NVIDIA GeForce RTX 3090").
  The test names Mesa's EGL vendor file; `client_smoke.sh` checks the
  hidden run's GL is llvmpipe.
- `checkMenu`'s two real-time waits of 3000 (seconds, beyond ctest's 900 s
  timeout) are 120 s.
- The cursor's channel order: the texture check read back with the
  writer's own swap. A synthetic cursor, left half red and right half blue,
  put in place of the shown one (`W3DNativeMouse::replaceCursorFile`), must
  be red | blue in the frame read back (336 of 336 pixels each). A mutant
  swapping the writer and the reader together is killed by it alone.
- The suppressions: `vptr_check:MapperClass` (every mapper type,
  everywhere) and `float-cast-overflow:GadgetVerticalSliderSystem` (six
  conversions, two unclamped) are gone. Native shadows instead:
  `w3dghostobject-mapper` (both games' `disableUVAnimations` takes the
  mapper as `TextureMapperClass`: the same virtual `Mapper_ID` through the
  object's own vtable, no downcast) and `slider-ftol-*` (the six
  conversions through `nativeFtol`, VC6's `__ftol` value on every target:
  INT_MIN for NaN, the infinities and out of range, as on x86; arm64 gave 0).
  `native_shadow_slider_ftol` (new) compiles the helper and the original
  conversion with `-fsanitize=float-cast-overflow`: 14 values right without
  a report, the original's NaN reported. The GCC ASan menu tests pass
  without the vptr suppression, the Clang ASan ones without the
  float-cast-overflow one (W3DPowerDraw's stays: not in the review).

### Test strength

Hand mutants of the new code (`build/b38b-runs/mut/set_b38b.py`, each
applied to the source, built, the tests that should see it run, reverted;
the -O2 tree, the GCC ASan tree for the sanitizer and assertion ones), 41:
40 killed, 1 equivalent. By finding: A (the engine's focus not set), B (no
coalescing; coalescing past a button), C (the launcher: `--dev-bind / /`
back, the link check gone, an output variable allowed, inherited `RTS_*`
kept, the install's writability tested at its top only, the scratch
directory not resolved, the link check and the sandboxed setup both gone),
D (the backslash back), E (no `setVersion`), F (no scaling; no presented
size), G (a 32-bit cycle; any RIFF length; partial chunk and icon headers
skipped; pad bytes unchecked; the OS plan's frame 0 and its hot-spot check;
no drawn fallback; retries; `SDL_SetCursor`'s failure ignored), H (no
cgroup limit; v1 ignored; the leaf only; the use ignored; the reader's
number check), I (`IsIconic` FALSE; the state not set; no wait), J (held
keys kept; the modifiers released twice), K (the slider's helper
returning the undefined conversion; both channel swaps together, which only
the new red | blue frame check sees; the hidden smoke's EGL vendor; the
ghost object's downcast back, killed by GCC's vptr check; the shell maps'
allowance by substring, and any unit allowed, both killed by the pins'
self-test). Three survived the first round and got stronger checks: the
fallback flag (the check looked six frames late: now the frame SDL fails
in), the retry guard (a second guard in `applyCursor` made it redundant:
removed, one rule in one place), the cgroup reader's first-character test
(a fixture of "+N" and " N" values). The equivalent one: an extra
unsandboxed `mkdir` of the scratch folders after the sandboxed setup,
which no link can reach since links are refused before it (two layers of
one defence; removing both is killed).

The four mutation scripts' patterns match (`--check`: render backend 37,
D3D8 shim 197, WW3D2-native 24, GL 154, 0 wrong). Only the D3D8 shim's
mutated files changed (`WinUser.cpp`'s `IsIconic`): its `w07-iconic`
pattern follows the new code, `w07b` (IsIconic ignores the state) and `w07c`
(setMinimized stores nothing) are new, and the script was run again in
full (`--config asan`): PASS, 197 mutants, the three IsIconic ones killed
by `native_d3d8_shim_win32`'s new check. The render backend's, the GL
backend's and WW3D2-native's mutated files did not change: `--check` only.

Fail-first evidence for the suppressions, in the trees concerned: the
ghost object's downcast put back (GCC ASan) fails the Zero Hour menu test
with UBSan's "downcast of address ... which does not point to an object
of type LinearOffsetTextureMapperClass"; the slider's helper made to
convert directly (Clang ASan) fails it with "-nan is outside the range of
representable values of type 'int'" at the shadow's line.

### Windows text

Changed for Windows: nothing. The batch's code changes are native-only
files (SDL3Device, W3DNativeDevice, the D3D8 shim), native shadow patches
(`NativeShadow.cmake` returns on WIN32; the shadowed W3DScreenshot.cpp,
GadgetVerticalSlider.cpp and both W3DGhostObject.cpp are unchanged),
`PlatformDevices.cmake`'s SDL3 version (only with `RTS_BUILD_SDL3_DEVICE`),
`Tests/Native` and docs. Checked as batch 38 did, with one difference: the
base hashes were taken at 11a483d8a in this worktree before any edit
(`windows_epp_hash.py` over MinGW i686 debug and release trees configured
from batch 38's cache settings, then deleted), and the same trees made
again at the end hashed HEAD (def66d646): no source swap. Debug 2035
units, release 2035, none failed to preprocess; in each three differ:
the two WinMain units with equal byte counts (`__TIME__`; neither includes
any of the 52 files this batch changed outside docs: their `-M` inputs,
769 and 766, checked against the list) and `resources/gitinfo.cpp`, the
generated file holding the commit (its SHA, date and revision count: the
trees were configured at different commits).


### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three runs)
in trees made for this batch from the presets with batch 38's options, at
most two at a time, each deleted after its run (build/b38b-*); builds
`-j8`; HOME, XDG_* and TMPDIR in build/b38b-runs/home (DISPLAY and
WAYLAND_DISPLAY unset); the retail installs named by `RTS_RETAIL_*_DIR`
and only read. The label `display` is left out (run separately, below).

| Configuration | Commit | Passed | Skipped | Failed |
| --- | --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 8063c4229 | 154 of 154 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | def66d646 | 154 of 154 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 8063c4229 | 157 of 157 | 0 | 0 |
| GCC -O2, GL off (render backend on) | def66d646 | 139 of 139 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | def66d646 | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | def66d646 | 92 of 92 | 0 | 0 |

Two tests more than batch 38 in each tree with GL
(`native_client_launcher`, `native_shadow_slider_ftol`), two with GL off
and in the default tree. Between 8063c4229 and def66d646 only the launcher
and its test changed: `native_client_launcher` and the four client smoke
tests passed again in both of those trees at def66d646. The first GCC ASan
run (at 7beb7b9cb) failed six tests, all from this batch's own changes:
`native_platform_devices` (it still counted three motions in one pump as
three events), the four frame tests (the held-arrow check's decay
tolerance was -O2's) and `native_retail_zh_client` (the hidden run, now
really on llvmpipe, reported Mesa's allocations at exit with unknown
frames: the client unloaded Mesa; it now keeps the GL library loaded, as
the driver does); fixed in 8063c4229. Every pin holds in every tree; the
-O2 tree's Windows replays and CRC pins pass with the game's version set.

### The display tests

`native_retail_{zh,generals}_client_display` (label `display`) ran on the
session's Wayland display (Hyprland, NVIDIA RTX 3090) from the -O2 tree:
the first run passed but its clients came up on SDL's x11 driver
(Xwayland), where batch 38 had wayland. The cause: ctest gives every test
its own `XDG_RUNTIME_DIR` (the instance lock), the launcher looked for the
Wayland socket only there, and passed the relative `WAYLAND_DISPLAY` on,
which SDL then looked for in the scratch runtime directory (past the 108
bytes of a socket's name). Fixed in def66d646 (the session's
`/run/user/UID` searched too, an unresolvable name not passed on; two new
`native_client_launcher` cases); the second run passed on the wayland
driver, both games (600 frames, the screenshot, a clean exit, the install
unchanged). The user was playing the client on the same display around
the first run (once in the test's window, once from the main checkout's
own build with its own scratch directory); every check of both runs
passed.

### Not done, and what is next

- Not reviewed: this batch.
- Not verified, as in batch 38: real input devices and input methods (only
  pushed SDL events), the OS cursor's look on a display, sound through a
  device, movies, full screen, macOS, Windows. The minimised wait and the
  focus are checked with pushed SDL window events, not a compositor's.
- The detail level stays Low natively (no known chipset); the cgroup
  limits do not change that on this machine.
- Next: renderer-backend-design.md, section 13, "Next step" (TrueType
  text, the chipset class, FFmpeg movies with OpenAL, OpenAL by default,
  full screen and high density, a skirmish by hand).

## Batch 39: from the menus into a match (2026-11-20)

On the worktree branch `t3/native-skirmish-crash-fixes`, from 11a483d8a
(batch 38's tip), with `port/64bit-review-fixes` at 7ec345836 (batch 38b)
merged in at 0de385474. Prompted by a hands-on run of the client on a real
Wayland display (the install read-only through the launcher, a scratch
HOME): (1) vanilla Generals "could not get into a game": the process ended
with status 139 (SIGSEGV) and printed nothing, after the menus; (2) Zero
Hour's text looked squished, the options menu's labels overlapped (the
shim's bitmap font); (3) a resolution chosen in the options menu
(Options.ini's `Resolution = 2560 1440`, the window still 800 x 600) left
the menus unclickable on the next start (batch 38b's stretched-window fix;
verified here, not repeated). Not pushed, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| edcb9d0f8 | `checkMatch` (Headless/w3d_match.cpp): from the main menu into a skirmish and out by pushed SDL events; `native_retail_{zh,generals}_w3d_match` (reproduced the crash) |
| bf772c677 | Native shadow of Generals' QuotedPrintable.cpp (the crash's cause); `native_quoted_printable_generals` |
| 4864aa4a3 | The match test waits for the control bar and the command card, leaves by the score screen's OK and the setup's BACK, checks the GL device's report; a Generals AI data assertion listed |
| 8ed7c0048 | `native_retail_{zh,generals}_w3d_campaign` (the USA campaign's first mission); a data assertion, the shroud's pinned, two engine leaks suppressed for these tests |
| c5c9cc277 | The fatal-signal report (FatalSignal.{h,cpp}), the launcher's "died of signal N"; `native_retail_{zh,generals}_client_signal_{6,11}` |
| ad57b42e3 | Characters above U+FFFF: typed as surrogate pairs (SDL3Window), drawn as U+FFFD (a native shadow of render2dsentence.cpp) |
| 0de385474 | Merge of `port/64bit-review-fixes` (batch 38b) |
| 037fb2029 | The shim's GDI text with Arial's metrics, glyphs area-sampled into each advance |
| 66d43fb07 | `native_client.sh --raise` (38b's launcher drops inherited RTS_* variables) |
| 4dc14a745 | `native_retail_zh_w3d_match_stretched`: a stored 2560 x 1440 resolution in an 800 x 600 window |
| (docs) | This record, design section 13, the handoff, platform status |

### Reproducing the crash without a person

`checkMatch` (w3d_frame.h; the driver's init mode with
`RTS_W3D_MATCH=skirmish|campaign`) drives the engine only through SDL
events pushed into the hidden window's queue, at positions taken from the
engine's own objects: a button's centre from its `GameWindow` screen
rectangle, a unit's from its projected position, a ground point from a
world position 150 units from the unit (with nothing selectable on it).
A click is a motion, a hover until the menus' transitions end (a click
during one is ignored, as for a player: hovering a faction button starts
its logo's), then the button down and up. The skirmish: SOLO PLAY,
SKIRMISH, the setup's START (the human against the setup's default AI on
its default map, Alpine Assault; the factions random, by the setup's tick
count seed), the map loaded; the local dozer (or worker) selected, the
first enabled, affordable construction on its command card clicked (a
power plant where there is one), placed by clicks on the ground near it,
built; a unit trained at the command centre; a unit moved; 5400 logic
frames (three minutes of game time) in all; the GL device's report clean;
the control bar's OPTIONS, EXIT GAME, YES, the score screen's OK (back to
the skirmish setup, as on Windows), its BACK, the main menu's EXIT GAME.
The campaign: SOLO PLAY, USA, MEDIUM, the first mission loaded, 1800 logic
frames of its opening cinematic, out by ESC (the control bar is hidden
then), YES, the score screen, the main menu. On the skirmish setup the
test also types into the player's name (below).

The first run of the Generals skirmish reproduced the report: a SIGSEGV
when SKIRMISH opened the setup (GCC ASan):

    #0 FontCharsClass::Get_Char_Data(wchar_t)          render2dsentence.cpp:1301
    #1 FontCharsClass::Get_Char_Data(wchar_t)          (the alternate Unicode font)
    #2 FontCharsClass::Get_Char_Spacing(wchar_t)
    #3 Render2DSentenceClass::Allocate_New_Surface
    ...
    #9 GadgetStaticTextSystem / GadgetStaticTextSetText
    #12 SkirmishGameOptionsMenuInit                    SkirmishGameOptionsMenu.cpp:1261 (the map's display name)

### The failures found, and their fixes

1. **Generals' map names (the user's crash).** The map cache's display
   names come from MapCache.ini through `QuotedPrintableToUnicodeString`.
   Zero Hour's QuotedPrintable.cpp carries its Unicode forms as UTF-16
   units since the port (731d3146b); Generals' own copy was never ported:
   its decoder writes the decoded bytes into a `WideChar` buffer two bytes
   per character, which natively (4-byte `wchar_t`) packs two UTF-16
   units into one character ("Al" as U+006C0041). Those characters, above
   U+FFFF, reached `FontCharsClass::Get_Char_Data`, whose Unicode table is
   indexed by 16-bit values (`Grow_Unicode_Array` truncates the character
   to `uint16`; the index `ch - FirstUnicodeChar` then runs far past the
   table). Zero Hour and Windows never see such characters. Fixed by a
   native shadow of Generals' QuotedPrintable.cpp (Windows text unchanged):
   the two Unicode forms renamed and unused, Zero Hour's appended, and the
   decoders bounded (`QuotedPrintableToAsciiString` wrote past its 1024
   bytes for long input: a bug on every platform, fixed in Zero Hour's
   copy). `native_quoted_printable_generals` runs Generals' copy against the
   Windows reference Zero Hour's test uses: failed before ("0048" for
   "004800E9006C...", then the long input's overflow), passes. Not found
   by any earlier test: the headless drivers start skirmishes without the
   setup menu, the menu tests stopped at SOLO PLAY.
2. **Any character above U+FFFF crashed the font (both games).** The same
   overflow from any source: SDL's text input delivered an emoji typed
   into a text entry (the player's name, the chat) as one code point, and
   `LegacyUnicode::decode` turns a file's or the network's surrogate pair
   into one. `checkMatch` types U+1F600 into the skirmish setup's name
   entry: a heap-buffer-overflow in `Get_Char_Data` in Zero Hour before.
   Fixed twice: `SDL3Window` sends a character above U+FFFF as a UTF-16
   surrogate pair (two GWM_IME_CHAR, as WM_CHAR delivers it on Windows;
   `native_sdl3_input` pins the pair), and a native shadow of
   render2dsentence.cpp draws a character above U+FFFF as U+FFFD (one
   comparison, always false for Windows' 16-bit `WCHAR`: a 64-bit bug in
   shared code, fixed natively by the shadow as the brief prefers). The
   test also sets a name holding U+1F600 whole and draws it.
3. **The test's own first attempts** (not engine failures): the command
   card read before the control bar switched context, a command button
   clicked while the bar was still sliding in (at y 1131 of 600), a click
   on USA during its logo's transition, a wait for "all transitions
   finished" that never came after USA (the difficulty group's type-text
   transition of "Select Difficulty" reports finished only for a text of
   30 characters or more: the engine's, the buttons take clicks
   meanwhile), the score screen's OK returning to the skirmish setup (the
   retail flow), a move target on the structure just built, GLA's new
   worker standing on the old one, placement offsets at 2560 x 1440.
4. **Debug assertions met on the way** (counted, each traced):
   `China Apply Anti Tank Attack Priority0` (Generals' AI data, as the
   listed `...1`); `No player restrictions specified for
   'CameraRadioChatter'` (Generals' Speech.ini: `Type = ui` only; the
   USA campaign's first mission plays it); `ReAcquire of existing shroud
   textures` (leaving a match for the shell map: after the game's terrain
   reset the tactical view's update changes the terrain draw size once
   more, `setTerrainDrawSize` resets and initializes the shroud for the old
   map, and the shell map's load initializes it again without a reset;
   shared code, nothing native; pinned to a map's load, beside batch 38b's
   two shell-map pins). The first two are in the retail list, the third in
   `kShellMapAssertions`.
5. **Two engine leaks** (LeakSanitizer, both games' shared logic, every
   platform; Windows' memory pools hide them): `AIStateMachine::clear`
   sets `m_goalSquad` to null without `deleteInstance` (the squads
   `setGoalTeam` makes for a script's team attack, the campaign's AI), and
   the shroud's second initialization above overwrites its fog buffers.
   Not fixed (logic code; a leak, not a crash): suppressed for the
   menu-to-match tests only (`Data/w3d_match.lsan.supp`, appended to the
   GL stack's suppressions).

After these, both games run the skirmish and the campaign start to their
end with no crash, no GL error, no sanitizer report beyond the documented
suppressions (GCC ASan+UBSan; the matrix below).

### Bink, audio and strings

Nothing stops a match natively. The campaign's load screen asks
`TheVideoPlayer` for the mission's movie; the native player opens nothing
(no `binkw32.dll`), and `SinglePlayerLoadScreen::init` then hides its
progress bar and loads the map without a movie, the path a missing movie
takes on Windows (the mission's own opening is an in-engine cinematic and
plays). Audio is the device-free manager by default (the OpenAL one by the
launcher's `--audio openal`); "Unknown Audio name" lines are the retail
data's. Strings: the setup's colour boxes show "???" (`GUI:???`, the retail
string for a random colour) and the score screen logs `MISSING:` for its
labels' default texts ("Units Built", ...), the engine looking up window
texts the string tables do not hold; neither is native.

### The exit without a word

`W3DNativeDevice/FatalSignal.{h,cpp}` (native only; installed first thing
in the client's `main`): SIGSEGV, SIGBUS, SIGILL, SIGFPE and SIGABRT write
`client: fatal signal N (SIGNAME)` with the faulting address (or the
sender), then glibc's backtrace (the client exports its symbols:
`ENABLE_EXPORTS`, so frames name `GameMain`, `GameEngine::execute`, ...;
`addr2line` gives the rest), on an alternate stack with only
async-signal-safe calls, then restore the default action and raise the
signal again (the status and a core dump stay as they were). Under
AddressSanitizer or ThreadSanitizer only SIGABRT's handler is installed
(the sanitizers report faults better). `native_client.sh` prints
`native_client.sh: the client died of signal N (SIGNAME)` for statuses
129-159 (bwrap passes 128 + N on). `native_retail_{zh,generals}_client_signal_6`
(every build) and `_11` (builds without ASan/TSan) run the hidden client
through the launcher with `--raise 200:SIG` (`RTS_NATIVE_CLIENT_RAISE`:
the signal raised at frame 200): the report, a backtrace naming
`GameMain` and `GameEngine::execute`, the launcher's line and status 128 +
N. With the handler off they failed (status 134, no report, no line).

### Fonts

What the engine asks for: `FontCharsClass::Create_GDI_Font` calls
`CreateFont(-MulDiv(points, 96, 72), width, ...)` for the faces the windows
name (at 800 x 600, a Zero Hour skirmish loads 22: Arial 8, 10, 12 and
14 points regular and bold, "Generals" 15 and 20, which it maps to Arial
with `width = 0.4 x height`, Times New Roman 10-14, Courier 10, Tahoma 8,
FixedSys 8; Generals adds Placard MT Condensed 14 and 20; the sizes grow
with the resolution), lays text out by
`GetTextExtentPoint32W` per character (`Get_Char_Spacing` is the extent:
the `PixelOverlap` columns it adds are only copied, for overhangs) and
keeps the rasterized coverage as the glyph's alpha (A4R4G4B4).

How the shim's font differed: every character advanced by six columns of
its 5 x 9 bitmap, scaled by whole pixels (`round(height / 9)`
vertically, `round(width / 6)` or the same horizontally). At the menus' 12
points (a 16-pixel em) that is a 20-pixel cell and 12 pixels a character,
where Arial's cell is 18 and its average advance 7 (`i` 4, `m` 13): the
options menu's "Alternate Mouse Setup" took 252 pixels where Windows takes
about 162, and ran into "Double Click Guard". The "Generals" fonts asked
for an average width of 0.4 em got a horizontal scale of 1 under a
vertical one of 2: five-pixel glyphs at a six-pixel pitch under
twice-tall rows, the "squished" look.

The cheap, correct part, done (037fb2029; the shim only): GDI's metrics
and extents are Arial's. The em from the height (negative: the em;
positive: the cell); the cell, ascent, descent and internal leading from
Arial's Windows metrics (usWinAscent 1854, usWinDescent 434 of 2048: an
18-pixel cell, ascent 15, at 12 points, as GDI gives); each advance
Arial's, regular or bold, which are Helvetica's widths (Adobe's Core 14
AFM files; Liberation Sans has the same); a width asked for is the
average character width (tmAveCharWidth), the horizontal em from it. The
5 x 9 glyphs are area-sampled into their advance: each column 82 % of a
fifth of the advance (at least a pixel), the ink centred on a whole
pixel, seven rows over Arial's cap height, the descender rows within the
descent; grey coverage at the edges (as `ANTIALIASED_QUALITY`), bold
widened by a pixel per column. The options menu's labels no longer
overlap; text runs as long as on Windows within rounding (GDI's hinted
advances can differ by a pixel per character at small sizes). The glyph
shapes stay the bitmap font's.

TrueType, next (not done: the cheap fix was possible): stb_truetype (one
public-domain header) behind the same `CreateFontA` / `ExtTextOutW`, with
the Liberation fonts (SIL OFL 1.1, metric-compatible: Sans for Arial and
"Generals", Serif for Times New Roman, Mono for Courier and FixedSys; Tahoma
by DejaVu Sans, not metric-compatible). What it needs: the font files
(found through fontconfig's paths or shipped beside the client; the
install has none), a face map, the glyph cache per font and size,
GDI's rounding of advances (TrueType hinting, which stb_truetype does not
do: unhinted text at 8-10 points is softer than Windows'), the alternate
Unicode font ("Arial Unicode MS" for characters outside Latin-1: a CJK
face), and tests pinning metrics against Windows' numbers for a few sizes.
The metric layer written here stays (the widths would come from the
files). Roughly a batch.

### The stored resolution larger than the window

`native_retail_zh_w3d_match_stretched`: the driver writes
`RTS_W3D_OPTIONS_INI` ("Resolution = 2560 1440") into the run's user data
before the engine starts, the test makes the window 800 x 600
(`RTS_W3D_MATCH_WINDOW`), and `checkMatch` pushes its clicks in window
coordinates (the engine's pixel times the window's pixels over the back
buffer's, over the display's density). The engine runs at 2560 x 1440
(the back buffer) in the 800 x 600 window; the main menu, SOLO PLAY,
SKIRMISH, typing, START, the command card, placement, a move, the in-game
menu, EXIT GAME and the main menu's EXIT GAME all work by clicks (after the
merge of 38b's fix; 300 logic frames).

### Test strength

Each fix failed first (logs in the worktree's build/b39-runs/proof): the
Generals skirmish (SIGSEGV in `Get_Char_Data` before the shadow),
`native_quoted_printable_generals` (Generals' copy against the Windows
reference), the typed U+1F600 (a heap-buffer-overflow in Zero Hour before
SDL3Window's pairs and the font's shadow), the signal tests (with the
handler off: status 134, no report, no launcher line), the stretched
window (batch 38b's own test is its fail-first; here it runs end to end
after the merge). The shim's GDI tests were rewritten for Arial's metrics
(metrics and extents pinned to Arial's numbers, every advance against an
independent copy of the widths, every glyph inside its box and drawn, the
'A''s rows, grey edges, bold heavier, bottom-up sections, the 32-bit alpha
byte, the glyph table against the reference); the D3D8 shim's mutation
table carries the batch 35 GDI mutants moved to the new code and six new
ones (`--check`: 203, 0 wrong), and its 24 GDI and font mutants were run
(`--config o2 --only g*,f*`): PASS, all killed. The other three mutation
scripts' files did not change.

### Windows text

Changed for Windows: nothing. The batch's code is in native-only files
(W3DNativeDevice, SDL3Device, the D3D8 shim), native shadow patches and
NativeShadow.cmake (Generals' QuotedPrintable.cpp and render2dsentence.cpp
themselves unchanged), Tests/Native and docs. Checked with
`Tests/Native/tools/windows_epp_hash.py` in MinGW i686 debug and release
trees configured in this worktree from batch 38b's cache settings (the
generated files made once): HEAD hashed, then every modified code file
since 11a483d8a (38b's and this batch's) checked out at 11a483d8a in the
same trees (new files left in place: no Windows unit names them), hashed
again, restored (build/b39-runs/epp-swap.sh). Debug 2035 units, release
2035, none failed to preprocess; in each only the two WinMain units differ,
with equal byte counts: `__TIME__` (the release Zero Hour WinMain
preprocessed twice two seconds apart differs; twice with `__TIME__` fixed
is identical). (Batch 38b's base hashes could not be reused: the
preprocessed text holds the worktree's path through `__FILE__`.) The trees
were deleted afterwards.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three
runs) in trees made from the presets at 4dc14a745 (the GCC ASan tree) and
6437ab67a (the others: the same code, its first docs commit), at most two
at a time,
each deleted after its run, with batch 37's options; the -O2 tree again
with `RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j8`
(`-j6` beside another build); HOME, XDG_* and TMPDIR in build/b39-runs/home;
the retail installs named by `RTS_RETAIL_*_DIR` and only read. The label
`display` is left out (no display test changed).

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 162 of 162 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 162 of 162 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 167 of 167 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 140 of 140 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 92 of 92 | 0 | 0 |

Eight tests more than batch 38b in the sanitizer trees
(`native_retail_{zh,generals}_w3d_match`, `_w3d_campaign`,
`native_retail_zh_w3d_match_stretched`,
`native_retail_{zh,generals}_client_signal_6`,
`native_quoted_printable_generals`), ten in the -O2 GL tree (also
`_client_signal_11`), one with GL off, none in the default tree (Generals
and the client are off there: 92 as in 38b). The match and campaign tests take
4-5 minutes each under ASan (5400 and 1800 logic frames), 2-3 at -O2. Every
pin holds; the -O2 tree's Windows replays and CRC pins pass (nothing here
touches logic: the QuotedPrintable shadow changes map display names only).

### Not done, and what is next

- Not reviewed: this batch.
- What works end to end for a player now (both games; by pushed SDL
  events, hidden, llvmpipe): the main menu, SOLO PLAY, the skirmish setup
  (typing a name, START), a skirmish against the AI (selecting, the command
  card, placing and building a structure, training a unit, moving units,
  three minutes of play, the in-game menu, EXIT GAME, the score screen,
  back to the main menu), the USA campaign's first mission from SOLO PLAY
  (its opening, ESC, out), a stored resolution larger than the window, a
  crash reported. What was not done: a match played by hand on the display
  after the fix (the user's run is the next check), Generals' and Zero
  Hour's other menus (multiplayer, LAN, load game, challenge, the
  campaign's later missions and briefings), a match to its end (victory or
  defeat screens), movies (none natively), sound (device-free by default),
  the detail level (Low), full screen.
- Two engine leaks are suppressed for the match tests, not fixed
  (`AIStateMachine::clear`'s goal squad, the shroud's second
  initialization; all platforms). Fixing them touches logic (the squad) or
  the shell map's load order (the shroud): a decision for upstream code.
- The glyphs are still the 5 x 9 bitmap font's (scaled): TrueType with the
  Liberation fonts is the next step for the look (above, "Fonts").
- Next: renderer-backend-design.md, section 13, "Next step".

## Batch 40: the headless engine against the W3D engine (2026-11-20)

On the worktree branch `t3/headless-terrain-height-sync`, from 9e42c4218
(batch 39 merged into `port/64bit-review-fixes`). Prompted by finding 3 of
Fable 5.2's review of batch 39: match replays recorded by the W3D client
did not play back in the headless engine (`retail.sh zh
native_headless_engine ROOT replay-file REP`: "first CRC mismatch seen at
logic frame 2202" in one Zero Hour match, 3802 in another, a third clean),
while the W3D engine played them clean; at frame 2200 every object
position was equal and only the ground under the newest structure
(`Demo_GLAArmsDealer`) differed. The question for this batch: is the
long-standing Windows replay desync (the first check of all 16
`GeneralsReplays` replays) the same defect class? Not pushed, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| 4dd6c7192 | The headless terrain visual's `setRawMapHeight` / `getRawMapHeight` on the logic height map, as `W3DTerrainVisual` |
| 4abcfffe9 | Its `getTerrainTile` from the logic height map; `native_headless_map` checks the terrain visual |
| 81e6efb8c | `native_retail_zh_flatten_replay_{2202,3802}` (two W3D-recorded matches, 1.6 KB each), `native_retail_{zh,generals}_w3d_match_replay` (each match test's own recording played headless) |
| 75d827c62 | The Windows replay CRC pins: frames 100 and 200 of two replays |
| 4f3300d98 | The headless stand-in for `W3DDebrisDraw` is a `DebrisDrawInterface`, as `W3DDebrisDraw` |
| b90aec21c | `native_retail_{zh,generals}_engines_agree` (`retail_engines_agree.sh`): a Windows replay to its end in both engines, every CRC equal |
| aa0b85cc7 | A `NativeCliff` patch in the synthetic map (the tile check at a non-symmetric point) |
| (docs) | This record, the handoff, platform status |

### The ground under a new structure

`TerrainLogic::flattenTerrain` (Core, shared) runs when a dozer or worker
places a structure (`DozerAIUpdate::construct`, `WorkerAIUpdate`; in Zero
Hour also a structure an object creation list makes): it averages the
ground under the footprint and lowers each grid height there (a 3 x 3
stamp per sample) through `TheTerrainVisual->setRawMapHeight`;
`createCraterInTerrain` (a script action) reads and lowers through
`getRawMapHeight` / `setRawMapHeight`. `W3DTerrainVisual::setRawMapHeight`
writes the logic height map (only lowering: "prevent scissoring with
roads"), which is the map `TerrainLogic::getGroundHeight` reads in the W3D
device (`BaseHeightMapRenderObjClass` holds the same map: without
`DO_SEISMIC_SIMULATIONS`, which nothing defines, there is no separate
client map). The headless `NullTerrainVisual` (HeadlessGameEngine.cpp,
native-only) ignored the call and answered 0: the headless engine kept the
unflattened ground, and every later ground height, normal and terrain
alignment on that footprint differed from the W3D engine's (and Windows').
Now it does what `W3DTerrainVisual` does (the border offset, lower only).

The audit of the other `TerrainVisual` virtuals the logic reaches: 
`getTerrainTile` (BuildAssistant's `RestrictConstruction` check, which the
AI's placement and the construct order use) answered no tile; now the
logic height map's tile class as `W3DTerrainVisual` (the retail INI has no
terrain type with `RestrictConstruction = Yes`, so no retail CRC changes).
`getWaterGridHeight` answers no grid: the W3D device's grid comes from its
water render object, which animates the grid in the client's update; a map
enables it with a waypoint named `WaveGuide1` (TerrainLogic::loadMap).
Not ported (no replay here uses one; the retail maps are compressed inside
the BIG files, so which ones do was not checked): the headless engine and
the W3D engine differ on such a map. The rest (water transforms and
clamps, bibs, props, shoreline and track detail, skybox) only feed the
renderer. A save written by the headless engine does not hold the heights
(`W3DTerrainVisual::xfer`'s version 2 block; the headless one is the base
class's): flattened ground is lost by a headless save and load (save games
are a later item, handoff "Suggested next steps"). (Batch 46: the headless
terrain visual now writes W3DTerrainVisual's block with the heights.)

### The second difference: debris animations and the logic's random numbers

With the ground fixed, every Windows replay played to its end in both
engines (`native_w3d_engine` took about as long as the headless engine, a
minute or two per replay at -O2) gave the same CRCs, except Zero Hour's
`15-07-24_2v2v2_Emkill...`: equal through frame 5700, different from 5800
on. Object dumps (`--dump-objects-at`) in both engines, frame by frame:
equal at 5789; at 5790 only the yaw of `GenericDebris` 481 differed
(1.563 rad headless, -1.323 W3D), the debris of a terrorist thrown off a
combat bike (`OCL_TerroristFlyingOffBikeDeathStart`: `CreateDebris` with an
`AnimationSet`, `RANDOM_FORCE INHERIT_VELOCITY`, `OrientInForceDirection`).
`GenericObjectCreationNugget::doStuffToObj` picks the animation set with
`GameLogicRandomValue` only when the debris' draw module is a
`DebrisDrawInterface`. `W3DDebrisDraw` is one; the headless stand-in under
that name (HeadlessDrawModules.cpp) was not, so the headless engine drew
one random number fewer than the W3D engine (and Windows) per such debris,
and the random force, hence the yaw, came from the next number; everything
after it parted. Now the stand-in is a `DebrisDrawInterface` (the model and
animation names are dropped). The other draw-module interfaces the logic
asks for: `LaserDrawInterface` (already answered: the template width),
`RopeDrawInterface` (parameters handed to the client only, no logic
state).

### The replays now

| Replays | Before (9e42c4218) | After |
| --- | --- | --- |
| Native, recorded by the W3D client (Fable's five: three Zero Hour matches, one Generals match, the stretched-window run) | Zero Hour: first mismatch at frames 2202 and 3802 in two matches; the rest clean | All five play clean in the headless engine (5406 / 5406 frames, 55 CRCs; the stretched run 1085 frames) |
| Windows, `GeneralsReplays` (14 Zero Hour 1.04 mismatching at 112, the Golden replay at 113; Generals 1.08 at 112 and the 1v1v1v1v1v1 at 166) | First mismatch at the first recorded check; the headless and the W3D engine equal at frames 0 and 100 for 14 of the 16, different at 100 for `15-07-24_2v2v2_Emkill` and Generals' `10-54-36_2v4` | First mismatch unchanged for all 16 (same frame, same native CRC as the W3D engine's); every CRC of every replay to its end equal in both engines (7975 CRCs: 5628 Zero Hour, 2347 Generals) |

So the terrain lead is not the Windows cause. Evidence at the first check
(`--dump-objects-at 100`, every `object:` and `align:` line):

- `00-31-22_2v2_Derky` (1736 lines): the fix changes 2 lines, the normals
  under two `Tank_ChinaBarracks` the AI placed before frame 100 (their
  ground heights and every position the same), and the frame-100 CRC stays
  0xD9C721A5, the pinned value; the fixed headless dump equals the W3D
  engine's line for line. The recorded Windows CRC of that check differs
  from both.
- `15-07-24_2v2v2_Emkill` (350 lines): the fix changes 4 lines, the ground
  heights and normals of four barracks (`SupW_AmericaBarracks` x2,
  `Slth_GLABarracks`, `Infa_ChinaBarracks`), and the frame-100 CRC
  (0xDFF456EB -> 0x93513B91); fixed headless equals W3D, line for line; the
  Windows recording mismatches at frame 112 either way.

What this rules out for the Windows desync: the headless device layer as a
whole for these replays. `native_w3d_engine` runs the real W3D device
(W3DTerrainVisual, W3DTerrainLogic's heights through
`BaseHeightMapRenderObjClass`, W3DModelDraw with real bones, the W3D draw
modules, the water and bridge buffers), and it computes, for all 16
replays, exactly the CRCs the headless engine computes, from frame 0 to
each replay's end, first mismatch included. What remains is what both
native engines share: the engine code as compiled by GCC/Clang with
libstdc++ and glibc (the handoff's list: VC6 code generation, the CRT's
transcendental functions, STLport behaviour, map-load items), not the
device layer. The pins at frames 0/100/200 cannot be extended to later
frames as a match: no replay passes its first check.

### Tests

- `native_headless_map` (every tree): the terrain visual names the tile
  under a point (the synthetic map now has a `NativeCliff` patch; the
  mirrored point is grass), `getRawMapHeight` reads the logic map without
  the border, `setRawMapHeight` lowers and never raises, the terrain
  logic's ground follows. At 9e42c4218: 4 checks fail; at 4dd6c7192 the
  tile check.
- `native_retail_zh_flatten_replay_2202`, `_3802` (every tree with the
  retail data; about 20 s under ASan): the two diverging matches as
  committed fixtures, `Tests/Native/Data/zh_flatten_replay_*.rep`,
  1.6 KB each: the recordings without their 5406 per-frame
  `MSG_SET_REPLAY_CAMERA` messages (the logic hands those to the camera;
  the last one kept so the playback runs to frame 5406), commands and
  native CRCs, no asset data; the stripped and the full recording give the
  same 55 CRCs in both engines. At 9e42c4218 (ASan tree): "first CRC
  mismatch seen at logic frame 2202" / "3802".
- `native_retail_{zh,generals}_w3d_match_replay` (trees with the W3D
  client): the newest replay under the match test's root (its fixture)
  played by the headless engine, no mismatch. The match's faction and start
  position are random, so on its own this is not a fail-first test (two of
  Fable's three Zero Hour recordings failed at 9e42c4218); it guards the
  next difference of this kind.
- `native_retail_{zh,generals}_engines_agree` (label `long`; W3D trees
  without ASan, as the Windows replay tests): `retail_engines_agree.sh`
  plays Zero Hour's `15-07-24_2v2v2_Emkill` / Generals' `10-54-36_2v4` to
  their ends in both engines and requires every CRC equal (856 and 567;
  about 2.5 and 2 minutes at -O2). With the headless device at 9e42c4218
  both differ from frame 100 on; without the debris interface Zero Hour's
  from frame 5800 on.
- The Windows replay pins (`retail_windows_replays_{zh,generals}_crcs.txt`):
  frames 100 and 200 of `15-07-24_2v2v2_Emkill` (0x93513B91, 0x916139DD)
  and `10-54-36_2v4` (0xE1F684E6, 0x5EA7E503) changed, the W3D engine's
  values; the other 14 replays keep every pin. The new values held in the
  -O2 trees (GL on and off, both games) and in the default tree's debug
  build (Zero Hour; Generals is off there); the ASan trees do not run the
  Windows replays, so Clang did not check them.

Hand mutants (judged by `native_headless_map`, ASan tree): the comparison
`>` as `!=` (raises), the border left out of the set (x and y), the set
doing nothing, the get answering 0, the border left out of the get's y,
no tile, x and y swapped in the tile lookup (survived until the
`NativeCliff` patch): 7 killed. `>=` for `>` survives: equivalent (an
equal height is a no-op). The debris interface: answered by no module
(the pre-fix code) killed by `native_retail_zh_engines_agree`; answered by
every null draw module survives: equivalent with retail data (`CreateDebris`
always makes `GenericDebris`, whose only draw module is `W3DDebrisDraw`).

### Windows text

Changed for Windows: nothing. The code is in native-only files
(HeadlessGameEngine.cpp and HeadlessDrawModules.cpp of the headless
device layer, which only Tests/Native's cmake builds), Tests/Native and
docs; none of the changed files is a unit or include of either MinGW tree.
Checked with the snapshot method (handoff, "Windows text"): every unit of
the main checkout's MinGW i686 trees (`b23-mingw` debug, `b14-mingw-rel`
release; their compile commands, response files and rewritten PCH
headers), preprocessed (`-E -P`, `__TIME__` and `__DATE__` fixed) once with
the source root swapped for a `git archive` of 9e42c4218 and once for this
worktree at aa0b85cc7, the roots replaced before hashing: debug 2035 units,
release 2035, none failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three
runs) at aa0b85cc7 in trees made from the presets with batch 37's options,
at most two at a time, each deleted after its run; the -O2 tree again with
`RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j8`;
HOME, XDG_* and TMPDIR in build/b40-runs/home; the retail installs named by
`RTS_RETAIL_*_DIR` and only read. The label `display` is left out.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 166 of 166 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 166 of 166 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 173 of 173 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 142 of 142 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 94 of 94 | 0 | 0 |

Four tests more than batch 39 in the sanitizer trees (the two flatten
replays, the two match replays), six in the -O2 GL tree (also the two
engines-agree tests), two with GL off and in the default tree (the
flatten replays). Three runs needed a second go, the reruns whole: the GCC
ASan tree's first run (beside the -O2 tree's matrix and the 4-job Windows
text check) failed `native_retail_generals_w3d_frame_300`'s arrow-key
check (the camera still moving 5 frames after the release: the scroll is
paced by the wall clock; the test alone passed three times, the whole
matrix again 166 of 166); the default tree's first run was stopped by
the session's 30-minute limit for a background command (92 tests passed,
none failed; rerun whole); the GL-off tree's first run had
`native_retail_generals_coverage` killed by a signal from outside between
two maps (every map before it passed; no core, nothing in the test's
output; the rerun 142 of 142). Neither test runs code this batch changed.

### Not done, and what is next

- Not reviewed: this batch.
- The Windows desync stays where it was: the first check of every
  `GeneralsReplays` replay. With the device layer excluded, the next step
  is the handoff's item 2 (a VC6 build's per-frame CRC or word dump of one
  replay, or the remaining shared candidates one at a time in the x87
  reference).
- A map with a water grid (`WaveGuide1`) still differs between the engines
  (the headless engine has no grid water); the heights are not in a
  headless save. `native_retail_*_w3d_match_replay` and the engines-agree
  tests would see the next difference of this kind on the maps they play.

## Batch 39b: the review fixes for batch 39 (2026-11-20)

On the worktree branch `t3/fix-headless-match-reviews`, from ed36269be
(`port/64bit-review-fixes` with batches 39 and 40 merged). Fable 5.2 and
Astra reviewed batch 39 (the menu-to-match test, Generals' QuotedPrintable
shadow, characters above U+FFFF, the fatal-signal report, the shim's Arial
metrics, the assertion allowances, the LeakSanitizer suppressions); every
finding is fixed here, each with a check that failed on the old code
(logs in the worktree's build/b39b-runs/proof). Not pushed, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| e513be129 | Native shadows: a WCHAR above U+FFFF compared unsigned; `UnicodeString::nextToken`'s copy; LocalFile's wide reads and writes as UTF-16; MSVC's wide formats rewritten (`rtsNativeWideFormat`); `native_wide_text` |
| 062706aea | Shim GDI: fixed-pitch faces, 64-bit extents, the unsigned view of `wchar_t`; `tools/gdi_text_reference.cpp` (the Windows capture), `native_gdi_reference_selftest` |
| 86016f407 | SDL3Window: a typed character above U+FFFF is one native character |
| d3ab5c36e | The fatal-signal report reworked (watchdog, SIGPIPE, bounded writes, per-thread alternate stacks, si_code, re-fault, marker); the client's exports restricted; `native_fatal_signal`, `native_client_*_exports`, the client's fault kinds |
| d7da87305 | Shim GDI: the fixed-pitch check allocates nothing (found by the allocation injection); five GDI mutants |
| 90404136d | thread.cpp's hook on the blank line it replaced (Windows' `__LINE__`); the report's writes stop at half the watchdog |
| a61e4ec28 | `checkMatch` reworked; drop mutants; lockstep determinism; the environment pinned; exact campaign leaks; the shroud pin narrowed |
| 51aca06a8 | Native shadows: the texture mapper downcast only when it is a linear offset mapper (dx8renderer.cpp, the tank treads) |
| (docs) | This record, design section 13, the handoff, platform status |

### The findings and their fixes

1. **The match test was random and its training check vacuous (Fable 1;
   Astra 4-6).** The faction and the start position came from the setup's
   tick-count seed; with GLA the first affordable construction was the
   supply stash, whose free worker made "trains a unit" pass in 0 frames and
   then stood on the worker the move click selected (Fable: the Generals
   test failed 7 of 7 at -O2; with the train click removed and GLA forced it
   still passed). Now the setup is chosen (`RTS_W3D_MATCH_FACTIONS`,
   `_STARTS`, `_SEED`): each slot's faction by its faction box's own
   selection (`GadgetComboBoxSetSelectedPos`, which sends the menu
   `GCM_SELECTED` as a pick in the list does), the start positions by clicks
   on the map's start buttons, the seed set; one test per faction of the
   human (`native_retail_{zh,generals}_w3d_match_{usa,china,gla}`: USA vs
   China from positions 0/1, China vs GLA 1/0, GLA vs USA 0/1; 5400 logic
   frames for USA, 1800 for the others) and `native_retail_zh_w3d_match_random`
   (the setup's own random choices, 900 frames). Every action is proved by
   what it made: the construction is a NEW object (an ID absent before the
   click) of the template ordered, under construction, its builder the
   dozer, and its construction completes; the training is queued at the
   command centre (`ProductionUpdateInterface::countUnitTypeInQueue` grows)
   and comes out as a new object whose producer is the command centre; the
   move starts from a dozer that stood still 15 logic frames, which is on
   its way within 150 frames and within 40 world units of the clicked ground
   point (the click's own `screenToTerrain` point) within 900 more (Generals'
   China dozer bends around its power plant: closer by only 17 units at 150
   frames). Before a click on a unit, `pickDrawable` at the point must
   return that unit (else other points around it; none: a failure); objects
   are held by ID and looked up again after the simulation advanced; one
   that disappears fails. The old "dozer = picked" continuation is gone: a
   failed selection returns a failure.
2. **Click-dropping mutants (Astra 5).** `RTS_W3D_MATCH_DROP=select|place|
   train|move` leaves that click out; `native_retail_zh_w3d_match_drop_*`
   pass only when the matching check fails (`PASS_REGULAR_EXPRESSION`):
   "selects it alone", "places a new", "queues a", "moves toward the clicked
   point and reaches it". All four killed.
3. **Determinism (Astra 6).** `RTS_W3D_MATCH_LOCKSTEP=1`: every click
   happens with logic paused (`setGamePaused`, as settleUi does), at a logic
   frame the simulation alone decides (the first at frame 60, the others
   where the previous action completed: waits end at the first logic frame
   their condition holds and are bounded in logic frames), so the commands
   reach logic at the same frames whatever the client draws.
   `native_retail_zh_w3d_match_deterministic` (`w3d_match_det.sh`) runs the
   USA match so three times: twice hidden, once shown in a 1024 x 768
   window (the back buffer stretched) with three client frames more after
   every logic frame; the CRC file (`RTS_W3D_MATCH_CRC_FILE`: the logic CRC
   of every 100th frame of the skirmish, and each command's frame) must be
   equal: 13 CRCs and 6 commands (frames 60, 60, 751, 751, 961, 961), equal
   in all three. Without lockstep the same script fails (the commands land
   at wall-clock frames; build/b39b-runs/proof/det-nolockstep.log). Found on
   the way: the extra client frames paused the shell map's logic every frame
   and the main menu never settled (lockstep acts in the skirmish only), and
   the CRCs logged while leaving depend on the in-game menu's timing (the
   file stops at the leave).
4. **Refusals and the environment (Fable 8, 10).** `clickNamed` on a window
   not shown is a failure (alternatives through `clickEither`, a failure
   when neither is shown), and a step that returns false without a failed
   check is reported as one (`failedStep`). Every variable the W3D engine's
   tests read (`RTS_W3D_MATCH*`, `RTS_W3D_OPTIONS_INI`,
   `RTS_W3D_SHOWN_WINDOW`, `RTS_W3D_MINIMIZE_AT`, `RTS_W3D_FRAME_*`,
   `RTS_W3D_UI_WAIT_*`) is set or unset per test (`rts_w3d_test_env`:
   `ENVIRONMENT_MODIFICATION`); with `RTS_W3D_MATCH=skirmish` and
   `RTS_W3D_MATCH_LOGIC_FRAMES=10` exported, `native_retail_zh_w3d_menu` now
   runs its menu check (before: the ambient values reached the engine).
5. **Signed WCHAR (Fable 2).** The batch 39 shadow compared `ch > 0xFFFF`,
   false for a negative 32-bit `wchar_t`: 0xFFFFFFE9 indexed the font's
   table at -23 (ASan heap-buffer-overflow), 0x80000041 far below it
   (SIGSEGV). Now `(unsigned long)ch > 0xFFFF` gives U+FFFD;
   `native_ww3d2_link_{zh,generals}` check U+1F600, U+10FFFF, 0xFFFFFFE9,
   0x80000041 and 0xFFFFFFFF against U+FFFD's spacing and width (ASan report
   on the old shadow). The shim's GDI takes the same unsigned view
   (`codePoint`); it already converted to `uint32_t`, so its check passed
   before too.
6. **Arial's cell heights (Fable 4a).** Not guessed: no Arial on this
   machine. `Tests/Native/tools/gdi_text_reference.cpp` is a Win32 program
   (MinGW or MSVC; build and run lines in its header) that does what
   `FontCharsClass::Create_GDI_Font` does for Arial, "Generals", Times New
   Roman, Courier, Courier New, Tahoma, FixedSys and Placard MT Condensed,
   6-40 points, regular and bold, and prints `GetTextMetrics`, every ASCII
   advance and a few strings' extents. Captured on Windows and committed as
   `Tests/Native/Reference/gdi_text_windows.txt`, it registers
   `native_gdi_windows_reference` (77 when the file is absent; not
   registered without it, so the matrix has no skip), which compares the
   shim's numbers line by line. The same source built over the shim gives
   the shim's numbers: `native_gdi_reference_selftest` checks the comparer
   (no difference against itself, exactly one in a copy with one advance
   changed). It builds with i686-w64-mingw32-g++ and runs under Wine (Wine's
   substitute font: 12 / 15 / 17 / 21 pixel cells at 8 / 10 / 12 / 14
   points, not a reference).
7. **Fixed-pitch faces and extents (Fable 4b-c, Astra 8).** Courier,
   Courier New, FixedSys (and Lucida Console, Consolas, Terminal) advance
   every character by 600 thousandths of the em (Courier New's 1229/2048),
   report a fixed pitch and FF_MODERN (Courier: InGameUI's military captions,
   GraphDraw's text; FixedSys: W3DDisplay's debug text). `GetTextExtentPoint32W` sums in 64 bits and fails for
   an extent a LONG cannot hold; `ExtTextOutW` sums in 64 bits and draws
   only pens near the bitmap (the old code computed 600000 glyph coverages
   of 4096 x 2048 pixels for Astra's probe: stopped after 60 s).
   `native_d3d8_shim_win32`'s `gdiLimits`: old code: 6 failures and UBSan
   "2147480445 + 3867 cannot be represented in type 'int'". The allocation
   injection then found the fixed-pitch check allocating (a `std::string`
   for the face's case): `strcasecmp` instead.
8. **The fatal-signal report (Fable 5, Astra 1-3, 9).** (a) SIGPIPE is
   ignored for the report, each write waits for `poll` until a deadline
   (half the watchdog's time) and an `alarm` watchdog (5 s) ends the process
   with the original signal (`endWith`: default action, unblocked, raised;
   `_exit(128 + N)` if that returned). (b) The handler calls write, poll,
   open, close, sigaction, sigprocmask, alarm, clock_gettime, nanosleep,
   raise, _exit; then glibc's `backtrace` (libgcc's unwinder: not listed as
   async-signal-safe; primed at installation, its frame lookup lock-free
   with glibc 2.35+ and libgcc 12+, `_dl_find_object`) for the raw return
   addresses, written with the executable's load address (for addr2line)
   before `backtrace_symbols_fd` names them (`dladdr` takes the loader's
   lock). Chosen over walking frame pointers (the -O2 builds omit them) and
   a forked helper (not async-signal-safe either); the risk, a fault inside
   the loader or the unwinder, is bounded by the watchdog. (c) Threads the
   engine creates get their own alternate stack (`Utility/native_thread_hooks.h`:
   a start and an end hook, set by `installFatalSignalHandlers`, run by the
   shim's `CreateThread`, WWLib's `ThreadClass` and the OpenAL refill
   thread; SDL's, the GL driver's and OpenAL Soft's threads cannot be
   reached); errors of `sigaltstack` and `sigaction` are reported; sanitizer
   builds install no alternate stack (theirs stay). (d) The si_code is
   printed with its name; `SI_KERNEL` (a general protection fault) prints
   "no address". (e) A fault the kernel raised returns to the faulting
   instruction with the default action: the process ends with the kernel's
   siginfo (a core shows the fault). (f) `native_fatal_signal` runs each
   case in a child: raise, a null write, an integer division by zero (`7 /
   x`: GCC turns `1 / x` into a comparison), an illegal instruction, a
   non-canonical address, the re-fault under ptrace (the final SIGSEGV is
   `SEGV_MAPERR`, delivered twice), stack overflows on the main thread, on a
   shim `CreateThread` thread and on a `std::thread` with the hooks, a
   closed and a full stderr pipe, the main malloc arena held by another
   thread (`malloc_stats` writing to a stream that blocks), the loader's
   lock held by another thread (`dlopen` of `native_fatal_signal_block`,
   whose constructor never returns); the client's `--raise 200:segv|fpe|ill|
   stack-thread` run the same faults in the real client
   (`native_retail_zh_client_signal_*`). On the batch 39 code: 21 failures
   (SIGPIPE death, two hangs, no report on a created thread, `SI_TKILL` as
   the final siginfo, "at address 0x0"). Hand mutants (each alone): no
   watchdog, no thread stack, always raise, the kernel's address, no marker,
   no poll: killed; SIGPIPE not ignored survives (equivalent: `poll` reports
   a pipe without readers as POLLERR before any write; the ignore covers a
   reader gone between the two). (g) The client exports its C++ names only
   (`client_exports.map`, a version script): 65,020 instead of 68,130, no
   C names; `native_client_{zh,generals}_exports` (nm, readelf, ldd): no
   exported symbol is defined strongly by a library the client loads or may
   load (COPY-relocated library data and the engine's replaced operator new
   and delete are not the executable's own); on the old link: 3075 C names
   exported, MD5Init / MD5Update / MD5Final clashing with libbsd's and
   libmd's. (h) The client writes "SIGNAL N NAME" into a marker file
   (`RTS_NATIVE_CLIENT_SIGNAL_FILE`, which the launcher sets); the launcher
   says "killed by signal N" only with it and "ended with exit status S
   (128 + N: SIGNAME if a signal ended it; ... recorded none)" otherwise
   (old launcher on `--raise 200:exit=139`: "died of signal 11").
9. **The shroud pin and the leaks (Fable 6, Astra 7).** The allowance is
   now W3DShroud::init's message exactly (`ReAcquireResources`' "...shroud
   texture" is another site; the two never matched each other, the pin was
   a substring), raised while the shell map loads (`GAME_SHELL`), at most
   once per match `checkMatch` left; self-tests refuse the other site and
   the message outside a load. The sequence starts in an upstream tweak:
   `W3DView::updateTerrain` (TheSuperHackers @tweak xezon 31/12/2025,
   "Increases visible terrain area when lowering the camera pitch") calls
   `setTerrainDrawSize` from the tactical view's update, which resets and
   initializes the shroud for the old map after the game's terrain reset;
   the shell map's load then initializes it without a reset (for an
   upstream report). The two engine leaks are suppressed for the campaign
   tests only and expected exactly (`lsan_expect.py`, `print_suppressions=1`,
   `Data/w3d_campaign_{zh,generals}.lsan.expect`): Generals 36 records,
   1440 bytes (18 squads and their vectors) and 1 record, 15000 bytes (the
   shroud); Zero Hour none (equal in two runs each). The skirmish tests run
   with the GL stack's suppressions only. Not fixed (shared logic, Windows
   text identical), for an upstream report:
   - `AIStateMachine::clear` (both games' AIStates.cpp: `m_goalSquad =
     nullptr;`, Generals line 1023, Zero Hour 1028) drops the squad that
     `setGoalTeam` / `setGoalSquad` / `setGoalAIGroup` allocate with
     `newInstance( Squad )` (lines 1066/1076/1086) without
     `deleteInstance`; the destructor's `deleteInstance(m_goalSquad)` never
     sees it.
   - `W3DShroud::init` (both games' W3DShroud.cpp, `m_shroudData = new
     UnsignedShort[srcWidth*srcHeight];`, line 155) when called a second
     time without `reset()`: the first buffer is lost (7500 cells of 2 bytes:
     15000 bytes for the mission's map).
10. **Typed text above U+FFFF (Fable 9).** One form at the boundary: natively
    `WideChar` is 32-bit, so SDL3Window delivers a code point as one
    character (a UTF-16 pair only where `WideChar` is 16-bit), the form
    `LegacyUnicode::decode` gives text read from a file or the network;
    files and the wire carry Windows' UTF-16 pair (`encode`).
    `native_sdl3_input` checks the typed "Hé€😀" against Windows' bytes
    decoded and encoded (old SDL3Window: 55357 56832, two values);
    `checkMatch` checks the name typed into the setup the same way.
11. **Wide-character width (Astra, pre-existing).** Native shadows (Windows
    text unchanged): `UnicodeString::nextToken` copies `len *
    sizeof(*tmp)` (was `len * 2`: half a token; "ABCD" came out as "AB" and
    two uninitialized characters); LocalFile's `readWideChar` reads a
    UTF-16 unit (a pair one character; a lone high surrogate the unit
    alone), `writeChar` and `writeFormat` (WideChar) write UTF-16 units (were
    4-byte characters: "AB" read as 0x00420041). `native_wide_text` checks
    each against Windows' bytes (6 failures on the old code). The audit for
    other 2-byte assumptions (an Explore pass over the engine) found one
    more class in reach, fixed: formats written for MSVC's wide printf
    (`%s` a wide string, `%S` a narrow one; the engine's and the string
    tables' formats) handed to the C library's `vswprintf`, which reads `%s`
    as narrow: a wide argument printed one character (the superweapon
    timers, the replay list's dates, `getUnicodeBuildTime` in the replay
    header, save descriptions, tooltips) and `%S` read narrow text as wide
    (over-read). `UnicodeString::format_va` and InGameUI's three
    `vswprintf` calls now go through `rtsNativeWideFormat` (s, c -> ls, lc;
    S, C, hs, hc -> s, c; ws, wc -> ls, lc; I64 -> ll; I32 dropped; I -> z),
    shadows of UnicodeString.cpp and both InGameUI.cpp. On the old code
    `format` failed outright for the test's format (vswprintf -1, the
    DEBUG_CRASH). Listed, not fixed (latent or not native):
    WWLib/chunkio.h's `*_WIDESTRING_*` macros (`(len + 1) * 2` bytes; no
    engine user), WWLib/readline.cpp's `unichar` overload (no caller),
    WWLib/registry.cpp (Windows-only), WideCharWire.h's `maxUnits` cut,
    which can split a surrogate pair (DataChunk's 0xFFFF units), and
    LanguageFilter's unit-by-unit read (no pair joining; the retail filter
    file is BMP only).

12. **Found by the fixed factions (not a review finding).** With GLA fixed,
    the ASan matrix's GLA matches met a UBSan report in
    `DX8TextureCategoryClass::Render` (dx8renderer.cpp:1887): every vertex
    material's texture mapper cast to `LinearOffsetTextureMapperClass`
    before its ID is asked, undefined for another mapper (the vptr check;
    batch 38b fixed the same cast in W3DGhostObject.cpp). Native shadows
    downcast only a linear offset mapper there and in W3DTankDraw.cpp /
    W3DTankTruckDraw.cpp (the treads' identical cast); the behaviour is the
    same. `native_retail_{zh,generals}_w3d_match_gla` under ASan+UBSan:
    failed before (the report, then LeakSanitizer on the report's own
    demangling buffer), pass after.

### Test strength

Each new check failed on the old code first but the shroud pin's self-tests (they passed on batch 39 too; batch 39c) (proof logs: wide-text-base,
d3d8_shim_win32-oldgdi, fatal_signal-old, exports-old, sdl3-input-old,
wide-text-oldformat, launcher-old-exit139, det-nolockstep; the match
tests' old failures are Fable's: 7 of 7, and the training check passing
without its click). Old-code builds were scratch executables: the test's
link with the old unit's object (`build/b39b-runs/mutant.sh`).
`d3d8_shim_mutants.py --check`: 208 mutants, 0 wrong (four patterns moved
with the code, five new: g22-g26); its 29 GDI and font mutants (asan): all
killed. The other three mutation scripts' files did not change (--check:
0 wrong). Hand mutants: FatalSignal (above), the four drop mutants
(registered tests), the wide-text shadows against `native_wide_text` (7,
all killed: `%s` left narrow, `%S` kept, `%I64d` kept, the token copy of
`len * 2`, no pair joining, no seek back after a lone high surrogate,
native 4-byte writes), the determinism check without lockstep (the same
script fails: run a's commands at frames 33, 233, 927, ..., not equal in
the other runs). Not killed by a test: the shroud pin's game-mode and
count conditions (no run raises the assertion otherwise; the Generals
campaign raises it once, allowed).

### Windows text

Changed for Windows: nothing. The code is in native-only files (the D3D8
shim, W3DNativeDevice, SDL3Device, the OpenAL device, a new
Utility/native_thread_hooks.h), native shadow patches (render2dsentence.cpp,
UnicodeString.cpp, LocalFile.cpp, both InGameUI.cpp, dx8renderer.cpp,
W3DTankDraw.cpp, W3DTankTruckDraw.cpp: the originals unchanged), the native branch of WWLib's thread.cpp, Tests/Native and docs.
Checked with the snapshot method (handoff, "Windows text check"): every unit
of the main checkout's MinGW i686 trees (`b23-mingw` debug, `b14-mingw-rel`
release), preprocessed (`-E -P`, `__TIME__` and `__DATE__` fixed) once with
the source root swapped for a `git archive` of ed36269be and once for this
worktree at 51aca06a8 (the final source), the roots replaced before
hashing: debug 2035 units, release 2035, none failed, none differs. The
first run found one: thread.cpp in the debug
tree, the same size (the three lines added in its native branch moved
`__LINE__` for the Windows code below them); the hook now sits on the blank
line it replaced and the call's line, and the second run found none.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three
runs) in trees made from the presets with batch 37's options at 51aca06a8,
at most two at a time, each deleted after its run; the -O2 tree again
with `RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j4` to
`-j8`; HOME, XDG_* and TMPDIR in build/b39b-runs/home; the retail installs
named by `RTS_RETAIL_*_DIR` and only read. The label `display` is left out.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 182 of 182 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 182 of 182 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 193 of 193 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 144 of 144 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 95 of 95 | 0 | 0 |

Sixteen tests more than batch 40 in the sanitizer trees
(`native_wide_text`, `native_gdi_reference_selftest`, `native_fatal_signal`,
`native_client_{zh,generals}_exports`, `native_retail_zh_client_signal_exit139`,
and the match tests: two became six (`_usa`, `_china`, `_gla` per game) plus
`_random`, four `_drop_*` and `_deterministic`), twenty in the -O2 GL tree
(also `native_retail_zh_client_signal_{segv,fpe,ill,stack_thread}`), two
with GL off (`native_wide_text`, `native_gdi_reference_selftest`), one in
the default tree (`native_wide_text`). Every match test was also run ten
times at -O2 (`ctest --repeat until-fail:10`, the nine match tests:
90 of 90; before the dx8renderer shadow, which changes nothing at -O2).
Runs that needed a second go: the GCC ASan tree's first two matrices (the
first before the GLA finding 12, which it found; the second failed only
`native_retail_generals_w3d_frame`'s arrow-key scroll check, the wall-clock
paced scroll still moving after the release, as in batch 40, with the -O2
tree building beside it and two orphaned engine processes of a debugging
run of this batch spinning at 500 % CPU each; that test alone passed three
times, the whole matrix again 182 of 182 once the orphans were stopped).
The match tests take 2-4 minutes each under ASan, the deterministic one
three runs (about 6 minutes).

### Not done, and what is next

- Not reviewed: this batch.
- The Windows capture of GDI's text metrics (tools/gdi_text_reference.cpp)
  is to be run on a Windows machine; until then the shim's cell heights
  stay computed from Arial's usWinAscent / usWinDescent.
- The two engine leaks and the shroud's double initialization are for an
  upstream report (above); `AIStateMachine::clear` is logic code.

## Batch 39c: the review fixes for batch 39b (2026-11-21)

On the worktree branch `t3/fix-39b-reviews`, from 74ae16ceb
(`port/64bit-review-fixes` with batch 39b merged). Fable 5.2 and Astra
reviewed batch 39b; each finding below was reproduced by its reviewer and
is fixed here with a check that fails on the old code (logs in the
worktree's build/b39c-runs/proof). Written beside a TrueType font batch in
another worktree: this section is the batch's only documentation (with
one-line fixes in the 39b record and the handoff). Not reviewed.

### Commits

| Commit | What |
| --- | --- |
| 589dfa6e7 | lsan_expect.py: a skip stays 77; the tables of several processes summed; `native_lsan_expect_selftest` |
| 07f1a07b6 | FatalSignal: no report write can block; `native_fatal_signal`'s pipe-race |
| e88b0347c | gdi_reference_compare.py: whole keys, every line compared; the self-test perturbs spaced faces |
| 51ac02fa4 | Native shadows: MSVC's wide printf formatted natively (`rtsNativeVswprintf`), LocalFile's writeFormat through it |
| 00244f0e2 | W3D tests: `RTS_W3D_ANY_DRIVER` and the engine's other variables pinned; offscreen and llvmpipe over the environment's; `native_w3d_env_pinned`, `native_retail_zh_w3d_env_pinned` |
| 6b701d808, d3f8b355f | The shroud pin's decision a function, each condition tested (`--pin-self-test`) |
| 5522a6b6c | checkMatch: stillness in logic frames; the factions checked in the running game; `_drop_faction` |
| 166602777 | Comments and counts (the fixed-pitch faces' users, the export count), the handoff |
| (docs) | This record |

### The findings and their fixes

1. **The fatal-signal watchdog could hang.** `poll(POLLOUT)` on a pipe
   reserves nothing: another writer can fill it between the answer and the
   write, and the blocking write then waits for ever; the watchdog's own
   message went the same way (poll, then a blocking write), so its one
   alarm ended nothing. O_NONBLOCK is a flag of the open file description,
   which stderr shares with the shell and the launcher (setting it on fd 2
   would make their writes fail with EAGAIN), so the report opens one of
   its own: `open("/proc/self/fd/2", O_WRONLY | O_NONBLOCK | O_NOCTTY)` for
   a pipe, FIFO or character device (a pipe or FIFO without a reader
   refuses with ENXIO: no output, no SIGPIPE); a socket (which cannot be
   opened so) is written with `send(MSG_DONTWAIT | MSG_NOSIGNAL)`; a regular
   file keeps fd 2 (its own description would write over the file from
   offset 0; storage does not wait for a reader). `open`, `fstat`, `send`,
   `close` are async-signal-safe, so this adds nothing outside POSIX's
   list; re-arming the alarm was not chosen because SIGALRM is
   process-directed (any thread may take it, so it need not interrupt the
   reporting thread's write) and a timer aimed at a thread needs
   `timer_create`, not on the list. Every write is one attempt (EAGAIN:
   wait with poll), the deadline checked on every turn (a ready poll
   followed by EAGAIN repeats until it); the watchdog writes one
   non-waiting attempt, and none where only the shared blocking descriptor
   is left (no /proc: then the writes are bounded by the watchdog alone,
   which no longer writes there). The symbol names, which
   `backtrace_symbols_fd` wrote to fd 2 itself, are written by the same
   bounded writer (dladdr per frame, its format: "FILE(SYMBOL+0xN)
   [0xADDRESS]"; client_signal.sh's GameMain checks unchanged). The marker
   file opens with O_NONBLOCK (a FIFO there does not wait for a reader).
   `native_fatal_signal`'s pipe-race: the test links with
   `-Wl,--wrap=poll`; its wrapper, armed in the case's child, empties the
   pipe before the real `poll` and fills it through another (non-blocking)
   description after a ready answer, as another writer would. Old code:
   hung (killed after 30 s); now SIGABRT after 1.0 s (the writes' deadline,
   half the watchdog's 2 s). Hand mutants: no deadline check per turn, and
   fd 2 itself instead of the own description: killed (both end at 2.0 s,
   by the watchdog: it no longer hangs either).
2. **The GDI comparer collapsed spaced faces.** Keys such as "Times New
   Roman|12|0|0" were split on whitespace: of 5040 metric lines 3228 were
   compared, and a changed Courier New 12-point advance passed. Lines are
   parsed as `KIND FACE|POINTS|BOLD|GENERALS VALUES` (gdi_text_reference.cpp's
   `"%s|%d|%d|%d"`; a face never holds '|'); a line of a compared kind that
   does not parse, or a key seen twice, fails; without `--faces` the
   compared count must equal the reference's line count. The self-test
   needs all 5040 compared, then changes Arial 12's and Courier New 12's
   'A' advance and a Times New Roman 12 bold string's width: exactly three
   differences, and without `--expect-diff` the comparison must fail
   naming the three lines. The old comparer: 3228 compared, the
   Courier-only change passed (proof/gdi-courier-only.log).
3. **"Stationary for 15 frames" counted engine frames.** The logic is
   paced apart from the client (FramePacer: an engine frame without a logic
   frame), so 15 observations could fall within fewer logic frames.
   `StillCount` counts a logic frame only when the frame number moved and
   the position did not; checkMatch's self-test feeds it 40 observations of
   one logic frame (0 still), a unit moving every logic frame seen 20 times
   each (never still) and 16 logic frames at one point (15). Hand mutant
   (the engine-frame count): the three self-test checks fail, and in the
   USA match it declared the dozer still after 14 logic frames (frames 1016
   to 1030, proof/run-enginecount.log); now 15 (977 to 992 in the GLA
   match).
4. **lsan_expect.py turned a skip into a failure and kept one table.**
   A command's 77 is returned before any judging; the "Suppressions used"
   tables of several processes (the driver's and the engine's) are summed
   per template. `native_lsan_expect_selftest` runs it over synthetic
   output: a skip, two tables summed (and either alone failing), exact,
   other, unused and unexpected counts, a command failing with 3. Old
   script: 4 of 9 cases failed (skip gave 1, the sum's expectation failed,
   either table alone passed).
5. **LocalFile::writeFormat (wide) left the format to glibc.**
   `writeFormat(L"%s", L"Hello")` wrote 2 bytes (Windows 10). Its
   `vswprintf` goes through `rtsNativeVswprintf` (shadow
   localfile-writeformat-va); `native_wide_text` writes "%s" of L"Hello"
   (10 bytes) and "%ls|%c|%d|%hs|%S|%lS" (U+1F600 as a pair: 26 bytes),
   compared byte for byte (old: 2 bytes, then -1).
6. **Narrow arguments of a wide format.** glibc converts the argument of
   `%s` (MSVC's `%hs` / `%S`, rewritten in 39b) with mbrtowc in the C
   locale (the engine never calls setlocale), which refuses every byte from
   0x80: `format(L"%hs", "caf\xE9.map")` failed and left the string as it
   was (LANAPI.cpp:784 and LANAPICallbacks.cpp:170's map name, both games'
   GameState.cpp:1315 save label). Windows' CRT is in the C locale too,
   where mbtowc zero-extends a byte (ISO 8859-1: U+0000-U+00FF; the C
   locale does not use the ANSI code page, so 0x80-0x9F are U+0080-U+009F
   on Windows as here, not cp1252's euro sign and quotes). The 39b rewriter
   is replaced by `rtsNativeVswprintf` (appended to UnicodeString.cpp; used
   by `format_va`, InGameUI's two calls and LocalFile): it formats every
   string and character conversion itself as MSVC's printf does (`%s`
   wide unless `h`; `%S` narrow unless `l` or `w`, 39b made `%lS` / `%wS`
   narrow and printed 'w' for L"wide"; the same for `c` / `C`; a NULL
   string "(null)", cut by a precision where glibc prints nothing below 6;
   a narrow precision counts bytes; the '0' flag pads a string with zeros,
   as MSVC's output.c does), and hands each number, pointer and `%n` to
   the C library alone with MSVC's length modifiers translated (I64 -> ll,
   I32 -> none, I -> z). `native_wide_text`: every specifier and length
   (`%s %ls %ws %hs %S %hS %lS %wS`, the `c` / `C` forms), bytes 80 9F A0 FF
   and E9, NULL strings, widths, precisions, '*', zero padding, and
   numbers among them (old shadow: 7 of the 7 new format checks fail).
   Hand mutants: a narrow byte sign-extended, `%lS` narrow, glibc's NULL
   rule, no zero padding: all killed. Not verified against a Windows run:
   the expectations are MSVC's documented / VC6 CRT behaviour (the zero
   padding of a string is VC6 output.c's).
7. **The shroud pin's self-tests killed nothing.** They refused what the
   batch 39 pin refused too (the other site's message, the message outside
   a load), so neither the exact match nor the game mode nor the count was
   tested, contrary to the 39b record (corrected there). The decision is
   `shroudPinAllows(message, loading, mode, allowed, left)`;
   `native_w3d_engine --pin-self-test` (and `_generals`; no engine, no
   data, release builds too: `native_{zh,generals}_w3d_engine_pin_selftest`)
   checks nine states, one condition changed at a time. Mutants: batch 39's
   condition (5 cases fail), a substring match (1), no game mode (2), no
   count (2), no load (1): all killed. The in-run self-tests stay.
8. **RTS_W3D_ANY_DRIVER was not pinned.** Exported in the shell it gave
   the W3D tests the environment's video driver. The pinned list
   (`rts_w3d_test_vars`) now holds it and every other variable the W3D
   engine can read (`RTS_ASSET_BASELINE_RECORD`, `RTS_ISOLATION_TEST_WRITE`,
   `RTS_ASSERT_POLICY`, `RTS_ASSERT_BACKTRACE`, `RTS_CRC_DUMP_*`,
   `RTS_REPLAY_CRC_LOG`, `RTS_PRINT_LAUNCH_BONES`, `RTS_NATIVE_AUDIO`,
   `RTS_NATIVE_CURSOR`, `RTS_D3D8_SHIM_BUDGET_MIB`, `RTS_REGISTRY_FILE`);
   not pinned, with the reason in tools/w3d_env_pinned.py: HOME, XDG_*,
   TMPDIR (the driver points them into the run directory), PATH, USER,
   the install's `RTS_RETAIL_*_DIR`, `RTS_HEADLESS_ISOLATION` (retail.sh's
   switch), the driver's own `RTS_HEADLESS_RUN_DIR`, SDL_VIDEO_DRIVER and
   the EGL vendor file (createWindow's). createWindow now sets
   SDL_VIDEO_DRIVER=offscreen, LIBGL_ALWAYS_SOFTWARE, GALLIUM_DRIVER=llvmpipe
   and the Mesa EGL vendor over the environment's unless
   `RTS_W3D_ANY_DRIVER` (39b: only where unset), and prints the video
   driver. `native_w3d_env_pinned` takes the names from the sources the
   W3D engine is built from (every literal getenv / envString / envNumber;
   the client's own main excluded) and checks every test whose command runs
   a W3D engine (`ctest --show-only=json-v1`: 26 in the ASan tree, 28 at
   -O2) pins each; on 74ae16ceb's configuration it fails 25 tests.
   `native_retail_zh_w3d_env_pinned` exports `RTS_W3D_ANY_DRIVER=1`,
   `SDL_VIDEO_DRIVER=dummy` and `GALLIUM_DRIVER=softpipe` (the test's
   ENVIRONMENT, as a shell would) and runs w3d_frame_300's skirmish: it must
   run on the offscreen driver and llvmpipe and pass its frame check.
   Without the pinning: "the engine saw RTS_W3D_ANY_DRIVER", the dummy
   driver, no GL window; with 39b's createWindow (`setenv(..., 0)`): the
   dummy driver again.
9. **The faction was checked before START only.** playSkirmish checks the
   running game: the local player's template is the requested one, and the
   one computer player of a playable side (the map's civilians are a
   computer player too) plays the AI's. The mutant `RTS_W3D_MATCH_DROP=
   faction` picks another faction in the human's box after the setup's
   check; `native_retail_zh_w3d_match_drop_faction` passes only when the
   check fails ("plays USA (FactionAmerica; its template FactionChina)").
   39b's checkMatch with the same perturbation passed the whole match
   (proof/run-39b-faction.log, exit 0).
10. **Nits.** The comments of WinGdi.cpp and d3d8_shim_win32.cpp (and the
    39b record) named the fixed-pitch faces' users wrongly: Courier is
    InGameUI's military captions and GraphDraw's text, FixedSys
    W3DDisplay's debug and benchmark text. The exported-symbol count before
    the version script: 68,130 (39b's proof log, the GCC ASan tree;
    client_exports.map said 68,101); today's ASan tree 68,167 before and
    65,090 after, the -O2 tree 37,432 and 35,496. The handoff said 39b was
    not pushed or merged: it is merged (74ae16ceb) and pushed to `me`.

### Test strength

Every fix's new check failed on the old code (or, for the scripts, on the
old script) before the fix: pipe-race hung (fatal-old-rel.log); the old
comparer compared 3228 lines and passed a Courier New change
(gdi-old.log, gdi-courier-only.log); the old lsan_expect.py failed 4 of 9
cases (lsan-old.log); the 39b shadows failed 10 checks of native_wide_text
(wide-old-us.log; wide-old-lf.log: LocalFile's 3); the checker failed 25
tests of 74ae16ceb's configuration (env-pinned-old.log) and the run with
the variables exported failed without the pinning and with 39b's
createWindow (envpin-unpinned.log, envpin-overwrite0.log); batch 39's pin
failed 5 of the 9 pin cases (pin-b39.log); the engine-frame stillness
count failed its self-test and passed 14 logic frames in the match
(run-enginecount.log); 39b's checkMatch passed a game started as China
(run-39b-faction.log). Old-code and mutant executables were scratch links
(build/b39c-runs/mutant.sh). Hand mutants, all killed: FatalSignal 2,
rtsNativeVswprintf 4, the pin's conditions 4, stillness 1, the faction
mutant (a registered test). The four mutation scripts' patterns: `--check`
0 wrong (d3d8_shim 208, gl_backend 154, render_backend 37, ww3d2_native
24; WinGdi.cpp's comment moved lines only).

### Windows text

Changed for Windows: nothing. The code is in native-only files
(W3DNativeDevice's FatalSignal and client_exports.map, the D3D8 shim's
WinGdi.cpp comment), native shadow patches (UnicodeString.cpp,
LocalFile.cpp, both InGameUI.cpp: the originals unchanged), Tests/Native
and docs. Checked with the snapshot method: every unit of the main
checkout's MinGW i686 trees (`b23-mingw` debug, `b14-mingw-rel` release),
preprocessed (`-E -P`, `__TIME__` and `__DATE__` fixed) with the source
root swapped once for a `git archive` of 74ae16ceb and once for this
worktree at d3f8b355f (the final source), the roots replaced before
hashing: debug 2035 units, release 2035, none failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 3 --long` (TSan: `-L thread`, three runs)
in trees made from the presets with batch 37's options at d3f8b355f, at
most two at a time, each deleted after its run; the -O2 tree again with
`RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j6`;
HOME, XDG_* and TMPDIR in build/b39c-runs/home; the retail installs named
by `RTS_RETAIL_*_DIR` and only read. The label `display` is left out.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 188 of 188 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 188 of 188 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 199 of 199 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 145 of 145 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 96 of 96 | 0 | 0 |

Six tests more than 39b in the sanitizer trees and the -O2 GL tree
(`native_lsan_expect_selftest`, `native_w3d_env_pinned`,
`native_retail_zh_w3d_env_pinned`, `native_{zh,generals}_w3d_engine_pin_selftest`,
`native_retail_zh_w3d_match_drop_faction`); one more with GL off and in
the default tree (`native_lsan_expect_selftest`). The -O2 tree's first
matrix, run beside the ASan tree's, failed
`native_retail_generals_w3d_frame`'s arrow-key scroll check once (the
wall-clock paced scroll still moving after the release, as in batches 40
and 39b); that test then passed three times alone and the whole matrix
199 of 199 run alone.

### Not done, and what is next

- Not reviewed: this batch.
- Not verified on Windows: MSVC's wide printf behaviour the new formatter
  copies (zero-extension of narrow bytes in the C locale, "(null)" under a
  precision, zero-padded strings) is taken from the VC6 CRT's documented
  and source behaviour, not a Windows run; tools/gdi_text_reference.cpp's
  capture is still to be made on Windows (39b).
- The report's writes on a platform without /proc (none of the targets
  so far) fall back to fd 2 itself, bounded by the watchdog only.

## Batch 41: TrueType text, the native detail level, the arrow-key check (2026-11-21)

On the worktree branch `t3/truetype-font-rasterization`, from 74ae16ceb
(`port/64bit-review-fixes` with batch 39b's record). Prompted by a hands-on
run of the native client: the menu text looked squished and in the options
menu "Alternate Mouse Setup" ran into "Double Click Guard" (the shim's
bitmap glyphs). Also: the detail level a new install gets (Low natively),
and the arrow-key scroll check that failed twice under load (batches 39b,
40). Not pushed, not merged, not reviewed. Design: renderer-backend-design.md,
section 14.

### Commits

| Commit | What |
| --- | --- |
| 6c0d19065 | Shim GDI: TrueType text through stb_truetype (D3D8Shim/Source/TrueTypeFont.{h,cpp}; Arial / Liberation found at run time, the bitmap font as fallback); `native_d3d8_shim_truetype`; the win32 test pinned to the bitmap font; the engine tests pinned to the configured fonts; checkMenu's sibling text check; mutants; `native_client.sh --font-dir / --font bitmap` |
| 4f5d3b5ff | The native detail level: a native shadow of W3DShaderManager.cpp's testMinimumRequirements (a GPU's GL renderer and an unclassified CPU mapped to GameLOD's presets); the shim's `hardwareRenderer`; checkMenu's detail check |
| c4c47a5b9 | The arrow-key scroll checks counted in frames of the scroll state, not compared as distances |
| 239868284 | `hardwareRenderer`'s driver check tested (mutant t30) |
| 3ece2f25a | `native_d3d8_shim_inject`: the font search under allocation failure (a fresh search per run, regular and bold); mutant t31 |
| 5560d9b89 | Debian's Microsoft core font names (`Arial_Bold.ttf`, ...); docs (first draft) |
| 3d665234a | `native_ww3d2_link_*` pinned to the bitmap font (their Blit_Char checks read its 'A'; found by the first -O2 matrix) |
| (docs) | This record completed, design section 14, the handoff, platform status |

### TrueType text

What the engine does (render2dsentence.cpp, `FontCharsClass`): CreateFont
with `-MulDiv(points, 96, 72)` (the "Generals" fonts as Arial with an
average width of 0.4 em), GetTextMetrics (tmHeight is the glyph cell,
tmMaxCharWidth sizes the scratch bitmap), then per character ExtTextOutW
white on black into a top-down 24-bit DIB section (ETO_OPAQUE) and
GetTextExtentPoint32W; it copies the advance plus `PixelOverlap` (em / 8)
columns of the blue byte as the glyph's coverage (A4R4G4B4's alpha).
Nothing else in the engine draws GDI text natively. The entry points stay
the shim's; only the glyph source and the metrics behind them change
(design section 14 says what is emulated and why):

- The face is mapped to a file found at run time (Windows' own Arial /
  Times New Roman / Courier New first, then Liberation Sans / Serif / Mono,
  then Arimo / Tinos / Cousine) in `RTS_NATIVE_FONT_DIR` or the built-in
  macOS and XDG directories; no font file, or `RTS_NATIVE_FONT=bitmap`: the
  bitmap font with batch 39's Arial metrics. No font is shipped.
- stb_truetype (v1.26) comes from the repository's stb dependency
  (cmake/stb.cmake, public domain / MIT): no new third-party code.
- Metrics from the file as GDI takes them; advances rounded to the
  nearest pixel, no kerning; Arial's xAvgCharWidth for its substitutes;
  the bold file, or a simulated bold; .notdef for a missing character;
  unhinted antialiased coverage, the part of a glyph inside the bitmap
  only.
- Files mapped read-only once; their tables checked against their size
  before stb_truetype reads them (it checks nothing itself).

The options menu at 800 x 600 (WindowZH.big's Window\Menus\OptionsMenu.wnd,
extracted with a scratch BIG reader: the two checkboxes at x 160-352 and
387-633, header template MinorTitle: Arial 14 points, 19 pixels; a
checkbox's text starts its height right of its edge): "Alternate Mouse
Setup" 197 pixels at 184-381 (the DisplayString's box 184-383), "Double
Click Guard" 168 at 411.

Screenshots (not committed; /var/tmp/batch41-shots/): the main menu, SOLO
PLAY and the options menu of both games from the hidden W3D engine
(`*-truetype.png`), Zero Hour's main and options menus with
`RTS_NATIVE_FONT=bitmap` (`zh-*-bitmap-fallback.png`), and the hidden
client's own screenshot at frame 600 (`zh-client-hidden-frame600.png`,
`native_client.sh --hidden --screenshot 600`: the shell map; its menu waits
for a mouse movement, which the launcher cannot give).

### The detail level

Design section 14, "The detail level": `getGPUPerformanceIndex` is never
called; GameLOD.ini's presets need a GeForce3/4-class chipset and a P3 / P4
/ K7 CPU class. A native shadow of `testMinimumRequirements` maps an
unknown chipset on a GPU's GL device to DC_GENERIC_PIXEL_SHADER_2_0 and an
unclassified CPU (`XX`: every AMD since the Athlon 64) to a P4 at its
clock, for the recommendation only (`getChipset` unchanged). Measured by
hand on this machine (Ryzen 9 9950X3D, RTX 3090, `RTS_W3D_ANY_DRIVER=1`):
a new install High; an Options.ini with `IdealStaticGameLOD = Low` /
`StaticGameLOD = Low` keeps Low and is not rewritten; on llvmpipe (the
tests) Low. Fail-first by scratch executables (build/b41-runs/proof):
the original W3DShaderManager.cpp on the RTX 3090: Low; the chipset half
alone: Low (the CPU half is needed on AMD hosts).

### The arrow-key check

The scroll a frame makes is the frame's time over the engine's base frame
time (LookAtTranslator through FramePacer), and the camera settles its
pivot and height by time after a scroll; the old checks compared
distances moved in a fixed number of frames, which follow the load (batch
40's ASan failure: 191 units scrolled in 10 held frames, 18.7 units of
settling in the 5 frames after the release, against a limit of 5 %). Now
the right arrow is held until the old centre moved 40 pixels (at most 600
frames), the scroll state on and its amount rightward meanwhile; after the
release the state is off and the amount zero within 3 frames (3 in every
run: the key's way from SDL's queue to LookAtTranslator) and stays so for
10 frames; the focus case the same over 30 frames. Run under a load of
about 40 (24 busy loops beside the machine's other work): passed, the
release 3 frames in all four frame tests. The old checks passed three
runs under the same load (their failure needs a slow frame right after
fast held ones), so the fail-first evidence is batch 40's log (copied to
build/b41-runs/proof/arrow-old-failures.txt).

### Test strength

- `native_d3d8_shim_truetype` (new, 61 checks): every face's file, the
  search's order (Windows' name before Liberation, Debian's
  `Arial_Bold.ttf`, the first directory,
  subdirectories, the built-in XDG directories with a scratch HOME), the
  override and the bitmap fallback, seven damaged files refused, the
  metrics at 16 and 19 pixels and every ASCII advance against
  independently parsed hmtx values (a scratch Python TTF reader), no
  kerning, .notdef for four kinds of missing character, the glyphs (drawn,
  antialiased, the stems where the side bearings put them, inside
  FontCharsClass's columns, deterministic three times, a string equal to
  its characters at their pens), bold and simulated bold, clipping and
  colours, 600000 huge glyphs bounded, two threads from a fresh search.
- `checkMenu` (both games): no two sibling gadgets' text boxes overlap in
  the options menu (23 boxes in Zero Hour, 21 in Generals); with batch 38's
  12-pixel pitch (a scratch engine) it fails: "Alternate Mouse Setup" to x
  480 over "Double Click Guard" from 411. The detail level against the
  renderer.
- `native_d3d8_shim_inject`: two scenarios start the font search afresh
  inside the injected call (42 allocations each over the Liberation
  directory, each failed in turn: no exception, nothing left; a failed
  search is forgotten and the font is the bitmap's). Without them mutant
  t31 (std::bad_alloc out of CreateFontA) survives: the old scenario's
  warm-up had already cached the search.
- `d3d8_shim_mutants.py`: a 'ttf' mode and 31 batch 41 mutants (t01-t31;
  the patterns `--check`ed: 239 mutants, 0 wrong); run at -O2: 29 killed,
  2 equivalent and documented (t15: values above U+10FFFF find no glyph in
  cmap formats 4 and 12 either way; t28: the fixed pitch from the face name
  or the post table agree for the Liberation files); the first run's t30
  survived (no test case of a GL description from another driver: added).
  The bitmap GDI mutants (g01-g26, f01-f03) still killed with the win32
  test pinned to the bitmap font.
- The existing GDI tests (`native_d3d8_shim_win32`, the inject test's
  CreateFontA scenario, `native_gdi_reference_selftest`) pass unchanged.

### Windows text

Changed for Windows: nothing. The batch's code is in the D3D8 shim
(native only), a native shadow patch of W3DShaderManager.cpp (the original
unchanged), Tests/Native, test CMake files and docs. Checked with the
snapshot method (handoff, "Windows text check"; build/b41-runs/epp/epp_all.py):
every unit of the main checkout's MinGW i686 trees (`b23-mingw` debug,
`b14-mingw-rel` release; the main checkout at 74ae16ceb, the base),
preprocessed once with the source root swapped for a `git archive` of
74ae16ceb and once for this worktree at 3ece2f25a (the final code but for
5560d9b89's font file names and 3d665234a's test environment, neither in a
Windows unit), `__TIME__` and `__DATE__` fixed: debug 2035 units, release
2035, none failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 4 --long` (TSan: `-L thread`, three
runs) in trees made from the presets with batch 37's options at 3d665234a,
at most two at a time, each deleted after its run; the -O2 tree again with
`RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j4` to
`-j6`; HOME, XDG_* and TMPDIR in build/b41-runs/home; the retail installs
named by `RTS_RETAIL_*_DIR` and only read; the fonts the configured
/usr/share/fonts/liberation (Liberation 2.1.5). The label `display` is
left out.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 183 of 183 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 183 of 183 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 194 of 194 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 145 of 145 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 95 of 95 | 0 | 0 |

One test more than batch 39b in each tree with the render backend
(`native_d3d8_shim_truetype`). The first -O2 run (at 239868284) failed
`native_ww3d2_link_{zh,generals}`: their Blit_Char checks read the bitmap
font's 'A' and got Liberation's (fixed in 3d665234a by pinning them to the
bitmap font; then the whole -O2 matrix again). Also run:
`native_d3d8_shim_truetype` under TSan (its two-thread case: no report),
the arrow-key frame tests under a load of about 40, the menu test on the
RTX 3090 by hand (`RTS_W3D_ANY_DRIVER=1`).

### Not done, and what is next

- Not reviewed: this batch.
- Not verified: Windows' GDI numbers for Arial (batch 39b's capture tool
  still waits for a Windows machine), macOS (its font directories and
  Arial.ttf by inspection), fonts other than Liberation 2.1.5, CJK text
  (the alternate Unicode font maps to Liberation Sans: .notdef boxes), the
  look on a display by a person (screenshots of hidden runs only), small
  text's softness against Windows' hinted glyphs. The other 179 mutants of
  `d3d8_shim_mutants.py` (D3D8, D3DX, window, AVI) were not rerun: their
  files did not change but Direct3D8.cpp's new function (`--check` clean).
- The 'MISSING: GUI:CustomMission' button in SOLO PLAY is retail data
  (PatchWindow.big's MainMenu.wnd names a string the table lacks): left as
  it is.
- Next: renderer-backend-design.md, section 14, "Next step".

## Batch 41b: the review fixes for batch 41 (2026-11-21)

On the worktree branch `t3/fix-41-reviews`, from a0803e096 (batch 41's
tip, `t3/truetype-font-rasterization`). The findings of two reviews of
batch 41 (Fable 5.2's, reproduced; Astra's items 4 and 5 in part).
Merged with batch 41 into `port/64bit-review-fixes` at 2e8ff24f8
(1c14554b6 then pinned XDG_DATA_DIRS for the W3D tests: batch 39c's
checker caught the merge); not pushed. Reviewed by Fable 5.2 and Astra:
their findings are batch 41c's (below). The runs recorded here are the
branch's, before the merge.

### Commits

| Commit | What |
| --- | --- |
| 6429462cb | TrueType: damaged fonts checked (the cmap stb_truetype reads, every glyph's outline), tiles on a fixed grid, stb_truetype's allocations checked, transient failures retried, the first search allocation-free; the tests; `Tests/Native/tools/ttf_metrics.py`; Liberation 2.x checked |
| 17fe177de | `native_client.sh --font-dir`: relative directories made absolute, a directory without a font warned about |
| 994eade14 | `d3d8_shim_mutants.py`: batch 41b's mutants u01-u27, batch 41's patterns moved; four tests the run showed weak strengthened |
| 759bcdab2 | Native shadows: W3DVolumetricShadow.cpp's HLOD casts (both games); the detail level's clock |
| 09e112457 | The detail level's test hooks (a GPU's renderer, a clock), the GPU menu and High match tests, `ww3d2_native_mutants.py --engine` |
| c81922613 | A cmap record past the table's length (mutant u01 survived at -O2) |
| (docs) | This record, the handoff's line, design section 14's sentence on the clock |

### The findings and their fixes

1. **No test ran above Low.** Every ctest runs on llvmpipe, so checkMenu's
   High branch never ran. A test hook makes the shim's GL adapter name a
   GPU's renderer: `d3d8shim::setTestAdapterRenderer` (Shim.h; a fixed
   buffer, no allocation in GetAdapterIdentifier; the software device is
   not affected), called only by the W3D test driver
   (`w3dframe::applyDetailHooks`, from `RTS_W3D_TEST_GPU_RENDERER`; the
   client never reads it). checkMenu takes its expectation from the
   renderer the adapter names and checks that a hook given is a GPU's.
   New tests: `native_retail_{zh,generals}_w3d_menu_gpu` (an RTX 3090's
   renderer string; High, the shell map on). The High match the review
   ran exited 1 in the ASan tree from two UBSan reports, "downcast of
   address ... which does not point to an object of type 'HLodClass'" at
   W3DVolumetricShadow.cpp:1315 (RenderVolume) and :1855 (updateVolumes;
   Generals 1207 and 1747): the shadow volumes, drawn from High up, cast
   every caster to HLodClass, a mesh one too. A native shadow of the file
   in both games (`w3dvolumetricshadow-hlod`, three occurrences each, the
   debug build's getRenderCost too) casts with `dynamic_cast` (null for a
   mesh caster: `hlod` is only used for geometry made from an HLOD,
   `m_meshRobjIndex >= 0`), and `w3dvolumetricshadow-hlod-assert` asserts
   on the caster itself (what the static cast's null test meant). The
   LeakSanitizer report after them is 16 bytes `__cxa_demangle` allocates
   inside libubsan's report path (`__ubsan_handle_dynamic_type_cache_miss`,
   seen in the mutants' runs): the sanitizer's own allocation, made only
   while it reports; with nothing reported it does not happen, so no
   suppression was added. New tests: `native_retail_{zh,generals}_w3d_match_high`
   (the USA match, 1800 logic frames, High from the GPU hook,
   `RTS_W3D_MATCH_DETAIL=High` checked by checkMatch: shadow volumes and
   decals on); both pass in the sanitizer trees.
2. **High on a GPU failed with a low or zero clock.** The batch 41 shadow
   mapped only the CPU's class; GameLOD still compares the measured clock
   with the preset's (within 0.94; the retail presets' lowest High P4 is
   1500 MHz, the fastest asks 2500): on arm64 cpudetect measures 0 (its
   counter's rate is not the CPU's) and Low followed, on x86 any base
   clock (the TSC's rate) under 1410 MHz too. The shadow's
   `rtsNativeLodClock` gives a CPU cpudetect does not class, or an
   unmeasured clock, at least 3000 MHz (`RTS_NATIVE_LOD_CLOCK_FLOOR`, above
   2500 / 0.94). Why that is right natively: the clock stood for a 2003
   CPU class's speed, every CPU a 64-bit build runs on outruns those (a
   1.1 GHz laptop part outruns a 3 GHz Pentium 4 per core), and the TSC
   gives the nominal clock, not the boost one; a CPU cpudetect classes
   keeps its measured clock (wrong, batch 41c: cpudetect reads only the
   low model nibble, so Sandy Bridge to Meteor Lake class as Pentium IIIs
   and kept a low clock; the floor now holds for every CPU). The floor also keeps GameLOD's "really low MHz"
   (ReallyLowMHz 600: setStaticLODLevel turns the shell map off) from
   catching a clock of 0. Batch 41's comment ("every CPU ... outruns the
   presets' P4 2.5 GHz", with the measured clock kept) and design section
   14's sentence corrected. Tested through a second hook,
   `rtsNativeLodTestClock` (`RTS_W3D_TEST_CPU_MHZ`): Zero Hour's GPU menu
   test measures 0, Generals' 1200; checkMenu checks the clock is not
   "really low".
3. **A glyph window at the baseline row.** stb_truetype clamps edges that
   end above its window only when the window's origin is not row 0; the
   window `rasterize` passed started at the part asked for, so
   `ExtTextOutW(dc, 0, -tmAscent, ...)` with 'g' asserted (`z->ey >=
   scan_y_top`, trees with asserts) or drew pixels wrong (the -O2 tree:
   453 to 567 per face in the new test, first at 'g' at (6, -15)). Now a
   glyph is rasterized in tiles of 64 x 64 on a grid fixed by its box,
   only those the part asked for meets: each pixel comes from the same call
   whatever part is asked (an edge crossing a window's top is started at
   that top, so a window of the part's own rounds differently), no tile is
   wider than the scanline stb_truetype keeps on its stack, and no tile
   starts at row 0 (the grid's rows start a row above the box when its top
   is a multiple of 64). Test: every glyph of "gjpqyQ_W@|Hf" and U+00C5 at
   16, 19 and 40 pixels, 'j' at 88 and 'Q' at 91 (box tops at -64, rows
   below the baseline), every face and the simulated bold, drawn with the
   cell's top at every row from one below the bitmap's top to a whole cell
   above, and with the pen at every column across the left edge, against
   the glyph drawn whole: 0 of about 45 million pixels differ.
4. **Damaged fonts crashed.** `load()` now checks what stb_truetype reads
   besides the tables: the character map it picks (the encoding records
   inside the cmap table; the subtable of the last Microsoft Unicode BMP /
   full or Unicode-platform record, as stbtt_InitFont picks it; formats 0,
   6, 12 and 13 inside the file; format 4's searchRange / entrySelector /
   rangeShift as the specification derives them from the segment count,
   which keeps stb_truetype's binary search inside the arrays, its arrays
   and every segment's glyph-index entries inside the file; another format
   refuses the file: stb_truetype asserts on format 2) and every glyph's
   outline (`GlyphCheck`, mirroring stbtt__GetGlyphShapeTT's reads inside
   the glyph's loca range: a simple glyph's endpoints, instructions,
   flags with their repeats and coordinates, a contour whose off-curve
   first point is the last point refused, since stb_truetype reads the
   point after it; a composite's records, offsets required (matching
   points: stb_truetype asserts), at most 8 levels without a cycle, the
   components' placements inside stb_truetype's 16-bit vertices, at most
   2^20 vertices). A glyph that fails is drawn as .notdef (and a glyph the
   cmap names past maxp's count); a file whose 'a' fails is refused.
   Tests: refused files (every cmap subtable offset past the end, the
   records past the table, format 4's header, format 2, a format 4
   glyph-index array past the end, a format 12 group count past the end),
   a format 12 map read, damaged glyphs drawn as .notdef with the rest of
   the file used (U+00C1 a composite of itself, a cycle of two, a chain of
   eleven, a component placed by matching points, one moved past 16 bits,
   'b' one off-curve point, 'b''s outline past its glyph, a character
   mapped past maxp, .notdef itself a composite of itself: missing
   characters draw nothing), and a seeded fuzz of 240 files (one to eight
   byte changes in Liberation Sans' cmap, glyf, loca or hmtx, mostly their
   first 64 bytes) drawn at 16, 40 and 100 pixels: about two thirds used,
   one third refused, no crash; 9000 more files with three other seeds by
   hand (`RTS_TTF_FUZZ_SEED`, `RTS_TTF_FUZZ_FILES`) in the GCC ASan tree:
   no crash, no report. The old code: a SIGSEGV in `ttUSHORT` inside
   CreateFontA at the first cmap case and in the fuzz.
5. **A failed allocation was kept as 'no font'.** `load()` now answers
   Loaded, Refused or Transient: an allocation failure, and open, fstat or
   mmap failing with EMFILE, ENFILE, ENOMEM, EINTR, EAGAIN or ENOBUFS, are
   no answer: `find()` keeps nothing for that family and weight (nor tries
   the chain's next names in its place), the font gets the bitmap font and
   the next CreateFont asks again; a directory that cannot be listed for
   such a reason forgets the whole search. Other open errors (no such file,
   no permission) refuse the file as before. The search's state and the
   loaded-file list live in static storage (placement new), so the first
   search allocates nothing outside the try: its "new Search" had thrown
   out of CreateFontA. Tests: descriptors running out (RLIMIT_NOFILE
   lowered, /dev/null opened until EMFILE) during the search and during
   the bold file's load: the bitmap font meanwhile, the files afterwards;
   the inject test's search scenarios check that the next CreateFontA gets
   the file; a fresh-process scenario (`alloc_inject::injectOnce`; the
   test runs itself again, `native_d3d8_shim_test --inject-fresh-font N`,
   for N = 1 .. 68) fails each allocation of a process's first two
   CreateFontA calls in turn. The old code: allocation 2 escaped
   CreateFontA (`std::bad_alloc`), allocations 45, 46, 50 and 51 left
   regular Arial the bitmap's or bold Arial the regular file.
6. **stb_truetype's own allocations were unchecked.** `STBTT_malloc` is
   `operator new(std::nothrow)` (the injection harness sees it) and a
   failure is noted for the thread; `rasterize` answers false when the
   outline or a tile could not be made, and ExtTextOutW answers FALSE (it
   answered TRUE with the glyph blank). The tiles make the scanline malloc
   for windows wider than 64 pixels unreachable (it was dereferenced
   unchecked). New inject scenarios: ExtTextOutW of "WgÅH" at 16 and
   100 pixels (W's 93 columns), each allocation failed in turn (27 and 41,
   at least 12 required: stb_truetype's own among them): TRUE only with
   every pixel of the run with nothing failing. The old code with only the
   allocator routed: "TRUE, but the pixels are not those drawn with
   nothing failing" and a SIGSEGV at address 0 (the scanline). Not
   changed: FontCharsClass ignores ExtTextOutW's answer (render2dsentence.cpp,
   as on Windows), so the engine still keeps the blank glyph after such a
   failure; not caching it would need a change of the engine's glyph cache,
   which Windows does not have either.
7. **`native_client.sh --font-dir` relative to the install.** The
   directories are made absolute (realpath -m) before the client starts in
   the install; one with no `*.ttf` (any case, seven levels deep) is warned
   about. `native_client_launcher` checks both (the old script: the
   relative list reached the client unchanged, no warning).
8. **`ttf_metrics.py` was not in the repository.** Committed
   (`Tests/Native/tools/ttf_metrics.py`: what it reads, the GDI rules it
   applies, which numbers of the test it printed; `--dump` lists a file's
   tables, cmap records and composites). The test reads head's
   fontRevision and exits 77 with a message for anything but Liberation 2.x
   (`SKIP_RETURN_CODE 77`); configure looks in Liberation 2's directories
   first (Debian installs 1.x in truetype/liberation, 2.x in
   truetype/liberation2).

### Test strength

- `d3d8_shim_mutants.py` (GCC ASan): batch 41b's 27 mutants (u01-u27) and
  batch 41's 31 with their patterns moved: 55 killed as expected, 3
  equivalent and documented (t15, t28 and u07: a cycle not seen as one is
  refused by the depth limit eight levels later). The first run showed
  four weak tests (u04: the format 4 damage sat in 'a''s segment, refused
  for 'a' anyway; u15: a damaged .notdef drew nothing either way; u16:
  'H' at 92 pixels has no rows below the baseline; u27: a refusal in the
  catch was overwritten by the next assignment, `ok && InitFont` now);
  after the fixes all four killed.
- `ww3d2_native_mutants.py --engine` (new: the engine's shadow units
  against their retail ctests, with the ctest's own command and
  environment): the detail shadow deleted, each half deleted, the clock
  floor removed, the floor for unmeasured clocks only (Generals' 1200 MHz),
  the HLOD cast restored in either game: 7 killed in the GCC ASan tree (the
  last two by the UBSan reports above; they need a sanitizer tree).
- Fail-first, besides the mutants: the old TrueType units linked into the
  new tests (`build/b41b-runs/mutantn.sh`, scratch): the damaged, fuzz,
  windows and transient sections fail or crash (above); the old launcher
  fails both new checks.
- Not mutated: `setTestAdapterRenderer` (the GL-window test checks it; a
  broken hook fails the GPU menu tests, whose recommendation is then Low).

### Windows text

Changed for Windows: nothing. The batch's code is in the D3D8 shim (native
only), native shadow patches (NativeShadow.cmake returns on WIN32; the
originals unchanged), Tests/Native, test CMake files and docs. Checked with
the snapshot method (handoff, "Windows text check";
build/b41b-runs/epp/epp_all.py, scratch): every unit of the main
checkout's MinGW i686 trees (`b23-mingw` debug, `b14-mingw-rel` release;
their compile commands of 2026-11-19), preprocessed once with the source
root swapped for a `git archive` of a0803e096 (batch 41's tip) and once for
this worktree at 09e112457 (the code final; c81922613 changes a test only),
`__TIME__` and `__DATE__` fixed: debug 2035 units, release 2035, none
failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 3 --long` (TSan: `-L thread`, three
runs) in trees made from the presets with batch 37's options at 09e112457
(the default tree at c81922613), at most two at a time, each deleted after
its run; the -O2 tree again with `RTS_BUILD_RENDER_BACKEND_GL=OFF`; the
default tree (`linux-amd64-experimental` with the foundation tests on).
Builds `-j3` to `-j6`; HOME, XDG_* and TMPDIR in build/b41b-runs/home; the
retail installs named by `RTS_RETAIL_*_DIR` and only read; the fonts the
configured /usr/share/fonts/liberation (Liberation 2.1.5). The label
`display` is left out.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 187 of 187 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 187 of 187 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 198 of 198 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 145 of 145 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 95 of 95 | 0 | 0 |

Four tests more than batch 41 in each tree with GL
(`native_retail_{zh,generals}_w3d_menu_gpu` and `_w3d_match_high`). Also
run: `native_d3d8_shim_truetype` under TSan (no report), 3000 more fuzzed
fonts in the Clang ASan tree (its UBSan checks float-to-integer
conversions too; no report), the batch 41b shim mutants at -O2 (26 of 27
killed, u07 equivalent: u01 survived at first, reading 65535 records past
the file did not fault without ASan; a record past the table's length but
inside the file added, then killed in both configurations), the engine
mutants in the GCC ASan tree (above).

### Not done, and what is next

- Not changed: the engine caching a blank glyph after ExtTextOutW fails
  (finding 6, above). Not verified: Liberation 1.x (the skip path ran only
  by reading), a real GPU after these changes (the hooks stand in), arm64
  (the zero clock is the hook's), macOS.
- Seen, not changed (not this batch's): the W3D engine writes an empty
  file named `Native\StatisticsDump.txt` beside the executable's directory
  (a Windows separator in its path; also in batch 41's trees).

## Batch 43: display modes and full screen for the native client (2026-11-22)

On the worktree branch `t3/native-fullscreen`, from 1c14554b6
(`port/64bit-review-fixes`). The native client was windowed only: an 800 x
600 window whatever the engine asked, the stored resolution stretched into
it (batch 38b), the adapter's mode list the desktop's mode alone, the
options menu's resolution list and the engine's Windowed setting untested
natively. Not pushed, not merged, not reviewed. Written in parallel with
batch 42 (movies, `t3/native-movies`).

### Commits

| Commit | What |
| --- | --- |
| d51c2c50b | The shim: the current (desktop) mode apart from the mode list (`Config::currentMode`), a hook after each CreateDevice and Reset (`Config::presented`) |
| fc1a807c4 | `D3D8Shim/DisplayModes.h`: the mode list, a stored resolution replaced, the bit depth, the window's presenter; GLWindow high density, its SDL backend, full screen followed; `native_display_modes`, `native_display_window_{offscreen,dummy}` |
| 347d7aaec | The client: `W3DNativeDisplay` (a native shadow line of W3DGameClient.h), the display's modes in the shim, the window following each device, `display:` lines |
| c887b8e31 | `checkDisplay` (`Headless/w3d_display_modes.cpp`): `native_retail_{zh,generals}_w3d_display_windowed`, `native_retail_zh_w3d_display_{fullscreen,refused,stored_zero,stored_huge,stored_negative}`; the grids `Data/w3d_display[_generals]_1024x768.txt` |
| 7160a46c3 | `w3d_match_det.sh`'s run d (the display changed mid-match: the CRCs equal); `client_smoke.sh`'s fullscreen variant (`native_retail_zh_client_fullscreen`) |
| 8e12b6db9 | `native_client.sh --fullscreen` / `--exclusive`; `Tests/Native/tools/display_modes_mutants.py` |
| f3d336f50 | The grids: the debug builds' "Debug: Load Map" button masked; the mutation script's archive copy |
| 20dd78ed7 | The desktop listed by `take()` alone (mutant m04 survived `operator[]`); a 16-bit desktop tested |
| (docs) | This record; one line each in the handoff, platform-status and design section 13 |

### How the Windows engine does it (what is emulated)

- **The setting.** `TheGlobalData->m_windowed` comes from GameData.ini's
  `Windowed` (retail: full screen), `-win` and `-fullscreen`. Options.ini
  holds only `Resolution = W H` (OptionPreferences::getResolution; the
  options menu writes it at ACCEPT, DeclineResolution writes the old one
  back): **no windowed key is written by the Windows engine**, and none is
  natively (the windowed test checks Options.ini has none).
- **The list.** W3DDisplay::getDisplayModeCount lists the adapter's modes
  of 24 bits or more and at least 800 wide (upstream's filter; the retail
  4:3 filter is gone), from DX8Wrapper::Enumerate_Devices'
  EnumAdapterModes, each size and depth once.
- **A change at run time.** The options menu's ACCEPT calls
  `TheDisplay->setDisplayMode(x, y, depth, TheDisplay->getWindowed())`
  (only the size changes: the retail menu has no windowed control), then
  recreates the shell's layouts and the control bar and asks for
  confirmation (MessageBox.wnd's OK / CANCEL; CANCEL restores the old mode).
  W3DDisplay::setDisplayMode -> WW3D::Set_Device_Resolution ->
  DX8Wrapper::Set_Device_Resolution: Resize_And_Position_Window (the
  window's client sized to the resolution, centred in the work area) and
  a device Reset. **Set_Device_Resolution ignores the windowed state and
  the bit depth** ("TODO: support changing windowed status and changing
  the bit depth"), and Display::setDisplayMode never stores the windowed
  flag: on Windows a setDisplayMode with another windowed state changes
  nothing but the size. Alt+Enter is not in the game (not added).
- **Pixels.** Upstream's executables are per-monitor DPI aware
  (`Main/app.manifest`: PerMonitorV2): a resolution, a window's client size
  and the desktop's mode are physical pixels.
- **Capture.** Mouse::canCapture's rules (the cursor confined to the window:
  by default in a match, windowed or not, and in the full-screen menus;
  Options.ini's `CursorCaptureEnabledIn*` keys) read
  `TheDisplay->getWindowed()`.

### What the native client does now

- **The mode list** (`d3d8shim::buildModeList`, DisplayModes.h): SDL's
  full-screen modes of the window's display and its desktop mode, each as
  pixels (size x density; this machine's Wayland output lists the desktop
  as 2560 x 1440 at 1.5 for its 3840 x 2160 panel), 24 bits or more, each
  size once at its highest refresh rate, X8R8G8B8, ascending as Windows
  drivers list them; bad modes (fewer than 24 bits, empty, negative, a side
  over 16384, a density that is not a positive finite number) left out
  with a note; no usable mode: 800 x 600 assumed. The desktop's mode is the
  shim's current mode (`Config::currentMode`: GetAdapterDisplayMode, the
  windowed format, the desktop and monitor size for
  Resize_And_Position_Window). On SDL's offscreen and dummy drivers the
  list is their 1024 x 768 desktop alone (they have no full-screen modes);
  the tests add theirs (`RTS_W3D_TEST_DISPLAY_MODES`, the test driver's
  hook only).
- **The window follows the device** (`WindowPresenter`, through
  `Config::presented` after each CreateDevice and Reset for the
  application window): windowed, out of full screen and the client sized
  to the back buffer's pixels (natively the engine's own
  Resize_And_Position_Window runs only for a run-time change: its call in
  Set_Render_Device is under `#ifdef _WIN32`); full screen, SDL's desktop
  full screen (a borderless window over the display at the desktop's mode,
  the back buffer stretched over it by the GL device's present: the safe
  default, Wayland compositors do not let clients switch modes) or, with
  `RTS_NATIVE_FULLSCREEN=exclusive` (`native_client.sh --exclusive`),
  SDL's exclusive full screen at the display mode of the back buffer's
  pixels when the display has one (on Wayland SDL emulates it by scaling);
  no such mode, or refused: desktop full screen. A refused full screen
  leaves the window windowed at the back buffer's size and the client
  usable, never an abort. Each step is a `display:` line on stdout and in
  the engine's debug log. While full screen, SetWindowPos (the engine's
  Resize_And_Position_Window) neither sizes nor moves the window and the
  HWND's client size is the window's pixels.
- **The engine's display** (`W3DNativeDisplay`, W3DDisplay with three
  overrides, created by a fourth native shadow line of W3DGameClient.h,
  `w3dgameclient-display`): a stored resolution that cannot be used (a
  side outside 320..16384; full screen, not one of the display's modes) is
  replaced before W3DDisplay::init by the first listed mode of at least
  800 x 600, with a line (the engine's own third attempt reaches the same
  mode [batch 43b: not always, it filters by width first; fixed there], but silently and only after two device creations were refused:
  without the replacement, mutant d01, a stored 0 x 0 and -5 x -5 both
  end at 800 x 600 with no word); setDisplayMode takes a bit depth other
  than 16, 24 or 32 as 32 and refuses an unusable size (a line each), and
  a change of the windowed state resets the device through
  Set_Render_Device's reset path, so the window and the capture rules follow
  (nothing in the game's UI asks for it); when the video driver refused
  full screen the engine's display is told it is windowed (the windowed
  capture rules; `m_windowed` itself, the user's setting, is kept, so the
  main menu's EXIT GAME still asks as in full screen).
- **High density.** The window is made with SDL_WINDOW_HIGH_PIXEL_DENSITY:
  its drawable is the display's pixels (a scaled Wayland output, a Retina
  display), so a windowed back buffer is shown pixel for pixel [batch 43b: not at a fractional density, 1024 at 1.5 was 1025; fixed there] (as a
  PerMonitorV2 Windows build) and full screen at the display's pixel size
  (3840 x 2160 here) is 1:1 when the stored resolution says so; the UI is
  laid out in the engine's resolution as always. The shim's sizes and
  positions are pixels, SDL's its units (divided by the window's density,
  positions from its display's origin); mouse positions were already
  scaled by the density and the stretch (batch 38b).
- **Cursor capture.** Unchanged code: SDL3Mouse's capture is SDL's mouse
  grab, the engine's rules decide; full screen now really is full screen
  (the engine's state and the window's agree), so the full-screen menus
  capture the cursor and the windowed ones do not (checked both ways).
- **The launcher**: `-win` stays its default; `--fullscreen` passes
  `-fullscreen`, `--exclusive` also `RTS_NATIVE_FULLSCREEN=exclusive`.

### Tests (all through ctest, SDL's offscreen and dummy drivers)

- `native_display_modes` (pure): pixels from densities, this machine's
  Wayland and X11 lists and the offscreen one, refresh rates, every kind of
  bad mode, no usable mode, stored resolutions (0 x 0, 99999 x 99999, -5 x
  -5, 319, 16385, 2^32 - 1, the minimum of long long; windowed and full
  screen), the fallback without an 800 x 600 mode, bit depths, the test
  hook's syntax, `RTS_NATIVE_FULLSCREEN`'s values, the presenter over a
  fake platform accepting or refusing each request (desktop, exclusive
  with and without a mode, leaving full screen), the shim's current mode,
  the hook after CreateDevice and Reset and not after a refused one, a
  throwing hook.
- `native_display_window_offscreen`: the GL window shown on SDL's
  offscreen driver (on no display), a GL device made and reset through
  IDirect3D8 with the client's hook: windowed sized to the back buffer,
  desktop full screen over the 1024 x 768 display with the 800 x 600 back
  buffer presenting, SetWindowPos ignored while full screen, windowed
  again, exclusive without a mode, a refusing platform (windowed, the device
  presenting), the HWND's client size the window's throughout.
  `native_display_window_dummy`: the same presenter over a dummy-driver
  window (no GL).
- `native_retail_{zh,generals}_w3d_display_windowed` (`checkDisplay`, the
  driver's init mode with -noshellmap): the shim's and the engine's lists
  and the options menu's resolution box; 1024 x 768 chosen by clicks (the
  box's button, the list's row), ACCEPT, the confirmation's OK: the back
  buffer, the window and its HWND 1024 x 768, the main menu's buttons
  scaled by 1.28, Options.ini `Resolution = 1024 768` (written at ACCEPT),
  the frame against a 16 x 12 grid at 1024 x 768
  (`Data/w3d_display[_generals]_1024x768.txt`, llvmpipe's tolerance, the
  debug counters and the cursor masked; two runs agree to 0.0), a click at
  the new layout landing; 800 x 600 declined (CANCEL): 1024 x 768 again
  and in Options.ini; full screen and back through setDisplayMode (the
  window over the display, the cursor captured, a click landing); a bit
  depth of 7, a 0 x 0 mode; the GL device's report clean; EXIT GAME.
- `native_retail_zh_w3d_display_fullscreen`: `-fullscreen` with a stored
  1000 x 700 (no mode: 800 x 600, a line), desktop full screen over the
  1024 x 768 display with the 800 x 600 back buffer stretched, the cursor
  captured, clicks landing through the stretch; 1280 x 1024 by the menu
  (shrunk over the display) and persisted; windowed at 1280 x 1024 and
  full screen again (the capture released and taken); EXIT GAME with the
  quit box.
- `native_retail_zh_w3d_display_refused`: `-fullscreen`, exclusive asked,
  the platform refusing (`RTS_W3D_TEST_REFUSE_FULLSCREEN`): two notes, the
  window windowed at 800 x 600, the engine's display windowed, the cursor
  free, the menus usable, a resolution change refused again and windowed at
  its size.
- `native_retail_zh_w3d_display_stored_{zero,huge,negative}`: Options.ini's
  `Resolution = 0 0`, `99999 99999`, `-5 -5`: 800 x 600 with the line, the
  menu usable.
- `native_retail_zh_w3d_match_deterministic`'s run d (`w3d_match_det.sh`):
  the lockstep USA match with the display changed at logic frames 150
  (full screen, the back buffer stretched), 450 / 451 (1024 x 768 and back)
  and 750 (windowed): the 13 logic CRCs equal run a's, the commands at the
  same logic frames. One command's ground point moved a unit: the round
  trip leaves the tactical view a row shorter (800 x 480 -> 1024 x 614 ->
  800 x 479: Display::setDisplayMode scales the view with truncation,
  shared code, the same on Windows), so the same clicked pixel names a
  point a unit away; client-side, the CRCs do not depend on it.
- `native_retail_zh_client_fullscreen`: the playable client through the
  launcher's `--fullscreen` (hidden): the device presents full screen, the
  window desktop full screen; the other client runs check the windowed
  line. `native_client_launcher`: `--fullscreen`, `--exclusive`.
- Kept passing: `native_retail_zh_w3d_match_stretched` (batch 39: a stored
  2560 x 1440 in an 800 x 600 window; the window is now sized to 2560 x
  1440 by the device and the test makes it 800 x 600 afterwards, as a
  compositor would).

### Test strength

- `Tests/Native/tools/display_modes_mutants.py` (GCC -O2 tree, GL on): 36
  mutants of the batch's units (the mode rules, the presenter, the shim's
  current mode and hook, GLWindow's SDL side, W3DNativeDisplay, the
  client's wiring), each test's program relinked with the mutated unit and
  run with ctest's own command and environment. First run: 31 killed, 4
  equivalent as documented, 1 survived: m04 (the desktop's mode not taken
  into the list) was masked by `sizes[...]`, std::map's operator[]
  inserting the desktop's size anyway; the code uses find now and a 16-bit
  desktop is tested; m04 then killed (20dd78ed7). Equivalent here, by
  design of the drivers: g05 (the exclusive mode dropped: SDL's offscreen
  and dummy drivers list no full-screen mode), g06 (the windowed size not
  divided by the density: the drivers report 1), g07 (SDL's flag not
  checked after a request: those drivers always reach the state asked),
  d06 (the bit depth not substituted: DX8Wrapper's Set_Device_Resolution
  ignores it; only the windowed change's reset reads it).
- Fail-first: the batch's new tests do not build against 1c14554b6 (their
  interfaces are new); the mutants revert each behaviour to the old one
  instead: e01 (batch 38's desktop-only list), e02 (the window not
  following the device: windowed only), d01 (no replacement of a stored
  resolution: 0 x 0 and -5 x -5 end at 800 x 600 through the engine's
  silent third attempt), s02 / s04 (no hook), all killed.
- The grid check failed once for a real difference: the GCC ASan tree's
  main menu has the debug-only "Debug: Load Map" button (49.3 per channel
  in its cells); masked since, both builds agree with the -O2 grid to 0.0.

### Windows text

Changed for Windows: nothing. The batch's code is in the D3D8 shim
(native only), the native client's units (native only), a native shadow
patch (NativeShadow.cmake returns on WIN32; the original unchanged),
Tests/Native and docs. Checked with the snapshot method (handoff, "Windows
text check"; build/b43-runs/epp/epp_all.py, scratch): every unit of the
main checkout's MinGW i686 trees (`b23-mingw` debug, `b14-mingw-rel`
release), preprocessed once with the source root swapped for a `git
archive` of 1c14554b6 and once for this worktree at 20dd78ed7 (the code
final), `__TIME__` and `__DATE__` fixed: debug 2035 units, release 2035,
none failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 3 --long` (TSan: `-L thread`, three
runs) in trees made from the presets with batch 37's options and the GL
backend on, at 20dd78ed7 (the code final), at most two at a time, each
deleted after its run; the -O2 tree again with
`RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j4` to
`-j6`; HOME, XDG_* and TMPDIR in build/b43-runs/home; the retail installs
named by `RTS_RETAIL_*_DIR` and only read. The label `display` is left out
(no test opened a window on the user's display).

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 204 of 204 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 204 of 204 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 215 of 215 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 147 of 147 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 96 of 96 | 0 | 0 |

New in each tree with GL: `native_display_window_{offscreen,dummy}`, the
eight `native_retail_*_w3d_display_*` and `native_retail_zh_client_fullscreen`
(`native_display_modes` also without GL). Also run: the mutants (above),
`native_retail_zh_w3d_match_deterministic` with its new run d in the -O2
tree before the matrix (533 s), the display tests in the GCC ASan tree
before it.

### macOS (by inspection only; nothing macOS-specific was written)

- **Retina.** SDL reports a Retina display's modes in points with a pixel
  density of 2 (a 1440 x 900 mode is 2880 x 1800 pixels); the list
  multiplies them out, so the resolution box offers pixels, as a
  PerMonitorV2 Windows build does. SDL_WINDOW_HIGH_PIXEL_DENSITY is what
  gives a Retina drawable (without it macOS scales a point-sized drawable);
  the window's sizes and positions are converted by its density (plain
  SDL3 API). Not run.
- **Full screen.** SDL's desktop full screen on macOS uses a Space of its
  own by default (`SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES`): an animated,
  asynchronous transition; the presenter's SDL_SyncWindow waits for it
  (within SDL's limit) and reads SDL's flag afterwards, so a transition
  still running would read as refused and the window be made windowed
  (not seen; unverified). Exclusive full screen switches the display's mode
  without a Space. The user can leave a Space's full screen from the OS
  (the green button, ctrl-cmd-F [unconfirmed: not run on macOS]), as a Wayland compositor's key can; SDL
  then sends the window's leave-full-screen and size events: the HWND's
  size follows (GLWindow::handleEvent) and the mouse stays mapped, but the
  engine's display still says full screen (the capture rules lag) until
  the next mode change (not handled: below).
- The mouse grab, the menu bar and the Dock in full screen: SDL's; not
  looked at further.

### What is not verified

- No real display mode was used on the compositor: every run was on SDL's
  offscreen or dummy driver (no window on the user's display); the
  presenter's SDL calls on Wayland / X11 (Hyprland's handling of a
  full-screen request, a tiled window refusing the asked size, SDL's
  Wayland mode emulation for exclusive full screen), exclusive full screen
  anywhere (the offscreen and dummy drivers list no mode: the mutant that
  drops the exclusive mode survives there, g05 above), a display density
  other than 1 (the drivers report 1: the windowed size and position
  conversions by density are equivalent there, g06; the density's rules
  are tested in the pure list), the presented image of a full-screen window
  (offscreen's EGL surface keeps its creation size; the back buffer is what
  is checked), multiple monitors, macOS, Windows.

### Not done, and what is next

- A full screen left from outside (the compositor's or the OS's own key):
  the window's size is followed, the engine's windowed flag and the
  presenter's state are not (the capture rules lag until the next mode
  change). SDL's leave/enter full-screen events could tell the engine's
  display.
- Letterboxing: a back buffer of another aspect is stretched over a
  full-screen display (D3D8's windowed rule, batch 38b's mouse mapping);
  a 4:3 resolution on a 16:9 display is distorted (Windows' full-screen
  mode switch leaves it to the monitor's scaler).
- Upstream candidates (shared code, not changed): Display::setDisplayMode's
  view rescale truncates (a resolution's round trip loses a row of the
  tactical view); OptionPreferences::getResolution accepts negative sizes;
  DX8Wrapper::Set_Device_Resolution ignores the windowed state and the bit
  depth.
- A hands-on run on this machine's display (the launcher's `--fullscreen`
  and `--exclusive`, a resolution change from the options menu, the
  scaled output) is the next check.

## Batch 42: movies (2026-11-22)

On the worktree branch `t3/native-movies`, from 1c14554b6
(`port/64bit-review-fixes` with batch 41b merged). The retail games' Bink
movies played by the native client: the intro (the EA logo, the sizzle
movie), the campaign's loading-screen movies, the score screen's, the
Generals Challenge portraits and "VS" in their windows, script movies.
Before, the native player was `BinkVideoPlayer` over a `BinkLoader` that
finds no binkw32.dll: every movie opened nothing. Not pushed, not merged,
not reviewed.

### Commits

| Commit | What |
| --- | --- |
| bd076b700 | The movie layer (`rts_native_movie`: MoviePlayback, MovieAudio.h), NativeVideoPlayer, `RTS_BUILD_FFMPEG_VIDEO`; the retail reference tables (tools/movie_reference.py) and the engine-free tests |
| d76c38f01 | OpenAL: getHandleForBink the manager's movie output, movie channels, their tests and the A/V sync test |
| 69760c56a | The client: W3DGameClient.h's native shadow creates the native player; the W3D driver's intro / window / damaged-movie tests; launcher `--movies off` / `--video-log`; the client intro test; the `linux-amd64-play` preset |
| c27b26f36 | A cut movie ends when its data does (it was held to the header's time); the decoder's wait and push in one lock hold; tests the first mutant run showed weak |
| ad4e201e5 | `Tests/Native/tools/movie_mutants.py` |
| c03cdc88b | Mutant m13 marked equivalent, with the reason |
| 4255e4b2d | OpenAL: the refill thread's channel list grown under its lock (TSan found the race); `Data/openal.tsan.supp` |
| b44dadaaf | The intro test's click check waits by real time (an -O2 failure) |
| (docs) | This record, one-line updates in the handoff, platform status and design section 13 |

### The movies

103 Bink files, 978 MB, 83421 frames, all loose under the installs' Data
folders (none in a .big archive: every archive's directory was searched for
".bik"), all Bink 1 ('BIKi'), yuv420p, binkaudio_dct sound where they have
sound, one sound track each:

| Where | Files | Frames | With sound |
| --- | --- | --- | --- |
| Zero Hour, Data/Movies (GC_Background 800x600, VS_small 96x120) | 2 | 251 | 1 |
| Zero Hour, Data/English/Movies (EA_LOGO 720x486 and 640, sizzle_review 800x600 and 640, 15 MD_* campaign transitions, 20 Comp_* challenge portraits 400x324 at 15 or 30 fps) | 39 | 24734 | 19 |
| Zero Hour, ZH_Generals/Data/Movies (Generals' campaign movies) | 29 | 27618 | 29 |
| Generals, Data/english/Movies (EA_LOGO, sizzle_review and their 640s) | 4 | 3200 | 4 |
| Generals, Data/Movies (the 29 campaign and victory movies) | 29 | 27618 | 29 |

Video.ini (INIZH.big / INI.big) names them: `EALogoMovie`, `Sizzle` (and
their 640s: Intro.cpp picks them when GameLOD's memory check fails),
`VSSmall`, `GeneralsChallengeBackground`, `Portrait*Left/Right`, `MD_*`
(Zero Hour); `*Campaign*`, `*CampaignVictory*` (Generals). The engine's
users: `Intro` (Display::playMovie, the whole screen), `LoadScreen` (the
campaign's movie in a blocking loop; the challenge portraits and VS through
a `WindowVideoManager`), `ScoreScreen`'s `PlayMovieAndBlock`, the control
bar and `InGameUI::playMovie` / `playCameoMovie` (scripts), `Display`'s
script movies. The engine skips a movie with ESC only (WindowXlat during
the intro and in-game, `GameClient::isMovieAbortRequested` in the loading
screens, ScoreScreen's own check); a mouse click skips nothing (on Windows
neither). Movies have no subtitles in this engine (its "military subtitles"
are speech's). `-nologo` skips the intro (and -headless, -replay, ...);
there is no switch for the other movies (natively `RTS_NATIVE_VIDEO=off`,
the launcher's `--movies off`).

### Design

What was there: upstream's `FFmpegVideoPlayer` / `FFmpegFile`
(`RTS_BUILD_OPTION_FFMPEG`, a vcpkg option of the Windows builds, off) decode
on the engine's thread inside `isFrameReady`'s caller, time frames by the
system clock from the stream's creation, answer `frameIndex` from the
decoder's own count, never wrap, convert `R8G8B8` as RGB (Direct3D's is
B, G, R), and under `RTS_USE_OPENAL` (defined by no build) cast
`getHandleForBink()` to an `OpenALAudioStream` this port does not have.
Left untouched (upstream code; a Windows FFmpeg build keeps it); the native
player is new, native-only code:

- `MoviePlayback` (`Core/GameEngineDevice/{Include,Source}/NativeVideoDevice`,
  the `rts_native_movie` library, no engine types): the file read whole into
  memory when opened (BINKPRELOADALL, as `BinkVideoPlayer` asked binkw32),
  Bink 1's signature checked, then only FFmpeg's `bink` demuxer and its
  `binkvideo` / `binkaudio_dct` / `binkaudio_rdft` decoders (format and codec
  whitelists): nothing else of FFmpeg reads a movie. Header limits: 1-4096
  pixels a side, 1-240 frames a second, 1 to 10 million frames, the first
  sound track (1-8 channels, 1-192 kHz; mixed down to stereo).
- Bink's stream rules (what the engine's loops rely on): `frameIndex()` 0
  after open; `frameCount()` the header's, constant; `isFrameReady()` the
  current frame due by the clock and decoded; `frameDecompress()` takes it;
  `frameRender()` converts it into the buffer at its offset, unscaled;
  `frameNext()` after the last frame wraps to frame 0 (BinkNextFrame: the
  window video manager's "frameIndex() == 0" end test); `frameGoto()` decodes
  from the start (FFmpeg's Bink demuxer seeks to the first frame only) and
  drops the frames and the sound before the frame asked for.
- The clock: the sound heard (the channel's processed buffers plus the
  source's offset) while the sound plays; else the wall clock, continuing
  from the last reading: no sound track, no channel, the channel orphaned
  (the device closed), its output not advancing for two seconds, or the
  sound over (decoded to its end and drained). A frame shown late lets
  `frameNext()` move to the frame the clock has reached (never past the last
  one): the movie keeps its real-time length and its sound's pace whatever
  the engine's frame rate (Bink's own behaviour when the caller is slow is
  not known; binkw32 was not run). A file whose data ends, or stops
  decoding (200 errors in a row), before the header's last frame shows what
  it has, then `frameNext()` jumps to the last index: every engine loop
  `while (frameIndex() < frameCount() - 1)` (LoadScreen, ScoreScreen's
  PlayMovieAndBlock) ends.
- Threads (the ownership): one decoder thread per open movie owns the
  demuxer, the decoders, the resampler and its scratch frames, and decodes
  up to six pictures ahead into preallocated slots (av_frame_move_ref: no
  allocation), handing them over under the queue's lock; the consumer (the
  engine's main thread) takes them into its own frame, converts on its own
  thread (swscale, into a padded scratch: swscale's SIMD stores reach past a
  row's end, which wrote outside the rectangle; then each row copied
  exactly), and owns the clock; restarts and the stop are requests under
  the lock, the decoder woken by the condition variable, joined when the
  stream closes. FFmpeg itself runs no threads (thread_count 1). The sound
  goes from the decoder thread into the channel's FIFO, which has its own
  lock and touches nothing else; generations (one per restart) keep a
  restarted movie's late samples out.
- `NativeVideoPlayer` (the engine's `VideoPlayer` / `VideoStream`): `open()`
  in `BinkVideoPlayer`'s order (the mod's `Data\Movies`, `Data/<language>/
  Movies`, `Data\Movies`, each `<Video.ini Filename>.bik`) through the
  engine's file system (loose files and archives; the native local file
  system matches names without case: Generals' `english`, `EA_LOGO.BIK`), at
  most 256 MiB; a movie that is missing, unreadable or not decodable opens
  nothing, as when binkw32 opened nothing (the intro goes to its next state,
  the loading screen goes on without its movie). The sound to TheAudio's
  movie output when it has one, at Bink's volume (the speech volume x 0.8,
  never 0); `notifyVideoPlayerOfNewProvider(FALSE)` takes it from the open
  movies (they go on by the wall clock). `RTS_NATIVE_VIDEO=off` keeps
  `BinkVideoPlayer` (the launcher's `--movies off`); `RTS_NATIVE_VIDEO_LOG=1`
  prints a line per movie opened, refused and closed (`--video-log`).
- The sound output (`MovieAudio.h`, `OpenALAudioManager`): batch 26's
  blocker. `getHandleForBink()` is the OpenAL manager as an
  `rtsmovie::AudioDevice` while a device is open (null otherwise; the video
  player finds it with a `dynamic_cast` from `TheAudio`, never by casting the
  handle). A channel per movie with sound: a source with direct channels
  (the movie's left and right as they are, not two sources at +-30 degrees)
  and four 2048-frame buffers, fed from a four-second FIFO; the refill
  thread services it every 10 ms (a loading screen's blocking loop runs no
  `update()`), and the clock's reading services it too; a channel the
  player let go of is deleted at the next `update()`; `closeDevice()` tells
  the video player (as Miles' `unselectProvider`) and orphans the rest.
  The device-free audio manager has no output: movies play silent by the
  wall clock (the client's default; `--audio openal` gives them sound).
- The client: `W3DGameClient.h`'s native shadow (a patch of the already
  shadowed file, both games; Zero Hour's `RTS_HAS_FFMPEG` block replaced as
  a whole) asks `w3dnative::createVideoPlayer()`. The headless engine keeps
  `NullVideoPlayer` and `-headless` plays no movie (`Display::playMovie`
  returns), so the headless, replay and CRC tests cannot see a movie; logic
  waits on `isMoviePlaying()` only where Windows does (a new game starts
  after a movie, GameLogic.cpp), which delays wall time, not logic frames.
- The build: `RTS_BUILD_FFMPEG_VIDEO` (PlatformDevices.cmake), a string
  OFF / ON / AUTO, default OFF. ON finds libavformat, libavcodec, libavutil,
  libswscale, libswresample (FFmpeg 5.1 or later) through pkg-config and
  fails configure naming the missing ones and the packages that hold them;
  AUTO builds without movies when one is missing and registers
  `native_movies_without_ffmpeg`, a test that exits 77 saying so (counted as
  a skip by ctest_matrix.sh); OFF builds nothing of it. Linked dynamically
  from the system; nothing vendored; Windows refuses ON. The play preset
  `linux-amd64-play` (RelWithDebInfo, both games, SDL3, OpenAL, GL, AUTO)
  builds the two clients (`cmake --build --preset linux-amd64-play`).

### Tests

The reference: `Tests/Native/tools/movie_reference.py` describes every
movie with the system's ffprobe and decodes it with its ffmpeg binary
(`-f framecrc`: the decoded pictures' adler32; the luma plane as decoded;
the first sound track as s16) into `Data/retail_movies_{zh,generals}.tsv`;
`--grid` makes the window test's reference cells from ffmpeg's RGB frame.
All 103 movies: the header's frame count is the frames decoded, the sound
is as long as the pictures within 0.042 s (CHINA_end), every first frame of
the Comp_* portraits and campaign movies and the EA logo's last are black
(luma 16), none is black at all three of first, middle, last.

New tests (each failing before its code; the mutants below):

- `native_retail_{zh,generals}_movies` (movie_playback.cpp `retail`, engine
  free): every movie of the install through the decoder thread to its last
  frame on a test clock at each frame's time: the header, every frame
  decoded and in order, none skipped, no decode error, the first / middle /
  last frame's adler32 and brightest luma as ffmpeg's, the sound's sample
  frames and adler32 as ffmpeg's s16 output (all bit-exact) and all of it
  given to the channel, its length within 0.1 s of the pictures', the wrap
  to frame 0 decoded again, the last frame converted. Zero Hour 70 movies,
  52603 frames; Generals 33, 30818.
- `native_retail_movie_faults` (`faults`, Zero Hour's EA logo): an empty
  file; 33 cut copies (1 byte to all but one; 10 refused, 23 play what they
  hold, 22 ending early) each ending in Display's loop and in the loading
  screens' loop within a bound; 60 seeded corrupted copies (1-32 bytes after
  the header) playing to their end (1790 decode errors met); damaged
  header fields (width 0, height 100000, rate 0, frame count 0 or 5000000,
  the signature); the clock (the sound's: a frame waits for it whatever the
  wall clock, then is due; a late frame skips 38 to the sound's; a stalled
  output falls back to the wall clock from the sound's time; the sound over
  falls back too), frameGoto (frame 60 decoded as in order, its sound from
  frame 60's time to the sample), frameGoto past the end, the wrap, the
  four formats agreeing with one another (alpha 255, X1 bit 0), an offset
  rectangle written and nothing outside it, pitch and buffer refusals.
- `native_retail_movie_inject` (`inject`): each of the open's 18 FFmpeg
  allocations failed in turn through the library's hook (16 refuse the
  movie with a reason, 2, the sound's, play it silent), the conversion's
  scaler failing once, and each of the 4 C++ allocations of open + start +
  frames + close (alloc_inject.h): refused or played, nothing escaped,
  nothing left (alloc_inject's count, LeakSanitizer).
- `native_retail_movie_threads` (`threads`, label thread): twelve rounds of
  a movie on the wall clock against a sound output draining the channel on
  a thread of its own, frameGoto every few passes, wraps, closes mid-play.
- `native_openal_audio` (synthetic part, every tree with OpenAL):
  getHandleForBink is the manager's output; a channel's output on the
  loopback device equals the queued sound sample for sample (OpenAL Soft's
  dither +-2); its clock is the frames mixed (behind the output by OpenAL
  Soft's own 22 frames); an underrun restarts it; the refill thread alone
  feeds it (no played(), no update(): a loading screen); gain 0.5 halves it;
  flush and generations; the FIFO takes four seconds; a released channel is
  deleted at the next update; closing the device orphans an open one.
- `native_retail_movie_audio_sync` (label thread too): the EA logo's decoder
  feeding an OpenAL channel at 48 kHz on the loopback device mixed in 10 ms
  steps: all 96 frames shown when the sound heard reached their time, none
  early, none later than one step (worst 6.8 ms), none skipped, every frame
  by the sound's clock; the output equal to the decoded sound (153600
  sample frames heard, 0 values off).
- `native_retail_{zh,generals}_w3d_intro` (the W3D driver, no -nologo,
  w3d_movie.cpp): the player is the native one, EALogoMovie opened (720 x
  486, 96 frames), frame 40 drawn full screen in its aspect (black bars,
  the rows between them bright), the logo to frame 95 by itself (its clock
  at 3.2 s), 4.8 s later the sizzle movie (Zero Hour 1961 frames, Generals
  1504) to its last frame by itself (its clock at its length: 65.4 s, 50.1
  s), then the shell on MainMenu.wnd. `_intro_skip` (OpenAL, null backend):
  the logo's sound on a movie channel, a left click does not skip it (the
  engine's rule), ESC does within 4 frames, its sound decoded to the channel
  whole and its clock; 4.0 s later (a skipped logo skips the 0.8 s wait:
  Intro.cpp) the sizzle movie, ESC skips it, the menu, the channels gone.
  `_intro_damaged`: the run's overlay's logo cut in half and its sizzle
  movie replaced by 4096 bytes of garbage: the logo plays its 41 decodable frames and
  ends at index 95, the sizzle movie is refused (its signature), the menu
  follows.
- `native_retail_{zh,generals}_w3d_movie`: over the settled main menu, a
  window plays VSSmall (Zero Hour, 96 x 120 drawn at 192 x 240) /
  TrainingCampaign (Generals, 800 x 600 drawn at 400 x 300) through the
  engine's WindowVideoManager with WINDOW_PLAY_MOVIE_SHOW_LAST_FRAME to its
  last frame and pauses; the window's 8 x 10 / 8 x 6 cells against ffmpeg's
  frame within 20 / 24 per channel (worst 18 / 6); the grid rejects the
  same capture with red and blue swapped (196 cells over, worst 205) and a
  black window; the stream wrapped once (the manager's end test); then a
  title Video.ini lacks, a missing file and a 2000-byte garbage file play
  nothing, a third of the logo and a logo with 200 bytes changed play full
  screen to their ends, the loading screens' loop over the cut copy ends,
  the menu is still up.
- `native_retail_{zh,generals}_client_intro` (client_smoke.sh "intro",
  through native_client.sh, hidden, OpenAL null backend, 3600 frames): the
  movies' log lines (the EA logo opened with its sound to the OpenAL
  device, closed at frame 95 of 96; the sizzle movie opened, closed at its
  last frame), then at the close request the shell active with
  MainMenu.wnd on top and no movie playing; the install unchanged.

Changed tests: `native_retail_*_client` (client_smoke.sh, 600 frames from
the start) now runs into the sizzle movie and closes during it (passes:
the close request quits the engine mid-movie). The campaign tests now play
the mission's movie in the loading screen's blocking loop (MD_USA01, 64 s;
Generals' USACampaign1, 26.7 s) in real time.

### Test strength

- `Tests/Native/tools/movie_mutants.py` (new; `--check` verifies the
  patterns without a build; `--engine` adds the engine units, each a 650 MB
  link and minutes of W3D tests): 26 mutants, run in the Clang ASan tree
  with `--engine`: 24 killed, 2 equivalent and documented. Killed:
  m01 red-blue swap, m02 the rows never copied (the upload), m03 no wrap,
  m04 no skip when late, m05 / m16 a cut movie held to the header's time,
  m06 the wall clock only, m07 no stall fallback, m08 / m15 frameGoto's
  sound (not skipped; shifted channels), m09 stale frames kept (the decoder
  starved), m10 no signature check, m11 rows copied with their padding
  (ASan: heap-buffer-overflow), m12 no sound to the channel, m14 frames
  numbered one late; OpenAL a02 heard frames not counted, a03 the refill
  thread not feeding movies, a04 no orphaning on close, a05 no generation
  check, a06 the handle null again; the engine p01 no conversion into the
  buffer, p02 the buffer's format ignored, p03 the channel opened but not
  attached, g01 the factory's BinkVideoPlayer. Equivalent: a01 (direct
  channels: OpenAL Soft puts a stereo source on the two speakers of the
  tests' stereo loopback either way; it differs with HRTF or other layouts),
  m13 (the push's generation check: the decoder waits for room in run()
  before reading a packet, so only a restart during one packet's decode
  reaches it; frameGoto back with the queue full is tested). [Batch 42b:
  m13 is not equivalent; frameGoto at random moments of the decoding kills it.]
- The first mutant run (before the fixes in c27b26f36) left m05, m13, m15
  and a01 alive and failed the unmutated copy once: it found that a cut
  movie's last frame was held to the header's time (a frozen picture; fixed,
  m16 added), that the retail test read the decoder's statistics before it
  reached the data's end (fixed), and that frameGoto's sound was checked by
  count only (now sample for sample).
- Fail-first, besides the mutants: the fault test found a non-Bink file
  opened by the forced demuxer, swscale writing 10 pixels past each row of
  a smaller destination (both fixed before the first commit); the TSan run
  found openMovieChannel growing the refill thread's list outside its lock
  (fixed in 4255e4b2d).
- The W3D window test's own self-tests: the grid rejects the capture with
  red and blue swapped (196 of 240 values over) and a black window.

### Windows text

Changed for Windows: nothing. The batch's code is new native-only files
(NativeVideoDevice), the OpenAL device (native builds only), native shadow
patches (NativeShadow.cmake returns on WIN32; W3DGameClient.h unchanged),
the W3D native device and test driver, Tests/Native and docs; its CMake
changes are on native-only paths (NativeShadow.cmake, PlatformDevices.cmake
included only from Tests/Native, which the MinGW trees do not configure),
and CMakePresets.json gains a Linux preset. Upstream's FFmpegVideoPlayer /
FFmpegFile are untouched. Checked with the snapshot method (handoff,
"Windows text check"; build/b42-runs/epp/epp_all.py, scratch): every unit
of the main checkout's MinGW i686 trees (`b23-mingw` debug, `b14-mingw-rel`
release; the main checkout at 1c14554b6, the base) preprocessed once with
the source root swapped for a `git archive` of 1c14554b6 and once for this
worktree at b44dadaaf (the code final; also run at c27b26f36), `__TIME__`
and `__DATE__` fixed:
debug 2035 units, release 2035, none failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 3 --long` (TSan: `-L thread`, three
runs) in trees made from the presets with batch 37's options and
`-DRTS_BUILD_FFMPEG_VIDEO=ON` (FFmpeg n9.0.2, libavcodec 63.1.102), all at
the final code (b44dadaaf; TSan and GL-off at 4255e4b2d, which differs only
in w3d_movie.cpp, not in their tests), at most two trees at a time, each
deleted after its run; the -O2 tree again with
`RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on; the movie option
OFF registers no movie test). HOME, XDG_* and TMPDIR in build/b42-runs/home;
the retail installs named by `RTS_RETAIL_*_DIR` and only read. The label
`display` is left out.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 209 of 209 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 209 of 209 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 220 of 220 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 152 of 152 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 10 of 10 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices, Generals, movies off) | 96 of 96 | 0 | 0 |

New tests per tree with the option and GL: 22 (both games' retail decode,
faults, inject, threads, the OpenAL sync, both games' intro, intro_skip,
intro_damaged, window movie and client intro); GL off: 6; TSan: 2 (the
threads and the sync). Earlier runs on the way (each failure fixed and
recorded above): the first ASan and Clang matrices (209 each) and the
first -O2 one (220) passed at ad4e201e5; the TSan run then found the race
and OpenAL Soft's internal reports (4255e4b2d), and an -O2 re-run of the
movie and OpenAL tests the click check's timing (b44dadaaf); then every
tree again at the final code (the table).

Without FFmpeg (`RTS_BUILD_FFMPEG_VIDEO=AUTO`, a pkg-config directory
holding every system .pc file but FFmpeg's, -O2 with the client options,
deleted afterwards): configure reports the five missing modules, the client
and the W3D driver build and link no libav* library, `native_movies_without_
ffmpeg` skips (77) with its message, `native_openal_audio` (the movie
channel needs no FFmpeg), `native_retail_zh_client` and
`native_retail_zh_w3d_menu` pass. `=ON` without them fails configure naming
the modules; `=maybe` fails naming the values.

Screenshots (not committed; /var/tmp/batch42-shots/): the hidden client
through the launcher (`native_client.sh --hidden --audio openal
--video-log`, Clang ASan tree, OpenAL Soft's null backend), the engine's own
screenshot at frame N: `zh-frame60.png` (the EA logo mid-movie, 720 x 486
in its aspect with black bars), `zh-frame1000.png` (the sizzle movie at
25.7 s), `zh-frame3400.png` (the main menu after both movies),
`generals-frame60.png` and `generals-frame900.png` (Generals' logo and
sizzle). The run directories of the tests keep `w3d_intro_logo.png`,
`w3d_intro_menu.png` and `w3d_movie_window.png`.

### Not done, and what is next

- Not reviewed: this batch.
- Not verified: sound on real speakers (OpenAL Soft's loopback and null
  backends only; the mixed output was compared with the decoded sound, not
  listened to), a real display (hidden runs and the engine's screenshots
  only), Windows and binkw32 (no Windows reference: Bink's colours, its
  behaviour on a slow caller or a damaged file, its exact volume curve are
  not compared; the colours are swscale's BT.601 conversion, which ffmpeg's
  binary shares), FFmpeg versions other than 9.0.2 (libavcodec 63; the code
  needs 5.1's APIs), macOS and arm64, HRTF or surround outputs (direct
  channels matter there: mutant a01 is equivalent on the stereo loopback),
  `notifyVideoPlayerOfNewProvider` on a provider change in a running client
  (only the device closing in the OpenAL test), the Generals Challenge load
  screen's portraits (their path, WindowVideoManager, is tested with VSSmall
  and TrainingCampaign), the score screen's PlayMovieAndBlock and script
  movies in a match (the same stream calls; not run), mods' movie folders.
- The volume: Bink's formula (speech volume x 0.8, never 0) is applied as a
  linear gain; how binkw32 mapped its 0-32768 volume to DirectSound's
  attenuation is not known.
- Seen, not changed: upstream's FFmpegVideoPlayer (RTS_BUILD_OPTION_FFMPEG,
  Windows) has the defects listed under "Design"; an upstream report.
- Next: the play preset on a display with speakers by a person (the intro,
  a campaign mission's loading movie, the challenge portraits);
  renderer-backend-design.md, section 14, "Next step" (full screen is
  another agent's batch).

## Batch 41c: the review fixes for batch 41b (2026-11-22)

On the worktree branch `t3/fix-41b-reviews`, from f9c3ee9bb
(`port/64bit-review-fixes` with batch 43's record; batch 41b merged there
at 2e8ff24f8). The findings of Fable 5.2's (reproduced by simulation and
probes) and Astra's reviews of batch 41b. Not pushed, not merged, not
reviewed.

### Commits

| Commit | What |
| --- | --- |
| 274e9a56e | The detail level: the clock floor for every CPU; cpudetect's test signature (`wwlib-cpudetect-testcpuid`, `-reclassify`, the append); `checkDetailSweep`, `native_retail_{zh,generals}_w3d_detail_cpus`; engine mutants l06, l07, c01-c03 (l04, l05 repointed); NativeShadow.cmake's list |
| a404aef8d | TrueType: composites walked with a stack of their own (levels and outlines counted whatever a component holds), the table directory's checks (offset 0, inside the directory, empty glyf, CFF / CFF2), columns from the box's top; the composites, tables, directory fuzz and reference tests; `gdiFontScale`; shim mutants x01-x10 |
| 607a508fe | `native_d3d8_shim_inject`: the fresh-process scenario without /proc/self/exe (`_NSGetExecutablePath`, argv[0], else a skip, exit 77); `--inject-fresh`; `native_d3d8_shim_inject_fresh_{argv0,skip}` |
| fba3f3d97 | `native_font_probe`; `native_client.sh --font-dir` checked by it; the launcher test's font cases |
| 86b2364bd | The tests that the first mutant run showed weak: maxp at offset 0 in a font the other checks pass; glyphs clipped at their middle row against stb_truetype |
| (docs) | This record; 41b's record corrected (its merged state, its clock claim); one line each in the handoff and design section 14 |

### The findings and their fixes

1. **A Pentium III's clock.** 41b floored the clock only for CPUs
   cpudetect does not class, keeping a classified CPU's measured clock (its
   record said: "a real Pentium 4, the only one of its classes that runs
   64-bit code"). But cpudetect keeps only the low model nibble
   (cpudetect.cpp, Init_Intel_Processor_Type): Intel family 6 models ending
   in 7, A or B are Pentium IIIs (Sandy Bridge 0x206A7, Ivy Bridge 0x306A9,
   Ice Lake-SP 0x606A6, Alder Lake-S 0x90672, Raptor Lake 0xB0671 and
   0xB06A2, Meteor Lake 0xA06A4, ...), base family 0xF a Pentium 4, so
   such a host with a TSC rate under 1316 MHz (the P3 High preset's 1400 x
   0.94) got Low on a GPU. Now the clock GameLOD gets is at least 3000 MHz
   for every CPU (`rtsNativeLodClock`; the native build is 64-bit only, a
   static_assert says so in the shadow); a higher one is kept. What it
   influences (the shadow's comment): the presets' comparison, isReallyLowMHz
   (the shell map off below ReallyLowMHz: never natively) and
   `-forceBenchmark`'s Benchmark.txt line, which prints the floored clock
   (the benchmark then replaces class and clock anyway); cpudetect's own
   value and log are unchanged. Test: a CPU signature for tests in
   cpudetect.cpp's shadow (`rtsNativeCpuTestSignature`: CPUDetectClass::CPUID
   answers leaves 0 and 1 with the test's vendor and signature, the CPU
   classed again; off unless the W3D test driver calls it, nothing in the
   client does) and `native_retail_{zh,generals}_w3d_detail_cpus`
   (`RTS_W3D_DETAIL_SWEEP`, Headless/w3d_input.cpp's checkDetailSweep): 17
   signatures (the seven above as P3, 0xF43 as P4, Haswell, Skylake, Coffee
   Lake, Tiger Lake, 0xB06F2, 0xC0662, Zen 3 and Zen 5 unclassified, an
   Athlon 0x681 as K7), each checked to class as expected, then for clocks
   0, 400, 800, 1200, 1315, 2400 MHz and the measured one, on a GPU's
   renderer and on llvmpipe, a new GameLODManager's own init over the
   retail INI files and its recommendation for a new install: High on the
   GPU (238 runs per game), Low on llvmpipe (the retail unknown-chipset
   path), the clock at least 3000 and never "really low". Fail-first: 41b's
   rule as engine mutant l06: 90 of the 238 runs wrong (the P3 and P4
   signatures below 1316 MHz: Low, at 400 MHz also "really low"); the GPU
   menu tests do not see it on this host (a Zen 5: unclassified).
2. **Composites without vertices.** A component that expanded to no
   vertices added no level, and a child checked before its parent (lower
   glyph index) was not walked again: chains of composites ending in an
   empty glyph passed at any depth. GlyphCheck now walks composites with a
   stack of its own (no recursion: a 65535-glyph chain is a vector) and
   keeps each glyph's facts once, whatever path reached it: its levels
   (each component one, whatever it holds; at most 8), the outlines
   stb_truetype expands for it (one stbtt_GetGlyphShape call each, repeats
   counted; at most 4096), its vertices (at most 2^20) and their box. Test
   (`composites`, crafted from Liberation Sans: new glyf, long loca, hmtx,
   maxp and a format 12 map naming the root after its chain): chains of 9,
   100, 30000 and 62914 composites to an empty glyph, a 24-level binary
   chain, 3 levels of 16 components (4369 outlines) and a chain of 9 with
   the parents first: refused (.notdef, each well under 0.1 s); 8 levels and
   3 levels of 15 (3616 outlines): accepted (drawn empty with their own
   advance). Fail-first (the old unit linked into the new test): 9 and 100
   levels drawn empty (accepted), then 30000 levels an ASan stack overflow
   in stbtt__GetGlyphShapeTT.
3. **A glyf at offset 0.** `table()` accepted any offset inside the file;
   stb_truetype takes offset 0 for "no glyf" and reads the CFF outlines,
   which nothing had checked. Now a table must lie after the directory, glyf
   must not be empty, and a file with a 'CFF ' or 'CFF2' table is refused
   (the client reads glyf outlines only). TrueTypeFont.h says what the shim
   has stb_truetype read and that each of it is checked (InitFont,
   FindGlyphIndex, GetGlyphHMetrics, GetGlyphBitmapBox, GetGlyphShape,
   Rasterize; never its kerning, CFF or SVG code), and the composite limits
   as they now are. Test (`tables`): glyf at 0 with an all-zero loca and a
   'CFF ' table (post's bytes), the same without CFF, a CFF and a CFF2 table
   besides glyf, an empty glyf, hhea inside the directory: refused,
   Liberation taken. The fuzz changes the table directory in a quarter of its
   files (an entry's offset 0, another table's, anywhere, past the end; its
   length; its tag another table's, CFF and CFF2 among them). Fail-first:
   the old unit asserted in stbtt__cff_get_index inside CreateFontA at the
   first case (the review's -O2 run: a SIGSEGV in stbtt__buf_get8).
4. **Tiles against stb_truetype.** No test compared the tiles with anything
   but themselves (two scratch mutants shifting every tile beyond the first
   row or column by 3 pixels passed), and 41b's tiles were not
   stb_truetype's single pass (one coverage level off at some pixels).
   Decision: the rows are no longer tiled (a column is rasterized from the
   box's top down to the part's bottom, cut every 4096 rows only, so a
   crafted giant glyph stays bounded), so a glyph at most 64 pixels wide is
   exactly stbtt_MakeGlyphBitmapSubpixel's; columns stay 64 wide, and a
   wider glyph may be one level off next to a column's left edge
   (stb_truetype keeps edge positions relative to the window's left edge in
   floats: another origin rounds differently). Not removed: a single pass
   over more than 64 columns takes stb_truetype's heap scanline, an
   allocation it dereferences unchecked (41b's finding 6), and no text the
   engine draws has glyphs that wide. A box whose top is the baseline row is
   rasterized from a row above (stb_truetype clamps no edge at window row 0;
   mutant x10, equivalent for these files). Test (`reference`): every glyph
   the BMP reaches in Liberation Sans, Sans Bold, Serif and Mono at 16, 41,
   88 and 140 pixels (36928 glyphs, 97.9 million pixels: the box and a pixel
   around it) drawn by ExtTextOutW against the test's own copy of
   stb_truetype's single pass at the shim's scales (`gdiFontScale`, a test
   accessor): no pixel off by more than one level; every glyph at most 64
   pixels wide (box not at the baseline row) exact; 1386 pixels of 817 of
   the 6100 wider glyphs one level off. Fail-first: 41b's tiles: 56 pixels
   of glyphs at most 64 wide off (first: Liberation Sans 88 px U+0209, 50 x
   78), 1865 in all. Mutants x07 (every column but the first 3 pixels off)
   and x08 (rows cut every 64 again) and x09 (rows from the part asked for)
   are killed.
5. **The launcher's font warning.** native_client.sh's find followed no
   symbolic links, went into hidden directories and took any .ttf; the
   client's search follows links, skips hidden directories and knows only
   its chains' names. Now the client's own search answers:
   `native_font_probe` (Tests/Native/font_probe.cpp: the shim's CreateFontA
   for Arial, Times New Roman and Courier New, regular and bold; built with
   the client) run over each --font-dir directory alone (a warning when the
   client takes no font from it) and over the whole list (the faces
   printed, Arial without a file warned about). Test
   (`native_client_launcher`, the build's probe and the Liberation
   directory in its environment): a linked subdirectory and a known name
   two levels down in another case not warned about; a font only in a
   hidden directory, one under another name, an empty directory warned
   about; Arial's file printed; no usable font: the bitmap font warned
   about. Fail-first: the old script warned about the linked directory and
   not about the hidden or misnamed one (6 of the 7 new checks failed).
6. **Docs.** NativeShadow.cmake's list names W3DVolumetricShadow.cpp (and
   cpudetect's test signature); 41b's record says that it was merged
   (2e8ff24f8, with 1c14554b6) and reviewed, and its clock claim is
   corrected in place. 41b's runs were the branch's before the merge; the
   merged state was first run as a whole by batch 43's matrix (its branch
   from 1c14554b6, its own changes on top; 204 / 215 / 147 tests, 0
   skipped), and by this batch's (below).
7. **The fresh process without /proc/self/exe.** The inject test's
   fresh-process scenario ran /proc/self/exe and failed where there is
   none (macOS). Now the test finds itself as /proc/self/exe, else
   `_NSGetExecutablePath` (Apple), else argv[0] when it names a path (made
   absolute at start); with none it prints a SKIP line and exits 77 when
   nothing else failed (`native_d3d8_shim_inject` has SKIP_RETURN_CODE 77:
   counted as skipped, not passed). `--inject-fresh` runs the scenario
   alone; `RTS_INJECT_TEST_NO_PROC_EXE` (this test's hook) passes over
   /proc/self/exe: `native_d3d8_shim_inject_fresh_argv0` runs again through
   argv[0] (70 allocations), `native_d3d8_shim_inject_fresh_skip` (the
   program found through PATH, argv[0] a bare name) must skip.
   Fail-first: in a bwrap box without /proc (`--tmpfs /proc`, -O2 scratch
   executables), the old test: "FAIL CreateFontA's first font search in a
   fresh process: ... no /proc/self/exe"; the new one runs itself again
   through argv[0] (70 allocations) and passes, `--inject` whole too.

### Test strength

- `ww3d2_native_mutants.py --engine` (GCC ASan tree): l01-l07 and c01-c03,
  10 killed (l06 by 90 wrong sweep runs, l07 by 170, c01-c03 by the class
  checks of 9 signatures: no Intel class without the hook, the
  reclassification or the vendor's register order).
- `d3d8_shim_mutants.py` (GCC ASan), every TrueType mutant (t, u, x: 65):
  60 killed as expected, 3 equivalent and documented (t15, t28, x10), 2
  survived the first run: x05 (the directory-offset check removed: every
  offset-0 case was refused by another check too) and x09 (rows from the
  part asked for: no test compared a clipped glyph with stb_truetype);
  86b2364bd added a maxp at offset 0 in a 72-table font with one long
  metric (stb_truetype then sees no maxp and 65535 glyphs, the check reads
  the header as maxp: 72 glyphs, accepted without the offset check) and
  every glyph at 41 and 140 pixels clipped at its middle row; both killed
  then. 41b's u07 (a cycle not seen) is retired (the walk would now grow
  without end, not a test's business), u16 and u17 (the tile rows) are
  replaced by x08-x10. The batch 43 mutant w06-desktop-ignores-modes's
  pattern no longer matches WinUser.cpp (batch 43's code; not this batch's,
  left).
- Fuzz: 3000 more files with seeds 7 and 8 in the GCC ASan tree and 1500
  with seed 9 in the Clang ASan tree (a quarter of each in the table
  directory): no crash, no report.
- `native_d3d8_shim_truetype` under TSan (its two-thread case): no report.

### Windows text

Changed for Windows: nothing. The batch's code is in native shadow patches
(NativeShadow.cmake returns on WIN32; the originals unchanged), the D3D8
shim (native only), Tests/Native, test CMake files and docs. Checked with
the snapshot method (build/b41c-runs/epp/epp_all.py, scratch): every unit of
the main checkout's MinGW i686 trees (`b23-mingw` debug, `b14-mingw-rel`
release), preprocessed once with the source root swapped for a `git
archive` of f9c3ee9bb (the base) and once for this worktree at fba3f3d97
(86b2364bd changes a test only), `__TIME__` and `__DATE__` fixed: debug
2035 units, release 2035, none failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 3 --long` (TSan: `-L thread`, three
runs) in trees made from the presets with batch 37's options, at most two
at a time, each deleted after its run; the -O2 tree again with
`RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j6`;
HOME, XDG_* and TMPDIR in build/b41c-runs/home; the retail installs named by
`RTS_RETAIL_*_DIR` and only read; the fonts the configured
/usr/share/fonts/liberation (Liberation 2.1.5). The label `display` is
left out. The two ASan trees ran at fba3f3d97; the one test 86b2364bd
changed (`native_d3d8_shim_truetype`) was rebuilt and run again in both at
86b2364bd (passed); the other trees ran at 86b2364bd.

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 208 of 208 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 208 of 208 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 219 of 219 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 149 of 149 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 96 of 96 | 0 | 0 |

Four tests more than batch 43 in each tree with GL
(`native_retail_{zh,generals}_w3d_detail_cpus`,
`native_d3d8_shim_inject_fresh_{argv0,skip}`), two more with the render
backend alone (the inject pair).

### Not done, and what is next

- Not verified: macOS (`_NSGetExecutablePath` compiled by inspection only;
  the re-exec through argv[0] and the skip are tested on Linux by the
  hook and by a box without /proc), arm64 (the zero clock and the CPUID
  hook's non-x86 path: `cpuid` there is intrin_compat's zero stub, so the
  hook answers leaves 0 and 1 itself), a real GPU or a real Intel CPU
  (the signatures are simulated; this host is a Zen 5), Liberation 1.x,
  fonts other than Liberation 2.1.5 for the reference test.
- Kept as decided: wider glyphs than 64 pixels may be one coverage level
  off stb_truetype's single pass next to a column's edge (finding 4).
- The detail level's Benchmark.txt line (`-forceBenchmark`) prints the
  floored clock, not cpudetect's; nothing reads that line but a person.


## Batch 43b: the review fixes for batch 43 (2026-11-22)

On the worktree branch `t3/fix-43-reviews`, from f9c3ee9bb (batch 43's tip
on `port/64bit-review-fixes`): the findings of Fable 5.2's and Astra's
reviews of batch 43, each reproduced first (by the reviews; the mutants
below revert each fix to batch 43's behaviour and are killed). Not pushed,
not merged, not reviewed. Written in parallel with batches 42 (movies) and
41c.

### Commits

| Commit | What |
| --- | --- |
| 57ba7b41f | The rules and the shim: the device's limit, scaled modes, desktop full-screen sizes kept, the engine's fallback, `presentArea` and the GL device's bars, exact window sizes, the presenter following the platform, the shim's live list, the focus window, `setTestFailResets` |
| 4207c0877 | The client: `W3DNativeDisplay::followState`, the engine's list from the client, the list rebuilt on display events, the mouse through the image's area; the engine tests |
| dd162106c | `display_modes_mutants.py`: every test of a mutant, its killers; 69 mutants |
| 9a5d4e650 | The W3D driver's `allowAssertion`: the refused reset's DX8Wrapper assertion expected in assertion builds |
| (docs) | This record; three one-line corrections in batch 43's |

### The findings and what was done

1. **Sizes the device cannot make (4097 .. 16384 a side).** One limit:
   `rb::SOFTWARE_MAX_TEXTURE_SIDE` (4096: `softwareDefaultCaps`, which the
   GL device lowers to its driver's `GL_MAX_TEXTURE_SIZE`) is
   `ModeList::maxSide`'s default, and the client asks the device it will use
   (`IDirect3D8::GetDeviceCaps` of a probe at `createAppWindow`, the probe's
   adapter device not counted). The list, the stored resolution's check and
   the shim all use it: a display mode beyond it is listed scaled down with
   its aspect kept (5120 x 1440: 4096 x 1152, a 7680 x 4320 desktop: 4096 x
   2304), marked as no display mode (exclusive full screen cannot switch to
   it; desktop full screen shows it over the display), with a note; a
   display whose only mode is wider than the limit therefore still has one
   usable mode (no `ERROR_INVALID_D3D`); a stored or asked-for side beyond
   it is replaced with a `display:` line ("the stored resolution 4097 x 600
   has a side outside 320..4096 (the device's largest back buffer): 800 x
   600 instead"); the shim's `Direct3D8` leaves out any mode its adapter
   device cannot make (EnumAdapterModes, the full-screen check). The options
   menu offers only the engine's list (below), so it never offers such a
   size. A side beyond 16384 stays a bogus report (left out).
2. **The engine's windowed flag follows the window.** The presenter's state
   is the window's real one: what the platform did after each request, and
   SDL's full-screen events for changes it made by itself (a compositor's
   key, the OS's green button: `WindowPresenter::platformState`, from SDL's
   flag, not the event's kind); every change is counted. The client calls
   the display's listener after the events when the count moved, and
   `W3DNativeDisplay::followState` runs after `init`, after every
   `setDisplayMode` and from that listener: `setWindowed` and
   `refreshCursorCapture` when the window's state differs (a line).
   `setDisplayMode` decides a change of the windowed state against the
   device's state (`WW3D::Get_Device_Resolution`, DX8Wrapper's), not the
   display's flag, so after a refusal the menu's windowed request resets the
   device windowed (batch 43: it kept the full-screen parameters and the
   next reset went full screen with the windowed capture rules, Fable's
   reproduction); a refused leave leaves the engine's display full screen
   (Astra's: batch 43 reported a windowed change). TheGlobalData's
   `m_windowed`, the user's setting, is still kept (EXIT GAME's quit box).
3. **Desktop full screen keeps the game's resolution.** `chooseResolution`
   takes the full-screen kind: desktop full screen keeps any size within
   320 .. the limit (this machine's X11 list made 800 x 600, 1024 x 768,
   1280 x 720 and 2560 x 1440 all 960 x 600 before); only exclusive full
   screen needs a display mode. Because the engine's full-screen device
   needs its size among the adapter's modes (DX8Wrapper::Find_Color_Mode,
   D3D8's rule), the client lists such a size for the shim while it is used
   (`allowFullscreenSize`, `d3d8shim::setDisplayModes`, a line). **Aspect:**
   full screen keeps the image's aspect by default (`PresentFit::Aspect`:
   as large as the display allows, centred, black bars; 1000 x 700 on 1024
   x 768 is 1024 x 717 at 0, 25, 1280 x 1024 is 960 x 768 at 32, 0);
   `RTS_NATIVE_FULLSCREEN_SCALE=stretch` stretches over the display as batch
   43 did (a mistyped value is logged). The GL device's present, the mouse
   (`SDL3Mouse::setPresentedArea`: from the area's pixels, a motion on a bar
   at the image's edge) and the text input area use the same
   `presentArea`. Windowed stays D3D8's rule (stretched over a window of
   another size: a user's or compositor's resize).
4. **The fallback with the engine's filters.** `engineModes` is
   W3DDisplay::getDisplayModeCount's filter (24 bits or more, 800 or more
   wide) and `engineFallback` its init's third attempt over it (the first of
   at least 800 x 600 pixels, else the last, else 800 x 600). The native
   display answers the engine's list from it (`getDisplayModeCount` /
   `getDisplayModeDescription` overridden), so the claim of batch 43's record
   (the engine's own third attempt reaches the same mode) now holds: 720 x
   1280 listed before 800 x 600 gives 800 x 600, 200 x 2400 is never chosen,
   an exclusive 1000 x 700 with a 600 x 800 mode gives 1024 x 768.
5. **Fractional densities.** The presenter sizes the windowed window itself
   (`sizeWindow`; the backend answers the density, sets units, reports
   pixels): the nearest units, then one unit towards the pixels for a side
   that is not exact, else the smallest not short of them. At 1.25, 1366 is
   exact (1093 units); at 1.5, 1024 cannot be (683 units are 1025 pixels,
   682 are 1023: Wayland's `lround`), nor at 1.75 1280 (1279 or 1281). Then
   the image is shown 1:1 at the top left (`PresentFit::Exact`: the window at
   most `EXACT_SLACK` = 2 pixels larger each way), the rest black, the HWND's
   client the back buffer's size, the mouse unscaled; a repeated request
   asks nothing again. Tested over a fake density with Wayland's rounding
   (1.5: 1024, 1366, 1600, 2560, 800; 1.75: 1280 x 720; 1.25; 2): every case
   asserts the requests, the window's pixels, a 1:1 area and the HWND's
   client. Batch 43's g06 (density ignored) is p06 now and killed.
6. **Tests and mutants.** The mutant script runs every test of a mutant and
   names each killer. New engine tests (Zero Hour): `..._display_stored_4097`,
   `_stored_16384`, `_stored_wide` (a 5120 x 1440 mode listed as 4096 x 1152,
   the box offering exactly the engine's list), `_fullscreen_wide` (a
   one-mode 5120 x 1440 desktop: full screen at 4096 x 1152),
   `_fullscreen_stretch`, `_transitions` (below); `_fullscreen` now keeps
   1000 x 700 and checks the bars and the mouse's mapping pixel by pixel;
   the windowed kind checks a bit depth of 7 through the device (its depth
   32 after a change of the windowed state: Display::setDisplayMode never
   stores a depth, so batch 43's `getBitDepth() == 32` could not fail) and a
   refused 4097 x 768; `w3d_match.cpp`'s display changes check the size, the
   back buffer, full screen or not, the engine's flag and the device after
   each change, not only the answer. The windowed-change branch whose reset
   fails is tested (`setTestFailResets`).
7. **Nits.** The run-time refusal no longer says "the stored resolution"
   (`setDisplayMode refused (windowed): 0 x 0 has a side ...`); a mistyped
   `RTS_NATIVE_FULLSCREEN` (or `_SCALE`) is logged; the current mode's
   refresh rate is the desktop's own; without a device window the shim
   presents into the focus window and tells the hook so (CreateDevice and
   Reset: D3D8's rule); the mode list is rebuilt on SDL's display events
   (the window's display or scale changed, a display's modes) and the
   shim's live `IDirect3D8` answers the new list (`setDisplayModes`); the
   macOS note's ctrl-cmd-F is marked unconfirmed.

### `native_retail_zh_w3d_display_transitions`

`-fullscreen`, the first full-screen request refused
(`RTS_W3D_TEST_REFUSE_FULLSCREEN=once`; also `leave`): windowed at 800 x 600,
the engine's display windowed; the menu's 1024 x 768 (windowed, the device
too); full screen accepted; leaving refused (full screen, the engine's
display too, captured, a click landing) then accepted; full screen, then
left from outside (`SDL_SetWindowFullscreen(false)` behind the presenter's
back: the engine's display windowed at the next events, the cursor free);
the menu's 800 x 600 (the device windowed); a windowed change whose reset
fails (FALSE, the old mode, noted, the menus usable); a display event with
a new test list (the modes read again, the engine's list and the box
changed, a new mode chosen). After each step the window, the device and the
engine's flag agree and the cursor capture is the state's rule.

### Test strength

`Tests/Native/tools/display_modes_mutants.py --tree build/b43b-rel -j 3`
(GCC -O2, GL on; 958 s): 69 mutants, 65 killed, 4 equivalent, 0
unexpected; the unmutated copies of the nine units pass. Each fix reverted
to batch 43's behaviour is killed (the fail-first evidence; the new tests do
not build against f9c3ee9bb, their interfaces are new): m11 (the 16384
limit: `native_display_modes`, `_stored_4097`, `_stored_wide`,
`_fullscreen_wide`), m12 / m13 (wide modes unscaled / dropped), m14 (the
area-only fallback), m15 (desktop full screen needing a mode:
`_fullscreen`), a01 (stretched full screen: also the offscreen front
buffer), a03 / p07 / p11 (the inexact window, the 1025-pixel HWND), p08 /
p09 / g08 / e06 (the platform's own change not followed), d03 / d04
(batch 43's followRefusal), d08 (the toggle decided by the display's
flag: `_refused`, `_transitions`), d07 (the toggle's depth), d09, d10, e05,
e07, u01, s06 .. s08, r01, g09, g10. Equivalent: g05 and g07 (as in batch
43: the drivers list no full-screen mode and always reach the state asked),
d06 (as in batch 43), e04 (the device's limit not asked: llvmpipe's 16384
leaves the default 4096 either way).

### Windows text

Changed for Windows: nothing (no shared engine file, no shadow patch, no
CMake option; none of the changed files is in the MinGW trees' 2035 units).
Checked with the snapshot method (handoff, "Windows text check";
build/b43b-runs/epp/epp_all.py, scratch): every unit of the main checkout's
MinGW i686 trees (`b23-mingw` debug, `b14-mingw-rel` release), preprocessed
once with the source root swapped for a `git archive` of f9c3ee9bb and once
for this worktree at dd162106c (the engine and client code final; 9a5d4e650 changed only the native test driver), `__TIME__` and `__DATE__`
fixed: debug 2035 units, release 2035, none failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 3 --long` (TSan: `-L thread`, three
runs) in trees made from the presets with batch 37's options and the GL
backend on, at most two at a time, each deleted after its run; the -O2
tree again with `RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on). Builds `-j6`;
HOME, XDG_* and TMPDIR in build/b43b-runs/home; the retail installs named by
`RTS_RETAIL_*_DIR` and only read. Code final at 9a5d4e650 (the GCC ASan run
at dd162106c failed once: the transitions kind's deliberately failed reset
trips DX8Wrapper's own debug assertion, Log_DX8_ErrorCode; the driver now
expects exactly that one in assertion builds, `w3dframe::allowAssertion`;
GCC ASan and -O2 GL on were run again at 9a5d4e650).

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 210 of 210 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 210 of 210 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 221 of 221 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 147 of 147 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 8 of 8 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices and Generals off) | 96 of 96 | 0 | 0 |

New in each tree with GL: `native_retail_zh_w3d_display_{fullscreen_stretch,
transitions,stored_4097,stored_16384,stored_wide,fullscreen_wide}` (six;
the GL-off and default trees unchanged in count). The -O2 GL-off run is at
dd162106c (the later change is in the W3D driver only, compiled out there).

### Not done

- Exclusive full screen at a real display mode, a real fractional
  density, the compositor's own full-screen key, a moved window's display
  change and a real 5120-wide display: not run (SDL's offscreen and dummy
  drivers only; the densities through the presenter's fake backend, the
  display change through a pushed SDL event, the wide display through
  `RTS_W3D_TEST_DESKTOP_MODE`). Hands-on on this machine's Wayland and X11
  output is still the next check.
- A full-screen device left windowed from outside keeps its full-screen
  parameters until the next mode change (the image is shown in the window,
  the engine's display and capture rules are windowed); the next
  `setDisplayMode` resets it windowed. Re-entering full screen by the user's
  setting after a refusal is not retried automatically.
- Pre-existing, not changed: Options.ini's whole-file write
  (UserPreferences.cpp).

## Batch 42b: the review fixes for batch 42 (2026-11-22)

On the worktree branch `t3/fix-42-reviews`, from dbb0dce4d
(`port/64bit-review-fixes` with batches 41c, 42 and 43b merged): the seven
findings of Fable 5.2's review of batch 42 (each reproduced by the review's
probes; the mutants below revert each fix to batch 42's behaviour and are
killed). Astra's review of batch 42 was still running: its findings are not
in this batch. Not pushed, not merged, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| 64e7ed557 | MoviePlayback: `Stepping::Exact` and its hold, the restart's flush and pause under the queue's lock, the sound gated after a restart, the close's flush, revision k, BinkGoto's numbering; NativeVideoPlayer: the stepping chosen at open, the frame observer; the OpenAL channel's paused FIFO |
| c75da8a6b | The engine-free tests (`loadscreens`, `restarts`, the faults' additions) and the OpenAL loopback ones (close, wrap, restarts) |
| 49d17baf4 | The W3D campaign test watches the loading screen's movie from inside its loop |
| 107201648 | The OpenAL restarts probe deterministic (a 2 ms slower flush in front of the real channel) |
| 3cded5eb5 | `movie_mutants.py`: m17-m25, a07, p04; m13 expected killed |
| (docs) | This record; one-line corrections in batch 42's record (m13) and the handoff |

### The findings and what was done

1. **Late frames skipped frame numbers the loading screens act on.**
   `frameNext()` moved to the frame the clock had reached; LoadScreen.cpp
   fires on exact frame numbers (Generals' `SinglePlayerLoadScreen::
   moveWindows`: 251 the location, 255 the briefing voice, 356 the
   objectives, the cameos at 434 / 459, 464 / 492, 497 / 524 and one
   objective character a frame from 357 to 730; Zero Hour's
   `ChallengeLoadScreen::activatePieces`: 20, 24, 35 the portrait movies,
   50, 52, 63, 74, 75, 80, 81, 98 the VS movie and the announcer, 140 the
   opponent's voice). Windows' `BinkNextFrame` moves one frame a call.
   The design, by play mode:
   - `rtsmovie::Stepping::Exact` (MoviePlayback.h): `frameNext()` moves one
     frame, always; a late frame is due at once, so the engine's loop
     (`Sleep(1)` when no frame is ready) catches up as fast as it runs.
     Bounded: when the frame shown is more than `kMaxLagMicros` (250 ms)
     behind the clock, the clock is held (the channel paused; on the wall
     clock, stopped) until the pictures reach it (the current frame no
     longer due), then goes on from there. So every frame number is given,
     in order, once a pass; picture and sound are never more than 250 ms
     and one loop pass apart; when the engine cannot keep the movie's pace
     the movie (picture and sound) takes longer in real time, its sound
     paused in pieces (at 40 ms passes, 18 holds over USA01's 26.6 s, which
     then takes 32.0 s); after a stall of the caller (3 s) the sound, which
     plays on to what the decoder had queued (0.76 s), is held until the
     pictures catch up: never permanently out of step. 250 ms: a sound
     ahead of its picture is noticed from about 45 ms (ITU-R BT.1359), but
     the loading screens' movies carry music and effects, not speech in
     sync (the briefing voice is the engine's own event), and a larger
     bound means fewer, longer pauses for the same slowdown.
   - `Stepping::Clock` (batch 42's rule, kept): the intro (`Display::
     update`: only the last frame matters), window movies (`WindowVideo
     Manager`: only the wrap), script movies, the score screen's
     `PlayMovieAndBlock` (only the last frame). There the engine runs at
     its own frame rate (the shell's 30 fps against 30 fps movies): one
     frame a call could never catch up after a slow frame.
   - Which: `NativeVideoPlayer` picks Exact for a movie opened while
     `TheGlobalData->m_loadScreenRender` is set (GameLogic::startNewGame
     sets it before the load screen's init: the campaign's movie, the
     Challenge's background, portraits and VS); the score screen opens its
     movie before it sets the flag (Clock). The video log's open line names
     the stepping, the close line the holds; `NativeVideoRecord::exact`.
   The data-ended rule (a cut file jumps to its last index) is unchanged:
   no frame of it exists.
2. **A restart could lose the start of its sound.** `restart()` bumped the
   generation under the queue's lock and flushed the channel after
   releasing it: the woken decoder could queue the new generation's first
   sound (its first packet, 0.76 s) before the flush, and the channel
   refused it. Now the channel is paused and flushed inside the same lock
   hold (the decoder reads the generation under that lock before decoding
   anything of it); lock order ours, then the channel's (MoviePlayback.cpp's
   header). In the process a second defect showed in the OpenAL channel:
   paused right after the flush stopped its source, its refill service
   queued the FIFO onto the stopped source, whose whole queue OpenAL Soft
   counts as processed: the restarted movie's sound was taken off as heard
   (lost). `OpenALMovieChannel::service` now leaves the samples in the FIFO
   while paused with the source not playing (OpenALAudioManager.cpp).
3. **A closed movie's sound played on until `TheAudio->update()`** (ESC in
   Zero Hour's campaign loading screen closes the stream; the load calls no
   update). The playback's destructor, after joining its decoder, flushes
   the channel (the source stops at once; it is deleted at the next update
   as before).
4. **After the wrap a paused movie replayed its opening's sound.** A
   restart (the wrap, frameGoto) pauses the channel until the engine asks
   for a frame again (`isFrameReady`): a window paused on its last frame
   (WINDOW_PLAY_MOVIE_SHOW_LAST_FRAME) is silent; a looping one plays on at
   its next update.
5. **Mutant m13 was not equivalent.** The restarts test's 300 frameGoto(1)
   at random moments of the decoding kills it (423 wrong frames of 600);
   batch 42's record corrected.
6. **Revision 'k' was refused.** The signature check takes "BIK" and b, f,
   g, h, i, k: FFmpeg's bink demuxer probe's letters (the faults test
   compares the two for every revision byte with `av_probe_input_format3`:
   equal). Bink 2 ("KB2", which the demuxer also takes) is still refused:
   no decoder. No retail movie is 'k' (all 103 are 'i'); a 'k' header made
   from the EA logo's (bink.c's extra header field after the sound track
   count inserted, the size and frame index moved by 4) opens, its sound
   decodes as the 'i' file's sample for sample, its pictures do not (an 'i'
   bitstream read as 'k': 83 decode errors, 13 frames), and both loops play
   through it. Decoding of a real 'k' movie is not verified (none here).
7. **frameGoto numbered frames from 0.** `BinkGoto` numbers from 1
   (`BinkVideoStream::frameIndex` is `FrameNum - 1`): `frameGoto(n)` is now
   index n - 1; 0 and below index 0 (what BinkGoto does with them is not
   known), `frameCount()` and past the last frame. The engine calls only
   `frameGoto(frameCount())` (the minimum-spec loading screens), which was
   and is the last frame.

### Tests

New (each failing against batch 42's behaviour: the mutants):

- `native_retail_movie_loadscreens` (engine free): LoadScreen.cpp's two
  loops over Generals' `USA01_Final_00s.bik` (800 frames, `moveWindows`
  before `frameNext`) and Zero Hour's `GC_Background.bik` (180 frames,
  `activatePieces` after it), the sound on a channel that plays by the test
  clock, loop passes of 16.7, 33, 40 and 50 ms and 16.7 ms with a 3 s stall:
  every frame number once in order, every trigger frame (the lists above,
  with their sources, in the test), no skip, the sound at most 250 ms + a
  pass + a frame ahead (after the stall: from 100 passes on), in step at the
  end; no hold under a frame's time, holds over it. The probe's own check:
  Clock stepping at 50 ms misses 130 of the 383 Generals frames and 7 of the
  12 Challenge frames.
- `native_retail_movie_restarts` (label thread): 300 frameGoto(1) at random
  moments of the decoding, each followed by frames 0 and 1 as decoded in
  order; 300 restarts against a channel whose flush takes 2 ms, none of the
  new generation's sound refused, each from the sound's first sample.
- `native_retail_movie_faults` gains: the closed movie's channel flushed;
  frameGoto's numbering (1, 2, 60, 0, -5, INT_MIN, count - 1, count, count +
  1, INT_MAX) and frameGoto(2) showing index 1; Exact stepping (one frame
  when late, the sound held 1.27 s ahead, frames 2-40 due at once and as
  decoded, released at 41) and the wall clock's hold after a 2 s stall; the
  wrap's paused channel until `isFrameReady`; the signature against the
  demuxer's probe; Bink 2 refused; the 'k' header.
- `native_retail_movie_audio_sync` (OpenAL loopback, label thread) gains:
  a movie closed at 1 s with 0.8 s queued: nothing mixed after it but the
  dither (batch 42: 13099 peak); after the wrap 1.5 s mixed silent with the
  opening queued (batch 42's order: 23520 peak), then sound when asked; 300
  restarts mid-play with the real channel behind a 2 ms slower flush: no
  start lost (batch 42's order: 300 lost). Without the slower flush the
  race did not show here (0 of 300 for m21 even with the test and four busy
  loops on one CPU); the review's 219-229 of 300 were at load 50-80.
- `native_retail_{zh,generals}_w3d_campaign` (the real engine): the native
  player's frame observer (`NativeVideoStream::setFrameObserver`) from the
  MEDIUM click to the mission loaded: the mission's movie (MD_USA01, 1919
  frames; USACampaign1, 800) steps every frame, nine 150 ms slow passes on
  the frames before Generals' triggers, every frame number given once in
  order, the stream closed at its last frame; Generals: the location shown
  at 252, the objectives at 357, each cameo shown and hidden at its frames,
  the objectives typed whole by 731 (one character a frame).

### Test strength

`Tests/Native/tools/movie_mutants.py` in the GCC ASan tree: 37 mutants
(batch 42's 26 and 11 new), the unmutated copies passing first; 36 killed,
1 equivalent (a01, as in batch 42). The non-engine 32 at 49d17baf4 (the
player's code final; the OpenAL test's slower flush, 107201648, came after:
m21 was already killed by the restarts test, and m21 was then run against
the new OpenAL test by hand: 300 of 300 lost); the engine's 5 (`--engine
--only`, one at a time) at the final code. New, each killed:

| Mutant | Reverts | Killed by (first failure) |
| --- | --- | --- |
| m13 (batch 42: "equivalent") | the push's generation check | restarts: 423 wrong frames of 600 |
| m17-exact-skips | Exact skips late frames as Clock | loadscreens: 40 ms, 667 of 799 frame numbers, 251 missing |
| m18-no-hold | the hold never engages | loadscreens: 40 ms, the sound beyond the bound |
| m19-no-release | a held clock never goes on | loadscreens: timeout |
| m20-hold-sound-plays | the clock held, the sound not paused | loadscreens: 40 ms, the sound beyond the bound |
| m21-flush-after-lock | batch 42's restart order | restarts: 300 of 300 lost (slow flush); audio_sync: 300 of 300 lost |
| m22-no-close-flush | the close's flush | faults (0 flushes); audio_sync: 13099 peak after the close |
| m23-no-gate | the restart's pause until the next frame | faults; audio_sync: 23520 peak after the wrap |
| m24-no-revision-k | the signature without 'k' | faults: ours "bfghi", the probe's "bfghik" |
| m25-goto-zero-based | frameGoto from 0 | faults |
| a07-paused-stopped-queued | the OpenAL channel's paused FIFO | audio_sync: the restarted movie's sound lost |
| p04-load-by-clock | Clock stepping at the loading screen | zh_w3d_campaign |

The Generals engine was checked by hand (`mutant_one.py`, scratch: one
mutant linked into one program, one ctest run with its own runtime and
run directories): p04 fails the Generals campaign test (the movie not
stepping every frame), and m17 linked into the Generals engine (Exact,
but skipping) fails it with 21 frame numbers skipped by the slow passes
and the moveWindows checks (1 of 9 check frames reached).

### Windows text

Changed for Windows: nothing. Every changed file is native-only
(NativeVideoDevice, the OpenAL device, Tests/Native; no CMake change but
two test registrations in Tests/Native). Checked with the snapshot method
(handoff, "Windows text check"; build/b42b-runs/epp/epp_all.py, scratch):
every unit of the main checkout's MinGW i686 trees (`b23-mingw` debug,
`b14-mingw-rel` release; the main checkout at dbb0dce4d, the base)
preprocessed once with the source root swapped for a `git archive` of
dbb0dce4d and once for this worktree at 3cded5eb5 (the code final),
`__TIME__` and `__DATE__` fixed: debug 2035 units, release 2035, none
failed, none differs.

### Configurations run

`Tests/Native/ctest_matrix.sh -j 3 --long` (TSan: `-L thread`, three
runs) in trees made from the presets with `-DRTS_BUILD_GENERALS=ON
-DRTS_BUILD_SDL3_DEVICE=ON -DRTS_BUILD_OPENAL_AUDIO=ON
-DRTS_BUILD_NATIVE_FOUNDATION_TESTS=ON -DRTS_BUILD_RENDER_BACKEND=ON
-DRTS_BUILD_RENDER_BACKEND_GL=ON -DRTS_BUILD_FFMPEG_VIDEO=ON` (FFmpeg
n9.0.2), at most two trees at a time, each deleted after its run; the -O2
tree again with `RTS_BUILD_RENDER_BACKEND_GL=OFF`; the default tree
(`linux-amd64-experimental` with the foundation tests on: the render
backend, GL, devices, Generals and movies off). Builds `-j6`; HOME, XDG_*
and TMPDIR in build/b42b-runs/home; the retail installs named by
`RTS_RETAIL_*_DIR` and only read; the label `display` left out. All at the
final code (107201648 / 3cded5eb5: the later commits are the mutant script
and docs).

| Configuration | Passed | Skipped | Failed |
| --- | --- | --- | --- |
| GCC debug ASan+UBSan, GL on (`linux-amd64-asan`) | 232 of 232 | 0 | 0 |
| Clang debug ASan+UBSan, no PCH, GL on (`linux-amd64-clang-asan`) | 232 of 232 | 0 | 0 |
| GCC -O2, GL on (`linux-amd64-release`) | 243 of 243 | 0 | 0 |
| GCC -O2, GL off (render backend on) | 157 of 157 | 0 | 0 |
| TSan, GL on (`linux-amd64-tsan`), label `thread` | 11 of 11 (three runs) | 0 | 0 |
| Default options (render backend, GL, devices, Generals, movies off) | 96 of 96 | 0 | 0 |

New in each tree with the movie option: `native_retail_movie_restarts`
(also TSan's) and `native_retail_movie_loadscreens`; the campaign tests,
faults and audio_sync check more. (Batch 43b's record counts trees
without the movie option; batch 42's, trees without 41c and 43b.)

### Not done, and what is next

- Astra's review of batch 42: not in this batch (still running when it
  was written).
- Not verified: Bink's own behaviour when the caller is slow (binkw32 was
  not run: whether it holds its sound, skips, or drifts is not known; the
  250 ms hold is this port's rule), sound on real speakers and a real
  display (the loopback and null backends, hidden runs), a real 'k' movie
  (none in the retail data; only a crafted header), what BinkGoto does with
  0 or a negative frame, the Generals Challenge's loading screen in the
  real engine (its trigger frames are checked by the engine-free probe over
  GC_Background.bik with the loop's call order; the W3D test covers the
  campaign's SinglePlayerLoadScreen in both games), the score screen's and
  scripts' movies in a running match (Clock stepping, as batch 42), the
  briefing voice at frame 255 itself (the frame is given; the audio event
  it plays is not looked at).
- The restart race on the real OpenAL channel without the slowed flush:
  not reproduced here (0 of 300 for batch 42's order at this machine's
  load, also pinned to one CPU with four busy loops); the review's 219-229
  of 300 were at load 50-80. The handshake is shown by the two slowed-flush
  probes (300 of 300 lost with batch 42's order, 0 with the fix).
- Pre-existing, not changed: a cut file's data-ended jump to the last
  index (no frames exist there; it skips frame numbers of a damaged file),
  the stall rule (two seconds without the sound advancing) and
  `attachAudio` of a new channel after a restart (its generation starts at
  0; the engine attaches before start only).

## Batch 44: the Windows replays against a VC6 build under Wine (2026-12-09)

*Corrected in batch 54 (`handoff.md`): "VC6" here and in batches 47 to 53 is the VC6
build under Wine, whose `acos`, `asin` and `pow` are not Windows'. On a real Windows
it plays all 16 recordings clean. What is said below of the CRT's three
functions, of the retail executable ("not the retail exe") and of where a replay parts holds for
Wine only; the findings in VC6's own code hold.*

On the worktree branch `t3/vc6-replay-crc-dump`, from dd7c46d11. The task:
settle the Windows replay desync (all 16 `GeneralsReplays` replays
mismatched natively at their first check) with a per-frame CRC and word
dump from a VC6 build under Wine, name the first differing word and the
code that produces it, and fix the cause natively where possible. Not
pushed, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| 4d5e71045 | The CRC word dump in a Windows build with `RTS_DEBUG_CRC_WORD_DUMP` (off by default), and `RTS_CRC_DUMP_EVERY_FRAME` |
| c9ff08bad | The logic's float expressions as the VC6 build evaluates them: native shadows, `Lib/VC6Expr.h`, `Lib/VC6CrtMath.h` (+ `native_vc6_crt_math`), the headless terrain |
| 27291769a | `Object::onDestroy` drops the object from a contain list still holding it (native shadow; the Supremac crash) |
| 8b0c1a25c | The Windows replays' first-mismatch baselines and frame-0/100/200 pins |
| fd4e36e28 | Tests: the terrain copy check against the shadow's copy, the W3D tests' environment pins, the flatten fixtures' CRCs, a stale shadow hash (UnicodeString.cpp, since f7342aec6) |
| (docs) | This record, the handoff |

### The VC6 build's dump

`RTS_DEBUG_CRC_WORD_DUMP` (cmake/config-debug.cmake, off by default)
defines `RTS_CRC_WORD_DUMP` in a Windows build, which then compiles the
native word dump (`Common/CRCWordDump.h`, batch 25) as native builds do; the
hooks are `#if !defined(_WIN32) || defined(RTS_CRC_WORD_DUMP)`, so a Windows
build without the option keeps its text (the base-snapshot check: 2035
units of the debug and the release MinGW trees, 0 differ). VC6 needs
`<stdio.h>` rather than `<cstdio>` (STLport's clashes with
`Utility/stdio_adapter.h`) and has no RTTI (a snapshot's marker is "?"). A
new hook, `CRC_DUMP_EVERY_FRAME` in `GameLogic::update`, computes one more
logic CRC in every frame from `RTS_CRC_DUMP_FROM` to `RTS_CRC_DUMP_FRAME`
with `RTS_CRC_DUMP_EVERY_FRAME=1` (its value unused: a dump in every frame,
not only every 100th), in both games.

The VC6 build: the repository's VC6 image (`zerohour-build`,
`scripts/docker-build.sh`'s toolchain) over this worktree, preset `vc6`,
`-DRTS_DEBUG_CRC_WORD_DUMP=ON`; run under Wine 11 with `-headless -replay`
in a bwrap box (the install read-only through links, only the run
directory writable, no network, no display or sound driver). The prefix is
a Windows path (`Z:/...`).

### What the VC6 build shows: it desyncs too

The VC6 build of this source (the main checkout's own VC6 build, no dump,
and the dump build: the same frames) mismatches every one of the 16
replays, so the community source built by VC6 is not the retail exe: the
replays need the retail exe (or what it differs in) to play to their ends.
Its first mismatches (the replay's check frame; the native driver reports
the logic frame, two more):

| Replay | VC6 under Wine | Native before | Native now |
| --- | --- | --- | --- |
| ZH !Golden Replay #1 | 9724 | 111 | 8334 |
| ZH 00-03-45 2v6 | 3810 | 110 | 3810 (= VC6) |
| ZH 00-31-22 Derky | 8310 | 110 | 6710 |
| ZH 00-41-30 Nic | 3310 | 110 | 3310 (= VC6) |
| ZH 05-01-50 amoor | 6210 | 110 | 6010 |
| ZH 11-25-57 Kana | 110 | 110 | 110 (= VC6) |
| ZH 12-11-35 babai | 4810 | 110 | 3210 |
| ZH 15-07-24 Emkill | 4210 | 110 | 4010 |
| ZH 18-13-02 Supremac | 4510 | 110 | 4510 (= VC6) |
| ZH 366648 | 3611 | 110 | 3611 (= VC6; words equal 3200-3612) |
| Generals 10-54-36 | 7510 | 110 | 4910 |
| Generals 15-00-59 AKAKIY | 5310 | 110 | 4910 |
| Generals 20-49-07 | 3630 | 110 | 2126 |
| Generals 20_17_41 | 6431 | 164 | 2628 |
| Generals 20_51_02 | 2830 | 110 | 2030 |
| Generals CW_050307 | 5610 | 110 | 5610 (= VC6) |

Six replays now mismatch natively exactly where the VC6 build does; those
cannot move further against this VC6 build under Wine (366648's words are
equal to the VC6 build's in every frame from 3200 to the mismatch, CRC
included), but that build is not the recording one either: its C runtime is
Wine's msvcrt.dll, not the recording machines'. With glibc's acos instead of
Wine's (batch 44b's check, all 16 replays), ZH Supremac passes its check at
4510 and first mismatches at 4710, so Wine's acos is not what recorded that
replay at that point, while 366648 (2611 instead of 3611) and Derky (110
instead of 6710) mismatch earlier with glibc's: the recording machines'
msvcrt acos is neither. The Supremac baseline of 4510 encodes Wine's acos. The other ten
mismatch natively before VC6 does: those differences are VC6-vs-GCC code
generation still unmodelled.

### The method

`build/b44-runs` (scratch, not committed): `vc6dump.sh` (VC6 per-frame
dumps of a frame range), `natdump.sh` (the native ones, and the first
differing frame), `firstdiff.py` / `wordtab.py` / `objtrace.py` (the first
differing word, its marker and object, the object's words over frames;
words are big-endian floats), the VC6 build's disassembly of the function
(`vc6asm.sh`, `dumpbin`-style from the image's tools), and gdb on the
native engine at that frame for the inputs. Each difference was a float
expression VC6 evaluates differently from GCC; each was fixed where it is,
natively only (native shadows: the Windows text is unchanged).

### The classes of difference found (each fixed per site)

- **The C runtime's acos, asin and pow** (`_CIacos`, `_CIasin`, `_CIpow`
  from MSVCRT.DLL at the game's precision control of 24 bits). The
  reference is Wine's msvcrt.dll, which compiles musl's functions for the
  x87 (every operation rounded to 24 bits): `Lib/VC6CrtMath.h` computes the
  same bit for bit (checked against a VC6 probe under Wine, 
  `Tests/Native/tools/vc6_crt_probe.c`, `native_vc6_crt_math`). The replay
  366648 agrees with Wine's acos at frame 2581 where the correctly rounded
  one desyncs. Windows' own msvcrt.dll was not available to check.
- **Divisions by a constant** become multiplications by the reciprocal
  rounded to float (`x / 100.0f` is `x * 0.01f`): INI percentages and colors,
  Locomotor's turn and slow-down rates.
- **fsin / fcos / fpatan results kept unrounded** in an x87 register and
  used at 64 bits before the one rounding (per site, from the asm): the
  locomotor's turn, tryToRotateVector3D's rotation, ToppleUpdate's fall,
  PhysicsBehavior's tumbling (Rotate_X/Y/Z inlined), calcRandomForce's
  debris throw, the AI's base defense placement, the damage cone's Cos
  (`Lib/VC6Expr.h`).
- **Sums in another order**: inlined Length2 / dot / Normalize summed z
  first (`(z*z + y*y) + x*x`) at many sites (unit direction, production exit
  offsets, the damage cone, tryToRotateVector3D whose cos == 1 decides a
  missile's turn); the out-of-line `Matrix3D::Rotate_Vector`'s rows in
  (2,1,0) / (2,0,1) order; the terrain height's terms ((a + b) + p3).
- **Folded constants**: `0*x` and `0 - b` folded (the signs of zeros, which
  the CRC hashes): Thing::setOrientation's cross products with the up axis,
  the terrain normal's cross product. The headless terrain (native-only)
  computes the same as BaseHeightMap.cpp's shadow.

### A crash past a mismatch

With the simulation now following the recording much longer, the ZH
Supremac replay crashed (SIGSEGV) at frame 16080, long after its
mismatch, in `GarrisonContain::removeInvalidObjectsFromGarrisonPoints`.
Traced with gdb: a unit (1608) garrisoned in a building kept a stale
tunnel-exit AI state; `AIExitState` ran `TunnelContain::removeFromContain`,
which calls `onRemovedFrom` unconditionally and cleared its `containedBy`
while it stayed in the garrison's contain list. When it died the garrison
could no longer remove it (`OpenContain::removeFromContain` returns when
`containedBy` is not the container) and `onDestroy` had no container to
tell; the list kept the freed object, whose memory a missile reused, which
then sat on a garrison point and was freed again. The retail engine does
the same (a read after the free). Native shadow
`object-destroy-stale-contain` (both games): `Object::onDestroy` removes the
object from any contain list still holding it. The replay now plays to its
end (41032 frames), first mismatch unchanged. (As committed in batch 44 it
also fired in an ordinary tunnel or cave cave-in, which is consistent
state: `TunnelTracker::destroyObject` clears `containedBy` and destroys the
unit while the tracker's list, cleared right after, still holds it, and the
shadow ran `TunnelContain::removeFromContain` on every occupant: back into
the partition manager, moved to the tunnel, unhidden, exit sounds. Batch 44b
restricts it to a container's own list, `OpenContain`'s: see batch 44b.)

### Tests

- The first-mismatch baselines (`retail_windows_replays_<game>.txt`) moved
  to the frames above; the gate fires now on a regression before them.
- The frame-0/100/200 pins (`retail_windows_replays_<game>_crcs.txt`): all
  48 changed (frame 0 too: INI's percentages and colors and the terrain
  act before the first frame), copied from the test's observed file.
- `native_vc6_crt_math`: Lib/VC6CrtMath.h against the VC6 probe's records
  under Wine.
- `native_shadow` (Tests/Native/Data/native_shadow.txt): the hashes of the
  newly shadowed originals.
- Elsewhere: `native_headless_terrain_height` reads the native shadow's
  BaseHeightMap.cpp (the copy native builds compile); the W3D tests pin the
  dump's two new variables; the two W3D-recorded flatten fixtures
  (`zh_flatten_replay_{2202,3802}.rep`) hold the CRCs `native_w3d_engine` now
  computes playing their commands (each old value checked, then replaced;
  whether they still fail without batch 40's fix was not re-checked);
  `native_shadow_sources` had failed since f7342aec6 (UnicodeString.cpp's
  include guard, natively the same), its hash recorded.
- The matrix (`Tests/Native/ctest_matrix.sh -j 3`, on the final code, 0
  skips): GCC -O2 with `--long` 226 of 226 (the Windows replays included),
  Clang -O2 with `--long` 226 of 226, GCC ASan+UBSan debug 213 of 213, Clang
  ASan+UBSan debug 213 of 213, GCC TSan (`-L thread`) 8 of 8, GCC debug
  (experimental preset) 96 of 96. GCC -O0 plays ZH 366648 and Kana with the
  same first mismatches and pins. All 16 replays play to their ends with
  `engine: PASS` (GCC -O2).
- The Windows text check (`windows_epp_hash.py`, base-snapshot method, the
  main checkout's b23-mingw debug and b14-mingw-rel trees): 2035 units each,
  0 differ, 0 failed. Native shadows, new headers and the headless terrain
  are not in Windows builds; the dump's hooks expand to nothing there
  without the option.

### Not done, and what is next

- The ten replays that mismatch natively before the VC6 build does: the
  first differences found but not yet fixed are the babai debris z velocity
  at frame 3194 (from its creation; needs VC6's values),
  a MissileDefenderMissile orientation a few ulps off in Generals
  20-49-07 at 2069, and PhysicsBehavior::setAngles with handleBounce's
  inlined copy (traced, not patched). About 70 functions with unrounded
  transcendental results (x87scan) and about 234 reciprocal sites
  (recipscan) are not yet reviewed against the VC6 asm.
- Matching past the VC6 build's own mismatches needs the retail exe (or
  Windows' msvcrt.dll instead of Wine's): the community source built by VC6
  is not what recorded these replays.
- The stale-tunnel-exit state itself (a unit in a garrison running a tunnel
  exit) is retail logic and not changed.

## Batch 44b: the review fixes for batch 44 (2026-12-09)

On the worktree branch `t3/fix-44-reviews`, from `t3/vc6-replay-crc-dump`
(8471b205f). From the two reviews of batch 44 (Fable 5.2's and Astra's).
Not pushed, not reviewed.

### Commits

| Commit | What |
| --- | --- |
| 9e365acc9 | `Object::onDestroy`'s shadow looks only at a container's own contain list (OpenContain's), not a tunnel tracker's |
| f2b763e65 | `Lib/VC6CrtMath.h`: the precision-24 operations without a 113-bit type; signed zeros and results beyond the float range as Wine's; the probe and `native_vc6_crt_math` extended |
| e81858dae | `native_shadow_vc6_sites`: the twelve float shadows no replay held, each pinned by its statement |
| (docs) | This record, batch 44's two claims corrected, the handoff |

### The findings and what was done

1. **The onDestroy shadow fired in an ordinary cave-in** (Fable, medium).
   `TunnelTracker::destroyObject` clears `containedBy` (onRemovedFrom) and
   then destroys the unit while the tracker's list still holds it; the
   tracker clears its list itself right after the iteration. Batch 44's
   shadow found the unit in that list through any tunnel's (or cave's)
   `getContainedItemsList` and ran `TunnelContain::removeFromContain`:
   `onRemoving` put the unit back into the partition manager, moved it to
   the tunnel, unhid its drawable and queued exit sounds, which retail never
   does. Now the shadow looks only at a container's own list, through a
   qualified `OpenContain::getContainedItemsList()` on `asOpenContain()`:
   for TunnelContain and CaveContain that is their own (unused, empty) list,
   not the tracker's, so a cave-in is left as retail leaves it; a garrison's
   list (the Supremac crash: a stale tunnel exit cleared the unit's
   `containedBy` while it sat in a garrison) is still cleaned. Object.cpp's
   shadow includes OpenContain.h (patch `object-destroy-include-opencontain`).
   Checked with the review's injected cave-in (an env-triggered function in
   `GameLogic::update`, linked into a scratch engine: three infantry put into
   a tunnel through `addToContain`, every tunnel of that player killed 30
   frames later; Lone Eagle, seed 31337, AI vs AI; Generals finds its tunnel
   at 4041, Zero Hour at 2067): each unit's state after the cave-in
   (registered in the partition manager, HELD, position, drawable hidden,
   containedBy) and every CRC equal the engine without the shadow's removal,
   in both games; batch 44's shadow differs in the first four (in the
   partition manager, not HELD, at the tunnel, unhidden). ZH Supremac still
   plays to its end (41032 frames); all 16 replays give the same CRCs at
   every check as batch 44 (below). Batch 44's claim that the shadow
   changes nothing in a consistent state is corrected in its record.
2. **asin(-0) gave +0** (both reviewers). `add(-0, -0)` went through
   `(Wide)s + (Wide)e` with `e = +0`. The rewrite (3) returns a zero sum as
   IEEE gives it (-0 + -0 = -0, as the x87). The probe's table had -0.0f,
   which VC6 compiles as +0.0f, and the test copied that as +0.0f: both now
   take the sixth value from its bits (0x80000000), and Wine's asin(-0) is
   -0 (0x8000000000000000) in the new records.
3. **macOS** (Astra, P2). `VC6CrtMath.h` needed `__float128` or a 113-bit
   long double, which macOS has on neither arm64 (53-bit long double) nor
   x86-64 (64-bit). The rounding to 24 bits is now done on a double's bits:
   the exact result's nearest double (the sum, product, quotient or root)
   and the sign of its error (TwoSum, or fma for products, quotients and
   roots) decide, exactly as before for float-range values; results beyond
   double's normal range are scaled with frexp/ldexp first. One code path,
   plain double arithmetic and fma, on every target. Identical output: the
   committed probe hash (batch 44's 0x1575b7dae8414ea2) from the new code on
   x86-64 (GCC) and on arm64 (aarch64-linux-gnu-g++, run under
   qemu-aarch64: its hardware fma); in a scratch comparison over 4,000,000
   random operations the old and the new code agree on every float-range
   result. A minimal TU over the header with `clang -target
   arm64-apple-macos11` and `x86_64-apple-macos10.15 -fsyntax-only`
   (stand-in SDK headers for math.h and string.h, clang's own stdint.h and
   float.h) passes; the old header fails its static_assert on both.
4. **The retained-x87 stand-in's precision** (Astra P2, Fable
   informational). Lib/VC6Expr.h and the patches hold fsin/fcos/fpatan's
   unrounded results as doubles (53 bits) where the x87 holds 64. The
   evidence decided against changing it: an x87 oracle (a scratch engine
   with every unrounded site, the ten patches and VC6Expr.h's helpers,
   computing with the x87's own `fsin`, `fcos` and `fpatan` in long double
   registers, relinked from six units) gives the same CRC at every check of
   all 16 Windows replays as the double stand-in (first mismatches, CRC
   counts, ends all equal). Per helper, over 2,000,000 game-like inputs:
   axisRotationTryToRotate differs in 20 matrices (Astra's
   `1 - cos` cancellation), the tumbling and topple rotations and
   `cos * minSpeed` in none, `atan2 - angle` in none for random headings and
   in 8.3% of near-aligned ones (Astra's 873 of 10000), where the residual
   is smaller than half the heading's float ulp and `angle + amount` rounds
   back to the same angle. A 64-bit emulation would need the x87's own
   transcendental results (not correctly rounded, so a portable copy is not
   obviously exact) on arm64 and macOS as well; with no replay difference to
   gain it is not worth that. Documented, not changed.
5. **Out-of-range div/sqrt, the +-960 cutoff** (Astra, P3). Fixed by (3):
   `div` added the residual as if it were the quotient's error outside the
   float range (1/1e40 gave about 1e-17), `sqrt24` above 2^254 was negative,
   and results beyond 2^+-960 became infinity or 0 (pow(2, +-1000)). Now each
   operation is the x87's at precision 24 with its wide exponent, as stored to
   a double (beyond double: infinity; below its normal range: the nearest
   double, as fstp). `native_vc6_crt_math` checks add, mul, div and sqrt24
   against the x87 itself (fldcw precision 24, fstp to a double) over
   2,000,000 operands across double's range, subnormals and cancellations,
   on x86 hosts: 0 differ (the old code: thousands, all out of range). The
   probe has 50,000 more pow records beyond the float range (results to
   2^+-2000, double's overflow and subnormals; pow(2, +-1000) is 2^+-1000 in
   Wine): the new records hash 0x8304e0b3ecd67ad1 under the zerohour-build
   image's Wine 11.0, which the emulation equals (the old code: 1429
   records differ). That image's Wine also gives batch 44's hash for batch
   44's probe. A pitfall on the way: two `rnd()` calls in one expression
   are evaluated in different orders by VC6 and GCC; the probe and the test
   now take them in two declarations.
6. **Twelve patches held by no test** (Fable). `native_shadow_vc6_sites`
   (Tests/Native/shadow_vc6_sites.py) takes each site's statement from the
   generated shadow and from the original, found by a neighbouring line the
   patch does not change (a reverted patch gives the original's text
   there), compiles both with the shadowed unit's compiler and flags
   (compile_commands.json; the shadowed Trig.cpp linked for Sin and Cos)
   and runs them on inputs where they differ: the shadow's results must be
   the pinned bits (`Data/shadow_vc6_sites.json`, chosen by `--search`), the
   original's must differ. Sites: trig-crt-asin, ini-rgb,
   thing-unit-direction-zyx, locomotor-angle-minspeed,
   locomotor-recip-treads-slowdown, -wheels-slowdown, -fix-position,
   locomotor-cross-zyx, weapon-damage-cone-zyx (twice: also at the cone's
   edge, the same normalized vector, where only Cos's unrounded result
   decides) and productionexit-offset-zyx in its three files, both games'
   copies where both have them (22 site instances, 135 checks). Revert
   sweep (each patch's .new text back to .old in a copy of the generated
   shadows, the test run on the copy): unreverted it passes; each of the
   10 patches (12 counting the three production exits) fails, on the pinned
   results of every copy it is in.
7. **"Cannot move further against this source"** (Fable). Reworded in
   batch 44's record: the six replays cannot move further against the VC6
   build under Wine, but its CRT is Wine's. With glibc's acos (Trig.cpp's
   ACos, a scratch relink, all 16 replays): ZH Supremac passes 4510 and
   first mismatches at 4710; 366648 (2611 instead of 3611) and Derky (110
   instead of 6710) mismatch earlier; the other 13 keep their first
   mismatches. So the recording machines' acos is neither Wine's nor
   glibc's, and the Supremac baseline encodes Wine's acos.
8. **The open leads** (optional): not taken up (see "Not done").

### Replays

All 16 Windows replays played natively (GCC -O2, with
`--continue-after-mismatch`, 4 at a time, `build/b44b-runs/allnatp.sh`,
scratch): every `crc check` line of every replay equals batch 44's final
run (the same count, the same values, the same first mismatches 110-8334),
every replay plays to its end, ZH Supremac to frame 41032.

### Tests

- `native_vc6_crt_math`: the new probe's hash, signed zeros, pow(2, +-1000),
  1/1e40 and sqrt(1e100) by hand, the operations against the x87 on x86.
- `native_shadow_vc6_sites`: new (6 above).
- The matrix (`Tests/Native/ctest_matrix.sh -j 4`, on the final code, 0
  skips): GCC -O2 with `--long` 227 of 227 (the Windows replays included),
  Clang -O2 with `--long` 227 of 227, GCC ASan+UBSan debug 214 of 214, Clang
  ASan+UBSan debug 214 of 214, GCC TSan (`-L thread`) 8 of 8, GCC debug
  (experimental preset) 97 of 97: batch 44's counts plus
  `native_shadow_vc6_sites`. Another session's arm64 runs under qemu kept
  the load near 180 throughout; no test timed out.
- The Windows text check (`windows_epp_hash.py`, base-snapshot method with
  8471b205f as the base, the main checkout's b23-mingw debug and
  b14-mingw-rel trees): 2035 units each, 0 differ, 0 failed. The shadow
  patches, `VC6CrtMath.h` and the tests are not in Windows builds.

### Not done, and what is next

- Item 8 of the review (the open leads of batch 44: babai's debris z
  velocity at 3194, Generals 20-49-07's MissileDefenderMissile orientation
  at 2069, PhysicsBehavior::setAngles / handleBounce) was not taken up. The
  x87 oracle (4) rules out the unrounded transcendental results' precision
  as their cause at the sites batch 44 patched.
- The cave-in check (1) is a scratch probe (an injected function in a
  relinked engine), not a committed test.
- `native_vc6_crt_math`'s x87 comparison runs only on x86 hosts; elsewhere
  the probe hash alone checks the emulation.

## Batch 46: native save and load over retail data (2026-12-11)

Branch `t3/native-save-load` from `port/64bit-review-fixes` (da0d31d68).
Not pushed, not reviewed. The handoff's record (batch 46) lists what was
fixed; this one records how it was found and checked.

### The checks

`native_headless_engine --save-at N` (both games, any mode: `skirmish`,
`init --campaign USA|GLA|China [--mission K]`) plays to frame N, records
the CRC of every frame to the end, saves (`Save/00000000.sav` in the
scratch user data folder), loads the save in game and plays to the end
comparing each frame's CRC, saves again right after loading and compares
the two files block by block, then quits to the main menu, loads from
there and compares again. The block comparison maps each byte to its field
(a tracing Xfer over the same snapshots; `RTS_SAVELOAD_TRACE=1` writes the
map as `*.fields`), explains the differences by design and names the first
other one (`GameLogic/Object[781 GLATankScorpion]/AIUpdateInterface/
AIStateMachine/AIGuardState/AIGuardMachine, value 0`), which is where each
investigation started. `--load-save FILE --saveload-reference CRCS` loads
in a new process and checks the CRCs; `retail_saveload.sh` runs both and
the save without its native block.

The first divergence was found with the CRC word dump (`RTS_CRC_DUMP_*`,
batch 44): the dumps of a frame are numbered per occurrence (`.f692` the
uninterrupted game's, `.f692.2` the in-game load's, `.f692.3` the menu
load's), so one run gives both sides; sections aligned by their markers
name the object and the word. Then gdb on the engine (isolation off,
`set follow-fork-mode child`), breaking where that word is written in both
runs with a counter of loads to tell them apart. Fixes were tried in
object-first relinked engines (the changed objects ahead of the tree's
libraries) before going into the tree.

### What each case found

The surveys (18 setups at the end; the handoff lists them) were run after
each round of fixes; each round moved the first divergence later or
removed it, and the next round started there. In the order found:

1. A load diverged at the first frame: the random generator, the ID
   counters, the partition's cells (the first partition update after a
   load "moved" every object into its cell and looked again: the shroud's
   looker counts doubled), the pathfinder's queue, the AI's attack priority
   sets, trigger areas, energy, the AI groups, the drawables' order: the
   native block's first contents.
2. Fields the retail versions drop (`RETAIL_COMPATIBLE_XFER_SAVE` writes
   the old versions so that the retail game loads the files): the side
   channel.
3. Objects the load creates run their creation code with the neutral team
   (GameLogic::xfer makes each object on the neutral team, under a
   temporary ID): the neutral player got radar, power, cost changes,
   sciences, superweapon timers, supply lists, tunnels. Patched not to run
   while `GameState::isInLoadGame`.
4. Byte stability: team members and upgrades came back reversed (each
   load prepends), maps keyed by pointer or hashed were saved in their
   memory order.
5. The load's own partition update (`gameStatePostProcessLoad` ends with
   `ThePartitionManager->update()`) ran the pending unlooks a frame early
   and processed the contact list again (the frame's collisions applied
   twice).
6. Zero Hour's retaliation mode; the sleepy heap's order (two modules
   waking at the same frame updated in another order); an inactive body's
   die-called flag (a slow death ran again: its random draws); a
   container's occupants' pathfinding cells; horde membership; the path
   timestamp.
7. The partition cells' object order (a weapon's area damage hit its
   victims in another order, and their deaths drew random numbers in
   another order) and the dirty list (36 objects' collision checks lost).
8. The AI teams' production condition scripts (a copy per prototype, with
   its next evaluation frame: after a load all were evaluated at once), a
   dock's next action frame, the pathfinder cells' units (where two share
   a cell the last registered wins), the zones' next calculation (a frame
   that calculates zones processes no path requests).
9. The weapons' delayed damage (a shell's damage some frames after its
   shot: lost), the pathfinder cells' obstacles (overlapping structures:
   the last added wins) and the pinched cells made impassable by history,
   an AI's moving flag (the retail xfer writes `m_isSafePath` twice).
10. The user's input flag (`InGameUI::xfer`: "no, don't save this yet.
    somewhat problematic."): in a campaign's opening cinematic input is
    off, and CommandXlat destroys the client's messages; after a load it
    was on, and `Player::update`'s retaliation message (posted every
    second while the logic's mode differs from the options) reached the
    logic and made an AI group: the next groups' IDs moved.
11. Later saves: the pathfinder's examined-cells counter (the CRC right
    after a load only), the guard machines (their states' load
    post-process entered them again: a new attack, the nemesis taken again
    from the last damage, the weapon's shot count reset; the outer state's
    `AIGuardOuterState onEnter();` declares a function), an AI's blocked
    state and bump speed limit ("Not needed - jba"), an attack machine's
    idle states (the format saves a machine's current state only; the
    pursue state's first-approach flag came back set and aimed a turret at
    a mood target), an occupant a script's border switch had put back in
    the partition, the buildable overrides' and relation maps' order.
12. The ASan tree (the same tests): `Path::xfer` writes an obsolete value
    it never sets (`UnsignedInt obsolete2;`), 4 bytes of the stack in every
    saved path, so two saves of one state differed (the -O2 stack happened
    to hold the same bytes; zeroed natively, `path-obsolete-zero`); the
    headless `GameWindowManagerDummy` answers a missing window with the
    list's head, which `InGameUI` kept as its idle worker button: the
    special power shortcut bar's window, destroyed by the load's reset and
    enabled after it was freed (dropped at the reset under the dummy
    manager, `ingameui-idle-worker-dummy`; Windows `-headless` has the
    same); `AIStateMachine::clear` dropped its goal squad without deleting
    it (a leak after a script's attack-team order, upstream,
    `aistates-clear-goal-squad`); the headless audio manager kept a level's
    customized ambient sounds across a reset, so a load's
    `addAudioEventInfo` found the name taken and dropped the new info (a
    leak; `AudioManagerDummy::reset` now does what Miles' does).
    The squad leak is batch 39's, suppressed and counted for the W3D
    campaign tests until now: its suppression (`w3d_match.lsan.supp`) and
    Generals' expected count are removed.

Not saved and not seen to matter: TurretAI's force-attack bit; another
state machine's idle states (only the attack machine's are carried: a
dozer's idle action state holds a machine never started, which no xfer
saves).

### The Windows format

VC6 under Wine (batch 44's zerohour-build image and scripts), built from
the base commit in a scratch worktree with a diagnostic hook, never
committed: `RTS_SAVE_AT`/`RTS_SAVE_AS` save at a frame, `RTS_DIAG_FROM/TO`
log the CRC each frame and quit after the last, and the CRC word dump on.
`-headless -loadsave FILE` loads a native save. Results:

- Before the headless draw modules wrote the W3D layout, VC6 failed on a
  headless save in GameClient (the module blocks' sizes); native W3D-engine
  saves loaded from the start.
- VC6 loads native saves of both games (`loadGame` 0) and plays on. At
  frames 600 and 601 its CRC words equal the native load's of the same
  save but for the random seed, the partition's shroud words, two
  pathfinder words (the queue), the AI groups (all restored by the native
  block, which VC6 skips) and, in Zero Hour, a dozer's empty weapon slot
  (the native fix).
- VC6's own saves (`-headless`, both games) load natively and play on:
  the words equal VC6's own at the next frames but for the seed and the
  shroud words (VC6's early unlook, fixed natively). Their round trip
  natively differs in the save description and date, the sorted maps, and
  two values not explained: GameStateMap's value 8 (2 bytes) and
  GameClient's size (the headless client
  drops the W3D animation data); a dozer's path value 242 (4 bytes) was
  `Path::xfer`'s uninitialised value (round 12). These saves predate the
  last rounds of fixes.

### Tests

`native_retail_{zh,generals}_saveload` (Tournament Desert, saved at 600,
run to 1200), `_saveload_ai` (Lone Eagle, AI against AI, seed 31337, 2500
to 3000), `_saveload_campaign` (USA mission 1, 600 to 1200): label `retail`,
skipped (77) without the data; each runs the save run, a new process loading
the save, and the save without its native block for 100 frames.

Matrix at the end (x86-64, `-j 4`, 0 skipped): `-O2 --long` 256/256, GCC
ASan 242/242, default 102/102, Clang ASan 242/242; arm64 under qemu-user:
the six tests passed, their CRC files equal to x86-64's.

### Not done, and what is next

- The native W3D engine's round trip differs in client blocks
  (GameClient's animation data, particles, trees, ghost objects); its
  loads and CRCs agree with the headless engine's.
- A VC6 save loaded natively, and a native save loaded by VC6, are checked
  by hand (the hook is scratch, kept as `build/b46-runs/vc6-hook.diff` in
  the batch's worktree only); the two unexplained round-trip values above.
- More setups will likely find more gaps of the same kinds (each new one
  did until the last round).

## Batch 46b: the review fixes for batch 46 (2026-12-11)

Branch `t3/fix-46-reviews` from `t3/native-save-load` (50cd01bc7). Not
pushed. The handoff's record lists the findings and fixes; this one
records how the new ones were found and checked.

### The method

The review's setups (54: early frames, campaign missions, AI against AI of
chosen sides, which the engine now takes as `--ai-factions F0,F1`) and 57
new ones were run with scratch copies of the engine after each round of
fixes, four at a time. In each failing setup:

- The trace (`RTS_SAVELOAD_TRACE=1`) of both saves of a round trip names
  the first unexplained value.
- `RTS_SAVELOAD_TRACE_AT=F` dumps the CRC inputs of frame F in the
  uninterrupted game and after the load; their first difference names the
  object.
- gdb (isolation off, a breakpoint on `GameState::loadGame` counting the
  loads) on the function that wrote it, in both runs, back to the field.

The block's sections were marked in a scratch build so that its own diff
named the section. The sleepy heap was dumped per frame by a scratch hook.
Neither is committed.

### What the new setups found

- **Every campaign mission at frame 2500.**
  - Generals GLA 2: a command center that changed sides got a second
    superweapon timer. `SpecialPowerModule::loadPostProcess` adds one
    beside those `InGameUI::xfer` put back.
  - The pathfinder's active area (`m_logicalExtent`) is set by the path
    queue only. Until the queue's next run after a load,
    `checkForAdjust` saw it empty: a worker's dock destination was
    adjusted elsewhere, and the cells it examined entered the CRC.
  - Generals USA 3: a tree stump made in the saved frame was put in its
    partition cells by the load's own partition update, a frame early, and
    its last cell set. The block now restores the saved last cell of each
    dirty object and takes one that no saved cell holds back out.
- **Also in these rounds** (the handoff names the patches): an
  airfield's parking info, built lazily, was built at the load; the
  challenge's "nomap" map name was emptied by the load and its slots came
  back accepted; a jet's takeoff lift came back as the pool gave it.
- **AI against AI of chosen generals, 12000 and 18000.**
  - A Red Guard's AI capture: `AIAttackMoveToState::m_commandSrc` is never
    initialised or saved. After a load the attack's end took a player's
    command source and the special ability stopped. Traced with a per-frame
    dump of the sleepy heap.
  - Zero Hour Nuke against Toxin, Infantry against Air Force (frames 12196
    and 12163): a unit's path request asked to adjust its goal after the
    load and not before. `AIFollowPathState::onEnter` calls
    `AIInternalMoveToState::onEnter`, which requests the path, before it
    sets the state's adjust flag for the leg. The request took the flag
    the state's previous entry had left, and a load rebuilds an idle state
    as constructed. The block now carries every AI machine's idle move
    states' `AIInternalMoveToState` fields (version 2).
  - Generals America against America (frame 12042): the generic script
    "USA Alert Tank0" ran at 12041 in the uninterrupted game only. A team
    prototype evaluates its own copies of its generic scripts for all its
    teams, and their conditions' caches (`m_customData`: a cached false
    stands until objects are added or removed) were not in any block.
    `team-generic-scripts` carries them.
- **Generals GLA 1's round trip.** A drawable's previous tint status was 2
  with the tint status 0 (the tint ended in the saved frame). Upstream's
  load zeroes it by design, and the check now recognises it by its place
  in the drawable's layout.
- **Not engine gaps.**
  - A save path longer than `_MAX_PATH` (260, as on Windows) fails to open
    (`saveGame` returns 3). The wide test runs each setup in a numbered
    folder.

### Checks

- The final engine passes all 111 setups (both games, saved at frames
  1 to 18000) and the four matrices (the handoff has the counts).
- Version 1 saves of batch 46's engine load in the new one with every CRC
  equal (above).
- The revert sweep is in the handoff.

### Not done

In the handoff's record: the sweep's survivors, the VC6 check not run
again for version 2, and SpectreGunship version 1.

## Batch 46c: the review fixes for batch 46b (2026-12-11)

Branch `t3/fix-46b-reviews` from `t3/fix-46-reviews` (bee0d28fb). Not
pushed. The handoff's record lists the findings and fixes; this one
records how the new ones were found and checked.

### The method

- **The review's setups** (156 fresh ones: other maps, seeds and
  generals, every campaign mission at five frames) and ten more at the
  frames where its causes showed, run four to six at a time with scratch
  copies of the engine after each round of fixes.
- **Scripted scenarios.** The reviewer's scratch driver is now
  `Tests/Native/Headless/save_load_script.cpp` (`--saveload-script`):
  actions at frames (objects made, orders, powers, damage, formations),
  run as if within the logic update. Actions at or after the save run in
  every game that reaches them, the loaded ones too (a formation made
  after the load). 435 runs over both games.
- **Phase 3 of the check.** A second save on the way in the main menu's
  loaded game (which the uninterrupted game did not make: a save must
  change nothing), its round trip, and its load run to the end
  (`--second-save-after N`). The second round trip found the ScoreKeeper
  gap below, and the review's stinger soldier.
- **Damaged blocks.** The review's 99 kinds (version bytes, flips with
  and without a valid checksum, sizes, cuts, the block moved or repeated)
  on a version 3 save of each game and a version 2 save of Zero Hour, each
  loaded in a new process (297 loads).
- Traces as in 46b (`RTS_SAVELOAD_TRACE`, `RTS_SAVELOAD_TRACE_AT`), and
  scratch engines with `fprintf` in the build tree's shadow copies (a
  `cmake .` regenerates the shadows afterwards).

### What else was found

- **Lone Eagle 18500 (Zero Hour).** A quad cannon guarding a tunnel picked
  another target after the load: `TunnelTracker`'s nemesis and its age
  were not saved.
- **The training maps at 1300.** The transport's passengers, off the map
  with no last cell, were put in the partition by a border script; the
  load left them out (the shroud differed at 1321 and 1393). Version 3
  records whether each object was in the partition.
- **Silent River 7000, second save at 7400.** A turret's victim's team
  when the attack began (`TurretAI::m_victimInitialTeam`): its load
  post-process took the victim's team at the load, so a Gatling tank whose
  victim had changed teams kept aiming. The team goes through the side
  channel as an ID, found in the block's post-process. A team since
  deleted is saved as none: the turret keeps the dangling pointer and only
  compares it. Five setups failed their round trip on that before; the
  cause was a deleted team's ID, not the order of the blocks (the teams
  load before the objects).
- **The Generals training map's second round trip.** A score count's
  template: the map's override of a template and its base share the name,
  and the load gave both entries the base (one count lost).
- **A failed load's cleanup crashed** in `GameLogic::eraseSleepyUpdate(-1)`
  (the review's finding 13): `UpdateModule::xfer` sets each loaded
  module's heap index to -1 while it is still in the heap, and the heap's
  indices are only remade in GameLogic's load post-process. The destroy
  list now takes the index from the heap's array when it does not point at
  the module.
- **Zero Hour's USA campaign mission at 900 (first seen on arm64; the
  same on x86-64 and with 46b's engine).** A GLA rebel riding in a vehicle
  with turn animations was redeployed at 909 after a load only.
  `AnimationSteeringUpdate` saved neither the turn animation in progress
  nor its next transition frame. The load restarted the vehicle as going
  straight while its drawable kept the turn flags, and the vehicle's
  container (`OpenContain::monitorConditionChanges` compares the
  drawable's flags with the saved ones) saw a change and redeployed its
  rider. Found with a breakpoint at that comparison, printing both flag
  sets in every timeline. The campaign test
  (`native_retail_zh_saveload_campaign`, saving at 600) reaches it through
  this batch's second save, which falls at 900. 46b's engine has the gap
  too (a plain save at 900 diverges at 910); its tests did not reach it.

### Not engine gaps

- The reviewer's `buildhit` scenario damaged a scaffold of one health: a
  dozer only starts building at about frame 145. Retimed.
- Spectre gunships are Zero Hour only; the Generals scenarios leave them
  out.

### Checks

In the handoff's record: the setups and scenarios on the final engine,
the revert sweep, v1 and v2 saves, the damaged loads, the matrices,
arm64 and the Windows text.

## Batch 46d: save and load follow-ups from the batch 46c reviews (2026-12-11)

Branch `t3/saveload-followups` from `port/64bit-review-fixes` (891eb7684).
Not pushed. The handoff's record lists the items and fixes; this one
records how they were reproduced.

### The method

- **46c's engine first.** Each item was run on copies of 46c's two
  headless engines before any fix, then on scratch engines after each
  round. A sweep around a reported frame found the window where an item
  shows: the MOAB fails only while the bomb falls (210 to 270), and the
  victim team only in the frame between the team's change and the
  attacker's next update.
- **Revert mutants** (`build/b46d-runs/mut.py`): a fix reverted in the
  tree's shadow copy and relinked object-first, run on the reproduction.
  That is how Manic Aggression's divergence was found not to be the victim
  team: reverting that fix still passed it.
- **Instrumented engines.** `fprintf` and `backtrace` in a shadow copy:
  - Manic Aggression: a mine damaged itself (14.5, `MinefieldBehavior::
    detonateOnce` from `onCollide`) in the first frame after the load only,
    which led to the detonator list the load cleared.
  - The victim team: `AIAttackState::update`'s team check printed in each
    timeline showed the plain attack ending in the same frame by another
    path, so the scenario uses a force attack.
  - The bomb truck: `getVelocityMagnitude` called from the client's bind
    of the drawable during the load (`calcPhysicsXformWheels`), a cache
    fill and not a logic change.
- **Code paths to no current state.** A sweep of 399 Zero Hour setups and
  scenarios with the heal instrumented never reached it. Reading where a
  machine is cleared without a new state found
  `AIUpdateInterface::joinTeam`; the driver's `jointeam` calls it.
- **New driver options.** `--third-ai FACTION` (a third player, so one
  can be eliminated while the game goes on), script ref `all:WHO`, and
  actions `forceattack` and `jointeam`.

### Not engine gaps

- Fable's Manic Aggression reproduction for the victim team was the
  minefield gap (item 12).
- The Elite start level never runs during a load in the retail data
  (item 10).
- The bomb truck's `m_velMag` after the load is a cache fill (item 7).

### Also found by the checks

- **The damaged loads under UBSan** (the Clang ASan tree, 286 loads): a
  saved override depth in 46c's ScoreKeeper patch counted down with
  `depth-- > 0` overflowed at INT_MIN; fixed with item 8.
- **The doors assertion in a debug tree** (a paradrop's door delay found
  with an instrumented release engine first, frames 71 to 86): the
  in-game loads that replace a game inside the delay assert too, so the
  allowance covers GameState's load as well as `clearGameData`.

### Checks

In the handoff's record: the revert sweep, older saves, the damaged loads,
the matrices, arm64 and the Windows text.

## Batch 46e: the last save and load items from the batch 46d reviews (2026-12-11)

Branch `t3/saveload-46e` from `port/64bit-review-fixes` (b0316c021). Not
pushed. The handoff's record lists the items and fixes; this one records how
they were reproduced.

### The method

- **Revert mutants first** (`build/b46e-runs/mut.py`): for each item, the
  tip's code for the one file was compiled into a scratch engine linked
  object-first, and each candidate scenario ran on it and on the fixed
  engine. A scenario was kept only if it failed on the mutant.
- **The guard's window.** While the guarded object keeps moving, both
  timelines see it move at every scan, so a lost position does not show.
  A sweep of 120 saves (a short move of the tank, then saves from 120 to 405)
  found the window: the guards' last walk back, after the tank stops.
- **The minefield's boundary.** The driver's `minefill N` adds N synthetic
  detonator entries (object IDs from 0x40000000, positions far off the map),
  so the 65,535 / 65,536 boundary is reached in one frame. A small script
  (`build/b46e-runs/minecount.py`) rewrote the count in version 5 saves to
  0, 65,535, 65,537, the side channel's size, INT_MAX and 0xFFFFFFFF; each
  load in a new process was refused cleanly.
- **The last cells.** Lone Eagle with `--third-ai` and two AIs destroyed at
  frame 60 fills the map with flying debris. Sweeping the second save's
  frame (`--second-save-after`) found the frames where a non-dirty piece
  of debris crosses a cell boundary between the load and the second save.
- **Debug-tree assertions by module.** The crash handler reads
  `GameLogic::m_curUpdateModule` (an explicit instantiation names the
  private member) to tell which update raised an assertion. Each allowance
  added in this batch checks that module, so the same message from anywhere
  else still fails.
- **Which launcher.** A scratch engine whose `ProjectileLaunchPos` assertion
  also printed the launcher's template, ID, frame and model condition named
  `GLAInfantryAngryMobMolotov02`; the retail INI (read from `INI.big` with a
  small BIG reader) names only a SECONDARY fire-FX bone for it.

### Not engine gaps (found by the scenario lists in the GCC ASan tree)

- "State machine has no current state" after `joinTeam` (the jointeam
  scenarios), Generals' "hmm, bailed from moveto state early" (the Artillery
  Barrage's delivery AI going idle), Zero Hour's "getInterfaceMask bad for
  MODULE_DIE (LeafletDropBehavior)" (EMPUpdate.h declares a die interface
  but keeps UpdateModule's mask), "ProjectileLaunchPos 0 0 not found!" for
  the mob's Molotov thrower (both games), and Generals' "checkfortransitionsnum
  is > 20" within a tunnel guard order to rebels walking into their tunnel
  (a backtrace put it inside the driver's `guardtn` call; Zero Hour's
  machine does not loop there). All are upstream code or retail data, in any
  game, saved or not. A Windows debug build asserts the same.

### Checks

In the handoff's record: the revert sweep, older saves, the crafted counts,
the matrices, the scenario lists in a debug tree, arm64 and the Windows text.

## Batch 46f: the guard mode, from the batch 46e review (2026-12-12)

Branch `t3/saveload-46f` from `t3/saveload-46e` (ae7a80cf7). Not pushed.
The handoff's record lists the fix and its checks; this one records how the
scenarios were found.

### The method

- **One reverted engine, many candidates.** `build/b46f-runs/mut.py` built a
  scratch engine per game with both new shadow patches undone (the shadow
  copies' new text swapped back for the old), linked object-first. Candidate
  families (`gencand*.py`) ran at six to eleven save frames each on it and on
  the fixed engine. A family was kept only where the reverted engine failed.
- **Air only shows at once.** A guard of flying units only that comes back
  normal attacks the tanks or infantry going by, so nearly every save frame
  diverged.
- **No pursuit needs an enemy that leaves.** The guard machine pursues (its
  outer state) only when the enemy it fights leaves the guard radius alive.
  Enemies that attack-moved stopped to fight, and slow ones died inside the
  radius. A setup compared under `guard` and `guardnp` gave identical CRCs,
  so the mode never mattered there. Enemies on a plain move order across the
  guard area, against guards too weak to kill them (Rangers against
  BattleMasters, Crusaders against Humvees), made the mode matter.
- **The AI's copy cannot show.** `AIUpdateInterface::m_guardMode` is read
  only when a guard state is entered, and only the guard orders enter one,
  right after setting it. Its revert survives every scenario.
- **Older saves** came from a scratch engine with `kBlockVersion` 5 and the
  patches undone (batch 46e's save code), loaded in a new process by it and
  by the new engine.
- **A crafted mode** (7) came from a scratch engine whose
  `rtsNativeXferGuardMode` wrote 7 on save.

### Not engine gaps

- Fable's debug-tree runs outside the lists: a third AI of China or America
  raises retail assertions (`UI_AllCheerSound` player restrictions, a second
  `ChinaCommandCenter` name), and campaign runs end with a LeakSanitizer
  report from `WeaponStore::newOverride` (a map.ini weapon `Override` parsed
  into a copy nothing registers). Both are upstream and are recorded in the
  handoff's open items.

## Batch 47: the ten replays that mismatched natively before the VC6 build (2026-12-12)

*Under Wine (see the note at batch 44): on real Windows nothing parts, and since
batch 54 natively neither.*

Branch `t3/vc6-desync-leads` from `port/64bit-review-fixes` (f8d629e0f). Not
pushed. The task: for each of the ten Windows replays whose native first
mismatch came before the VC6 build's own (batch 44's table), find the
expression VC6 evaluates differently, fix it natively, and audit the
remaining sites of the same kinds with a script.

### Result

Every replay's native first mismatch now equals the VC6 build's, and the
native CRCs equal the VC6 build's at every check up to it. Logic frames, as
`native_headless_engine` reports them (the baselines hold these plus two):

| Replay | VC6 under Wine | Native before | Native now | Moved by |
| --- | --- | --- | --- | --- |
| ZH !Golden Replay #1 | 9724 | 8334 | 9724 | D3DX's SSE order, the Bezier iterator and the flight path's lengths |
| ZH 00-31-22 Derky | 8310 | 6710 | 8310 | ToppleUpdate's crusher speed (7010), the jet takeoff's runway distance (8210), maintainCurrentPositionWings' fpatan and fcos/fsin (8310) |
| ZH 05-01-50 amoor | 6210 | 6010 | 6210 | ToppleUpdate's crusher speed (6210; the CRC there then differed), the projectile's victim tracking and the terrain-aligned x axis (CRC equal) |
| ZH 12-11-35 babai | 4810 | 3210 | 4810 | PhysicsBehavior's z-first sums (4210), D3DX / Bezier / flight path (4810) |
| ZH 15-07-24 Emkill | 4210 | 4010 | 4210 | D3DX / Bezier / flight path |
| Generals 10-54-36 | 7510 | 4910 | 7510 | the round with the bridge plane and the topple speed (the Dragon tank's flame direction, 1 ulp off at 4846, came from earlier state: its launch math matches VC6) |
| Generals 15-00-59 AKAKIY | 5310 | 4910 | 5310 | Bridge::getBridgeHeight's plane D (a Technical's height on a bridge) |
| Generals 20_17_41 | 6431 | 2628 | 6431 | the round of z-first sums the reworked audit found (PartitionManager's 3D distances, AIStates' missile lead, the projectile directions, Dock / Dozer, NeutronMissile) |
| Generals 20-49-07 | 3630 | 2126 | 3630 | the transforms and Matrix3D::mul / postMul, PhysicsBehavior's z-first sums (a Missile Defender missile and debris), Locomotor's projectile distance (CSE) |
| Generals 20_51_02 | 2830 | 2030 | 2830 | SlowDeathBehavior::calcRandomForce's rotations (fsin / fcos unrounded) |

The other six (00-03-45, Nic, Kana, Supremac, 366648, CW_050307) were
already equal to the VC6 build and still are.

### The method

- **Per-frame dumps of both builds.** The VC6 dump build of batch 44
  (`build/b47-vc6`, preset `vc6`, `-DRTS_DEBUG_CRC_WORD_DUMP=ON`, under Wine)
  and the native engine dumped every frame of a window
  (`RTS_CRC_DUMP_EVERY_FRAME`, `RTS_CRC_DUMP_FROM`); a script named the first
  differing word and its object. A scratch diagnostic (not committed) added
  six physics words per object (velocity, acceleration) to both builds'
  dumps, since the logic CRC does not cover them and a velocity 2 ulps off
  shows in the position only frames later. VC6 rebuilds of one unit take
  about 8 s.
- **gdb on the native engine** at the first differing frame gave the inputs
  of the expression; the VC6 objects' disassembly (`llvm-objdump` on the
  `.obj`) gave its evaluation order. Where the disassembly alone did not
  settle it (the topple speed), a C program with real x87 instructions
  (`fldcw` to 24-bit precision, inline `fsin` / `fcos` / `fsqrt`) reproduced
  VC6's evaluation, and ulp perturbations of each input found which input
  VC6 had differently.
- **The scripted audit** (`Tests/Native/tools/vc6_x87_audit.py`, a symbolic x87
  stack over every VC6 object of both games and Core's libraries) lists each
  3-term (or longer) sum with the order VC6 evaluates it in, each use of an
  unrounded `fsin` / `fcos` / `fpatan` result (the inline instructions and
  the out-of-line `Sin` / `Cos`, which return `fcos`'s register unrounded)
  in further arithmetic, and each multiplication by a reciprocal constant
  where the text divides. Counts: sums in 99 (ZH), 87 (Generals) and 74
  (Core) functions; unrounded uses in 71, 76 and 7 functions; reciprocal
  products in 171 and 166 functions. A gdb run of all 16 replays (to their
  VC6 mismatches) with a breakpoint on every flagged function listed the 243
  flagged functions they reach.
- **Sites the script misses**: loads through stack copies across a branch
  merge (ToppleUpdate::onCollide's `vel.length()`), and a sum that reuses
  stored squares of another expression (Locomotor's projectile distance
  reuses the 2D distance's `dx*dx` and `dy*dy`). Its stack tracking runs
  linearly through the function, so an offset can drift across blocks.

### The causes (each a native shadow, both games where both have the code)

- **Sum order (VC6 reassociates or inlines another order):** `length()`,
  `Length2`, `normalize()` / `Normalize()` and squared distances summed z
  first or x last: the topple speed, the jet takeoff's distance, the
  terrain-aligned x axis (`makeAlignToNormalMatrix`), the bridge plane's D
  (`PlaneClass::Set` inlined), the projectile flight path's length and
  direction, the victim-tracking adjust (and its `normalize()`, whose length
  is the same sum, computed once), PartitionManager's 3D distances,
  PhysicsBehavior's velocity magnitude, forward speed and collision distance,
  AIStates' missile lead, MissileAIUpdate's fire direction, Dock / Dozer
  offsets, NeutronMissile's blast distance, the Bezier segment's
  approximate length, Thing's bone and point transforms. `Matrix3D::mul` and
  `postMul`: the build compiles one copy of each (COMDAT), and every caller
  gets its row orders.
- **D3DX (not a shadow):** the VC6 build links D3DX8's `D3DXVec4Transform`.
  The library picks its code at the first call (`D3DXCpuOptimizations`):
  3DNow, else SSE2, else SSE, else the x87. The first three compute
  `(x*row0 + y*row1) + (z*row2 + w*row3)` per lane; the x87 fallback sums in
  sequence, `((x*row0 + y*row1) + z*row2) + w*row3` (a CPU without any of
  them, or the registry value `DisableD3DXPSGP` = 1). VC6 inlines
  `D3DXVec4Dot` as `((w*w' + z*z') + y*y') + x*x'`.
  `Utility/d3dx8math_compat.h` and the D3D8 shim's
  `d3dx8math.h` now evaluate them so (only the Bezier code uses them).
  BezFwdIterator::start's differences are VC6's order too (`a*d3` once).
- **Unrounded transcendental:** SlowDeathBehavior's random force (out-of-line
  `Rotate_Z` / `Rotate_Y` copies with `fsin` / `fcos` unrounded),
  maintainCurrentPositionWings (the aim angle is `fpatan` plus `aimDir`,
  rounded once; the aim point multiplies `Cos`'s and `Sin`'s unrounded
  results).
- **Reciprocal:** `PATHFIND_CELL_SIZE_F` (upstream's macro for VC6's
  `x * 0.1f`) divides as VC6 through `VC6ConstDivisor`.

### Past the VC6 build's own mismatch

A scratch copy of the VC6 build (not committed: `Recorder.cpp` in both games
skips `setGamePaused` at a mismatch when `RTS_REPLAY_CONTINUE` is set) played
every replay to its end under Wine, and its CRC at every check was compared
with the native engine's (which plays on past a mismatch already). The
native engine equals the VC6 build well past the frame where both leave the
recording, so these are the next leads (logic frames):

| Replay | Both leave the recording | Native first differs from VC6 | Checks differing / total |
| --- | --- | --- | --- |
| ZH !Golden Replay #1 | 9724 | 14426 | 1623 / 1766 |
| ZH 00-03-45 | 3810 | 4310 | 166 / 208 |
| ZH 00-31-22 Derky | 8310 | 17010 | 251 / 554 |
| ZH 00-41-30 Nic | 3310 | 8110 | 290 / 370 |
| ZH 05-01-50 amoor | 6210 | 7210 | 126 / 197 |
| ZH 11-25-57 Kana | 110 | none (equal to the end, 7810) | 0 / 78 |
| ZH 12-11-35 babai | 4810 | 6610 | 926 / 991 |
| ZH 15-07-24 Emkill | 4210 | 6610 | 790 / 855 |
| ZH 18-13-02 Supremac | 4510 | 10210 | 259 / 360 |
| ZH 366648 | 3611 | 10310 | 3 / 134 |
| Generals 10-54-36 | 7510 | 7910 | 369 / 566 |
| Generals 15-00-59 AKAKIY | 5310 | 7510 | 109 / 183 |
| Generals 20_17_41 | 6431 | 8830 | 265 / 352 |
| Generals 20-49-07 | 3630 | 8331 | 281 / 363 |
| Generals 20_51_02 | 2830 | 17229 | 19 / 256 |
| Generals CW_050307 | 5610 | 9610 | 30 / 616 |

Where few checks differ (366648, CW_050307, 20_51_02) the two builds
differ for a while and then agree again: a short-lived object (a projectile
or debris) carried the difference and died. Each of these frames is a
desync the same way as the ten fixed here (the recording itself has already
diverged, but the simulation is still deterministic), so the per-frame dump
method above applies to them unchanged.

### Not fixed (recorded)

- Reached flagged functions without a shadow remain (for example
  GarrisonContain::exitObjectViaDoor, PartitionManager::tryPosition,
  OpenContain::scatterToNearbyPosition, ParkingPlaceBehavior::reserveSpace,
  rectToFourPoints, PhysicsBehavior::handleBounce and setAngles: `Cos(a) *
  r` and the like, unrounded in VC6). The replays reach them with results
  equal to VC6's up to every VC6 mismatch, so none is pinned by a replay;
  they are the first candidates when a later replay or match diverges.
- `Locomotor::rotateObjAroundLocoPivot` (both games): VC6 inlines its
  `Matrix3D::mul` with rows 0 and 1 summed `(z + y) + x`, not as the one
  compiled `mul` that `matrix3d-mul-vc6` follows. No patch is needed: the
  left matrix is a rotation about z, so one of the three products is times
  zero and every order gives the same bits (batch 47b: VC6's code and the
  native text agree on 40000 random inputs; the site
  `locomotor-rotate-pivot` pins it).
- Batch 47 missed `distCalcProc_BoundaryAndBoundary_3D` (PartitionManager.cpp,
  both games; z first in VC6), the distance of
  `FROM_BOUNDINGSPHERE_3D`: weapon ranges and radius damage among others.
  Batch 47b patched it (`partition-boundary3d-zyx`).

### Checks

- `native_shadow_vc6_sites`: a site for every batch 47 patch (ZH's second
  `dumbprojectile-dir-zyx` occurrence too) and direct sites for the two D3DX
  functions; reverting `topple-speed-zyx` in the shadow, or the D3DX dot
  product's order, fails it.
- Matrices on x86-64: -O2 with `--long` 260/260 (the scenario lists 1117 s
  and 692 s), GCC ASan 242/242, default 102/102, Clang ASan 242/242, 0
  skips. The scenario lists in the GCC ASan debug tree: Zero Hour 282/282, Generals 216/216.
- arm64 (cross-built `linux-arm64-release`, qemu-user): per-frame CRCs
  (`RTS_REPLAY_CRC_EVERY_FRAME=1`) of all 16 Windows replays and the two
  flatten replays are identical to x86-64's, both through each replay's
  first mismatch (91737 lines) and to each replay's end with
  `--continue-after-mismatch` (815519 lines).
- Windows text (`windows_epp_hash.py`, base da0d31d68, b23-mingw and
  b14-mingw-rel): 2035 units each, 0 differ.

## Batch 47b: the review fixes for batches 46f and 47 (2026-12-12)

From the reviews of both batches: what the batch 47 patches rest on, and what
would notice if one were lost.

### VC6's own code as the reference

Batch 47's patches follow a reading of VC6's asm, and the pins of
`native_shadow_vc6_sites` are the shadow's own output. Both are now checked
against VC6's machine code: `Tests/Native/Reference/vc6_exec/vc6_exec.py`
(a small COFF loader) cuts a function out of the VC6 objects with the
constants and functions it needs, and `slice.c` (32-bit, `gcc -m32`) runs the
instructions between two offsets on the CPU's x87 at the game's precision
(control word 0x007f), the inputs placed where the function has them by then.
No Wine and no rebuilt function: the bytes are the ones the VC6 executable is
linked from. A hash of each function's code guards the offsets.

All 84 site and game pairs agree bit for bit, on the pinned inputs and
on 5000 random inputs each (`shadow_vc6_sites.py ... --random 5000`): the 29
patches of batch 47, the new one below, batch 44's sites (all but
`trig-crt-asin`, which is the C runtime's) and D3DX's SSE2 and SSE
`D3DXVec4Transform`. Its 3DNow one needs a CPU that has it and was only read.
VC6 does not compute one result the test pins: `calcFlightPath` drops the
normalized z.

Two test inputs were wrong, not the patches: the aim angle's constant
(2.7488935 instead of the game's `PI - PI/8` as floats, one ulp up), and the
Bezier lengths' inputs, which no four points have.

### What the sites test missed

Its inputs told the shadow from the original only, so an order that is
neither passed (9 of 60 one-row mutants of `Matrix3D::mul`, `postMul` and
Thing's transforms; `D3DXVec4Dot` with x and y swapped). The test now builds
every other order of each sum in a site's text itself (each term of a
three-term sum added last, D3DX's 14 other orders of four terms) and demands
that the pinned inputs tell each of them from the shadow's. That found more
sites with a blind order than the review had (the production exit, the
missile lead, `align-normal-x`, `bezfwd-start`, the Bezier lengths, the
projectile distance, the collision distance). New inputs cover all; no
mutant turned out to be equivalent. `postMul`'s last element was not compiled
into the probe at all (one line short); it is now.

### A patch batch 47 missed

`distCalcProc_BoundaryAndBoundary_3D` (PartitionManager.cpp, both games) is
the distance of `FROM_BOUNDINGSPHERE_3D`: attack and damage ranges, EMP,
neutron blasts, mines and more, so it is game logic. VC6 sums z first.
Patched as `partition-boundary3d-zyx`, with a site and executed VC6 code
behind it. It changes no CRC of the 16 replays.

### The replays' CRCs, every check, to the end

`retail_windows_replays_{zh,generals}_checks.txt` pin the CRC computed at
every check of each Windows replay, past the first mismatch too
(`retail_check_pins.sh` judges; 5513 checks in Zero Hour, 2336 in Generals).
Each line says what it is worth:

- `vc6`: the VC6 build of this source computes the same CRC there (1079 and
  1263 lines). Every check up to and including each replay's first mismatch
  is one.
- `native VC6CRC`: VC6 computes another CRC; the line only pins what native
  computes (4434 and 1073 lines).

The VC6 values come from a VC6 build that plays on past a mismatch (below),
built anew and run twice; its CRCs equal batch 47's scratch build's at every
check of all 16 replays. The native values are the same in GCC -O2, GCC -O0,
Clang -O2 and arm64 (GCC -O2, under qemu-user): all 7849 in each.

Reverting one patch at a time and playing all 16 replays to their ends:
18 of batch 47's 29 patches now fail a replay test, 12 of them at a check up to
a first mismatch (where the value is VC6's). Before, the 11 that move a
first mismatch failed one; `align-normal-x-zyx` changes the CRC at amoor's
mismatch without moving it.

| Reverted | Replays that fail | At or before the first mismatch |
| --- | --- | --- |
| `d3dx-transform` | 14 | 4 |
| `physics-collide-dist-zyx` | 16 | 3 |
| `locomotor-projectile-dist-zxy` | 14 | 3 |
| `topple-speed-zyx` | 8 | 3 |
| `missile-fire-dir-zyx` | 16 | 2 |
| `physics-velmag-zyx` | 15 | 2 |
| `slowdeath-random-force-rotate` | 15 | 2 |
| `aistates-missile-lead-zyx` | 14 | 2 |
| `matrix3d-mul-vc6` | 7 | 2 |
| `bridge-height-plane-x-last` | 4 | 2 |
| `align-normal-x-zyx` | 11 | 1 |
| `locomotor-maintain-wings-atan-unrounded` | 11 | 1 |
| `jet-takeoff-dist-zyx` | 7 | 1 |
| `bezfwd-start-vc6` | 14 | 0 |
| `dumbprojectile-dir-zyx` | 14 | 0 |
| `dumbprojectile-flightpath-yzx` | 14 | 0 |
| `matrix3d-postmul-vc6` | 11 | 0 |
| `locomotor-maintain-wings-trig-unrounded` | 10 | 0 |
| `neutron-blast-dist-yzx` | 1 | 0 |

No replay holds the other 11 patches, the new one and `D3DXVec4Dot`:
`bezier-approx-length-x-last`, `d3dx-dot`, `dock-approach-dir-zyx`,
`dozer-repair-dir-zyx`, `dumbprojectile-victim-moved-zyx`,
`dumbprojectile-victim-normalize-cse`, `partition-boundary3d-zyx`,
`partition-center3d-zyx`, `partition-sqrdist3d-zyx`,
`pathfind-cell-size-recip`, `physics-forward3d-zyx`, `thing-bone-world-pos`,
`thing-transform-point`.
For those the evidence is VC6's executed code and the sites test. (The
review counted 17 and 12: it compared where native and VC6 first part, and
`neutron-blast-dist-yzx` shows only later, at frame 49510 of Emkill.)

### How the VC6 build that plays on is made

Not committed, because it would change Windows text; from a worktree:

1. Copy both games' `Code/GameEngine/Source/Common/Recorder.cpp` and change,
   after the "Pause the game on mismatch" comment, the condition to
   `if (getenv("RTS_REPLAY_CONTINUE") == 0 && TheWindowManager->winGetFocus()
   == nullptr)`. The whole block must go: it also sets the flag that makes the
   headless loop stop.
2. Build preset `vc6` in the zerohour-build image with
   `-DRTS_DEBUG_CRC_WORD_DUMP=ON -DRTS_BUILD_GENERALS=ON`, the two copies
   bind-mounted (read-only) over the originals.
3. Under Wine, per replay: `RTS_REPLAY_CONTINUE=1 RTS_REPLAY_CRC_LOG=1`,
   `-headless -replay NAME.rep`.
4. `Tests/Native/tools/replay_check_pins.py NATIVE_LOGS VC6_LOGS REPLAYS`
   writes the pins from both builds' logs.

### A guard mode that is none

`onDoGuardPosition` and `onDoGuardObject` cast the command's argument to a
guard mode unchecked, and the engine plays any value but the two special ones
as a normal guard. `rtsNativeXferGuardMode` refused such a value when saving
too, so one bad command (another client's, a replay's) made every later native
save fail. Saving now writes it as a normal guard, which is how it plays, and
leaves the game's value alone; loading still refuses a bad value. Shared code
is untouched. Tests: `native_guard_mode_xfer` (both games) and the scenarios
`sc-zh-badmode-200` and `sc-gen-badmode-200`, which fail with the old code.

### Also

- `VC6Expr.h`: `mulRows` removed (nothing used it); `VC6ConstDivisor` divides
  a float only. Its integer, unsigned and `/=` forms had no use and no pin;
  such a use now does not compile.
- `D3DXVec4Transform`'s dispatch in D3DX8 described as it is (batch 47's
  record above and the two headers).

### Checks

- x86-64 on the final code: -O2 with `--long` 262/262, Clang ASan 244/244,
  default without `--long` 103/103, 0 skips.
- All 7849 check pins in GCC -O2 (the test), GCC -O0, Clang -O2 and arm64
  (cross-built, qemu-user). On arm64 also `native_shadow_vc6_sites` and
  `native_guard_mode_xfer` of both games.
- Order mutants of the shadow: 0 of the 60 one-row mutants of the
  three-term sums pass `native_shadow_vc6_sites` (9 did), nor does
  `D3DXVec4Dot` with x and y swapped.
- `VC6Expr.h`: an integer, unsigned, double or `/=` use of
  `VC6ConstDivisor` does not compile.
- Windows text (`windows_epp_hash.py`, base da0d31d68, b23-mingw and
  b14-mingw-rel): 2035 units each, 0 differ.
