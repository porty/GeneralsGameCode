# Headless native Zero Hour startup milestone

Goal: a native (Linux/macOS, 64-bit) process that runs the production Zero Hour
startup sequence headless, using production subsystem code, as far as the
ported closure allows. Probes and inventories are not progress unless a linked,
tested target grows.

Baseline: `native_engine_link_diagnostic` (GameEngine.cpp + GameLogic.cpp
objects, `build/linux-amd64-check`, release options) has **608** unique
unresolved symbols ([delta](probes/native-strings-symbol-delta.md)).

## Startup order to reproduce

From `GeneralsMD/Code/Main/WinMain.cpp`, `Common/GameMain.cpp` and
`GameEngine::init`. Status: **linked** = built into a runnable native target
and tested; **compiles** = production object compiles natively but is not in a
linked target; **open** = not attempted or blocked.

| # | Step | Production source | Status |
|---|------|-------------------|--------|
| 1 | `Debug::Initialize`, four critical sections | core_debug, CriticalSection.h | linked |
| 2 | `initMemoryManager` + pool/DMA tables | GameMemory.cpp, GameMemoryInit.cpp, CriticalSection.cpp | linked |
| 3 | `CommandLine::parseCommandLineForStartup` -> `createGlobalData` | CommandLine.cpp, GlobalData.cpp | open (GlobalData pulls INI parsers) |
| 4 | Window/minidump/ClientInstance | WinMain.cpp | skipped headless (Windows-only by design) |
| 5 | `TheVersion` | Version.cpp | open |
| 6 | `GameMain`: `TheFramePacer`, `CreateGameEngine` | GameMain.cpp, FramePacer.cpp, a native GameEngine subclass | open |
| 7 | `TheSubsystemList`, `InitRandom` | SubsystemInterface.cpp, RandomValue.cpp | SubsystemInterface linked |
| 8 | `TheFileSystem = createFileSystem()` | FileSystem.cpp | linked |
| 9 | `TheNameKeyGenerator` | NameKeyGenerator.cpp | linked |
| 10 | `TheCommandList` | MessageStream.cpp | open |
| 11 | `XferCRC` | Xfer.cpp, XferCRC.cpp | open |
| 12 | `TheLocalFileSystem` | LocalFileSystem.cpp, LocalFile.cpp, StdLocalFileSystem.cpp, StdLocalFile.cpp | linked |
| 13 | `TheArchiveFileSystem` (after 12) | ArchiveFileSystem.cpp, ArchiveFile.cpp, BIGFileSystem.cpp, RAMFile.cpp, StreamingArchiveFile.cpp, registry.cpp | linked |
| 14 | GlobalData INI (`Data\INI\Default\GameData`, `Data\INI\GameData`) | INI.cpp, GlobalData.cpp | open: INI.cpp's `theTypeTable` references every block parser |
| 15 | `parseCommandLineForEngineInit`, `loadMods`, `GameLODManager` | CommandLine.cpp, GameLOD.cpp | open |
| 16 | Water/Weather INI, GameText, Science, Multiplayer, Terrain, Roads, GlobalLanguage | various | open |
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
  (`Tests/Native/Headless/headless_startup.cpp`) and `unported_owners.cpp`,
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

### Known gaps

- The native slices do not link `core_config`, so `RTS_BUILD_OPTION_DEBUG` and
  `RTS_BUILD_OPTION_ASAN` do not reach them: no `RTS_DEBUG`, and they use
  GameMemory.cpp where an ASan engine build would use GameMemoryNull.cpp.
  Linking it surfaced (and this batch fixed) two RTS_DEBUG-only compile errors;
  the rest of that switch is next-batch work.
- Under GCC ASan+UBSan the slice compiles with `-fno-sanitize=vptr` (ASan global
  metadata keeps vptr descriptors naming AudioEventRTS typeinfo alive).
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
