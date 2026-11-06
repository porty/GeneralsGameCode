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
renderer, the W3D/Win32 devices or WinMain, none by engine code (batch 11).
With the device layer the whole engine links (`native_engine_link_check`) and
`native_headless_engine` runs the production `GameEngine::init`.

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
per-step "linked" entries for steps 1-18 refer to the startup slices
(`native_headless_main`), which remain as tests.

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
`headless::GameClient` (null Display, TerrainVisual, Keyboard, InGameUI and
SnowManager; the engine's GameWindowManagerDummy, FontLibraryDummy,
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

Result (GCC release options, GCC and Clang ASan+UBSan): all **46**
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
