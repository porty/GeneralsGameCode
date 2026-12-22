/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// NativeSaveState.cpp
// Native builds only (Core/GameEngine/CMakeLists.txt; docs/headless-milestone.md,
// batch 46): the logic state a save game does not hold, in a block of its own,
// so that a game loaded from a save continues with the same logic CRCs as the
// game that was saved. Without it a native load diverges at once, as a
// Windows load does (the upstream gaps, each restored here):
//
//   - the logic random generator's state (RandomValue.cpp; not saved at all);
//   - the object and drawable ID counters (GameStateMap saves them, but the
//     map's objects created and replaced during the load advance them again:
//     the next object after a load gets another ID);
//   - each object's partition cell (PartitionData::m_lastCell): after a load
//     every object "moves" into its cell in the first partition update
//     (GameState::gameStatePostProcessLoad), which looks again (the shroud's
//     looker counts doubled until the queued unlook runs) and redoes its
//     threat and value;
//   - the partition cells' threat and cash values and each object's last
//     threat and value (Object::m_partitionLastThreat / LastValue; "John M
//     says we don't need to save this"): the AI reads them;
//   - the pathfinder's request queue (Pathfinder::xfer saves its version
//     only): its indices are in the logic CRC;
//   - each AI's attack priority set (AIUpdateInterface::xfer saves its name,
//     but looks it up before the script engine's block, which holds the sets,
//     is loaded: every unit got the default set);
//   - each object's trigger area state (Object::m_iPos, m_triggerInfo,
//     m_enteredOrExitedFrame), each team's entered-or-exited flag, and the
//     frames GameLogic and ScriptEngine note a change of objects or areas at
//     (m_frameObjectsChangedTriggerAreas, m_frameObjectCountChanged), with
//     the script conditions' caches (Condition::m_customData, m_customFrame):
//     a load creates every object anew, so every object "entered" its areas
//     at the load's frame, and the AI's guard scans and the area and count
//     conditions of the scripts saw a change that never happened;
//   - each player's energy production and consumption (Energy::xfer saves
//     neither: they are rebuilt as the load puts each object on its team,
//     but the load first makes every object on the neutral team, with fresh
//     status bits, and takes it off with the saved ones: the neutral player
//     kept the power of what was under construction, could fall into a
//     brownout, and its radar was disabled; Player::m_radarDisabled with it);
//   - the AI's groups (AI::xfer and AIGroup::xfer save nothing: the groups,
//     their members, speeds and ground paths, and the next group ID; they
//     are in the logic CRC);
//   - the order of the drawable list (the client's: the load makes the
//     drawables in another order; it is the order the client updates and
//     saves them in);
//   - each player's retaliation mode (Zero Hour: Player::xfer saves none; the
//     load queues a MSG_ENABLE_RETALIATION_MODE from the user's options for
//     the local player, which this block's restore takes back out), and the
//     order of its upgrade list (Player::xfer saves it from the head, and the
//     load adds each upgrade at the head: the list came back reversed, and
//     the upgrades' order is in the logic CRC);
//   - the order of the sleepy updates' heap (GameLogic::m_sleepyUpdates: the
//     load pushes the modules as it makes the objects, and two modules that
//     wake at the same frame then update in another order);
//   - the order of each partition cell's objects (the load adds them in its
//     own order; the partition's searches, a weapon's area damage among them,
//     visit them in that order, and the deaths drew their random numbers in
//     another order) and the partition's dirty list (the objects whose
//     collisions the next frame's update checks): both put back after the
//     load's own partition update (NativeShadow's gamestate-partition-order);
//   - the pathfinder's cells (Pathfinder::xfer saves its version only; the
//     load builds the map again from the terrain and the objects): each
//     ground cell's type, pinched bit and obstacle (where two structures
//     overlap a cell the last one added wins, and a cell the saved game's
//     history made impassable came back clear), the units whose goal and
//     position each cell holds (the same, for units), the failover to the
//     fixed pathfinding, and the zones' next recalculation frame (the zones
//     themselves are calculated again from the restored map);
//   - the weapons' delayed damage (WeaponStore::m_weaponDDI, which nothing
//     saves: a shell's damage a few frames after its shot was lost);
//   - the cells the frame's path searches examined (Pathfinder::
//     m_cumulativeCellsAllocated, the last word of the pathfinder's CRC: the
//     CRC right after a load differed when the saved frame searched paths);
//   - an enclosed occupant in the partition (OpenContain::loadPostProcess
//     takes it out of the world, but a script's border switch had put it
//     back: TerrainLogic::setActiveBoundary registers every object): the
//     partition's searches found it in the game that was saved;
//   - whether the user's input is enabled (InGameUI::m_inputEnabled, which a
//     script's cinematic turns off: a load turned it on, and the commands
//     the client posts, which CommandXlat destroys while it is off, reached
//     the logic: the retaliation mode message every second, an AI group each);
//   - the fields the retail format leaves out (RETAIL_COMPATIBLE_XFER_SAVE,
//     which keeps the files loadable by the retail game and by Windows builds
//     of this source, writes the older versions of about fifteen snapshots:
//     a dozer's or worker's action state machine, a turret's state machine,
//     a weapon set's pitch limit, a script's next evaluation frame, ...).
//     Their xfer functions (NativeShadow's *-side patches) hand those fields,
//     exactly as the newer versions write them, to a side channel instead,
//     which this block holds: on save they are collected as the engine's
//     blocks are written, and on load this block is read from the file first
//     (rtsNativeSideBegin) so that the same xfer functions read them back in
//     the same order. A load that does not consume the side channel exactly
//     is reported, and fails rather than run on misread state.
//
// Other upstream gaps are closed in the engine's own code, native builds only
// (NativeShadow.cmake, the patches listed there): fields that no snapshot
// version saves go through the side channel (an AI's path timestamp and its
// moving flag, an inactive body's die-called flag, a horde member's state, a
// dock's next action frame, a team prototype's copy of its production
// condition script with its next evaluation frame and its conditions'
// caches; the guard machines' sub-states, which their load post-process
// entered again; an AI's blocked state and bump speed limit; an attack
// machine's states other than its current one); the partition
// update that ends a load neither runs the shroud's pending unlooks early nor
// applies the frame's collisions a second time; a contained object, and an
// AI off the pathfinder's map, keep their pathfinding cell across the load;
// and the score keeper's and the attack priority sets' maps, keyed by
// pointer, are saved in name order (their order is in the logic CRC, and the
// load allocates in another order).
//
// Batch 46b (review of batch 46), block version 2: a guard machine's return
// state's move-to base, a team's or object's queued sequential scripts, a
// shell's launcher bonus, a path's closest-point cache, Zero Hour's minefield
// generator's wake frame, a jet's takeoff lift, an attack move's command
// source, a team prototype's copies of its generic scripts (their conditions'
// caches), an AI machine's idle move states (side channel); the pathfinder's
// ignored obstacle, its active area (m_logicalExtent, which a load left unset
// until the next path queue), its bridges' states and its zones as they were
// (a load calculated pending zones at once); each team prototype's instances
// in their saved order (a load prepended the teams it made); a reskinned
// object's weapon set (the load looked it up through the template it was
// parsed in, so the next update rebuilt the weapons); a growing object's
// partition intersections, sized for its loaded geometry; the last cells of
// the objects made in the saved frame (the load's partition update did their
// first cell update a frame early). The block
// is also read whole before the load and checked (its size, a CRC-32 of its
// contents): one of a newer version than this build's is skipped, as a Windows
// build skips it, and the save loads as a Windows save does (a damaged one,
// too, until batch 50b); a version 1 block (batch 46) loads without the version
// 2 state.
//
// Batch 46c (review of batch 46b), block version 3: the side channel carries
// an EMP pulse's and a leaflet drop's state and wake frame, a Zero Hour cargo
// plane's facing as it leaves, Generals' payload approach distances, a bunker
// buster's victim, a spawner's next template (an Angry Mob), the last object
// a body collided with, a tunnel network's nemesis, a Zero Hour vehicle's turn
// animation in progress (AnimationSteeringUpdate), a turret's victim's team
// (rtsNativeXferTeamRef: resolved in the block's post-process; a deleted
// team is none) and a score count's template among its overrides; the block
// itself holds each object's cached angle and heights (a load re-derived
// them; a save, too, before NativeShadow's object-save-no-transform) and
// whether it was in the partition, every object's exact partition cells, the
// script conditions' saved parameters (the AI's special power check frame)
// and the AI's formation counter. A load that cannot put something back
// reports it (rtsNativeLastLoadProblems; the save and load checks fail on
// it), and a block whose contents do not read as its version is skipped.
//
// Batch 46d (the reviews of batch 46c), block version 4: the side channel
// carries a guard's last position of the object it guards, an attack's
// victim team when it began (as the turret's), a Zero Hour MOAB's target and
// whether it was given, the units that set a minefield off and where (a unit
// still on it set it off again), and whether a state machine had no current
// state (Zero Hour's save no longer gives it the default one, Generals' no
// longer throws); the block holds the victory
// conditions' defeat and victory state (VictoryConditions has no xfer: a load
// announced a defeat again, revealed the map and killed the player again). An
// object a version 3 block says was out of the partition is taken out again
// (a hijacker inside the vehicle it took: the load had put it back in, and it
// looked and was seen). Values the block reads are checked as they are read:
// a boolean that is neither 0 nor 1, and a module index below 0, make the
// block unreadable (skipped, or the load refused) rather than undefined.
//
// Batch 46e (the reviews of batch 46d), block version 5: a minefield's
// detonator count is an UnsignedInt (version 4's UnsignedShort wrapped at
// 65536 while every entry was written: the load misread the rest), read
// through rtsNativeSideXferCount, which checks it against the side channel's
// bytes left; the side channel carries a guard machine's idle state whether
// or not it is the current one (the guarded object's last position: a save
// while the guard returned, fought or chased lost it, and the unit walked
// back once more after the load) and whether a turret's attack is a force
// attack (TurretAI::m_isForceAttacking: a turret force-attacking a neutral or
// own building stopped after a load). Every object's last partition cell is
// put back after the load's partition update, not only the dirty objects'
// (flying debris that is not dirty keeps a stale cell in the saved game).
//
// Batch 46f (the review of batch 46e), block version 6: the side channel
// carries the guard mode (rtsNativeXferGuardMode) of a guard machine
// (AIGuardMachine::m_guardMode, after its idle state) and of the AI
// (AIUpdateInterface::m_guardMode, which the next guard machine is given).
// No version saves either: a guard of flying units only or without pursuit
// came back as a normal guard.
//
// Batch 48 (the save through the in-game menu), block version 7, the same
// layout: whether the user's input is enabled is the game's, not the paused
// menu's (collect). An older block's is ignored: enabled.
//
// Batch 48b, block version 8: the scorch marks the game's explosions left on
// the ground (W3DScorch; not the map's own): no engine block holds them, and
// they were gone after a load. They are the W3D terrain's, drawn only (no
// logic reads them), reached through the functions it registers
// (NativeShadow's baseheightmap-scorches); an engine without it (headless)
// writes a count of -1, which a load takes for "not known" and changes
// nothing, as an older block's.
//
// Batch 48c, block version 9: the side channel carries whether each of
// Generals' script groups is on (ScriptGroup::m_isGroupActive, which scripts
// switch; Zero Hour's own version 2 saves it). After a load every group was
// as the map has it: a mission's later scripts did not run, or ran again. And
// who gave a command that waits (AICommandParmsStorage::m_cmdSource; its xfer
// writes the command's type twice instead): a helicopter's next order while
// it unloads, a jet's while it lands, a hacker's while it packs. A script's
// became the player's, who is held to the visible map. The block itself says
// whether Zero Hour's retaliation mode has yet to be switched (restoreV9).
//
// Batch 50, block version 10: the length and the checksum of the file before
// the block. The engine's blocks are read as they come, and a damaged one is
// seldom noticed by what reads it: a save the disk damaged loaded into another
// game, or crashed. Such a load is refused now. (A save without the block, a
// Windows one, has nothing to tell the damage by.)
//
// Batch 50b, block version 11: the block's checksum is over its version byte
// too. What a load does with a file now (preloadBlock):
// - no native block and nothing like its name: a Windows build's save (or one
//   from before batch 46); it loads as on Windows;
// - a block that is whole: the length and the checksum of the file before it
//   are compared (from version 10 on), and it loads;
// - a block that is damaged, twice in the file, or whose name is there but not
//   where the file's blocks lead to: a native save that is damaged, and the
//   load is refused (it used to load as a Windows save, so that damage in both
//   the game's blocks and this one went unnoticed);
// - a whole block of a newer version: a newer build's save; the block is
//   skipped and the rest, which its length and checksum cover, loads as on
//   Windows. So every later version must keep what this takes for granted:
//   the checksum over the version byte and the contents is the block's last 4
//   bytes, the file's length and checksum the contents' last 8, and nothing is
//   in the file before the block that a Windows build does not read or skip
//   (the marker below is a block it skips, as builds before 51d do).
//
// Batch 51d, block version 12: a marker block, "CHUNK_NativeSave", the
// save's second (after the game state's: a Windows build's save menu reads
// the blocks up to that one and refuses one it does not know), says that the
// file is a native build's: a version byte and sixteen fixed bytes. A save
// with the marker, found where the chain of blocks leads or its sixteen bytes
// anywhere in the file, is refused unless its native block is whole where
// the chain leads (or a newer build's, skipped as before); the native block
// need not be the last one, nor its name nearly intact. A save without the
// marker (a Windows build's, or a native one of block version 5 to 11) is
// judged as before, in linear time (hasLostBlock). A Windows build skips the
// marker as an unknown block. The side channel also carries, for each trigger
// area (PolygonTrigger::xfer; NativeShadow's polygontrigger-load-* patches),
// how often its last saved point repeats: a retail compatible Generals' area
// past the end of a Zero Hour map's file is one point and that count, in
// memory and in the save, where version 11 wrote every point (251 MB saves).
//
// The block, "CHUNK_NativeLogicState", is registered after every block of the
// engine's own (NativeShadow's gamestate-native-block patch of GameState::init),
// so it is loaded, and post-processed, last: its state is put back after
// everything else has been loaded and post-processed, just before the
// partition update that ends the load. A Windows build skips the block as an
// unknown one (GameState::xferSaveData: "Skipping unknown block"), and loads
// the rest as its own; a save without the block (a Windows one) loads natively
// as on Windows. The file format is otherwise the engine's, byte for byte.

#include "PreRTS.h"

#include "Common/GameState.h"
#include "Common/Snapshot.h"
#include "Common/StateMachine.h"
#include "Common/Xfer.h"
#include "Common/XferSave.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/Pathfinder/ZoneBlock.h"
#include "GameLogic/WeaponSet.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/AIStateMachine.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/UpdateModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/Upgrade.h"
#include "Common/MessageStream.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/Scripts.h"
#include "GameLogic/SidesList.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <set>
#include <utility>
#include <algorithm>
#include <vector>

// VictoryConditions.cpp (NativeShadow's victory-native-save append): its state
// by its cached players' indices; the set is refused (FALSE) when the cached
// players are not those.
void rtsNativeGetVictoryState( Int players[ MAX_PLAYER_COUNT ], Bool defeated[ MAX_PLAYER_COUNT ], Bool victorious[ MAX_PLAYER_COUNT ],
	Bool *localDefeated, Bool *singleAlliance, UnsignedInt *endFrame );
Bool rtsNativeSetVictoryState( const Int players[ MAX_PLAYER_COUNT ], const Bool defeated[ MAX_PLAYER_COUNT ], const Bool victorious[ MAX_PLAYER_COUNT ],
	Bool localDefeated, Bool singleAlliance, UnsignedInt endFrame );

// The terrain's scorch marks, oldest first: five values each (x, y, z, radius,
// type). Null without a W3D client; BaseHeightMap.cpp (NativeShadow's
// baseheightmap-scorches append) sets them. FALSE: there is no terrain.
Bool (*rtsNativeGetScorches)( std::vector< Real > *values ) = nullptr;
Bool (*rtsNativeSetScorches)( const std::vector< Real > &values ) = nullptr;

// RandomValue.cpp (NativeShadow's randomvalue append): the logic generator's
// six seeds and its base seed.
void rtsNativeGetLogicRandomState( UnsignedInt state[7] );
void rtsNativeSetLogicRandomState( const UnsignedInt state[7] );

// ------------------------------------------------------------------------------------------------
// The side channel: an Xfer over a byte buffer, in XferSave's and XferLoad's
// encoding (strings as a length byte and the characters).
// ------------------------------------------------------------------------------------------------
// Snapshot::xfer is protected (friends: GameState and the engine's Xfers):
// reached through a derived class's name for it, as a derived class may.
struct SnapshotAccess : public Snapshot
{
	static void call( Snapshot *snapshot, Xfer *xfer )
	{
		void (Snapshot::*method)( Xfer * ) = &SnapshotAccess::xfer;
		(snapshot->*method)( xfer );
	}
};

class NativeSideXfer : public Xfer
{
public:
	NativeSideXfer() : m_pos( 0 ) {}

	void start( XferMode mode ) { m_xferMode = mode; m_pos = 0; if( mode == XFER_SAVE ) m_bytes.clear(); }
	std::vector< UnsignedByte > &bytes() { return m_bytes; }
	size_t position() const { return m_pos; }
	size_t remaining() const { return m_pos < m_bytes.size() ? m_bytes.size() - m_pos : 0; }

	virtual void open( AsciiString identifier ) override { m_identifier = identifier; }
	virtual void close() override {}
	virtual Int beginBlock() override
	{
		if( m_xferMode == XFER_SAVE )
		{
			m_blocks.push_back( m_bytes.size() );
			Int placeholder = 0;
			xferImplementation( &placeholder, sizeof( placeholder ) );
			return 0;
		}
		Int size = 0;
		xferImplementation( &size, sizeof( size ) );
		return size;
	}
	virtual void endBlock() override
	{
		if( m_xferMode != XFER_SAVE || m_blocks.empty() )
			return;
		const size_t at = m_blocks.back();
		m_blocks.pop_back();
		const Int size = (Int)( m_bytes.size() - at - sizeof( Int ) );
		memcpy( &m_bytes[ at ], &size, sizeof( size ) );
	}
	virtual void skip( Int dataSize ) override
	{
		if( m_xferMode == XFER_LOAD )
		{
			if( dataSize < 0 || m_pos + dataSize > m_bytes.size() )
				throw XFER_SKIP_ERROR;
			m_pos += dataSize;
		}
	}
	virtual void xferSnapshot( Snapshot *snapshot ) override
	{
		if( snapshot == nullptr )
			throw XFER_INVALID_PARAMETERS;
		SnapshotAccess::call( snapshot, this );
		// As XferLoad: a loaded snapshot is post-processed with the others.
		if( m_xferMode == XFER_LOAD && BitIsSet( getOptions(), XO_NO_POST_PROCESSING ) == FALSE )
			TheGameState->addPostProcessSnapshot( snapshot );
	}
	virtual void xferAsciiString( AsciiString *asciiStringData ) override
	{
		if( m_xferMode == XFER_SAVE )
		{
			if( asciiStringData->getLength() > 255 )
				throw XFER_STRING_ERROR;
			UnsignedByte len = (UnsignedByte)asciiStringData->getLength();
			xferUnsignedByte( &len );
			if( len > 0 )
				xferUser( (void *)asciiStringData->str(), len );
			return;
		}
		UnsignedByte len = 0;
		xferUnsignedByte( &len );
		Char buffer[ 256 ];
		if( len > 0 )
			xferUser( buffer, len );
		buffer[ len ] = 0;
		asciiStringData->set( buffer );
	}
	virtual void xferUnicodeString( UnicodeString *unicodeStringData ) override
	{
		// No side-channel field is a wide string.
		throw XFER_STRING_ERROR;
	}
	// A boolean read is 0 or 1 (batch 46d): another byte in a Bool is undefined
	// behaviour (UBSan on a crafted block); the block or side channel is then
	// unreadable, as a value out of range elsewhere.
	virtual void xferBool( Bool *boolData ) override
	{
		static_assert( sizeof( Bool ) == 1, "a saved Bool is one byte" );
		if( m_xferMode != XFER_LOAD )
		{
			xferImplementation( boolData, sizeof( Bool ) );
			return;
		}
		UnsignedByte b = 0;
		xferImplementation( &b, sizeof( b ) );
		if( b > 1 )
			throw XFER_READ_ERROR;
		*boolData = b != 0;
	}

protected:
	virtual void xferImplementation( void *data, Int dataSize ) override
	{
		if( dataSize < 0 )
			throw XFER_INVALID_PARAMETERS;
		if( m_xferMode == XFER_SAVE )
		{
			const UnsignedByte *p = (const UnsignedByte *)data;
			m_bytes.insert( m_bytes.end(), p, p + dataSize );
			return;
		}
		if( m_pos + dataSize > m_bytes.size() )
			throw XFER_READ_ERROR;
		memcpy( data, &m_bytes[ m_pos ], dataSize );
		m_pos += dataSize;
	}

private:
	std::vector< UnsignedByte > m_bytes;
	std::vector< size_t > m_blocks;
	size_t m_pos;
};

