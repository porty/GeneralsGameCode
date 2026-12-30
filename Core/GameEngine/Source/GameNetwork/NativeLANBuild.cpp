// LAN games between a native client and Windows builds of the same game
// version (GameNetwork/NativeLANBuild.h, batch 52, review fixes 52b, 52c).
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#ifndef _WIN32

#include "GameNetwork/NativeLANBuild.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "Common/NativeINIRetailCRC.h"
#include "GameClient/GameText.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/LANWireString.h"

#include <cstddef>
#include <cstring>

namespace
{

// The Windows builds' own file CRCs and the version number each adds, in
// NativeLANWindowsBuild's order. The executable CRC is the engine's CRC
// (Common/crc.h) of the file the process was started from, then of the
// version number (major << 16 | minor, little-endian), then of
// Data\Scripts\SkirmishScripts.scb and Data\Scripts\MultiplayerScripts.scb
// (GlobalData::generateExeCRC). Here the file's part is a constant and the
// scripts' are this install's, so a Windows player with other scripts is
// not taken for one of this version.
//
//   CD       retail Generals 1.08 / Zero Hour 1.04 (GENERALS_108_CD_EXE_CRC,
//            GENERALSMD_104_CD_EXE_CRC of GlobalData.cpp, which only a VC6
//            build compiles: the VC6 build of this source sends the same).
//            Retail recordings hold its result (GeneralsReplays: Zero Hour's
//            1.04 replays 0xDA2B4B18, Generals' 1.08 replays 0xFCD27C0E, with
//            the Steam install's scripts); the VC6 build sent Zero Hour's in
//            batch 49 (Data/lan_vc6_packets.json). Generals 1.08 says version
//            1.7, Zero Hour 1.04 says 1.4.
//   STEAM    Steam's Game.dat (what Generals.exe starts) since Steam's update
//            of February 2025: built "Feb 19 2025", it sets version 1.9
//            (Generals) and 1.5 (Zero Hour) in WinMain (Version::setVersion(1,
//            9, 40, 12, ...) and (1, 5, 45, 9, ...): the pushes before the
//            call that takes the build date) and CRCs its own file. Its file
//            CRCs, read from the installs of steamapps/common (Generals
//            12169792 bytes, Zero Hour 6545984), are below; with the
//            installs' scripts they give Generals 0x41BDE945, Zero Hour
//            0x8F0FB815 (pinned in lan_test.py's "builds"). Computed, not seen
//            on the wire: it will not start without Steam. Another Steam
//            update changes them (docs/handoff.md, batch 52b, says how to
//            take them again).
//   STEAM_OLD, EAAPP  upstream's GENERALS_108_*/GENERALSMD_104_* Steam and EA
//            app constants (9a1b76171, #965), with version 1.7 / 1.4: the
//            executables of those stores of before 2025, by upstream's word;
//            neither is installed here to check them. They let in only a
//            joiner that says exactly that CRC with this INI CRC.
struct WindowsBuild
{
	UnsignedInt fileCRC;
	UnsignedInt version;
};
#if RTS_ZEROHOUR
const WindowsBuild WINDOWS_BUILDS[NATIVE_LAN_WINDOWS_COUNT] = {
	{ 0x3b6fb2cfu, 1 << 16 | 4 }, { 0xae434482u, 1 << 16 | 5 }, { 0xf6a4221bu, 1 << 16 | 4 }, { 0xc4181eb9u, 1 << 16 | 4 } };
#else
const WindowsBuild WINDOWS_BUILDS[NATIVE_LAN_WINDOWS_COUNT] = {
	{ 0x93d1eab4u, 1 << 16 | 7 }, { 0x6736396au, 1 << 16 | 9 }, { 0x8d6e4dd7u, 1 << 16 | 7 }, { 0xb07fbd50u, 1 << 16 | 7 } };
#endif

/// The engine's CRC (Common/crc.h) of LEN bytes, added to CRC.
UnsignedInt addCRC(UnsignedInt crc, const void *data, size_t len)
{
	const UnsignedByte *at = static_cast<const UnsignedByte *>(data);
	for (size_t i = 0; i < len; ++i)
		crc = (crc << 1) + at[i] + (crc >> 31);
	return crc;
}

UnsignedInt addFileCRC(UnsignedInt crc, const char *path)
{
	File *fp = TheFileSystem != nullptr ? TheFileSystem->openFile(path, File::READ | File::BINARY) : nullptr;
	if (fp == nullptr)
		return crc;
	UnsignedByte block[65536];
	Int amount;
	while ((amount = fp->read(block, sizeof(block))) > 0)
		crc = addCRC(crc, block, amount);
	fp->close();
	return crc;
}

void putWord(UnsignedByte *at, UnsignedInt value)
{
	for (Int i = 0; i < 4; ++i)
		at[i] = UnsignedByte(value >> (8 * i));
}

UnsignedInt getWord(const UnsignedByte *at)
{
	return UnsignedInt(at[0]) | UnsignedInt(at[1]) << 8 | UnsignedInt(at[2]) << 16 | UnsignedInt(at[3]) << 24;
}

/// The INI CRC retail Generals 1.08 sends for this install's files, when it is not this build's (else 0).
UnsignedInt retailINICRC()
{
	const UnsignedInt crc = nativeINIRetailCRC();
	return crc != TheGlobalData->m_iniCRC ? crc : 0;
}

// ---- the marker
// magic 6, version 1, platform 1, direction 1, zeros 3, Windows-equivalent CRC 4, executable CRC 4, check 4
// (little-endian). Version 1 (batch 52) had no direction and 20 bytes: not read.
const char MARKER_MAGIC[6] = { 'R', 'T', 'S', 'N', 'A', 'T' };
const UnsignedByte MARKER_VERSION = 2;
enum { MARKER_REQUEST = 1, MARKER_REPLY = 2 };
enum { PLATFORM_LINUX = 1, PLATFORM_MACOS = 2, PLATFORM_OTHER = 3 };
#if defined(__APPLE__)
const UnsignedByte OUR_PLATFORM = PLATFORM_MACOS;
#elif defined(__linux__)
const UnsignedByte OUR_PLATFORM = PLATFORM_LINUX;
#else
const UnsignedByte OUR_PLATFORM = PLATFORM_OTHER;
#endif

const size_t MARKER_SIZE = 24;
const size_t MARKER_CHECKED = 20;
const size_t MARKER_AT = offsetof(LANMessage, GameInfo.options) + 360;
static_assert(MARKER_AT >= offsetof(LANMessage, GameToJoin) + sizeof(LANMessage::GameToJoin)
	&& MARKER_AT >= offsetof(LANMessage, GameJoined) + sizeof(LANMessage::GameJoined)
	&& MARKER_AT >= offsetof(LANMessage, GameNotJoined) + sizeof(LANMessage::GameNotJoined),
	"the marker is past the join messages' fields");
static_assert(MARKER_AT + MARKER_SIZE <= offsetof(LANMessage, GameInfo.isDirectConnect), "the marker is within the message");

struct Marker
{
	UnsignedByte platform;
	UnsignedInt windowsCRC;		///< what this build would say as a Windows build of its version
	UnsignedInt exeCRC;			///< the sender's own executable CRC (a request asked again says a Windows build's)
};

/// MSG's marker, when it has one of this DIRECTION.
Bool readMarker(const LANMessage *msg, UnsignedByte direction, Marker &marker)
{
	const UnsignedByte *at = reinterpret_cast<const UnsignedByte *>(msg) + MARKER_AT;
	if (memcmp(at, MARKER_MAGIC, sizeof(MARKER_MAGIC)) != 0 || at[6] != MARKER_VERSION || at[8] != direction
		|| getWord(at + MARKER_CHECKED) != addCRC(0, at, MARKER_CHECKED))
		return FALSE;
	marker.platform = at[7];
	marker.windowsCRC = getWord(at + 12);
	marker.exeCRC = getWord(at + 16);
	return TRUE;
}

void mark(LANMessage *msg, UnsignedByte direction)
{
	UnsignedByte *at = reinterpret_cast<UnsignedByte *>(msg) + MARKER_AT;
	memset(at, 0, MARKER_SIZE);
	memcpy(at, MARKER_MAGIC, sizeof(MARKER_MAGIC));
	at[6] = MARKER_VERSION;
	at[7] = OUR_PLATFORM;
	at[8] = direction;
	putWord(at + 12, nativeLANWindowsExeCRC(NATIVE_LAN_WINDOWS_CD));
	putWord(at + 16, TheGlobalData->m_exeCRC);
	putWord(at + MARKER_CHECKED, addCRC(0, at, MARKER_CHECKED));
}

// ---- what the game is told of the builds in it
// A build: NONE (this one), a NativeLANWindowsBuild (+ RETAIL_DATA: with retail Generals 1.08's INI CRC),
// NATIVE_BUILD + a platform, or UNKNOWN_BUILD. (No engine string is kept in a static: one could outlive the
// memory manager; names are copied.)
const Int NONE = -1;
const Int RETAIL_DATA = 16;
const Int NATIVE_BUILD = 100;
const Int UNKNOWN_BUILD = 200;
const UnsignedInt WARNING_DELAY_MS = 2000;	///< after the last join (when the joiner shows the game's screen)
const Int NAME_SIZE = g_lanPlayerNameLength + 1;

struct SlotBuild
{
	Int build;					///< NONE: nothing to tell
	UnsignedInt ip;
	WideChar name[NAME_SIZE];	///< the player it was told for: it goes when they go
};

LANGameInfo *s_game = nullptr;			///< the game the table is of (not dereferenced: compared)
SlotBuild s_slots[MAX_SLOTS];			///< host: from each admission
Int s_selfBuild = NONE;					///< guest of a host without a marker: this client's build
UnsignedInt s_seenIP[MAX_SLOTS];		///< who was in each slot at the last update (a join is someone else)
UnsignedInt s_seenName[MAX_SLOTS];
Bool s_tellDue = FALSE;
UnsignedInt s_tellAt = 0;

// The request being answered (host): what nativeLANJoinAccepted found, until the reply goes out.
Bool s_verdictSet = FALSE;
UnsignedInt s_verdictIP = 0;
Int s_verdictBuild = NONE;

void copyName(WideChar *to, const UnicodeString &name)
{
	const WideChar *from = name.str();
	Int i = 0;
	for (; i < NAME_SIZE - 1 && from[i] != 0; ++i)
		to[i] = from[i];
	to[i] = 0;
}

Bool sameName(const WideChar *name, const UnicodeString &other)
{
	const WideChar *b = other.str();
	Int i = 0;
	for (; i < NAME_SIZE && name[i] != 0; ++i)
	{
		if (b[i] != name[i])
			return FALSE;
	}
	return i == NAME_SIZE || b[i] == 0;
}

UnsignedInt nameCRC(const UnicodeString &name)
{
	return addCRC(1, name.str(), sizeof(WideChar) * name.getLength());
}

void forgetGame(LANGameInfo *game)
{
	s_game = game;
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		s_slots[i].build = NONE;
		s_seenIP[i] = 0;
		s_seenName[i] = 0;
	}
	s_selfBuild = NONE;
	s_tellDue = FALSE;
}

