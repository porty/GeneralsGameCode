// Save and load in the native engines (batch 46); see save_load.h.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "save_load.h"

#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/RandomValue.h"
#include "Common/XferSave.h"
#include "Common/XferCRC.h"
#include "GameLogic/AI.h"
#include "GameLogic/Object.h"
#include "Common/ThingTemplate.h"
#include "GameClient/CampaignManager.h"
#include "GameLogic/ScriptEngine.h"
#include "Common/GameStateMap.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/Team.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/TerrainVisual.h"
#include "GameClient/View.h"
#include "GameLogic/GhostObject.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/GameLogic.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cxxabi.h>
#include <typeinfo>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>
#if defined(__APPLE__)
#include <mach/mach.h>
#endif

Snapshot *rtsNativeSaveState();	// Common/System/SaveGame/NativeSaveState.cpp
Snapshot *rtsNativeSaveMarker();	// the same (batch 51d)
Bool rtsNativeLastLoadHadBlock();	// the same: whether the last load's file had the native block
void rtsNativeSetWindowsLayoutSave(Bool on);	// a save without the side channel (batch 51e)
const char *rtsNativeLastLoadBlockNote();	// the same: why the last load skipped the file's native block, or null
const char *rtsNativeLastLoadProblems();	// the same: what the last load's restore could not put back, or null
void rtsNativeSideBegin(Xfer *xfer, Int which);