namespace
{
	NativeSideXfer s_side;
	Xfer *s_sideMain = nullptr;		///< the save's or load's Xfer while the side channel is open
	const char *const kNativeBlock = "CHUNK_NativeLogicState";
	const XferVersion kBlockVersion = 12;

	// The native block of the file being loaded, read ahead whole (it is the
	// last block, and its side channel is read by the engine's earlier blocks):
	// its contents after the version byte (from version 2 on without the trailing
	// checksum), and its size field, by which the load skips the file's copy.
	NativeSideXfer s_blockXfer;			///< the block's contents: written for the checksum, read on load
	Xfer *s_inBlock = nullptr;				///< the Xfer writing or reading the block's own state (a group's path)
	XferVersion s_loadedBlockVersion = 0;	///< the version of the block being loaded, 0 when none
	std::vector< Int > s_blockSizes;	///< each occurrence's size field (a load skips them in turn)
	enum BlockState { BLOCK_NONE, BLOCK_LOADED, BLOCK_CONSUMED, BLOCK_NEWER, BLOCK_DAMAGED };
	BlockState s_blockState = BLOCK_NONE;
	Bool s_fileDamaged = FALSE;	///< whether the file before the block is not the one that was saved
	AsciiString s_blockNote;	///< why the last load's block was ignored, empty when it was not

	Bool probeBlock( XferVersion version );

	// CRC-32 (IEEE, reflected) of COUNT bytes at P; CRC is that of the bytes before them.
	UnsignedInt crcOf( const UnsignedByte *p, size_t count, UnsignedInt crc = 0 )
	{
		static UnsignedInt table[ 256 ];
		static Bool made = FALSE;
		if( !made )
		{
			for( UnsignedInt n = 0; n < 256; ++n )
			{
				UnsignedInt c = n;
				for( Int k = 0; k < 8; ++k )
					c = ( c & 1 ) ? 0xedb88320u ^ ( c >> 1 ) : c >> 1;
				table[ n ] = c;
			}
			made = TRUE;
		}
		crc ^= 0xffffffffu;
		for( size_t i = 0; i < count; ++i )
			crc = table[ ( crc ^ p[ i ] ) & 0xff ] ^ ( crc >> 8 );
		return crc ^ 0xffffffffu;
	}

	// CRC-32 of the block's contents; CRC is that of the bytes before them.
	UnsignedInt blockChecksum( const std::vector< UnsignedByte > &bytes, size_t count, UnsignedInt crc = 0 )
	{
		return count > 0 ? crcOf( &bytes[ 0 ], count, crc ) : crc;
	}

	// The checksum a block of VERSION ends with: from version 11 on over the version byte, too.
	UnsignedInt contentsChecksum( XferVersion version, const std::vector< UnsignedByte > &contents )
	{
		const std::vector< UnsignedByte > first( 1, (UnsignedByte)version );
		return blockChecksum( contents, contents.size(), version >= 11 ? blockChecksum( first, 1 ) : 0 );
	}

	// The marker (batch 51d): a block of its own, the second of every save a
	// native build writes (after "CHUNK_GameState": the save menu of a Windows
	// build reads the blocks up to that one and refuses one it does not know;
	// NativeShadow's gamestate-native-marker), that says the file is a native
	// build's whatever happens to its native block. A Windows build skips it as
	// an unknown block. Its contents: a version (1) and sixteen bytes that no
	// file holds by chance.
	const char *const kMarkerBlock = "CHUNK_NativeSave";
	const UnsignedByte kMarkerMagic[ 16 ] = { 0x46, 0x1B, 0xFC, 0xE2, 0x2F, 0xFA, 0x74, 0x40, 0xE6, 0xA5, 0x14, 0x59, 0x26, 0xA9, 0x82, 0x4D };

	// Whether the LENGTH bytes at NAME are WANTED's, up to 3 of them changed.
	Bool isNearName( const UnsignedByte *name, size_t length, const char *wanted )
	{
		if( length != strlen( wanted ) )
			return FALSE;
		Int changed = 0;
		for( size_t i = 0; i < length && changed <= 3; ++i )
			changed += name[ i ] != (UnsignedByte)wanted[ i ];
		return changed <= 3;
	}

	// Whether the name of LENGTH bytes at NAME is one of the blocks a Windows
	// build writes (GameState.cpp's SNAPSHOT_SAVELOAD list, the same in both games).
	Bool isWindowsBlockName( const UnsignedByte *name, size_t length )
	{
		static const char *const kNames[] = { "CHUNK_GameState", "CHUNK_Campaign", "CHUNK_GameStateMap", "CHUNK_TerrainLogic",
			"CHUNK_TeamFactory", "CHUNK_Players", "CHUNK_GameLogic", "CHUNK_Radar", "CHUNK_ScriptEngine", "CHUNK_SidesList",
			"CHUNK_TacticalView", "CHUNK_GameClient", "CHUNK_InGameUI", "CHUNK_Partition", "CHUNK_ParticleSystem",
			"CHUNK_TerrainVisual", "CHUNK_GhostObject" };
		for( size_t i = 0; i < sizeof( kNames ) / sizeof( kNames[ 0 ] ); ++i )
			if( strlen( kNames[ i ] ) == length && memcmp( name, kNames[ i ], length ) == 0 )
				return TRUE;
		return FALSE;
	}

	// FILE read from AT in pieces of at most 1 MiB, each with the KEEP bytes
	// before it again (a text that crosses two pieces is whole in the second):
	// EACH( offset of the piece's first byte, bytes, count ) until it returns
	// FALSE or the file ends. The file is read once.
	template< typename Each >
	void eachPiece( FILE *file, long at, size_t keep, Each each )
	{
		std::vector< UnsignedByte > piece( ( 1u << 20 ) + keep );
		size_t have = 0;
		long first = at;
		clearerr( file );
		if( fseek( file, at, SEEK_SET ) != 0 )
			return;
		for( ;; )
		{
			const size_t got = fread( &piece[ have ], 1, piece.size() - have, file );
			if( got == 0 )
				return;
			have += got;
			if( !each( first, &piece[ 0 ], have ) )
				return;
			const size_t kept = have < keep ? have : keep;
			memmove( &piece[ 0 ], &piece[ have - kept ], kept );
			first += (long)( have - kept );
			have = kept;
		}
	}

	// The CRC-32 of COUNT bytes of FILE from AT (crcOf's CRC before them); whether they could be read.
	// Batch 51e: its buffer the size of the bytes, up to 1 MiB (51d's 1 MiB
	// for each call: a Windows save of a million small unknown blocks took
	// 12.7 s instead of 2.7 s).
	Bool fileCrc( FILE *file, long at, long count, UnsignedInt &crc )
	{
		clearerr( file );
		if( count < 0 || fseek( file, at, SEEK_SET ) != 0 )
			return FALSE;
		std::vector< UnsignedByte > piece( (size_t)( count < ( 1L << 20 ) ? count : ( 1L << 20 ) ) );
		while( count > 0 )
		{
			const size_t want = (size_t)count < piece.size() ? (size_t)count : piece.size();
			if( fread( &piece[ 0 ], want, 1, file ) != 1 )
				return FALSE;
			crc = crcOf( &piece[ 0 ], want, crc );
			count -= (long)want;
		}
		return TRUE;
	}

	// Whether the SIZE bytes of FILE at DATA are a native block's: a version
	// from 2 on (the first with a checksum) and the checksum of the contents
	// after the version byte as their last four bytes. Read once, in pieces.
	Bool isNativeContents( FILE *file, long data, Int size )
	{
		UnsignedByte version = 0;
		UnsignedInt saved = 0;
		clearerr( file );
		if( size < 1 + 2 * (Int)sizeof( UnsignedInt ) || fseek( file, data, SEEK_SET ) != 0 || fread( &version, 1, 1, file ) != 1 || version < 2 )
			return FALSE;
		UnsignedInt crc = version >= 11 ? crcOf( &version, 1 ) : 0;
		if( !fileCrc( file, data + 1, size - 1 - (long)sizeof( saved ), crc ) || fread( &saved, sizeof( saved ), 1, file ) != 1 )
			return FALSE;
		return crc == saved;
	}

	// Where the file's last "SG_EOF" is (after its length byte), or -1.
	long findEnd( FILE *file )
	{
		static const char kEnd[] = "\006SG_EOF";
		const size_t length = sizeof( kEnd ) - 1;
		long end = -1;
		eachPiece( file, 0, length - 1, [&]( long first, const UnsignedByte *bytes, size_t count )
		{
			for( const UnsignedByte *p = bytes; count >= length && p + length <= bytes + count; ++p )
			{
				p = (const UnsignedByte *)memmem( p, bytes + count - p, kEnd, length );
				if( p == nullptr )
					break;
				end = first + (long)( p - bytes );
			}
			return TRUE;
		} );
		return end;
	}

	// Whether FILE holds the marker's sixteen bytes anywhere (batch 51d): a
	// marker whose name or size is damaged still says what the file is.
	Bool hasMarkerBytes( FILE *file )
	{
		Bool found = FALSE;
		eachPiece( file, 0, sizeof( kMarkerMagic ) - 1, [&]( long, const UnsignedByte *bytes, size_t count )
		{
			found = memmem( bytes, count, kMarkerMagic, sizeof( kMarkerMagic ) ) != nullptr;
			return !found;
		} );
		return found;
	}

	// Whether FILE, a save without the marker (a Windows build's, or a native
	// one of block version 5 to 11, from before batch 51d), has a damaged native
	// block that its chain of blocks (each a name after its length, a size and
	// that many bytes; "SG_EOF" ends the file) does not lead to. The name alone
	// says nothing (batch 49b): any text of a save may be it, a map's folder or
	// a script's name in a Windows build's save, too, so it counts only where a
	// block's header is:
	//  - where the chain is at a block whose name is the native block's, up to
	//    3 bytes changed; or
	//  - where the chain is at a block whose name no Windows build writes and
	//    whose contents end with their checksum (a name damaged in 4 or more
	//    bytes; batch 51b); or
	//  - in a file whose chain is broken before "SG_EOF": where the native
	//    block's name, up to 3 bytes changed, is followed by a size that
	//    reaches the file's end, or (the last such name only) by contents that
	//    end with their checksum there.
	// Batch 51d: in linear time (51c's search of a broken chain checksummed the
	// rest of the file at every byte of the native name's length, 329 s for a
	// 251 MB save), and without 51c's guesses by a name's length: a Windows
	// build's save whose last block has an unknown name of 22 characters loads
	// again. A save with the marker never gets here (preloadBlock).
	//
	// Batch 51e: where the chain is at a block whose name has the native
	// block's length (22) but is no Windows build's, the end of its contents
	// tells it too (block versions 10 on: the contents end with the offset of
	// the block's size field and the checksum of the file before it, then the
	// checksum of the contents): the checksum of the file before the block,
	// with the native block's name in place of its own; or the offset, with a
	// version byte of 10 to this build's. Each is 32 bits that an unknown
	// block of a Windows build holds only by a chance of about 1 in 4 billion.
	// So a name damaged in 4 or more bytes and one more damaged byte anywhere
	// (the file before the block, the contents, either word, the checksum) is
	// still refused.
	//
	// What is not told, and loads as a Windows build's save (in general it
	// cannot be told from a block a Windows build's extension wrote, which a
	// Windows build skips): an old save (no marker) whose native block's name
	// is damaged in 4 or more bytes and
	//  - whose block is of version 5 to 9 (no offset or file checksum) and
	//    whose contents are damaged too; or
	//  - whose contents' checksum, the file checksum word and the offset word
	//    (or the version byte) are all damaged; or
	//  - whose name's length byte is damaged too, or whose chain of blocks is
	//    broken before it (no block header to start from).
	Bool hasLostBlock( FILE *file )
	{
		const size_t length = strlen( kNativeBlock );
		clearerr( file );
		if( fseek( file, 0, SEEK_END ) != 0 )
			return FALSE;
		const long fileSize = ftell( file );
		const long end = findEnd( file );
		if( end < 0 )
			return FALSE;	// cut short, or its end overwritten: the load fails at its end
		// The checksum of the file up to crcTo (the chain only goes forward:
		// each byte is read once).
		long crcTo = 0;
		UnsignedInt crcBefore = 0;
		const auto endTells = [&]( long at, long data, Int size ) -> Bool
		{
			UnsignedByte version = 0;
			UnsignedInt words[ 2 ] = { 0, 0 };	// the offset of the size field, the file's checksum before it
			clearerr( file );
			if( size < 1 + (Int)sizeof( words ) + (Int)sizeof( UnsignedInt ) || fseek( file, data, SEEK_SET ) != 0 || fread( &version, 1, 1, file ) != 1 ||
					fseek( file, data + size - (long)( sizeof( words ) + sizeof( UnsignedInt ) ), SEEK_SET ) != 0 || fread( words, sizeof( words ), 1, file ) != 1 )
				return FALSE;
			if( words[ 0 ] == (UnsignedInt)( data - (long)sizeof( Int ) ) && version >= 10 && version <= kBlockVersion )
				return TRUE;
			if( !fileCrc( file, crcTo, at + 1 - crcTo, crcBefore ) )
				return FALSE;
			crcTo = at + 1;
			return words[ 1 ] == crcOf( (const UnsignedByte *)kNativeBlock, length, crcBefore );
		};
		for( long at = 0; at < fileSize; )
		{
			if( at == end )
				return FALSE;
			UnsignedByte header[ 1 + 255 + sizeof( Int ) ];
			clearerr( file );
			if( fseek( file, at, SEEK_SET ) != 0 || fread( header, 1, 1, file ) != 1 )
				break;
			const size_t nameLength = header[ 0 ];
			if( fread( header + 1, nameLength + sizeof( Int ), 1, file ) != 1 )
				break;
			if( isNearName( header + 1, nameLength, kNativeBlock ) )
				return TRUE;
			Int size = -1;
			memcpy( &size, header + 1 + nameLength, sizeof( size ) );
			const long data = at + 1 + (long)nameLength + (long)sizeof( Int );
			if( size < 0 || size > fileSize - data )
				break;
			if( !isWindowsBlockName( header + 1, nameLength ) && isNativeContents( file, data, size ) )
				return TRUE;	// its name damaged in more bytes than isNearName allows (batch 51b)
			if( nameLength == length && !isWindowsBlockName( header + 1, nameLength ) && endTells( at, data, size ) )
				return TRUE;	// and its contents damaged too (batch 51e)
			at = data + size;
		}
		// The chain is broken: the native block's name where a header's would be.
		// By the pigeonhole, a name with at most 3 bytes changed has one of these
		// four parts unchanged.
		static const size_t kParts[ 5 ] = { 0, 6, 12, 17, 22 };
		long last = -1;
		Bool found = FALSE;
		eachPiece( file, 0, length + sizeof( Int ) - 1, [&]( long first, const UnsignedByte *bytes, size_t count )
		{
			for( Int part = 0; part < 4 && !found; ++part )
			{
				const size_t from = kParts[ part ], partLength = kParts[ part + 1 ] - from;
				for( const UnsignedByte *p = bytes + from; !found && p + partLength <= bytes + count; ++p )
				{
					p = (const UnsignedByte *)memmem( p, bytes + count - p, kNativeBlock + from, partLength );
					if( p == nullptr )
						break;
					const UnsignedByte *name = p - from;
					const long at = first + (long)( name - bytes );
					if( name + length + sizeof( Int ) > bytes + count || at + (long)( length + sizeof( Int ) ) > end || !isNearName( name, length, kNativeBlock ) )
						continue;
					Int size = -1;
					memcpy( &size, name + length, sizeof( size ) );
					const long data = at + (long)( length + sizeof( Int ) );
					if( size >= 0 && size == end - data )
						found = TRUE;
					else if( at > last )
						last = at;
				}
			}
			return !found;
		} );
		if( found )
			return TRUE;
		if( last >= 0 )
		{
			const long data = last + (long)( length + sizeof( Int ) );
			return isNativeContents( file, data, (Int)( end - data ) );
		}
		return FALSE;
	}

	// The checksum of the first LENGTH bytes of FILE, whose place is kept; whether they could be read.
	Bool fileChecksum( FILE *file, long length, UnsignedInt &checksum )
	{
		const long place = ftell( file );
		UnsignedInt crc = 0;
		const Bool ok = place >= 0 && length > 0 && fileCrc( file, 0, length, crc );
		clearerr( file );
		if( fseek( file, place, SEEK_SET ) != 0 )
			throw SC_INVALID_DATA;
		checksum = ok ? crc : 0;
		return ok;
	}

	// The file an Xfer writes (its member is protected: reached through a derived class's name for it).
	struct SavedFile : public XferSave
	{
		static FILE *of( Xfer *xfer )
		{
			FILE *XferSave::*file = &SavedFile::m_fileFP;
			XferSave *save = dynamic_cast< XferSave * >( xfer );
			return save ? save->*file : nullptr;
		}
	};

	// Reads the save file's native block ahead: BLOCK_LOADED with its contents
	// in s_blockXfer and its side channel's bytes in SIDE; BLOCK_NONE without
	// one; BLOCK_NEWER when it is to be skipped, as a Windows build skips it;
	// BLOCK_DAMAGED when the load is to be refused (s_blockNote says why).
	void preloadBlock( const AsciiString &path, std::vector< UnsignedByte > &side )
	{
		s_blockState = BLOCK_NONE;
		s_blockNote.clear();
		s_loadedBlockVersion = 0;
		s_blockSizes.clear();
		s_blockXfer.bytes().clear();
		s_fileDamaged = FALSE;
		FILE *fp = fopen( path.str(), "rb" );
		if( fp == nullptr )
			return;
		fseek( fp, 0, SEEK_END );
		const long fileSize = ftell( fp );
		fseek( fp, 0, SEEK_SET );
		std::vector< UnsignedByte > &body = s_blockXfer.bytes();
		for( ;; )
		{
			UnsignedByte len = 0;
			char token[ 256 ];
			Int size = 0;
			if( fread( &len, 1, 1, fp ) != 1 || ( len > 0 && fread( token, len, 1, fp ) != 1 ) )
				break;
			token[ len ] = 0;
			const long before = ftell( fp );
			if( strcmp( token, "SG_EOF" ) == 0 || fread( &size, sizeof( size ), 1, fp ) != 1 || size < 0 || size > fileSize - ftell( fp ) )
				break;
			if( strcmp( token, kNativeBlock ) != 0 )
			{
				if( fseek( fp, size, SEEK_CUR ) != 0 )
					break;
				continue;
			}
			s_blockSizes.push_back( size );
			if( s_blockSizes.size() > 1 )
			{
				s_blockState = BLOCK_DAMAGED;
				s_blockNote = "the block is in the file twice";
				fseek( fp, size, SEEK_CUR );
				continue;
			}
			XferVersion version = 0;
			if( size < 1 || fread( &version, 1, 1, fp ) != 1 )
			{
				s_blockState = BLOCK_DAMAGED;
				s_blockNote = "the block is empty";
				continue;
			}
			body.resize( size - 1 );
			if( size > 1 && fread( &body[ 0 ], size - 1, 1, fp ) != 1 )
			{
				s_blockState = BLOCK_DAMAGED;
				s_blockNote = "the block is cut short";
				break;
			}
			if( version == 0 )
			{
				s_blockState = BLOCK_DAMAGED;
				s_blockNote.format( "the block's version is %d", (Int)version );
				continue;
			}
			if( version >= 2 )
			{
				UnsignedInt saved = 0;
				if( body.size() < sizeof( saved ) )
				{
					s_blockState = BLOCK_DAMAGED;
					s_blockNote = "the block has no checksum";
					continue;
				}
				memcpy( &saved, &body[ body.size() - sizeof( saved ) ], sizeof( saved ) );
				body.resize( body.size() - sizeof( saved ) );
				if( contentsChecksum( version, body ) != saved )
				{
					s_blockState = BLOCK_DAMAGED;
					s_blockNote = "the block's checksum does not match its contents";
					continue;
				}
			}
			if( version >= 10 && body.size() >= 8 )
			{
				UnsignedInt saved[ 2 ], checksum = 0;
				memcpy( saved, &body[ body.size() - sizeof( saved ) ], sizeof( saved ) );
				if( saved[ 0 ] != 0 && ( saved[ 0 ] != (UnsignedInt)before || !fileChecksum( fp, before, checksum ) || checksum != saved[ 1 ] ) )
					s_fileDamaged = TRUE;
			}
			if( version > kBlockVersion )
			{
				s_blockState = BLOCK_NEWER;
				s_blockNote.format( "the block's version %d is newer than this build's %d", (Int)version, (Int)kBlockVersion );
				continue;
			}
			Int sideSize = -1;
			if( body.size() >= sizeof( sideSize ) )
				memcpy( &sideSize, &body[ 0 ], sizeof( sideSize ) );
			if( sideSize < 0 || (size_t)sideSize > body.size() - sizeof( sideSize ) )
			{
				s_blockState = BLOCK_DAMAGED;
				s_blockNote = "the block's side channel size is out of range";
				continue;
			}
			side.assign( body.begin() + sizeof( sideSize ), body.begin() + sizeof( sideSize ) + sideSize );
			// Its contents read as its version's, to the last byte, before the
			// load relies on them (batch 46c): a version 1 block has no
			// checksum (a later block whose version byte says 1 was refused by
			// the load, not skipped), and a checksum does not make the contents
			// right. The side channel is read by the engine's blocks, later.
			if( !probeBlock( version ) )
			{
				s_blockState = BLOCK_DAMAGED;
				s_blockNote.format( "the block's contents do not read as version %d's", (Int)version );
				side.clear();
				continue;
			}
			s_loadedBlockVersion = version;
			s_blockState = BLOCK_LOADED;
		}
		// No native block where the chain leads (batch 51d): a native build's
		// save, known by its marker, has lost it; one without the marker (a
		// Windows build's, or an older native one) is judged by hasLostBlock.
		// Batch 51e: the marker is known by its sixteen bytes only, wherever
		// they are, never by a name like its own (51d took a block whose name
		// was within 3 bytes of "CHUNK_NativeSave" for it, and refused a
		// Windows save with an unknown block "CHUNK_NativeSafe").
		if( s_blockState == BLOCK_NONE && hasMarkerBytes( fp ) )
		{
			s_blockState = BLOCK_DAMAGED;
			s_blockNote = "the save is a native build's (its marker), but its native block is damaged or not where the file's blocks lead to";
		}
		else if( s_blockState == BLOCK_NONE && hasLostBlock( fp ) )
		{
			s_blockState = BLOCK_DAMAGED;
			s_blockNote = "the block is not where the file's blocks lead to";
		}
		fclose( fp );
		if( s_blockState != BLOCK_LOADED )
		{
			side.clear();
			body.clear();
			s_loadedBlockVersion = 0;
		}
	}
}