void useGame(LANGameInfo *game)
{
	if (game != s_game)
		forgetGame(game);
}

UnicodeString platformName(UnsignedByte platform)
{
	switch (platform)
	{
	case PLATFORM_LINUX: return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildLinux", L"Linux");
	case PLATFORM_MACOS: return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildMacOS", L"macOS");
	default: return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildOtherNative", L"another platform");
	}
}

UnicodeString buildName(Int build)
{
	if (build >= NATIVE_BUILD)
		return platformName(UnsignedByte(build - NATIVE_BUILD));
	switch (build)
	{
	case NATIVE_LAN_WINDOWS_STEAM:
	case NATIVE_LAN_WINDOWS_STEAM_OLD:
	case NATIVE_LAN_WINDOWS_STEAM + RETAIL_DATA:
	case NATIVE_LAN_WINDOWS_STEAM_OLD + RETAIL_DATA:
		return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildWindowsSteam", L"Windows, Steam");
	case NATIVE_LAN_WINDOWS_EAAPP:
	case NATIVE_LAN_WINDOWS_EAAPP + RETAIL_DATA:
		return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildWindowsEAApp", L"Windows, EA app");
	case NATIVE_LAN_WINDOWS_CD + RETAIL_DATA:
		return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildWindowsRetail108", L"Windows, retail 1.08");
	default:
		return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildWindows", L"Windows");
	}
}

