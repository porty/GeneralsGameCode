# Upstream bugs found by the Linux port

This is a maintained list. It covers bugs the port found in code it shares
with TheSuperHackers' upstream, and that upstream's Windows builds (VC6,
MSVC, MinGW) still have. Add new finds here, and update an entry's status
when it is reported or fixed upstream.
`docs/handoff.md` holds the history and the evidence; this file is the list.

**Upstream base.** Every file and line below is at upstream's commit
`023c9b3ca` (2026-12-19, `origin/main`, the merge base of batch 51). Each
entry was checked with `git show 023c9b3ca:PATH`. An entry that upstream has
fixed moves to "Fixed upstream", with the commit. When upstream is merged
again, check each entry against the new base and update its line numbers.

**Reporting.** No issue has been filed yet. Each entry is meant to give a
person enough to write an issue; it is not meant to be pasted as one.
Upstream's `AI_POLICY.md` (at `023c9b3ca`) sets the rules:
- Autonomous AI agents may not open pull requests or comment in pull
  requests, issues or discussions (section 1). A person files every report
  and writes it.
- If an LLM produced a significant part of a contribution, that must be
  disclosed, saying how far a person checked and reworked it (section 2;
  the policy words this for pull requests). These bugs were found and
  written up with LLM assistance (Claude), so say so in each report and in
  any pull request.
- Upstream does not accept issues that come from "running an AI tool over
  the codebase to find improvements without prior context" (section 3).
  Report the bugs one at a time, each with its reproduction, and check each
  one yourself before filing. The `Status` column is for the owner.

**How to read an entry.**
- **Games:** Generals (Gen), Zero Hour (ZH), or both. "Core" means the
  file is shared (`Core/...`).
- **Builds:** "all" unless a flag limits it (`RETAIL_COMPATIBLE_CRC`,
  `RETAIL_COMPATIBLE_PATHFINDING`, debug only).
- **Paths:** `Gen/` is `Generals/Code/GameEngine/Source/`, `ZH/` is
  `GeneralsMD/Code/GameEngine/Source/`, `Core/` is the repository's `Core/`.