// What a load with the native block could not put back as saved (batch 46c):
// each one also a debug build's DEBUG_CRASH, and on stderr in every build, and
// the driver's save and load checks fail on any (rtsNativeLastLoadProblems).
// Upstream's load would have run on regardless; so does this one, with the
// load's own state in its place.
static AsciiString s_loadProblems;

static void loadProblem( const char *format, ... )
{
	char text[ 512 ];
	va_list args;
	va_start( args, format );
	vsnprintf( text, sizeof( text ), format, args );
	va_end( args );
	if( s_loadProblems.isNotEmpty() )
		s_loadProblems.concat( "; " );
	s_loadProblems.concat( text );
	fprintf( stderr, "NativeSaveState: %s\n", text );
	DEBUG_CRASH(( "NativeSaveState: %s", text ));
}

/// What the last load with the native block could not restore as saved, or
/// null when everything was.
const char *rtsNativeLastLoadProblems()
{
	return s_loadProblems.isEmpty() ? nullptr : s_loadProblems.str();
}

// GameState::xferSaveData (NativeShadow's gamestate-side-* patches), before the
// blocks: opens the side channel for a save game's save or load.
static Bool s_lastLoadNative = FALSE;
// The engine objects whose load post-process is to keep what the side channel
// gave them (rtsNativeXferTeamRef, rtsNativeTakeSideLoaded): this load's.
static std::set< const void * > s_sideLoaded;
// The team pointers the side channel gave as IDs, set in the block's
// post-process (NativeSaveState::loadPostProcess). The teams load before the
// objects, so a lookup at the object's xfer would find them too; the batch 46c
// sweep's mutant that does so survives every setup.
static std::vector< std::pair< Team **, TeamID > > s_teamRefs;

// A save without the side channel (batch 51e, for the tests' driver): each
// block as a Windows build writes it (a Zero Hour map's areas in Generals with
// every point), the native block without the side channel's state; with that
// block and the marker taken out, the layout of a Windows build's save.
static Bool s_windowsLayoutSave = FALSE;

void rtsNativeSetWindowsLayoutSave( Bool on )
{
	s_windowsLayoutSave = on;
}

void rtsNativeSideBegin( Xfer *xfer, Int which )
{
	s_sideMain = nullptr;
	if( which != SNAPSHOT_SAVELOAD )
		return;
	if( xfer->getXferMode() == XFER_SAVE && s_windowsLayoutSave )
		return;
	if( xfer->getXferMode() == XFER_SAVE )
	{
		s_side.start( XFER_SAVE );
		s_sideMain = xfer;
	}
	else if( xfer->getXferMode() == XFER_LOAD )
	{
		s_side.start( XFER_LOAD );
		s_side.bytes().clear();
		s_loadProblems.clear();
		s_sideLoaded.clear();
		s_teamRefs.clear();
		preloadBlock( xfer->getIdentifier(), s_side.bytes() );
		if( s_fileDamaged || s_blockState == BLOCK_DAMAGED )
		{
			fprintf( stderr, "NativeSaveState: the save '%s' is damaged%s%s\n", xfer->getIdentifier().str(), s_fileDamaged ? "" : ": ", s_fileDamaged ? "" : s_blockNote.str() );
			throw SC_INVALID_DATA;	// GameState::loadGame's: the load fails before it reads anything
		}
		s_lastLoadNative = s_blockState == BLOCK_LOADED;
		if( s_lastLoadNative )
			s_sideMain = xfer;
		else if( s_blockNote.isNotEmpty() )
			DEBUG_LOG(( "NativeSaveState: the native block is skipped: %s", s_blockNote.str() ));
	}
}

/// Whether the last load's file had the native block (a native build's save),
/// or not (a Windows build's, loaded as on Windows). For the driver's checks.
Bool rtsNativeLastLoadHadBlock()
{
	return s_lastLoadNative;
}

/// Why the last load skipped the file's native block (one of a newer version)
/// or was refused for it (a damaged one), or null when neither.
const char *rtsNativeLastLoadBlockNote()
{
	return s_lastLoadNative || s_blockNote.isEmpty() ? nullptr : s_blockNote.str();
}

// The patched xfer functions: XFER itself when VERSION has the fields (NEEDED
// or newer: the non-retail format, or a side channel's own content), the side
// channel while one is open for XFER's save or load, else null (the retail
// behaviour: a Windows save, a CRC).
Xfer *rtsNativeSideXfer( Xfer *xfer, XferVersion version, XferVersion needed )
{
	if( version >= needed || xfer == &s_side || ( xfer == s_inBlock && xfer != nullptr ) )
		return xfer;
	if( s_sideMain != nullptr && xfer == s_sideMain )
		return &s_side;
	return nullptr;
}

// Whether this load's side channel gave OWNER its state (forgotten once asked):
// its load post-process then keeps it.
Bool rtsNativeTakeSideLoaded( const void *owner )
{
	return s_sideLoaded.erase( owner ) != 0;
}

// As rtsNativeSideXfer, for fields the side channel carries from the native
// block's version SINCE on (batch 46b: 2): null while loading an older block,
// which does not have them (they keep what the load gives them).
Xfer *rtsNativeSideXferSince( Xfer *xfer, XferVersion version, XferVersion needed, Int since )
{
	Xfer *x = rtsNativeSideXfer( xfer, version, needed );
	if( x == nullptr || ( x == xfer && version >= needed ) )
		return x;
	if( x->getXferMode() == XFER_LOAD && (Int)s_loadedBlockVersion < since )
		return nullptr;
	return x;
}

// A count of side channel entries (batch 46e) of at least UNIT bytes each:
// from block version WIDE on an UnsignedInt, before it an UnsignedShort (the
// layout of the older blocks), checked on load against the side channel's
// bytes left before anything is sized by it. A save writes the wide form (it
// writes the current version), so a count past 65535 no longer wraps.
void rtsNativeSideXferCount( Xfer *x, UnsignedInt *count, UnsignedInt unit, Int wide )
{
	if( x->getXferMode() == XFER_LOAD && x == &s_side && (Int)s_loadedBlockVersion < wide )
	{
		UnsignedShort narrow = 0;
		x->xferUnsignedShort( &narrow );
		*count = narrow;
	}
	else
		x->xferUnsignedInt( count );
	if( x->getXferMode() == XFER_LOAD && x == &s_side && *count > s_side.remaining() / ( unit ? unit : 1 ) )
	{
		DEBUG_CRASH(( "NativeSaveState: a side channel count of %u past its end", *count ));
		throw SC_INVALID_DATA;
	}
}

// The guard machines' inner, outer and attack-aggressor states (AIGuard.cpp,
// AITNGuard.cpp, AIGuardRetaliate.cpp: NativeShadow's guard-substates
// patches): their xfer saves a version only, and their load post-process
// entered them again (the inner and aggressor states; the outer states' reads
// "AIGuardOuterState onEnter();", a declaration, and does nothing): a new
// attack sub-state, its own state machine started over, the nemesis taken
// again from the last damage, the weapon's shot count reset; and the outer
// state came back with no attack at all. Here, through the side channel: the
// exit conditions' fields the state has (null when it has not), a flag
// (AITNGuardInnerState's enemy scan), and the attack and enter sub-states,
// made as the state's onEnter makes them and loaded as the AI's own attack and
// enter states are (their snapshots, post-processed with the others).
void rtsNativeXferGuardSubStates( Xfer *xfer, StateMachine *machine, AttackExitConditionsInterface *exit,
	Int *conditions, Coord3D *center, Real *radiusSqr, UnsignedInt *giveUpFrame, Bool *flag,
	AIAttackState **attack, Bool follow, AIEnterState **enter )
{
	if( conditions )
		xfer->xferInt( conditions );
	if( center )
		xfer->xferCoord3D( center );
	if( radiusSqr )
		xfer->xferReal( radiusSqr );
	if( giveUpFrame )
		xfer->xferUnsignedInt( giveUpFrame );
	if( flag )
		xfer->xferBool( flag );
	const Bool loading = xfer->getXferMode() == XFER_LOAD;
	Bool has = *attack != nullptr;
	xfer->xferBool( &has );
	if( loading && !has && *attack )
	{
		deleteInstance( *attack );
		*attack = nullptr;
	}
	if( loading && has && *attack == nullptr )
		*attack = newInstance( AIAttackState )( machine, follow, TRUE, FALSE, exit );
	if( has )
		xfer->xferSnapshot( *attack );
	if( enter == nullptr )
		return;
	has = *enter != nullptr;
	xfer->xferBool( &has );
	if( loading && !has && *enter )
	{
		deleteInstance( *enter );
		*enter = nullptr;
	}
	if( loading && has && *enter == nullptr )
		*enter = newInstance( AIEnterState )( machine );
	if( has )
		xfer->xferSnapshot( *enter );
}

// An attack's states other than its current one (StateMachine.cpp): the retail
// format saves only a machine's current state, and the others came back as
// their constructors left them, though a state keeps fields from one entry to
// the next (the attack's approach and pursue states end their first approach on
// exit; after a load they took it again and aimed the turret at mood targets).
// Only the attack machine's: elsewhere an idle state can own a machine never
// started (a dozer's action state), which no xfer can save. Their own load
// post-process is not run: a state that is not active is not resumed.
//
// From block version 2 on, an AI machine's idle move states too, their
// AIInternalMoveToState fields only (rtsNativeXferIdleMove): a state keeps them
// from one entry to the next (AIFollowPathState::onEnter asks for its first path
// before it sets whether the goal is adjusted, so the path took the flag its
// last entry left; after a load, the constructor's: another path, the CRC off).
void rtsNativeXferIdleMove( Xfer *xfer, AIInternalMoveToState *state )
{
	state->AIInternalMoveToState::xfer( xfer );
	xfer->xferBool( &state->m_tryOneMoreRepath );
}

void rtsNativeXferIdleStates( Xfer *xfer, StateMachine *machine, std::map<StateID, State *> &states, State *current )
{
	if( dynamic_cast<AIStateMachine *>( machine ) != nullptr )
	{
		if( xfer->getXferMode() == XFER_LOAD && s_loadedBlockVersion < 2 )
			return;
		Int count = (Int)states.size();
		xfer->xferInt( &count );
		if( count != (Int)states.size() )
			throw SC_INVALID_DATA;
		for( std::map<StateID, State *>::iterator i = states.begin(); i != states.end(); ++i )
		{
			StateID id = i->first;
			xfer->xferUnsignedInt( &id );
			AIInternalMoveToState *move = i->second != current ? dynamic_cast<AIInternalMoveToState *>( i->second ) : nullptr;
			Bool has = move != nullptr;
			xfer->xferBool( &has );
			if( id != i->first || has != ( move != nullptr ) )
				throw SC_INVALID_DATA;
			if( move != nullptr )
				rtsNativeXferIdleMove( xfer, move );
		}
		return;
	}
	if( dynamic_cast<AttackStateMachine *>( machine ) == nullptr )
		return;
	Int count = (Int)states.size();
	xfer->xferInt( &count );
	if( count != (Int)states.size() )
		throw SC_INVALID_DATA;
	for( std::map<StateID, State *>::iterator i = states.begin(); i != states.end(); ++i )
	{
		StateID id = i->first;
		xfer->xferUnsignedInt( &id );
		const Bool idle = i->second != nullptr && i->second != current;
		Bool has = idle;
		xfer->xferBool( &has );
		if( id != i->first || has != idle )
			throw SC_INVALID_DATA;
		if( idle )
			SnapshotAccess::call( i->second, xfer );
	}
}

// TRUE while GameState::loadGame runs: the patched SpecialPowerModule
// constructor registers no superweapon timer then (the load creates each
// object on the neutral team, so the timer went to the neutral player; the
// module's load post-process registers it for the object's own player).
Bool rtsNativeInLoadGame()
{
	return TheGameState != nullptr && TheGameState->isInLoadGame();
}

class NativeSaveState : public Snapshot
{
public:
	NativeSaveState() : m_loaded( FALSE ), m_partitionPending( FALSE ), m_zonesNextFrame( 0 ), m_mapCells( 0 ), m_fixedPathfinding( FALSE ), m_forceCleanCells( FALSE ), m_inputEnabled( TRUE ),
		m_hasV2( FALSE ), m_ignoreObstacleID( INVALID_ID ), m_zonesSaved( FALSE ), m_zoneMax( 0 ), m_zoneTables( FALSE ), m_zoneBlocksX( 0 ), m_zoneBlocksY( 0 ),
		m_hasV3( FALSE ), m_nextFormationID( 0 ), m_hasV4( FALSE ), m_scorchCount( -1 ), m_retaliationOrder( 0 ), m_victoryLocalDefeated( FALSE ), m_victorySingleAlliance( FALSE ), m_victoryEndFrame( 0 ) { m_logicalExtent.lo.x = m_logicalExtent.lo.y = m_logicalExtent.hi.x = m_logicalExtent.hi.y = 0; }

	virtual void crc( Xfer *xfer ) override {}
	virtual void xfer( Xfer *xfer ) override;
	virtual void loadPostProcess() override;
	void afterLoadPartition();
	static Bool probe( XferVersion version );

private:
	struct Sighting
	{
		Coord3D where;
		Real howFar;
		PlayerMaskType forWhom;
		UnsignedInt data;
	};
	struct ObjectState
	{
		ObjectID id;
		Int cellX, cellY;			///< PartitionData::m_lastCell, -1 when none
		Sighting threat, value;	///< Object::m_partitionLastThreat, m_partitionLastValue
		AsciiString attackInfo;	///< the AI's attack priority set, empty for the default
		Int iPosX, iPosY, iPosZ;	///< Object::m_iPos
		UnsignedInt enteredOrExitedFrame;
		std::vector< Int > triggerIDs;	///< Object::m_triggerInfo, each trigger's ID
		std::vector< UnsignedByte > triggerFlags;	///< entered, exited, isInside: bits 0, 1, 2
	};
	struct TeamState
	{
		TeamID id;
		Bool enteredOrExited;
	};
	struct ConditionCache
	{
		Int data;
		Int frame;
	};
	struct GroupState
	{
		UnsignedInt id;
		std::vector< ObjectID > members;
		UnsignedInt memberCount;	///< AIGroup::m_memberListSize
		Real speed;
		Bool dirty;
		Path *groundPath;	///< loaded, not yet given to a group
	};
	struct CellValues
	{
		Int cell;
		Int player;
		UnsignedInt threat, cash;
	};

	static void xferSighting( Xfer *xfer, Sighting *s );
	static void getSighting( const SightingInfo *info, Sighting *s );
	static void setSighting( SightingInfo *info, const Sighting &s );
	static void getConditions( std::vector< Condition * > *conditions );
	static void checkCount( Xfer *x, Int count, Int unit );
	void clear();
	void load( Xfer *xfer );
	void collect();
	void collectV2();
	void xferBody( Xfer *x, XferVersion version, std::vector< UnsignedByte > &side );
	void xferV2( Xfer *x );
	void restoreV2();
	Bool restoreZones( Pathfinder *pathfinder );
	void restoreBridges( Pathfinder *pathfinder );
	static void xferZoneRuns( Xfer *x, std::vector< UnsignedShort > &values, Int expected );
	static zoneStorageType **zoneTables( PathfindZoneManager &zm, Int n );

	Bool m_loaded;
	UnsignedInt m_random[ 7 ];
	ObjectID m_objectIDCounter;
	DrawableID m_drawableIDCounter;
	Int m_queueHead, m_queueTail;
	UnsignedInt m_fileBytes = 0;	///< the file's length before the block (batch 50; 0 not known)
	UnsignedInt m_fileChecksum = 0;	///< and its checksum
	Int m_cellsExamined;	///< Pathfinder::m_cumulativeCellsAllocated (in the logic CRC; the queue's next update resets it)
	std::vector< ObjectID > m_queue;
	std::vector< ObjectState > m_objects;
	Int m_cellCount;
	std::vector< CellValues > m_cells;
	UnsignedInt m_frameObjectsChangedTriggerAreas;
	UnsignedInt m_frameObjectCountChanged;
	std::vector< TeamState > m_teams;
	std::vector< ConditionCache > m_conditions;
	std::vector< DrawableID > m_drawables;
	UnsignedInt m_nextGroupID;
	std::vector< GroupState > m_groups;
	struct PlayerState
	{
		Int production, consumption;
		Bool radarDisabled;
		Bool retaliation;	///< Zero Hour's logical retaliation mode (FALSE in Generals)
	};
	std::vector< PlayerState > m_players;
	struct SleepyEntry
	{
		ObjectID id;	///< the update module's object
		Int module;		///< its index among the object's update modules
	};
	std::vector< SleepyEntry > m_sleepy;	///< GameLogic's sleepy update heap, in its array's order
	struct CellOrder
	{
		Int cell;
		std::vector< ObjectID > ids;	///< the objects in the cell, in its COI list's order (ghost objects left out)
	};
	std::vector< CellOrder > m_cellOrder;	///< the partition cells' object lists, each in its order
	std::vector< ObjectID > m_dirty;	///< the partition's dirty modules, in the list's order
	std::vector< UnsignedByte > m_dirtyCells;	///< each one's need: 1 cells and collisions, 0 collisions only
	std::vector< std::pair< Int, Int > > m_dirtyLastCells;	///< each one's last cell as saved (loaded only; -1 when none)
	struct LastCell { ObjectID id; Int cellX, cellY; };
	std::vector< LastCell > m_lastCells;	///< every partitioned object's last cell as saved (loaded only; batch 46e)
	Bool m_partitionPending;	///< loaded; put back after the load's partition update (afterLoadPartition)
	struct PathCell
	{
		Int layer, x, y;
		ObjectID goal, pos, aircraft;	///< PathfindCellInfo's unit IDs (INVALID_ID when none)
	};
	std::vector< PathCell > m_pathCells;	///< the pathfinder's cells with a unit's goal or position
	UnsignedInt m_zonesNextFrame;	///< PathfindZoneManager::m_nextFrameToCalculateZones
	static PathfindCell *pathCell( Pathfinder *pathfinder, Int layer, Int x, Int y );
	static TeamID liveTeamID( const Team *team );
	friend void rtsNativeXferTeamRef( Xfer *xfer, const void *owner, Team **team );
	struct DelayedDamage
	{
		AsciiString weapon;	///< the weapon template's name
		Coord3D pos;
		UnsignedInt frame;
		ObjectID source, victim;
		Real bonus[ WeaponBonus::FIELD_COUNT ];
	};
	std::vector< DelayedDamage > m_delayedDamage;	///< WeaponStore::m_weaponDDI, in its order
	struct InfoObstacle
	{
		Int cell;	///< the ground cell's index (x, then y, over the pathfinder's extent)
		ObjectID id;
		UnsignedByte bits;	///< 1 fence, 2 transparent
	};
	Int m_mapCells;	///< the pathfinder's ground cells when saved
	std::vector< UnsignedByte > m_cellBits;	///< each ground cell's type, pinched (0x10), fence (0x20), transparent (0x40) and has-an-obstacle (0x80) bits
	std::vector< ObjectID > m_cellObstacles;	///< the obstacle IDs of the cells that have one, in the cells' order
	std::vector< InfoObstacle > m_infoObstacles;	///< the obstacles the cells' infos record (retail allocation)
	Bool m_fixedPathfinding, m_forceCleanCells;	///< the pathfinder's failover (s_useFixedPathfinding, s_forceCleanCells)
	Bool m_inputEnabled;	///< InGameUI::m_inputEnabled (a script's cinematic turns it off)
	void restoreCells( Pathfinder *pathfinder );

