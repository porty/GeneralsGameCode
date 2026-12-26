// LAN games between a native client and Windows builds of the same game
// version (GameNetwork/NativeLANBuild.h, batch 52).
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#ifndef _WIN32

#include "GameNetwork/NativeLANBuild.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "GameClient/GameText.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANGameInfo.h"

#include <cstddef>
#include <cstring>

namespace
{

// The retail executables' own file CRCs (GlobalData::generateExeCRC's
// GENERALS_108_* and GENERALSMD_104_*, which only a VC6 build compiles) and
// the version number they add: Generals 1.08 says 1.7, and so does the VC6
// build (Generals/CMakeLists.txt; every other build says 1.8); Zero Hour 1.04
// says 1.4. Retail recordings hold the CD's result (GeneralsReplays: Zero
// Hour's 1.04 replays 0xDA2B4B18, Generals' 1.08 replays 0xFCD27C0E, with the
// Steam install's scripts), and the VC6 build sent Zero Hour's in batch 49
// (Data/lan_vc6_packets.json).
#if RTS_ZEROHOUR
const UnsignedInt WINDOWS_FILE_CRC[NATIVE_LAN_WINDOWS_COUNT] = { 0x3b6fb2cfu, 0xf6a4221bu, 0xc4181eb9u };
const UnsignedInt WINDOWS_VERSION = 1 << 16 | 4;
#else
const UnsignedInt WINDOWS_FILE_CRC[NATIVE_LAN_WINDOWS_COUNT] = { 0x93d1eab4u, 0x8d6e4dd7u, 0xb07fbd50u };
const UnsignedInt WINDOWS_VERSION = 1 << 16 | 7;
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

// ---- the marker
const char MARKER_MAGIC[6] = { 'R', 'T', 'S', 'N', 'A', 'T' };
const UnsignedByte MARKER_VERSION = 1;
enum { PLATFORM_LINUX = 1, PLATFORM_MACOS = 2, PLATFORM_OTHER = 3 };
#if defined(__APPLE__)
const UnsignedByte OUR_PLATFORM = PLATFORM_MACOS;
#elif defined(__linux__)
const UnsignedByte OUR_PLATFORM = PLATFORM_LINUX;
#else
const UnsignedByte OUR_PLATFORM = PLATFORM_OTHER;
#endif

// magic 6, version 1, platform 1, Windows-equivalent CRC 4, executable CRC 4, check 4 (little-endian)
const size_t MARKER_SIZE = 20;
const size_t MARKER_AT = offsetof(LANMessage, GameInfo.options) + 360;
static_assert(MARKER_AT >= offsetof(LANMessage, GameToJoin) + sizeof(LANMessage::GameToJoin)
	&& MARKER_AT >= offsetof(LANMessage, GameJoined) + sizeof(LANMessage::GameJoined)
	&& MARKER_AT >= offsetof(LANMessage, GameNotJoined) + sizeof(LANMessage::GameNotJoined),
	"the marker is past the join messages' fields");
static_assert(MARKER_AT + MARKER_SIZE <= offsetof(LANMessage, GameInfo.isDirectConnect), "the marker is within the message");

struct Marker
{
	UnsignedByte platform;
	UnsignedInt windowsCRC;
	UnsignedInt exeCRC;
};

void putWord(UnsignedByte *at, UnsignedInt value)
{
	for (Int i = 0; i < 4; ++i)
		at[i] = UnsignedByte(value >> (8 * i));
}

UnsignedInt getWord(const UnsignedByte *at)
{
	return UnsignedInt(at[0]) | UnsignedInt(at[1]) << 8 | UnsignedInt(at[2]) << 16 | UnsignedInt(at[3]) << 24;
}

Bool readMarker(const LANMessage *msg, Marker &marker)
{
	const UnsignedByte *at = reinterpret_cast<const UnsignedByte *>(msg) + MARKER_AT;
	if (memcmp(at, MARKER_MAGIC, sizeof(MARKER_MAGIC)) != 0 || at[6] != MARKER_VERSION || getWord(at + 16) != addCRC(0, at, 16))
		return FALSE;
	marker.platform = at[7];
	marker.windowsCRC = getWord(at + 8);
	marker.exeCRC = getWord(at + 12);
	return TRUE;
}

// ---- the warnings, sent a moment after the join (when the joiner shows the game's screen)
const UnsignedInt WARNING_DELAY_MS = 2000;
// (No engine string is kept in a static: one could outlive the memory manager.)
const Int NATIVE_BUILD = 100;	///< a build: a NativeLANWindowsBuild, or NATIVE_BUILD + a platform
struct Warning
{
	UnsignedInt ip;			///< whose build it is
	Int build;
	UnsignedInt due;
};
Warning s_warnings[MAX_SLOTS];
Int s_warningCount = 0;

void warnLater(UnsignedInt ip, Int build)
{
	Int i = 0;
	while (i < s_warningCount && s_warnings[i].ip != ip)
		++i;
	if (i == ARRAY_SIZE(s_warnings))
		return;
	if (i == s_warningCount)
		++s_warningCount;
	s_warnings[i].ip = ip;
	s_warnings[i].build = build;
	s_warnings[i].due = timeGetTime() + WARNING_DELAY_MS;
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
	case NATIVE_LAN_WINDOWS_STEAM: return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildWindowsSteam", L"Windows, Steam");
	case NATIVE_LAN_WINDOWS_EAAPP: return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildWindowsEAApp", L"Windows, EA app");
	default: return TheGameText->FETCH_OR_SUBSTITUTE("LAN:BuildWindows", L"Windows");
	}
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

// ---- the guest's join, asked again as a Windows build
LANMessage s_request;
UnsignedInt s_requestAddress = 0;
Bool s_requested = FALSE;
Int s_nextWindowsBuild = 0;

} // namespace

