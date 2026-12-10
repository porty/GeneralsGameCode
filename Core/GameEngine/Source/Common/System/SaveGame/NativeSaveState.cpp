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
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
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

#include <stdio.h>
#include <string.h>
#include <set>
#include <vector>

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

	// The native block's side channel, read from the save file before its other
	// blocks are loaded (the block is the last one): the block's version byte,
	// then the side channel's size and bytes.
	Bool preloadSide( const AsciiString &path, std::vector< UnsignedByte > &side )
	{
		FILE *fp = fopen( path.str(), "rb" );
		if( fp == nullptr )
			return FALSE;
		Bool found = FALSE;
		for( ;; )
		{
			UnsignedByte len = 0;
			char token[ 256 ];
			Int size = 0;
			if( fread( &len, 1, 1, fp ) != 1 || ( len > 0 && fread( token, len, 1, fp ) != 1 ) )
				break;
			token[ len ] = 0;
			if( strcmp( token, "SG_EOF" ) == 0 || fread( &size, sizeof( size ), 1, fp ) != 1 || size < 0 )
				break;
			if( strcmp( token, kNativeBlock ) != 0 )
			{
				if( fseek( fp, size, SEEK_CUR ) != 0 )
					break;
				continue;
			}
			XferVersion version = 0;
			Int sideSize = 0;
			if( fread( &version, 1, 1, fp ) == 1 && version >= 1 && fread( &sideSize, sizeof( sideSize ), 1, fp ) == 1 &&
					sideSize >= 0 && sideSize <= size )
			{
				side.resize( sideSize );
				found = sideSize == 0 || fread( &side[ 0 ], sideSize, 1, fp ) == 1;
			}
			break;
		}
		fclose( fp );
		return found;
	}
}

// GameState::xferSaveData (NativeShadow's gamestate-side-* patches), before the
// blocks: opens the side channel for a save game's save or load.
static Bool s_lastLoadNative = FALSE;

void rtsNativeSideBegin( Xfer *xfer, Int which )
{
	s_sideMain = nullptr;
	if( which != SNAPSHOT_SAVELOAD )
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
		s_lastLoadNative = preloadSide( xfer->getIdentifier(), s_side.bytes() );
		if( s_lastLoadNative )
			s_sideMain = xfer;
	}
}

/// Whether the last load's file had the native block (a native build's save),
/// or not (a Windows build's, loaded as on Windows). For the driver's checks.
Bool rtsNativeLastLoadHadBlock()
{
	return s_lastLoadNative;
}