	// Version 2 (batch 46b).
	Bool m_hasV2;	///< loaded from a version 2 block (or saving): the state below is there
	ObjectID m_ignoreObstacleID;	///< Pathfinder::m_ignoreObstacleID (in the logic CRC)
	// Pathfinder::m_logicalExtent: the map's active area in cells, which only
	// Pathfinder::processPathfindQueue sets (not in a frame that recalculates
	// the zones). A load left it empty until then, and the frame's object
	// updates ran before it: a human's unit adjusted its destination off the
	// area's cells (checkForAdjust), and the paths' straight-line checks
	// stopped at its edge (an AI's searches examined other cells).
	IRegion2D m_logicalExtent;
	// Each bridge or wall layer (LAYER_GROUND + 1 on): flags (1 the layer is
	// destroyed, 2 a bridge has the layer, 4 its BridgeInfo::damageStateChanged)
	// and the bridge's BridgeInfo::curDamageState. A load made the bridges
	// anew, whole: a bridge that was rubble stayed passable to the pathfinder
	// and whole to TerrainLogic until its next damage change.
	std::vector< UnsignedByte > m_layerStates;
	// The pathfinder's zones as saved (PathfindZoneManager, its zone blocks,
	// each cell's and each bridge layer's zone): a load calculated them anew at
	// once, though the saved game recalculates them only at their next frame
	// (m_zonesNextFrame) and searched over the older zones until then.
	Bool m_zonesSaved;
	UnsignedShort m_zoneMax;	///< PathfindZoneManager::m_maxZone
	Bool m_zoneTables;	///< whether its equivalency tables were there
	std::vector< UnsignedShort > m_zoneTableValues;	///< its six tables' first m_zoneMax entries
	Int m_zoneBlocksX, m_zoneBlocksY;
	struct BlockZones
	{
		UnsignedShort first, count;	///< ZoneBlock::m_firstZone, m_numZones
		UnsignedByte flags;	///< 1 interacts with a bridge, 2 marked passable, 4 has tables
		std::vector< UnsignedShort > tables;	///< its four tables' first m_numZones entries
	};
	std::vector< BlockZones > m_blockZones;
	std::vector< UnsignedShort > m_cellZones;	///< each ground cell's zone (x, then y, over the extent)
	std::vector< Int > m_layerZones;	///< each bridge or wall layer's zone (LAYER_GROUND + 1 on)
	std::vector< UnsignedShort > m_layerCellZones;	///< the used layers' cells' zones, in the extent's order

	// Version 3 (batch 46c).
	Bool m_hasV3;	///< loaded from a version 3 block (or saving): the state below is there
	// Each object's cached values (Thing; m_objects' order): the angle and
	// direction a load re-derives from the matrix (the running game set them
	// as given, a load's atan2 of the matrix differs in the last bits), and
	// the heights above the terrain and the water, which setPositionZ adjusts
	// by the change of z (a load computes them anew, some before the height
	// map is restored).
	struct ThingCache
	{
		Real angle;
		Coord3D dir;
		Real aboveTerrain, aboveTerrainOrWater;
		Int flags;
		Bool partitioned;	///< whether the object was in the partition (PartitionData), its last cell or not
	};
	std::vector< ThingCache > m_thingCaches;
	// Each object's partition cells (m_objects' order), in its intersections'
	// order: the running game's cells can be stale (a move under the
	// partition's threshold leaves them), and a load computed them anew.
	// Kept, as the cells' order, for afterLoadPartition (by object ID).
	struct ObjectCells
	{
		ObjectID id;
		std::vector< Int > cells;	///< y * the cell count in x + x, each
	};
	std::vector< ObjectCells > m_objectCells;
	// The SIDE and SPECIAL_POWER parameters of every script condition
	// (getConditions' order): the conditions keep state in them (a side's
	// player mask, a special power's next check frame).
	std::vector< Int > m_conditionParams;
	Int m_nextFormationID;	///< AI::m_nextFormationID

	void collectV3();
	void xferV3( Xfer *x );
	void restoreV3();
	void restoreObjectCells();

	// Version 4 (batch 46d).
	Bool m_hasV4;	///< loaded from a version 4 block (or saving): the state below is there
	// VictoryConditions (it has no xfer; victory-native-save.append): its
	// cached players' indices (-1 none), each one's defeated and victorious
	// flags, whether the local player's defeat was seen, whether one
	// alliance was left, and the frame the game ended.
	Int m_victoryPlayers[ MAX_PLAYER_COUNT ];
	Bool m_victoryDefeated[ MAX_PLAYER_COUNT ];
	Bool m_victoryVictorious[ MAX_PLAYER_COUNT ];
	Bool m_victoryLocalDefeated, m_victorySingleAlliance;
	UnsignedInt m_victoryEndFrame;

	void collectV4();
	void xferV4( Xfer *x );
	void restoreV4();

	enum { SCORCH_VALUES = 5 };
	Int m_scorchCount;	///< the terrain's scorch marks, -1 when not known (an older block, no W3D terrain)
	std::vector< Real > m_scorches;	///< SCORCH_VALUES each
	void collectV8();
	void xferV8( Xfer *x );
	void restoreV8();
	// Version 9 (batch 48c).
	UnsignedByte m_retaliationOrder;	///< a MSG_ENABLE_RETALIATION_MODE the next frame has yet to carry out: 0 none, 1 off, 2 on
	void collectV9();
	void xferV9( Xfer *x );
	void restoreV9();
	static void getConditionParams( const std::vector< Condition * > &conditions, std::vector< Parameter * > *params );
};

// The N-th update module of OBJ (in its behavior modules' order), or null.
static UpdateModulePtr nthUpdate( Object *obj, Int n )
{
	if( n < 0 )
		return nullptr;	// a damaged block's index (n-- below INT_MIN overflowed)
	for( BehaviorModule **b = obj->getBehaviorModules(); *b; ++b )
	{
#ifdef DIRECT_UPDATEMODULE_ACCESS
		UpdateModulePtr u = (UpdateModulePtr)( ( *b )->getUpdate() );
#else
		UpdateModulePtr u = ( *b )->getUpdate();
#endif
		if( u == nullptr )
			continue;
		if( n == 0 )
			return u;
		--n;
	}
	return nullptr;
}

// The pathfinder's cell at X, Y on LAYER (the ground, or a used bridge or wall
// layer), or null.
PathfindCell *NativeSaveState::pathCell( Pathfinder *pathfinder, Int layer, Int x, Int y )
{
	if( layer == LAYER_GROUND )
		return &pathfinder->m_map[ x ][ y ];
	if( pathfinder->m_layers[ layer ].isUnused() )
		return nullptr;
	return pathfinder->m_layers[ layer ].getCell( x, y );
}

// TeamPrototype::xfer (NativeShadow's team-production-script patch): the
// prototype's own copy of its production condition script, which the retail
// format leaves out (evaluateProductionCondition makes it at its first
// evaluation): whether there is one, its next evaluation frame, and its
// conditions' caches. A load makes the copy anew.
void rtsNativeXferScriptCaches( Xfer *xfer, Script *script );

void rtsNativeXferProductionScript( Xfer *xfer, Script **script, const AsciiString &name )
{
	Bool has = *script != nullptr;
	xfer->xferBool( &has );
	if( xfer->getXferMode() == XFER_LOAD )
	{
		deleteInstance( *script );
		*script = nullptr;
		if( has )
		{
			const Script *source = TheScriptEngine->findScriptByName( name );
			if( source == nullptr )
			{
				DEBUG_CRASH(( "NativeSaveState: no production condition script '%s'", name.str() ));
				throw SC_INVALID_DATA;
			}
			*script = source->duplicate();
		}
	}
	if( has )
		rtsNativeXferScriptCaches( xfer, *script );
}

// A team prototype's own copies of its generic scripts (Team.cpp's
// getGenericScript makes them at the first evaluation, and every team of the
// prototype evaluates them): whether they were made, which ones there are and
// their conditions' caches (from block version 2 on). A load makes them anew.
void rtsNativeXferGenericScripts( Xfer *xfer, Bool *retrieved, Script **scripts, const AsciiString *names, Int count )
{
	Bool has = *retrieved;
	xfer->xferBool( &has );
	if( !has )
	{
		if( *retrieved )
			throw SC_INVALID_DATA;	// a load's prototypes are new
		return;
	}
	Int n = count;
	xfer->xferInt( &n );
	if( n != count )
		throw SC_INVALID_DATA;
	if( xfer->getXferMode() == XFER_LOAD )
	{
		if( *retrieved )
			throw SC_INVALID_DATA;
		*retrieved = TRUE;
		for( Int i = 0; i < count; ++i )
		{
			const Script *source = names[ i ].isEmpty() ? nullptr : TheScriptEngine->findScriptByName( names[ i ] );
			scripts[ i ] = source != nullptr ? source->duplicate() : nullptr;
		}
	}
	for( Int i = 0; i < count; ++i )
	{
		Bool exists = scripts[ i ] != nullptr;
		xfer->xferBool( &exists );
		if( exists != ( scripts[ i ] != nullptr ) )
			throw SC_INVALID_DATA;
		if( exists )
			rtsNativeXferScriptCaches( xfer, scripts[ i ] );
	}
}

// A script copy's next evaluation frame and its conditions' caches.
void rtsNativeXferScriptCaches( Xfer *xfer, Script *script )
{
	UnsignedInt frame = script->getFrameToEvaluate();
	xfer->xferUnsignedInt( &frame );
	script->setFrameToEvaluate( frame );
	for( OrCondition *orCondition = script->getOrCondition(); orCondition; orCondition = orCondition->getNextOrCondition() )
		for( Condition *condition = orCondition->getFirstAndCondition(); condition; condition = condition->getNext() )
		{
			Int data = condition->getCustomData();
			xfer->xferInt( &data );
			condition->setCustomData( data );
#if !RTS_GENERALS
			Int customFrame = condition->getCustomFrame();
			xfer->xferInt( &customFrame );
			condition->setCustomFrame( customFrame );
#endif
			// Version 3: the parameters the conditions keep state in (a side's
			// player mask, a special power's next check frame).
			if( xfer->getXferMode() == XFER_SAVE || s_loadedBlockVersion >= 3 )
				for( Int p = 0; p < condition->getNumParameters(); ++p )
				{
					Parameter *param = condition->getParameter( p );
					if( param == nullptr || ( param->getParameterType() != Parameter::SIDE && param->getParameterType() != Parameter::SPECIAL_POWER ) )
						continue;
					Int value = param->getInt();
					xfer->xferInt( &value );
					param->friend_setInt( value );
				}
		}
}

// Reads the block's contents (s_blockXfer) into a scratch state, which is
// then dropped: whether they read as VERSION's to the last byte.
Bool NativeSaveState::probe( XferVersion version )
{
	NativeSaveState scratch;
	scratch.m_loaded = TRUE;	// the paths it reads are its own (clear)
	std::vector< UnsignedByte > none;
	s_blockXfer.start( XFER_LOAD );
	s_blockXfer.setOptions( XO_NO_POST_PROCESSING );
	s_inBlock = &s_blockXfer;
	const XferVersion was = s_loadedBlockVersion;
	s_loadedBlockVersion = version;
	Bool ok = TRUE;
	try
	{
		scratch.xferBody( &s_blockXfer, version, none );
		ok = s_blockXfer.position() == s_blockXfer.bytes().size();
	}
	catch( ... )
	{
		ok = FALSE;
	}
	s_inBlock = nullptr;
	s_loadedBlockVersion = was;
	s_blockXfer.clearOptions( XO_NO_POST_PROCESSING );
	s_blockXfer.start( XFER_LOAD );
	scratch.clear();
	scratch.m_cellOrder.clear();
	scratch.m_objectCells.clear();
	return ok;
}

namespace
{
	Bool probeBlock( XferVersion version )
	{
		return NativeSaveState::probe( version );
	}
}

Snapshot *rtsNativeSaveState()
{
	static NativeSaveState state;
	return &state;
}

// The marker block (batch 51d; kMarkerBlock, preloadBlock): registered right
// after the game state's block (NativeShadow's gamestate-native-marker), so a
// native build's save is known as one whatever becomes of its native block.
// Its layout is fixed: a version byte (1) and the sixteen bytes; a later
// build that has more to say says it in the native block.
class NativeSaveMarker : public Snapshot
{
protected:
	virtual void crc( Xfer *xfer ) override {}
	virtual void xfer( Xfer *xfer ) override
	{
		XferVersion version = 1;
		xfer->xferVersion( &version, 1 );
		UnsignedByte magic[ sizeof( kMarkerMagic ) ];
		memcpy( magic, kMarkerMagic, sizeof( magic ) );
		xfer->xferUser( magic, sizeof( magic ) );
		if( xfer->getXferMode() == XFER_LOAD && memcmp( magic, kMarkerMagic, sizeof( magic ) ) != 0 )
			throw SC_INVALID_DATA;
	}
	virtual void loadPostProcess() override {}
};

Snapshot *rtsNativeSaveMarker()
{
	static NativeSaveMarker marker;
	return &marker;
}

// Every script condition, in the sides' order (their scripts, then their
// groups' scripts; each script's or-clauses and their and-conditions).
void NativeSaveState::getConditions( std::vector< Condition * > *conditions )
{
	conditions->clear();
	for( Int side = 0; side < TheSidesList->getNumSides(); ++side )
	{
		ScriptList *list = TheSidesList->getSideInfo( side )->getScriptList();
		if( list == nullptr )
			continue;
		std::vector< Script * > scripts;
		for( Script *script = list->getScript(); script; script = script->getNext() )
			scripts.push_back( script );
		for( ScriptGroup *group = list->getScriptGroup(); group; group = group->getNext() )
			for( Script *script = group->getScript(); script; script = script->getNext() )
				scripts.push_back( script );
		for( size_t i = 0; i < scripts.size(); ++i )
			for( OrCondition *orCondition = scripts[ i ]->getOrCondition(); orCondition; orCondition = orCondition->getNextOrCondition() )
				for( Condition *condition = orCondition->getFirstAndCondition(); condition; condition = condition->getNext() )
					conditions->push_back( condition );
	}
}

void NativeSaveState::xferSighting( Xfer *xfer, Sighting *s )
{
	xfer->xferCoord3D( &s->where );
	xfer->xferReal( &s->howFar );
	xfer->xferUser( &s->forWhom, sizeof( s->forWhom ) );
	xfer->xferUnsignedInt( &s->data );
}

void NativeSaveState::getSighting( const SightingInfo *info, Sighting *s )
{
	s->where = info->m_where;
	s->howFar = info->m_howFar;
	s->forWhom = info->m_forWhom;
	s->data = info->m_data;
}

void NativeSaveState::setSighting( SightingInfo *info, const Sighting &s )
{
	info->m_where = s.where;
	info->m_howFar = s.howFar;
	info->m_forWhom = s.forWhom;
	info->m_data = s.data;
}

// ------------------------------------------------------------------------------------------------
/** Xfer
	* Version Info:
	* 1: Initial version (batch 46) */
// ------------------------------------------------------------------------------------------------
void NativeSaveState::xfer( Xfer *xfer )
{
	if( xfer->getXferMode() == XFER_LOAD )
	{
		load( xfer );
		return;
	}
	XferVersion version = kBlockVersion;
	xfer->xferVersion( &version, kBlockVersion );

	// The side channel, complete now: the engine's blocks are all written
	// (rtsNativeSideXfer).
	const Bool sideOpen = s_sideMain == xfer;
	s_sideMain = nullptr;
	std::vector< UnsignedByte > side;
	if( sideOpen )
		side.swap( s_side.bytes() );
	s_side.bytes().clear();

	clear();	// what a load that was not post-processed left
	m_loaded = FALSE;
	collect();
	// The file up to this block's size field: its other blocks are complete.
	m_fileBytes = m_fileChecksum = 0;
	if( FILE *file = SavedFile::of( xfer ) )
	{
		const long before = ftell( file ) - (long)( sizeof( version ) + sizeof( XferBlockSize ) );
		if( fileChecksum( file, before, m_fileChecksum ) )
			m_fileBytes = (UnsignedInt)before;
	}

	// The contents twice: into memory for their checksum, then into the file
	// (value by value, as the save's tracing Xfer maps them).
	struct InBlock
	{
		explicit InBlock( Xfer *x ) { s_inBlock = x; }
		~InBlock() { s_inBlock = nullptr; }
	};
	UnsignedInt checksum = 0;
	{
		s_blockXfer.start( XFER_SAVE );
		InBlock in( &s_blockXfer );
		xferBody( &s_blockXfer, kBlockVersion, side );
		checksum = contentsChecksum( kBlockVersion, s_blockXfer.bytes() );
		s_blockXfer.bytes().clear();
	}
	{
		InBlock in( xfer );
		xferBody( xfer, kBlockVersion, side );
	}
	xfer->xferUnsignedInt( &checksum );

	m_cellOrder.clear();
	m_objectCells.clear();
	m_dirty.clear();
	m_dirtyCells.clear();
	m_dirtyLastCells.clear();
	m_lastCells.clear();
	for( size_t i = 0; i < m_groups.size(); ++i )
		m_groups[ i ].groundPath = nullptr;	// the groups' own
	clear();
}

// The load: the block was read ahead whole and checked (rtsNativeSideBegin's
// preloadBlock); the file's copy is skipped, and its contents are read from
// that copy. A block of a newer version is skipped and nothing of it applies:
// the save loads as a Windows build loads it.
void NativeSaveState::load( Xfer *xfer )
{
	const Bool sideOpen = s_sideMain == xfer;
	s_sideMain = nullptr;
	if( s_blockSizes.empty() )
	{
		DEBUG_CRASH(( "NativeSaveState: the read-ahead found no native block in '%s'", xfer->getIdentifier().str() ));
		throw SC_INVALID_DATA;
	}
	const Int size = s_blockSizes.front();
	s_blockSizes.erase( s_blockSizes.begin() );
	xfer->skip( size );
	if( s_blockState != BLOCK_LOADED )
		return;
	s_blockState = BLOCK_CONSUMED;

	clear();
	m_dirtyLastCells.clear();
	m_lastCells.clear();
	m_objectCells.clear();
	m_loaded = TRUE;	// the loaded paths are this block's (clear)
	m_partitionPending = FALSE;
	std::vector< UnsignedByte > none;
	s_blockXfer.start( XFER_LOAD );
	s_inBlock = &s_blockXfer;
	try
	{
		xferBody( &s_blockXfer, s_loadedBlockVersion, none );
	}
	catch( ... )
	{
		s_inBlock = nullptr;
		throw;
	}
	s_inBlock = nullptr;
	if( s_blockXfer.position() != s_blockXfer.bytes().size() )
	{
		DEBUG_CRASH(( "NativeSaveState: %d bytes of the native block not read", (Int)( s_blockXfer.bytes().size() - s_blockXfer.position() ) ));
		throw SC_INVALID_DATA;
	}
	s_blockXfer.bytes().clear();
	if( !sideOpen || s_side.position() != s_side.bytes().size() )
	{
		DEBUG_CRASH(( "NativeSaveState: the side channel was read to %d of %d bytes", (Int)s_side.position(), (Int)s_side.bytes().size() ));
		throw SC_INVALID_DATA;
	}
	s_side.bytes().clear();
	m_partitionPending = TRUE;
}

