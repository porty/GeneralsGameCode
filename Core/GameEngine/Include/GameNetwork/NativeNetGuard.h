// What a received network command must not do to a native client (batch 49):
// native builds only, called by the native shadow of ConnectionManager.cpp
// (Core/Libraries/Source/NativeShadow). No correct client, Windows or native,
// ever sends what these refuse.
#pragma once

#ifndef _WIN32

#include "Common/AsciiString.h"

class NetCommandMsg;
struct LANMessage;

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

#endif // _WIN32
