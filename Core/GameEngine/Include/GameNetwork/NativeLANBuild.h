// LAN games between a native client and Windows builds of the same game
// version (batch 52, review fixes 52b, 52c): native builds only, called by the
// native shadows of LANAPI.cpp and LANAPIhandlers.cpp
// (Core/Libraries/Source/NativeShadow).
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
//   - the INI CRC must be the host's (other game data: refused). Generals also
//     takes the INI CRC retail 1.08 computes for the same files
//     (Common/NativeINIRetailCRC.h: upstream's #2143 changed what this source
//     computes), from a known Windows build only;
//   - the executable CRC the host's (or a marker naming it): accepted, no
//     warning;
//   - a known Windows build of this version and these scripts (the table in
//     NativeLANBuild.cpp: retail CD, which is also the VC6 build's; Steam since
//     its update of February 2025; Steam before it; the EA app), computed from
//     the host's own script files, or another native build whose marker names
//     the same Windows-equivalent CRC: accepted with a warning;
//   - anything else: Zero Hour accepts it with a stronger warning ("an
//     unknown build"), as Windows Zero Hour hosts accept anything; Generals
//     refuses it, as Windows Generals hosts do.
// A guest a host refused for its CRCs, where the refusal carries no marker of
// a native host (a Windows host), asks again as each known Windows build in
// turn (Generals: the CD's with this INI CRC, the VC6 build of this source's,
// then each with retail 1.08's: the retail executables run the original INI
// reader). A refusal that does not answer the request in flight (it came
// before that request went out, or from another host) is ignored. Refused as
// every build, the guest waits for the join's time limit, which the last
// request started again, before it shows the refusal: a refusal delivered
// twice counts as the next request's answer, so the last request's own
// answer, which may let it in, can still be on its way (batch 52c).
// The host tells the whole game, in a system line of the lobby's chat that
// Windows clients show too, who runs which other build, a moment after each
// join (so a later joiner hears of those already there); a native guest of a
// host without a marker tells the game it is native the same way. What it
// tells is kept for each slot, from the join that filled it; it goes with the
// player.
//
// The marker: 24 bytes at a fixed place of a REQUEST_JOIN's, JOIN_ACCEPT's and
// JOIN_DENY's unused tail (the union's longest member is the game list's
// options), with a direction byte, so that a host that sends back what it was
// sent is not taken for a native one. Windows clients never read it, and leave
// whatever their stack held there (the VC6 build sends 134 to 204 nonzero
// bytes of it in a join's tail); natively every lobby message is zeroed
// before it is filled. The in-game CRC checks and the desync report are
// untouched.
#pragma once

#ifndef _WIN32

#include "Lib/BaseType.h"

struct LANMessage;
class LANAPI;
class LANGameInfo;
class UnicodeString;

/// The Windows builds whose executable CRC a native client knows.
enum NativeLANWindowsBuild
{
	NATIVE_LAN_WINDOWS_CD,			///< the retail CD executable, and the VC6 build of this source
	NATIVE_LAN_WINDOWS_STEAM,		///< Steam's Game.dat since its update of February 2025
	NATIVE_LAN_WINDOWS_STEAM_OLD,	///< Steam's executable before that update (upstream's #965)
	NATIVE_LAN_WINDOWS_EAAPP,		///< the EA app's executable (upstream's #965)
	NATIVE_LAN_WINDOWS_COUNT
};

/// The executable CRC a Windows build BUILD of this game reports, with these script files.
UnsignedInt nativeLANWindowsExeCRC(Int build);

/// Host: whether a REQUEST_JOIN's CRCs let its sender in (the rule above). What it found
/// is kept for nativeLANAdmitted until the reply goes out.
Bool nativeLANJoinAccepted(const LANMessage *msg, UnsignedInt senderIP);

/// Host: the request's sender (IP, NAME) has SLOT of GAME: what the game is told of its build.
void nativeLANAdmitted(LANGameInfo *game, Int slot, UnsignedInt ip, const UnicodeString &name);

/// Host: REPLY (a JOIN_ACCEPT or JOIN_DENY) is about to go out: marked; the request is done with.
void nativeLANJoinReplied(LANMessage *reply);

/// Guest: writes this build's marker into the REQUEST_JOIN MSG.
void nativeLANMarkRequest(LANMessage *msg);

/// Guest: the REQUEST_JOIN MSG for GAME was sent to IP (0: to everybody); kept for asking again.
void nativeLANJoinRequested(const LANMessage *msg, UnsignedInt ip, LANGameInfo *game);

/// Guest: what a JOIN_DENY for this client means for its pending join.
enum NativeLANDeny
{
	NATIVE_LAN_DENY_FINAL,		///< the join failed, as before
	NATIVE_LAN_DENY_RETRY,		///< ask again: nativeLANRetryMessage() to nativeLANRetryAddress()
	NATIVE_LAN_DENY_IGNORE		///< no answer to the request in flight
};
Int nativeLANJoinDenied(const LANMessage *deny, UnsignedInt senderIP);
LANMessage *nativeLANRetryMessage();
UnsignedInt nativeLANRetryAddress();

/// Guest: whether a JOIN_ACCEPT for this client answers its pending join: it comes from the host that was asked,
/// and names the game that was asked for, by host and name. An accept of an earlier join that was given up (another
/// host's, or an earlier game's of this one) does not; an accept of an earlier request for the same game does
/// (batches 53b, 53c).
Bool nativeLANJoinAnswered(const LANMessage *accept, UnsignedInt senderIP);

/// Guest: the join reached its time limit: why it failed (a LANAPIInterface::ReturnType): RET_CRC_MISMATCH when
/// it was refused as every build, else RET_TIMEOUT.
Int nativeLANJoinTimedOut();

/// Guest: the host's JOIN_ACCEPT for GAME; joined to a host that is no native
/// build, this client tells the game it is one.
void nativeLANJoined(const LANMessage *accept, LANGameInfo *game);

/// Each lobby update, before its datagrams go and come: tells the game what is due.
void nativeLANBuildUpdate(LANAPI *lan);

#endif // _WIN32
