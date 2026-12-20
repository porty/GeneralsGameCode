// What a received network command must not do to a native client (batch 49):
// native builds only, called by the native shadows of ConnectionManager.cpp and
// LANAPI.cpp (Core/Libraries/Source/NativeShadow). No correct client, Windows or native,
// ever sends what these refuse.
#pragma once

#ifndef _WIN32

#include "Common/AsciiString.h"

class NetCommandMsg;
struct LANMessage;
struct TransportMessage;
class Transport;

/// Whether the slots and rates MSG names are ones the engine can index and
/// divide by (it takes them from the packet as they are: a player who leaves
/// and a vote index arrays of MAX_SLOTS, a frame rate divides).
Bool isNativeNetCommandUsable(const NetCommandMsg *msg);

/// Whether a map transfer may write the file PORTABLE names: one in a folder
/// of its own in the user's Maps folder ("UserData\Maps\FOLDER\FILE"), the
/// only maps a host sends (WouldMapTransfer). The engine also takes
/// "Maps\...", the installation's, and "Save\...", and a folder "." (the
/// user's map cache).
Bool mayReceiveNativeMapFile(const AsciiString &portable);

/// Makes a lobby message's yes-or-no bytes and its enumerations values the
/// engine's types have (it reads them in place: a Bool of 121 or a chat type
/// of 999 is undefined behaviour); false: a type of message there is none of.
Bool makeNativeLANMessageUsable(LANMessage *msg);

/// Takes the first received message out of TRANSPORT's buffer, into MESSAGE, and
/// moves the rest up without a gap: what is received next, also while MESSAGE
/// is being handled, comes after them (batch 49b). False: there is none.
Bool takeNativeLANMessage(Transport &transport, TransportMessage &message);

#endif // _WIN32