// A count read from the block, checked against the bytes left (at least UNIT
// bytes each) before anything is sized by it.
void NativeSaveState::checkCount( Xfer *x, Int count, Int unit )
{
	if( count < 0 )
		throw SC_INVALID_DATA;
	if( x == &s_blockXfer && x->getXferMode() == XFER_LOAD && (UnsignedInt)count > s_blockXfer.remaining() / (UnsignedInt)unit )
	{
		DEBUG_CRASH(( "NativeSaveState: a count of %d past the block's end", count ));
		throw SC_INVALID_DATA;
	}
}

// The state the block saves, from the game (save only).
void NativeSaveState::collect()
{
	rtsNativeGetLogicRandomState( m_random );
	m_objectIDCounter = TheGameLogic->getObjectIDCounter();
	m_drawableIDCounter = TheGameClient->getDrawableIDCounter();

	Pathfinder *pathfinder = TheAI->pathfinder();
	m_queueHead = pathfinder->m_queuePRHead;
	m_queueTail = pathfinder->m_queuePRTail;
	m_cellsExamined = pathfinder->m_cumulativeCellsAllocated;
	m_queue.clear();
	for( Int slot = m_queueHead; slot != m_queueTail; slot = ( slot + 1 ) % PATHFIND_QUEUE_LEN )
		m_queue.push_back( pathfinder->m_queuedPathfindRequests[ slot ] );

	m_zonesNextFrame = pathfinder->m_zoneManager.m_nextFrameToCalculateZones;
	m_cellBits.clear();
	m_cellObstacles.clear();
	m_infoObstacles.clear();
	for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
		for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y )
		{
			const PathfindCell &cell = pathfinder->m_map[ x ][ y ];
			m_cellBits.push_back( (UnsignedByte)( cell.m_type | ( cell.m_pinched ? 0x10 : 0 ) |
				( cell.m_obstacleIsFence ? 0x20 : 0 ) | ( cell.m_obstacleIsTransparent ? 0x40 : 0 ) |
				( cell.m_obstacleID != INVALID_ID ? 0x80 : 0 ) ) );
			if( cell.m_obstacleID != INVALID_ID )
				m_cellObstacles.push_back( cell.m_obstacleID );
			if( cell.m_info && cell.m_info->m_obstacleID != INVALID_ID )
			{
				InfoObstacle o = { (Int)m_cellBits.size() - 1, cell.m_info->m_obstacleID,
					(UnsignedByte)( ( cell.m_info->m_obstacleIsFence ? 1 : 0 ) | ( cell.m_info->m_obstacleIsTransparent ? 2 : 0 ) ) };
				m_infoObstacles.push_back( o );
			}
		}
	m_mapCells = (Int)m_cellBits.size();
#if RETAIL_COMPATIBLE_PATHFINDING
	m_fixedPathfinding = s_useFixedPathfinding;
	m_forceCleanCells = s_forceCleanCells;
#else
	m_fixedPathfinding = m_forceCleanCells = FALSE;
#endif
	// (Batch 48) While the in-game menu has the game paused the input is off
	// and the value to go back to is the pause's (GameLogic::pauseGameInput):
	// every save made through the menu had it off, and the loaded game took no
	// input at all (no selection, no ESC, the control bar gone).
	m_inputEnabled = TheGameLogic->m_pauseInput ? TheGameLogic->m_inputEnabledMemory : TheInGameUI ? TheInGameUI->getInputEnabled() : TRUE;
	m_pathCells.clear();
	for( Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer )
		for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
			for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y )
			{
				const PathfindCell *cell = pathCell( pathfinder, layer, x, y );
				if( cell == nullptr || !cell->hasInfo() )
					continue;
				PathCell c = { layer, x, y, cell->getGoalUnit(), cell->getPosUnit(), cell->getGoalAircraft() };
				if( c.goal != INVALID_ID || c.pos != INVALID_ID || c.aircraft != INVALID_ID )
					m_pathCells.push_back( c );
			}

	m_objects.clear();
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		ObjectState s;
		s.id = obj->getID();
		s.cellX = s.cellY = -1;
		const PartitionData *pd = obj->friend_getPartitionData();
		if( pd && pd->m_lastCell )
		{
			s.cellX = pd->m_lastCell->getCellX();
			s.cellY = pd->m_lastCell->getCellY();
		}
		getSighting( obj->m_partitionLastThreat, &s.threat );
		getSighting( obj->m_partitionLastValue, &s.value );
		AIUpdateInterface *ai = obj->getAI();
		if( ai && ai->getAttackInfo() )
			s.attackInfo = ai->getAttackInfo()->getName();
		s.iPosX = obj->m_iPos.x;
		s.iPosY = obj->m_iPos.y;
		s.iPosZ = obj->m_iPos.z;
		s.enteredOrExitedFrame = obj->m_enteredOrExitedFrame;
		for( Int t = 0; t < obj->m_numTriggerAreasActive; ++t )
		{
			const TTriggerInfo &info = obj->m_triggerInfo[ t ];
			s.triggerIDs.push_back( info.pTrigger ? info.pTrigger->getID() : -1 );
			s.triggerFlags.push_back( (UnsignedByte)( ( info.entered ? 1 : 0 ) | ( info.exited ? 2 : 0 ) | ( info.isInside ? 4 : 0 ) ) );
		}
		m_objects.push_back( s );
	}

	m_cells.clear();
	m_cellCount = ThePartitionManager->getCellCountX() * ThePartitionManager->getCellCountY();
	for( Int y = 0; y < ThePartitionManager->getCellCountY(); ++y )
	{
		for( Int x = 0; x < ThePartitionManager->getCellCountX(); ++x )
		{
			PartitionCell *cell = ThePartitionManager->getCellAt( x, y );
			for( Int p = 0; p < MAX_PLAYER_COUNT; ++p )
			{
				CellValues v;
				v.cell = y * ThePartitionManager->getCellCountX() + x;
				v.player = p;
				v.threat = cell->getThreatValue( p );
				v.cash = cell->getCashValue( p );
				if( v.threat != 0 || v.cash != 0 )
					m_cells.push_back( v );
			}
		}
	}

	m_cellOrder.clear();
	for( Int y = 0; y < ThePartitionManager->getCellCountY(); ++y )
	{
		for( Int x = 0; x < ThePartitionManager->getCellCountX(); ++x )
		{
			CellOrder c;
			c.cell = y * ThePartitionManager->getCellCountX() + x;
			for( CellAndObjectIntersection *coi = ThePartitionManager->getCellAt( x, y )->getFirstCoiInCell(); coi; coi = coi->getNextCoi() )
				if( coi->getModule()->getObject() )
					c.ids.push_back( coi->getModule()->getObject()->getID() );
			if( !c.ids.empty() )
				m_cellOrder.push_back( c );
		}
	}
	m_dirty.clear();
	m_dirtyCells.clear();
	PartitionData *dirty = nullptr;
	for( Object *obj = TheGameLogic->getFirstObject(); obj && dirty == nullptr; obj = obj->getNextObject() )
		if( obj->friend_getPartitionData() && ThePartitionManager->isInListDirtyModules( obj->friend_getPartitionData() ) )
			dirty = obj->friend_getPartitionData();
	while( dirty && dirty->m_prevDirty )
		dirty = dirty->m_prevDirty;
	for( ; dirty; dirty = dirty->m_nextDirty )
	{
		if( dirty->getObject() == nullptr )
			continue;
		m_dirty.push_back( dirty->getObject()->getID() );
		m_dirtyCells.push_back( dirty->isInNeedOfUpdatingCells() ? 1 : 0 );
	}

	m_frameObjectsChangedTriggerAreas = TheGameLogic->m_frameObjectsChangedTriggerAreas;
	m_frameObjectCountChanged = TheScriptEngine->m_frameObjectCountChanged;
	m_teams.clear();
	for( TeamFactory::TeamPrototypeMap::const_iterator it = TheTeamFactory->m_prototypes.begin(); it != TheTeamFactory->m_prototypes.end(); ++it )
	{
		for( DLINK_ITERATOR< Team > team = it->second->iterate_TeamInstanceList(); !team.done(); team.advance() )
		{
			TeamState t;
			t.id = team.cur()->getID();
			t.enteredOrExited = team.cur()->m_enteredOrExited;
			m_teams.push_back( t );
		}
	}
	m_drawables.clear();
	for( Drawable *draw = TheGameClient->firstDrawable(); draw; draw = draw->getNextDrawable() )
		m_drawables.push_back( draw->getID() );
	m_players.clear();
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		const Player *player = ThePlayerList->getNthPlayer( i );
		PlayerState ps;
		ps.production = player->m_energy.m_energyProduction;
		ps.consumption = player->m_energy.m_energyConsumption;
		ps.radarDisabled = player->m_radarDisabled;
#if RTS_GENERALS
		ps.retaliation = FALSE;
#else
		ps.retaliation = player->isLogicalRetaliationModeEnabled();
#endif
		m_players.push_back( ps );
	}
	m_nextGroupID = TheAI->m_nextGroupID;
	m_groups.clear();
	for( std::list< AIGroup * >::const_iterator it = TheAI->m_groupList.begin(); it != TheAI->m_groupList.end(); ++it )
	{
		if( *it == nullptr )
			continue;
		const AIGroup *group = *it;
		GroupState g;
		g.id = group->m_id;
		for( std::list< Object * >::const_iterator m = group->m_memberList.begin(); m != group->m_memberList.end(); ++m )
			g.members.push_back( *m ? ( *m )->getID() : INVALID_ID );
		g.memberCount = group->m_memberListSize;
		g.speed = group->m_speed;
		g.dirty = group->m_dirty;
		g.groundPath = group->m_groundPath;	// written, not owned
		m_groups.push_back( g );
	}
	m_sleepy.clear();
	for( size_t i = 0; i < TheGameLogic->m_sleepyUpdates.size(); ++i )
	{
		UpdateModulePtr u = TheGameLogic->m_sleepyUpdates[ i ];
		Object *obj = const_cast< Object * >( u->friend_getObject() );
		SleepyEntry e = { obj->getID(), 0 };
		while( nthUpdate( obj, e.module ) != u )
			++e.module;
		m_sleepy.push_back( e );
	}
	m_delayedDamage.clear();
	for( std::list< WeaponStore::WeaponDelayedDamageInfo >::const_iterator it = TheWeaponStore->m_weaponDDI.begin(); it != TheWeaponStore->m_weaponDDI.end(); ++it )
	{
		DelayedDamage d;
		d.weapon = it->m_delayedWeapon->getName();
		d.pos = it->m_delayDamagePos;
		d.frame = it->m_delayDamageFrame;
		d.source = it->m_delaySourceID;
		d.victim = it->m_delayIntendedVictimID;
		for( Int f = 0; f < WeaponBonus::FIELD_COUNT; ++f )
			d.bonus[ f ] = it->m_bonus.getField( (WeaponBonus::Field)f );
		m_delayedDamage.push_back( d );
	}
	std::vector< Condition * > conditions;
	getConditions( &conditions );
	m_conditions.clear();
	for( size_t i = 0; i < conditions.size(); ++i )
	{
		ConditionCache c;
		c.data = conditions[ i ]->getCustomData();
#if RTS_GENERALS
		c.frame = 0;	// Generals' conditions cache their data only
#else
		c.frame = conditions[ i ]->getCustomFrame();
#endif
		m_conditions.push_back( c );
	}

	collectV2();
	collectV3();
	collectV4();
	collectV8();
	collectV9();
}

// The block's contents after its version byte: the side channel (saved: SIDE;
// loaded: read ahead, skipped here), then the state (collect, loadPostProcess).
void NativeSaveState::xferBody( Xfer *x, XferVersion version, std::vector< UnsignedByte > &side )
{
	const Bool saving = x->getXferMode() == XFER_SAVE;
	Int sideSize = (Int)side.size();
	x->xferInt( &sideSize );
	if( saving )
	{
		if( sideSize > 0 )
			x->xferUser( &side[ 0 ], sideSize );
	}
	else
	{
		if( sideSize != (Int)s_side.bytes().size() )
			throw SC_INVALID_DATA;
		x->skip( sideSize );
	}
	Int count = 0;

	for( Int i = 0; i < 7; ++i )
		x->xferUnsignedInt( &m_random[ i ] );
	x->xferObjectID( &m_objectIDCounter );
	x->xferDrawableID( &m_drawableIDCounter );

	x->xferInt( &m_queueHead );
	x->xferInt( &m_queueTail );
	x->xferInt( &m_cellsExamined );
	count = (Int)m_queue.size();
	x->xferInt( &count );
	checkCount( x, count, 4 );
	if( count < 0 || count >= PATHFIND_QUEUE_LEN || m_queueHead < 0 || m_queueHead >= PATHFIND_QUEUE_LEN ||
			m_queueTail < 0 || m_queueTail >= PATHFIND_QUEUE_LEN )
		throw SC_INVALID_DATA;
	m_queue.resize( count );
	for( Int i = 0; i < count; ++i )
		x->xferObjectID( &m_queue[ i ] );

	count = (Int)m_pathCells.size();
	x->xferInt( &count );
	checkCount( x, count, 24 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_pathCells.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		PathCell &c = m_pathCells[ i ];
		x->xferInt( &c.layer );
		x->xferInt( &c.x );
		x->xferInt( &c.y );
		x->xferObjectID( &c.goal );
		x->xferObjectID( &c.pos );
		x->xferObjectID( &c.aircraft );
		if( c.layer < LAYER_GROUND || c.layer > LAYER_LAST )
			throw SC_INVALID_DATA;
	}
	x->xferUnsignedInt( &m_zonesNextFrame );
	// The ground cells' bits, run-length coded (most of a map is clear).
	x->xferInt( &m_mapCells );
	if( m_mapCells < 0 )
		throw SC_INVALID_DATA;
	{
		std::vector< UnsignedByte > runs;	// (count, value) pairs: a count of 1-255
		if( saving )
			for( size_t i = 0; i < m_cellBits.size(); )
			{
				size_t n = 1;
				while( i + n < m_cellBits.size() && n < 255 && m_cellBits[ i + n ] == m_cellBits[ i ] )
					++n;
				runs.push_back( (UnsignedByte)n );
				runs.push_back( m_cellBits[ i ] );
				i += n;
			}
		count = (Int)runs.size() / 2;
		x->xferInt( &count );
		checkCount( x, count, 2 );
		if( count < 0 || count > m_mapCells )
			throw SC_INVALID_DATA;
		runs.resize( 2 * count );
		for( Int i = 0; i < 2 * count; ++i )
			x->xferUnsignedByte( &runs[ i ] );
		if( !saving )
		{
			m_cellBits.clear();
			for( Int i = 0; i < count; ++i )
				m_cellBits.insert( m_cellBits.end(), runs[ 2 * i ], runs[ 2 * i + 1 ] );
			if( (Int)m_cellBits.size() != m_mapCells )
				throw SC_INVALID_DATA;
		}
	}
	count = (Int)m_cellObstacles.size();
	x->xferInt( &count );
	checkCount( x, count, 4 );
	if( count < 0 || count > m_mapCells )
		throw SC_INVALID_DATA;
	m_cellObstacles.resize( count );
	for( Int i = 0; i < count; ++i )
		x->xferObjectID( &m_cellObstacles[ i ] );
	count = (Int)m_infoObstacles.size();
	x->xferInt( &count );
	checkCount( x, count, 9 );
	if( count < 0 || count > m_mapCells )
		throw SC_INVALID_DATA;
	m_infoObstacles.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		x->xferInt( &m_infoObstacles[ i ].cell );
		x->xferObjectID( &m_infoObstacles[ i ].id );
		x->xferUnsignedByte( &m_infoObstacles[ i ].bits );
		if( m_infoObstacles[ i ].cell < 0 || m_infoObstacles[ i ].cell >= m_mapCells )
			throw SC_INVALID_DATA;
	}
	x->xferBool( &m_fixedPathfinding );
	x->xferBool( &m_forceCleanCells );
	x->xferBool( &m_inputEnabled );
	if( version < 7 && x->getXferMode() == XFER_LOAD )
		m_inputEnabled = TRUE;	// the pause's, not the game's (collect; the menu offers no save during a cinematic)

	count = (Int)m_objects.size();
	x->xferInt( &count );
	checkCount( x, count, 60 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_objects.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		ObjectState &s = m_objects[ i ];
		x->xferObjectID( &s.id );
		x->xferInt( &s.cellX );
		x->xferInt( &s.cellY );
		xferSighting( x, &s.threat );
		xferSighting( x, &s.value );
		x->xferAsciiString( &s.attackInfo );
		x->xferInt( &s.iPosX );
		x->xferInt( &s.iPosY );
		x->xferInt( &s.iPosZ );
		x->xferUnsignedInt( &s.enteredOrExitedFrame );
		UnsignedByte triggers = (UnsignedByte)s.triggerIDs.size();
		x->xferUnsignedByte( &triggers );
		checkCount( x, triggers, 5 );
		if( triggers > Object::MAX_TRIGGER_AREA_INFOS )
			throw SC_INVALID_DATA;
		s.triggerIDs.resize( triggers );
		s.triggerFlags.resize( triggers );
		for( Int t = 0; t < triggers; ++t )
		{
			x->xferInt( &s.triggerIDs[ t ] );
			x->xferUnsignedByte( &s.triggerFlags[ t ] );
		}
	}

	x->xferInt( &m_cellCount );
	count = (Int)m_cells.size();
	x->xferInt( &count );
	checkCount( x, count, 16 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_cells.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		CellValues &v = m_cells[ i ];
		x->xferInt( &v.cell );
		x->xferInt( &v.player );
		x->xferUnsignedInt( &v.threat );
		x->xferUnsignedInt( &v.cash );
		if( v.cell < 0 || v.cell >= m_cellCount || v.player < 0 || v.player >= MAX_PLAYER_COUNT )
			throw SC_INVALID_DATA;
	}

	x->xferUnsignedInt( &m_frameObjectsChangedTriggerAreas );
	x->xferUnsignedInt( &m_frameObjectCountChanged );
	count = (Int)m_teams.size();
	x->xferInt( &count );
	checkCount( x, count, 5 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_teams.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		x->xferUser( &m_teams[ i ].id, sizeof( TeamID ) );
		x->xferBool( &m_teams[ i ].enteredOrExited );
	}
	count = (Int)m_drawables.size();
	x->xferInt( &count );
	checkCount( x, count, 4 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_drawables.resize( count );
	for( Int i = 0; i < count; ++i )
		x->xferDrawableID( &m_drawables[ i ] );
	count = (Int)m_players.size();
	x->xferInt( &count );
	if( count < 0 || count > MAX_PLAYER_COUNT )
		throw SC_INVALID_DATA;
	m_players.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		x->xferInt( &m_players[ i ].production );
		x->xferInt( &m_players[ i ].consumption );
		x->xferBool( &m_players[ i ].radarDisabled );
		x->xferBool( &m_players[ i ].retaliation );
	}
	x->xferUnsignedInt( &m_nextGroupID );
	count = (Int)m_groups.size();
	x->xferInt( &count );
	checkCount( x, count, 18 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_groups.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		GroupState &g = m_groups[ i ];
		x->xferUnsignedInt( &g.id );
		Int members = (Int)g.members.size();
		x->xferInt( &members );
		checkCount( x, members, 4 );
		if( members < 0 )
			throw SC_INVALID_DATA;
		g.members.resize( members );
		for( Int m = 0; m < members; ++m )
			x->xferObjectID( &g.members[ m ] );
		x->xferUnsignedInt( &g.memberCount );
		x->xferReal( &g.speed );
		x->xferBool( &g.dirty );
		Bool hasPath = saving ? g.groundPath != nullptr : FALSE;
		x->xferBool( &hasPath );
		if( !saving )
			g.groundPath = hasPath ? newInstance( Path ) : nullptr;
		if( hasPath )
			x->xferSnapshot( g.groundPath );
	}
	count = (Int)m_conditions.size();
	x->xferInt( &count );
	checkCount( x, count, 8 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_conditions.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		x->xferInt( &m_conditions[ i ].data );
		x->xferInt( &m_conditions[ i ].frame );
	}
	count = (Int)m_sleepy.size();
	x->xferInt( &count );
	checkCount( x, count, 8 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_sleepy.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		x->xferObjectID( &m_sleepy[ i ].id );
		x->xferInt( &m_sleepy[ i ].module );
	}
	count = (Int)m_cellOrder.size();
	x->xferInt( &count );
	checkCount( x, count, 8 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_cellOrder.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		CellOrder &c = m_cellOrder[ i ];
		x->xferInt( &c.cell );
		Int ids = (Int)c.ids.size();
		x->xferInt( &ids );
		checkCount( x, ids, 4 );
		if( c.cell < 0 || c.cell >= m_cellCount || ids < 0 )
			throw SC_INVALID_DATA;
		c.ids.resize( ids );
		for( Int k = 0; k < ids; ++k )
			x->xferObjectID( &c.ids[ k ] );
	}
	count = (Int)m_dirty.size();
	x->xferInt( &count );
	checkCount( x, count, 5 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_dirty.resize( count );
	m_dirtyCells.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		x->xferObjectID( &m_dirty[ i ] );
		x->xferUnsignedByte( &m_dirtyCells[ i ] );
	}
	count = (Int)m_delayedDamage.size();
	x->xferInt( &count );
	checkCount( x, count, 37 );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_delayedDamage.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		DelayedDamage &d = m_delayedDamage[ i ];
		x->xferAsciiString( &d.weapon );
		x->xferCoord3D( &d.pos );
		x->xferUnsignedInt( &d.frame );
		x->xferObjectID( &d.source );
		x->xferObjectID( &d.victim );
		Int fields = WeaponBonus::FIELD_COUNT;
		x->xferInt( &fields );
		if( fields != WeaponBonus::FIELD_COUNT )
			throw SC_INVALID_DATA;
		for( Int f = 0; f < fields; ++f )
			x->xferReal( &d.bonus[ f ] );
	}

	if( version >= 2 )
		xferV2( x );
	if( version >= 3 )
		xferV3( x );
	if( version >= 4 )
		xferV4( x );
	if( version >= 8 )
		xferV8( x );
	if( version >= 9 )
		xferV9( x );
	if( version >= 10 )	// last: preloadBlock finds them by the contents' end
	{
		x->xferUnsignedInt( &m_fileBytes );
		x->xferUnsignedInt( &m_fileChecksum );
	}
}