// The patched xfer functions: XFER itself when VERSION has the fields (NEEDED
// or newer: the non-retail format, or a side channel's own content), the side
// channel while one is open for XFER's save or load, else null (the retail
// behaviour: a Windows save, a CRC).
Xfer *rtsNativeSideXfer( Xfer *xfer, XferVersion version, XferVersion needed )
{
	if( version >= needed || xfer == &s_side )
		return xfer;
	if( s_sideMain != nullptr && xfer == s_sideMain )
		return &s_side;
	return nullptr;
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
void rtsNativeXferIdleStates( Xfer *xfer, StateMachine *machine, std::map<StateID, State *> &states, State *current )
{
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
	NativeSaveState() : m_loaded( FALSE ), m_partitionPending( FALSE ), m_zonesNextFrame( 0 ), m_mapCells( 0 ), m_fixedPathfinding( FALSE ), m_forceCleanCells( FALSE ), m_inputEnabled( TRUE ) {}

	virtual void crc( Xfer *xfer ) override {}
	virtual void xfer( Xfer *xfer ) override;
	virtual void loadPostProcess() override;
	void afterLoadPartition();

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
	void clear();

	Bool m_loaded;
	UnsignedInt m_random[ 7 ];
	ObjectID m_objectIDCounter;
	DrawableID m_drawableIDCounter;
	Int m_queueHead, m_queueTail;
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
	Bool m_partitionPending;	///< loaded; put back after the load's partition update (afterLoadPartition)
	struct PathCell
	{
		Int layer, x, y;
		ObjectID goal, pos, aircraft;	///< PathfindCellInfo's unit IDs (INVALID_ID when none)
	};
	std::vector< PathCell > m_pathCells;	///< the pathfinder's cells with a unit's goal or position
	UnsignedInt m_zonesNextFrame;	///< PathfindZoneManager::m_nextFrameToCalculateZones
	static PathfindCell *pathCell( Pathfinder *pathfinder, Int layer, Int x, Int y );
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
};

// The N-th update module of OBJ (in its behavior modules' order), or null.
static UpdateModulePtr nthUpdate( Object *obj, Int n )
{
	for( BehaviorModule **b = obj->getBehaviorModules(); *b; ++b )
	{
#ifdef DIRECT_UPDATEMODULE_ACCESS
		UpdateModulePtr u = (UpdateModulePtr)( ( *b )->getUpdate() );
#else
		UpdateModulePtr u = ( *b )->getUpdate();
#endif
		if( u && n-- == 0 )
			return u;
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
	if( !has )
		return;
	UnsignedInt frame = ( *script )->getFrameToEvaluate();
	xfer->xferUnsignedInt( &frame );
	( *script )->setFrameToEvaluate( frame );
	for( OrCondition *orCondition = ( *script )->getOrCondition(); orCondition; orCondition = orCondition->getNextOrCondition() )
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
		}
}

Snapshot *rtsNativeSaveState()
{
	static NativeSaveState state;
	return &state;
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
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	const Bool saving = xfer->getXferMode() == XFER_SAVE;

	// The side channel, complete now: the engine's blocks are all written or
	// read (rtsNativeSideXfer). On load its bytes were read ahead
	// (rtsNativeSideBegin); here they are skipped, and checked consumed.
	const Bool sideOpen = s_sideMain == xfer;
	s_sideMain = nullptr;
	Int sideSize = saving && sideOpen ? (Int)s_side.bytes().size() : 0;
	if( !saving )
		sideSize = (Int)s_side.bytes().size();
	xfer->xferInt( &sideSize );
	if( saving )
	{
		if( sideSize > 0 )
			xfer->xferUser( &s_side.bytes()[ 0 ], sideSize );
		s_side.bytes().clear();
	}
	else
	{
		xfer->skip( sideSize );
		if( !sideOpen || s_side.position() != s_side.bytes().size() )
		{
			DEBUG_CRASH(( "NativeSaveState: the side channel was read to %d of %d bytes", (Int)s_side.position(), sideSize ));
			throw SC_INVALID_DATA;
		}
		s_side.bytes().clear();
	}
	if( saving )
	{
		clear();	// what a load that was not post-processed left
		m_loaded = FALSE;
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
		m_inputEnabled = TheInGameUI ? TheInGameUI->getInputEnabled() : TRUE;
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
	}

	for( Int i = 0; i < 7; ++i )
		xfer->xferUnsignedInt( &m_random[ i ] );
	xfer->xferObjectID( &m_objectIDCounter );
	xfer->xferDrawableID( &m_drawableIDCounter );

	xfer->xferInt( &m_queueHead );
	xfer->xferInt( &m_queueTail );
	xfer->xferInt( &m_cellsExamined );
	Int count = (Int)m_queue.size();
	xfer->xferInt( &count );
	if( count < 0 || count >= PATHFIND_QUEUE_LEN || m_queueHead < 0 || m_queueHead >= PATHFIND_QUEUE_LEN ||
			m_queueTail < 0 || m_queueTail >= PATHFIND_QUEUE_LEN )
		throw SC_INVALID_DATA;
	m_queue.resize( count );
	for( Int i = 0; i < count; ++i )
		xfer->xferObjectID( &m_queue[ i ] );

	count = (Int)m_pathCells.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_pathCells.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		PathCell &c = m_pathCells[ i ];
		xfer->xferInt( &c.layer );
		xfer->xferInt( &c.x );
		xfer->xferInt( &c.y );
		xfer->xferObjectID( &c.goal );
		xfer->xferObjectID( &c.pos );
		xfer->xferObjectID( &c.aircraft );
		if( c.layer < LAYER_GROUND || c.layer > LAYER_LAST )
			throw SC_INVALID_DATA;
	}
	xfer->xferUnsignedInt( &m_zonesNextFrame );
	// The ground cells' bits, run-length coded (most of a map is clear).
	xfer->xferInt( &m_mapCells );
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
		xfer->xferInt( &count );
		if( count < 0 || count > m_mapCells )
			throw SC_INVALID_DATA;
		runs.resize( 2 * count );
		for( Int i = 0; i < 2 * count; ++i )
			xfer->xferUnsignedByte( &runs[ i ] );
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
	xfer->xferInt( &count );
	if( count < 0 || count > m_mapCells )
		throw SC_INVALID_DATA;
	m_cellObstacles.resize( count );
	for( Int i = 0; i < count; ++i )
		xfer->xferObjectID( &m_cellObstacles[ i ] );
	count = (Int)m_infoObstacles.size();
	xfer->xferInt( &count );
	if( count < 0 || count > m_mapCells )
		throw SC_INVALID_DATA;
	m_infoObstacles.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		xfer->xferInt( &m_infoObstacles[ i ].cell );
		xfer->xferObjectID( &m_infoObstacles[ i ].id );
		xfer->xferUnsignedByte( &m_infoObstacles[ i ].bits );
		if( m_infoObstacles[ i ].cell < 0 || m_infoObstacles[ i ].cell >= m_mapCells )
			throw SC_INVALID_DATA;
	}
	xfer->xferBool( &m_fixedPathfinding );
	xfer->xferBool( &m_forceCleanCells );
	xfer->xferBool( &m_inputEnabled );

	count = (Int)m_objects.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_objects.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		ObjectState &s = m_objects[ i ];
		xfer->xferObjectID( &s.id );
		xfer->xferInt( &s.cellX );
		xfer->xferInt( &s.cellY );
		xferSighting( xfer, &s.threat );
		xferSighting( xfer, &s.value );
		xfer->xferAsciiString( &s.attackInfo );
		xfer->xferInt( &s.iPosX );
		xfer->xferInt( &s.iPosY );
		xfer->xferInt( &s.iPosZ );
		xfer->xferUnsignedInt( &s.enteredOrExitedFrame );
		UnsignedByte triggers = (UnsignedByte)s.triggerIDs.size();
		xfer->xferUnsignedByte( &triggers );
		if( triggers > Object::MAX_TRIGGER_AREA_INFOS )
			throw SC_INVALID_DATA;
		s.triggerIDs.resize( triggers );
		s.triggerFlags.resize( triggers );
		for( Int t = 0; t < triggers; ++t )
		{
			xfer->xferInt( &s.triggerIDs[ t ] );
			xfer->xferUnsignedByte( &s.triggerFlags[ t ] );
		}
	}

	xfer->xferInt( &m_cellCount );
	count = (Int)m_cells.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_cells.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		CellValues &v = m_cells[ i ];
		xfer->xferInt( &v.cell );
		xfer->xferInt( &v.player );
		xfer->xferUnsignedInt( &v.threat );
		xfer->xferUnsignedInt( &v.cash );
		if( v.cell < 0 || v.cell >= m_cellCount || v.player < 0 || v.player >= MAX_PLAYER_COUNT )
			throw SC_INVALID_DATA;
	}

	xfer->xferUnsignedInt( &m_frameObjectsChangedTriggerAreas );
	xfer->xferUnsignedInt( &m_frameObjectCountChanged );
	count = (Int)m_teams.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_teams.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		xfer->xferUser( &m_teams[ i ].id, sizeof( TeamID ) );
		xfer->xferBool( &m_teams[ i ].enteredOrExited );
	}
	count = (Int)m_drawables.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_drawables.resize( count );
	for( Int i = 0; i < count; ++i )
		xfer->xferDrawableID( &m_drawables[ i ] );
	count = (Int)m_players.size();
	xfer->xferInt( &count );
	if( count < 0 || count > MAX_PLAYER_COUNT )
		throw SC_INVALID_DATA;
	m_players.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		xfer->xferInt( &m_players[ i ].production );
		xfer->xferInt( &m_players[ i ].consumption );
		xfer->xferBool( &m_players[ i ].radarDisabled );
		xfer->xferBool( &m_players[ i ].retaliation );
	}
	xfer->xferUnsignedInt( &m_nextGroupID );
	count = (Int)m_groups.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_groups.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		GroupState &g = m_groups[ i ];
		xfer->xferUnsignedInt( &g.id );
		Int members = (Int)g.members.size();
		xfer->xferInt( &members );
		if( members < 0 )
			throw SC_INVALID_DATA;
		g.members.resize( members );
		for( Int m = 0; m < members; ++m )
			xfer->xferObjectID( &g.members[ m ] );
		xfer->xferUnsignedInt( &g.memberCount );
		xfer->xferReal( &g.speed );
		xfer->xferBool( &g.dirty );
		Bool hasPath = saving ? g.groundPath != nullptr : FALSE;
		xfer->xferBool( &hasPath );
		if( !saving )
			g.groundPath = hasPath ? newInstance( Path ) : nullptr;
		if( hasPath )
			xfer->xferSnapshot( g.groundPath );
	}
	count = (Int)m_conditions.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_conditions.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		xfer->xferInt( &m_conditions[ i ].data );
		xfer->xferInt( &m_conditions[ i ].frame );
	}
	count = (Int)m_sleepy.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_sleepy.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		xfer->xferObjectID( &m_sleepy[ i ].id );
		xfer->xferInt( &m_sleepy[ i ].module );
	}
	count = (Int)m_cellOrder.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_cellOrder.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		CellOrder &c = m_cellOrder[ i ];
		xfer->xferInt( &c.cell );
		Int ids = (Int)c.ids.size();
		xfer->xferInt( &ids );
		if( c.cell < 0 || c.cell >= m_cellCount || ids < 0 )
			throw SC_INVALID_DATA;
		c.ids.resize( ids );
		for( Int k = 0; k < ids; ++k )
			xfer->xferObjectID( &c.ids[ k ] );
	}
	count = (Int)m_dirty.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_dirty.resize( count );
	m_dirtyCells.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		xfer->xferObjectID( &m_dirty[ i ] );
		xfer->xferUnsignedByte( &m_dirtyCells[ i ] );
	}
	count = (Int)m_delayedDamage.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	m_delayedDamage.resize( count );
	for( Int i = 0; i < count; ++i )
	{
		DelayedDamage &d = m_delayedDamage[ i ];
		xfer->xferAsciiString( &d.weapon );
		xfer->xferCoord3D( &d.pos );
		xfer->xferUnsignedInt( &d.frame );
		xfer->xferObjectID( &d.source );
		xfer->xferObjectID( &d.victim );
		Int fields = WeaponBonus::FIELD_COUNT;
		xfer->xferInt( &fields );
		if( fields != WeaponBonus::FIELD_COUNT )
			throw SC_INVALID_DATA;
		for( Int f = 0; f < fields; ++f )
			xfer->xferReal( &d.bonus[ f ] );
	}

	if( !saving )
	{
		m_loaded = TRUE;
		m_partitionPending = TRUE;
	}
	else
	{
		m_cellOrder.clear();
		m_dirty.clear();
		m_dirtyCells.clear();
		for( size_t i = 0; i < m_groups.size(); ++i )
			m_groups[ i ].groundPath = nullptr;	// the groups' own
		clear();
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
			if( pd == nullptr && s.cellX != -1 && !obj->isDestroyed() )
			{
				ThePartitionManager->registerObject( obj );
				pd = obj->friend_getPartitionData();
			}
			if( pd )
				pd->m_lastCell = ThePartitionManager->getCellAt( s.cellX, s.cellY );
			setSighting( obj->m_partitionLastThreat, s.threat );
			setSighting( obj->m_partitionLastValue, s.value );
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
	pathfinder->m_zoneManager.calculateZones( pathfinder->m_map, pathfinder->m_layers, pathfinder->m_extent );
	pathfinder->m_zoneManager.m_nextFrameToCalculateZones = m_zonesNextFrame;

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
		DEBUG_CRASH(( "NativeSaveState: %d script conditions saved, %d loaded", (Int)m_conditions.size(), (Int)conditions.size() ));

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
		DEBUG_CRASH(( "NativeSaveState: %d players saved, %d loaded", (Int)m_players.size(), ThePlayerList->getPlayerCount() ));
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

	// The AI's groups, in their saved order, with their members in theirs.
	DEBUG_ASSERTCRASH( TheAI->m_groupList.empty(), ( "NativeSaveState: %d AI groups made by the load", (Int)TheAI->m_groupList.size() ) );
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
			DEBUG_CRASH(( "NativeSaveState: the saved update order does not fit the loaded updates; kept the rebuilt one" ));
	}
	else if( m_sleepy.size() != heap.size() )
		DEBUG_CRASH(( "NativeSaveState: %d sleepy updates saved, %d loaded", (Int)m_sleepy.size(), (Int)heap.size() ));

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
			DEBUG_CRASH(( "NativeSaveState: no weapon %s for a delayed damage", d.weapon.str() ));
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
	for( size_t i = m_dirty.size(); i-- > 0; )
	{
		Object *obj = TheGameLogic->findObjectByID( m_dirty[ i ] );
		if( obj && obj->friend_getPartitionData() )
			obj->friend_getPartitionData()->makeDirty( m_dirtyCells[ i ] != 0 );
	}
	m_cellOrder.clear();
	m_dirty.clear();
	m_dirtyCells.clear();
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
		DEBUG_CRASH(( "NativeSaveState: %d pathfinder cells saved, %d loaded", m_mapCells, cells ));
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
		DEBUG_CRASH(( "NativeSaveState: the pathfinder cells' obstacles do not match their bits" ));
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
}
