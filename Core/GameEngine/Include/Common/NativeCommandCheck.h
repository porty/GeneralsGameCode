/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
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

// FILE: NativeCommandCheck.h //////////////////////////////////////////////////////////////////////
// Native check on a command read from a replay file (batch 50), used by the
// recorder through NativeShadow's patches. Other players' replays are played:
// one may be cut short, damaged or made to do harm. The recorder writes the
// commands between MSG_BEGIN_NETWORK_MESSAGES and MSG_END_NETWORK_MESSAGES and
// GameLogicDispatch.cpp reads their arguments by place. It answers a missing
// argument with 0 and looks every object, player and template up; what is left
// to check here are positions and angles, which become cells and table rows.
////////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/MessageStream.h"
#include "Common/NativeFileChecks.h"
#include "GameClient/Mouse.h"

namespace rtsNative
{

// The place of the position among a command's arguments, -1 if it has none.
inline Int commandPositionArgument(GameMessage::Type type)
{
	switch (type)
	{
		case GameMessage::MSG_SET_RALLY_POINT:
		case GameMessage::MSG_DO_WEAPON_AT_LOCATION:
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION:
		case GameMessage::MSG_DOZER_CONSTRUCT:
		case GameMessage::MSG_DOZER_CONSTRUCT_LINE:
			return 1;
		case GameMessage::MSG_COMBATDROP_AT_LOCATION:
		case GameMessage::MSG_DO_SPECIAL_POWER_OVERRIDE_DESTINATION:
		case GameMessage::MSG_DO_FORCE_ATTACK_GROUND:
		case GameMessage::MSG_DO_ATTACKMOVETO:
		case GameMessage::MSG_DO_FORCEMOVETO:
		case GameMessage::MSG_DO_SALVAGE:
		case GameMessage::MSG_DO_MOVETO:
		case GameMessage::MSG_ADD_WAYPOINT:
		case GameMessage::MSG_DO_GUARD_POSITION:
		case GameMessage::MSG_PLACE_BEACON:
		case GameMessage::MSG_SET_REPLAY_CAMERA:
			return 0;
		default:
			return -1;
	}
}

inline Bool isRecordedCommand(const GameMessage &msg)
{
	const GameMessage::Type type = msg.getType();
	if (type <= GameMessage::MSG_BEGIN_NETWORK_MESSAGES || type >= GameMessage::MSG_END_NETWORK_MESSAGES)
		return false;

	// (Not by getArgumentCount, which is the count's low byte.)
	const Int count = msg.getArgumentCount();
	for (Int i = 0; msg.getArgumentDataType(i) != ARGUMENTDATATYPE_UNKNOWN; ++i)
	{
		const GameMessageArgumentType *arg = msg.getArgument(i);
		const GameMessageArgumentDataType argType = msg.getArgumentDataType(i);
		if (argType == ARGUMENTDATATYPE_LOCATION && !isMapCoordinate(arg->location))
			return false;
		if (argType == ARGUMENTDATATYPE_REAL && !isMapCoordinate(arg->real))
			return false;
	}

	const Int position = commandPositionArgument(type);
	if (position >= 0 && msg.getArgumentDataType(position) != ARGUMENTDATATYPE_LOCATION)
		return false;

	// The angle: a number read as one from another type's bytes may be any.
	const Bool construct = type == GameMessage::MSG_DOZER_CONSTRUCT || type == GameMessage::MSG_DOZER_CONSTRUCT_LINE;
	if ((construct || (type == GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION && count >= 6))
			&& msg.getArgumentDataType(2) != ARGUMENTDATATYPE_REAL)
		return false;
	if (type == GameMessage::MSG_DOZER_CONSTRUCT_LINE && msg.getArgumentDataType(3) != ARGUMENTDATATYPE_LOCATION)
		return false;

	if (type == GameMessage::MSG_SET_REPLAY_CAMERA)
	{
		if (count < 6 || msg.getArgumentDataType(1) != ARGUMENTDATATYPE_REAL || msg.getArgumentDataType(2) != ARGUMENTDATATYPE_REAL
				|| msg.getArgumentDataType(3) != ARGUMENTDATATYPE_REAL || msg.getArgumentDataType(5) != ARGUMENTDATATYPE_PIXEL)
			return false;
		if (count >= 8 && (msg.getArgumentDataType(6) != ARGUMENTDATATYPE_LOCATION || msg.getArgumentDataType(7) != ARGUMENTDATATYPE_LOCATION))
			return false;
		const Int cursor = msg.getArgument(4)->integer; // an index into the cursors
		if (cursor < Mouse::NONE || cursor >= Mouse::NUM_MOUSE_CURSORS)
			return false;
	}
	return true;
}

} // namespace rtsNative