void tell(LANAPI *lan, const UnicodeString &player, Int build)
{
	UnicodeString text;
	if (build == UNKNOWN_BUILD)
		text = TheGameText->FETCH_OR_SUBSTITUTE_FORMAT("LAN:UnknownBuildWarning",
			L"%s is running an unknown build; the game may go out of sync.", player.str());
	else
		text = TheGameText->FETCH_OR_SUBSTITUTE_FORMAT("LAN:DifferentBuildWarning",
			L"%s is running a different build (%s); the game may go out of sync.", player.str(), buildName(build).str());
	lan->RequestChat(text, LANAPIInterface::LANCHAT_SYSTEM);
}

/// The Windows build EXE is of this version, or -1.
Int windowsBuildOf(UnsignedInt exe)
{
	for (Int build = 0; build < NATIVE_LAN_WINDOWS_COUNT; ++build)
	{
		if (exe != 0 && exe == nativeLANWindowsExeCRC(build))
			return build;
	}
	return -1;
}

// ---- the guest's join, asked again as each Windows build
LANMessage s_request;
uint16_t s_requestGame[g_lanGameNameLength + 1];	///< the game asked for: its name (host address and creation seed) as the wire has it
UnsignedInt s_requestAddress = 0;
Bool s_requested = FALSE;
Bool s_allRefused = FALSE;			///< every pair was asked and refused for the CRCs: the join's time limit ends it
Int s_nextAttempt = 0;
UnsignedInt s_cycle = 0;			///< lobby updates so far
UnsignedInt s_answerFrom = 0;		///< the first update whose refusals can answer the request in flight