// ------------------------------------------------------------------------------------------------
/** Load post process: after every other block's (this block is the last one) */
// ------------------------------------------------------------------------------------------------
void NativeSaveState::loadPostProcess()
{
	if( !m_loaded )
		return;
	m_loaded = FALSE;

	// The team pointers the side channel gave (rtsNativeXferTeamRef).
	for( size_t i = 0; i < s_teamRefs.size(); ++i )
	{
		*s_teamRefs[ i ].first = TheTeamFactory->findTeamByID( s_teamRefs[ i ].second );
		if( *s_teamRefs[ i ].first == nullptr )
			loadProblem( "no team %u for a team the side channel gave", (unsigned)s_teamRefs[ i ].second );
	}
	s_teamRefs.clear();

	// The user's input, off in a script's cinematic (InGameUI::xfer: "no, don't
	// save this yet. somewhat problematic."): a load turned it on, and the
	// messages the user's client posts went through (CommandXlat destroys them
	// while it is off): the local player's retaliation mode message, which
	// Player::update posts every second while it differs from the options,
	// reached the logic and made an AI group (the next groups' IDs moved).
	if( TheInGameUI && TheInGameUI->getInputEnabled() != m_inputEnabled )
		TheInGameUI->setInputEnabled( m_inputEnabled );

	// The partition's cells: a save of another map size leaves them alone.
	const Int countX = ThePartitionManager->getCellCountX();
	if( m_cellCount == countX * ThePartitionManager->getCellCountY() )
	{
		for( Int y = 0; y < ThePartitionManager->getCellCountY(); ++y )
		{
			for( Int x = 0; x < countX; ++x )
			{
				PartitionCell *cell = ThePartitionManager->getCellAt( x, y );
				for( Int p = 0; p < MAX_PLAYER_COUNT; ++p )
				{
					cell->removeThreatValue( p, cell->getThreatValue( p ) );
					cell->removeCashValue( p, cell->getCashValue( p ) );
				}
			}
		}
		for( size_t i = 0; i < m_cells.size(); ++i )
		{
			const CellValues &v = m_cells[ i ];
			PartitionCell *cell = ThePartitionManager->getCellAt( v.cell % countX, v.cell / countX );
			cell->addThreatValue( v.player, v.threat );
			cell->addCashValue( v.player, v.cash );
		}

		for( size_t i = 0; i < m_objects.size(); ++i )
		{
			const ObjectState &s = m_objects[ i ];
			Object *obj = TheGameLogic->findObjectByID( s.id );
			if( obj == nullptr )
				continue;
			PartitionData *pd = obj->friend_getPartitionData();
			// An object the saved game had in the partition and the load left out:
			// an enclosed occupant (OpenContain::loadPostProcess takes it out of the
			// world) that a script's border switch put back in (TerrainLogic::
			// setActiveBoundary: Object::friend_notifyOfNewMapBoundary registers
			// every object, contained or not). The searches of the partition found
			// it, as in the game that was saved.
			// Version 3 says so for an occupant off the map too (no last cell: a
			// script's border switch in a training mission put a transport's
			// passengers back in while it drove in from the map's edge; after the
			// load they never looked when they came onto the map).
			const Bool wasPartitioned = s.cellX != -1 || ( m_hasV3 && m_thingCaches.size() == m_objects.size() && m_thingCaches[ i ].partitioned );
			if( pd == nullptr && wasPartitioned && !obj->isDestroyed() )
			{
				ThePartitionManager->registerObject( obj );
				pd = obj->friend_getPartitionData();
			}
			// And the other way (batch 46d): an object the saved game had out of
			// the partition that the load put in. A hijacker inside the vehicle it
			// took is not a contained passenger (HijackerUpdate::loadPostProcess
			// only binds it to the vehicle again): the load made it, in the
			// partition, and the load's partition update had it look and be seen.
			else if( pd != nullptr && !wasPartitioned && m_hasV3 && m_thingCaches.size() == m_objects.size() )
			{
				ThePartitionManager->unRegisterObject( obj );
				pd = nullptr;
			}
			if( pd )
			{
				pd->m_lastCell = ThePartitionManager->getCellAt( s.cellX, s.cellY );
				const LastCell last = { s.id, s.cellX, s.cellY };
				m_lastCells.push_back( last );
			}
			setSighting( obj->m_partitionLastThreat, s.threat );
			setSighting( obj->m_partitionLastValue, s.value );
		}

		// The dirty objects' last cells, for afterLoadPartition: the load's
		// partition update (GameState::gameStatePostProcessLoad) does the cell
		// update their next frame does, a frame early (an object made in the
		// saved frame got its first cell, and its cell change, at the load).
		std::map< ObjectID, size_t > index;
		for( size_t i = 0; i < m_objects.size(); ++i )
			index[ m_objects[ i ].id ] = i;
		m_dirtyLastCells.assign( m_dirty.size(), std::make_pair( -1, -1 ) );
		for( size_t i = 0; i < m_dirty.size(); ++i )
		{
			std::map< ObjectID, size_t >::const_iterator it = index.find( m_dirty[ i ] );
			if( it != index.end() )
				m_dirtyLastCells[ i ] = std::make_pair( m_objects[ it->second ].cellX, m_objects[ it->second ].cellY );
		}
	}

	for( size_t i = 0; i < m_objects.size(); ++i )
	{
		const ObjectState &s = m_objects[ i ];
		Object *obj = TheGameLogic->findObjectByID( s.id );
		if( obj && obj->getAI() && s.attackInfo.isNotEmpty() )
			obj->getAI()->setAttackInfo( TheScriptEngine->getAttackInfo( s.attackInfo ) );
	}

	Pathfinder *pathfinder = TheAI->pathfinder();
	for( Int slot = 0; slot < PATHFIND_QUEUE_LEN; ++slot )
		pathfinder->m_queuedPathfindRequests[ slot ] = INVALID_ID;
	Int slot = m_queueHead;
	for( size_t i = 0; i < m_queue.size(); ++i, slot = ( slot + 1 ) % PATHFIND_QUEUE_LEN )
		pathfinder->m_queuedPathfindRequests[ slot ] = m_queue[ i ];
	pathfinder->m_queuePRHead = m_queueHead;
	pathfinder->m_queuePRTail = m_queueTail;
	// The cells the frame's path searches examined (Pathfinder::xfer saves none;
	// the CRC right after a load differed when the saved frame searched paths).
	pathfinder->m_cumulativeCellsAllocated = m_cellsExamined;

	restoreCells( pathfinder );

	// The pathfinder's units, cell by cell as saved: the load registers each
	// unit's goal and position again (AIUpdateInterface::loadPostProcess) in
	// the order it makes the objects, and where two units share a cell the
	// last one there wins (PathfindCell::setPosUnit), so a cell could name
	// another unit than the game that was saved; the paths searched across it
	// then differed. Each cell is cleared, and set again goal first (the
	// cell's flags follow from its goal and position units).
	for( Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer )
		for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
			for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y )
			{
				PathfindCell *cell = pathCell( pathfinder, layer, x, y );
				if( cell == nullptr || !cell->hasInfo() )
					continue;
				const ICoord2D at = { x, y };
				if( cell->getPosUnit() != INVALID_ID )
					cell->setPosUnit( INVALID_ID, at );
				if( cell->getGoalUnit() != INVALID_ID )
					cell->setGoalUnit( INVALID_ID, at );
				if( cell->getGoalAircraft() != INVALID_ID )
					cell->setGoalAircraft( INVALID_ID, at );
			}
	for( size_t i = 0; i < m_pathCells.size(); ++i )
	{
		const PathCell &c = m_pathCells[ i ];
		PathfindCell *cell = c.x >= pathfinder->m_extent.lo.x && c.x <= pathfinder->m_extent.hi.x &&
			c.y >= pathfinder->m_extent.lo.y && c.y <= pathfinder->m_extent.hi.y ? pathCell( pathfinder, c.layer, c.x, c.y ) : nullptr;
		if( cell == nullptr )
			continue;
		const ICoord2D at = { c.x, c.y };
		if( c.goal != INVALID_ID )
			cell->setGoalUnit( c.goal, at );
		if( c.pos != INVALID_ID )
			cell->setPosUnit( c.pos, at );
		if( c.aircraft != INVALID_ID )
			cell->setGoalAircraft( c.aircraft, at );
	}

	// The pathfinder's zones, made now from the loaded map, and their next
	// recalculation as saved: the load's own changes marked them dirty from
	// the load's frame (Zero Hour recalculated them ZONE_UPDATE_FREQUENCY
	// frames after the load, Generals at once), and a frame that recalculates
	// the zones processes no path requests (Pathfinder::processPathfindQueue).
	// Version 2: the zones as saved (pending ones are recalculated at their
	// frame, as in the saved game, which searched over the older zones until
	// then); a version 1 block, or a map that does not fit, calculates them.
	if( m_hasV2 )
		restoreBridges( pathfinder );
	if( !m_hasV2 || !restoreZones( pathfinder ) )
		pathfinder->m_zoneManager.calculateZones( pathfinder->m_map, pathfinder->m_layers, pathfinder->m_extent );
	pathfinder->m_zoneManager.m_nextFrameToCalculateZones = m_zonesNextFrame;
	if( m_hasV2 )
		restoreV2();
	if( m_hasV3 )
		restoreV3();
	if( m_hasV4 )
		restoreV4();
	restoreV8();

	// The counters: never below an ID in use (objects the load made keep theirs).
	ObjectID nextObjectID = m_objectIDCounter;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->getID() >= nextObjectID )
			nextObjectID = (ObjectID)( obj->getID() + 1 );
	TheGameLogic->setObjectIDCounter( nextObjectID );
	DrawableID nextDrawableID = m_drawableIDCounter;
	for( Drawable *draw = TheGameClient->firstDrawable(); draw; draw = draw->getNextDrawable() )
		if( draw->getID() >= nextDrawableID )
			nextDrawableID = (DrawableID)( draw->getID() + 1 );
	TheGameClient->setDrawableIDCounter( nextDrawableID );

	// Trigger areas: as the objects were before the save (the load moved each
	// one into its areas anew).
	for( size_t i = 0; i < m_objects.size(); ++i )
	{
		const ObjectState &s = m_objects[ i ];
		Object *obj = TheGameLogic->findObjectByID( s.id );
		if( obj == nullptr )
			continue;
		obj->m_iPos.x = s.iPosX;
		obj->m_iPos.y = s.iPosY;
		obj->m_iPos.z = s.iPosZ;
		obj->m_enteredOrExitedFrame = s.enteredOrExitedFrame;
		obj->m_numTriggerAreasActive = 0;
		for( size_t t = 0; t < s.triggerIDs.size(); ++t )
		{
			TTriggerInfo &info = obj->m_triggerInfo[ t ];
			info.pTrigger = s.triggerIDs[ t ] == -1 ? nullptr : PolygonTrigger::getPolygonTriggerByID( s.triggerIDs[ t ] );
			if( info.pTrigger == nullptr )
			{
				DEBUG_CRASH(( "NativeSaveState: no trigger area %d on this map", s.triggerIDs[ t ] ));
				throw SC_INVALID_DATA;
			}
			info.entered = ( s.triggerFlags[ t ] & 1 ) != 0;
			info.exited = ( s.triggerFlags[ t ] & 2 ) != 0;
			info.isInside = ( s.triggerFlags[ t ] & 4 ) != 0;
			obj->m_numTriggerAreasActive = (Byte)( t + 1 );
		}
	}
	for( size_t i = 0; i < m_teams.size(); ++i )
	{
		Team *team = TheTeamFactory->findTeamByID( m_teams[ i ].id );
		if( team )
			team->m_enteredOrExited = m_teams[ i ].enteredOrExited;
	}
	// Each prototype's teams in their saved order (m_teams is in the
	// prototypes' order, each one's instances in its list's): TeamPrototype::xfer
	// put each team the load made at the head of the list, and kept the map's
	// own (TeamFactory::xfer's "created during the map load") where they were.
	// The scripts and the AI iterate the instances in that order, and the next
	// save writes them in it.
	{
		std::vector< std::pair< TeamPrototype *, std::vector< Team * > > > order;
		for( size_t i = 0; i < m_teams.size(); ++i )
		{
			Team *team = TheTeamFactory->findTeamByID( m_teams[ i ].id );
			TeamPrototype *proto = team ? const_cast< TeamPrototype * >( team->getPrototype() ) : nullptr;
			if( proto == nullptr )
				continue;
			size_t k = 0;
			while( k < order.size() && order[ k ].first != proto )
				++k;
			if( k == order.size() )
				order.push_back( std::make_pair( proto, std::vector< Team * >() ) );
			order[ k ].second.push_back( team );
		}
		for( size_t k = 0; k < order.size(); ++k )
			for( size_t i = order[ k ].second.size(); i-- > 0; )
			{
				Team *team = order[ k ].second[ i ];
				if( !order[ k ].first->isInList_TeamInstanceList( team ) )
					continue;
				order[ k ].first->removeFrom_TeamInstanceList( team );
				order[ k ].first->prependTo_TeamInstanceList( team );
			}
	}
	// A reskinned object's weapon set (ObjectReskin: its template holds copies
	// of the original's weapon template sets, which still name the original as
	// the template they were parsed in). WeaponSet::xfer saves that template's
	// name and the set's flags, and its load looks the set up in that template:
	// the original's set, not the object's own copy, so the next
	// updateWeaponSet saw another set and rebuilt the weapons (reloaded, their
	// timers reset). The object's own set with the same flags and parse
	// template instead.
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		const WeaponTemplateSet *cur = obj->m_weaponSet.m_curWeaponTemplateSet;
		if( cur == nullptr )
			continue;
		const WeaponTemplateSet *own = obj->getTemplate()->findWeaponTemplateSet( cur->friend_getWeaponSetFlags() );
		if( own && own != cur && own->friend_getThingTemplate() == cur->friend_getThingTemplate() )
			obj->m_weaponSet.m_curWeaponTemplateSet = own;
	}
	// Each object's partition intersections, sized for its geometry as loaded
	// (PartitionData::calcMaxCoiForObject): the object was registered as the
	// load made it, from its template's geometry, and Object::xfer then loads
	// the geometry its DynamicGeometryInfoUpdate had grown, without registering
	// it again (as Object::setGeometryInfo does), so the cells it covers were
	// cut to the template's count (a firestorm's 9 cells to 4) until its next
	// geometry change, for good once that growth was over. Before the load's
	// partition update, which fills them.
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		PartitionData *pd = obj->friend_getPartitionData();
		if( pd == nullptr || pd->getObject() != obj || pd->calcMaxCoiForObject() == pd->m_coiArrayCount )
			continue;
		pd->removeAllTouchedCells();
		pd->freeCoiArray();
		pd->allocCoiArray();
	}
	TheGameLogic->m_frameObjectsChangedTriggerAreas = m_frameObjectsChangedTriggerAreas;
	TheScriptEngine->m_frameObjectCountChanged = m_frameObjectCountChanged;
	std::vector< Condition * > conditions;
	getConditions( &conditions );
	if( conditions.size() == m_conditions.size() )
	{
		for( size_t i = 0; i < conditions.size(); ++i )
		{
			conditions[ i ]->setCustomData( m_conditions[ i ].data );
#if !RTS_GENERALS
			conditions[ i ]->setCustomFrame( m_conditions[ i ].frame );
#endif
		}
	}
	else
		loadProblem( "%d script conditions saved, %d loaded", (Int)m_conditions.size(), (Int)conditions.size() );

	// The players' power as saved.
	if( (Int)m_players.size() == ThePlayerList->getPlayerCount() )
	{
		for( size_t i = 0; i < m_players.size(); ++i )
		{
			Player *player = ThePlayerList->getNthPlayer( (Int)i );
			player->m_energy.m_energyProduction = m_players[ i ].production;
			player->m_energy.m_energyConsumption = m_players[ i ].consumption;
			player->m_radarDisabled = m_players[ i ].radarDisabled;
#if !RTS_GENERALS
			player->setLogicalRetaliationModeEnabled( m_players[ i ].retaliation );
#endif
			// Player::xfer's load adds each upgrade at the head of the list
			// (addUpgrade): put the list back in the saved order.
			Upgrade *upgrade = player->m_upgradeList, *last = nullptr;
			while( upgrade )
			{
				Upgrade *next = upgrade->friend_getNext();
				upgrade->friend_setNext( upgrade->friend_getPrev() );
				upgrade->friend_setPrev( next );
				last = upgrade;
				upgrade = next;
			}
			player->m_upgradeList = last;
		}
	}
	else
		loadProblem( "%d players saved, %d loaded", (Int)m_players.size(), ThePlayerList->getPlayerCount() );
#if !RTS_GENERALS
	// A retaliation mode message still queued from before the load (Player::update
	// posts one when the mode changes) is the old game's: dispatched in the loaded
	// one it would make an AI group the saved game did not have.
	for( GameMessage *msg = TheMessageStream->getFirstMessage(), *next; msg; msg = next )
	{
		next = msg->next();
		if( msg->getType() == GameMessage::MSG_ENABLE_RETALIATION_MODE )
		{
			TheMessageStream->removeMessage( msg );
			deleteInstance( msg );
		}
	}
