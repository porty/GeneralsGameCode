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
#include <cstring>
#include <vector>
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

TEST(NetPacket, RejectsInvalidWrapperPayloadLengths)
{
	NetWrapperCommandMsg *wrapper = newInstance(NetWrapperCommandMsg);
	NetCommandRef *ref = NEW_NETCOMMANDREF(wrapper);
	wrapper->detach();
	NetPacketWrapperCommandData::FixedData header = {};
	header.numChunks = 1;
	header.totalDataLength = 1;
	header.dataLength = 1;
	UnsignedByte bytes[sizeof(header) + 1] = {};
	memcpy(bytes, &header, sizeof(header));

	// A valid payload still round-trips.
	EXPECT_EQ(NetPacketWrapperCommandData::readMessage(*ref, NetPacketBuf(bytes, sizeof(bytes))), sizeof(bytes));
	EXPECT_EQ(wrapper->getDataLength(), 1u);
	for (size_t size = 0; size < sizeof(bytes); ++size)
		EXPECT_GT(NetPacketWrapperCommandData::readMessage(*ref, NetPacketBuf(bytes, size)), size);

	header.dataLength = 0xffffffffu;
	memcpy(bytes, &header, sizeof(header));
	EXPECT_GT(NetPacketWrapperCommandData::readMessage(*ref, NetPacketBuf(bytes, sizeof(bytes))), sizeof(bytes));
	// Even an available payload must not exceed the packet-size limit.
	header.dataLength = MAX_PACKET_SIZE + 1;
	std::vector<UnsignedByte> oversized(sizeof(header) + header.dataLength);
	memcpy(oversized.data(), &header, sizeof(header));
	EXPECT_GT(NetPacketWrapperCommandData::readMessage(*ref, NetPacketBuf(oversized.data(), oversized.size())), oversized.size());
	deleteInstance(ref);
}

TEST(NetPacket, RejectsTruncatedFileBeforeAllocating)
{
	NetFileCommandMsg *file = newInstance(NetFileCommandMsg);
	NetCommandRef *ref = NEW_NETCOMMANDREF(file);
	file->detach();
	UnsignedByte bytes[1 + sizeof(UnsignedInt)] = {};
	const UnsignedInt length = 0xffffffffu;
	memcpy(bytes + 1, &length, sizeof(length));
	for (size_t size = 0; size <= sizeof(bytes); ++size)
		EXPECT_GT(NetPacketFileCommandData::readMessage(*ref, NetPacketBuf(bytes, size)), size);
	deleteInstance(ref);
}

TEST(NetPacket, RejectsInvalidReassemblyDimensions)
{
	NetCommandWrapperList *wrappers = newInstance(NetCommandWrapperList);
	NetWrapperCommandMsg *wrapper = newInstance(NetWrapperCommandMsg);
	NetCommandDataChunk data(1);
	data.data()[0] = 0;
	wrapper->setData(data);
	wrapper->setNumChunks(1);
	wrapper->setTotalDataLength(MAX_WRAPPED_COMMAND_SIZE + 1);
	NetCommandRef *ref = NEW_NETCOMMANDREF(wrapper);
	wrapper->detach();
	wrappers->processWrapper(ref);
	wrapper->setTotalDataLength(1);
	wrapper->setNumChunks(0xffffffffu);
	wrappers->processWrapper(ref);
	wrapper->setNumChunks(0);
	wrappers->processWrapper(ref);
	wrapper->setNumChunks(1);
	wrapper->setDataOffset(0xffffffffu);
	wrappers->processWrapper(ref);
	// If any invalid entry was retained, it would already have consumed memory
	// and would prevent this valid replacement with the same command ID.
	wrapper->setDataOffset(0);
	wrappers->processWrapper(ref);
	EXPECT_EQ(wrappers->getPercentComplete(0), 100);
	deleteInstance(ref);
	deleteInstance(wrappers);
}

TEST(NetPacket, DropsInvalidPayloadInsteadOfReturningACommand)
{
	NetWrapperCommandMsg *wrapper = newInstance(NetWrapperCommandMsg);
	NetCommandRef *ref = NEW_NETCOMMANDREF(wrapper);
	wrapper->detach();
	std::vector<UnsignedByte> bytes(wrapper->getSizeForNetPacket());
	wrapper->copyBytesForNetPacket(bytes.data(), *ref);
	// The default wrapper has an empty payload, which is invalid.
	NetCommandRef *parsed = NetPacket::ConstructNetCommandMsgFromRawData(bytes.data(), bytes.size());
	EXPECT_EQ(parsed, nullptr);
	deleteInstance(parsed);
	deleteInstance(ref);
}

TEST(NetPacket, ReassemblesValidChunksReceivedOutOfOrder)
{
	NetFrameCommandMsg *command = newInstance(NetFrameCommandMsg);
	command->setID(17);
	command->setExecutionFrame(123);
	command->setCommandCount(4);
	NetCommandRef *original = NEW_NETCOMMANDREF(command);
	command->detach();
	std::vector<UnsignedByte> bytes(command->getSizeForNetPacket());
	command->copyBytesForNetPacket(bytes.data(), *original);

	NetCommandWrapperList *wrappers = newInstance(NetCommandWrapperList);
	const UnsignedInt split = static_cast<UnsignedInt>(bytes.size() / 2);
	for (Int chunk = 1; chunk >= 0; --chunk)
	{
		const UnsignedInt offset = chunk == 0 ? 0 : split;
		const UnsignedInt length = chunk == 0 ? split : static_cast<UnsignedInt>(bytes.size()) - split;
		NetCommandDataChunk data(length);
		memcpy(data.data(), bytes.data() + offset, length);
		NetWrapperCommandMsg *wrapper = newInstance(NetWrapperCommandMsg);
		wrapper->setData(data);
		wrapper->setWrappedCommandID(17);
		wrapper->setNumChunks(2);
		wrapper->setChunkNumber(chunk);
		wrapper->setDataOffset(offset);
		wrapper->setTotalDataLength(static_cast<UnsignedInt>(bytes.size()));
		NetCommandRef *ref = NEW_NETCOMMANDREF(wrapper);
		wrapper->detach();
		wrappers->processWrapper(ref);
		deleteInstance(ref);
	}
	NetCommandList *ready = wrappers->getReadyCommands();
	EXPECT_EQ(ready->length(), 1);
	NetCommandRef *result = ready->getFirstMessage();
	if (result != nullptr)
	{
		EXPECT_EQ(result->getCommand()->getNetCommandType(), NETCOMMANDTYPE_FRAMEINFO);
		EXPECT_EQ(result->getCommand()->getID(), 17);
		EXPECT_EQ(result->getCommand()->getExecutionFrame(), 123u);
	}
	deleteInstance(ready);
	deleteInstance(wrappers);
	deleteInstance(original);
}