/// The ATTEMPT-th pair a refused guest asks with (from 0): the Windows BUILD and whether with retail 1.08's INI
/// CRC (RETAIL) rather than this build's; FALSE past the last.
///
/// Zero Hour: each Windows build with this INI CRC (Zero Hour's reader did not change). Generals, when retail
/// 1.08's INI CRC is another (Common/NativeINIRetailCRC.h): the CD's with this INI CRC (the VC6 build of this
/// source: GlobalData::generateExeCRC's CD constant, its only one; the Steam and EA app constants there are
/// unused), then each Windows build with retail's. The retail CD, Steam (before 2025 and Game.dat of February
/// 2025) and EA app executables are EA's builds of the original reader, from before upstream's #2143 (January
/// 2026): they compute retail's INI CRC, so no host says Steam's or the EA app's executable CRC with this one
/// (batch 52c; batch 52b asked those three pairs too).
Bool attemptPair(Int attempt, Int &build, Bool &retail)
{
	if (retailINICRC() == 0)
	{
		build = attempt;
		retail = FALSE;
		return attempt >= 0 && attempt < NATIVE_LAN_WINDOWS_COUNT;
	}
	build = attempt == 0 ? Int(NATIVE_LAN_WINDOWS_CD) : attempt - 1;
	retail = attempt != 0;
	return attempt >= 0 && attempt <= NATIVE_LAN_WINDOWS_COUNT;
}

Bool isRequestedGame(const uint16_t (&name)[g_lanGameNameLength + 1])
{
	return LANWireString::read(name).compare(LANWireString::read(s_requestGame)) == 0;
}

void requestSent()
{
	// The lobby's update takes in what came and then sends what is queued (Transport::update): a request queued
	// now goes out in the next update after its datagrams were taken in, so what the next update takes in was
	// sent before it. Only the update after that can bring its answer.
	s_answerFrom = s_cycle + 2;
}

} // namespace