- **Native fix:** the port's fix. It is either a shadow patch,
  `Core/Libraries/Source/NativeShadow/patches/NAME.{old,new}` (registered in
  `NativeShadow.cmake`, native builds only; upstream's files are untouched),
  or a native-only file. "None" means the port kept upstream's behaviour.
- **Severity:** crash, hang, memory safety (out-of-bounds read or write,
  use after free), desync, unloadable save, wrong state after a load,
  leak, cosmetic, debug only.
- **Untrusted input:** whether a file or packet from someone else reaches
  the bug (a downloaded map, a map sent in a LAN lobby, a shared save or
  replay, a datagram). **Security** marks memory-safety bugs and remote
  denial of service that such input can reach.
- **Handoff:** the batch and section of `docs/handoff.md` (or
  `docs/headless-milestone.md`) where the bug was found.
- **Not run on Windows:** some entries are read from the code and were not
  run on Windows; the entry says so. "VC6" means this source's VC6 build
  run under Wine, unless the entry says Windows (since batch 54 the port's
  reference is that build on a real Windows; handoff, "State of the port").
  The functions known to differ between the two are `acos`, `asin` and `pow`;
  no entry is about them.

## Summary

| ID | Bug | Games | Severity | Untrusted input | Status |
|---|---|---|---|---|---|
| SAV-1 | Particle system waiting for its slave makes a save no load accepts | both | unloadable save | no | not reported |
| SAV-2 | Loaded train's cars form a ring; `getPulled` never returns | both | hang / stack overflow | save | not reported |
| SAV-3 | A load makes each train car's producer the car ahead | both | wrong state after load | no | not reported |
| SAV-4 | Generals' saves do not record which script groups are active | Gen | wrong state after load | no | not reported |
| SAV-5 | Carrier saved before its first update gets no jets | ZH | wrong state after load | no | not reported |
| SAV-6 | `AICommandParmsStorage::doXfer` writes the command twice, the source never | both | wrong state after load | no | not reported |
| SAV-7 | Loads look up objects, teams and scripts by ID with assertions only | both | memory safety (UAF, null) | save — **Security** | not reported |
| SAV-8 | Save readers trust counts, sizes and indexes | both | memory safety, hang | save — **Security** | not reported |
| SAV-9 | `PolygonTrigger::xfer` trusts the saved number of points | both | heap overflow | save — **Security** | not reported |
| SAV-10 | A script's music outlives its game; long names break every later save | both | wrong state, failed saves | map | not reported |
| SAV-11 | Game state that no save writes (determinism gaps) | both | desync after load | no | not reported |
| SAV-12 | Failed saves: the good save truncated, files left open, a cut map loaded | both | lost save, crash, leak | (disk full) | not reported |
| MAP-1 | RefPack, BTree and Huffman decoders are not bounded | both | heap overflow | map, LAN — **Security** | not reported |
| MAP-2 | LZHL decoder checks its tables with assertions only | both | heap overflow | map, LAN — **Security** | not reported |
| MAP-3 | A map that cannot be read ends the game at startup | both | crash | map, LAN | not reported |
| MAP-4 | `DataChunk` readers trust counts and sizes | both | memory safety | map, LAN — **Security** | not reported |
| MAP-5 | `WorldHeightMap` writes past its tile, cliff and class arrays | both | heap overflow | map, LAN — **Security** | not reported |
| MAP-6 | A map's time of day is used as an index | both | out-of-bounds read | map | not reported |
| MAP-7 | Trigger area point counts; a water area without points | both | heap overflow (VC6), OOB read | map | not reported |
| MAP-8 | 24000+ pathfinding zones overflow two stack arrays | both | stack overflow | map — **Security** | not reported |
| MAP-9 | `WaterTracksRenderSystem::loadTracks` never ends on a short `.wak` | both | hang, OOB read | map, LAN | not reported |
| MAP-10 | `MapCache.ini`: a map name injects lines; player count overruns | both | stack OOB read | map | not reported |
| MAP-11 | Generals' script reader: parameter counts, old conditions, kind-of index | Gen | heap overflow | map, LAN — **Security** | not reported |
| MAP-12 | Script counter and flag numbers index fixed arrays unchecked | both | memory safety | map, LAN — **Security** | not reported |
| MAP-13 | Script actions trust their arguments (5 sites) | both | crash, OOB read | map | not reported |
| MAP-14 | Cave index: negative never ends, large grows a list to it | both | hang, OOM, null | map, map.ini, save | not reported |
| MAP-15 | `map.ini` `GameData` block: the reset never ends | both | hang (+UAF in modern builds) | map.ini | not reported |
| MAP-16 | `map.ini` `Locomotor =` changes a shared list that outlives the game | both | use after free, desync | map.ini | not reported |
| MAP-17 | `map.ini`: an object with an AI and no body; a huge radius | both | crash, OOM | map.ini | not reported |
| MAP-18 | `map.str` readers overrun buffers, hang; map texts used as format strings | both | memory safety, format string, hang | map, LAN — **Security** | not reported |
| MAP-19 | Version-4 trigger areas in retail-compatible Generals read past the data | Gen | uninitialised read, huge allocations | map | not reported |
| MAP-20 | A river's start outside its points | both | cosmetic | map | not reported |
| MAP-21 | Replay string readers write one past their 1024 characters | both | stack overflow (1-2 bytes) | replay — **Security** | not reported |
| MAP-22 | A replay's CRC interval of 0 divides by zero | both | crash | replay | not reported |
| MAP-23 | Replay commands reach the logic unchecked; replay camera cursor index | both | OOB read | replay | not reported |
| MAP-24 | A replay whose commands end early leaves its start pending | both | wrong state | replay | not reported |
| NET-1 | A datagram is trusted by the player number inside it | both | DoS, desync | datagram — **Security** | not reported |
| NET-2 | A transferred file can be written outside its map's folder | both | file overwrite | datagram — **Security** | not reported |
| NET-3 | `PLAYERLEAVE` with slot ≥ 8 writes through the wrong pointer | both | memory corruption | datagram — **Security** | not reported |
| NET-4 | `RUNAHEAD` with a frame rate of 0 divides by zero | both | crash | datagram — **Security** | not reported |
| NET-5 | Two wrappers of one command dereference null | both | crash | datagram — **Security** | not reported |
| NET-6 | `normalizeAngle` never ends for angles of 2^27 and more | both | hang | order, map — **Security** | not reported |
| NET-7 | A match accepts every game message type (retail-compatible builds) | both | unchecked commands | datagram — **Security** | not reported |
| NET-8 | The lobby applies old messages over newer ones | both | desync | no | not reported |
| NET-9 | The game-start message is sent once, without a resend | both | stall | no | not reported |
| NET-10 | `UDP::GetStatus` never reports a lost address | both | lobby goes deaf | no | not reported |
| NET-11 | Generals' INI CRC is no longer retail 1.08's (#2143): LAN joins refused both ways | Gen | retail incompatibility | no | not reported |
| NET-12 | Lobby messages carry uninitialised stack bytes, broadcast | both | information leak | no (a listener on the LAN reads them) | not reported |
| NET-13 | A join takes any `JOIN_ACCEPT`: another host's, or a late one for another game | both | wrong game entered, failed join | datagram | not reported |
| LOG-1 | `Locomotor::moveTowardsPositionTreads` reads `relAngle` unset | both | uninitialised read (desync risk) | no | not reported |
| LOG-2 | `AIAttackState::update` compares a freed Weapon's address | both | allocator-dependent logic | no | not reported |
| LOG-3 | `Object::onDestroy` reads a freed tunnel | both (cause: Gen) | use after free | no | not reported |
| LOG-4 | `Pathfinder::moveAllies` walks a freed path (retail-compatible pathfinding) | both | use after free | no | not reported |
| LOG-5 | `WeaponStore::newOverride` makes a copy nothing uses or frees | both | leak, override ignored | map.ini | not reported |
| LOG-6 | `AIStateMachine::clear` drops its goal squad without freeing it | both | leak | map | not reported |
| LOG-7 | `joinTeam` can leave an AI state machine without a state | both | debug assert loop, save mismatch | no | not reported |
| UI-1 | `W3DDisplay::draw` never returns for a halted game in a frozen-time camera move | both | hang | no | not reported |
| UI-2 | Any control bar refresh wipes the beacon text being typed | both | cosmetic | no | not reported |
| UI-3 | `W3DShroud::init` run twice loses its first buffer | both | leak, debug assert | no | not reported |
| UI-4 | `GadgetListBox` moves rows with overlapping `memcpy`, reads one past | both | OOB read (4 bytes) | chat | not reported |
| UI-5 | `isRemovableForConstruction`'s `DEBUG_CRASH` on inert objects | both | debug only | no | not reported |
| UI-6 | Save feedback: "Error" without a path; "Game saved" after a failed save | both | cosmetic | no | not reported |
| AUD-1 | Miles audio cache keeps pointers to deleted event infos | both | use after free | map | not reported |
| OTH-1 | `TheGameResultsQueue` is read by a thread before it is assigned | both | data race | no | not reported |
| OTH-2 | Upstream's FFmpeg video player (optional build) | both | cosmetic, latent crash | movie | not reported |
| OTH-3 | `ThingTemplate` does not initialise `m_assetScale` | both | uninitialised member (mods) | mod data | not reported |
| OTH-4 | Static init order: `_CPU_Detect_Init` before `StringClass::m_Mutex` | both | formal, benign | no | not reported |

Count: Saves 12, Files/maps 24, Network 13, Logic 7, Interface/UI 6,
Audio 1, Other 4 (67 entries); "Fixed upstream" 5; "Not listed" 9.

---

## Saves

### SAV-1. A particle system waiting for its slave makes a save no load accepts
- **Games / builds:** both (Core), all builds. Introduced by upstream
  b8756d378 (#3238, "Delay particle system destruction", 2026-08-31).
- **Upstream code:** `Core/GameEngine/Source/GameClient/System/ParticleSys.cpp`
  - `ParticleSystem::update` 2219-2224, 2241-2242: a finished master whose
    finite slave still lives stays alive, marked destroyed.
  - `ParticleSystemManager::xfer` 3678:
    `if( system->isDestroyed() == TRUE || system->isSaveable() == FALSE )`.
    The save leaves that master out but writes its slave.
  - `ParticleSystem::loadPostProcess` 2895-2902: the slave's load finds no
    master and throws ("m_masterSystem is null or destroyed").
- **Symptom:** the whole save is refused, on every load. Ordinary play makes
  such saves: `OverlordTankSubExplosionSmoke` waits 27 frames after an
  Overlord is killed.
- **Cause:** the saver drops destroyed systems, and #3238 made destroyed
  systems that are still linked.
- **Reproduce:** `native_retail_{zh,generals}_w3d_saveload` (the skirmish
  part; `Tests/Native/Headless/w3d_saveload.cpp`, `makeWaitingChain`, a chain
  of three).
- **Native fix:** `particlesys-save-waiting-master`: the save keeps every
  system that a saved one leads to by master or slave.
- **Severity:** unloadable save. **Untrusted input:** no.
- **Handoff:** batch 48, "Bugs found and fixed" 3; batch 48b, "What only
  shows in unusual conditions".

### SAV-2. A loaded train's cars form a ring, and `getPulled` never returns
- **Games / builds:** both, all builds. Seen in Zero Hour's USA01.
- **Upstream code:** `.../GameLogic/Object/Update/AIUpdate/RailroadGuideAIUpdate.cpp`
  (ZH lines, Gen in brackets):
  - `loadPostProcess` 1631 (1580) sets `m_trackDataLoaded = FALSE`, so
    `update` 671-681 (656) runs `loadTrackData()` and `createCarriages()`
    again on the loaded locomotive.
  - `hitchNewCarriagebyProximity` 1128-1135 (1088-1095): a car that has no
    saved trailer searches for one by proximity.
  - `PartitionFilterIsValidCarriage::allow` 910-934 (886) does not exclude
    locomotives, which are never "hitched". At the start of USA01 the cars
    stand on each other, and the last car takes its own locomotive.
  - `getPulled` 1201 (1161) then recurses round the ring.
- **Symptom:** loading a USA01 save from frames 10, 30, 32, 34 or 60 never
  ends natively. Endless recursion would overflow the stack on Windows (not
  run on Windows).
- **Reproduce:** `native_retail_zh_saveload_trains`
  (`Tests/Native/Data/saveload_trains.txt`, `zh-usa1-f10` and on;
  `Tests/Native/Headless/train_checks.cpp`).
- **Native fix:** `railroad-hitch-search` (a loaded car does not search, and
  a ring check), `railroad-hitch-track`. Related, found alongside:
  - `railroad-load-no-new-cars`: a train that had lost its cars got new ones
    from a load (`createCarriages` 975-995).
  - `railroad-detached-track`: cars without a locomotive have no track after
    a load and stop dead.
  - `railroad-wrap-*`, `railroad-track-end`: guards; no known data reaches
    them.
- **Severity:** hang or crash on load. **Untrusted input:** ordinary saves
  (a crafted save too).
- **Handoff:** batch 48b, "What a player would notice" 2.

### SAV-3. A load makes each train car's producer the car ahead of it
- **Games / builds:** both, all builds.
- **Upstream code:** `RailroadGuideAIUpdate.cpp`:
  - `hitchNewCarriagebyTemplate` ZH 1063 / Gen 1023
    `newCarriage->setProducer(locomotive);` is right, and the producer is
    saved (`Object::xfer`, `m_producerID`).
  - `hitchNewCarriagebyProximity` ZH 1140 / Gen 1100
    `closeCarriage->setProducer(self);` also runs on a load, for the saved
    trailer.
  - `Weapon.cpp` ZH 1446 / Gen 1362: a blast spares its source's producer.
- **Symptom:** a car destroyed after a load spares the car ahead of it and
  damages the locomotive. Seen in Generals' China mission 5, `TrainCar01`
  killed at frame 100 or 150, then saved.
- **Reproduce:** `g-gen-chi5-cars-151` in
  `Tests/Native/Data/saveload_setups.txt` (`native_retail_generals_saveload_wide`),
  and both train checks.
- **Native fix:** `railroad-load-producer`.
- **Severity:** wrong state after a load. **Untrusted input:** no.
- **Handoff:** batch 48c, "What a player would notice" 2.

### SAV-4. Generals' saves do not record which script groups are active
- **Games / builds:** Generals only, all builds.
- **Upstream code:** `Gen/GameLogic/ScriptEngine/Scripts.cpp`
  `ScriptGroup::xfer` 687-725 (`currentVersion = 1`, no `m_isGroupActive`).
  Zero Hour's (696-701) has version 2 with
  `xfer->xferBool(&m_isGroupActive)`. Generals' scripts change the flag
  (`ScriptEngine.cpp` 5968, 5988 `pGroup->setActive(...)`).
- **Symptom:** a load puts every group back as the map has it. In Generals'
  GLA mission 7 saved at 1351 or 1900, a group is off again and the part of
  the map it reveals stays hidden.
- **Reproduce:** `g-gen-GLA7-1351`, `g-gen-GLA7-1900` in
  `saveload_setups.txt`.
- **Suggested fix:** Zero Hour's version 2 of `ScriptGroup::xfer` (it changes
  Generals' save format). **Native fix:** `side-script-group-active` (the
  native block's side channel).
- **Severity:** wrong state after a load. **Untrusted input:** no.
- **Handoff:** batch 48c, "What a player would notice" 1.

### SAV-5. Zero Hour's carrier saved before its first update gets no jets
- **Games / builds:** Zero Hour, all builds.
- **Upstream code:** `ZH/GameLogic/Object/Behavior/FlightDeckBehavior.cpp`:
  `xfer` 1553-1557 calls `buildInfo(FALSE)` on a load. `buildInfo` 164-167
  returns at once if `m_gotInfo` is set, and sets it at the end. A carrier
  saved before its first update loads with an empty layout, which every
  later `buildInfo()` (`update` 1099) takes as finished.
- **Symptom:** the carrier never gets its jets (USA mission 2 saved at
  frame 1).
- **Reproduce:** `g-zh-USA2-1` in `saveload_setups.txt`.
- **Native fix:** `flightdeck-load-lazy-info`.
- **Severity:** wrong state after a load. **Untrusted input:** no.
- **Handoff:** batch 48c, "What a player would notice" 3.

### SAV-6. `AICommandParmsStorage::doXfer` writes the command twice and its source never
- **Games / builds:** both, all builds.
- **Upstream code:** `GameLogic/AI/AIStates.cpp`, Gen 130-131 / ZH 133-134:
  ```
  xfer->xferUser(&m_cmd, sizeof(m_cmd));
  xfer->xferUser(&m_cmd, sizeof(m_cmdSource));
  ```
- **Symptom:** an order that waits (a helicopter unloading, a jet landing, a
  hacker packing) loads as the player's. A player's orders are kept inside
  the visible map, so a helicopter that a script sends off the map stops at
  its edge (Zero Hour's USA mission 3 saved at 1361).
- **Reproduce:** `g-zh-USA3-1361` in `saveload_setups.txt`.
- **Suggested fix:** `&m_cmdSource` in the second line, with a new snapshot
  version: the layout stays, but an old save would load the command's bytes
  as the source. **Native fix:**
  `side-command-source` (older saves default to the player).
- **Severity:** wrong state after a load. **Untrusted input:** no.
- **Handoff:** batch 48c, "What a player would notice" 4.

### SAV-7. Loads look up objects, teams and scripts by ID with assertions only
- **Games / builds:** both, all builds (`DEBUG_ASSERTCRASH` is compiled out
  of release builds).
- **Upstream code** (representative):
  - `BridgeBehavior::xfer` 1399-1405, 1417-1424 (both games):
    `findBridgeAt(...)`, then `bridge->setBridgeObjectID(...)` without a
    null check.
  - `OpenContain::loadPostProcess` ZH 1963-1979 / Gen 1770:
    `addToContainList( obj )`, with no check that the unit is not already
    contained (twice, or in two containers).
  - `Player::xfer` ZH 4289-4290 / Gen 4235:
    `m_defaultTeam = TheTeamFactory->findTeamByID( teamID );`, unchecked.
  - `SequentialScript::xfer` (ScriptEngine.cpp ZH 8034-8038 / Gen
    7333-7336): `findScriptByName`, then an assertion only.
  - `Energy::xfer` ZH 291 / Gen 272: `getNthPlayer( owningPlayerIndex )`,
    unchecked.
  - `GameClient::xfer` ZH 1514-1529 / Gen 1463: two drawables for one
    object; the first is freed and then used.
  - Also: Core `Radar.cpp` 162 (an object on the radar twice), tunnel
    tracker ZH 541 / Gen 540, `AIDockMachine::loadPostProcess` 113, ghost
    objects, particle systems whose master and slave disagree.
- **Symptom:** a save naming the wrong object, team or script crashes the
  game, or corrupts it, as it loads.
- **Reproduce:** `native_damaged_files_{zh,generals}`
  (`Tests/Native/Headless/damaged_files.cpp`, `runLoadChecks`). The review
  found three of the crashes with 1600 saves in which one to three IDs were
  replaced by other live objects' IDs (those saves are not committed). The
  bridge, contain, tunnel, player and ghost cases were fixed from reading
  the code.
- **Native fix:** `radar-load-twice`, `radar-no-object`,
  `particlesys-load-control`, `particlesys-load-links`, `energy-load-owner`,
  `player-load-team`, `tunneltracker-load-twice`, `aiplayer-load-team`,
  `aiplayer-load-thing`, `aidock-load-goal`, `seqscript-load-script`,
  `bridgebehavior-load-bridge`, `opencontain-load-twice`,
  `gameclient-load-twice`, `gameclient-load-twice-set`,
  `w3dghostobject-load-partition`, `team-load-no-owner`, `player-init-teams`.
  A refused load throws, as other bad saves do.
- **Severity:** use after free, null dereference, list corruption.
  **Untrusted input:** a save from someone else. **Security.**
- **Handoff:** batch 50b, "B. Saves".

### SAV-8. Save readers trust counts, sizes and indexes
- **Games / builds:** both, all builds.
- **Upstream code** (representative):
  - Core `XferLoad::beginBlock` 128-139 returns the file's block size
    unchecked. `GameStateMap.cpp` `extractAndSaveMap` 204-207 (both games):
    `dataSize = xfer->beginBlock(); char *buffer = new char[ dataSize ];`
    (4 GB were asked for).
  - `ScriptEngine::xfer` ZH 8772/8796/8817, Gen 8071/8095/8116:
    `m_numCounters`, `m_numFlags`, `m_numAttackInfo` are read unchecked.
    Later writes such as `m_counters[m_numCounters].name = name` (ZH 5987)
    go past the arrays.
  - `GameLogic::xfer` ZH 5034 / Gen 4499: `m_frame` from the file. From
    0x3F000000 on, the sleepy updates never come due, and the loop never
    ends.
  - `Team.cpp` 1205: the owning player by index, unchecked. `Drawable.cpp`
    ZH 5230 / Gen 5225: an icon name that is none gives index -1.
  - `GameStateMap.cpp` ZH 358 / Gen 335: the saved map's name is only
    checked to be in the save folder, so its extraction can overwrite
    another save. ZH 376-377 / Gen 353 pass the saved game mode on as it is.
  - Core `Xfer::xferBool` accepts bytes other than 0 and 1.
- **Symptom:** a damaged or crafted save writes outside arrays, hangs the
  game, asks for gigabytes, or overwrites another save.
- **Reproduce:** `native_damaged_files_*` and
  `native_retail_{zh,generals}_damaged_files`, kind `save`.
- **Native fix:** `xferload-block-size`, `scriptengine-load-counters`,
  `-load-flags`, `-load-attack`, `gamelogic-load-frame`,
  `team-load-no-owner`, `drawable-load-icon`, `gamestatemap-load-name`,
  `gamestatemap-load-mode`, `xfer-bool-byte`. Native saves also carry a
  CRC-32 of the file (native block, versions 10-12), which a Windows save
  has no room for.
- **Severity:** out-of-bounds write, hang, huge allocation, file overwrite.
  **Untrusted input:** a save. **Security.**
- **Handoff:** batch 50, "What else was wrong", *Saves*.

### SAV-9. `PolygonTrigger::xfer` trusts the saved number of points
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/GameEngine/Source/GameLogic/Map/PolygonTrigger.cpp`
  546-557: `xfer->xferInt( &m_numPoints )`, then
  `point = &m_points[ i ]; xfer->xferICoord3D( point );` for each point,
  with no comparison against `m_sizePoints`.
- **Symptom:** a save with more points than the map's area writes past the
  area's array. A Windows save of a game on a Zero Hour map in
  retail-compatible Generals (MAP-19) does this without damage: the past-end
  areas share one ID, so the first gets the last one's count.
- **Reproduce:** `native_damaged_files_*` ("an area of -1 points", "more
  points than the file has"); `native_retail_generals_v4_maps`.
- **Native fix:** `polygontrigger-load-points`, `polygontrigger-load-count`.
- **Severity:** heap overflow. **Untrusted input:** a save. **Security.**
- **Handoff:** batch 51, "C. Zero Hour's maps in Generals" and "For
  upstream".

### SAV-10. A script's music outlives its game; a long name breaks every later save
- **Games / builds:** both, all builds. Needs no damage.
- **Upstream code:** `ScriptActions::doMusicTrackChange` (Gen 3262-3276)
  sets `m_currentTrackName`. `ScriptEngine::reset` (Gen 4541, ZH 5256) never
  clears it. It is saved (Gen 8439 / ZH 9140) and played again by
  `loadPostProcess` (Gen 8488-8492, ZH 9189-9193). Core
  `XferSave::xferAsciiString` (296-300) throws above 255 characters.
- **Symptom:** the next game's save names the last game's music, and its
  load plays it. A map whose script chose a name of more than 255
  characters makes every later save fail, until the game is restarted.
- **Reproduce:** every case of `native_damaged_files_*` checks it as it
  leaves the game (`damaged_files.cpp`, `leaveGame`: "the game's music stayed
  for the next one").
- **Native fix:** `scriptengine-reset-track`.
- **Severity:** wrong state; saves fail. **Untrusted input:** any map with
  `MUSIC_SET_TRACK`.
- **Handoff:** batch 50, "What else was wrong", *Maps*.

### SAV-11. Game state that no save writes (determinism gaps)
- **Games / builds:** both, all builds (`RETAIL_COMPATIBLE_XFER_SAVE` drops
  some more fields).
- **Symptom:** a loaded game goes on differently from the game that was
  saved. A loaded multiplayer save, or a replay of one, can part between
  machines.
- **Reproduce:** `native_retail_{zh,generals}_saveload_scenarios`
  (`Data/saveload_scenarios.txt`), `native_retail_*_saveload_wide`
  (`Data/saveload_setups.txt`): each line saves, loads in a new process,
  and compares the logic CRC of every later frame with the game that was
  not interrupted.
- **Native fix:** the native block (`Core/GameEngine/Source/Common/System/SaveGame/NativeSaveState.cpp`)
  and its side channel. A Windows build skips the block. Upstream would
  have to raise the snapshot versions.
- **Severity:** desync after a load. **Untrusted input:** no.
- **Handoff:** batches 46 to 46f (each "The findings" / "The items"), 48c
  (the retaliation mode), 51e J.

| State not saved | Upstream (023c9b3ca) | Native fix | Batch |
|---|---|---|---|
| Logic random generator (time-seeded at each start, so a Windows-layout load gives another game on each run) | Core `RandomValue.cpp` `InitRandom` 106-111; no xfer | native block | 46; 51e J |
| Guard mode | `AIGuard.cpp` `AIGuardMachine::xfer` ZH 325-350 / Gen 296-321; `AIUpdateInterface::m_guardMode` not in `AIUpdateInterface::xfer` | `guard-machine-side-mode`, `aiupdate-side-guard-mode` | 46f |
| Position of the guarded object | `AIGuardIdleState::xfer` ZH 700-708 / Gen 633-641 | `guard-idle-side-pos`, `guard-machine-side-idle` | 46d 2, 46e 2 |
| Turret force-attack flag | `TurretAI::xfer` 344 (`m_isForceAttacking` never saved) | `turretai-side-force-attack` | 46e 3 |
| `EMPUpdate` state and wake frame | `EMPUpdate::xfer` ZH 385-393 / Gen 296-304 (version only) | `emp-side-state`; ZH `leafletdrop-side-state` | 46c 2 |
| MOAB's target (ZH) | `SmartBombTargetHomingUpdate::xfer` 129-141 | `smartbomb-side-target` | 46d 4 |
| Defeat and victory state | `VictoryConditions.cpp`: no xfer | `victory-native-save-friend`, `victory-native-save.append` | 46d 5 |
| Retaliation mode (ZH), and its message waiting in the stream | `Player::xfer` (4042) never saves `m_logicalRetaliationModeEnabled` | native block | 46, 48c |
| Queued sequential scripts (only each chain's head) | `ScriptEngine::xfer` ZH 8697-8713 / Gen 7996 | `seqscript-side-chain` | 46b 2 |
| Payload made again on load (a second Avenger turret) | `OverlordContain::onObjectCreated` ZH 107-109; `Object.cpp` 480-482 runs it on load | `payload-load-overlord`, `-helix` | 46b 3 |
| AI groups and next group ID | `AI::xfer` ZH 1039-1047, `AIGroup::xfer` 3350-3358 (version only) | native block | 46 |
| AI moving flag (`m_isSafePath` written twice) | `AIUpdateInterface::xfer` ZH 5242/5244, Gen 4980/4982 | `aiupdate-side-is-moving` | 46 |
| Command source | SAV-6 | `side-command-source` | 48c |
| Not re-checked for this list (from the handoff): an attack's victim team, a guard's return base, partition cell membership and order, pathfinder cells/queue/zones, weapons' delayed damage, trigger area state, condition caches, input-enabled flag, shell bonus, path cache, last collidee, spawner index, bunker buster victim, cargo plane facing, paradrop distances | various | see batch | 46-46d |

### SAV-12. Failed saves: the good save truncated, files left open, a cut map loaded
- **Games / builds:** both, all builds. Not on the handoff's upstream list;
  confirmed in the code for this list.
- **Upstream code:** `.../Common/System/SaveGame/GameState.cpp` and
  `GameStateMap.cpp` (same lines in both games), Core `XferSave.cpp`:
  - `GameState::saveGame` 569-611 → Core `XferSave::open` 123
    `fopen( ..., "w+b" )`: the old save is truncated first, so a failed
    write (a full disk) leaves it cut short. `XferSave::close` 150 ignores
    `fclose`'s result, so a failed last write still says "Game saved".
  - `embedPristineMap` 119-121, `embedInUseMap` 174-176: the buffer leaks
    if `xferUser` throws. `embedInUseMap` 134-179 closes its file only at
    the end (not when the read fails, 163-170). `embedPristineMap` 104-111
    does not close its `File` when the read fails.
  - `extractAndSaveMap` 194-231: the `fwrite` error path does not close the
    file; `fclose` at 231 is unchecked, so a map whose last bytes the disk
    refused is then loaded, and crashes the game.
- **Reproduce:** `native_save_file`, `native_save_file_generals`;
  `native_retail_{zh,generals}_w3d_saveload_errors` (a load on a disk short
  of one byte; `cutmap.sav`).
- **Native fix:** `Core/.../SaveGame/NativeSaveFile.cpp` and
  `Common/NativeFileReplace.h` (written to `NAME.part`, synced, renamed over
  the old save); `gamestate-save-open`, `-failed`, `-done`, `-name`;
  `gamestatemap-embed-leak`, `-embed-close`, `-extract-close`,
  `-extract-read`.
- **Severity:** lost save, crash, leaks. **Untrusted input:** no (disk full,
  permissions). A damaged save also reaches the extract path.
- **Handoff:** batch 48, "Bugs found and fixed" 2 and 8; batch 48b, "What a
  player would notice" 4 and "What only shows in unusual conditions".

---

## Files and maps

Maps come from the internet and are sent in the LAN lobby
(`FileTransfer.cpp` sends the `.map`, its `.tga`, `map.ini` and
`map.str`; `ConnectionManager.cpp` 59-117 accepts `.map`, `.ini`, `.str`,
`.txt`, `.tga` and `.wak`). Every map in the user's folder is read at
startup and whenever the map list is refreshed, including after a lobby
transfer (`LANAPICallbacks.cpp` 242 `TheMapCache->updateCache()`).

### MAP-1. RefPack, BTree and Huffman decoders are not bounded
- **Games / builds:** both (Core), all builds.
- **Upstream code:**
  - `DataChunk.cpp` (both games) `CachedFileInputStream::open` 52-102:
    `uncompLen = CompressionManager::getUncompressedSize(...)` (72) is the
    file's own word; `NEW char[uncompLen]` (75).
  - `Core/Libraries/Source/Compression/CompressionManager.cpp`
    `decompressData` 280-344: `BTREE_decode(dest, src+8, &slen)` (293),
    `HUFF_decode` (302), `REF_decode` (311). The output size is never passed.
  - `EAC/refdecode.cpp` `REF_decode` 73-183, `EAC/btreedecode.cpp`
    `BTREE_decompress` 51-118, `EAC/huffdecode.cpp` `HUFF_decompress`
    136-506: unbounded reads and writes. A RefPack back-reference can point
    before the output.
  - Found while compiling this list: `BTREE_chase` (btreedecode.cpp 40-49)
    recurses without a limit, so a node that leads to itself exhausts the
    stack.
- **Symptom:** a cut or damaged compressed `.map` reads past its input and
  writes past its output buffer. glibc's heap check caught it under
  `CachedFileInputStream::open`. A received map whose data makes more than
  its header says does it on the receiving client (batch 49, 7).
- **Reproduce:** `native_compression_bounds` / `_long`
  (`Tests/Native/compression_bounds.cpp`: every cut and many changed streams,
  guarded buffer ends); `native_damaged_files_*` kind `map`; LAN test
  `hostile` (five bad maps, then the map list read again).
- **Native fix:** `Core/Libraries/Source/Compression/NativeDecode.{h,cpp}`
  (both bounds, exact size, a depth limit of 256 for `BTREE_chase`); patches
  `compression-decode-{include,btree,huff,refpack}`, `datachunk-open-size`
  (1 byte to 256 MB, `NativeFileChecks.h`).
- **Severity:** heap overflow (write and read); stack exhaustion.
  **Untrusted input:** maps, LAN transfer. **Security.**
- **Handoff:** batch 50, "The reported crash"; batch 48b, "Open"; batch 49,
  "Bugs found and fixed" 7.

### MAP-2. The LZHL decoder checks its tables with assertions only
- **Games / builds:** both, all builds. The code is in a dependency,
  `TheSuperHackers/lzhl-1.0` at dfd96e2ca (`cmake/lzhl.cmake`), so the
  report belongs there, or in this repository if the pin is to be patched.
  Reached through `Core/Libraries/Source/Compression/LZHCompress/NoxCompress.cpp`
  `DecompressMemory` 217-256 (from `decompressData` 318-325).
- **Upstream code:** lzhl's `Huff.cpp` `LZHLDecompressor::decompress`
  396-557:
  - 414 `symbol = symbolTable[ group.pos ];` (`group.pos` unchecked);
  - 452-460: only `assert( pos < NHUFFSYMBOLS + 255 )`;
  - 512 `disp |= _get( src, endSrc, 8 ) << nBits;`: `_get`'s -1 at the end
    of the input is not checked, and a negative `disp` becomes a huge
    `memcpy` length (`_lz.h` 135);
  - 521 `assert( disp >=0 && disp < LZBUFSIZE )` (0 passes);
  - 366-370, `_lz.h` 95: the window buffer is not initialised.
- **Symptom:** a damaged NOX-compressed map reads past the symbol table,
  writes far past the output (512), and reads the uninitialised window.
- **Reproduce:** `native_compression_bounds` (`COMPRESSION_NOXLZH`).
- **Native fix:** `cmake/lzhl-native-tables.patch` (table checks, `disp`
  not 0, the window zeroed; native builds); `cmake/lzhl-bounds.patch`
  (the -1 at 512; every build of the port).
- **Severity:** heap overflow, out-of-bounds and uninitialised reads.
  **Untrusted input:** maps, LAN transfer. **Security.**
- **Handoff:** batch 50, "The reported crash".

### MAP-3. A map that cannot be read ends the game at startup
- **Games / builds:** both, all builds.
- **Upstream code:**
  - Core `GameClient/MapUtil.cpp`: `MapCache::addMap` 637
    `loadMap(fname);` without a try. `loadMap` 238-239 throws
    `ERROR_CORRUPT_FILE_FORMAT`; `ParseSizeOnly` 184-185
    `m_boundaries.resize(numBorders)` throws for a negative or huge count;
    `loadMapsFromMapCacheINI` 514 has no try either.
  - The callers let it out: ZH `GameEngine.cpp` 666 in `init` (an
    `ErrorCode` other than `ERROR_INVALID_D3D` is swallowed, 720-725, and the
    rest of `init` is skipped; `catch (...)` at 735 is a `RELEASE_CRASH`);
    `MainMenu.cpp` 597 inside `GameEngine::update`, whose `catch (...)`
    is a `RELEASE_CRASH` (951-976). Generals: `GameEngine.cpp` 528,
    574-591; `MainMenu.cpp` 559.
  - A map started by name or by a replay: `GameLogic::startNewGame` ZH
    1130-1134 / Gen 989-993; the result of
    `TheTerrainLogic->loadMap(...)` is ignored (ZH 1353 / Gen 1188).
- **Symptom:** one bad file in the Maps folder stops the game from
  starting, until the file is removed. A lobby can crash after a transfer.
- **Reproduce:** `native_damaged_files_*`: kind `map` (the list is read for
  each case, then a game starts on it), `aimed` "no file".
- **Native fix:** `maputil-refused`, `maputil-cache-load`,
  `maputil-drop-others.append`, `maputil-borders`, `maputil-size`,
  `gamelogic-refused-map`, `gamelogic-refused.append`,
  `gamelogic-missing-map`, `replaysimulation-refused`. The map is left out
  of the list; a game whose map cannot be loaded goes back to the menu.
- **Severity:** crash at startup (persistent). **Untrusted input:** maps,
  LAN transfer, replays.
- **Handoff:** batch 50, "What else was wrong", *Maps*.

### MAP-4. `DataChunk` readers trust counts and sizes
- **Games / builds:** both (same lines), all builds.
- **Upstream code:** `Common/System/DataChunk.cpp`:
  - `DataChunkTableOfContents::read` 525-573: the name count (539) and each
    name's length are used with no end-of-file check; a short read leaves
    stale values (547, 557).
  - `CachedFileInputStream::read` 116 `if ((numBytes+m_pos)>m_size)`
    overflows for a large count, then `memcpy`.
  - `openDataChunk` 734 (the chunk size, read or not), `decrementDataLeft`
    849 (signed overflow).
  - `readInt` 864-871 and `readReal`, `readByte`, `readArrayOfBytes`,
    `readAsciiString` (855-960): a `DEBUG_ASSERTCRASH` only, and the result
    of `m_file->read` is ignored, so an unset local is returned as data.
- **Symptom:** a table of 2^31 names allocates until memory runs out;
  values never read are used; a length sum overflows into an out-of-bounds
  `memcpy`.
- **Reproduce:** `native_damaged_files_*` kind `aimed` ("a table of 2^31
  names", "a chunk larger than the file", "a chunk of size -2^31", "a file
  that ends in a number / text / byte ...").
- **Native fix:** `datachunk-{include,open-size,cached-read,toc,toc-name,header-size,data-left,read-real,read-int,read-byte,read-array,read-length,read-ascii,read-unicode}`
  (`Common/NativeFileChecks.h`).
- **Severity:** out-of-bounds read and write, uninitialised reads, memory
  exhaustion. **Untrusted input:** maps, LAN transfer. **Security.**
- **Handoff:** batch 50, "What else was wrong", *Maps*; batch 50b, "A".

### MAP-5. `WorldHeightMap` writes past its tile, cliff and class arrays
- **Games / builds:** both (Core, the W3D client), all builds.
- **Upstream code:** `Core/GameEngineDevice/Source/W3DDevice/GameClient/WorldHeightMap.cpp`
  (arrays in `WorldHeightMap.h` 157-175):
  - Writes: `ParseBlendTileData` 1206 `m_numBlendedTiles = file.readInt();`
    (an assertion only) then 1244-1268 write `m_blendedTiles[i]`; 1209
    `m_numCliffInfo` → 1273-1287; 1214 `m_numTextureClasses` → 1216-1228;
    1233 `m_numEdgeTextureClasses` → 1234-1241. `readTexClass` 1095 writes
    at `tileData + texClass->firstTile`, an index from the file. Chunks out
    of order or twice make the "patch bad maps" loop (522-532) write past
    the arrays; a missing blend tile chunk leaves them null for it.
  - Reads: `updateTileTexturePositions` 1564/1625 (`m_numBitmapTiles` from
    the file), 1613/1677 (`firstTile + i + j*width`), 1641 (a negative
    width); `getUVForNdx` 1697; `getRawTileData` 2639 (a negative index
    passes `tileNdx/4 < NUM_SOURCE_TILES`).
  - `numBorders` 932-933, 1011-1012: `resize` of a count from the file.
- **Symptom:** a damaged map writes beyond the height map's arrays and
  through stale tile pointers; others read outside them.
- **Reproduce:** `native_damaged_files_*` kind `aimed` ("more blended tiles /
  cliffs / texture classes / edge classes than there is room for", "blend
  tiles before the heights", "more heights than the size", and the cases
  that play: classes past the last tile, blend tiles twice). The W3D copy's
  read guards were reverted by hand over 51 maps (batch 50b); no test runs
  the W3D engine on a damaged map.
- **Native fix:** the headless copy `Core/GameEngine/Source/Common/WorldHeightMapData.cpp`
  with `heightmap-*`; the W3D engine's `worldheightmap-{bitmap-tiles,source-base,edge-base,edge-width,uv-tile,raw-tile}`.
  Native refuses only the maps where Windows writes outside the arrays;
  the rest play as on Windows.
- **Partly fixed upstream:** #3486 (5d69c00a8) checks the map's width,
  height, border and data size (then `isValidMapSize`, and
  `isValidHeightDataSize` 892-895); #3501 (6b28d0c6d) renamed the first
  `isValidTotalMapSize` (859-875) and added `isValidPlayableMapSize` for
  WorldBuilder's new and resized maps. The rest above is still there.
- **Severity:** heap overflow, out-of-bounds reads, null dereference.
  **Untrusted input:** maps, LAN transfer. **Security.**
- **Handoff:** batch 50, "What else was wrong", *Maps*; batch 50b, "A" and
  "Where native and Windows still differ".

### MAP-6. A map's time of day is used as an index
- **Games / builds:** both (the W3D client), all builds.
- **Upstream code:** `WorldHeightMap.cpp` `ParseLightingDataChunk` 773
  `TheWritableGlobalData->m_timeOfDay = (TimeOfDay)file.readInt();`
  (`GlobalData::setTimeOfDay` would refuse it, but is not used here). Used
  as an index in `W3DTreeBuffer.cpp` 715, `W3DPropBuffer.cpp` 330
  (`m_terrainObjectsLighting[TheGlobalData->m_timeOfDay]`) and `W3DScene.cpp`
  ZH 903 / Gen 862 (`m_infantryLightScale[...]`).
- **Symptom:** reads outside `GlobalData`'s lighting arrays; a large value
  is a wild read.
- **Reproduce:** `native_damaged_files_*` `aimed` ("an hour past the day",
  "an hour of -2"; the headless terrain's check). The W3D patch is reached by
  no test.
- **Native fix:** `worldheightmap-timeofday`; the headless terrain
  (`HeadlessTerrain.cpp` 70-74). The game keeps the time of day it has, as
  `setTimeOfDay` does.
- **Severity:** out-of-bounds read. **Untrusted input:** maps.
- **Handoff:** batch 50, *Maps*; batch 50b, "A".

### MAP-7. Trigger area point counts; a water area without points
- **Games / builds:** both (Core). The zero-point case needs Generals with
  `RETAIL_COMPATIBLE_CRC` (the default).
- **Upstream code:** `Core/.../Map/PolygonTrigger.cpp`
  `ParsePolygonTriggersDataChunk` 174-175
  `numPoints = file.readInt(); ... newInstance(PolygonTrigger)(numPoints+1);`,
  points read 188-193 without a size check. `PolygonTrigger.h` 135
  `getPoint` clamps to `m_numPoints-1`, which is -1 for an empty area. The
  delete of areas under 2 points (194-201) is compiled out in
  retail-compatible Generals. `TerrainLogic::getWaterHeight` 2321
  `getPoint(0)->z` (reached from scripts by area name).
- **Symptom (from the code, not run on Windows):** a huge count wraps
  `(n+1)*12` in VC6's `new[]`, which does not check, and later points go past
  the small block; otherwise the count runs on past the file until memory
  runs out. An empty water area reads 12 bytes before its block.
- **Reproduce:** `native_damaged_files_*` `aimed` ("a trigger area of 2^31
  points" is refused; "-2 points" and "a water area of no point" play).
- **Native fix:** `polygontrigger-points` (first allocation capped; VC6's
  2 GiB limit), `-link`, `-delete`, `-load-count`.
- **Severity:** heap overflow (VC6), memory exhaustion, out-of-bounds read.
  **Untrusted input:** maps.
- **Handoff:** batch 50, *Maps*; batch 50b, "A"; batch 51d, "B".

### MAP-8. 24000 or more pathfinding zones overflow two stack arrays
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/GameEngine/Source/GameLogic/AI/Pathfinder/PathfindZoneManager.cpp`
  `calculateZones`: 167-168
  `const Int maxZones=24000; zoneStorageType zoneEquivalency[maxZones];`;
  `ZoneBlock::applyZone(..., zoneEquivalency, m_maxZone)` (203/208) →
  `ZoneBlock.cpp` 248-275 writes `zoneEquivalency[i]` for i up to
  `m_maxZone`; 234 `Int collapsedZones[maxZones];`, written at 239/242 for
  each of `totalZones = m_maxZone` (230). `m_maxZone` is an `UnsignedShort`
  (`PathfindZoneManager.h` 83). Generals' retail check at 215 only leaves
  the inner loop. Unchanged since the original code.
- **Symptom:** "stack smashing detected" (Generals, native). Both Windows
  games (VC6) end while loading a map of 24000 to 65535 zones. About
  1550 x 1550 cells are enough.
- **Reproduce:** `native_damaged_files_*` `aimed` "a play area of 24250
  zones" (plays, CRC pinned).
- **Native fix:** `zonemanager-equivalency` (65536 entries),
  `zonemanager-collapse`, `zonemanager-collapsed`.
- **Severity:** stack buffer overflow (write). **Untrusted input:** maps.
  **Security.**
- **Handoff:** batch 50b, "A" (the play area paragraph) and "Where native
  and Windows still differ".

### MAP-9. `WaterTracksRenderSystem::loadTracks` never ends on a short `.wak`
- **Games / builds:** both (Core, W3D client), all builds.
- **Upstream code:** `Core/GameEngineDevice/Source/W3DDevice/GameClient/Water/W3DWaterTracks.cpp`
  `loadTracks` 1006-1095: the track count is the file's last word
  (1030-1031); 1035 `tryagain:`; 1036-1038 reads without checking the
  results; 1040-1043
  `if (findTrack(startPos,endPos,wtype)) { i++; goto tryagain; }`. At the
  file's end the values stop changing, `findTrack` keeps finding the last
  track, and the `goto` skips the loop's condition.
- Found while compiling this list: 1045/1050/1053 use `wtype` from the file
  as an index into `waveTypeInfo` (6 entries, 110-118).
- **Symptom:** a `.wak` file that names more tracks than it holds hangs the
  client as the map loads. A `wtype` out of range reads a wild texture name
  pointer.
- **Reproduce:** none committed. Any `.wak` whose last word is larger than
  its number of tracks.
- **Native fix:** none (the client loads `.wak` files as upstream does).
- **Severity:** hang; out-of-bounds read. **Untrusted input:** a `.wak`
  beside a downloaded map; `.wak` is a LAN transfer type.
- **Handoff:** batch 51, "For upstream".

### MAP-10. `MapCache.ini`: a map name injects lines; the player count overruns
- **Games / builds:** the injection: Zero Hour (Generals writes the display
  name quoted-printable); the reader: both.
- **Upstream code:**
  - Core `GameClient/MapUtil.cpp` `addMap` 655-656 takes the map's
    `nameLookupTag` as it is; `writeCacheINI` 381
    `fprintf(fp, "  nameLookupTag = %s\n", md.m_nameLookupTag.str());`.
  - Core `Common/INI/INIMapCache.cpp` `parseMapCacheDefinition` 117-203:
    `MapMetaDataReader mdr;` (121) has no constructor, so unset fields are
    garbage; `md.m_numPlayers = mdr.m_numPlayers;` (136), then 175-178 read
    `mdr.m_waypoints[i]` for each player, from an array of 8 (`MAX_SLOTS`) on
    the stack.
- **Symptom:** a map whose name holds a line end writes lines of its own
  into the user's `MapCache.ini`. A cache entry with more than 8 players, or
  none set, reads past a stack array at the next start. The chain (a map's
  name sets `numPlayers`) is plausible; not tested.
- **Reproduce:** `native_damaged_files_*` `aimed` ("a name with lines of its
  own"), kind `cache`.
- **Native fix:** `maputil-name-tag`, `inimapcache-{include,empty,checked}`,
  `maputil-cache-load`, `maputil-drop-others.append`.
- **Severity:** out-of-bounds read (stack); file content injection.
  **Untrusted input:** a map's name.
- **Handoff:** batch 50, *Maps* and *MapCache.ini*.

### MAP-11. Generals' script reader: parameter counts, old conditions, kind-of index
- **Games / builds:** Generals, all builds. Zero Hour was fixed by #3578
  (d2900c927), which changed only Zero Hour's `Scripts.cpp` (the parameter
  bounds, the old condition, the kind-of index; Zero Hour's comparisons with
  the template are the original's).
- **Upstream code:** `Gen/GameLogic/ScriptEngine/Scripts.cpp`:
  - `Condition::ParseConditionDataChunk` 1658
    `pCondition->m_numParms =file.readInt();`, then 1660-1663 fill
    `m_parms[i]` for that many (`MAX_PARMS` is 12, `Scripts.h` 199).
    1665-1668: an old condition (version below 2) writes
    `m_parms[m_numParms]`, which is `m_parms[12]` for 12.
  - `ParseActionDataChunk` 2363, `ParseActionFalseDataChunk` 2490: the same
    for actions.
  - `Parameter::ReadParameter` 2174 `pParm->m_string = kindofNames[pParm->m_int];`.
  - No comparison with the template (2434, 2495: "@todo - Verify read in
    parameters with current action template"). An action with fewer
    parameters than its template returns null from `getParameter`, which
    is then dereferenced. Zero Hour compares (1744, 2599).
  - Zero Hour's checks for comparison: 1705-1707, 1718, 2254, 2482-2484.
- **Symptom:** a damaged map writes parameter pointers past `m_parms`. In
  play: seven Zero Hour mission maps (GC_LaserGeneral, MD_CHI05_END,
  MD_GLA02_CINE, MD_GLA05, MD_GLA05_END, MD_GLA05_INTRO, USA07-TaskForces)
  crash Generals as they load. VC6 reads a condition of 15,363 to 18,947
  parameters and faults at an address of each map's own (a write at 0x4 for
  three maps). Zero Hour's newer condition and action versions put a name
  key before the count, which Generals probably reads as the count (an
  inference from the code).
- **Reproduce:** `native_damaged_files_generals` kind `scripts` and the
  `aimed` script calls ("a condition of 200 parameters", "an old condition
  with no room for one more", "a kind of object past the last", "an action
  without its parameters"). The seven maps were run by hand under Wine
  (batch 51d); no committed test plays them.
- **Suggested fix:** port #3578's checks and Zero Hour's template
  comparisons to Generals' `Scripts.cpp`.
  **Native fix:** `scripts-condition-parms`, `scripts-condition-ver2`,
  `scripts-kindof-index`, `scripts-action-parms-generals`,
  `scripts-generals-fit-{condition,action,false}` with
  `scripts-generals-fit.append`.
- **Severity:** heap overflow; out-of-bounds read; null dereference.
  **Untrusted input:** maps, LAN transfer. **Security.**
- **Handoff:** batch 50, *Maps* (scripts); batch 51, "B. Shadow patches";
  batch 51d, "B" (the other seven maps); batch 51e.

### MAP-12. Script counter and flag numbers index fixed arrays unchecked
- **Games / builds:** both, all builds (not covered by #3578).
- **Upstream code:** `ScriptEngine.cpp`: the index comes from the
  parameter's `m_int` and is only compared with 0; e.g. Gen 5486
  `if (counterNdx == 0)`, 5514 `m_counters[counterNdx].value = value;`,
  5641 `m_flags[flagNdx].value = value;` (ZH 6187, 6215, 6342). The arrays
  hold 256 (`ScriptEngine.h` 214).
- **Symptom:** a map's counter or flag number reads and writes outside the
  arrays inside `ScriptEngine`.
- **Reproduce:** `native_damaged_files_*` kind `scripts` (random cases).
- **Native fix:** `scriptengine-counter-index` (9 sites),
  `scriptengine-flag-index` (2 sites).
- **Severity:** out-of-bounds write and read. **Untrusted input:** maps,
  LAN transfer. **Security.**
- **Handoff:** batch 50, *Maps* (scripts).

### MAP-13. Script actions trust their arguments
- **Games / builds:** as given per item; all builds.
- **Upstream code and symptom:**
  - (a) Both: `ScriptActions::doDisplayCinematicText` (Gen 2533, loop
    2549-2557; ZH 2610, 2626-2634): `while( *c != ':' ) c++;` and the
    loop above it read past a font string without `:` or of one character.
    The size from `atoi` goes to `getFont` unclamped. Heap read.
  - (b) Both: `TEAM_ALL_USE_COMMANDBUTTON_ON_NAMED`: the template has 2
    parameters (`ScriptEngine.cpp` Gen 3091, ZH 3589) but the dispatch
    (`ScriptActions.cpp` Gen 6955, ZH 7578) calls
    `pAction->getParameter(2)->getString()`; `getParameter` returns null
    past the count (`Scripts.h` 570-575). In Generals a map made by the
    editor crashes when the action runs, with no damage. In Zero Hour, a
    copy with 3 parameters becomes a no-op because of the 2599 compare.
  - (c) Zero Hour: `doC3CameraShake` 6303-6304: an assertion log, then
    `*way->getLocation()` for a waypoint that does not exist. Null
    dereference.
  - (d) Both: `VictoryConditions.cpp` Gen 395/404, ZH 397/406
    `hasAchievedVictory(m_players[m_localSlotNum])` with
    `m_localSlotNum = -1` (137) in a solo game. Reached by a map's
    multiplayer victory conditions and by the quit menu and the score
    screen. It reads before the array and calls through the value.
- **Reproduce:** `native_damaged_files_*` kind `scripts` (each action in
  turn); `aimed` "a camera shake at a waypoint there is not"; (d) also the
  debug matrix.
- **Native fix:** `scriptactions-cinematic-font`,
  `scriptactions-cinematic-size`, `scriptactions-all-on-named`,
  `scriptactions-shake-no-waypoint`, `victory-no-local-slot`,
  `victory-no-local-slot-defeat`.
- **Severity:** crash (null), out-of-bounds read. **Untrusted input:** maps.
- **Handoff:** batch 50, *Maps* ("Script actions on any arguments"); batch
  49, "Bugs found and fixed" 16 (the victory slot).

### MAP-14. Cave index: a negative one never ends, a large one grows a list to it
- **Games / builds:** both, all builds.
- **Upstream code:** Core `CaveSystem.cpp` `registerNewCave` 89-108:
  `while( theIndex >= m_tunnelTrackerVector.size() ) m_tunnelTrackerVector.push_back( nullptr );`.
  A negative `Int` compares as a huge unsigned number. Sources:
  `map.ini` `CaveIndex` (`CaveContain.cpp` 253), the script action
  `SET_CAVE_INDEX` (Gen ScriptActions 6863, ZH 7486, then
  `CaveContain::tryToSetCaveIndex` 272), a save (`CaveContain.cpp` 411).
  `tryToSetCaveIndex` 278 dereferences the old cave's tracker, which may be
  null.
- **Symptom:** the game hangs or runs out of memory; a null dereference.
- **Reproduce:** `native_damaged_files_*` kind `ini` cases 8, 9, 10, 12
  (90000000 and 70000, from `map.ini` and from a script).
- **Native fix:** `cavecontain-index` (up to 2^24; VC6 plays those),
  `cavesystem-switch`, `cavecontain-load-index`.
- **Severity:** hang, memory exhaustion, crash. **Untrusted input:** maps,
  `map.ini`, saves.
- **Handoff:** batch 50, *Maps*; batch 50b, "A".

### MAP-15. `map.ini` `GameData` block: the reset never ends
- **Games / builds:** both. The hang: all builds. The freed weapon bonuses:
  only builds where `GlobalData::operator=` is `= default` (not VC6, where
  it does nothing; `GlobalData.h` 598-604).
- **Upstream code:** `GlobalData.cpp` `GlobalData::reset` (Gen 1137, loop
  1146-1158, 1149 `GlobalData* next = m_next;`; ZH 1157) runs on the
  original, whose `m_next` is null, so after the map's override is deleted
  `TheWritableGlobalData` is null and
  `while (TheWritableGlobalData != m_theOriginal)` never ends.
  `newOverride` (Gen 1111, ZH 1119) copies `m_weaponBonusSet`'s pointer;
  `~GlobalData` (Gen 1070, ZH 1078) deletes it.
- **Symptom:** a map whose `map.ini` has a `GameData` block hangs the game
  when the game ends; the next game's weapon bonuses are freed memory.
- **Reproduce:** `native_damaged_files_*` kind `ini` case 0 (its `map.ini`
  has a `GameData` block); the use after free shows in the ASan tree.
- **Native fix:** `globaldata-reset-next`, `globaldata-override-bonuses`.
- **Severity:** hang; use after free (modern builds). **Untrusted input:**
  `map.ini`, LAN transfer.
- **Handoff:** batch 50, "What else was wrong", *map.ini and map.str*.

### MAP-16. `map.ini` `Locomotor =` changes a list that outlives the game
- **Games / builds:** both, all builds. Needs no damage.
- **Upstream code:** `AIUpdateModuleData::parseLocomotorSet` (Gen
  `AIUpdate.cpp` 156, clear at 176; ZH 161, 181)
  `self->m_locomotorTemplates[set].clear();` then `push_back`. The list is in
  the module data the object and its override share. `LocomotorStore::reset`
  (`Locomotor.cpp` 650-664) deletes overrides, including a locomotor the
  `map.ini` defined (marked as an override, 707-710); nothing restores the
  list.
- **Symptom:** later games keep the map's locomotors for the game's own
  object; if the `map.ini` defined the locomotor, the list points at freed
  memory. A player who played such a map before goes out of sync with one
  who did not.
- **Reproduce:** `native_damaged_files_*` kind `ini` case 0
  (`Locomotor = SET_NORMAL MapWheels` on a game object, `MapWheels` defined in
  the `map.ini`), then the next game.
- **Native fix:** `aiupdate-map-locomotors`, `locomotor-map-sets-new`,
  `locomotor-map-sets-reset`, `locomotor-map-sets.append`;
  `locomotor-template-{hold,new,done}` (49b).
- **Severity:** use after free; desync. **Untrusted input:** `map.ini`.
- **Handoff:** batch 50, *map.ini and map.str*; batch 49b, "H".

### MAP-17. `map.ini`: an object with an AI and no body; a huge radius
- **Games / builds:** both, all builds.
- **Upstream code:**
  - No body: `Object::Object` (Gen `Object.cpp` 286 and the module loop at
    345; ZH 311, 407) leaves `m_body` null; the AI then calls through
    `getBodyModule()` (e.g. `AIUpdateInterface::getCurLocomotorSpeed`, Gen
    `AIUpdate.cpp` 790; the first crash site was not pinned).
  - Radius: `PartitionData::calcMaxCoiForShape` (Gen `PartitionManager.cpp`
    2196-2198 `cells = worldToCellDist(majorRadius*2) + 1; result = cells * cells;`;
    ZH 2214) sizes the allocation at 2353-2354.
- **Symptom:** the game crashes when such an object is made (VC6 too); a
  radius of 500000 asks for gigabytes.
- **Reproduce:** `native_damaged_files_*` kind `ini` cases 1 and 11 (no body)
  and 2 (radius).
- **Native fix:** `object-ai-no-body`, `-room`, `.append` (an inactive body);
  `partition-coi-count`, `partition-coi-cells`, `gamelogic-mapini-known`,
  `gamelogic-mapini-objects` (the radius counts as 200000 at most).
- **Severity:** crash; memory exhaustion. **Untrusted input:** `map.ini`.
- **Handoff:** batch 50, *map.ini and map.str*; batch 50b, "A".

### MAP-18. `map.str` readers overrun buffers and hang; map texts used as format strings
- **Games / builds:** both (Core `GameClient/GameText.cpp`; `InGameUI.cpp`
  per game), all builds.
- **Upstream code:**
  - `readToEndOfQuote` 499: `readChar` (1438-1448) returns 0 at the file's
    end, never EOF, so `if ( ch == EOF )` (526) and the loop at 568/583 never
    end.
  - The wave name goes into `m_buffer3` (10 KB) unchecked (600-603); the
    first loop's end writes one past `m_buffer2`.
  - `m_buffer[ len ] = '\n'; m_buffer[len+1]=0;` (823-824, 1068-1069,
    1199-1200) writes `m_buffer[10240]`.
  - `parseMapStringFile` 1175 `m_mapStringInfo[listCount].label = m_buffer;`
    with no bound against the count made by `getStringCount` (799).
  - Format strings: `InGameUI::message(AsciiString label, ...)` (Gen 2261,
    `vswprintf(..., stringManagerString.str(), args)` at 2273; ZH 2296,
    2308). `ScriptActions::doDisplayText` (Gen 2517-2519, ZH 2596) passes a
    map's text as the format with no arguments.
  - Found while compiling this list, not patched: `parseMapStringFile` 1155
    (and 1024) call `readLine(m_buffer, MAX_UITEXT_LENGTH, ...)`, whose
    terminator lands at `m_buffer[10240]`.
- **Symptom:** a `map.str` that ends inside a text hangs the game; long
  texts and names write past buffers; more strings than counted write past
  the table; a map text with `%s` crashes the game when a script shows it.
- **Reproduce:** `native_damaged_files_*` kind `ini` cases 3 to 7; case 0
  shows `"Welcome, %s: 100%% of it"` as text (both games crash without the
  patches).
- **Native fix:** `gametext-quote-end`, `-wave-end`, `-map-count`,
  `-map-label`, `-line-end`, `-line-end-parse`, `-text-end`;
  `ingameui-h-message`, `ingameui-message-label`, `ingameui-message(.append)`.
- **Severity:** heap and in-object overflows; format string; hang.
  **Untrusted input:** maps, LAN transfer (`map.str` is sent). **Security.**
- **Handoff:** batch 50, *map.ini and map.str*, and "Each fix against its
  revert" (the `InGameUI` paragraph).

### MAP-19. Version-4 trigger areas in retail-compatible Generals read past the data
- **Games / builds:** Generals with `RETAIL_COMPATIBLE_CRC` (the default,
  `BaseDefines.h` 22). Introduced by upstream 64506e91f (#3634,
  2026-11-15), which reads Zero Hour's version-4 polygon triggers as the
  retail game does.
- **Upstream code:** Core `PolygonTrigger.cpp`
  `ParsePolygonTriggersDataChunk` 157-161 (the layer name is not read),
  174-175, 188-192 (points read past the chunk), 194-201 (the delete of
  small areas compiled out). Gen `Common/System/DataChunk.cpp`
  `DataChunkInput::readInt` 864-870: past the end, the short read is
  ignored and the unset local is returned (`readByte` 873-879,
  `readAsciiString` 948-952 likewise).
- **Symptom:** on a version-4 map the areas past the data are made from an
  uninitialised stack value, which is an address in VC6 (Windows 11: 0x001AF8F4
  in `-replay`; Wine: 0x0026F8C0 there, 0x0026F8D8 for a new game, 0x0026F720 in `-loadsave`). The
  shipped Twilight Flame makes 17 such areas of 1,243,392 points each (251
  MB saves). Two Windows machines whose stacks differ may build different
  games. A save does not load across start paths, even Windows' own.
- **Reproduce:** `native_retail_generals_v4_maps`
  (`Data/generals_v4_areas.txt`, `generals_v4_{shipped,water,head}.rep`).
- **Suggested fix:** decide what a past-end read should give (a fixed value)
  in every build; the retail executables' values are not known.
  **Native fix:** `polygontrigger-v4-begin`, `-v4-head`, `-v4-points`,
  `-points`, `-link`, the compact form `polygontrigger-h-repeats` and
  others (VC6's list, kept compact; a fixed stand-in 0x0012F900).
- **Severity:** uninitialised read; huge allocations; unportable saves.
  **Untrusted input:** maps.
- **Handoff:** batch 51, "C"; batch 51b, "For upstream"; batch 51c, "A";
  batch 51d, "B"; batch 51e, "A" and "E".

### MAP-20. A river's start outside its points
- **Games / builds:** both (Core, W3D client), all builds.
- **Upstream code:** `W3DWater.cpp` `drawRiverWater` 2341-2560: 2433-2434
  `innerNdx = pTrig->getRiverStart(); outerNdx = innerNdx+1;`; 2457 returns
  past the end; the loop 2465-2475 counts `innerNdx` down. `getPoint`
  clamps every index.
- **Symptom:** a negative start (World Builder leaves such starts) draws the
  river from the wrong points, with infinite texture coordinates; at
  `INT_MIN` the decrement overflows. No out-of-bounds access found.
- **Reproduce:** `native_damaged_files_*` `aimed` "a river from a point there
  is not" (the headless reader); the W3D patch was reverted by hand (50b).
- **Native fix:** `w3dwater-river-start`, `w3dwater-river-none`.
- **Severity:** cosmetic (and signed overflow). **Untrusted input:** maps.
- **Handoff:** batch 50b, "A" and "Open".

### MAP-21. Replay string readers write one past their 1024 characters
- **Games / builds:** both, all builds.
- **Upstream code:** `Common/Recorder.cpp` `readAsciiString` (Gen 1294, ZH
  1297): `char str[1024]`;
  `while (index < 1024 && str[index] != 0) { ++index; ... str[index] = c; }`
  (Gen 1304, ZH 1307) writes `str[1024]`. `readUnicodeString` (Gen 1266,
  ZH 1269; loop at 1276 / 1279) does the same with `WideChar`.
- **Symptom:** a replay header text of 1024 characters or more writes one
  byte (two for the wide text) past a stack buffer.
- **Reproduce:** `native_damaged_files_*` `aimed` replay "options of 5000
  characters".
- **Native fix:** `recorder-read-ascii` (the port rewrote its own
  `readUnicodeString` in the tree).
- **Severity:** stack overflow (1-2 bytes). **Untrusted input:** shared
  replays. **Security.**
- **Handoff:** batch 50, *Replays*.

### MAP-22. A replay's CRC interval of 0 divides by zero
- **Games / builds:** both, all builds.
- **Upstream code:** `GameInfo.cpp` 1205-1207 takes `C=` with `atoi`;
  `GameLogic.cpp` Gen 3268 / ZH 3780
  `(m_frame % TheGameInfo->getCRCInterval()) == 0`. A LAN host's game options
  go through the same parser (not checked).
- **Symptom:** the game crashes playing such a replay.
- **Reproduce:** `aimed` "a CRC every 0 frames" (refused), "-1" (plays).
- **Native fix:** `recorder-header-interval`.
- **Severity:** crash. **Untrusted input:** replays.
- **Handoff:** batch 50, *Replays*; batch 50b, "A".

### MAP-23. Replay commands reach the logic unchecked; the replay camera's cursor index
- **Games / builds:** both, all builds.
- **Upstream code:** `Recorder.cpp` `appendNextCommand` (Gen 1435, ZH
  1438): any message type is appended to the command list.
  `GameLogic::onSetReplayCamera` (Core `GameLogicDispatch.cpp` 2342) passes
  the recorded cursor to `Mouse::setCursor`, which takes
  `&m_cursorInfo[ cursor ]` (`Mouse.cpp` 1354).
- **Symptom:** a replay can give orders no interface gives; a cursor out of
  range reads outside `m_cursorInfo`. What other out-of-range message types
  do on Windows was not worked out. A position read from an argument of
  another type reads stale union bytes (nondeterministic, not out of
  bounds).
- **Reproduce:** `native_damaged_files_*` kind `replay`.
- **Native fix:** `recorder-command` (`Common/NativeCommandCheck.h`: types
  outside the network range, positions and angles from arguments of another
  type, the camera's cursor); `recorder-read-*` set each value when the
  file ends. Values themselves are not refused (batch 50b's rule).
- **Severity:** out-of-bounds read; unchecked commands. **Untrusted input:**
  replays.
- **Handoff:** batch 50, *Replays*; batch 50b, "A".

### MAP-24. A replay whose commands end early leaves its start pending
- **Games / builds:** both, all builds.
- **Upstream code:** Core `GameLogicDispatch.cpp` `GameLogic::clearGameData`
  252 (291-292) never clears `m_startNewGame`.
- **Symptom:** a replay whose commands end before its map is loaded leaves
  that start pending, and the next replay of the same `-replay` run starts
  on top of it. What follows on Windows was not worked out. Related: the
  recorded difficulty is used as an index
  (`Player::friend_applyDifficultyBonusesForObject`, Gen `Player.cpp` 3329,
  3352); whether a replay reaches it was not confirmed.
- **Reproduce:** `aimed` "no commands", "of a map there is not".
- **Native fix:** `gamelogicdispatch-pending-start`, `recorder-difficulty`,
  `replaysimulation-refused` (a missing map is an error).
- **Severity:** wrong state. **Untrusted input:** replays.
- **Handoff:** batch 50, *Replays*.

---

## Network

The game looks at no sender's address (NET-1): whoever can send a UDP
datagram to a player's game port can send what a player in a known slot
sends. That makes the other network entries remote. A received map's
heap overflow is MAP-1. The LAN tests named below are
`native_retail_{zh,generals}_w3d_lan_<scenario>` (`Tests/Native/lan_test.py`;
namespaces on one machine, no real network); `orders` runs in non-debug,
non-ASan trees only.

### NET-1. A datagram is trusted by the player number inside it
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/GameEngine/Source/GameNetwork/Transport.cpp`
  `doRecv` 275-385 accepts any packet with the magic number and CRC
  (`isGeneralsPacket` 427-446; the only obfuscation is a fixed XOR,
  `decryptBuf` 54-66); the address is stored (370-371) and never compared.
  `ConnectionManager::processNetCommand` 519-637 checks only the slot in the
  command (532, 536).
- **Symptom:** a host that is no player can speak for any player: a forged
  `DISCONNECTPLAYER` removes a player at the receiving client only (handled
  at once, 566-569 → `DisconnectManager::disconnectPlayer` 570-605), which
  splits the match; frame-synchronised commands work with a `FRAMEINFO`.
- **Reproduce:** the LAN test `hostile` forges commands in a player's name
  (from that player's own address; the stranger case is shown by the code).
- **Suggested fix:** compare the sender's address with the slot's. The port
  did not add it: behind NAT, or a router that changes the source port, the
  check can refuse a real player (online play uses the same
  `ConnectionManager`).
- **Native fix:** none (on purpose).
- **Severity:** denial of service; desync; the way in for NET-2 to NET-7.
  **Untrusted input:** any datagram. **Security.**
- **Handoff:** batch 49, "What is refused from a peer"; batch 49b, "I".

### NET-2. A transferred file can be written outside its map's folder
- **Games / builds:** both, all builds.
- **Upstream code:** `ConnectionManager::processFile` 783-896 writes
  `msg->getRealFilename()` (791, opened at 853). Nothing checks that a
  transfer was announced or expected. The extension list (60-90) and
  `hasValidTransferFileContent` 132-200 (sizes only;
  `case TransferFileType_Map: break;`) are the checks.
  `portableMapPathToRealMapPath` (`GameState.cpp` 939-980, both games) keeps
  the last two parts of the path and refuses anything outside the base
  folder (#1058, 887892d4f).
- **Symptom:** `..` is refused since #1058, so `Options.ini` cannot be
  written (batch 49's text overstates this for Windows). Still possible:
  `UserData\Maps\.\MapCache.ini` (the user's map cache, any text up to
  2 MiB; see MAP-10); `Maps\FOLDER\FILE.ext` in the install's `Maps` folder
  (an official map's `map.ini`, if the folder is writable); files in the
  `Save` folder.
- **Reproduce:** LAN test `hostile` (23 names: `.`, `..`, `Save\`, `Maps\`,
  drives, streams, control characters; only `Maps\FOLDER\FILE` of the user's
  data may be written).
- **Native fix:** `connectionmanager-receive-folder`
  (`Core/GameEngine/Source/GameNetwork/NativeNetGuard.cpp`,
  `mayReceiveNativeMapFile`).
- **Severity:** file overwrite (limited). **Untrusted input:** any datagram
  with a connected slot's number. **Security.**
- **Handoff:** batch 49, "Bugs found and fixed" 5.

### NET-3. `PLAYERLEAVE` with a slot of 8 or more writes through the wrong pointer
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `ConnectionManager::processPlayerLeave` 1069-1100:
  `UnsignedByte playerID = msg->getLeavingPlayerID();` (1070), then
  `m_connections[playerID]->setQuitting();` (1073) and
  `m_frameData[playerID]->setQuitFrame(...)` (1078), unbounded
  (`disconnectPlayer` is bounded, 1840). In `ConnectionManager.h` 181-193,
  index 8 of `m_connections` is `m_transport` and of `m_frameData` is
  `m_pendingCommands`; 9 to 255 are whatever follows. Called from
  `Network::processFrameSynchronizedNetCommand` 633-634.
- **Symptom:** memory corruption on every client that handles the command.
- **Reproduce:** LAN test `hostile` (slots 8, 77, 200 and 255).
- **Native fix:** `connectionmanager-usable` (`NativeNetGuard.cpp`,
  `isNativeNetCommandUsable`).
- **Severity:** memory corruption (write). **Untrusted input:** any datagram.
  **Security.**
- **Handoff:** batch 49, "Bugs found and fixed" 6 (which also names
  `DESTROYPLAYER`, `DISCONNECTPLAYER`, `DISCONNECTVOTE`: see "Fixed upstream").

### NET-4. `RUNAHEAD` with a frame rate of 0 divides by zero
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Network::processRunAheadCommand` 655-668:
  `time_t frameGrouping = (1000 * m_runAhead) / m_frameRate;` (658); also
  `timeForNewFrame` 786 `m_perfCountFreq / m_frameRate`. Nothing checks that
  the sender is the packet router.
- **Symptom:** every client that obeys it crashes.
- **Reproduce:** LAN test `hostile` (`run_ahead`, "a frame rate of 0 is not
  obeyed"; a run-ahead from another player is obeyed).
- **Native fix:** `connectionmanager-usable`. Run-ahead values themselves
  are obeyed, as Windows does.
- **Severity:** crash. **Untrusted input:** any datagram. **Security.**
- **Handoff:** batch 49, "Bugs found and fixed" 6.

### NET-5. Two wrappers of one command dereference null
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `NetCommandWrapperList.cpp` `getReadyCommands`
  193-218: `NetCommandRef *ret = retlist->addMessage(msg->getCommand());`
  (205), then `ret->setRelay(...)` (206). `NetCommandList::addMessage`
  returns null for a command already in the list (`NetCommandList.cpp`
  213-219, 246-251). Not analysed fully: no null check of `msg` at 205;
  a node sized by the peer (`NEW UnsignedByte[m_totalDataLength]`, 51);
  `numChunks` 0 completes a node at once.
- **Symptom:** the client crashes.
- **Reproduce:** LAN test `hostile` ("two wrappers that bring one and the
  same command, in one datagram"; "a wrapper's numbers").
- **Native fix:** `netcommandwrapperlist-repeated`.
- **Severity:** crash. **Untrusted input:** any datagram. **Security.**
- **Handoff:** batch 49, "Bugs found and fixed" 8.

### NET-6. `normalizeAngle` never ends for angles of 2^27 and more
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/GameEngine/Source/Common/System/GameCommon.cpp`
  `normalizeAngle` 54-68: `while (angle > PI) angle -= 2*PI;` (61-62) and
  the same upwards (64-65); only NaN is caught. From 2^27 a float does not
  change when 2π is subtracted; infinity never does. Example path: an order
  `MSG_DOZER_CONSTRUCT` (`GameLogicDispatch.cpp` 1916
  `angle = msg->getArgument( 2 )->real;`) → `BuildAssistant::buildObjectNow`
  → `Thing::setOrientation` (`Thing.cpp` 245). A map object's angle reaches
  it too.
- **Symptom:** a hostile player's order (or a map object) with such an angle
  hangs every client that carries it out; the others get the disconnect
  screen. VC6 hangs on 3e9.
- **Reproduce:** LAN test `orders` (16 kinds; NaN, ±inf, ±1e30, ±3e9);
  `native_retail_{zh,generals}_far_orders` (below 1e8).
- **Native fix:** `normalizeangle-large` (outside ±2^27 through `fmod`;
  infinity gives 0). Between 1e8 and 2^27 the result is VC6's.
- **Severity:** hang. **Untrusted input:** a player's orders, any datagram
  (NET-1), maps. **Security.**
- **Handoff:** batch 49, "Orders no interface can give"; batch 50, *Maps*;
  batch 50b, "A".

### NET-7. A match accepts every game message type (retail-compatible builds)
- **Games / builds:** both (Core), builds with `RETAIL_COMPATIBLE_CRC` (the
  default).
- **Upstream code:** `Network::RelayCommandsToCommandList` 586ff:
  `#if RETAIL_COMPATIBLE_CRC` (597)
  `TheCommandList->appendMessage(gmsg->constructGameMessage());` (598);
  only the `#else` branch checks `isMessageTypeWithinNetworkRange` (452-454,
  added by #2708, 5a4187cea).
- **Symptom:** a peer can send message types no network client sends (what
  each does when dispatched was not worked out). Every client must take the
  same commands to stay in step, so a check must be the same in every
  build of a match.
- **Reproduce:** none committed for this path.
- **Native fix:** none.
- **Severity:** unchecked commands. **Untrusted input:** players, any
  datagram (NET-1). **Security** (unassessed impact).
- **Handoff:** batch 49, "Not done, open".

### NET-8. The lobby applies old messages over newer ones
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `LANAPI.cpp` `LANAPI::update` 318-435: the loop (342)
  clears each handled slot (430), stops at the first empty one (432-434),
  and ends at once when `LANbuttonPushed` is set by `OnGameJoin` or
  `OnHostLeave` (`LANAPICallbacks.cpp` 521, 553), leaving messages behind.
  The lobby's shutdown receives again (`RequestLobbyLeave`, 1085-1094), and
  `Transport::doRecv` (364-375) puts new datagrams into the first empty
  slots, ahead of the old ones.
- **Symptom:** old game settings applied over newer ones: a guest starts the
  match with stale settings, out of sync from frame 1. A line of chat came
  out before 140 older ones. It happens under load without an attacker
  (the `direct` test met it once).
- **Reproduce:** LAN test `inbox` (`native_retail_*_w3d_lan_inbox`: 40 chat
  lines in order; joins with 100 messages ahead and 20 behind); `lobby`.
- **Native fix:** `lanapi-inbox-order`, `lanapi-inbox-taken`
  (`NativeNetGuard.cpp`, `takeNativeLANMessage`: each message is taken out of
  the buffer before it is handled).
- **Severity:** desync. **Untrusted input:** no (LAN traffic makes it
  likelier).
- **Handoff:** batch 49, "Bugs found and fixed" 17; batch 49b, "D" and "I".

### NET-9. The game-start message is sent once, without a resend
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `LANAPI::RequestGameStart` 800-812: one
  `sendMessage(&msg); m_transport->update();` (808-809), no acknowledgement.
- **Symptom:** a guest whose datagram is lost stays in the lobby while the
  others wait for it in the match.
- **Reproduce:** the LAN tests' lossy namespaces (by hand).
- **Native fix:** none (kept, as the original's behaviour).
- **Severity:** stall. **Untrusted input:** no.
- **Handoff:** batch 49, "The original's behaviour, kept" and "Not done,
  open".

### NET-10. `UDP::GetStatus` never reports a lost address
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `GameNetwork/udp.cpp` `UDP::GetStatus` 324-385: the
  Windows switch (329-354) has no `WSAEADDRNOTAVAIL` case and returns the raw
  code (352-353), so `Transport::update`'s
  `GetStatus() == UDP::ADDRNOTAVAIL` (177; `udp.h` 82) is never true.
  `LANAPI` uses it to show its socket error (335-339).
- **Symptom:** an address taken away while the lobby is open is not
  noticed; the lobby hears nobody. What WinSock returns then was not tested.
- **Reproduce:** LAN test `lobbies` ("an address replaced with the lobby
  open"; native: `ENETUNREACH`).
- **Native fix:** `udp-status-address` (the mapping), `udp-address-gone`
  (native only).
- **Severity:** low. **Untrusted input:** no.
- **Handoff:** batch 49b, "E" and "I".

### NET-11. Generals' INI CRC is no longer retail 1.08's (#2143): LAN joins refused both ways
- **Games / builds:** Generals, all builds (VC6 too). Zero Hour is not
  affected: its reader was already the one #2143 kept.
- **Upstream code:** `Core/GameEngine/Source/Common/INI/INI.cpp`
  `INI::readLine` 454-520: the line it hands out is CRC'd as it is
  (`s_xfer->xferUser( m_buffer, strlen( m_buffer ) )`, 518); the INI CRC
  is that XferCRC over the files Generals' `GameEngine::init` loads with it
  (`Gen/Common/GameEngine.cpp` 502). Upstream's 9be5485a4 (#2143, "Simplify,
  optimize and merge INI read line buffer implementation", 2026-01-23) gave
  Generals Zero Hour's reader. Generals' own (`9be5485a4^`) ran `isspace`
  over each character, so the newline became a space that stayed at the
  end of the CRC'd line (only a comment's characters became terminators),
  and changed only `isspace`'s characters to spaces; the merged one ends
  the line at the newline and changes every character from 1 to 31
  (496). The parsed values are the same; the CRC'd bytes are not.
- **Symptom:** on the retail data (the Steam install) this source computes
  0x98FA8CC7, and so does its VC6 build, where retail Generals 1.08 sends
  0x772766FB (the header of all six Generals 1.08 replays of
  `GeneralsReplays`). A Generals LAN host compares the joiner's INI CRC
  (`LANAPIhandlers.cpp` `handleRequestJoin` 291): a retail 1.08 player and a
  build of this source refuse each other ("Game has detected a mismatch").
  GameSpy greys the other's games and rooms (`LobbyUtils.cpp` 290, 528), and
  a retail replay plays with the "different INI" warning (`Gen/Common/Recorder.cpp`
  1066, 1153). Since #965 (9a1b76171) VC6 builds fake the retail
  executable's CRC to join retail players; #2143 undid that for Generals.
- **Reproduce:** the INI CRC of a VC6 build against a retail replay's
  header (or a LAN join of retail 1.08). The port computes both: its
  `NativeINIRetailCRC.cpp` CRCs each line as the original reader gave it and
  gets 0x772766FB on the Steam install (`native_retail_generals_w3d_lan_builds`
  pins it); a Python emulation of both readers over the archives agrees
  file by file (batch 52 review).
- **Suggested fix:** in Generals, CRC the line as the original reader did
  (append a space for the newline unless the line had a comment; change
  only `isspace`'s characters), at least under `RETAIL_COMPATIBLE_CRC`.
  No INI file of the retail data has a byte above 127 or another control
  character outside a comment, so that is the only difference there.
- **Native fix:** `ini-retail-crc-start`, `ini-retail-crc-line`,
  `gameengine-ini-retail-{begin,end}` with `NativeINIRetailCRC.cpp`: the
  second CRC, which a native LAN host accepts from a known Windows build
  and a native guest asks with (`NativeLANBuild.cpp`). `m_iniCRC`, replays
  and GameSpy are unchanged.
- **Severity:** retail incompatibility. **Untrusted input:** no.
- **Handoff:** batch 52b, "B" (found by the batch 52 review).

### NET-12. Lobby messages carry uninitialised stack bytes, broadcast
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/GameEngine/Source/GameNetwork/LANAPI.cpp` and
  `LANAPIhandlers.cpp`: each lobby message is a `LANMessage` local (LANAPI.cpp
  142, 520, 536, 615, 635, 668, 682, 718, 737, 750, 789, 805, 829, 848, 1048,
  1087, 1300; LANAPIhandlers.cpp 47, 64, 200, 268), filled field by field
  (`fillInLANMessage` 1075-1083 copies strings with `wcslcpy` and
  `strlcpy`, which stop at the terminator), and
  `LANAPI::sendMessage` (180-205) sends all `sizeof(LANMessage)` (471)
  bytes: the union past the member used, every string past its end, the
  padding.
- **Symptom:** whatever the stack held goes out, most of it by broadcast to
  the whole LAN. The VC6 build under Wine sent 134 to 204 nonzero bytes in
  a join request's tail (batch 52 review, live). Natively, before the fix,
  up to 308 bytes of a `LOBBY_ANNOUNCE`, with addresses of the heap, the
  stack and loaded libraries (it defeats address randomisation); no stack
  canary was seen.
- **Reproduce:** listen on the lobby port (8086) and look at the bytes
  past each message's fields (`lan_wire.used`); LAN test `builds` checks
  every message the native client sends, and `windows` notes what a VC6
  client sends.
- **Suggested fix:** zero each `LANMessage` before filling it (or give it a
  constructor that does).
- **Native fix:** `lanapi-zero-msg`, `lanapi-zero-reply` (every message
  zeroed when declared).
- **Severity:** information leak. **Untrusted input:** no; anyone on the
  LAN receives the broadcasts.
- **Handoff:** batch 52b, "F" (found by the batch 52 review).

### NET-13. A join takes any `JOIN_ACCEPT`: another host's, or a late one for another game
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/GameEngine/Source/GameNetwork/LANAPIhandlers.cpp`
  `LANAPI::handleJoinAccept` 433-481: with a join pending
  (`m_pendingAction == ACT_JOIN`) the only other check is that the message
  names this machine as the player (`GameJoined.playerIP == m_localIP`, 435).
  Neither the sender nor `GameJoined.gameIP` is compared with the game that
  was asked for; the game is looked up by the name in the message (439), and
  a name not in the list ends the join with `RET_UNKNOWN` (444) or, in
  a debug build, stops at the `DEBUG_CRASH` before it. `handleJoinDeny`
  (483) has the same check only: a late refusal ends the next join.
- **Symptom:** ask host A for a game, give up (the request times out after
  `m_actionTimeout`, or the player leaves the list), ask host B. A's
  answer comes now: with A's game still listed the player enters A's game,
  while B, which accepts a moment later, holds a slot for a player who never
  shows; with A's game gone from the list the join to B fails, although
  B accepts it. The same with one host: A closes its game and makes another,
  the player asks for that one, and A's answer for the first comes now.
- **Reproduce:** a host that answers `REQUEST_JOIN` later than the guest's
  time limit, and a second one. LAN test `builds` does it with written
  messages ("late accept" cases: A listed, A gone, an accept from B's address
  for A's game and the other way round, the same host's last game listed and
  gone).
- **Suggested fix:** remember the address and the name of the game asked for in
  `RequestGameJoin` and ignore an accept (and a refusal) unless `senderIP` and
  `gameIP` are that address, and an accept unless `gameName` is that name: it
  is the host's address and a creation seed (`RequestGameCreate`), the same
  string in the announcement and in the accept. Most refusals leave their
  `gameName` unset (NET-12), only `RET_GAME_FULL`'s names the game.
- **Native fix:** `lanapihandlers-join-answered` with
  `nativeLANJoinAnswered` (`NativeLANBuild.cpp`): sender and game address
  must be the asked host's, and the name the asked game's (batch 53c); an
  earlier request's accept for the same game is still taken. (Refusals:
  `lanapihandlers-join-retry`, batches 52b and 52c; a full game's by its name,
  53c.)
- **Severity:** wrong state, failed join. **Untrusted input:** datagram (any
  machine on the LAN can end or redirect a join it sees asked).
- **Handoff:** batches 53b and 53c (found by reviews of batches 53 and 53b).

---

## Logic

### LOG-1. `Locomotor::moveTowardsPositionTreads` reads `relAngle` unset
- **Games / builds:** both, all builds.
- **Upstream code:** `GameLogic/Object/Locomotor.cpp` (same lines in both
  games) `moveTowardsPositionTreads` 1282-1290: `Real relAngle ;`,
  `rotateTowardsPosition(obj, goalPos, &relAngle);`, then
  `WWMath::Fabs( relAngle )`. `rotateObjAroundLocoPivot` returns at 2253
  (`if (WWMath::Fabs(dx)<0.1f && WWMath::Fabs(dy)<0.1f) return TURN_NONE;`)
  before it sets the angle (2257, 2295).
- **Symptom:** when a tank's turning point comes within 0.1 of its goal, its
  speed follows what the stack holds; two builds, or two machines, can part.
  VC6 finds a heap address there (0x06B41D48 to 0x0A49AAD0 in the Windows
  replays), which gives 0's result for any bits up to 0x32C90FDB (about
  813 MB into the process), so today's heaps agree.
- **Reproduce:** Zero Hour replay `15-07-24_2v2v2_...` (GeneralsReplays),
  frames 12610-12710; `native_retail_zh_windows_replays`,
  `native_shadow_vc6_sites`. An -O2 build with
  `-ftrivial-auto-var-init=pattern` showed no other unset local reaches the
  logic in the 16 replays.
- **Suggested fix:** `Real relAngle = 0.0f;` (VC6's result as long as the
  heap stays low). **Native fix:** `locomotor-treads-rel-angle`.
- **Severity:** uninitialised read; desync risk. **Untrusted input:** no.
- **Handoff:** batch 49, "Bugs found and fixed" 15; batch 49b, "B" and
  "I"; batch 51b, "A".

### LOG-2. `AIAttackState::update` compares a freed Weapon's address
- **Games / builds:** both, all builds.
- **Upstream code:** `GameLogic/AI/AIStates.cpp` `AIAttackState::update`
  (ZH 5626, Gen 5419), compare at ZH 5721 / Gen 5508:
  `if (m_lockedWeaponOnEnter != nullptr && m_lockedWeaponOnEnter != curWeapon) return STATE_FAILURE;`.
  `WeaponSet::updateWeaponSet` (ZH 320, Gen 312) deletes each slot's Weapon
  and makes it again at once (ZH 339/344, Gen 331/336).
- **Symptom:** whether an attack with a locked weapon goes on depends on the
  allocator giving the new Weapon the old address. The game's pools and
  VC6's heap do; ASan's quarantine does not, and three Zero Hour replays
  (00-03-45, 00-41-30, 366648) leave their CRC pins.
- **Reproduce:** the ASan replay tests with the quarantine on
  (`native_retail_zh_windows_replay_asan_*`; `gameengine.cmake` runs those
  three with `QUARANTINE_OFF`).
- **Native fix:** none (the engine is unchanged).
- **Severity:** logic depends on a dangling pointer's value (no
  dereference). **Untrusted input:** no.
- **Handoff:** batch 51b, "C" and "For upstream".

### LOG-3. `Object::onDestroy` reads a freed tunnel
- **Games / builds:** the cause is Generals with `RETAIL_COMPATIBLE_CRC`;
  the read is in both games.
- **Upstream code:** Gen `GameLogic/Object/Object.cpp` `onDestroy` 720: 724
  `if( m_containedBy && m_containedBy->getContain() )`, 728 (under
  `#if RETAIL_COMPATIBLE_CRC`)
  `if (!TheGameLogic->findObjectByID(m_containedBy->getID()))`; upstream's
  own comment (735) calls it "a limited workaround" that "cannot detect
  reuse of the freed memory" (#3308, 090934812; extended to Zero Hour by
  #3542, a4ac54b83; ZH `onDestroy` 790-808). The cause in Generals:
  `TunnelContain::onCapture` is compiled out (Gen `TunnelContain.cpp` 403),
  so a surrender moves a tunnel without updating its tracker.
- **Symptom:** the check reads the freed pool block: the old tunnel until
  the block is handed out again, then the object that took it.
- **Reproduce:** Generals replay `20_51_02_2v2v2_mp3_...` near frame 24630;
  `native_retail_generals_windows_replay_asan_20_51_02_quarantine` expects
  exactly this report (`heap-use-after-free ... Object::onDestroy`).
- **Native fix:** none: a guard would pick one of the two outcomes and
  differ from VC6 in the other.
- **Severity:** use after free (read). **Untrusted input:** no.
- **Handoff:** batch 51b, "D" and "For upstream".

### LOG-4. `Pathfinder::moveAllies` walks a freed path (retail-compatible pathfinding)
- **Games / builds:** both (Core), with `RETAIL_COMPATIBLE_PATHFINDING`
  (the default, `GameDefines.h` 132-134).
- **Upstream code:** `Core/GameEngine/Source/GameLogic/AI/AIPathfind.cpp`
  `Pathfinder::moveAllies` 6421: the loop at 6453 walks `path`;
  `otherObj->getAI()->aiMoveAwayFromUnit(obj, CMD_FROM_AI);` (6527) can
  destroy that path when the ally is an outer caller. Upstream's fix (#3332,
  1abf73d5d) is compiled only under `#if !RETAIL_COMPATIBLE_PATHFINDING`
  (6439-6441, 6512-6524).
- **Symptom:** the next `node->getPrevious()` reads freed pool memory.
- **Reproduce:** Zero Hour replay `15-07-24` under ASan (with the quarantine
  off, a heap-buffer-overflow at check 502 of 855); left out of the ASan
  replay tests (`gameengine.cmake`).
- **Suggested fix:** a form of #3332 that keeps retail's results.
  **Native fix:** none.
- **Severity:** use after free (read). **Untrusted input:** no.
- **Handoff:** batch 51b, "C"; "Open items from reviews";
  `headless-milestone.md`, "Retail coverage".

### LOG-5. `WeaponStore::newOverride` makes a copy nothing uses or frees
- **Games / builds:** both, all builds (since the original code).
- **Upstream code:** `GameLogic/Object/Weapon.cpp` `newOverride` ZH
  1699-1710 / Gen 1564-1575:
  `wt = newInstance(WeaponTemplate); (*wt) = (*weaponTemplate); wt->friend_setNextTemplate(weaponTemplate); return wt;`.
  The copy is never registered (`m_weaponTemplateVector`, the hash map), so
  `reset()` never frees it. Its default copy shares `m_extraBonus` and has
  the original as its next template, so deleting it (`~WeaponTemplate` ZH
  334-340) would free the original and the shared bonus set. Read in the
  code, not tested: `parseWeaponBonusSet` (ZH 349-357) reuses an existing
  `m_extraBonus`, so a `WeaponBonus` line in an override may change the
  original's set for good.
- **Symptom:** a `map.ini` weapon override has no effect, and leaks some KB
  each time the map starts or loads (Zero Hour's USA 4 and GLA 4, many of
  Generals' missions).
- **Reproduce:** LeakSanitizer at the end of a campaign run in the ASan tree.
- **Suggested fix:** register the override, as other stores do. It changes
  the game (overrides would take effect).
- **Native fix:** none.
- **Severity:** leak; latent double free. **Untrusted input:** `map.ini`.
- **Handoff:** batch 48c, "Open"; "Open items from reviews".

### LOG-6. `AIStateMachine::clear` drops its goal squad without freeing it
- **Games / builds:** both, all builds.
- **Upstream code:** `AIStates.cpp` `AIStateMachine::clear` (Gen 1020, ZH
  1025): `m_goalSquad = nullptr;` (Gen 1025, ZH 1030). The squads come from
  `newInstance( Squad )` in `setGoalTeam` / `setGoalSquad` /
  `setGoalAIGroup` (Gen 1068/1078/1088, ZH 1073/1083/1093); the destructor's
  `deleteInstance(m_goalSquad)` (Gen 731, ZH 736) never sees them.
- **Symptom:** leaks (Generals' first USA mission: 18 squads, 1440 bytes).
- **Reproduce:** `native_retail_generals_w3d_campaign`
  (`Data/w3d_campaign_generals.lsan.expect` had them until batch 46).
- **Native fix:** `aistates-clear-goal-squad`
  (`deleteInstance(m_goalSquad); m_goalSquad = nullptr;`).
- **Severity:** leak. **Untrusted input:** map scripts.
- **Handoff:** `headless-milestone.md`, batch 39b, finding 9; batch 46.

### LOG-7. `joinTeam` can leave an AI state machine without a state
- **Games / builds:** both, all builds.
- **Upstream code:** `AIUpdate.cpp` `AIUpdateInterface::joinTeam` (ZH 2542,
  Gen 2493) clears the machine (ZH 2552, Gen 2503) and sets a state only
  inside `if (other) {` (ZH 2578, Gen 2529). Called by `AIPlayer` for a
  finished reinforcement (ZH `AIPlayer.cpp` 2851, Gen 2518).
- **Symptom:** a debug build asserts "State machine has no current state"
  at every update of the unit (`StateMachine.cpp` 471); release returns
  `STATE_FAILURE`. A save of such a unit does not round-trip: Zero Hour's
  `StateMachine::xfer` gives it a state, Generals' throws.
- **Reproduce:** the save scenarios' `jointeam` action
  (`Data/saveload_scenarios.txt`); the driver counts the assertion
  (`kStatelessUpdateAssertion`).
- **Native fix:** on the save side only: `statemachine-save-no-heal`,
  `statemachine-save-default-id`, `statemachine-save-no-current`.
- **Severity:** debug assertion loop; save mismatch. **Untrusted input:**
  no.
- **Handoff:** batch 46e, "The items" 4 and 6; "Open items from reviews".

---

## Interface and client

### UI-1. `W3DDisplay::draw` never returns for a halted game in a frozen-time camera move
- **Games / builds:** both (Core), all builds. Introduced upstream: the
  camera's steps became time-based in e022dc5b1 (#1528) and 9629e65ca
  (#3143); the retail games moved a fixed step per pass.
- **Upstream code:** `Core/GameEngineDevice/Source/W3DDevice/GameClient/W3DDisplay.cpp`
  `W3DDisplay::draw` 1922: `freezeTime = TheFramePacer->isTimeFrozen()`
  (2015), the loop from 2056 `do {` to
  `} while (freezeTime && !TheTacticalView->isCameraMovementFinished());`;
  the break at 2205 checks script freezes and a paused game, not a halted
  one. `W3DView::updateCameraMovements` (1286) gets a time step of 0 while
  halted (`FramePacer.cpp` 210-213). In a network game "halted" is
  `TheNetwork->isStalling()` (ZH `GameEngine.cpp` 325-338), evaluated only
  in `GameEngine::update`, which the loop never returns to.
- **Symptom:** a network stall during a scripted camera movement that
  freezes time hangs the client (read in the code; not run on Windows). In
  single player, a pause that ended between two updates did the same
  natively.
- **Reproduce:** `native_retail_{zh,generals}_w3d_saveload`, its `campaign`
  kind (`Tests/Native/Headless/w3d_saveload.cpp`): the pause between two
  updates in the second mission's opening scene.
- **Native fix:** `w3ddisplay-halted-loop` (`|| TheFramePacer->isGameHalted()`).
- **Severity:** hang. **Untrusted input:** a multiplayer map's scripts and
  network lag.
- **Handoff:** batch 48b, "What a player would notice" 1.

### UI-2. Any control bar refresh wipes the beacon text being typed
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/.../GUI/ControlBar/ControlBarBeacon.cpp`
  `ControlBar::populateBeacon` 44, 63
  `GadgetTextEntrySetText( textEntryWin, beacon->getDrawable()->getCaptionText() );`,
  run again by `switchToContext(CB_CONTEXT_BEACON)` (`ControlBar.cpp` 2326)
  whenever `m_UIDirty` is set (1541-1543, `markUIDirty` 134).
- **Symptom:** a player's half-typed beacon text goes back to the caption
  whenever any structure finishes or an ally places a beacon.
- **Reproduce:** `native_retail_generals_w3d_lan_games` (the test now types
  and presses Return in one frame).
- **Native fix:** none.
- **Severity:** cosmetic. **Untrusted input:** no (other players' ordinary
  actions).
- **Handoff:** batch 51d, "C"; "For upstream".

### UI-3. `W3DShroud::init` run twice loses its first buffer
- **Games / builds:** both, all builds since ccd876661 (#2677, the "@tweak
  xezon 31/12/2025" in `W3DView::updateTerrain`); not in retail.
- **Upstream code:** `W3DShroud.cpp` (both games) `init` 110: an assertion
  (112), then `m_shroudData = new UnsignedShort[srcWidth*srcHeight];` (157).
  `W3DView::updateTerrain` (Core `W3DView.cpp` 3753) calls
  `setTerrainDrawSize` (3761) → `HeightMapRenderObjClass::setTerrainDrawSize`
  (`HeightMap.cpp` 1170) resets the shroud (1201-1202) and
  `initHeightData` (1205) initialises it again for the old map after the
  game's terrain reset; the shell map's load then initialises it without a
  reset.
- **Symptom:** 15000 bytes leak when a Generals mission is left for the
  shell map; a debug build asserts "ReAcquire of existing shroud textures".
- **Reproduce:** `native_retail_generals_w3d_campaign`
  (`Data/w3d_campaign_generals.lsan.expect`: `W3DShroud::init 1 15000`).
- **Native fix:** none.
- **Severity:** leak; debug assertion. **Untrusted input:** no.
- **Handoff:** `headless-milestone.md`, batch 39b, finding 9.

### UI-4. `GadgetListBox` moves rows with overlapping `memcpy` and reads one past
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/GameEngine/Source/GameClient/GUI/Gadget/GadgetListBox.cpp`:
  `removeSelection` 222-223
  `memcpy( &list->selections[i], &list->selections[(i+1)], ((list->listLength - i) * sizeof(Int)) );`
  overlaps and reads `selections[listLength]`, one past the allocation
  (2428); the value is then overwritten (226). `GLM_DEL_ENTRY` 1414-1415 and
  `GLM_SCROLL_BUFFER` 1743-1744 (every append to a full box with
  auto-purge) overlap in bounds.
- **Symptom:** undefined behaviour; a 4-byte over-read. Probably harmless
  with Microsoft's `memcpy` (not checked).
- **Reproduce:** LAN test `inbox` under ASan (the lobby chat past 100
  lines).
- **Native fix:** `listbox-selection-move`, `listbox-delete-move`,
  `listbox-scroll-move` (`memmove`, the right length).
- **Severity:** out-of-bounds read (4 bytes). **Untrusted input:** lobby
  chat from any LAN host.
- **Handoff:** batch 49b, "D".

### UI-5. `isRemovableForConstruction`'s `DEBUG_CRASH` on inert objects
- **Games / builds:** both, debug builds only.
- **Upstream code:** `BuildAssistant.cpp` `isRemovableForConstruction`
  1439, 1446-1449
  `if (obj->isKindOf(KINDOF_INERT)) { DEBUG_CRASH(("should not have gotten here.")); return FALSE; }`.
  Its caller `isLocationClearOfObjects` calls it at 697, before its own
  inert skip at 706; likewise 842, 1125, 1487.
- **Symptom:** a debug build stops on a placement probe over an inert
  object; release returns `FALSE`, which leads to the same skip.
- **Reproduce:** `native_retail_zh_w3d_lan_match` (the bot now avoids such
  footprints).
- **Native fix:** none.
- **Severity:** debug only. **Untrusted input:** no.
- **Handoff:** batch 51d, "C"; "For upstream".

### UI-6. Save feedback: "Error" without a path; "Game saved" after a failed save
- **Games / builds:** both, all builds. Not on the handoff's upstream list;
  confirmed in the code for this list.
- **Upstream code:** Core `SaveLoadFeedback.cpp` `presentSaveResult` 41-44:
  `SC_UNABLE_TO_OPEN_FILE` shows only "GUI:Error" (no path, nothing on the
  score screen). `ScoreScreen.cpp` ZH 934-936 / Gen 773-775 shows "Game
  saved" whatever `missionSave()` returned.
- **Symptom:** a save to a read-only or missing folder says "Error" in a
  corner; the score screen says "Game saved" after a failed mission save.
- **Reproduce:** the read-only cases of `native_retail_*_w3d_saveload_errors`
  (`w3d_saveload.cpp`).
- **Native fix:** `saveload-feedback-open`, `scorescreen-mission-saved`.
- **Severity:** cosmetic. **Untrusted input:** no.
- **Handoff:** batch 48, "Bugs found and fixed" 4 and 5.

---

## Audio

### AUD-1. The Miles audio cache keeps pointers to deleted event infos
- **Games / builds:** both (Core), the Miles device.
- **Upstream code:** `Core/GameEngineDevice/Source/MilesAudioDevice/MilesAudioManager.cpp`:
  `openFile` 3151 `openedAudioFile.m_eventInfo = eventToOpenFrom->getAudioEventInfo();`
  (a cache hit, 3135-3137, keeps the old pointer);
  `freeEnoughSpaceForSample` 3281
  `if (it->second.m_eventInfo->m_priority < ...)`. `reset` (448-461) →
  `removeLevelSpecificAudioEventInfos` (`GameAudio.cpp` 886-903) deletes a
  map's `DynamicAudioEventInfo` objects while cache entries still point at
  them.
- **Symptom:** after a level change, a cache-full eviction reads
  `m_priority` through a freed pointer.
- **Reproduce:** the port's counterpart: `native_openal_audio`,
  `testCacheAcrossReset` (`Tests/Native/openal_audio.cpp`).
- **Native fix:** the OpenAL device stores the priority by value
  (`Core/GameEngineDevice/Source/OpenALDevice/OpenALAudioManager.cpp`,
  `OpenALCachedSample::m_priority`). Upstream's Miles code is unchanged.
- **Severity:** use after free (read). **Untrusted input:** a map's
  customised object sounds.
- **Handoff:** "Open items from reviews"; "Suggested next steps" 6 (f).

---

## Other

### OTH-1. `TheGameResultsQueue` is read by a thread before it is assigned
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `Core/GameEngine/Source/GameNetwork/GameSpy/Thread/GameResultsThread.cpp`:
  the constructor (104-112) starts the threads (111); `Thread_Function`
  polls `TheGameResultsQueue` (220); the global is assigned after
  construction (`initSubsystem`, ZH `GameEngine.cpp` 159-169).
- **Symptom:** a data race (ThreadSanitizer, on every run over retail data);
  benign in practice (the reader checks for null).
- **Native fix:** none.
- **Severity:** data race. **Untrusted input:** no.
- **Handoff:** "Open items from reviews".

### OTH-2. Upstream's FFmpeg video player (optional build)
- **Games / builds:** both (Core), only with `RTS_BUILD_OPTION_FFMPEG` (a
  vcpkg option, off by default).
- **Upstream code:** `Core/GameEngineDevice/Source/VideoDevice/FFmpeg/`
  `FFmpegVideoPlayer.cpp` (and `FFmpegFile.cpp`):
  - decodes on the engine's thread (321-322, 494-500);
  - times frames by `std::chrono::system_clock` (329; `isFrameReady`
    409-413; `getFrameTime` truncates `1000u / fps`, FFmpegFile.cpp 367-373);
  - `frameIndex` is the decoder's count (506-509);
  - never wraps to frame 0 at the end (Bink's `BinkNextFrame` does, and the
    window video manager's end test relies on it);
  - `VideoBuffer::TYPE_R8G8B8` maps to `AV_PIX_FMT_RGB24` (448-449), but
    Direct3D's R8G8B8 is B, G, R in memory (latent: chosen only without
    X8R8G8B8);
  - under `#ifdef RTS_USE_OPENAL` (314-316, 352-354, 397-399) casts
    `TheAudio->getHandleForBink()` to an `OpenALAudioStream`, a type
    upstream does not have (dead code; it would crash under Miles).
- **Native fix:** none to upstream's player; the port has its own
  (`NativeVideoDevice`).
- **Severity:** timing, colours (latent), dead code. **Untrusted input:**
  movie files.
- **Handoff:** `headless-milestone.md`, batch 42, "Design" and "Not done".

### OTH-3. `ThingTemplate` does not initialise `m_assetScale`
- **Games / builds:** both (Core), all builds.
- **Upstream code:** Core `Common/Thing/ThingTemplate.cpp`: the constructor
  (1015-1074) leaves it; only `initForLTA` (1385) sets 1.0. Used by
  `Drawable` (412 `m_instanceScale = thingTemplate->getAssetScale();`).
- **Symptom:** a template without `Scale =` and without the
  `DefaultThingTemplate` that retail data has would draw with scale 0 (or
  garbage). Not visible with retail data.
- **Native fix:** none.
- **Severity:** uninitialised member (mods). **Untrusted input:** mod data.
- **Handoff:** `headless-milestone.md`, batch 14 (corrected later in the same
  batch).

### OTH-4. Static initialisation order: `_CPU_Detect_Init` before `StringClass::m_Mutex`
- **Games / builds:** both (Core), all builds.
- **Upstream code:** `WWLib/cpudetect.cpp` 1135-1151 (`_CPU_Detect_Init`
  builds `StringClass` logs) and `WWLib/wwstring.cpp` 44
  `FastCriticalSectionClass StringClass::m_Mutex;`; `mutex.h` 113-115 holds a
  `std::atomic_flag` without a constexpr constructor.
- **Symptom:** none in practice (zeroed storage is a cleared flag); Clang's
  ASan `strict_init_order` reports it before `main`, which makes that check
  useless for engine-linked programs.
- **Suggested fix:** a constexpr constructor on `mutex.h`'s non-VC6 branch.
- **Native fix:** none.
- **Severity:** formal. **Untrusted input:** no.
- **Handoff:** "Open items from reviews"; "Suggested next steps" 6 (g).

---

## Fixed upstream

Bugs the port found that upstream has fixed by `023c9b3ca`. The port's own
patches for them were dropped at the batch 51 merge unless noted.

| Bug | Upstream fix | Handoff |
|---|---|---|
| Preview `.tga`: a palette past 0 or of more than 256 colours overflowed the callers' 1 KB stack buffer; runs past the image; overflowing sizes; an image reported as loaded without one | 42804212d (#3572) | batch 50, *Preview images*; batch 51, "B" |
| Zero Hour's script reader: more than 12 parameters, the old condition, the kind-of index (its comparisons of parameter counts with the template are older: the original's, "Invalid script [3/20/2003]", in `d2900c927^` 1741 and 2592) | d2900c927 (#3578), Zero Hour only; Generals is MAP-11 | batch 50, *Maps*; batch 51, "B" |
| `DISCONNECTVOTE` with a slot of 8 or more wrote `m_playerVotes` out of bounds | ccb2e1626 (#3756, 2026-12-18) | batch 49, "Bugs found and fixed" 6 |
| A transferred file named with `..` (e.g. `Options.ini`) | 887892d4f (#1058, 2025-06-19), `portableMapPathToRealMapPath`; the rest is NET-2 | batch 49, "Bugs found and fixed" 5 |
| Height map width, height, border and data size | 5d69c00a8 (#3486), partial (renamed and extended for WorldBuilder by 6b28d0c6d, #3501); the rest is MAP-5 | batch 50, *Maps* |

Batch 49's "Bugs found and fixed" 6 also names `DESTROYPLAYER` and
`DISCONNECTPLAYER`. Upstream's code has checked their slots since the
original release (`Network::processDestroyPlayerCommand` 670-675,
`DisconnectManager::disconnectPlayer` 572-575), so they are not listed.

## Not listed (checked and left out)

- **Coordinates so large that cell numbers overflow** (batch 50, 50b "A";
  `NativeWrapInt.h`, `partition-*`, `pathfind-*`, `*-cell`): on x86 and VC6
  this is signed overflow and float-to-int conversion that wraps, and the
  cell lookups are range-checked (e.g. ZH `PartitionManager.h` 1554-1556).
  No out-of-bounds access was found on Windows. The native patches exist
  because GCC and Clang may compile that undefined behaviour otherwise.
- **A lobby message's `Bool` of 121 or chat type of 999** (batch 49, 16):
  undefined in C++, but the Windows code uses neither as an index (switches
  with a `default`). No effect found on Windows.
- **The lobby's second socket** and its errors (batch 49, 1; 49b "E"):
  native only (WinSock delivers broadcasts to a socket bound to the
  address).
- **`BitFlags::xfer`'s `sizeof( this )`** (batch 49, 11): 4 bytes on every
  Windows build, as the retail game. Only a 64-bit build differs.
- **Targa files over `LONG_MAX` pixels** (batch 51b "E"), **`sphereobj.cpp`'s
  pointer cast in a `WWASSERT`** (`headless-milestone.md`), **`WideChar`
  width** and **`BitFlags::toHexString`'s `%I64X`**: 64-bit or non-Windows
  only.
- **`gimex.h`'s byte order on macOS** (every `__APPLE__` taken for PowerPC)
  and **`base64.cpp`'s `#ifdef BIG_ENDIAN`** (a value in the C libraries)
  (batch 53): not on Windows. **`GameStateMap`'s destructor** calls a member
  of the deleted `TheGameState` that reads nothing of it (both games in
  upstream): undefined, without an effect.
- **A script's timer one frame longer than VC6's** and the other x87 sites
  (batches 44-49b): the text's order differs from what VC6 computes; Windows
  builds are consistent with each other.
- **A debug build with a third AI raising retail assertions** (batch 46f):
  retail data, not code.
- **A save made from the ESC menu loaded without input** (batch 48, 1): a
  native save block's field; the original's load leaves the input on.
- **The recordings' own CRC mismatches** (VC6 and native both): not a defect of
  this source. They were Wine's: its `msvcrt.dll` has another `acos`, `asin` and
  `pow` than Windows. On Windows the VC6 build plays all 16 recordings clean, and
  so do the native builds (batch 54).

## Found while compiling this list (not in the handoff)

Read in the code at `023c9b3ca`, not reproduced, no native fix unless noted:
- `BTREE_chase` recursion without a limit (MAP-1; the native decoder has a
  limit).
- `W3DWaterTracks.cpp` `wtype` from the file as an index (MAP-9).
- `GameText.cpp` `parseMapStringFile` 1155 / 1024: `readLine` writes its
  terminator one past `m_buffer` (MAP-18).
- `GameStateMap.cpp` `embedPristineMap` 104-111 does not close its `File`
  when the read fails (SAV-12).
- `parseWeaponBonusSet` may change the original weapon's bonus set from an
  override (LOG-5).
- `NetCommandWrapperList.cpp`: no null check of `msg` at 205, peer-sized
  nodes, `numChunks` of 0 (NET-5).