UnsignedInt nativeLANWindowsExeCRC(Int build)
{
	static UnsignedInt s_crc[NATIVE_LAN_WINDOWS_COUNT];
	static Bool s_known = FALSE;
	if (!s_known && TheFileSystem != nullptr)
	{
		// As generateExeCRC: the file's CRC, then the version, then the scripts.
		UnsignedByte version[4];
		putWord(version, WINDOWS_VERSION);
		for (Int i = 0; i < NATIVE_LAN_WINDOWS_COUNT; ++i)
		{
			UnsignedInt crc = addCRC(WINDOWS_FILE_CRC[i], version, sizeof(version));
			crc = addFileCRC(crc, "Data\\Scripts\\SkirmishScripts.scb");
			crc = addFileCRC(crc, "Data\\Scripts\\MultiplayerScripts.scb");
			s_crc[i] = crc;
		}
		s_known = TRUE;
		DEBUG_LOG(("nativeLANWindowsExeCRC - Windows builds of this version: CD %08X, Steam %08X, EA app %08X",
			s_crc[NATIVE_LAN_WINDOWS_CD], s_crc[NATIVE_LAN_WINDOWS_STEAM], s_crc[NATIVE_LAN_WINDOWS_EAAPP]));
	}
	return build >= 0 && build < NATIVE_LAN_WINDOWS_COUNT ? s_crc[build] : 0;
}

void nativeLANMark(LANMessage *msg)
{
	UnsignedByte *at = reinterpret_cast<UnsignedByte *>(msg) + MARKER_AT;
	memcpy(at, MARKER_MAGIC, sizeof(MARKER_MAGIC));
	at[6] = MARKER_VERSION;
	at[7] = OUR_PLATFORM;
	putWord(at + 8, nativeLANWindowsExeCRC(NATIVE_LAN_WINDOWS_CD));
	putWord(at + 12, TheGlobalData->m_exeCRC);
	putWord(at + 16, addCRC(0, at, 16));
}