UnsignedInt nativeLANWindowsExeCRC(Int build)
{
	static UnsignedInt s_crc[NATIVE_LAN_WINDOWS_COUNT];
	static Bool s_known = FALSE;
	if (!s_known && TheFileSystem != nullptr)
	{
		// As generateExeCRC: the file's CRC, then the version, then the scripts.
		for (Int i = 0; i < NATIVE_LAN_WINDOWS_COUNT; ++i)
		{
			UnsignedByte version[4];
			putWord(version, WINDOWS_BUILDS[i].version);
			UnsignedInt crc = addCRC(WINDOWS_BUILDS[i].fileCRC, version, sizeof(version));
			crc = addFileCRC(crc, "Data\\Scripts\\SkirmishScripts.scb");
			crc = addFileCRC(crc, "Data\\Scripts\\MultiplayerScripts.scb");
			s_crc[i] = crc;
		}
		s_known = TRUE;
		DEBUG_LOG(("nativeLANWindowsExeCRC - Windows builds of this version: CD %08X, Steam %08X, Steam before 2025 %08X, EA app %08X",
			s_crc[NATIVE_LAN_WINDOWS_CD], s_crc[NATIVE_LAN_WINDOWS_STEAM], s_crc[NATIVE_LAN_WINDOWS_STEAM_OLD], s_crc[NATIVE_LAN_WINDOWS_EAAPP]));
	}
	return build >= 0 && build < NATIVE_LAN_WINDOWS_COUNT ? s_crc[build] : 0;
}

void nativeLANMarkRequest(LANMessage *msg)
{
	mark(msg, MARKER_REQUEST);
}

Bool nativeLANJoinAccepted(const LANMessage *msg, UnsignedInt senderIP)
{
	s_verdictSet = FALSE;
	const UnsignedInt exe = msg->GameToJoin.exeCRC;
	const UnsignedInt ini = msg->GameToJoin.iniCRC;
	const UnsignedInt ours = TheGlobalData->m_exeCRC;
	const Bool retailData = ini != TheGlobalData->m_iniCRC && ini != 0 && ini == retailINICRC();
	if (ini != TheGlobalData->m_iniCRC && !retailData)
	{
		DEBUG_LOG(("nativeLANJoinAccepted - refused: other game data (INI CRC %08X, ours %08X)", ini, TheGlobalData->m_iniCRC));
		return FALSE;
	}
	Int build = NONE;
	Marker marker;
	if (readMarker(msg, MARKER_REQUEST, marker))
	{
		// Another native build (or this one asking again as a Windows build): what its marker says.
		if (retailData)
		{
			DEBUG_LOG(("nativeLANJoinAccepted - refused: a native build with retail 1.08's INI CRC"));
			return FALSE;
		}
		if (marker.exeCRC == ours)
			build = NONE;
		else if (marker.windowsCRC == nativeLANWindowsExeCRC(NATIVE_LAN_WINDOWS_CD))
			build = NATIVE_BUILD + marker.platform;
		else
		{
#if RTS_ZEROHOUR
			build = UNKNOWN_BUILD;
#else
			DEBUG_LOG(("nativeLANJoinAccepted - refused: a native build of another version or scripts (%08X, ours %08X; executable %08X)",
				marker.windowsCRC, nativeLANWindowsExeCRC(NATIVE_LAN_WINDOWS_CD), marker.exeCRC));
			return FALSE;
#endif
		}
		DEBUG_LOG(("nativeLANJoinAccepted - a native build (executable %08X, ours %08X): %d", marker.exeCRC, ours, build));
	}
	else if (exe == ours && !retailData)
	{
		build = NONE;
	}
	else if (windowsBuildOf(exe) >= 0)
	{
		build = windowsBuildOf(exe) + (retailData ? RETAIL_DATA : 0);
		DEBUG_LOG(("nativeLANJoinAccepted - a Windows build (%d, executable %08X), with a warning", build, exe));
	}
	else
	{
#if RTS_ZEROHOUR
		// Windows Zero Hour hosts compare no CRC: an unknown executable (a mod's, another version's) is let in,
		// with a stronger warning; the INI CRC is still the host's.
		if (!retailData)
		{
			DEBUG_LOG(("nativeLANJoinAccepted - an unknown executable (%08X, ours %08X), with a warning", exe, ours));
			build = UNKNOWN_BUILD;
		}
		else
#endif
		{
			DEBUG_LOG(("nativeLANJoinAccepted - refused: an unknown executable (%08X, ours %08X)", exe, ours));
			return FALSE;
		}
	}
	s_verdictSet = TRUE;
	s_verdictIP = senderIP;
	s_verdictBuild = build;
	return TRUE;
}

