// LAN games between a native client and Windows builds of the same game
// version (batch 52): native builds only, called by the native shadows of
// LANAPI.cpp and LANAPIhandlers.cpp (Core/Libraries/Source/NativeShadow).
//
// A join request carries the joiner's executable and INI CRCs. Generals' host
// refuses any that differ from its own; Zero Hour's compares neither
// ("@todo Enable CRC checks!"). The executable CRC of a VC6 build is the retail
// CD executable's file CRC, of a retail executable its own file's (the CD's,
// Steam's or the EA app's), and of a native build its own file's, each with
// the version number and the two multiplayer script files added
// (GlobalData::generateExeCRC). So a native client and a Windows client of one
// version never had the same executable CRC, though they run the same
// simulation (batch 49: equal INI CRCs, in sync to a match's end).
//
// The rule, both games, natively:
//   - the INI CRC must be the host's, as before (other game data: refused);
//   - the executable CRC the host's: accepted as before, no warning;
//   - otherwise accepted with a warning only when it is a known build of this
//     very version and these scripts: one of the three retail Windows CRCs
//     computed from the host's own version number and script files, or
//     (from another native client) the marker below naming the same
//     Windows-equivalent CRC. Anything else is refused (Zero Hour's native
//     host too: an unknown executable, a mod, is not let in silently).
// A guest a host refused for its CRCs, where the refusal carries no marker (a
// Windows host), asks again with each retail Windows CRC in turn.
// Whoever finds the other build tells the whole game in a system line of the
// lobby's chat, which Windows clients show too.
//
// The marker: 20 bytes at a fixed place of a REQUEST_JOIN's, JOIN_ACCEPT's and
// JOIN_DENY's unused tail (the union's longest member is the game list's
// options); Windows clients send zeros there and never read it. The in-game
// CRC checks and the desync report are untouched.
#pragma once

#ifndef _WIN32

#include "Lib/BaseType.h"

struct LANMessage;
class LANAPI;

/// The retail Windows builds whose executable CRC a native client knows.
enum NativeLANWindowsBuild
{
	NATIVE_LAN_WINDOWS_CD,		///< the retail CD executable, and the VC6 build of this source
	NATIVE_LAN_WINDOWS_STEAM,
	NATIVE_LAN_WINDOWS_EAAPP,
	NATIVE_LAN_WINDOWS_COUNT
};

/// The executable CRC a Windows build BUILD of this game reports, with this
/// version number and these script files.
UnsignedInt nativeLANWindowsExeCRC(Int build);

/// Host: whether a REQUEST_JOIN's CRCs let its sender in (the rule above);
/// one of another build is told to the game a moment later.
Bool nativeLANJoinAccepted(const LANMessage *msg, UnsignedInt senderIP);

/// Writes this build's marker into MSG (a REQUEST_JOIN, JOIN_ACCEPT or JOIN_DENY).
void nativeLANMark(LANMessage *msg);

/// Guest: the REQUEST_JOIN MSG was sent to IP (0: to everybody); kept for asking again.
void nativeLANJoinRequested(const LANMessage *msg, UnsignedInt ip);

/// Guest: a JOIN_DENY for this client's pending join. True: it should ask
/// again with nativeLANRetryMessage() to nativeLANRetryAddress().
Bool nativeLANJoinRetry(const LANMessage *deny, UnsignedInt senderIP);
LANMessage *nativeLANRetryMessage();
UnsignedInt nativeLANRetryAddress();

/// Guest (at LOCALIP): the host's JOIN_ACCEPT; joined to a host that is no
/// native build, this client tells the game it is one.
void nativeLANJoined(const LANMessage *accept, UnsignedInt localIP);

/// Each lobby update: sends the warnings that are due.
void nativeLANBuildUpdate(LANAPI *lan);

#endif // _WIN32
