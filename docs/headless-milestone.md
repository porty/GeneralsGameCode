# Headless native Zero Hour startup milestone

Goal: a native (Linux/macOS, 64-bit) process that runs the production Zero Hour
startup sequence headless, using production subsystem code, as far as the
ported closure allows. Probes and inventories are not progress unless a linked,
tested target grows.

Measure: `native_engine_link_diagnostic` (GameEngine.cpp + GameLogic.cpp
objects plus the ported slices, `build/linux-amd64-check`, release options),
unique unresolved symbols. 608 at batch 3
([delta](probes/native-strings-symbol-delta.md)), 594 after batch 4, 593
after batch 5 (see below for why it is not lower), **575** after batch 7.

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
| 6 | `GameMain`: `TheFramePacer`, `CreateGameEngine` | GameMain.cpp, FramePacer.cpp, a native GameEngine subclass | TheFramePacer linked (TheNetwork null); engine object open |
| 7 | `TheSubsystemList`, `InitRandom` | SubsystemInterface.cpp, RandomValue.cpp | linked |
| 8 | `TheFileSystem = createFileSystem()` | FileSystem.cpp | linked |
| 9 | `TheNameKeyGenerator` | NameKeyGenerator.cpp | linked |
| 10 | `TheCommandList` | MessageStream.cpp | linked (no messages: GameMessage needs ThePlayerList) |
| 11 | `XferCRC` | Xfer.cpp, XferCRC.cpp | linked; UpgradeCenter and GameState map paths are unported owners |
| 12 | `TheLocalFileSystem` | LocalFileSystem.cpp, LocalFile.cpp, StdLocalFileSystem.cpp, StdLocalFile.cpp | linked |
| 13 | `TheArchiveFileSystem` (after 12) | ArchiveFileSystem.cpp, ArchiveFile.cpp, BIGFileSystem.cpp, RAMFile.cpp, StreamingArchiveFile.cpp, registry.cpp | linked |
| 14 | GlobalData INI (`Data\INI\Default\GameData`, `Data\INI\GameData`) | INI.cpp, INIGameData.cpp, GlobalData.cpp | linked, into the INI CRC |
| 15 | `parseCommandLineForEngineInit`, `loadMods`, `GameLODManager` | CommandLine.cpp, BIGFileSystem.cpp, GameLOD.cpp | linked |
| 16 | Water/Weather INI, GameText, Science, Multiplayer, Terrain, Roads, GlobalLanguage | INIWater, Water, Snow, GameText, LanguageFilter, Science, GlobalLanguage | linked except Multiplayer, Terrain, Roads (skipped) |
| 17 | Audio (headless dummy), FunctionLexicon, ModuleFactory, MessageStream | GameAudio.cpp + a non-Miles dummy | open |
| 18 | Templates and stores (Rank..ThingFactory, Upgrade) | GameLogic/Common | open |
| 19 | GameClient (headless), AI, GameLogic, teams, players, recorder, radar dummy | GameClient/GameLogic/W3D | open (largest closure) |
| 20 | MetaMap, ActionManager, GameState, GameResultsQueue | various | open |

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