void nativeLANAdmitted(LANGameInfo *game, Int slot, UnsignedInt ip, const UnicodeString &name)
{
	useGame(game);
	if (slot < 0 || slot >= MAX_SLOTS)
		return;
	SlotBuild &entry = s_slots[slot];
	// (Each admission says what the slot's player is, a join of this very build too: nothing then.)
	entry.build = s_verdictSet && s_verdictIP == ip ? s_verdictBuild : NONE;
	entry.ip = ip;
	copyName(entry.name, name);
	s_verdictSet = FALSE;
}

void nativeLANJoinReplied(LANMessage *reply)
{
	s_verdictSet = FALSE;
	mark(reply, MARKER_REPLY);
}

void nativeLANJoinRequested(const LANMessage *msg, UnsignedInt ip, LANGameInfo *game)
{
	s_request = *msg;
	LANWireString::write(s_requestGame, game->getName().str());
	s_requestAddress = ip;
	s_requested = TRUE;
	s_allRefused = FALSE;
	s_nextAttempt = 0;
	requestSent();
}

Int nativeLANJoinDenied(const LANMessage *deny, UnsignedInt senderIP)
{
	if (!s_requested)
		return NATIVE_LAN_DENY_FINAL;
	if (senderIP != s_request.GameToJoin.gameIP || deny->GameNotJoined.gameIP != s_request.GameToJoin.gameIP
		|| Int(s_cycle - s_answerFrom) < 0 || (deny->GameNotJoined.reason == LANAPIInterface::RET_GAME_FULL && !isRequestedGame(deny->GameNotJoined.gameName)))
	{
		// Another host's, or sent before the request in flight went out (an earlier refusal delivered again), or
		// about another game of this host (a full game's refusal alone names it; a Windows host's others hold
		// what its stack did there).
		DEBUG_LOG(("nativeLANJoinDenied - not an answer to the request in flight: ignored"));
		return NATIVE_LAN_DENY_IGNORE;
	}
	Marker marker;
	if (deny->GameNotJoined.reason != LANAPIInterface::RET_CRC_MISMATCH || readMarker(deny, MARKER_REPLY, marker))
	{
		// (A native host's refusal is final: another version, scripts or game data.)
		s_requested = FALSE;
		s_allRefused = FALSE;
		return NATIVE_LAN_DENY_FINAL;
	}
	Int build;
	Bool retail;
	if (!attemptPair(s_nextAttempt, build, retail))
	{
		// Every pair has been asked. This refusal may not be the last request's answer: a refusal delivered twice
		// (taken in after the request it answered had been followed by the next) counts as the next one's, and
		// the last request's own answer, a JOIN_ACCEPT too, can still come. So the join ends at its time limit,
		// which the last request started again (LANAPI::update: nativeLANJoinTimedOut says why it failed).
		if (!s_allRefused)
			DEBUG_LOG(("nativeLANJoinDenied - refused as every build: the join fails at its time limit unless the host lets us in"));
		s_allRefused = TRUE;
		return NATIVE_LAN_DENY_IGNORE;
	}
	++s_nextAttempt;
	s_request.GameToJoin.exeCRC = nativeLANWindowsExeCRC(build);
	s_request.GameToJoin.iniCRC = retail ? retailINICRC() : TheGlobalData->m_iniCRC;
	mark(&s_request, MARKER_REQUEST);
	requestSent();
	DEBUG_LOG(("nativeLANJoinDenied - the host refused our CRCs: asking as a Windows build (%d, executable %08X, INI %08X)",
		build, s_request.GameToJoin.exeCRC, s_request.GameToJoin.iniCRC));
	return NATIVE_LAN_DENY_RETRY;
}

