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

#include <gtest/gtest.h>
#include "GameNetwork/NetPacket.h"
#include "GameNetwork/NetPacketStructs.h"
#include "GameNetwork/NetCommandWrapperList.h"

TEST(NetPacket, DiscardsMalformedCompletedWrapper)
{
	NetCommandWrapperList *wrappers = newInstance(NetCommandWrapperList);
	NetWrapperCommandMsg *wrapper = newInstance(NetWrapperCommandMsg);
	// A command type without a data field cannot produce a command reference.
	NetCommandDataChunk data(2);
	data.data()[0] = NetPacketFieldTypes::CommandType;
	data.data()[1] = NETCOMMANDTYPE_GAMECOMMAND;
	wrapper->setData(data);
	wrapper->setNumChunks(1);
	wrapper->setTotalDataLength(2);
	NetCommandRef *ref = NEW_NETCOMMANDREF(wrapper);
	wrapper->detach();
	wrappers->processWrapper(ref);
	deleteInstance(ref);

	NetCommandList *ready = wrappers->getReadyCommands();
	EXPECT_EQ(ready->getFirstMessage(), nullptr);
	deleteInstance(ready);
	// The bad entry must have been removed, not left to retry every update.
	EXPECT_EQ(wrappers->getPercentComplete(0), 0);
	deleteInstance(wrappers);
}