namespace saveload
{

namespace
{

typedef std::vector<std::pair<UnsignedInt, UnsignedInt>> CrcList;	///< (logic frames done, CRC after them)

const int kUpdatesPerFrameLimit = 2000;	///< GameEngine::update calls without a logic frame before giving up

/// RTS_SAVELOAD_TRACE=1: every save the check makes is written a second
/// time through a tracing XferSave, which also writes RUN_DIR/<leaf>.trace: a
/// line per value (the snapshots it is in, an object's ID and template among
/// them, and its bytes), to diff two saves field by field; and the logic CRC's
/// inputs before the save and after each load the same way (RUN_DIR/crc-*.trace;
/// GameLogic::getCRC's order). Tools for finding what a load does not restore.
template <class Base>
class Trace : public Base
{
public:
	explicit Trace(FILE *trace) : m_trace(trace) {}
	virtual void xferSnapshot(Snapshot *snapshot) override
	{
		int status = 0;
		char *name = abi::__cxa_demangle(typeid(*snapshot).name(), nullptr, nullptr, &status);
		std::string label = status == 0 && name ? name : typeid(*snapshot).name();
		std::free(name);
		if (const Object *obj = dynamic_cast<const Object *>(snapshot))
			label += "[" + std::to_string(obj->getID()) + " " + obj->getTemplate()->getName().str() + "]";
		const std::string::size_type colons = label.rfind("::");
		if (colons != std::string::npos && label.find('[') > colons)
			label.erase(0, colons + 2);
		m_path.push_back(label);
		Base::xferSnapshot(snapshot);
		m_path.pop_back();
	}
	void note(const char *text)
	{
		if (m_trace)
			std::fprintf(m_trace, "== %s\n", text);
	}
	std::string pathString() const
	{
		std::string path;
		for (const std::string &p : m_path)
			path += (path.empty() ? "" : "/") + p;
		return path;
	}
protected:
	virtual void xferImplementation(void *data, Int dataSize) override
	{
		if (m_trace == nullptr)
		{
			Base::xferImplementation(data, dataSize);
			return;
		}
		const std::string path = pathString();
		std::fprintf(m_trace, "%s:", path.empty() ? "-" : path.c_str());
		const unsigned char *b = static_cast<const unsigned char *>(data);
		const Int shown = dataSize > 64 ? 64 : dataSize;
		for (Int i = 0; i < shown; ++i)
			std::fprintf(m_trace, " %02x", b[i]);
		if (dataSize > shown)
		{
			UnsignedInt h = 2166136261u;
			for (Int i = 0; i < dataSize; ++i)
				h = (h ^ b[i]) * 16777619u;
			std::fprintf(m_trace, " ... (%d bytes, fnv %08x)", dataSize, h);
		}
		std::fprintf(m_trace, "\n");
		Base::xferImplementation(data, dataSize);
	}
private:
	FILE *m_trace;	///< null: no trace written
	std::vector<std::string> m_path;
};

/// A value a save holds: the snapshots it is in (Trace's path) and its place in
/// the file. The paths are kept once each (batch 51d: a save of millions of
/// values, as batch 51c's 251 MB saves were, is mapped in 24 bytes a value).
struct Field
{
	const std::string *p = nullptr;
	long offset = 0;
	Int size = 0;
	const std::string &path() const { return *p; }
};
typedef std::vector<Field> FieldMap;

/// A save written through Trace that also notes each value's place.
class MappedSave : public Trace<XferSave>
{
public:
	MappedSave(FILE *trace, FieldMap *map) : Trace<XferSave>(trace), m_map(map) {}
protected:
	virtual void xferImplementation(void *data, Int dataSize) override
	{
		static std::set<std::string> s_paths;
		Field f;
		f.p = &*s_paths.insert(pathString()).first;
		f.offset = std::ftell(m_fileFP);
		f.size = dataSize;
		m_map->push_back(f);
		Trace<XferSave>::xferImplementation(data, dataSize);
	}
private:
	FieldMap *m_map;
};

bool tracing()
{
	const char *on = std::getenv("RTS_SAVELOAD_TRACE");
	return on != nullptr && std::strcmp(on, "1") == 0 && std::getenv("RTS_HEADLESS_RUN_DIR") != nullptr;
}

/// GameLogic::getCRC's inputs (CRC_RECALC outside an update) into RUN_DIR/crc-NAME.trace.
void traceCrc(const char *name)
{
	if (!tracing())
		return;
	const std::string path = std::string(std::getenv("RTS_HEADLESS_RUN_DIR")) + "/crc-" + name + ".trace";
	FILE *trace = std::fopen(path.c_str(), "w");
	if (trace == nullptr)
		return;
	Trace<XferCRC> xfer(trace);
	xfer.open(AsciiString("lightCRC"));
	AsciiString marker = "MARKER:Objects";
	xfer.xferAsciiString(&marker);
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		xfer.xferSnapshot(obj);
	UnsignedInt seed = GetGameLogicRandomSeedCRC();
	xfer.note("seed");
	xfer.xferUnsignedInt(&seed);
	marker = "MARKER:ThePartitionManager";
	xfer.xferAsciiString(&marker);
	xfer.xferSnapshot(ThePartitionManager);
	marker = "MARKER:ThePlayerList";
	xfer.xferAsciiString(&marker);
	xfer.xferSnapshot(ThePlayerList);
	marker = "MARKER:TheAI";
	xfer.xferAsciiString(&marker);
	xfer.xferSnapshot(TheAI);
	std::fprintf(trace, "== crc %08X (getCRC: %08X)\n", xfer.getCRC(), TheGameLogic->getCRC(CRC_RECALC));
	xfer.close();
	std::fclose(trace);
}

/// The save LEAF again, through MappedSave: its values' places into MAP (when
/// not null; the copy is written to the save folder as LEAF.mapped, and its
/// path returned), and with RTS_SAVELOAD_TRACE the trace (RUN_DIR/LEAF.trace,
/// the copy RUN_DIR/LEAF.traced). Empty when nothing was written.
std::string traceSave(const AsciiString &leaf, FieldMap *map)
{
	FieldMap unused;
	if (!tracing() && map == nullptr)
		return std::string();
	std::string base, copy;
	FILE *trace = nullptr;
	if (tracing())
	{
		base = std::string(std::getenv("RTS_HEADLESS_RUN_DIR")) + "/" + leaf.str();
		trace = std::fopen((base + ".trace").c_str(), "w");
		if (trace == nullptr)
			return std::string();
		copy = base + ".traced";
	}
	else
	{
		AsciiString mapped = leaf;
		mapped.concat(".mapped");
		copy = TheGameState->getFilePathInSaveDirectory(mapped).str();
	}
	// GameState::xferSaveData's blocks (GameState::init's list, without those
	// whose xfer is disabled), as saveGame writes them; friend_xferSaveDataForCRC
	// would clear the save info (the pristine map's name among it) first.
	const std::pair<const char *, Snapshot *> blocks[] = {
		{ "CHUNK_GameState", TheGameState }, { "CHUNK_NativeSave", rtsNativeSaveMarker() }, { "CHUNK_Campaign", TheCampaignManager }, { "CHUNK_GameStateMap", TheGameStateMap },
		{ "CHUNK_TerrainLogic", TheTerrainLogic }, { "CHUNK_TeamFactory", TheTeamFactory }, { "CHUNK_Players", ThePlayerList },
		{ "CHUNK_GameLogic", TheGameLogic }, { "CHUNK_Radar", TheRadar }, { "CHUNK_ScriptEngine", TheScriptEngine },
		{ "CHUNK_SidesList", TheSidesList }, { "CHUNK_TacticalView", TheTacticalView }, { "CHUNK_GameClient", TheGameClient },
		{ "CHUNK_InGameUI", TheInGameUI }, { "CHUNK_Partition", ThePartitionManager }, { "CHUNK_ParticleSystem", TheParticleSystemManager },
		{ "CHUNK_TerrainVisual", TheTerrainVisual }, { "CHUNK_GhostObject", TheGhostObjectManager },
		{ "CHUNK_NativeLogicState", rtsNativeSaveState() } };
	MappedSave xfer(trace, map ? map : &unused);
	xfer.open(AsciiString(copy.c_str()));
	rtsNativeSideBegin(&xfer, SNAPSHOT_SAVELOAD);	// as GameState::xferSaveData (NativeShadow)
	for (const auto &b : blocks)
	{
		if (b.second == nullptr || !b.second->isXferEnabled())
			continue;
		AsciiString name(b.first);
		xfer.note(b.first);
		xfer.xferAsciiString(&name);
		xfer.beginBlock();
		xfer.xferSnapshot(b.second);
		xfer.endBlock();
	}
	AsciiString eof("SG_EOF");
	xfer.xferAsciiString(&eof);
	xfer.close();
	if (trace)
	{
		std::fclose(trace);
		std::printf("saveload: traced %s into %s.trace\n", leaf.str(), base.c_str());
	}
	return copy;
}

/// Runs GameEngine::update until the game has done FRAME logic frames. With
/// CRCS, the logic CRC after every logic frame (CRC_RECALC: the objects only
/// read, as the recorder's checks do). False when the game ends first or the
/// logic stops advancing.
bool advanceTo(UnsignedInt frame, CrcList *crcs, const char *what)
{
	int idle = 0;
	while (!(TheGameLogic->isInGame() && TheGameLogic->getFrame() >= frame))
	{
		const Bool wasInGame = TheGameLogic->isInGame();
		const UnsignedInt before = TheGameLogic->getFrame();
		TheGameEngine->update();
		if (wasInGame && !TheGameLogic->isInGame())
		{
			std::printf("saveload: FAIL: %s: the game ended at logic frame %u, before frame %u\n", what, before, frame);
			return false;
		}
		const UnsignedInt now = TheGameLogic->getFrame();
		if (TheGameLogic->isInGame() && now != before)
		{
			if (now != before + 1 && wasInGame)
				std::printf("saveload: note: %s: logic frame %u -> %u in one update\n", what, before, now);
			if (crcs)
				crcs->emplace_back(now, TheGameLogic->getCRC(CRC_RECALC));
			idle = 0;
			// RTS_SAVELOAD_TRACE_AT=N (with RTS_SAVELOAD_TRACE): the CRC's
			// inputs after frame N, in each run that reaches it (crc-atN-K).
			const char *at = std::getenv("RTS_SAVELOAD_TRACE_AT");
			if (at && std::strtoul(at, nullptr, 10) == now)
			{
				static int traced = 0;
				char name[64];
				std::snprintf(name, sizeof(name), "at%u-%d", now, ++traced);
				traceCrc(name);
			}
		}
		else if (++idle > kUpdatesPerFrameLimit)
		{
			std::printf("saveload: FAIL: %s: no logic frame in %d updates (frame %u, in game %d)\n", what, idle, now,
				int(TheGameLogic->isInGame()));
			return false;
		}
	}
	if (TheGameLogic->getFrame() != frame)
	{
		std::printf("saveload: FAIL: %s: at logic frame %u, not %u\n", what, TheGameLogic->getFrame(), frame);
		return false;
	}
	return true;
}

/// The --saveload-script actions and the next one due in the game now run.
std::vector<ScriptAction> s_actions;
size_t s_nextAction = 0;

/// The game now run starts at FRAME (a load's, or the start) with MADE
/// objects of the script: its actions from FRAME on are due again.
void scriptFrom(UnsignedInt frame, size_t made)
{
	s_nextAction = 0;
	while (s_nextAction < s_actions.size() && s_actions[s_nextAction].frame < frame)
		++s_nextAction;
	scriptForgetMadeAfter(made);
}

/// advanceTo with the script's actions run on the way: each once its frame is
/// done; those at FRAME itself wait for the next call (after a save there).
bool advanceScripted(UnsignedInt frame, CrcList *crcs, const char *what)
{
	for (;;)
	{
		while (s_nextAction < s_actions.size() && s_actions[s_nextAction].frame <= TheGameLogic->getFrame() && TheGameLogic->getFrame() < frame
			&& TheGameLogic->isInGame())
		{
			if (!runScriptAction(s_actions[s_nextAction++]))
				return false;
		}
		if (TheGameLogic->isInGame() && TheGameLogic->getFrame() >= frame)
			return advanceTo(frame, crcs, what);
		UnsignedInt stop = frame;
		if (s_nextAction < s_actions.size() && s_actions[s_nextAction].frame < stop)
			stop = s_actions[s_nextAction].frame;
		if (!advanceTo(stop, crcs, what))
			return false;
	}
}

/// The bytes of a file in the save folder (a leaf name) or at a path.
bool readFile(const AsciiString &path, std::vector<unsigned char> &bytes)
{
	std::ifstream in(path.str(), std::ios::binary);
	if (!in)
		return false;
	bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	return true;
}

struct Block
{
	std::string token;
	size_t offset = 0;	///< of the data, after the size
	size_t size = 0;
};

/// A save file's top-level blocks (GameState::xferSaveData: an AsciiString
/// token, a 1-byte length and its characters; a 4-byte little-endian size;
/// the data), up to the end-of-file token. False when malformed.
bool parseBlocks(const std::vector<unsigned char> &bytes, std::vector<Block> &blocks, std::string &why)
{
	size_t at = 0;
	while (true)
	{
		if (at >= bytes.size())
		{
			why = "no end-of-file token";
			return false;
		}
		const size_t len = bytes[at++];
		if (at + len > bytes.size())
		{
			why = "a token past the end";
			return false;
		}
		Block b;
		b.token.assign(reinterpret_cast<const char *>(&bytes[at]), len);
		at += len;
		if (b.token == "SG_EOF")
			return at == bytes.size() ? true : (why = "bytes after the end-of-file token", false);
		if (at + 4 > bytes.size())
		{
			why = "a block size past the end";
			return false;
		}
		const UnsignedInt size = UnsignedInt(bytes[at]) | UnsignedInt(bytes[at + 1]) << 8 | UnsignedInt(bytes[at + 2]) << 16 |
			UnsignedInt(bytes[at + 3]) << 24;
		at += 4;
		if (size > bytes.size() - at)
		{
			why = "block " + b.token + "'s size past the end";
			return false;
		}
		b.offset = at;
		b.size = size;
		at += size;
		blocks.push_back(b);
	}
}

/// CHUNK_GameState's save date (GameState::xfer: version 2, the file type,
/// the mission map name, then eight UnsignedShorts) is the time of the save:
/// its offset in the block, or 0 when the block is not that layout.
size_t saveDateOffset(const std::vector<unsigned char> &bytes, const Block &b)
{
	if (b.size < 1 + 4 + 1 || bytes[b.offset] != 2)
		return 0;
	const size_t at = b.offset + 1 + 4 + 1 + bytes[b.offset + 5];
	return at + 16 <= b.offset + b.size ? at - b.offset : 0;
}

/// The differences a load makes by design, in the client's state only: why
/// the value FIELDS[I] of the second save (B) differs from the first's (A, at
/// the same place in its block, which is as long), or null when unexplained.
///  - SwayClientUpdate::loadPostProcess draws each swaying drawable's sway
///    again (GameClientRandomValue: the angle limit, speed and lean);
///  - ScriptEngine::xfer starts a fade in from black when a load finds no fade
///    running: m_fade (FADE_NONE in A) and the seven values after it become
///    FADE_MULTIPLY, 1, 0, 0, frame 0, 0, 0, 33 frames;
///  - a campaign mission's map name (GameState) comes back lowercased (the
///    load's map path; Windows builds do the same);
///  - Drawable::xfer's load of a retail-format save (version 7) sets
///    m_prevTintStatus to 0, so that the tint is applied again: 0 in B, after
///    the tint status A and B share; in A the tint status too once the tint
///    is applied, else the one before (a tint ended in the saved frame).
///    Recognised by the sizes of the values after it (fade mode, fade time
///    and duration, a flag);
///  - Drawable::xfer's load sets m_stealthLook to STEALTHLOOK_NONE (the next
///    stealth update sets it again): recognised by the sizes of the values
///    after it (flash count and color, two flags, an opacity, a flag, the
///    48-byte instance matrix);
///  - PhysicsBehavior::m_velMag (its xfer's last value) is a cache of the
///    speed, -1 (INVALID_VEL_MAG) until getVelocityMagnitude computes it from
///    m_vel (the twelfth value before it, three floats). The load's
///    GameClient::xfer binds each object's drawable, and a wheeled one's
///    physics transform asks for the speed (Drawable::calcPhysicsXformWheels):
///    a disguised bomb truck, whose disguise's drawable (a tank's) had not
///    asked since its last move, comes back with its own wheeled drawable
///    until its first update puts the disguise back (batch 46d). Explained
///    when A holds -1 and B the speed of the velocity B saved.
const char *explained(const std::vector<unsigned char> &a, long aDelta, const std::vector<unsigned char> &b, const FieldMap &fields, size_t i)
{
	const Field &f = fields[i];
	if (f.path() == "GameState")
	{
		bool caseOnly = f.offset - aDelta >= 0 && size_t(f.offset - aDelta + f.size) <= a.size();
		for (Int k = 0; k < f.size && caseOnly; ++k)
			caseOnly = std::tolower(a[f.offset - aDelta + k]) == std::tolower(b[f.offset + k]);
		return caseOnly ? "the mission map's name lowercased (the load's map path, as on Windows)" : nullptr;
	}
	const std::string::size_type slash = f.path().rfind('/');
	if (f.path().compare(slash == std::string::npos ? 0 : slash + 1, std::string::npos, "SwayClientUpdate") == 0)
		return "the sway drawn again (SwayClientUpdate::loadPostProcess)";
	if (f.path() == "GameClient/Drawable" && f.size == 4 && i > 0 && fields[i - 1].path() == f.path() && fields[i - 1].size == 4)
	{
		const long at = f.offset - aDelta, tintAt = fields[i - 1].offset - aDelta;
		static const unsigned char zero[4] = { 0, 0, 0, 0 };
		static const int after[4] = { 4, 4, 4, 1 };
		bool match = i + 4 < fields.size();
		for (int k = 0; k < 4 && match; ++k)
			match = fields[i + 1 + k].path() == f.path() && fields[i + 1 + k].size == after[k];
		if (match && at >= 0 && tintAt >= 0 && size_t(at) + 4 <= a.size() && std::memcmp(&b[f.offset], zero, 4) == 0
			&& std::memcmp(&a[tintAt], &b[fields[i - 1].offset], 4) == 0)
			return "the previous tint status cleared (Drawable::xfer, so that the tint is applied again)";
	}
	if (f.path() == "GameClient/Drawable" && f.size == 4 && i + 7 < fields.size())
	{
		static const int after[7] = { 4, 4, 1, 1, 4, 1, 48 };
		bool match = true;
		for (int k = 0; k < 7 && match; ++k)
			match = fields[i + 1 + k].path() == f.path() && fields[i + 1 + k].size == after[k];
		static const unsigned char zero[4] = { 0, 0, 0, 0 };
		if (match && std::memcmp(&b[f.offset], zero, 4) == 0)
			return "the stealth look cleared (Drawable::xfer; the next stealth update sets it)";
	}
	if (f.path().size() >= 15 && f.path().compare(f.path().size() - 15, 15, "PhysicsBehavior") == 0 && f.size == 4 && i >= 12 &&
		(i + 1 == fields.size() || fields[i + 1].path() != f.path()))
	{
		const long at = f.offset - aDelta;
		float was = 0, now = 0, v[3] = { 0, 0, 0 };
		bool match = at >= 0 && size_t(at) + 4 <= a.size();
		for (int k = 0; k < 3 && match; ++k)
			match = fields[i - 12 + k].path() == f.path() && fields[i - 12 + k].size == 4;
		if (match)
		{
			std::memcpy(&was, &a[at], 4);
			std::memcpy(&now, &b[f.offset], 4);
			for (int k = 0; k < 3; ++k)
				std::memcpy(&v[k], &b[fields[i - 12 + k].offset], 4);
			const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
			if (was == -1.0f && now >= 0.0f && std::fabs(now - speed) <= 1e-5f * std::max(1.0f, speed))
				return "a cached speed computed as the load bound a wheeled drawable (PhysicsBehavior::m_velMag, Drawable::calcPhysicsXformWheels)";
		}
	}
	static const unsigned char fadeIn[8][4] = { { 4, 0, 0, 0 }, { 0, 0, 0x80, 0x3f }, { 0 }, { 0 }, { 0 }, { 0 }, { 0 }, { 33, 0, 0, 0 } };
	if (f.path() != "ScriptEngine")
		return nullptr;
	for (size_t j = i >= 7 ? i - 7 : 0; j <= i && j + 8 <= fields.size(); ++j)
	{
		bool match = true;
		for (size_t k = 0; k < 8 && match; ++k)
		{
			const Field &g = fields[j + k];
			match = g.path() == "ScriptEngine" && g.size == 4 && std::memcmp(&b[g.offset], fadeIn[k], 4) == 0;
		}
		const long at = fields[j].offset - aDelta;
		if (match && at >= 0 && size_t(at) + 4 <= a.size() && a[at] == 0 && a[at + 1] == 0 && a[at + 2] == 0 && a[at + 3] == 0)
			return "the fade in from black a load starts (ScriptEngine::xfer)";
	}
	return nullptr;
}

/// The version of the native block of the save file PATH (0: none, or the
/// file cannot be read).
int nativeBlockVersion(const AsciiString &path)
{
	std::vector<unsigned char> bytes;
	std::vector<Block> blocks;
	std::string why;
	if (!readFile(path, bytes) || !parseBlocks(bytes, blocks, why))
		return 0;
	for (const Block &block : blocks)
		if (block.token == "CHUNK_NativeLogicState" && block.size > 0)
			return bytes[block.offset];
	return 0;
}

/// Compares two save files block by block (the save date excepted). Returns
/// the number of differing or missing blocks; prints each. The native block
/// ends in the checksum of the file before it, which the date is in, and its
/// own checksum over that: left out too (the load checks both). With MAPB (the
/// second save's values, from MappedSave), a block of the same length whose
/// differences are all explained() is not counted; the first unexplained
/// value is named. With CHECK false the differences are only reported (no
/// "FAIL" line): a Windows-layout save's round trip.
int compareSaves(const AsciiString &a, const AsciiString &b, const char *what, const FieldMap *mapB = nullptr, bool check = true)
{
	const char *const fail = check ? "FAIL: " : "";
	std::vector<unsigned char> x, y;
	if (!readFile(a, x) || !readFile(b, y))
	{
		std::printf("saveload: FAIL: %s: cannot read %s or %s\n", what, a.str(), b.str());
		return 1;
	}
	std::vector<Block> bx, by;
	std::string why;
	if (!parseBlocks(x, bx, why) || !parseBlocks(y, by, why))
	{
		std::printf("saveload: FAIL: %s: a save file is malformed: %s\n", what, why.c_str());
		return 1;
	}
	int differ = 0;
	size_t same = 0;
	for (size_t i = 0; i < bx.size() || i < by.size(); ++i)
	{
		if (i >= bx.size() || i >= by.size() || bx[i].token != by[i].token)
		{
			std::printf("saveload: %s%s: block %zu is %s in the first, %s in the second\n", fail, what, i,
				i < bx.size() ? bx[i].token.c_str() : "missing", i < by.size() ? by[i].token.c_str() : "missing");
			++differ;
			continue;
		}
		const Block &p = bx[i], &q = by[i];
		size_t first = std::string::npos, count = 0;
		const size_t dateAt = p.token == "CHUNK_GameState" ? saveDateOffset(x, p) : 0;
		const size_t sums = p.token == "CHUNK_NativeLogicState" && p.size == q.size && p.size > 9 && x[p.offset] >= 10 && y[q.offset] >= 10 ? p.size - 8 : std::string::npos;
		for (size_t k = 0; (k < p.size || k < q.size) && k < sums; ++k)
		{
			if (dateAt != 0 && k >= dateAt && k < dateAt + 16)
				continue;
			if (k >= p.size || k >= q.size || x[p.offset + k] != y[q.offset + k])
			{
				if (first == std::string::npos)
					first = k;
				++count;
			}
		}
		if (count == 0)
		{
			++same;
			continue;
		}
		if (mapB != nullptr && p.size == q.size)
		{
			// Each differing value of B's block: explained, or the first one that is not.
			std::map<std::string, size_t> reasons;
			const Field *unexplained = nullptr;
			const long aDelta = long(q.offset) - long(p.offset);
			for (size_t i = 0; i < mapB->size() && unexplained == nullptr; ++i)
			{
				const Field &f = (*mapB)[i];
				if (f.offset < long(q.offset) || f.offset + f.size > long(q.offset + q.size))
					continue;
				if (dateAt != 0 && f.offset >= long(q.offset + dateAt) && f.offset + f.size <= long(q.offset + dateAt + 16))
					continue;	// the save date
				if (sums != std::string::npos && f.offset >= long(q.offset + sums))
					continue;	// the checksums
				if (std::memcmp(&y[f.offset], &x[f.offset - aDelta], f.size) == 0)
					continue;
				if (const char *why = explained(x, aDelta, y, *mapB, i))
					++reasons[why];
				else
					unexplained = &f;
			}
			if (unexplained == nullptr && !reasons.empty())
			{
				++same;
				std::printf("saveload: %s: block %s: %zu byte(s) differ, all by design:", what, p.token.c_str(), count);
				for (const auto &r : reasons)
					std::printf(" %s (%zu value(s));", r.first.c_str(), r.second);
				std::printf("\n");
				continue;
			}
			if (unexplained != nullptr)
			{
				// Its index among the values its snapshot wrote before it (the n-th xfer call).
				size_t index = 0;
				for (const Field *f = unexplained; f != &(*mapB)[0] && (f - 1)->path() == unexplained->path(); --f)
					++index;
				std::printf("saveload: %s: block %s: the first unexplained value is %s, value %zu (%d byte(s) at offset %ld)\n", what,
					p.token.c_str(), unexplained->path().c_str(), index, unexplained->size, unexplained->offset - long(q.offset));
			}
		}
		++differ;
		std::printf("saveload: %s%s: block %s differs: %zu and %zu bytes, %zu byte(s) differ, the first at offset %zu\n", fail, what,
			p.token.c_str(), p.size, q.size, count, first);
	}
	std::printf("saveload: %s: %zu block(s) identical%s, %d differ (%zu and %zu bytes)\n", what, same,
		bx.empty() ? "" : mapB ? " (the save date and the differences by design aside)" : " (the save date aside)", differ, x.size(), y.size());
	return differ;
}

/// The CRCs after a load against the reference, frame by frame. Returns 1 on any difference.
int compareCrcs(const CrcList &reference, const CrcList &run, const char *what)
{
	std::map<UnsignedInt, UnsignedInt> ref(reference.begin(), reference.end());
	int compared = 0, differing = 0, missing = 0;
	UnsignedInt firstDiff = 0;
	for (const auto &c : run)
	{
		const auto it = ref.find(c.first);
		if (it == ref.end())
			++missing;
		else if (it->second != c.second)
		{
			if (differing++ == 0)
			{
				firstDiff = c.first;
				std::printf("saveload: FAIL: %s: frame %u: CRC 0x%08X, the uninterrupted game's 0x%08X\n", what, c.first, c.second, it->second);
			}
		}
		else
			++compared;
	}
	const bool ok = differing == 0 && missing == 0 && compared > 0 && compared == int(ref.size());
	std::printf("saveload: %s: %d of %zu frame(s) equal the uninterrupted game's, %d differ%s%s, %d not in it: %s\n", what, compared,
		ref.size(), differing, differing ? " from frame " : "", differing ? std::to_string(firstDiff).c_str() : "", missing,
		ok ? "ok" : "FAIL");
	return ok ? 0 : 1;
}

/// Loads whose native block's restore reported a problem (load()).
int s_restoreProblems = 0;

/// The reference's frames in (FROM, TO].
CrcList slice(const CrcList &crcs, UnsignedInt from, UnsignedInt to)
{
	CrcList part;
	for (const auto &c : crcs)
		if (c.first > from && c.first <= to)
			part.push_back(c);
	return part;
}

int s_inGameState = 0;	///< within GameState::saveGame or loadGame, or the save's mapped copy (inGameStateCall)
UnicodeString s_loadedDescription;	///< the description of the save load() read last

/// The save file's info and GameState::loadGame, as PopupSaveLoad's doLoadGame
/// does (from the main menu: prepareNewGame first).
/// Each trigger area's ID and a hash of its points (getNumPoints, getPoint:
/// a compact area's as its expanded list's), in the map's order.
std::vector<std::pair<Int, uint64_t>> triggerAreas()
{
	std::vector<std::pair<Int, uint64_t>> areas;
	for (PolygonTrigger *t = PolygonTrigger::getFirstPolygonTrigger(); t; t = t->getNext())
	{
		uint64_t h = 1469598103934665603ull;
		const auto mix = [&h](uint32_t v) { for (int b = 0; b < 4; ++b) h = (h ^ ((v >> (8 * b)) & 0xff)) * 1099511628211ull; };
		const Int n = t->getNumPoints();
		mix(uint32_t(n));
		for (Int i = 0; i < n; ++i)
			mix(uint32_t(t->getPoint(i)->x)), mix(uint32_t(t->getPoint(i)->y)), mix(uint32_t(t->getPoint(i)->z));
		areas.emplace_back(t->getID(), h);
	}
	return areas;
}

/// Batch 51e: the trigger areas a load of a save of AREAS makes. A save names
/// each area by its ID and the load puts it into the first area with that ID
/// (upstream's GameLogic::xfer, PolygonTrigger::getPolygonTriggerByID): where
/// areas share an ID (a Zero Hour map in a retail compatible Generals, an
/// area past the end of the file with an earlier one's), the first gets the
/// last one's points, the others keep theirs. VC6 does the same (it reads the
/// saved count of points into the first one's array).
std::vector<std::pair<Int, uint64_t>> triggerAreasAfterLoad(const std::vector<std::pair<Int, uint64_t>> &areas)
{
	std::vector<std::pair<Int, uint64_t>> after = areas;
	for (size_t i = 0; i < after.size(); ++i)
		for (size_t j = i + 1; j < areas.size(); ++j)
			if (areas[j].first == areas[i].first)
			{
				bool first = true;
				for (size_t k = 0; k < i && first; ++k)
					first = areas[k].first != areas[i].first;
				if (first)
					after[i].second = areas[j].second;
			}
	return after;
}

bool load(const AsciiString &leaf, bool fromShell, const char *what)
{
	AvailableGameInfo info;
	info.filename = leaf;
	info.next = info.prev = nullptr;
	try
	{
		TheGameState->getSaveGameInfoFromFile(leaf, &info.saveGameInfo);
	}
	catch (...)
	{
		std::printf("saveload: FAIL: %s: cannot read the save info of %s\n", what, leaf.str());
		return false;
	}
	s_loadedDescription = info.saveGameInfo.description;
	std::printf("saveload: %s: %s: map label '%s', campaign '%s' mission %d, type %d\n", what, leaf.str(), info.saveGameInfo.mapLabel.str(),
		info.saveGameInfo.campaignSide.str(), info.saveGameInfo.missionNumber, int(info.saveGameInfo.saveFileType));
	if (fromShell)
		TheGameLogic->prepareNewGame(GAME_SINGLE_PLAYER, DIFFICULTY_NORMAL, 0);
	++s_inGameState;
	const SaveCode code = TheGameState->loadGame(info);
	--s_inGameState;
	if (code != SC_OK)
	{
		std::printf("saveload: FAIL: %s: loadGame(%s) returned %d\n", what, leaf.str(), int(code));
		return false;
	}
	// The native block's restore keeps going past a part it cannot put back
	// (a release build only logs it): each is a failure of the check.
	if (const char *problems = rtsNativeLastLoadProblems())
	{
		std::printf("saveload: FAIL: %s: the native block's restore: %s\n", what, problems);
		++s_restoreProblems;
	}
	return true;
}

/// GameState::saveGame as the save menu calls it. Returns the file's leaf name,
/// or empty. With MAP, the save's values' places (traceSave), the copy checked
/// against the save first.
AsciiString save(const AsciiString &leaf, const char *what, FieldMap *map = nullptr,
	const UnicodeString &description = UnicodeString(L"native save check"))
{
	++s_inGameState;
	const SaveResult r = TheGameState->saveGame(leaf, description, SAVE_FILE_TYPE_NORMAL);
	--s_inGameState;
	if (r.saveCode != SC_OK || r.filename.isEmpty())
	{
		std::printf("saveload: FAIL: %s: saveGame returned %d\n", what, int(r.saveCode));
		return AsciiString::TheEmptyString;
	}
	std::printf("saveload: %s: saved %s at logic frame %u\n", what, r.filename.str(), TheGameLogic->getFrame());
	// The copy that maps the values writes GameState's blocks again, as the
	// save did (its assertions, a machine with no current state's among them,
	// are the save's; batch 46e).
	++s_inGameState;
	const std::string copy = traceSave(r.filename, map);
	--s_inGameState;
	if (map != nullptr)
	{
		std::string label = std::string(what) + ": the mapped copy against the save";
		if (copy.empty() || compareSaves(AsciiString(copy.c_str()), TheGameState->getFilePathInSaveDirectory(r.filename), label.c_str()) != 0)
		{
			std::printf("saveload: FAIL: %s: the copy of the save that maps its values is not the save\n", what);
			map->clear();
			return AsciiString::TheEmptyString;
		}
		if (!tracing())
			std::remove(copy.c_str());
		// When tracing, the map too: "OFFSET SIZE PATH" per value, beside the copy.
		if (tracing())
			if (FILE *f = std::fopen((copy + ".fields").c_str(), "wx"))
			{
				for (const Field &field : *map)
					std::fprintf(f, "%ld %d %s\n", field.offset, field.size, field.path().c_str());
				std::fclose(f);
			}
	}
	return r.filename;
}

bool writeCrcs(const CrcList &crcs, UnsignedInt saveFrame, UnsignedInt saveCrc)
{
	const char *runDir = std::getenv("RTS_HEADLESS_RUN_DIR");
	if (runDir == nullptr)
		return true;
	const std::string path = std::string(runDir) + "/saveload_crc.txt";
	FILE *f = std::fopen(path.c_str(), "wx");
	bool ok = f != nullptr;
	if (f)
		ok = std::fprintf(f, "saveload: frame %u 0x%08X\n", saveFrame, saveCrc) > 0;
	for (size_t i = 0; f && i < crcs.size(); ++i)
		ok = std::fprintf(f, "saveload: frame %u 0x%08X\n", crcs[i].first, crcs[i].second) > 0 && ok;
	ok = f && std::fclose(f) == 0 && ok;
	std::printf("saveload: %zu CRC line(s) written to %s%s\n", crcs.size() + 1, path.c_str(), ok ? "" : " (FAILED)");
	return ok;
}

bool readCrcs(const std::string &path, CrcList &crcs)
{
	FILE *f = std::fopen(path.c_str(), "r");
	if (f == nullptr)
		return false;
	unsigned frame = 0, crc = 0;
	while (std::fscanf(f, " saveload: frame %u 0x%x", &frame, &crc) == 2)
		crcs.emplace_back(frame, crc);
	std::fclose(f);
	return !crcs.empty();
}

} // namespace

bool inGameStateCall()
{
	return s_inGameState > 0;
}

bool startCampaign(const Options &options)
{
	TheCampaignManager->setCampaign(AsciiString(options.campaign.c_str()));
	if (TheCampaignManager->getCurrentCampaign() == nullptr)
	{
		std::printf("campaign: FAIL: no campaign %s\n", options.campaign.c_str());
		return false;
	}
	for (int i = 0; i < options.mission; ++i)
		TheCampaignManager->gotoNextMission();
	const AsciiString map = TheCampaignManager->getCurrentMap();
	if (map.isEmpty())
	{
		std::printf("campaign: FAIL: %s has no mission %d\n", options.campaign.c_str(), options.mission);
		return false;
	}
	std::printf("campaign: %s mission %d, map %s\n", options.campaign.c_str(), TheCampaignManager->getCurrentMissionNumber(), map.str());
	// MainMenu.cpp: prepareCampaignGame, setupGameStart, doGameStart.
	TheCampaignManager->setGameDifficulty(DIFFICULTY_NORMAL);
	TheScriptEngine->setGlobalDifficulty(DIFFICULTY_NORMAL);
	TheWritableGlobalData->m_pendingFile = map;
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_NEW_GAME);
	msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
	msg->appendIntegerArgument(TheCampaignManager->getGameDifficulty());
	msg->appendIntegerArgument(TheCampaignManager->getRankPoints());
	InitRandom(0);
	return true;
}

