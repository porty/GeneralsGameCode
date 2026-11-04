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
| 2 | `initMemoryManager` + pool/DMA tables | GameMemory.cpp, GameMemoryInit.cpp | GameMemory linked; GameMemoryInit open (`GetModuleFileName`) |
| 3 | `CommandLine::parseCommandLineForStartup` -> `createGlobalData` | CommandLine.cpp, GlobalData.cpp | open (GlobalData pulls INI parsers) |
| 4 | Window/minidump/ClientInstance | WinMain.cpp | skipped headless (Windows-only by design) |
| 5 | `TheVersion` | Version.cpp | open |
| 6 | `GameMain`: `TheFramePacer`, `CreateGameEngine` | GameMain.cpp, FramePacer.cpp, a native GameEngine subclass | open |
| 7 | `TheSubsystemList`, `InitRandom` | SubsystemInterface.cpp, RandomValue.cpp | SubsystemInterface linked |
| 8 | `TheFileSystem = createFileSystem()` | FileSystem.cpp | open (batch 4 step 3) |
| 9 | `TheNameKeyGenerator` | NameKeyGenerator.cpp | linked |
| 10 | `TheCommandList` | MessageStream.cpp | open |
| 11 | `XferCRC` | Xfer.cpp, XferCRC.cpp | open |
| 12 | `TheLocalFileSystem` | LocalFileSystem.cpp, LocalFile.cpp, StdLocalFileSystem.cpp, StdLocalFile.cpp | open (batch 4 step 3) |
| 13 | `TheArchiveFileSystem` (after 12) | ArchiveFileSystem.cpp, ArchiveFile.cpp, BIGFileSystem.cpp, RAMFile.cpp, StreamingArchiveFile.cpp | open (batch 4 step 3) |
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