Bool nativeLANJoinAnswered(const LANMessage *accept, UnsignedInt senderIP)
{
	// (Which of this join's requests it answers does not matter: a host whose accept comes late, after a
	// refusal counted twice moved this client on to the next pair, has still let it in.)
	// The game's name says which of the host's games: one it has since closed, asked for by a join that was
	// given up, has another (batch 53c). Every host writes the name into its announcement, by which this
	// client knows the game, and into its accept from the same string.
	if (s_requested && senderIP == s_request.GameToJoin.gameIP && accept->GameJoined.gameIP == s_request.GameToJoin.gameIP
		&& isRequestedGame(accept->GameJoined.gameName))
		return TRUE;
	DEBUG_LOG(("nativeLANJoinAnswered - an accept from %08X of the game '%ls' of %08X, this join asked %08X for '%ls': ignored",
		senderIP, LANWireString::read(accept->GameJoined.gameName).str(), accept->GameJoined.gameIP, s_request.GameToJoin.gameIP,
		LANWireString::read(s_requestGame).str()));
	return FALSE;
}

Int nativeLANJoinTimedOut()
{
	const Bool refused = s_requested && s_allRefused;
	s_requested = FALSE;
	s_allRefused = FALSE;
	return refused ? Int(LANAPIInterface::RET_CRC_MISMATCH) : Int(LANAPIInterface::RET_TIMEOUT);
}

LANMessage *nativeLANRetryMessage()
{
	return &s_request;
}

UnsignedInt nativeLANRetryAddress()
{
	return s_requestAddress;
}

void nativeLANJoined(const LANMessage *accept, LANGameInfo *game)
{
	s_requested = FALSE;
	s_allRefused = FALSE;
	useGame(game);
	Marker marker;
	if (readMarker(accept, MARKER_REPLY, marker))
		return;		// (a native host: it tells the game of another native build itself)
	// A Windows host (or a native one before batch 52b): it cannot tell; this client tells the game it is native.
	DEBUG_LOG(("nativeLANJoined - the host is not a native build: telling the game"));
	s_selfBuild = NATIVE_BUILD + OUR_PLATFORM;
}

void nativeLANBuildUpdate(LANAPI *lan)
{
	++s_cycle;
	LANGameInfo *game = lan->GetMyGame();
	if (game == nullptr || game->isGameInProgress())
	{
		if (s_game != nullptr)
			forgetGame(nullptr);
		return;
	}
	useGame(game);
	// Who left takes what was told of them along; someone new in a slot is a join: the game is told again a
	// moment later (the joiner too) who runs another build.
	Bool joined = FALSE;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		const Bool human = game->getLANSlot(slot)->isHuman();
		SlotBuild &entry = s_slots[slot];
		if (entry.build != NONE && !(human && game->getIP(slot) == entry.ip && sameName(entry.name, game->getPlayerName(slot))))
			entry.build = NONE;
		const UnsignedInt ip = human ? game->getIP(slot) : 0;
		const UnsignedInt name = human ? nameCRC(game->getPlayerName(slot)) : 0;
		if (human && (ip != s_seenIP[slot] || name != s_seenName[slot]))
			joined = TRUE;
		s_seenIP[slot] = ip;
		s_seenName[slot] = name;
	}
	const UnsignedInt now = timeGetTime();
	if (joined)
	{
		s_tellDue = TRUE;
		s_tellAt = now + WARNING_DELAY_MS;
	}
	if (!s_tellDue || Int(now - s_tellAt) < 0)
		return;
	s_tellDue = FALSE;
	const Int self = s_selfBuild != NONE && game->isInGame() ? game->getLocalSlotNum() : -1;
	for (Int slot = 0; slot < MAX_SLOTS; ++slot)
	{
		if (slot == self)
			tell(lan, game->getPlayerName(slot), s_selfBuild);
		else if (s_slots[slot].build != NONE)
			tell(lan, game->getPlayerName(slot), s_slots[slot].build);
	}
}

#endif // _WIN32