int runSaveAt(const Options &options)
{
	int failures = 0;
	if (options.endFrame <= options.saveAt)
	{
		std::printf("saveload: FAIL: --frames %u must be after --save-at %u\n", options.endFrame, options.saveAt);
		return 1;
	}
	if (!options.script.empty() && !parseScript(options.script, s_actions))
		return 1;
	if (!advanceScripted(options.saveAt, nullptr, "to the save"))
		return 1;
	const size_t madeAtSave = scriptMadeCount();
	if (!options.script.empty())
		sayScriptObjects("at the save");
	const UnsignedInt saveCrc = TheGameLogic->getCRC(CRC_RECALC);
	std::printf("saveload: frame %u, CRC 0x%08X before the save\n", options.saveAt, saveCrc);
	traceCrc("saved");
	const auto areasSaved = triggerAreas(), areasLoaded = triggerAreasAfterLoad(areasSaved);
	const bool areasMoved = areasLoaded != areasSaved;
	const AsciiString first = save(AsciiString::TheEmptyString, "the first save");
	if (first.isEmpty())
		return 1;
	if (options.windowsLayout)
	{
		// (batch 51e) The same game saved as a Windows build lays it out:
		// retail_v4_maps.sh takes the native blocks out and loads it.
		rtsNativeSetWindowsLayoutSave(TRUE);
		const AsciiString windows = save(AsciiString("windows-layout.sav"), "the save in a Windows build's layout");
		rtsNativeSetWindowsLayoutSave(FALSE);
		if (windows.isEmpty())
			return 1;
	}
	const UnsignedInt afterSave = TheGameLogic->getCRC(CRC_RECALC);
	if (afterSave != saveCrc)
	{
		std::printf("saveload: FAIL: the save changed the logic: CRC 0x%08X after it\n", afterSave);
		++failures;
	}
	CrcList reference;
	if (!advanceScripted(options.endFrame, &reference, "the uninterrupted game"))
		return failures + 1;
	if (!writeCrcs(reference, options.saveAt, saveCrc))
		++failures;

	// 1. The in-game load, a save at once, the game run again.
	if (!load(first, false, "the in-game load"))
		return failures + 1;
	traceCrc("ingame-load");
	scriptFrom(options.saveAt, madeAtSave);
	{
		const UnsignedInt crc = TheGameLogic->getCRC(CRC_RECALC);
		const bool ok = TheGameLogic->getFrame() == options.saveAt && crc == saveCrc;
		std::printf("saveload: the in-game load: frame %u, CRC 0x%08X (the save's 0x%08X at %u): %s\n", TheGameLogic->getFrame(), crc, saveCrc,
			options.saveAt, ok ? "ok" : "FAIL");
		failures += ok ? 0 : 1;
	}
	// Trigger areas that share an ID (batch 51e): the load puts the last
	// one's points into the first (triggerAreasAfterLoad). Then the first
	// round trip differs there (in the game logic's block and the native
	// block's side channel) and is reported, not checked; the areas are
	// checked against what the load is to make, and the second round trip
	// (a save of the loaded game, loaded again) is checked as ever.
	if (areasMoved)
	{
		const bool ok = triggerAreas() == areasLoaded;
		std::printf("saveload: the in-game load: %zu trigger area(s), some sharing an ID: the first of each such ID has the last one's points (upstream's lookup by ID): %s\n",
			areasSaved.size(), ok ? "ok" : "FAIL");
		failures += ok ? 0 : 1;
	}
	FieldMap againMap;
	const AsciiString again = save(AsciiString("reload.sav"), "the save after the load", &againMap);
	if (again.isEmpty())
		++failures;
	else if (areasMoved)
		compareSaves(TheGameState->getFilePathInSaveDirectory(first), TheGameState->getFilePathInSaveDirectory(again),
			"the round trip (first save against the save right after loading it; reported: trigger areas share an ID)", &againMap, false);
	else
		failures += compareSaves(TheGameState->getFilePathInSaveDirectory(first), TheGameState->getFilePathInSaveDirectory(again),
			"the round trip (first save against the save right after loading it)", &againMap) != 0;
	CrcList afterLoad;
	if (!advanceScripted(options.endFrame, &afterLoad, "the game after the in-game load"))
		return failures + 1;
	failures += compareCrcs(reference, afterLoad, "the in-game load");

	// 2. Quit to the shell (the quit menu's exit), the main menu's load.
	TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
	TheGameEngine->update();
	std::printf("saveload: quit: %s\n", TheGameLogic->isInGame() ? "FAIL: still in the game" : "out of the game");
	if (TheGameLogic->isInGame())
		++failures;
	if (!load(first, true, "the main menu's load"))
		return failures + 1;
	traceCrc("menu-load");
	scriptFrom(options.saveAt, madeAtSave);
	{
		const UnsignedInt crc = TheGameLogic->getCRC(CRC_RECALC);
		const bool ok = TheGameLogic->getFrame() == options.saveAt && crc == saveCrc;
		std::printf("saveload: the main menu's load: frame %u, CRC 0x%08X: %s\n", TheGameLogic->getFrame(), crc, ok ? "ok" : "FAIL");
		failures += ok ? 0 : 1;
	}
	// 3. A second save halfway on in the loaded game, which the uninterrupted
	// game did not make: the game after it must still be the reference (a
	// save changes nothing). Then the second save loaded in the game, saved
	// again at once (its round trip), and run to END: two saves in a row.
	const UnsignedInt secondAt = options.saveAt + (options.secondAfter != 0 ? options.secondAfter : (options.endFrame - options.saveAt) / 2);
	if (secondAt >= options.endFrame)
	{
		std::printf("saveload: FAIL: the second save at %u is not before --frames %u\n", secondAt, options.endFrame);
		return failures + s_restoreProblems + 1;
	}
	CrcList afterShellLoad;
	if (!advanceScripted(secondAt, &afterShellLoad, "the game after the main menu's load"))
		return failures + s_restoreProblems + 1;
	const UnsignedInt secondCrc = TheGameLogic->getCRC(CRC_RECALC);
	const size_t madeAtSecond = scriptMadeCount();
	const AsciiString second = save(AsciiString("second.sav"), "the second save (in the loaded game)");
	if (second.isEmpty())
		++failures;
	if (!advanceScripted(options.endFrame, &afterShellLoad, "the game after the main menu's load and the second save"))
		return failures + s_restoreProblems + 1;
	failures += compareCrcs(reference, afterShellLoad, "the main menu's load, with a second save on the way");
	if (!second.isEmpty())
	{
		if (!load(second, false, "the second save's in-game load"))
			return failures + s_restoreProblems + 1;
		traceCrc("second-load");
		scriptFrom(secondAt, madeAtSecond);
		const UnsignedInt crc = TheGameLogic->getCRC(CRC_RECALC);
		const bool ok = TheGameLogic->getFrame() == secondAt && crc == secondCrc;
		std::printf("saveload: the second save's load: frame %u, CRC 0x%08X (the save's 0x%08X at %u): %s\n", TheGameLogic->getFrame(), crc,
			secondCrc, secondAt, ok ? "ok" : "FAIL");
		failures += ok ? 0 : 1;
		FieldMap again2Map;
		const AsciiString again2 = save(AsciiString("reload2.sav"), "the save after the second save's load", &again2Map);
		if (again2.isEmpty())
			++failures;
		else
			failures += compareSaves(TheGameState->getFilePathInSaveDirectory(second), TheGameState->getFilePathInSaveDirectory(again2),
				"the second round trip (the second save against the save right after loading it)", &again2Map) != 0;
		CrcList afterSecond;
		if (!advanceScripted(options.endFrame, &afterSecond, "the game after the second save's load"))
			return failures + s_restoreProblems + 1;
		failures += compareCrcs(slice(reference, secondAt, options.endFrame), afterSecond, "the second save's load");
	}
	failures += s_restoreProblems;
	std::printf("saveload: %s (%d failure(s))\n", failures ? "FAIL" : "PASS", failures);
	return failures;
}

