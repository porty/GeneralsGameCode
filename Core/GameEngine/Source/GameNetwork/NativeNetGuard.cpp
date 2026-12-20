// What a received network command must not do to a native client
// (GameNetwork/NativeNetGuard.h).
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#ifndef _WIN32

#include "GameNetwork/NativeNetGuard.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/NetCommandMsg.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/Transport.h"

#include <string_view>

Bool isNativeNetCommandUsable(const NetCommandMsg *msg)
{
	switch (msg->getNetCommandType())
	{
	case NETCOMMANDTYPE_PLAYERLEAVE:
		return static_cast<const NetPlayerLeaveCommandMsg *>(msg)->getLeavingPlayerID() < MAX_SLOTS;
	case NETCOMMANDTYPE_DESTROYPLAYER:
		return static_cast<const NetDestroyPlayerCommandMsg *>(msg)->getPlayerIndex() < UnsignedInt(MAX_SLOTS);
	case NETCOMMANDTYPE_DISCONNECTPLAYER:
		return static_cast<const NetDisconnectPlayerCommandMsg *>(msg)->getDisconnectSlot() < MAX_SLOTS;
	case NETCOMMANDTYPE_DISCONNECTVOTE:
		return static_cast<const NetDisconnectVoteCommandMsg *>(msg)->getSlot() < MAX_SLOTS;
	case NETCOMMANDTYPE_RUNAHEAD:
		// The rate divides. Any run-ahead, none or one past the frames kept, is obeyed as on Windows.
		return static_cast<const NetRunAheadCommandMsg *>(msg)->getFrameRate() > 0;
	default:
		return TRUE;
	}
}

// The fields' places in the packet: they are read and written as bytes, for
// the struct is packed and the values may be none of their types'.
#define LAN_FIELD(field) (reinterpret_cast<UnsignedByte *>(msg) + offsetof(LANMessage, field))

static void makeBool(UnsignedByte *field)
{
	static_assert(sizeof(Bool) == 1, "a Bool is a byte of the packet");
	*field = *field != 0 ? 1 : 0;
}

/// A value over LAST becomes OTHERWISE.
static void makeEnum(UnsignedByte *field, UnsignedInt last, UnsignedInt otherwise)
{
	UnsignedInt value;
	memcpy(&value, field, sizeof(value));
	if (value > last)
		memcpy(field, &otherwise, sizeof(otherwise));
}

Bool makeNativeLANMessageUsable(LANMessage *msg)
{
	static_assert(sizeof(LANMessage::Type) == 4 && sizeof(LANAPIInterface::ReturnType) == 4 && sizeof(LANAPIInterface::ChatType) == 4,
		"an enumeration is 4 bytes of the packet");
	UnsignedInt type;
	memcpy(&type, LAN_FIELD(messageType), sizeof(type));
	switch (type)
	{
	case LANMessage::MSG_GAME_ANNOUNCE:
		makeBool(LAN_FIELD(GameInfo.inProgress));
		makeBool(LAN_FIELD(GameInfo.isDirectConnect));
		break;
	case LANMessage::MSG_JOIN_DENY:
		makeEnum(LAN_FIELD(GameNotJoined.reason), LANAPIInterface::RET_UNKNOWN, LANAPIInterface::RET_UNKNOWN);
		break;
	case LANMessage::MSG_SET_ACCEPT:
		makeBool(LAN_FIELD(Accept.isAccepted));
		break;
	case LANMessage::MSG_MAP_AVAILABILITY:
		makeBool(LAN_FIELD(MapStatus.hasMap));
		break;
	case LANMessage::MSG_CHAT:
		makeEnum(LAN_FIELD(Chat.chatType), LANAPIInterface::LANCHAT_SYSTEM, LANAPIInterface::LANCHAT_NORMAL);
		break;
	}
	return type <= LANMessage::MSG_REQUEST_GAME_INFO;
}

Bool takeNativeLANMessage(Transport &transport, TransportMessage &message)
{
	Bool taken = FALSE;
	size_t to = 0;
	for (size_t from = 0; from < ARRAY_SIZE(transport.m_inBuffer); ++from)
	{
		TransportMessage &next = transport.m_inBuffer[from];
		if (next.length <= 0)
			continue;
		if (!taken)
		{
			message = next;
			taken = TRUE;
			next.length = 0;
			continue;
		}
		if (from != to)
		{
			transport.m_inBuffer[to] = next;
			next.length = 0;
		}
		++to;
	}
	return taken;
}

Bool mayReceiveNativeMapFile(const AsciiString &portable)
{
	static const char prefix[] = "UserData\\Maps\\";
	if (!portable.startsWithNoCase(prefix))
		return FALSE;
	const char *folder = portable.str() + sizeof(prefix) - 1;
	const char *separator = strchr(folder, '\\');
	if (separator == nullptr || separator == folder || separator[1] == '\0')
		return FALSE;
	for (const char *c = folder; *c != '\0'; ++c)
	{
		// One folder, one file; no other separator, no drive or stream, nothing unprintable.
		if ((*c == '\\' && c != separator) || *c == '/' || *c == ':' || (unsigned char)*c < 0x20)
			return FALSE;
	}
	// Neither "." nor "..", which name other folders.
	const std::string_view names[] = { std::string_view(folder, separator - folder), separator + 1 };
	for (const std::string_view name : names)
	{
		if (name == "." || name == "..")
			return FALSE;
	}
	return TRUE;
}

#endif // _WIN32