#endif
	restoreV9();

	// The AI's groups, in their saved order, with their members in theirs.
	if( !TheAI->m_groupList.empty() )
		loadProblem( "%d AI groups made by the load", (Int)TheAI->m_groupList.size() );
	for( size_t i = 0; i < m_groups.size(); ++i )
	{
		GroupState &g = m_groups[ i ];
		AIGroupPtr group = TheAI->createGroup();
		for( size_t m = 0; m < g.members.size(); ++m )
		{
			Object *obj = TheGameLogic->findObjectByID( g.members[ m ] );
			if( obj )
				group->add( obj );
		}
		group->m_id = g.id;
		group->m_memberListSize = g.memberCount;
		group->m_speed = g.speed;
		group->m_dirty = g.dirty;
		deleteInstance( group->m_groundPath );
		group->m_groundPath = g.groundPath;
		g.groundPath = nullptr;
	}
	TheAI->m_nextGroupID = m_nextGroupID;

	// The drawables in their saved order, ahead of any the save does not know.
	for( size_t i = m_drawables.size(); i-- > 0; )
	{
		Drawable *draw = TheGameClient->findDrawableByID( m_drawables[ i ] );
		if( draw == nullptr )
			continue;
		draw->removeFromList( &TheGameClient->m_drawableList );
		draw->prependToList( &TheGameClient->m_drawableList );
	}

	// The sleepy update heap as saved: the updates due in one frame and phase
	// (equal priorities) run in the heap's order, which GameLogic::loadPostProcess's
	// remakeSleepyUpdate (from the object list) does not keep. Applied only when
	// every saved module is there once and the order is a valid heap.
	std::vector< UpdateModulePtr > &heap = TheGameLogic->m_sleepyUpdates;
	if( !m_sleepy.empty() && m_sleepy.size() == heap.size() )
	{
		std::vector< UpdateModulePtr > order;
		for( size_t i = 0; i < m_sleepy.size(); ++i )
		{
			Object *obj = TheGameLogic->findObjectByID( m_sleepy[ i ].id );
			UpdateModulePtr u = obj ? nthUpdate( obj, m_sleepy[ i ].module ) : nullptr;
			if( u == nullptr || u->friend_getIndexInLogic() < 0 )
				break;
			order.push_back( u );
		}
		Bool ok = order.size() == heap.size();
		for( size_t i = 1; ok && i < order.size(); ++i )
			ok = order[ ( i - 1 ) / 2 ]->friend_getPriority() <= order[ i ]->friend_getPriority();
		ok = ok && std::set< UpdateModulePtr >( order.begin(), order.end() ).size() == order.size();
		if( ok )
		{
			for( size_t i = 0; i < order.size(); ++i )
			{
				heap[ i ] = order[ i ];
				heap[ i ]->friend_setIndexInLogic( (Int)i );
			}
		}
		else
			loadProblem( "the saved update order does not fit the loaded updates; kept the rebuilt one" );
	}
	else if( m_sleepy.size() != heap.size() )
		loadProblem( "%d sleepy updates saved, %d loaded", (Int)m_sleepy.size(), (Int)heap.size() );

	// The weapons' delayed damage (WeaponStore::m_weaponDDI: a shell's damage
	// a few frames after its shot), which WeaponStore does not save at all.
	TheWeaponStore->m_weaponDDI.clear();
	for( size_t i = 0; i < m_delayedDamage.size(); ++i )
	{
		const DelayedDamage &d = m_delayedDamage[ i ];
		WeaponStore::WeaponDelayedDamageInfo info;
		info.m_delayedWeapon = TheWeaponStore->findWeaponTemplate( d.weapon );
		if( info.m_delayedWeapon == nullptr )
		{
			loadProblem( "no weapon %s for a delayed damage", d.weapon.str() );
			continue;
		}
		info.m_delayDamagePos = d.pos;
		info.m_delayDamageFrame = d.frame;
		info.m_delaySourceID = d.source;
		info.m_delayIntendedVictimID = d.victim;
		for( Int f = 0; f < WeaponBonus::FIELD_COUNT; ++f )
			info.m_bonus.setField( (WeaponBonus::Field)f, d.bonus[ f ] );
		TheWeaponStore->m_weaponDDI.push_back( info );
	}

	rtsNativeSetLogicRandomState( m_random );

	clear();
}

// After the partition update that ends the load (GameState::gameStatePostProcessLoad,
// NativeShadow's gamestate-partition-order patch): the load put the objects into
// their cells in its own order, and that update emptied the dirty list. Each
// cell's list is the order the partition's searches see the objects in
// (getClosestObjects, iterateObjectsInRange: a weapon's area damage hit them
// in another order, and the deaths drew their random numbers in another
// order); the dirty list holds the objects whose collisions the next frame's
// update checks, in its order.
void rtsNativeAfterLoadPartition()
{
	static_cast< NativeSaveState * >( rtsNativeSaveState() )->afterLoadPartition();
}

void NativeSaveState::afterLoadPartition()
{
	if( !m_partitionPending )
		return;
	m_partitionPending = FALSE;
	const Int countX = ThePartitionManager->getCellCountX();
	if( m_cellCount == countX * ThePartitionManager->getCellCountY() )
	{
		// A dirty object that no saved cell holds (made in the saved frame: its
		// first cell update was the next frame's) was put in its cells by the
		// load's partition update; out again, as saved (the next frame's update
		// puts it in, as in the game that was saved).
		// Version 3: every object's cells as saved (the case above among them).
		const Bool exact = !m_objectCells.empty();
		if( exact )
			restoreObjectCells();
		std::set< ObjectID > inCells;
		for( size_t i = 0; i < m_cellOrder.size(); ++i )
			inCells.insert( m_cellOrder[ i ].ids.begin(), m_cellOrder[ i ].ids.end() );
		for( size_t i = 0; i < m_dirty.size() && !exact; ++i )
		{
			Object *obj = TheGameLogic->findObjectByID( m_dirty[ i ] );
			PartitionData *pd = obj ? obj->friend_getPartitionData() : nullptr;
			if( pd && m_dirtyCells[ i ] != 0 && inCells.count( m_dirty[ i ] ) == 0 )
				pd->removeAllTouchedCells();
		}
		std::vector< CellAndObjectIntersection * > now, order;
		for( size_t i = 0; i < m_cellOrder.size(); ++i )
		{
			const CellOrder &c = m_cellOrder[ i ];
			PartitionCell *cell = ThePartitionManager->getCellAt( c.cell % countX, c.cell / countX );
			now.clear();
			for( CellAndObjectIntersection *coi = cell->getFirstCoiInCell(); coi; coi = coi->getNextCoi() )
				now.push_back( coi );
			// The saved objects in their order, then the others in theirs (an
			// object that moved into the cell and was still to be updated when
			// saved, a ghost object).
			order.clear();
			for( size_t k = 0; k < c.ids.size(); ++k )
			{
				for( size_t n = 0; n < now.size(); ++n )
				{
					const Object *obj = now[ n ] ? now[ n ]->getModule()->getObject() : nullptr;
					if( obj && obj->getID() == c.ids[ k ] )
					{
						order.push_back( now[ n ] );
						now[ n ] = nullptr;
						break;
					}
				}
			}
			for( size_t n = 0; n < now.size(); ++n )
				if( now[ n ] )
					order.push_back( now[ n ] );
			for( size_t n = 0; n < order.size(); ++n )
				cell->friend_removeFromCellList( order[ n ] );
			for( size_t n = order.size(); n-- > 0; )
				cell->friend_addToCellList( order[ n ] );
		}
	}
	// Every object's last cell as saved (batch 46e). The load's partition
	// update sets the cell each object is in; an object the saved game had not
	// updated since it moved (flying debris that is not dirty) had another
	// one, which the next save writes (it differed by one cell in the round
	// trip), and which its next cell update compares with. The dirty objects'
	// again below (made in the saved frame: their first cell update was the
	// next frame's).
	for( size_t i = 0; i < m_lastCells.size(); ++i )
	{
		Object *obj = TheGameLogic->findObjectByID( m_lastCells[ i ].id );
		PartitionData *pd = obj ? obj->friend_getPartitionData() : nullptr;
		if( pd != nullptr )
			pd->m_lastCell = ThePartitionManager->getCellAt( m_lastCells[ i ].cellX, m_lastCells[ i ].cellY );
	}
	for( size_t i = m_dirty.size(); i-- > 0; )
	{
		Object *obj = TheGameLogic->findObjectByID( m_dirty[ i ] );
		PartitionData *pd = obj ? obj->friend_getPartitionData() : nullptr;
		if( pd == nullptr )
			continue;
		if( m_dirtyLastCells.size() == m_dirty.size() )
			pd->m_lastCell = ThePartitionManager->getCellAt( m_dirtyLastCells[ i ].first, m_dirtyLastCells[ i ].second );
		pd->makeDirty( m_dirtyCells[ i ] != 0 );
	}
	m_cellOrder.clear();
	m_objectCells.clear();
	m_dirty.clear();
	m_dirtyCells.clear();
	m_dirtyLastCells.clear();
	m_lastCells.clear();
}

// The pathfinder's ground cells as saved: their type, pinched bit and obstacle
// (Pathfinder::xfer saves its version only, and the load builds the map again
// from the terrain and the objects as it makes them: where two structures
// overlap a cell it names the last one added, in the load's order; a cell
// that the saved game's history pinched and made impassable (a structure
// added beside others, RETAIL_COMPATIBLE_PATHFINDING) came back clear; and
// the paths searched across them differed). The pathfinder's failover to its
// fixed code too (AIPathfind.cpp's reset clears it).
void NativeSaveState::restoreCells( Pathfinder *pathfinder )
{
#if RETAIL_COMPATIBLE_PATHFINDING
	s_useFixedPathfinding = m_fixedPathfinding;
	s_forceCleanCells = m_forceCleanCells;
#endif
	const Int cells = ( pathfinder->m_extent.hi.x - pathfinder->m_extent.lo.x + 1 ) * ( pathfinder->m_extent.hi.y - pathfinder->m_extent.lo.y + 1 );
	if( cells != m_mapCells )
	{
		loadProblem( "%d pathfinder cells saved, %d loaded", m_mapCells, cells );
		return;
	}
	size_t obstacle = 0, info = 0;
	Int index = 0;
	for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
		for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y, ++index )
		{
			PathfindCell &cell = pathfinder->m_map[ x ][ y ];
			const UnsignedByte bits = m_cellBits[ index ];
			cell.m_type = bits & 0x0f;
			cell.m_pinched = ( bits & 0x10 ) != 0;
			cell.m_obstacleIsFence = ( bits & 0x20 ) != 0;
			cell.m_obstacleIsTransparent = ( bits & 0x40 ) != 0;
			if( ( bits & 0x80 ) && obstacle < m_cellObstacles.size() )
				cell.m_obstacleID = m_cellObstacles[ obstacle++ ];
			else
				cell.m_obstacleID = INVALID_ID;
			const ICoord2D at = { x, y };
			const Bool infoObstacle = info < m_infoObstacles.size() && m_infoObstacles[ info ].cell == index;
			if( infoObstacle )
			{
				if( cell.allocateInfo( at ) )
				{
					cell.m_info->m_obstacleID = m_infoObstacles[ info ].id;
					cell.m_info->m_obstacleIsFence = ( m_infoObstacles[ info ].bits & 1 ) != 0;
					cell.m_info->m_obstacleIsTransparent = ( m_infoObstacles[ info ].bits & 2 ) != 0;
				}
				++info;
			}
			else if( cell.m_info && cell.m_info->m_obstacleID != INVALID_ID )
			{
				cell.m_info->m_obstacleID = INVALID_ID;
				cell.m_info->m_obstacleIsFence = cell.m_info->m_obstacleIsTransparent = 0;
				cell.releaseInfo();
			}
		}
	if( obstacle != m_cellObstacles.size() || info != m_infoObstacles.size() )
		loadProblem( "the pathfinder cells' obstacles do not match their bits" );
}

void NativeSaveState::clear()
{
	m_objects.clear();
	m_cells.clear();
	m_queue.clear();
	m_teams.clear();
	m_conditions.clear();
	m_drawables.clear();
	m_players.clear();
	m_sleepy.clear();
	m_pathCells.clear();
	m_delayedDamage.clear();
	m_cellBits.clear();
	m_cellObstacles.clear();
	m_infoObstacles.clear();
	for( size_t i = 0; i < m_groups.size(); ++i )
		if( m_loaded && m_groups[ i ].groundPath )
			deleteInstance( m_groups[ i ].groundPath );
	m_groups.clear();
	m_hasV2 = FALSE;
	m_zonesSaved = FALSE;
	m_zoneTableValues.clear();
	m_blockZones.clear();
	m_cellZones.clear();
	m_layerZones.clear();
	m_layerCellZones.clear();
	m_layerStates.clear();
	m_hasV3 = FALSE;
	m_thingCaches.clear();
	m_conditionParams.clear();
	m_hasV4 = FALSE;
	m_scorchCount = -1;
	m_scorches.clear();
	m_retaliationOrder = 0;
}

// ------------------------------------------------------------------------------------------------
// Version 2 (batch 46b)
// ------------------------------------------------------------------------------------------------

// The six equivalency tables of the zone manager.
zoneStorageType **NativeSaveState::zoneTables( PathfindZoneManager &zm, Int n )
{
	zoneStorageType **const tables[ 6 ] = { &zm.m_groundCliffZones, &zm.m_groundWaterZones, &zm.m_groundRubbleZones,
		&zm.m_terrainZones, &zm.m_crusherZones, &zm.m_hierarchicalZones };
	return tables[ n ];
}

void NativeSaveState::collectV2()
{
	m_hasV2 = TRUE;
	Pathfinder *pathfinder = TheAI->pathfinder();
	m_ignoreObstacleID = pathfinder->m_ignoreObstacleID;
	m_logicalExtent = pathfinder->m_logicalExtent;

	m_layerStates.assign( 2 * ( LAYER_LAST - LAYER_GROUND ), 0 );
	for( Int layer = LAYER_GROUND + 1; layer <= LAYER_LAST; ++layer )
		if( pathfinder->m_layers[ layer ].isDestroyed() )
			m_layerStates[ 2 * ( layer - LAYER_GROUND - 1 ) ] |= 1;
	for( Bridge *bridge = TheTerrainLogic->getFirstBridge(); bridge; bridge = bridge->getNext() )
	{
		const Int layer = bridge->getLayer();
		if( layer <= LAYER_GROUND || layer > LAYER_LAST )
			continue;
		const BridgeInfo *info = bridge->peekBridgeInfo();
		UnsignedByte *state = &m_layerStates[ 2 * ( layer - LAYER_GROUND - 1 ) ];
		state[ 0 ] |= (UnsignedByte)( 2 | ( info->damageStateChanged ? 4 : 0 ) );
		state[ 1 ] = (UnsignedByte)info->curDamageState;
	}

	PathfindZoneManager &zm = pathfinder->m_zoneManager;
	m_zonesSaved = TRUE;
	m_zoneMax = zm.m_maxZone;
	m_zoneTables = zm.m_groundCliffZones != nullptr && zm.m_zonesAllocated >= zm.m_maxZone;
	m_zoneTableValues.clear();
	if( m_zoneTables )
		for( Int t = 0; t < 6; ++t )
			for( Int i = 0; i < m_zoneMax; ++i )
				m_zoneTableValues.push_back( ( *zoneTables( zm, t ) )[ i ] );
	m_zoneBlocksX = zm.m_zoneBlocks ? zm.m_zoneBlockExtent.x : 0;
	m_zoneBlocksY = zm.m_zoneBlocks ? zm.m_zoneBlockExtent.y : 0;
	m_blockZones.clear();
	for( Int bx = 0; bx < m_zoneBlocksX; ++bx )
		for( Int by = 0; by < m_zoneBlocksY; ++by )
		{
			const ZoneBlock &b = zm.m_zoneBlocks[ bx ][ by ];
			BlockZones z;
			z.first = b.m_firstZone;
			z.count = b.m_numZones;
			z.flags = (UnsignedByte)( ( b.m_interactsWithBridge ? 1 : 0 ) | ( b.m_markedPassable ? 2 : 0 ) );
			if( b.m_numZones > 1 && b.m_groundCliffZones != nullptr && b.m_zonesAllocated >= b.m_numZones )
			{
				z.flags |= 4;
				const zoneStorageType *const tables[ 4 ] = { b.m_groundCliffZones, b.m_groundWaterZones, b.m_groundRubbleZones, b.m_crusherZones };
				for( Int t = 0; t < 4; ++t )
					for( Int i = 0; i < b.m_numZones; ++i )
						z.tables.push_back( tables[ t ][ i ] );
			}
			m_blockZones.push_back( z );
		}
	m_cellZones.clear();
	for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
		for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y )
			m_cellZones.push_back( pathfinder->m_map[ x ][ y ].getZone() );
	m_layerZones.clear();
	m_layerCellZones.clear();
	for( Int layer = LAYER_GROUND + 1; layer <= LAYER_LAST; ++layer )
	{
		m_layerZones.push_back( pathfinder->m_layers[ layer ].getZone() );
		for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
			for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y )
			{
				const PathfindCell *cell = pathCell( pathfinder, layer, x, y );
				if( cell )
					m_layerCellZones.push_back( cell->getZone() );
			}
	}
}

// Zone values run-length coded (a count of 1-255 and a value each run): most of
// a map is a few large zones.
void NativeSaveState::xferZoneRuns( Xfer *x, std::vector< UnsignedShort > &values, Int expected )
{
	std::vector< UnsignedByte > lengths;
	std::vector< UnsignedShort > runs;
	if( x->getXferMode() == XFER_SAVE )
		for( size_t i = 0; i < values.size(); )
		{
			size_t n = 1;
			while( i + n < values.size() && n < 255 && values[ i + n ] == values[ i ] )
				++n;
			lengths.push_back( (UnsignedByte)n );
			runs.push_back( values[ i ] );
			i += n;
		}
	Int count = (Int)runs.size();
	x->xferInt( &count );
	checkCount( x, count, 3 );
	if( count > expected )
		throw SC_INVALID_DATA;
	lengths.resize( count );
	runs.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		x->xferUnsignedByte( &lengths[ i ] );
		x->xferUnsignedShort( &runs[ i ] );
	}
	if( x->getXferMode() == XFER_SAVE )
		return;
	values.clear();
	for( Int i = 0; i < count; ++i )
	{
		if( lengths[ i ] == 0 || (Int)( values.size() + lengths[ i ] ) > expected )
			throw SC_INVALID_DATA;
		values.insert( values.end(), lengths[ i ], runs[ i ] );
	}
	if( (Int)values.size() != expected )
		throw SC_INVALID_DATA;
}

void NativeSaveState::xferV2( Xfer *x )
{
	const Bool saving = x->getXferMode() == XFER_SAVE;
	x->xferObjectID( &m_ignoreObstacleID );
	x->xferInt( &m_logicalExtent.lo.x );
	x->xferInt( &m_logicalExtent.lo.y );
	x->xferInt( &m_logicalExtent.hi.x );
	x->xferInt( &m_logicalExtent.hi.y );
	Int count = (Int)m_layerStates.size();
	x->xferInt( &count );
	if( count != 2 * ( LAYER_LAST - LAYER_GROUND ) )
		throw SC_INVALID_DATA;
	m_layerStates.resize( count );
	for( Int i = 0; i < count; ++i )
		x->xferUnsignedByte( &m_layerStates[ i ] );
	for( Int i = 1; i < count; i += 2 )
		if( m_layerStates[ i ] >= BODYDAMAGETYPE_COUNT )
			throw SC_INVALID_DATA;
	x->xferBool( &m_zonesSaved );
	if( m_zonesSaved )
	{
		x->xferUnsignedShort( &m_zoneMax );
		x->xferBool( &m_zoneTables );
		count = m_zoneTables ? 6 * m_zoneMax : 0;
		checkCount( x, count, 2 );
		m_zoneTableValues.resize( count );
		for( Int i = 0; i < count; ++i )
			x->xferUnsignedShort( &m_zoneTableValues[ i ] );
		x->xferInt( &m_zoneBlocksX );
		x->xferInt( &m_zoneBlocksY );
		if( m_zoneBlocksX < 0 || m_zoneBlocksY < 0 || ( m_zoneBlocksX > 0 && m_zoneBlocksY > 0x7fffffff / m_zoneBlocksX ) )
			throw SC_INVALID_DATA;
		count = m_zoneBlocksX * m_zoneBlocksY;
		checkCount( x, count, 5 );
		m_blockZones.resize( count );
		for( Int i = 0; i < count; ++i )
		{
			BlockZones &z = m_blockZones[ i ];
			x->xferUnsignedShort( &z.first );
			x->xferUnsignedShort( &z.count );
			x->xferUnsignedByte( &z.flags );
			const Int values = ( z.flags & 4 ) ? 4 * z.count : 0;
			checkCount( x, values, 2 );
			z.tables.resize( values );
			for( Int k = 0; k < values; ++k )
				x->xferUnsignedShort( &z.tables[ k ] );
		}
		count = (Int)m_cellZones.size();
		x->xferInt( &count );
		if( count != m_mapCells )
			throw SC_INVALID_DATA;
		xferZoneRuns( x, m_cellZones, count );
		count = (Int)m_layerZones.size();
		x->xferInt( &count );
		if( count < 0 || count > LAYER_LAST )
			throw SC_INVALID_DATA;
		m_layerZones.resize( count );
		for( Int i = 0; i < count; ++i )
			x->xferInt( &m_layerZones[ i ] );
		count = (Int)m_layerCellZones.size();
		x->xferInt( &count );
		if( count < 0 || count > LAYER_LAST * m_mapCells )
			throw SC_INVALID_DATA;
		xferZoneRuns( x, m_layerCellZones, count );
	}
	if( !saving )
		m_hasV2 = TRUE;
}