/// The process's resident memory, now and at its peak (VmRSS, VmHWM), in KiB.
std::pair<long, long> residentKiB()
{
	std::pair<long, long> kib(-1, -1);
#if defined(__APPLE__)
	mach_task_basic_info_data_t info = {};
	mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
	if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
		kib = { long(info.resident_size / 1024), long(info.resident_size_max / 1024) };
	return kib;
#endif
	if (FILE *f = std::fopen("/proc/self/status", "r"))
	{
		char line[256];
		while (std::fgets(line, sizeof(line), f))
		{
			if (std::strncmp(line, "VmRSS:", 6) == 0)
				kib.first = std::atol(line + 6);
			else if (std::strncmp(line, "VmHWM:", 6) == 0)
				kib.second = std::atol(line + 6);
		}
		std::fclose(f);
	}
	return kib;
}

int runLoadSave(const Options &options)
{
	int failures = 0;
	// The engine's first frames (the shell), then the main menu's load.
	for (int i = 0; i < 5; ++i)
		TheGameEngine->update();
	const AsciiString leaf(options.loadFile.c_str());
	// The load's own peak memory (batch 51e; retail_v4_maps.sh bounds it): the
	// peak reset to the resident memory before it (/proc/self/clear_refs 5).
	const long before = residentKiB().first;
	bool reset = false;
#if defined(__APPLE__)
	reset = before >= 0;	// (no reset there: the process' peak so far, at least the load's own; batch 53)
#endif
	if (FILE *f = std::fopen("/proc/self/clear_refs", "w"))
		reset = std::fputs("5", f) >= 0, reset = std::fclose(f) == 0 && reset;
	if (!load(leaf, true, "the load in a fresh process"))
		return 1;
	if (reset)
		std::printf("saveload: the load's peak memory: %ld MiB, %ld MiB before it\n", residentKiB().second / 1024, before / 1024);
	else
		std::printf("saveload: the load's peak memory: not known (no /proc/self/clear_refs)\n");
	{
		// The trigger areas' points as kept in memory (batch 51e; retail_v4_maps.sh
		// bounds them): an area past the end of a Zero Hour map's file keeps one
		// point and its repeats, a save of any layout loaded or not.
		long long kept = 0, all = 0;
		for (PolygonTrigger *t = PolygonTrigger::getFirstPolygonTrigger(); t; t = t->getNext())
			kept += t->getStoredPointsNative(), all += t->getNumPoints();
		std::printf("saveload: the loaded trigger areas keep %lld of their %lld points\n", kept, all);
	}
	traceCrc("fresh-load");
	const UnsignedInt start = TheGameLogic->getFrame();
	const UnsignedInt startCrc = TheGameLogic->getCRC(CRC_RECALC);
	std::printf("saveload: loaded at frame %u, CRC 0x%08X\n", start, startCrc);
	FieldMap againMap;
	// With the loaded save's description: a save the game made (-saveto,
	// "Command line save"; batch 51b) has its own, which the round trip keeps.
	const AsciiString again = save(AsciiString("loaded.sav"), "the save after the load", &againMap, s_loadedDescription);
	// A save without the native block (a Windows build's layout) loads as on
	// Windows: the state the block restores, and the fields a retail-format
	// save leaves out, are not there, so its round trip is reported, not checked.
	const bool native = rtsNativeLastLoadHadBlock();
	if (const char *note = rtsNativeLastLoadBlockNote())
		std::printf("saveload: the native block was skipped (%s): the save loads as a Windows build's\n", note);
	if (!native)
		std::printf("saveload: the loaded file has no native block (a Windows build's save): its round trip is reported, not checked\n");
	if (again.isEmpty())
		++failures;
	else
	{
		// An older native block (batch 51d: a save of an older build) is written
		// anew in this build's version, with what the older one did not hold and
		// (from version 12) the marker block: its round trip is reported too.
		const int loadedVersion = native ? nativeBlockVersion(TheGameState->getFilePathInSaveDirectory(leaf)) : 0;
		const int savedVersion = nativeBlockVersion(TheGameState->getFilePathInSaveDirectory(again));
		const bool older = native && loadedVersion < savedVersion;
		if (older)
			std::printf("saveload: the loaded file's native block is version %d, this build's %d: its round trip is reported, not checked\n",
				loadedVersion, savedVersion);
		// Trigger areas that share an ID (batch 51e): the load may have put
		// one's points into another (triggerAreasAfterLoad), which a fresh
		// process cannot tell from the map's own. The round trip is reported,
		// and the loaded game's save is loaded and saved again: that round
		// trip (where nothing moves) is checked.
		const auto areas = triggerAreas();
		std::set<Int> ids;
		bool shared = false;
		for (const auto &area : areas)
			shared = !ids.insert(area.first).second || shared;
		const bool checked = native && !older && !shared;
		if (native && !older && shared)
			std::printf("saveload: trigger areas share an ID: the round trip is reported; the loaded game's save is loaded and saved again\n");
		const int differ = compareSaves(TheGameState->getFilePathInSaveDirectory(leaf), TheGameState->getFilePathInSaveDirectory(again),
			checked ? "the round trip (the loaded file against the save right after loading it)" :
				older ? "the older version's round trip (reported)" : native ? "the round trip (reported: trigger areas share an ID)" :
				"the Windows-layout round trip (reported)", &againMap, checked);
		failures += checked && differ != 0;
		if (native && !older && shared)
		{
			const bool consistent = triggerAreasAfterLoad(areas) == areas;
			std::printf("saveload: the loaded trigger areas: the first of each shared ID has the last one's points: %s\n", consistent ? "ok" : "FAIL");
			failures += consistent ? 0 : 1;
			if (!load(again, false, "the load of the loaded game's save"))
				return failures + 1;
			const UnsignedInt crc = TheGameLogic->getCRC(CRC_RECALC);
			const bool same = TheGameLogic->getFrame() == start && crc == startCrc && triggerAreas() == areas;
			std::printf("saveload: the load of the loaded game's save: frame %u, CRC 0x%08X, the trigger areas %s: %s\n", TheGameLogic->getFrame(), crc,
				triggerAreas() == areas ? "the same" : "changed", same ? "ok" : "FAIL");
			failures += same ? 0 : 1;
			FieldMap again2Map;
			const AsciiString again2 = save(AsciiString("loaded2.sav"), "the save after that load", &again2Map, s_loadedDescription);
			if (again2.isEmpty())
				++failures;
			else
				failures += compareSaves(TheGameState->getFilePathInSaveDirectory(again), TheGameState->getFilePathInSaveDirectory(again2),
					"the round trip of the loaded game's save", &again2Map) != 0;
		}
	}
	CrcList run;
	if (options.endFrame > start && !advanceTo(options.endFrame, &run, "the loaded game"))
		return failures + 1;
	if (!options.reference.empty())
	{
		CrcList reference;
		if (!readCrcs(options.reference, reference))
		{
			std::printf("saveload: FAIL: cannot read the reference %s\n", options.reference.c_str());
			return failures + 1;
		}
		// The reference's first line is the save's own frame.
		const auto at = reference.front();
		const bool ok = at.first == start && at.second == startCrc;
		std::printf("saveload: the loaded state: frame %u CRC 0x%08X, the reference's save 0x%08X at %u: %s\n", start, startCrc, at.second,
			at.first, ok ? "ok" : "FAIL");
		failures += ok ? 0 : 1;
		reference.erase(reference.begin());
		CrcList upTo;
		for (const auto &c : reference)
			if (c.first <= options.endFrame)
				upTo.push_back(c);
		failures += compareCrcs(upTo, run, "the load in a fresh process");
	}
	else
		for (const auto &c : run)
			std::printf("saveload: frame %u 0x%08X\n", c.first, c.second);
	failures += s_restoreProblems;
	std::printf("saveload: %s (%d failure(s))\n", failures ? "FAIL" : "PASS", failures);
	return failures;
}

}