Bool nativeLANJoinAccepted(const LANMessage *msg, UnsignedInt senderIP)
{
	const UnsignedInt exe = msg->GameToJoin.exeCRC;
	if (msg->GameToJoin.iniCRC != TheGlobalData->m_iniCRC)
	{
		DEBUG_LOG(("nativeLANJoinAccepted - refused: other game data (INI CRC %08X, ours %08X)", msg->GameToJoin.iniCRC, TheGlobalData->m_iniCRC));
		return FALSE;
	}
	if (exe == TheGlobalData->m_exeCRC)
		return TRUE;
	Marker marker;
	if (readMarker(msg, marker))
	{
		// Another native build: of this version and these scripts if it would say the same as a Windows build.
		if (marker.windowsCRC != nativeLANWindowsExeCRC(NATIVE_LAN_WINDOWS_CD))
		{
			DEBUG_LOG(("nativeLANJoinAccepted - refused: a native build of another version or scripts (%08X, ours %08X)",
				marker.windowsCRC, nativeLANWindowsExeCRC(NATIVE_LAN_WINDOWS_CD)));
			return FALSE;
		}
		DEBUG_LOG(("nativeLANJoinAccepted - another native build (executable %08X, ours %08X), with a warning", exe, TheGlobalData->m_exeCRC));
		warnLater(senderIP, NATIVE_BUILD + marker.platform);
		return TRUE;
	}
	const Int build = windowsBuildOf(exe);
	if (build < 0)
	{
		DEBUG_LOG(("nativeLANJoinAccepted - refused: an unknown executable (%08X, ours %08X)", exe, TheGlobalData->m_exeCRC));
		return FALSE;
	}
	DEBUG_LOG(("nativeLANJoinAccepted - a Windows build (%d, executable %08X), with a warning", build, exe));
	warnLater(senderIP, build);
	return TRUE;
}

void nativeLANJoinRequested(const LANMessage *msg, UnsignedInt ip)
{
	s_request = *msg;
	s_requestAddress = ip;
	s_requested = TRUE;
	s_nextWindowsBuild = 0;
}

Bool nativeLANJoinRetry(const LANMessage *deny, UnsignedInt senderIP)
{
	Marker marker;
	if (!s_requested || deny->GameNotJoined.reason != LANAPIInterface::RET_CRC_MISMATCH
		|| senderIP != s_request.GameToJoin.gameIP || readMarker(deny, marker))
	{
		// (A native host's refusal is final: another version, scripts or game data.)
		s_requested = FALSE;
		return FALSE;
	}
	if (s_nextWindowsBuild >= NATIVE_LAN_WINDOWS_COUNT)
	{
		s_requested = FALSE;
		return FALSE;
	}
	const Int build = s_nextWindowsBuild++;
	s_request.GameToJoin.exeCRC = nativeLANWindowsExeCRC(build);
	nativeLANMark(&s_request);
	DEBUG_LOG(("nativeLANJoinRetry - the host refused our executable CRC: asking as a Windows build (%d, %08X)", build, s_request.GameToJoin.exeCRC));
	return TRUE;
}

LANMessage *nativeLANRetryMessage()
{
	return &s_request;
}

UnsignedInt nativeLANRetryAddress()
{
	return s_requestAddress;
}

void nativeLANJoined(const LANMessage *accept, UnsignedInt localIP)
{
	s_requested = FALSE;
	Marker marker;
	if (readMarker(accept, marker))
		return;		// (a native host: it tells the game of another native build itself)
	// A Windows host (or a native one before batch 52): it cannot tell; this client tells the game it is native.
	DEBUG_LOG(("nativeLANJoined - the host is not a native build: telling the game"));
	warnLater(localIP, NATIVE_BUILD + OUR_PLATFORM);
}

void nativeLANBuildUpdate(LANAPI *lan)
{
	if (s_warningCount == 0)
		return;
	LANGameInfo *game = lan->GetMyGame();
	if (game == nullptr || game->isGameInProgress())
	{
		s_warningCount = 0;
		return;
	}
	const UnsignedInt now = timeGetTime();
	Int kept = 0;
	for (Int i = 0; i < s_warningCount; ++i)
	{
		Warning &warning = s_warnings[i];
		if (Int(now - warning.due) < 0)
		{
			s_warnings[kept++] = warning;
			continue;
		}
		for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		{
			if (game->getLANSlot(slot)->isHuman() && game->getIP(slot) == warning.ip)
			{
				const UnicodeString text = TheGameText->FETCH_OR_SUBSTITUTE_FORMAT("LAN:DifferentBuildWarning",
					L"%s is running a different build (%s); the game may go out of sync.",
					game->getPlayerName(slot).str(), buildName(warning.build).str());
				lan->RequestChat(text, LANAPIInterface::LANCHAT_SYSTEM);
				break;
			}
		}
	}
	s_warningCount = kept;
}

#endif // _WIN32