// The zones as saved, or FALSE (nothing changed) when they do not fit this map.
Bool NativeSaveState::restoreZones( Pathfinder *pathfinder )
{
	PathfindZoneManager &zm = pathfinder->m_zoneManager;
	if( !m_zonesSaved || (Int)m_cellZones.size() != m_mapCells || m_layerZones.size() != (size_t)( LAYER_LAST - LAYER_GROUND ) )
		return FALSE;
	const Int cells = ( pathfinder->m_extent.hi.x - pathfinder->m_extent.lo.x + 1 ) * ( pathfinder->m_extent.hi.y - pathfinder->m_extent.lo.y + 1 );
	if( cells != m_mapCells )
		return FALSE;
	if( zm.m_zoneBlocks == nullptr ? m_zoneBlocksX * m_zoneBlocksY != 0 :
			zm.m_zoneBlockExtent.x != m_zoneBlocksX || zm.m_zoneBlockExtent.y != m_zoneBlocksY )
		return FALSE;
	size_t layerCells = 0;
	for( Int layer = LAYER_GROUND + 1; layer <= LAYER_LAST; ++layer )
		for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
			for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y )
				if( pathCell( pathfinder, layer, x, y ) )
					++layerCells;
	if( layerCells != m_layerCellZones.size() )
		return FALSE;
	// The zones index the tables: each must be in them (a block's own zones
	// in its range, which its tables cover).
	const Int limit = m_zoneTables ? m_zoneMax : 0x4000;
	for( size_t i = 0; i < m_cellZones.size(); ++i )
		if( m_cellZones[ i ] >= limit && m_cellZones[ i ] != 0 )
			return FALSE;
	for( size_t i = 0; i < m_layerCellZones.size(); ++i )
		if( m_layerCellZones[ i ] >= limit && m_layerCellZones[ i ] != 0 )
			return FALSE;
	for( size_t i = 0; i < m_zoneTableValues.size(); ++i )
		if( m_zoneTableValues[ i ] >= limit && m_zoneTableValues[ i ] != 0 )
			return FALSE;

	zm.m_maxZone = m_zoneMax;
	if( m_zoneTables )
	{
		zm.allocateZones();
		for( Int t = 0; t < 6; ++t )
		{
			zoneStorageType *table = *zoneTables( zm, t );
			for( Int i = 0; i < zm.m_zonesAllocated; ++i )
				table[ i ] = i < m_zoneMax ? m_zoneTableValues[ t * m_zoneMax + i ] : (zoneStorageType)i;
		}
	}
	size_t k = 0;
	for( Int bx = 0; bx < m_zoneBlocksX; ++bx )
		for( Int by = 0; by < m_zoneBlocksY; ++by, ++k )
		{
			ZoneBlock &b = zm.m_zoneBlocks[ bx ][ by ];
			const BlockZones &z = m_blockZones[ k ];
			b.m_firstZone = z.first;
			b.m_numZones = z.count;
			b.m_interactsWithBridge = ( z.flags & 1 ) != 0;
			b.m_markedPassable = ( z.flags & 2 ) != 0;
			if( ( z.flags & 4 ) == 0 || z.count < 2 )
				continue;
			b.allocateZones();
			zoneStorageType *const tables[ 4 ] = { b.m_groundCliffZones, b.m_groundWaterZones, b.m_groundRubbleZones, b.m_crusherZones };
			for( Int t = 0; t < 4; ++t )
				for( Int i = 0; i < b.m_zonesAllocated; ++i )
					tables[ t ][ i ] = i < z.count ? z.tables[ t * z.count + i ] : (zoneStorageType)( i + z.first );
		}
	size_t index = 0;
	for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
		for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y )
			pathfinder->m_map[ x ][ y ].setZone( m_cellZones[ index++ ] );
	index = 0;
	for( Int layer = LAYER_GROUND + 1; layer <= LAYER_LAST; ++layer )
	{
		pathfinder->m_layers[ layer ].setZone( m_layerZones[ layer - LAYER_GROUND - 1 ] );
		for( Int x = pathfinder->m_extent.lo.x; x <= pathfinder->m_extent.hi.x; ++x )
			for( Int y = pathfinder->m_extent.lo.y; y <= pathfinder->m_extent.hi.y; ++y )
				if( PathfindCell *cell = pathCell( pathfinder, layer, x, y ) )
					cell->setZone( m_layerCellZones[ index++ ] );
	}
	return TRUE;
}

// The bridges' damage as saved, before the zones (their cells count by it): a
// destroyed layer's cells made impassable (PathfindLayer::setDestroyed, as
// Pathfinder::changeBridgeState did), and each bridge's last seen damage state
// (Bridge::updateDamageState), so neither the break nor its kills fire again.
void NativeSaveState::restoreBridges( Pathfinder *pathfinder )
{
	if( m_layerStates.size() != (size_t)( 2 * ( LAYER_LAST - LAYER_GROUND ) ) )
		return;
	for( Int layer = LAYER_GROUND + 1; layer <= LAYER_LAST; ++layer )
	{
		PathfindLayer &l = pathfinder->m_layers[ layer ];
		const Bool destroyed = ( m_layerStates[ 2 * ( layer - LAYER_GROUND - 1 ) ] & 1 ) != 0;
		if( !l.isUnused() && l.isDestroyed() != destroyed )
			l.setDestroyed( destroyed );
	}
	for( Bridge *bridge = TheTerrainLogic->getFirstBridge(); bridge; bridge = bridge->getNext() )
	{
		const Int layer = bridge->getLayer();
		if( layer <= LAYER_GROUND || layer > LAYER_LAST )
			continue;
		const UnsignedByte *state = &m_layerStates[ 2 * ( layer - LAYER_GROUND - 1 ) ];
		if( ( state[ 0 ] & 2 ) == 0 )
			continue;
		BridgeInfo *info = const_cast< BridgeInfo * >( bridge->peekBridgeInfo() );
		info->curDamageState = (BodyDamageType)state[ 1 ];
		info->damageStateChanged = ( state[ 0 ] & 4 ) != 0;
	}
}

// The rest of version 2's state, after the zones (loadPostProcess).
void NativeSaveState::restoreV2()
{
	// The obstacle the pathfinder ignores (set by slowDoesPathExist and kept by
	// findPath for an airfield's parked units; in the logic CRC).
	TheAI->pathfinder()->m_ignoreObstacleID = m_ignoreObstacleID;

	// The active area's cells, as the last path queue before the save set them.
	TheAI->pathfinder()->m_logicalExtent = m_logicalExtent;
}

// ------------------------------------------------------------------------------------------------
// Version 3 (batch 46c)
// ------------------------------------------------------------------------------------------------

// The conditions' SIDE and SPECIAL_POWER parameters, in the conditions' order.
void NativeSaveState::getConditionParams( const std::vector< Condition * > &conditions, std::vector< Parameter * > *params )
{
	params->clear();
	for( size_t i = 0; i < conditions.size(); ++i )
		for( Int p = 0; p < conditions[ i ]->getNumParameters(); ++p )
		{
			Parameter *param = conditions[ i ]->getParameter( p );
			if( param && ( param->getParameterType() == Parameter::SIDE || param->getParameterType() == Parameter::SPECIAL_POWER ) )
				params->push_back( param );
		}
}

void NativeSaveState::collectV3()
{
	m_hasV3 = TRUE;
	m_thingCaches.clear();
	m_objectCells.clear();
	const Int countX = ThePartitionManager->getCellCountX();
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		const Thing *thing = obj;
		ThingCache c;
		c.angle = thing->m_cachedAngle;
		c.dir = thing->m_cachedDirVector;
		c.aboveTerrain = thing->m_cachedAltitudeAboveTerrain;
		c.aboveTerrainOrWater = thing->m_cachedAltitudeAboveTerrainOrWater;
		c.flags = thing->m_cacheFlags;
		const PartitionData *pd = obj->friend_getPartitionData();
		c.partitioned = pd != nullptr;
		m_thingCaches.push_back( c );
		ObjectCells cells;
		cells.id = obj->getID();
		if( pd && pd->m_coiArray )
			for( Int i = 0; i < pd->m_coiInUseCount && i < pd->m_coiArrayCount; ++i )
			{
				PartitionCell *cell = pd->m_coiArray[ i ].getCell();
				cells.cells.push_back( cell ? cell->getCellY() * countX + cell->getCellX() : -1 );
			}
		m_objectCells.push_back( cells );
	}
	std::vector< Condition * > conditions;
	getConditions( &conditions );
	std::vector< Parameter * > params;
	getConditionParams( conditions, &params );
	m_conditionParams.clear();
	for( size_t i = 0; i < params.size(); ++i )
		m_conditionParams.push_back( params[ i ]->getInt() );
	m_nextFormationID = (Int)TheAI->m_nextFormationID;
}

void NativeSaveState::xferV3( Xfer *x )
{
	const Bool saving = x->getXferMode() == XFER_SAVE;
	// Per object, in m_objects' order.
	Int count = (Int)m_thingCaches.size();
	x->xferInt( &count );
	checkCount( x, count, 32 );
	if( count != (Int)m_objects.size() )
		throw SC_INVALID_DATA;
	m_thingCaches.resize( count );
	if( !saving )
		m_objectCells.resize( count );
	else if( (Int)m_objectCells.size() != count )
		throw SC_INVALID_DATA;
	for( Int i = 0; i < count; ++i )
	{
		ThingCache &c = m_thingCaches[ i ];
		x->xferReal( &c.angle );
		x->xferCoord3D( &c.dir );
		x->xferReal( &c.aboveTerrain );
		x->xferReal( &c.aboveTerrainOrWater );
		x->xferInt( &c.flags );
		x->xferBool( &c.partitioned );
		ObjectCells &cells = m_objectCells[ i ];
		cells.id = m_objects[ i ].id;
		Int n = (Int)cells.cells.size();
		x->xferInt( &n );
		checkCount( x, n, 4 );
		cells.cells.resize( n );
		for( Int k = 0; k < n; ++k )
		{
			x->xferInt( &cells.cells[ k ] );
			if( cells.cells[ k ] < -1 || cells.cells[ k ] >= m_cellCount )
				throw SC_INVALID_DATA;
		}
	}
	count = (Int)m_conditionParams.size();
	x->xferInt( &count );
	checkCount( x, count, 4 );
	m_conditionParams.resize( count );
	for( Int i = 0; i < count; ++i )
		x->xferInt( &m_conditionParams[ i ] );
	x->xferInt( &m_nextFormationID );
	if( !saving )
		m_hasV3 = TRUE;
}

// A team pointer through the side channel, as its ID (batch 46c: a turret's
// victim's team when its attack began, TurretAI::m_victimInitialTeam, which
// TurretAI::loadPostProcess set to the victim's team at the load). A team
// since deleted (the turret keeps the pointer: it only compares it) is saved
// as none, which compares the same. Loading marks OWNER
// (rtsNativeTakeSideLoaded); the team is found in the block's post-process.
void rtsNativeXferTeamRef( Xfer *xfer, const void *owner, Team **team )
{
	TeamID id = NativeSaveState::liveTeamID( *team );
	xfer->xferUser( &id, sizeof( id ) );
	if( xfer->getXferMode() == XFER_LOAD )
	{
		*team = nullptr;
		if( id != TEAM_ID_INVALID )
			s_teamRefs.push_back( std::make_pair( team, id ) );
		s_sideLoaded.insert( owner );
	}
}

// A guard mode through the side channel (batch 46f, block version 6): a guard
// machine's (AIGuardMachine::m_guardMode) or the AI's copy of the last guard
// order's (AIUpdateInterface::m_guardMode). A loaded value that is not a guard
// mode makes the side channel unreadable, as a boolean that is neither 0 nor 1.
// The game can hold one, though: a guard command's mode is its argument as it
// came (GameLogic::onDoGuardPosition, onDoGuardObject: another client's or a
// replay's). The engine only compares a mode with the two special ones, so such
// a guard is a normal one, and is saved as that (batch 47b: it made every save
// fail). The game's own value stays as it is: saving changes nothing.
void rtsNativeXferGuardMode( Xfer *xfer, GuardMode *mode )
{
	const Bool saving = xfer->getXferMode() == XFER_SAVE;
	Int value = (Int)*mode;
	const auto isMode = []( Int v ) { return v >= (Int)GUARDMODE_NORMAL && v <= (Int)GUARDMODE_GUARD_FLYING_UNITS_ONLY; };
	if( saving && !isMode( value ) )
		value = (Int)GUARDMODE_NORMAL;
	xfer->xferInt( &value );
	if( saving )
		return;
	if( !isMode( value ) )
		throw XFER_READ_ERROR;
	*mode = (GuardMode)value;
}

// TEAM's ID when it is a team now (by address: a deleted one is not read).
TeamID NativeSaveState::liveTeamID( const Team *team )
{
	if( team == nullptr )
		return TEAM_ID_INVALID;
	for( TeamFactory::TeamPrototypeMap::const_iterator it = TheTeamFactory->m_prototypes.begin(); it != TheTeamFactory->m_prototypes.end(); ++it )
		for( DLINK_ITERATOR< Team > t = it->second->iterate_TeamInstanceList(); !t.done(); t.advance() )
			if( t.cur() == team )
				return team->getID();
	return TEAM_ID_INVALID;
}

// The rest of version 3's state (loadPostProcess; the objects' cells after the
// load's partition update: restoreObjectCells).
void NativeSaveState::restoreV3()
{
	if( m_thingCaches.size() == m_objects.size() )
	{
		for( size_t i = 0; i < m_objects.size(); ++i )
		{
			Object *obj = TheGameLogic->findObjectByID( m_objects[ i ].id );
			if( obj == nullptr )
				continue;
			Thing *thing = obj;
			const ThingCache &c = m_thingCaches[ i ];
			thing->m_cachedAngle = c.angle;
			thing->m_cachedDirVector = c.dir;
			thing->m_cachedAltitudeAboveTerrain = c.aboveTerrain;
			thing->m_cachedAltitudeAboveTerrainOrWater = c.aboveTerrainOrWater;
			thing->m_cacheFlags = c.flags;
		}
	}
	std::vector< Condition * > conditions;
	getConditions( &conditions );
	std::vector< Parameter * > params;
	getConditionParams( conditions, &params );
	if( params.size() == m_conditionParams.size() )
	{
		for( size_t i = 0; i < params.size(); ++i )
			params[ i ]->friend_setInt( m_conditionParams[ i ] );
	}
	else
		loadProblem( "%d script condition parameters saved, %d loaded", (Int)m_conditionParams.size(), (Int)params.size() );
	TheAI->m_nextFormationID = (FormationID)m_nextFormationID;
}

// Each object's partition cells as saved, in its intersections' order (the
// cells' own order is put back after, from m_cellOrder): the load's partition
// update put each object in the cells its geometry covers now, where the
// running game can have kept others (a move under the partition's threshold,
// Object::isPosDifferent, marks no cells to update).
void NativeSaveState::restoreObjectCells()
{
	const Int countX = ThePartitionManager->getCellCountX();
	for( size_t i = 0; i < m_objectCells.size(); ++i )
	{
		const ObjectCells &oc = m_objectCells[ i ];
		Object *obj = TheGameLogic->findObjectByID( oc.id );
		PartitionData *pd = obj ? obj->friend_getPartitionData() : nullptr;
		if( pd == nullptr )
			continue;
		Bool same = pd->m_coiInUseCount == (Int)oc.cells.size();
		for( Int k = 0; same && k < pd->m_coiInUseCount; ++k )
		{
			const PartitionCell *cell = pd->m_coiArray[ k ].getCell();
			same = cell && cell->getCellY() * countX + cell->getCellX() == oc.cells[ k ];
		}
		if( same )
			continue;
		if( (Int)oc.cells.size() > pd->m_coiArrayCount )
		{
			loadProblem( "object %d was in %d partition cells, it has room for %d", (Int)oc.id, (Int)oc.cells.size(), pd->m_coiArrayCount );
			continue;
		}
		pd->removeAllTouchedCells();
		for( size_t k = 0; k < oc.cells.size(); ++k )
		{
			if( oc.cells[ k ] < 0 )
				continue;
			PartitionCell *cell = ThePartitionManager->getCellAt( oc.cells[ k ] % countX, oc.cells[ k ] / countX );
			if( cell == nullptr )
				continue;
			pd->m_coiArray[ pd->m_coiInUseCount++ ].addCoverage( cell, pd );
		}
	}
	m_objectCells.clear();
}

// ------------------------------------------------------------------------------------------------
// Version 4 (batch 46d)
// ------------------------------------------------------------------------------------------------

void NativeSaveState::collectV4()
{
	m_hasV4 = TRUE;
	rtsNativeGetVictoryState( m_victoryPlayers, m_victoryDefeated, m_victoryVictorious,
		&m_victoryLocalDefeated, &m_victorySingleAlliance, &m_victoryEndFrame );
}

void NativeSaveState::xferV4( Xfer *x )
{
	Int count = MAX_PLAYER_COUNT;
	x->xferInt( &count );
	if( count != MAX_PLAYER_COUNT )
		throw SC_INVALID_DATA;
	for( Int i = 0; i < count; ++i )
	{
		x->xferInt( &m_victoryPlayers[ i ] );
		if( m_victoryPlayers[ i ] < -1 || m_victoryPlayers[ i ] >= MAX_PLAYER_COUNT )
			throw SC_INVALID_DATA;
		x->xferBool( &m_victoryDefeated[ i ] );
		x->xferBool( &m_victoryVictorious[ i ] );
	}
	x->xferBool( &m_victoryLocalDefeated );
	x->xferBool( &m_victorySingleAlliance );
	x->xferUnsignedInt( &m_victoryEndFrame );
	if( x->getXferMode() == XFER_LOAD )
		m_hasV4 = TRUE;
}

// The victory conditions as saved: the load started them anew (each player
// undefeated, so its first update announced each defeat again, revealed the
// map for the player again and killed the player again).
void NativeSaveState::restoreV4()
{
	if( !rtsNativeSetVictoryState( m_victoryPlayers, m_victoryDefeated, m_victoryVictorious,
			m_victoryLocalDefeated, m_victorySingleAlliance, m_victoryEndFrame ) )
		loadProblem( "the victory conditions' players are not the saved ones" );
}

// ------------------------------------------------------------------------------------------------
// Version 8 (batch 48b; versions 5 to 7 changed the side channel only)
// ------------------------------------------------------------------------------------------------

void NativeSaveState::collectV8()
{
	m_scorches.clear();
	m_scorchCount = rtsNativeGetScorches && rtsNativeGetScorches( &m_scorches ) ? (Int)( m_scorches.size() / SCORCH_VALUES ) : -1;
}

void NativeSaveState::xferV8( Xfer *x )
{
	x->xferInt( &m_scorchCount );
	if( m_scorchCount != -1 )
		checkCount( x, m_scorchCount, SCORCH_VALUES * sizeof( Real ) );
	m_scorches.resize( m_scorchCount > 0 ? (size_t)m_scorchCount * SCORCH_VALUES : 0 );
	for( size_t i = 0; i < m_scorches.size(); ++i )
	{
		x->xferReal( &m_scorches[ i ] );
		// (Also refuses a NaN. The vertices drawn are the terrain's under the mark.)
		if( !( m_scorches[ i ] > -1.0e6f && m_scorches[ i ] < 1.0e6f ) )
			throw SC_INVALID_DATA;
	}
}

void NativeSaveState::restoreV8()
{
	if( m_scorchCount >= 0 && rtsNativeSetScorches )
		rtsNativeSetScorches( m_scorches );
}

// ------------------------------------------------------------------------------------------------
// Version 9 (batch 48c)
// ------------------------------------------------------------------------------------------------

// Player::update posts the order once a second while the mode is not the one
// of the user's options; the next frame carries it out. (The commands of the
// user wait in the same lists, but for no longer than a click on the menu that
// saves.)
void NativeSaveState::collectV9()
{
	m_retaliationOrder = 0;
#if !RTS_GENERALS
	for( GameMessageList *list : { (GameMessageList *)TheCommandList, (GameMessageList *)TheMessageStream } )
	{
		for( GameMessage *msg = list ? list->getFirstMessage() : nullptr; msg; msg = msg->next() )
		{
			if( msg->getType() == GameMessage::MSG_ENABLE_RETALIATION_MODE && msg->getArgumentCount() > 0 )
				m_retaliationOrder = msg->getArgument( msg->getArgumentCount() - 1 )->boolean ? 2 : 1;
		}
	}
#endif
}

void NativeSaveState::xferV9( Xfer *x )
{
	x->xferUnsignedByte( &m_retaliationOrder );
	if( m_retaliationOrder > 2 )
		throw SC_INVALID_DATA;
}

// After the order that the load itself left was taken out (loadPostProcess).
void NativeSaveState::restoreV9()
{
#if !RTS_GENERALS
	if( m_retaliationOrder == 0 || ThePlayerList->getLocalPlayer() == nullptr )
		return;
	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_ENABLE_RETALIATION_MODE );
	if( msg == nullptr )
		return;
#if RETAIL_COMPATIBLE_CRC
	msg->appendIntegerArgument( ThePlayerList->getLocalPlayer()->getPlayerIndex() );
#endif
	msg->appendBooleanArgument( m_retaliationOrder == 2 );
#endif
}
