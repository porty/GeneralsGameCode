// The driver's --damaged mode: incomplete and damaged player files (damaged_files.h).

#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "damaged_files.h"

#include "Compression.h"
#include "Common/Energy.h"
#include "Common/FileSystem.h"
#include "Common/file.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/INI.h"
#include "Common/LocalFileSystem.h"
#include "Common/MapReaderWriterInfo.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "Common/ReplaySimulation.h"
#include "Common/Team.h"
#include "Common/XferLoad.h"
#include "Common/XferSave.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Line2D.h"
#include "GameClient/MapUtil.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/CaveSystem.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/Scripts.h"
#include "GameLogic/TerrainLogic.h"
#include "GameNetwork/GameInfo.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#if defined(__GLIBC__)
#include <execinfo.h>
#endif
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>

extern Int rtsNativeGamesRefused;	///< games not started for their map (gamelogic-refused.append)
Bool rtsNativeLastLoadHadBlock();	///< whether the last load found the native block (NativeSaveState.cpp)

namespace damaged
{
namespace
{

// ---------------------------------------------------------------- the case at hand

bool s_inCase = false;
bool s_inRun = false;
char s_case[256] = "";
std::map<std::string, int> s_assertionTexts;
int s_failures = 0;
// An instrumented engine without optimization takes up to ten times as long.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define RTS_DAMAGED_SLOW_BUILD 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define RTS_DAMAGED_SLOW_BUILD 1
#endif
#endif
#ifdef RTS_DAMAGED_SLOW_BUILD
unsigned s_caseSeconds = 1200;
const double kTimeScale = 10.0;	///< a timed case's bound, against an -O2 build's (batch 51e)
#else
unsigned s_caseSeconds = 120;
#ifdef NDEBUG
const double kTimeScale = 1.0;
#else
const double kTimeScale = 4.0;
#endif
#endif

bool s_retail = false;

void fail(const char *what)
{
	std::printf("damaged: FAIL: %s: %s\n", s_case, what);
	++s_failures;
}

std::string runFile(const char *leaf)
{
	const char *runDir = std::getenv("RTS_HEADLESS_RUN_DIR");
	return std::string(runDir ? runDir : ".") + "/" + leaf;
}

void onAlarm(int)
{
	static const char text[] = "damaged: engine: FAIL: no end within the time limit: ";
	(void)!write(1, text, sizeof(text) - 1);
	(void)!write(1, s_case, std::strlen(s_case));
	(void)!write(1, "\n", 1);
#if defined(__GLIBC__)
	void *frames[64];
	backtrace_symbols_fd(frames, backtrace(frames, 64), 1);
#endif
	_exit(3);
}

void beginCase(const std::string &name)
{
	std::snprintf(s_case, sizeof(s_case), "%s", name.c_str());
	if (FILE *f = std::fopen(runFile("damaged_case.txt").c_str(), "w"))
	{
		std::fprintf(f, "%s\n", s_case);
		std::fclose(f);
	}
	s_inCase = true;
	alarm(s_caseSeconds);
}

long peakMegabytes();

/// What a case may add to the peak memory: the synthetic game needs a tenth.
constexpr long kCaseMegabytes = 500;
long s_caseMegabytes = kCaseMegabytes;

/// Says which case took much memory (a count a file gives, believed).
void endCase()
{
	static long s_peak = 0;
	alarm(0);
	s_inCase = false;
	const long peak = peakMegabytes();
	if (s_peak != 0 && peak > s_peak + s_caseMegabytes)
	{
		std::printf("damaged: %s: took the peak memory from %ld to %ld MB\n", s_case, s_peak, peak);
		// A number of the file's was taken for a size.
		if (!s_retail)
			fail(("took more than " + std::to_string(s_caseMegabytes) + " MB").c_str());
	}
	s_caseMegabytes = kCaseMegabytes;
	s_peak = peak;
}

// ---------------------------------------------------------------- the damage

/// splitmix64: the same cases on every platform.
class Random
{
public:
	explicit Random(uint64_t seed) : m_state(seed) {}
	uint64_t next()
	{
		uint64_t z = (m_state += 0x9E3779B97F4A7C15ull);
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		return z ^ (z >> 31);
	}
	size_t below(size_t n) { return n == 0 ? 0 : size_t(next() % n); }
	bool chance(unsigned in) { return below(in) == 0; }

private:
	uint64_t m_state;
};

Random caseRandom(unsigned seed, const char *kind, int n)
{
	uint64_t h = 1469598103934665603ull ^ (uint64_t(seed) << 32) ^ uint64_t(n);
	for (const char *c = kind; *c; ++c)
		h = (h ^ uint64_t(*c)) * 1099511628211ull;
	Random r(h);
	r.next();
	return r;
}

uint32_t get32(const std::string &data, size_t at)
{
	uint32_t v = 0;
	if (at + 4 <= data.size())
		std::memcpy(&v, data.data() + at, 4);
	return v;
}

void set32(std::string &data, size_t at, uint32_t v)
{
	if (at + 4 <= data.size())
		std::memcpy(&data[at], &v, 4);
}

uint32_t oddValue(Random &r, uint32_t old)
{
	static const uint32_t values[] = { 0, 1, 2, 0xFFFFFFFFu, 0xFFFFFFFEu, 0x7FFFFFFFu, 0x80000000u, 0x10000u, 0xFFFFu, 0x01000000u, 100000u,
		0x40000000u, 0x7F800000u /* infinity */, 0x7FC00000u /* not a number */, 0x7E967699u /* 1e38 */, 0xFF7FFFFFu };
	switch (r.below(4))
	{
	case 0: return old + 1 + uint32_t(r.below(3));
	case 1: return old - 1 - uint32_t(r.below(3));
	default: return values[r.below(sizeof(values) / sizeof(values[0]))];
	}
}

/// The places worth damaging first: where the file's structures begin.
typedef std::vector<size_t> Marks;

/// The chunk headers of an uncompressed map: a name's number, a small version
/// and a size that fits (some are chance hits, which do no harm).
Marks chunkMarks(const std::string &map)
{
	Marks marks;
	if (map.compare(0, 4, "CkMp") != 0)
		return marks;
	const uint32_t names = get32(map, 4);
	size_t at = 8;
	std::set<uint32_t> ids;
	for (uint32_t i = 0; i < names && at < map.size(); ++i)
	{
		marks.push_back(at);
		at += 1 + static_cast<unsigned char>(map[at]);
		ids.insert(get32(map, at));
		at += 4;
	}
	if (marks.size() > 8)
		marks.resize(8);
	marks.push_back(at);
	for (; at + 10 <= map.size(); ++at)
	{
		uint16_t version;
		std::memcpy(&version, map.data() + at + 4, 2);
		const uint32_t size = get32(map, at + 6);
		if (version >= 1 && version <= 8 && size >= 4 && size <= map.size() - at - 10 && ids.count(get32(map, at)))
		{
			marks.push_back(at);
			marks.push_back(at + 10);
			marks.push_back(at + 10 + size);
		}
	}
	std::sort(marks.begin(), marks.end());
	marks.erase(std::unique(marks.begin(), marks.end()), marks.end());
	return marks;
}

size_t somewhere(Random &r, const std::string &data, const Marks &marks)
{
	if (data.empty())
		return 0;
	size_t at;
	if (!marks.empty() && !r.chance(4))
		at = marks[r.below(marks.size())] + r.below(r.chance(2) ? 10 : 80);
	else
		at = r.below(data.size());
	return std::min(at, data.size() - 1);
}

/// Damages DATA; what was done, for the case's name.
std::string damage(Random &r, std::string &data, const Marks &marks)
{
	char what[128];
	const size_t size = data.size();
	switch (r.below(8))
	{
	case 0:	// cut short at a boundary, or a byte beside it
	{
		size_t at = marks.empty() ? r.below(size + 1) : marks[r.below(marks.size())] + r.below(3);
		at = at > 0 ? std::min(at - (r.chance(3) ? 1 : 0), size) : 0;
		data.resize(at);
		std::snprintf(what, sizeof(what), "cut to %zu of %zu bytes", at, size);
		break;
	}
	case 1:	// cut short anywhere
	{
		const size_t at = r.below(size + 1);
		data.resize(at);
		std::snprintf(what, sizeof(what), "cut to %zu of %zu bytes", at, size);
		break;
	}
	case 2:
	case 3:
	case 4:	// a field
	{
		std::string list;
		for (size_t i = 0, count = 1 + r.below(2); i < count; ++i)
		{
			const size_t at = somewhere(r, data, marks);
			const uint32_t v = oddValue(r, get32(data, at));
			set32(data, at, v);
			std::snprintf(what, sizeof(what), "%s0x%X at %zu", i ? ", " : "", v, at);
			list += what;
		}
		return list;
	}
	case 5:	// a piece doubled or left out
	{
		const size_t at = somewhere(r, data, marks), count = 1 + r.below(r.chance(2) ? 16 : 2000);
		const std::string piece = data.substr(at, count);
		if (r.chance(2))
			data.insert(at, piece), std::snprintf(what, sizeof(what), "%zu bytes at %zu doubled", piece.size(), at);
		else
			data.erase(at, count), std::snprintf(what, sizeof(what), "%zu bytes at %zu left out", piece.size(), at);
		break;
	}
	default:	// bytes
	{
		const size_t count = 1 + r.below(8);
		size_t first = 0;
		for (size_t i = 0; i < count; ++i)
		{
			const size_t at = somewhere(r, data, marks);
			if (at < data.size())
				data[at] = char(r.next());
			first = i == 0 ? at : first;
		}
		std::snprintf(what, sizeof(what), "%zu byte(s) changed, the first at %zu", count, first);
	}
	}
	return what;
}

/// Damages an INI or string file: lines and words, or bytes.
std::string damageText(Random &r, std::string &text)
{
	if (r.chance(3))
		return damage(r, text, Marks());
	std::vector<std::pair<size_t, size_t>> words, lines;
	for (size_t i = 0; i < text.size();)
	{
		size_t e = text.find('\n', i);
		e = e == std::string::npos ? text.size() : e + 1;
		lines.emplace_back(i, e - i);
		for (size_t w = i; w < e;)
		{
			while (w < e && std::strchr(" \t\r\n=:", text[w]))
				++w;
			size_t we = w;
			while (we < e && !std::strchr(" \t\r\n=:", text[we]))
				++we;
			if (we > w)
				words.emplace_back(w, we - w);
			w = we;
		}
		i = e;
	}
	char what[96];
	if (words.empty() || lines.empty())
		return damage(r, text, Marks());
	const std::pair<size_t, size_t> line = lines[r.below(lines.size())], word = words[r.below(words.size())];
	static const char *const odd[] = { "", "-1", "0", "99999999999", "-2147483648", "1e38", "nan", "inf", "\"", "%s%s%s%n", "None", "End", "Object",
		"1000000", "0.0", ";", "=" };
	switch (r.below(6))
	{
	case 0:
		text.erase(line.first, line.second);
		std::snprintf(what, sizeof(what), "the line at %zu left out", line.first);
		break;
	case 1:
		text.insert(line.first, text.substr(line.first, line.second));
		std::snprintf(what, sizeof(what), "the line at %zu doubled", line.first);
		break;
	case 2:
		text.replace(word.first, word.second, std::string(1 + r.below(r.chance(2) ? 200 : 5000), char('A' + r.below(26))));
		std::snprintf(what, sizeof(what), "the word at %zu made long", word.first);
		break;
	case 3:
		text.replace(word.first, word.second, text.substr(words[r.below(words.size())].first, 1 + r.below(12)));
		std::snprintf(what, sizeof(what), "the word at %zu another one", word.first);
		break;
	default:
	{
		const char *with = odd[r.below(sizeof(odd) / sizeof(odd[0]))];
		text.replace(word.first, word.second, with);
		std::snprintf(what, sizeof(what), "the word at %zu now '%s'", word.first, with);
	}
	}
	return what;
}

// ---------------------------------------------------------------- files

/// Writes the user's file PATH (made through the engine's file system first,
/// which remembers which files exist).
bool writeUserFile(const AsciiString &path, const std::string &data)
{
	File *f = TheFileSystem->openFile(path.str(), File::WRITE | File::CREATE | File::TRUNCATE | File::BINARY);
	if (f == nullptr)
	{
		std::printf("damaged: FAIL: cannot write %s\n", path.str());
		++s_failures;
		return false;
	}
	const bool ok = data.empty() || f->write(data.data(), Int(data.size())) == Int(data.size());
	f->close();
	return ok;
}

std::string readGameFile(const AsciiString &path)
{
	std::string data;
	if (File *f = TheFileSystem->openFile(path.str(), File::READ | File::BINARY))
	{
		const Int size = f->size();
		if (size > 0)
		{
			data.resize(size_t(size));
			const Int got = f->read(&data[0], size);
			data.resize(got > 0 ? size_t(got) : 0);
		}
		f->close();
	}
	return data;
}

AsciiString userMapFolder()
{
	AsciiString folder = TheMapCache->getUserMapDir();
	folder.concat("\\Damaged");
	return folder;
}

AsciiString userMapFile(const char *leaf)
{
	AsciiString path = userMapFolder();
	path.concat("\\");
	path.concat(leaf);
	return path;
}

std::string packed(const std::string &data, CompressionType type)
{
	if (type == COMPRESSION_NONE)
		return data;
	std::string source = data, out;
	out.resize(size_t(CompressionManager::getMaxCompressedSize(Int(data.size()), type)) + 1024);
	const Int size = CompressionManager::compressData(type, &source[0], Int(source.size()), &out[0], Int(out.size()));
	out.resize(size > 0 ? size_t(size) : 0);
	return out;
}

std::string unpacked(std::string data)
{
	if (data.empty() || !CompressionManager::isDataCompressed(data.data(), Int(data.size())))
		return data;
	std::string out;
	out.resize(size_t(CompressionManager::getUncompressedSize(data.data(), Int(data.size()))));
	if (CompressionManager::decompressData(&data[0], Int(data.size()), &out[0], Int(out.size())) != Int(out.size()))
		out.clear();
	return out;
}

// ---------------------------------------------------------------- games

void leaveGame()
{
	if (TheGameLogic->isInGame())
		TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
	for (int i = 0; i < 5 && TheGameLogic->isInGame(); ++i)
		TheGameEngine->update();
	// A script may have frozen the game's time (FREEZE_TIME), which keeps the
	// logic from its commands.
	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData(FALSE);
	if (TheGameLogic->isInGame())
		fail("the game did not end");
	// The next game's save would name it, and its load play it.
	if (TheScriptEngine->getCurrentTrackName().isNotEmpty())
		fail("the game's music stayed for the next one");
}

/// The commands a game left behind (frozen time, a replay played without the
/// message stream), which the next one would get. MessageStream::reset keeps them.
void dropCommands()
{
	while (GameMessage *msg = TheMessageStream->getFirstMessage())
	{
		TheMessageStream->removeMessage(msg);
		deleteInstance(msg);
	}
	TheCommandList->reset();
}

/// Starts MAP as the driver's --map does; whether a game began. FRAMES logic frames.
bool startGame(const AsciiString &map, int frames, UnsignedInt *crc = nullptr)
{
	TheWritableGlobalData->m_shellMapOn = FALSE;
	TheWritableGlobalData->m_playIntro = FALSE;
	TheWritableGlobalData->m_pendingFile = map;
	dropCommands();
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_NEW_GAME);
	msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
	msg->appendIntegerArgument(DIFFICULTY_NORMAL);
	msg->appendIntegerArgument(0);
	InitRandom(0);
	const Int refused = rtsNativeGamesRefused;
	bool started = false;
	for (int i = 0; i < frames; ++i)
	{
		TheGameEngine->update();
		if (rtsNativeGamesRefused != refused)
			break;
		if (TheGameLogic->isInGame())
			started = true;
		else if (started)
			break;
	}
	if (crc)
		*crc = TheGameLogic->isInGame() ? TheGameLogic->getCRC(CRC_RECALC) : 0;
	return started && rtsNativeGamesRefused == refused;
}

// ---------------------------------------------------------------- the kinds

struct Kind
{
	std::string name;
	int cases;
	unsigned seed;
	int only;	///< this one case alone (-1: all)
	int from;	///< the first case ("FROM+")
};

struct Counts
{
	int refused = 0;	///< the engine said no
	int played = 0;		///< read well enough to play
	int listed = 0;		///< maps in the list
};

MapMaker s_makeMap;
bool (*s_startSkirmish)(const AsciiString &) = nullptr;
const int kFrames = 6;	///< engine updates of a case's game

/// The maps to damage: the synthetic one, or some of the install's.
std::vector<AsciiString> s_retailMaps;

std::string plainMap(Random &r, AsciiString *source = nullptr)
{
	if (!s_retail)
		return s_makeMap(ScriptsWriter());
	const AsciiString &name = s_retailMaps[r.below(s_retailMaps.size())];
	if (source)
		*source = name;
	return unpacked(readGameFile(name));
}

std::string simpleScripts(ChunkWriter &w);

// ---------------------------------------------------------------- aimed maps

/// The data of MAP's N'th chunk called NAME (nested ones too): its place and size.
bool findChunk(const std::string &map, const char *name, int nth, size_t &data, uint32_t &size)
{
	uint32_t id = 0;
	size_t at = 8;
	for (uint32_t i = 0, names = map.size() < 8 ? 0 : get32(map, 4); i < names; ++i)
	{
		const size_t len = at < map.size() ? static_cast<unsigned char>(map[at]) : 0;
		if (at + 1 + len + 4 > map.size())	// a damaged one's names
			return false;
		if (map.compare(at + 1, len, name) == 0)
			id = get32(map, at + 1 + len);
		at += 1 + len + 4;
	}
	for (; at + 10 <= map.size(); ++at)
	{
		// A header: the id, a version, a size that fits; none of the synthetic
		// map's data looks like one (the aimed cases would fail).
		const uint32_t n = get32(map, at + 6);
		if (get32(map, at) == id && map[at + 4] >= 1 && map[at + 4] <= 8 && map[at + 5] == 0 && n <= map.size() - at - 10 && n >= 4 && nth-- == 0)
		{
			data = at + 10;
			size = n;
			return true;
		}
	}
	return false;
}

typedef std::function<void(std::string &)> ChunkEdit;

/// A chunk's data changed, and its and its parents' sizes with it; VERSION if not 0.
void editChunk(std::string &map, const char *name, int nth, const ChunkEdit &edit, const std::vector<const char *> &parents = {}, int version = 0)
{
	size_t at = 0;
	uint32_t size = 0;
	if (!findChunk(map, name, nth, at, size))
	{
		fail("the synthetic map has no such chunk");
		return;
	}
	std::string data = map.substr(at, size);
	edit(data);
	for (const char *parent : parents)
	{
		size_t parentAt = 0;
		uint32_t parentSize = 0;
		if (findChunk(map, parent, 0, parentAt, parentSize))
			set32(map, parentAt - 4, uint32_t(parentSize + data.size() - size));
	}
	set32(map, at - 4, uint32_t(data.size()));
	if (version != 0)
		map[at - 6] = char(version);
	map.replace(at, size, data);
}

std::string words(std::initializer_list<uint32_t> values)
{
	std::string out;
	for (const uint32_t v : values)
		out.append(reinterpret_cast<const char *>(&v), 4);
	return out;
}

/// Where the side list's SIDE'th dictionary ends (its build list's count).
size_t afterSide(const std::string &data, int side)
{
	size_t at = 4;
	for (int n = 0;; ++n)
	{
		uint16_t pairs, len;
		std::memcpy(&pairs, data.data() + at, 2);
		at += 2;
		for (; pairs > 0; --pairs)
		{
			const int type = data[at];
			at += 4;
			if (type >= 3)
			{
				std::memcpy(&len, data.data() + at, 2);
				at += 2 + size_t(len) * (type == 3 ? 1 : 2);
			}
			else
				at += type == 0 ? 1 : 4;
		}
		if (n == side)
			return at;
		at += 4; // no builds
	}
}

const char kInjected[] = "MapCacheLineOfTheMaps";

/// One value of the map's that a reader must check, and what must come of the
/// map. Every native check on a map has a case here that fails without it.
/// What the Windows game plays is played (batch 50b), and gives the game it
/// gives there: gameCrc.
enum class Map
{
	plays,	///< still a map
	refused,	///< a game on it is refused; the list, which reads less of it, may have it
	unlisted	///< not even in the list
};
struct Aimed
{
	const char *what;
	Map expected;
	std::function<void(std::string &)> edit;
};

const uint32_t kNaN = 0x7FC00000u, kHuge = 0x7149F2CAu /* 1e30 */, kMost = 0x7FFFFFFFu;

ChunkEdit putWord(size_t at, uint32_t value)
{
	return [=](std::string &data) { set32(data, at, value); };
}

/// The height map's, the blend tiles', the world's... layouts: engine_main.cpp's syntheticMap.
const std::vector<Aimed> &aimedCases()
{
#if RTS_GENERALS && RETAIL_COMPATIBLE_DATA
	const size_t kLayer = 0; // version 3 triggers
#else
	const size_t kLayer = 2; // a trigger area's (empty) layer name
#endif
	const size_t kTexture = 2096, kBlends = 2088, kCliffs = 2092; // BlendTileData's counts (a 16 x 16 map)
	const auto word = [](const char *chunk, int nth, size_t at, uint32_t value) {
		return [=](std::string &map) { editChunk(map, chunk, nth, putWord(at, value)); };
	};
	// The last chunk cut short, and its size with it: the file ends inside a value.
	const auto cut = [](const char *chunk, size_t at, std::vector<const char *> parents = {}) {
		return [=](std::string &map) {
			size_t data = 0;
			uint32_t size = 0;
			if (!findChunk(map, chunk, 0, data, size))
				return;
			map.resize(data + size);
			editChunk(map, chunk, 0, [=](std::string &d) { d.resize(at); }, parents);
		};
	};
	static const std::vector<Aimed> cases = {
		{ "as it should be", Map::plays, [](std::string &) {} },
		{ "no file", Map::unlisted, [](std::string &map) { map.clear(); } },
		{ "a name with lines of its own", Map::plays, [](std::string &map) {
			editChunk(map, "WorldInfo", 0, [](std::string &data) {
				const std::string name = "MAP:Name\r\nEND\r\n" + std::string(kInjected) + " = 1\r\n";
				data.resize(14);
				data[10] = 3;	// Dict::DICT_ASCIISTRING
				data.push_back(char(name.size())), data.push_back(0);
				data += name;
			});
		} },
		{ "a weather past the last", Map::plays, word("WorldInfo", 0, 6, 1000) },
		{ "a weather of -1", Map::plays, word("WorldInfo", 0, 6, 0xFFFFFFFFu) },
		{ "no play area", Map::plays, [](std::string &map) {
			editChunk(map, "HeightMapData", 0, [](std::string &data) { set32(data, 12, 0); data.erase(16, 8); });
		} },
		{ "2^29 play areas", Map::unlisted, word("HeightMapData", 0, 12, 0x20000000u) },
		{ "a play area of no size", Map::plays, word("HeightMapData", 0, 16, 0) },
		{ "a play area of 24250 zones", Map::plays, [](std::string &map) {
			editChunk(map, "HeightMapData", 0, [](std::string &data) { set32(data, 16, 2500); set32(data, 20, 970); });
		} },
		{ "a play area of 2^31", Map::unlisted, word("HeightMapData", 0, 16, kMost) },
		{ "a width of 2^31", Map::unlisted, word("HeightMapData", 0, 0, kMost) },
		{ "a height of 0", Map::unlisted, word("HeightMapData", 0, 4, 0) },
		{ "a border as wide as the map", Map::unlisted, word("HeightMapData", 0, 8, 8) },
		{ "more heights than the size", Map::refused, word("HeightMapData", 0, 24, kMost) },
		{ "no heights", Map::unlisted, [](std::string &map) {
			size_t data = 0;
			uint32_t size = 0;
			if (findChunk(map, "HeightMapData", 0, data, size))
				map.erase(data - 10, size + 10);
		} },
		{ "blend tiles before the heights", Map::refused, [](std::string &map) {
			size_t data = 0;
			uint32_t size = 0;
			if (!findChunk(map, "HeightMapData", 0, data, size))
				return;
			const std::string heights = map.substr(data - 10, size + 10);
			map.erase(data - 10, size + 10);
			map += heights;
		} },
		{ "blend tiles twice", Map::plays, [](std::string &map) {
			size_t data = 0;
			uint32_t size = 0;
			if (findChunk(map, "BlendTileData", 0, data, size))
				map += map.substr(data - 10, size + 10);
		} },
		{ "an old version's blend tiles", Map::plays, [](std::string &map) {
			editChunk(map, "BlendTileData", 0, [](std::string &data) {
				data.erase(data.size() - 8);	// no edges,
				data.erase(2092, 4);	// no cliff count,
				data.erase(1028, 1024 + 32);	// no extra blends, cliffs and their flags
			}, {}, 3);
		} },
		{ "more blended tiles than there is room for", Map::refused, [](std::string &map) {
			editChunk(map, "BlendTileData", 0, [](std::string &data) {
				set32(data, 2088, 16192 + 100);
				for (int i = 0; i < 16400; ++i)	// a tile, its direction, no edge class, the tile's end
					data += words({ 0 }) + std::string(6, '\0') + words({ 0xFFFFFFFFu, 0x7ADA0000u });
			});
		} },
		{ "more cliffs than there is room for", Map::refused, [=](std::string &map) {
			editChunk(map, "BlendTileData", 0, [=](std::string &data) { set32(data, kCliffs, 32384 + 100); data.append(38 * 32500, '\0'); });
		} },
		// A map some tool converted (GeneralsReplays' Defcon6) says -1 for none.
		{ "-1 cliffs and edge classes", Map::plays, [=](std::string &map) {
			editChunk(map, "BlendTileData", 0, [=](std::string &data) {
				set32(data, kCliffs, 0xFFFFFFFFu);
				set32(data, data.size() - 8, 0xFFFFFFFFu), set32(data, data.size() - 4, 0xFFFFFFFFu);
			});
		} },
		{ "-1 blended tiles", Map::plays, word("BlendTileData", 0, kBlends, 0xFFFFFFFFu) },
		{ "more texture classes than there is room for", Map::refused, [=](std::string &map) {
			editChunk(map, "BlendTileData", 0, [=](std::string &data) {
				set32(data, kTexture, 300);
				data.insert(kTexture + 4, std::string(18 * 298, '\0'));
			});
		} },
		{ "a texture class past the last tile", Map::plays, word("BlendTileData", 0, kTexture + 4, 2000) },
		{ "a texture class before the first tile", Map::plays, word("BlendTileData", 0, kTexture + 4, 0xFFFFFF00u) },
		{ "a texture class of 2^31 tiles", Map::plays, word("BlendTileData", 0, kTexture + 8, kMost) },
		{ "more edge classes than there is room for", Map::refused, [](std::string &map) {
			editChunk(map, "BlendTileData", 0, [](std::string &data) { set32(data, data.size() - 4, 300); data.append(14 * 300, '\0'); });
		} },
		{ "an edge class past the last tile", Map::plays, [](std::string &map) {
			editChunk(map, "BlendTileData", 0, [](std::string &data) {
				set32(data, data.size() - 4, 1);
				data += words({ 2000, 1, 1 }) + std::string("\0\0", 2);
			});
		} },
		{ "a blend of an edge class there is not", Map::plays, [=](std::string &map) {
			editChunk(map, "BlendTileData", 0, [=](std::string &data) {
				set32(data, kBlends, 2);
				data += words({ 0 }) + std::string(6, '\0') + words({ 1000, 0x7ADA0000u });
			});
		} },
		{ "an object nowhere", Map::plays, word("Object", 0, 0, kNaN) },
		{ "a start position nowhere", Map::plays, word("Object", 4, 4, kNaN) },
		{ "an object at 1e30", Map::plays, word("Object", 1, 0, kHuge) },
		{ "an object's angle of 1e30", Map::plays, word("Object", 0, 12, kHuge) },
		{ "an object's angle of 1e8", Map::plays, word("Object", 0, 12, 0x4CBEBC20u) },
		{ "an object's angle that is no number", Map::plays, word("Object", 0, 12, kNaN) },
		{ "an object at 2e7", Map::plays, word("Object", 1, 0, 0x4B989680u) },
		{ "an object 1e9 high", Map::plays, word("Object", 1, 8, 0x4E6E6B28u) },
		{ "an object at no height", Map::plays, word("Object", 1, 8, kNaN) },
		{ "a building to build nowhere", Map::plays, [](std::string &map) {
			editChunk(map, "SidesList", 0, [](std::string &data) {
				const size_t at = afterSide(data, 1);
				set32(data, at, 1);
				const std::string name("\x10\0NativeTestObject", 18);
				data.insert(at + 4, name + name + words({ kNaN, 0, 0, 0 }) + std::string(1, '\0') + words({ 0 }) + std::string(2, '\0') + words({ 100 }) + std::string(3, '\0'));
			});
		} },
		{ "a trigger area of 2^31 points", Map::refused, word("PolygonTriggers", 0, 26 + kLayer, kMost) },
		{ "a trigger area of -2 points", Map::plays, [](std::string &map) {
			editChunk(map, "PolygonTriggers", 0, [=](std::string &data) { set32(data, 101 + 2 * kLayer, 0xFFFFFFFEu); data.resize(105 + 2 * kLayer); });
		} },
		{ "a river from a point there is not", Map::plays, [](std::string &map) {
			editChunk(map, "PolygonTriggers", 0, [=](std::string &data) { data[21 + kLayer] = 1; set32(data, 22 + kLayer, 1000000); });
		} },
#if RTS_GENERALS && RETAIL_COMPATIBLE_CRC
		// Not damaged: Zero Hour's World Builder names each area's layer (version 4),
		// which the retail Generals does not know and reads past the file's end for.
		{ "a Zero Hour map's trigger areas", Map::plays, [](std::string &map) {
			editChunk(map, "PolygonTriggers", 0, [](std::string &data) { data.insert(91, 2, '\0'); data.insert(16, 2, '\0'); }, {}, K_TRIGGERS_VERSION_4);
		} },
		// Named layers ("Layer"): the misread gives the second area 0x07000000 points
		// (117,440,512, the bytes of a point), most of them past the file's end,
		// which VC6 allocates at once (1.4 GB, which a 32-bit game may not find
		// room for). Batch 51c refused a map past 400 MiB of such points; batch
		// 51d keeps the points past the end as one point and its count, and
		// refuses only where the VC6 game finds no room (below): it plays.
		{ "a Zero Hour map's trigger areas in layers", Map::plays, [](std::string &map) {
			const std::string layer("\5\0Layer", 7);
			editChunk(map, "PolygonTriggers", 0, [=](std::string &data) { data.insert(91, layer); data.insert(16, layer); }, {}, K_TRIGGERS_VERSION_4);
		} },
		// Batch 51d: the count of areas says how many more the misread makes past
		// the file's end, each of 0x0012F900 points (14,920,716 bytes of VC6's
		// arrays; the first two areas 18,066,456). Batch 51e: VC6 under
		// Wine finds room for 1,776,905,448 bytes and not for 1,807,541,748, and
		// the limit (1,792,000,000) is between: 120 areas (1,778,710,944) play,
		// 121 (1,793,631,660) are refused. One area either side, so a limit off
		// by more than 15 MB fails here.
		{ "a Zero Hour map's trigger areas, 120 of them", Map::plays, [](std::string &map) {
			editChunk(map, "PolygonTriggers", 0, [](std::string &data) { data.insert(91, 2, '\0'); data.insert(16, 2, '\0'); set32(data, 0, 120); }, {}, K_TRIGGERS_VERSION_4);
		} },
		{ "a Zero Hour map's trigger areas, 121 of them", Map::refused, [](std::string &map) {
			editChunk(map, "PolygonTriggers", 0, [](std::string &data) { data.insert(91, 2, '\0'); data.insert(16, 2, '\0'); set32(data, 0, 121); }, {}, K_TRIGGERS_VERSION_4);
		} },
#endif
		{ "a trigger's point at 2e7", Map::plays, word("PolygonTriggers", 0, 30 + kLayer, 20000000) },
		{ "a trigger's point at -2^31", Map::plays, word("PolygonTriggers", 0, 34 + kLayer, 0x80000000u) },
		{ "a trigger's point 2^31 high", Map::plays, word("PolygonTriggers", 0, 38 + kLayer, kMost) },
		{ "a trigger's point at 2^31", Map::plays, word("PolygonTriggers", 0, 30 + kLayer, kMost) },
		{ "a water area of no point", Map::plays, [](std::string &map) {
			editChunk(map, "PolygonTriggers", 0, [=](std::string &data) { set32(data, 101 + 2 * kLayer, 0); data.resize(105 + 2 * kLayer); });
		} },
		{ "no hour at all", Map::plays, word("GlobalLighting", 0, 0, 0) },
		{ "an hour past the day", Map::plays, word("GlobalLighting", 0, 0, 1000) },
		{ "an hour of -2", Map::plays, word("GlobalLighting", 0, 0, 0xFFFFFFFEu) },
		{ "a chunk larger than the file", Map::plays, [](std::string &map) {
			size_t data = 0;
			uint32_t size = 0;
			if (findChunk(map, "PolygonTriggers", 0, data, size))
				set32(map, data - 4, 0x7FFFFFF0u);
		} },
		{ "a chunk of size -2^31", Map::plays, [](std::string &map) {
			size_t data = 0;
			uint32_t size = 0;
			if (findChunk(map, "PolygonTriggers", 0, data, size))
				set32(map, data, 0), set32(map, data - 4, 0x80000002u); // (no trigger: what is in it is read as chunks)
		} },
		{ "a table of names that ends in its count", Map::unlisted, [](std::string &map) { map.resize(6); } },
		{ "a table of 2^31 names", Map::unlisted, [](std::string &map) { set32(map, 4, kMost); } },
		{ "a table of names that ends in a name", Map::unlisted, [](std::string &map) { map.resize(12); } },
		{ "a table of names that ends in a number", Map::unlisted, [](std::string &map) { map.resize(8 + 1 + 13 + 2); } },
		{ "a text after the last chunk", Map::plays, [](std::string &map) { map += "made with a tool of the map's author's, not World Builder\r\n"; } },
		{ "half a chunk's header at the end", Map::plays, [](std::string &map) { map += std::string("\1\0\0\0\1\0\1", 7); } },
		{ "a file that ends in a number", Map::refused, cut("PolygonTriggers", 2) },
		{ "a file that ends in a text's length", Map::refused, cut("PolygonTriggers", 5) },
		{ "a file that ends in a text", Map::refused, cut("PolygonTriggers", 10) },
		{ "a file that ends in a byte", Map::refused, [=](std::string &map) {
			editChunk(map, "BlendTileData", 0, [=](std::string &data) { set32(data, kCliffs, 2); data.append(4 + 8 * 4 + 1, '\0'); });
			cut("BlendTileData", 2129 + 26 + 8 + 4 + 8 * 4 + 1)(map);
		} },
		{ "a file that ends in an object's text", Map::refused, cut("Object", 50, { "ObjectsList" }) },
		{ "a file that ends in an object's text's length", Map::refused, cut("Object", 45, { "ObjectsList" }) },
		{ "a file that ends in the light", Map::refused, cut("GlobalLighting", 4 + 4 * 6 * 9 * 4 - 2) },
		{ "a file that ends in a place", Map::refused, cut("Object", 2, { "ObjectsList" }) },
		{ "a file that ends in the heights", Map::refused, cut("HeightMapData", 100) },
		{ "a file that ends in a dictionary's text", Map::refused, cut("WorldInfo", 20) },
	};
	return cases;
}

Map startMap(const AsciiString &path, Counts &counts, UnsignedInt *crc = nullptr)
{
	AsciiString key = path;
	key.toLower();
	TheMapCache->erase(key);
	TheMapCache->updateCache();
	const bool listed = TheMapCache->findMap(path) != nullptr;
	counts.listed += listed;
	// What the map screens do with a map in the list.
	isValidMap(path, TRUE);
	getMapPreviewImage(path);
	const bool played = startGame(path, kFrames, crc);
	++(played ? counts.played : counts.refused);
	leaveGame();
	return played ? Map::plays : listed ? Map::refused : Map::unlisted;
}

/// The logic CRC after kFrames updates (Zero Hour's and Generals') of the maps
/// that give another game than the undamaged one. They are those of the engine
/// before batch 50's checks (eff1bcdaa), which is as long as it plays them
/// the Windows game's; the last three are not its:
///  - an object at no height is left out by VC6's compares, not by native ones
///    (batch 50b's maps played by a VC6 build);
///  - an angle of 1e30 hangs both games;
///  - a radius of 500000 wants more cells than there is memory for.
struct GameCrc
{
	const char *what;
	UnsignedInt zeroHour, generals;
};
const char kOwnMapIni[] = "a map.ini of the map's";
const GameCrc kGameCrcs[] = {
	{ "no play area", 0xD5451686, 0xEA220BC3 },
	{ "a play area of no size", 0xF4282B2C, 0x95F62A68 },
	{ "a play area of 24250 zones", 0x14F14FF4, 0x1AA3C2F0 },
	{ "an object nowhere", 0xC923D506, 0x46C02ABB },
	{ "an object at 1e30", 0x9E68F011, 0x305181DA },
	{ "an object's angle of 1e8", 0x05F20D74, 0xC060DC97 },
	{ "an object at 2e7", 0x3AB55968, 0x69E33382 },
	{ "an object 1e9 high", 0x289D36A6, 0x06AC6D09 },
	{ kOwnMapIni, 0xF8DBF175, 0x27A6EB6D },
	{ "an object at no height", 0x289D36A6, 0x06AC6D09 },
	{ "an object's angle of 1e30", 0x1750760E, 0xA220EDD3 },
	{ "a radius of 500000", 0x67331B9B, 0xF53BFD7C },
};

bool s_oneCase = false;

/// Whether the game of the map WHAT, played to CRC, is the one it should be.
/// A run of one case alone prints its CRC.
void checkGame(const char *what, UnsignedInt crc)
{
	static UnsignedInt undamaged = 0;
	if (s_oneCase)
		std::printf("damaged: crc: %s: 0x%08X\n", s_case, crc);
	UnsignedInt expected = 0;
	for (const GameCrc &game : kGameCrcs)
		if (std::strcmp(game.what, what) == 0)
#if RTS_GENERALS
			expected = game.generals;
#else
			expected = game.zeroHour;
#endif
	if (expected == 0)
	{
		if (undamaged == 0)
		{
			writeUserFile(userMapFile("Damaged.map"), s_makeMap(ScriptsWriter()));
			startGame(userMapFile("Damaged.map"), kFrames, &undamaged);
			leaveGame();
		}
		expected = undamaged;
	}
	if (crc == expected)
		return;
	char text[96];
	std::snprintf(text, sizeof(text), "its logic CRC is 0x%08X, not 0x%08X", crc, expected);
	fail(text);
}

void runAimedCase(int n, Counts &counts)
{
	const Aimed &aimed = aimedCases()[n];
	beginCase("aimed " + std::to_string(n) + ": " + aimed.what);
	std::string map = s_makeMap(ScriptsWriter());
	aimed.edit(map);
	// No map at all: a name without a file, as a replay of another's map gives.
	const AsciiString path = userMapFile(map.empty() ? "Missing.map" : "Damaged.map");
	if (!map.empty())
		writeUserFile(path, map);
	UnsignedInt crc = 0;
	const Map got = startMap(path, counts, &crc);
	if ((got == Map::plays) != (aimed.expected == Map::plays))
		fail(got == Map::plays ? "a damaged map was played" : "a map was refused");
	else if (aimed.expected == Map::unlisted && got != Map::unlisted)
		fail("a map that cannot be read is in the list");
	else if (got == Map::plays)
	{
		checkGame(aimed.what, crc);
		if (TheMapCache->findMap(path) == nullptr)
			fail("a map that is played is not in the list");
	}
	AsciiString cacheFile = TheMapCache->getUserMapDir();
	cacheFile.concat("\\MapCache.ini");
	if (readGameFile(cacheFile).find(kInjected) != std::string::npos)
		fail("a map wrote lines of its own into MapCache.ini");
	endCase();
}

/// The megabytes of the cells of the play areas MAP gives (34 bytes each were
/// measured). The Windows game plays 66 million of them, so a damaged number
/// that makes as many is no fault.
long playAreaMegabytes(const std::string &map)
{
	size_t data = 0;
	uint32_t size = 0;
	if (!findChunk(map, "HeightMapData", 0, data, size) || size < 16 || data + size > map.size())
		return 0;
	long long width = 0, height = 0;
	const uint32_t count = std::min(get32(map, data + 12), (size - 16) / 8);
	for (uint32_t i = 0; i < count; ++i)
	{
		width = std::max<long long>(width, int32_t(get32(map, data + 16 + i * 8)));
		height = std::max<long long>(height, int32_t(get32(map, data + 20 + i * 8)));
	}
	// More than the engine takes are refused: nothing is made of them.
	const long long most = 4LL * MAX_MAP_AREA;
	return width == 0 || height > most / width ? 0 : long(width * height * 40 / (1024 * 1024));
}

void runMapCase(Random &r, int n, Counts &counts)
{
	AsciiString source;
	const std::string plain = r.chance(2) && !s_retail ? s_makeMap([](ChunkWriter &w) { simpleScripts(w); }) : plainMap(r, &source);
	static const CompressionType types[] = { COMPRESSION_REFPACK, COMPRESSION_NOXLZH, COMPRESSION_ZLIB5, COMPRESSION_BTREE, COMPRESSION_HUFF };
	const bool compress = r.chance(3);
	const CompressionType type = compress ? types[r.below(5)] : COMPRESSION_NONE;
	std::string data = packed(plain, type), what;
	long cells = 0;
	if (compress && !r.chance(3))	// the compressed bytes
	{
		Marks header;
		for (size_t i = 0; i < 24; i += 4)
			header.push_back(i);
		what = std::string(CompressionManager::getCompressionNameByType(type)) + " " + damage(r, data, header);
	}
	else	// what is in them
	{
		std::string inner = plain;
		const Marks marks = chunkMarks(inner);
		for (size_t i = 0, times = 1 + r.below(3) / 2; i < times; ++i)
			what += (i ? "; " : "") + damage(r, inner, marks);
		data = inner.empty() ? inner : packed(inner, type);
		cells = playAreaMegabytes(inner);
	}
	beginCase("map " + std::to_string(n) + ": " + (source.isEmpty() ? "" : std::string(source.str()) + ": ") + what);
	s_caseMegabytes += cells;
	const AsciiString path = userMapFile("Damaged.map");
	writeUserFile(path, data);
	startMap(path, counts);
	endCase();
}

/// A map of the install's as it is, with its scripts, map.ini and map.str: no
/// check of the readers may refuse it.
void runGoodCase(int n, Counts &counts)
{
	const AsciiString path = s_retailMaps[n];
	beginCase("good " + std::to_string(n) + ": " + path.str());
	if (startGame(path, kFrames))
		++counts.played;
	else
	{
		++counts.refused;
		fail("a map of the game's own was refused");
	}
	leaveGame();
	endCase();
}

bool playCase(Counts &counts, const AsciiString &path, UnsignedInt *crc = nullptr)
{
	const bool played = startGame(path, kFrames, crc);
	++(played ? counts.played : counts.refused);
	return played;
}

// Script arguments: any value of the parameter's type.
const char *const kNames[] = { "", "team", "teamThePlayer", "ThePlayer", "NativeWaypointA", "NativeWaypointB", "Player_1_Start", "NativeArea",
	"NativeWater", "NativeTestObject", "NativeTestProp", "NativeUnit", "NativeFlag", "NativeCounter", "NativeScript0", "NativeScript1", "NativeGroup",
	"<This Player>", "<This Team>", "<Local Player>", "<This Object>", "<Any Unit>", "FactionNative", "Upgrade_NativeArmor", "SCIENCE_NativeTest", "Nothing at all",
	"MAP:NoSuchText", "Arial - Size: 12 [Bold]", "Arial", "%s%s%s%n", "Enemy", "PLY_THE_PLAYER" };

int32_t oddInt(Random &r)
{
	static const int32_t values[] = { 0, 1, 2, 3, 5, 12, 30, 63, 64, 100, 255, 256, 1000, 65535, 65536, -1, -2, -100, 0x7FFFFFFF, int32_t(0x80000000) };
	return r.chance(3) ? int32_t(r.next()) : values[r.below(sizeof(values) / sizeof(values[0]))];
}

float oddReal(Random &r)
{
	static const uint32_t bits[] = { 0x7F800000u, 0x7FC00000u, 0xFF800000u, 0x7E967699u, 0x00000001u };
	static const float values[] = { 0.0f, 1.0f, -1.0f, 0.5f, 100.0f, 1000.0f, -1000.0f, 1e6f, 3.14159f };
	if (r.chance(4))
	{
		float v;
		std::memcpy(&v, &bits[r.below(5)], 4);
		return v;
	}
	return values[r.below(9)];
}

void writeParameter(ChunkWriter &w, Random &r, Parameter::ParameterType type)
{
	w.i32(type);
	if (type == Parameter::COORD3D)
	{
		for (int i = 0; i < 3; ++i)
			w.real(r.chance(2) ? float(r.below(120)) : oddReal(r));
		return;
	}
	w.i32(type == Parameter::BOOLEAN && !r.chance(4) ? int32_t(r.below(2)) : oddInt(r));
	w.real(oddReal(r));
	w.string(r.chance(12) ? std::string(400 + r.below(3000), 'N') : kNames[r.below(sizeof(kNames) / sizeof(kNames[0]))]);
}

#if RTS_GENERALS
/// Generals' templates have the editor's name only, and its files give a
/// call's number without its name.
const bool kCallNames = false;
const unsigned short kConditionVersion = 3, kActionVersion = 1;
template <class T>
const AsciiString &callName(const T *call) { return call->m_name; }
#else
const bool kCallNames = true;
const unsigned short kConditionVersion = 4, kActionVersion = 2;
template <class T>
const AsciiString &callName(const T *call) { return call->m_internalName; }
#endif

template <class T>
void writeCall(ChunkWriter &w, Random &r, const char *chunk, unsigned short version, const T *call, int32_t index)
{
	w.openChunk(chunk, version);
	w.i32(index);
	if (kCallNames)
		w.nameKey(callName(call).str());
	w.i32(call->getNumParameters());
	for (Int i = 0; i < call->getNumParameters(); ++i)
		writeParameter(w, r, call->getParameterType(i));
	w.closeChunk();
}

bool usable(const AsciiString &name)
{
	return !name.isEmpty() && name.compareNoCase("(placeholder)") != 0;
}

void openScript(ChunkWriter &w, const char *name, bool subroutine, int32_t delay)
{
	w.openChunk("Script", 2);
	w.string(name);
	w.string("");
	w.string("");
	w.string("");
	w.byte(1); // active
	w.byte(0); // one shot
	w.byte(1);
	w.byte(1);
	w.byte(1);
	w.byte(subroutine);
	w.i32(delay);
}

void conditionTrue(ChunkWriter &w, Random &r)
{
	w.openChunk("OrCondition", 1);
	writeCall(w, r, "Condition", kConditionVersion, TheScriptEngine->getConditionTemplate(Condition::CONDITION_TRUE), Condition::CONDITION_TRUE);
	w.closeChunk();
}

/// One script of each shape (a group, a condition, actions for both outcomes).
std::string simpleScripts(ChunkWriter &w)
{
	Random r(1);
	w.openChunk("ScriptGroup", 2);
	w.string("NativeGroup");
	w.byte(1);
	w.byte(0);
	openScript(w, "NativeScript0", false, 0);
	conditionTrue(w, r);
	writeCall(w, r, "ScriptAction", kActionVersion, TheScriptEngine->getActionTemplate(ScriptAction::SET_FLAG), ScriptAction::SET_FLAG);
	writeCall(w, r, "ScriptActionFalse", kActionVersion, TheScriptEngine->getActionTemplate(ScriptAction::SET_COUNTER), ScriptAction::SET_COUNTER);
	w.closeChunk();
	w.closeChunk();
	openScript(w, "NativeScript1", false, 0);
	w.openChunk("OrCondition", 1);
	writeCall(w, r, "Condition", kConditionVersion, TheScriptEngine->getConditionTemplate(Condition::COUNTER), Condition::COUNTER);
	writeCall(w, r, "Condition", kConditionVersion, TheScriptEngine->getConditionTemplate(Condition::FLAG), Condition::FLAG);
	w.closeChunk();
	writeCall(w, r, "ScriptAction", kActionVersion, TheScriptEngine->getActionTemplate(ScriptAction::MOVE_NAMED_UNIT_TO), ScriptAction::MOVE_NAMED_UNIT_TO);
	writeCall(w, r, "ScriptAction", kActionVersion, TheScriptEngine->getActionTemplate(ScriptAction::CREATE_OBJECT), ScriptAction::CREATE_OBJECT);
	w.closeChunk();
	return std::string();
}

/// Calls whose number of parameters, or a parameter, is not what the engine
/// wrote: more than a call can hold is no script of the game's, a wrong number
/// within that is (Zero Hour drops the call, Generals fits it to its template).
struct AimedCall
{
	const char *what;
	bool plays;
	const char *chunk;	///< Condition, ScriptAction or ScriptActionFalse
	unsigned short version;	///< 0 for this game's
	int32_t index;
	int parms;	///< kOwn: those of its template
	Parameter::ParameterType type;
	int32_t value;	///< each parameter's number, or the bits of a coordinate's
};
const int kOwn = -1000;
// Zero Hour refuses a map whose conditions and actions have fewer than no
// parameters, and an old condition of any but two (upstream's #3578); Generals
// plays them.
#if RTS_GENERALS
const bool kLenientCounts = true;
#else
const bool kLenientCounts = false;
#endif
const AimedCall kAimedCalls[] = {
	{ "a condition of 200 parameters", false, "Condition", 0, Condition::FLAG, 200, Parameter::INT, 0 },
	{ "a condition of -1 parameters", kLenientCounts, "Condition", 0, Condition::FLAG, -1, Parameter::INT, 0 },
	{ "an action of 200 parameters", false, "ScriptAction", 0, ScriptAction::SET_FLAG, 200, Parameter::INT, 0 },
	{ "a false outcome's action of 200 parameters", false, "ScriptActionFalse", 0, ScriptAction::SET_FLAG, 200, Parameter::INT, 0 },
	{ "an old condition with no room for one more", false, "Condition", 1, Condition::TEAM_INSIDE_AREA_PARTIALLY, 12, Parameter::INT, 0 },
	{ "an old condition of one parameter", false, "Condition", 1, Condition::TEAM_INSIDE_AREA_PARTIALLY, 1, Parameter::INT, 0 },
	{ "an old condition as it should be", true, "Condition", 1, Condition::TEAM_INSIDE_AREA_PARTIALLY, 2, Parameter::INT, 0 },
	{ "an old condition of three parameters", kLenientCounts, "Condition", 1, Condition::TEAM_INSIDE_AREA_PARTIALLY, 3, Parameter::INT, 0 },
	{ "an old condition of four parameters", kLenientCounts, "Condition", 1, Condition::TEAM_INSIDE_AREA_PARTIALLY, 4, Parameter::INT, 0 },
	{ "a kind of object past the last", false, "ScriptAction", 0, ScriptAction::SET_FLAG, 1, Parameter::KIND_OF_PARAM, 10000000 },
	{ "a kind of object of -100000", false, "ScriptAction", 0, ScriptAction::SET_FLAG, 1, Parameter::KIND_OF_PARAM, -100000 },
	{ "a place of 1e30", true, "ScriptAction", 0, ScriptAction::SET_FLAG, 1, Parameter::COORD3D, int32_t(kHuge) },
	{ "a place that is no number", true, "ScriptAction", 0, ScriptAction::SET_FLAG, 1, Parameter::COORD3D, int32_t(kNaN) },
#if !RTS_GENERALS
	{ "a camera shake at a waypoint there is not", true, "ScriptAction", 0, ScriptAction::CAMERA_ADD_SHAKER_AT, kOwn, Parameter::INT, 0 },
#endif
	{ "a condition without its parameters", true, "Condition", 0, Condition::COUNTER, 0, Parameter::INT, 0 },
	{ "an action without its parameters", true, "ScriptAction", 0, ScriptAction::CREATE_OBJECT, 0, Parameter::INT, 0 },
	{ "a false outcome's action without its parameters", true, "ScriptActionFalse", 0, ScriptAction::CREATE_OBJECT, 0, Parameter::INT, 0 },
	{ "a condition of more parameters than it takes", true, "Condition", 0, Condition::FLAG, 12, Parameter::INT, 0 },
	{ "an action of more parameters than it takes", true, "ScriptAction", 0, ScriptAction::SET_FLAG, 12, Parameter::INT, 0 },
};
const int kAimedCallCount = int(sizeof(kAimedCalls) / sizeof(kAimedCalls[0]));

void runAimedCall(int n, Counts &counts)
{
	const AimedCall &aimed = kAimedCalls[n];
	const bool condition = std::strcmp(aimed.chunk, "Condition") == 0, otherwise = std::strcmp(aimed.chunk, "ScriptActionFalse") == 0;
	const std::string map = s_makeMap([&](ChunkWriter &w) {
		Random r(1);
		const auto call = [&] {
			w.openChunk(aimed.chunk, aimed.version ? aimed.version : condition ? kConditionVersion : kActionVersion);
			w.i32(aimed.index);
			if (kCallNames && aimed.version == 0)
				w.nameKey(condition ? callName(TheScriptEngine->getConditionTemplate(aimed.index)).str() : callName(TheScriptEngine->getActionTemplate(aimed.index)).str());
			const int parms = aimed.parms != kOwn ? aimed.parms : TheScriptEngine->getActionTemplate(aimed.index)->getNumParameters();
			w.i32(parms);
			for (int i = 0; i < parms; ++i)
			{
				const Parameter::ParameterType type = aimed.parms != kOwn ? aimed.type : TheScriptEngine->getActionTemplate(aimed.index)->getParameterType(i);
				w.i32(type);
				if (type == Parameter::COORD3D)
				{
					w.i32(aimed.value), w.i32(aimed.value), w.i32(aimed.value);
					continue;
				}
				w.i32(aimed.value);
				w.real(0);
				w.string("");
			}
			w.closeChunk();
		};
		openScript(w, "NativeScript0", false, 0);
		if (condition || otherwise)
		{
			w.openChunk("OrCondition", 1);
			if (condition)
				call();
			else
				writeCall(w, r, "Condition", kConditionVersion, TheScriptEngine->getConditionTemplate(Condition::CONDITION_FALSE), Condition::CONDITION_FALSE);
			w.closeChunk();
		}
		else
			conditionTrue(w, r);
		if (!condition)
			call();
		w.closeChunk();
	});
	beginCase("scripts " + std::to_string(n) + ": " + aimed.what);
	const AsciiString path = userMapFile("Damaged.map");
	writeUserFile(path, map);
	UnsignedInt crc = 0;
	const bool played = playCase(counts, path, &crc);
	if (played != aimed.plays)
		fail(aimed.plays ? "a map was refused" : "a damaged map was played");
	leaveGame();
	if (played && aimed.plays)
		checkGame(aimed.what, crc);
	endCase();
}

/// MAP cut short, and the sizes with it, AT bytes into the data of CHUNK.
void endIn(std::string &map, const char *chunk, size_t at, const std::vector<const char *> &parents = {})
{
	size_t data = 0;
	uint32_t size = 0;
	if (!findChunk(map, chunk, 0, data, size))
	{
		fail("the synthetic map has no such chunk");
		return;
	}
	map.resize(data + size);
	editChunk(map, chunk, 0, [=](std::string &d) { d.resize(at); }, parents);
}

/// Maps with scripts that the file ends after (batch 50b): what was read is
/// freed, and not the next map's.
void runScriptFiles(Counts &counts)
{
	const AsciiString path = userMapFile("Damaged.map");
	const auto refused = [&](const char *what, const std::string &map) {
		beginCase(std::string("scripts: ") + what);
		writeUserFile(path, map);
		if (playCase(counts, path))
			fail("a damaged map was played");
		leaveGame();
		endCase();
	};
	std::string map = s_makeMap([](ChunkWriter &w) { simpleScripts(w); });
	endIn(map, "ScriptAction", (kCallNames ? 12 : 8) + 4 + 2);
	refused("a file that ends in a parameter's number", map);

	// This one's script makes an object, so a game with it is another.
	map = s_makeMap([](ChunkWriter &w) {
		Random r(1);
		openScript(w, "NativeScript0", false, 0);
		conditionTrue(w, r);
		w.openChunk("ScriptAction", kActionVersion);
		w.i32(ScriptAction::CREATE_OBJECT);
		if (kCallNames)
			w.nameKey("CREATE_OBJECT");
		w.i32(4);
		w.i32(Parameter::OBJECT_TYPE), w.i32(0), w.real(0), w.string("NativeTestObject");
		w.i32(Parameter::TEAM), w.i32(0), w.real(0), w.string("teamThePlayer");
		w.i32(Parameter::COORD3D), w.real(50), w.real(50), w.real(0);
		w.i32(Parameter::ANGLE), w.i32(0), w.real(0), w.string("");
		w.closeChunk();
		w.closeChunk();
	});
	std::string ends = map;
	endIn(ends, "GlobalLighting", 10);
	refused("a file with scripts that ends in the light", ends);
	// The scripts are read, and the file ends in others before their sides have them.
	size_t listsAt = 0, sidesAt = 0;
	uint32_t listsSize = 0, sidesSize = 0;
	if (findChunk(map, "PlayerScriptsList", 0, listsAt, listsSize))
	{
		const std::string lists = map.substr(listsAt - 10, 10 + listsSize);
		editChunk(map, "SidesList", 0, [&](std::string &data) { data += lists; });
	}
	if (findChunk(map, "SidesList", 0, sidesAt, sidesSize))
		map.resize(sidesAt + sidesSize - 5);
	refused("a file with scripts twice that ends in the second", map);

	map = s_makeMap(ScriptsWriter());
	size_t sides = 0, scripts = 0;
	uint32_t size = 0;
	if (!findChunk(map, "SidesList", 0, sides, size) || !findChunk(map, "PlayerScriptsList", 0, scripts, size))
		fail("the synthetic map has no such chunk");
	editChunk(map, "SidesList", 0, [=](std::string &data) { data.resize(scripts - 10 - sides); });
	beginCase("scripts: a map without any, after one");
	writeUserFile(path, map);
	UnsignedInt crc = 0;
	const bool played = playCase(counts, path, &crc);
	leaveGame();
	if (!played)
		fail("a map was refused");
	else
		checkGame("", crc);
	endCase();
}

// Pathfinder::worldToGrid, as newestMessage.
void gridOf(Pathfinder &pathfinder, const Coord3D *place, ICoord2D *cell);
template <auto WorldToGrid> struct GridAccess
{
	friend void gridOf(Pathfinder &pathfinder, const Coord3D *place, ICoord2D *cell) { (pathfinder.*WorldToGrid)(place, cell); }
};
template struct GridAccess<&Pathfinder::worldToGrid>;

/// Places far off the map and none at all, given to what takes one in a running
/// game (batch 50b): no cell or the one whose number the Windows game's
/// conversions and sums wrap to, and no undefined result (UBSan).
void runPlaceChecks(const AsciiString &map)
{
	if (!startGame(map, kFrames))
	{
		fail("no game for the places");
		return;
	}
	beginCase("places: cells");
	// 2^32 cells off: the conversion to an Int keeps the low 32 bits.
	const Coord3D wrapped = { 10.0f * 4294967296.0f, -20.0f * 4294967296.0f, 0.0f };
	ICoord2D cell = { 1, 1 };
	gridOf(*TheAI->pathfinder(), &wrapped, &cell);
	if (cell.x != 0 || cell.y != 0)
		fail("not the cell that VC6's conversion gives");
	const float far[] = { 2e7f, -2e7f, 21474836.0f, 3e9f, -3e9f, 1e30f, -1e30f, HUGE_VALF };
	for (const float x : far)
	{
		const Coord3D place = { x, -x, 0.0f };
		ICoord2D radar;
		TheRadar->worldToRadar(&place, &radar);
		if (radar.x < 0 || radar.x >= RADAR_CELL_WIDTH || radar.y < 0 || radar.y >= RADAR_CELL_HEIGHT)
			fail("a place off the radar");
		for (const float radius : { 0.0f, 50.0f, 400.0f })
		{
			ThePartitionManager->doShroudReveal(x, x, radius, PlayerMaskType(1));
			ThePartitionManager->undoShroudReveal(x, x, radius, PlayerMaskType(1));
			ThePartitionManager->doThreatAffect(x, 50.0f, radius, 1, PlayerMaskType(1));
			ThePartitionManager->undoThreatAffect(x, 50.0f, radius, 1, PlayerMaskType(1));
		}
	}
	endCase();

	beginCase("places: an object's");
	Object *const object = TheGameLogic->getFirstObject();
	const Coord3D before = *object->getPosition();
	for (const float x : far)
	{
		const Coord3D place = { x, 50.0f, 0.0f };
		object->setPosition(&place);
		if (!object->isOffMap())
			fail("an object far off the map is on it");
	}
	object->setPosition(&before);
	endCase();

	beginCase("places: the pathfinder's");
	Pathfinder &pathfinder = *TheAI->pathfinder();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		const Coord3D was = *obj->getPosition();
		for (const float x : far)
		{
			Coord3D place = { x, -x, 0.0f };
			obj->setPosition(&place);
			pathfinder.createAWallFromMyFootprint(obj);
			pathfinder.removeWallFromMyFootprint(obj);
			if (obj->getAIUpdateInterface() == nullptr)
				continue;
			pathfinder.updateAircraftGoal(obj, &place);
			pathfinder.removeGoal(obj);
			pathfinder.updateGoal(obj, &place, LAYER_GROUND);
			pathfinder.removeGoal(obj);
			pathfinder.updatePos(obj, &place);
			pathfinder.adjustDestination(obj, obj->getAIUpdateInterface()->getLocomotorSet(), &place);
			// A group's place far off, the unit's own on the map.
			const Coord3D group = { x, -x, 0.0f };
			Coord3D own = was;
			obj->setPosition(&was);
			pathfinder.adjustDestination(obj, obj->getAIUpdateInterface()->getLocomotorSet(), &own, &group);
		}
		obj->setPosition(&was);
		if (obj->getAIUpdateInterface())
			pathfinder.updatePos(obj, &was);
	}
	for (const Int cellAt : { INT_MIN, 2147483520 }) // the last cell a Real gives
		pathfinder.clearCellForDiameter(FALSE, cellAt, cellAt, LAYER_GROUND, 3);
	endCase();

	beginCase("places: an object's that are none");
	// VC6's "less than" is true of what is no number: within the map (and gone
	// with the next update, as anywhere else).
	const Coord3D none = { std::nanf(""), before.y + 20.0f, 0.0f };
	object->setPosition(&none);
	if (object->isOffMap())
		fail("an object nowhere is off the map, which VC6's compares do not say");
	endCase();

	beginCase("places: an object's in a trigger area");
	// 2^32 off: in the area around 0 for VC6's conversion, which keeps the low
	// 32 bits.
	{
		PolygonTrigger *const around = newInstance(PolygonTrigger)(4);
		for (const ICoord3D &point : { ICoord3D{ -60, -60, 0 }, ICoord3D{ 60, -60, 0 }, ICoord3D{ 60, 60, 0 }, ICoord3D{ -60, 60, 0 } })
			around->addPoint(point);
		PolygonTrigger::addPolygonTrigger(around); // goes with the map
		Object *mover = TheGameLogic->getFirstObject();
		while (mover && (mover->isKindOf(KINDOF_IMMOBILE) || mover->getAIUpdateInterface() == nullptr))
			mover = mover->getNextObject();
		if (mover)
		{
			const Coord3D was = *mover->getPosition(), off = { 4294967296.0f, -4294967296.0f, 0.0f };
			const Bool wasIn = mover->isInside(around);
			mover->setPosition(&off);
			if (wasIn || !mover->isInside(around))
				fail("an object 2^32 off the map is not in the area that VC6's conversion gives");
			mover->setPosition(&was);
		}
		else
			fail("nothing moves into an area");
	}
	endCase();

	beginCase("places: an object larger than the cells' numbers");
	const GeometryInfo geometry = object->getGeometryInfo();
	GeometryInfo huge = geometry;
	huge.set(GEOMETRY_CYLINDER, FALSE, 10.0f, 4.0e6f, 4.0e6f);
	object->setPosition(&before);
	// (A tenth of the limit: the cells off the map are not gone through one by one.)
	alarm(std::max(1u, s_caseSeconds / 10));
	object->setGeometryInfo(huge);
	ThePartitionManager->update(); // which finds the cells it is in
	object->setGeometryInfo(geometry);
	ThePartitionManager->update();
	endCase();

	beginCase("places: a move from one");
	std::vector<ObjectID> movers;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		if (obj->getAIUpdateInterface())
			movers.push_back(obj->getID());
	if (movers.empty())
		fail("nothing moves");
	for (const float x : far)
		for (const ObjectID id : movers)
			for (int order = 0; order < 2; ++order)
				if (Object *const obj = TheGameLogic->findObjectByID(id))
				{
					const Coord3D place = { x, 50.0f, 0.0f }, push = { 0.1f, 0.0f, 0.0f };
					obj->setPosition(&place);
					if (obj->getPhysics())
						obj->getPhysics()->applyMotiveForce(&push);
					obj->getAIUpdateInterface()->aiMoveToPosition(&before, CMD_FROM_AI);
					TheGameEngine->update(); // may end it; the second order finds it moving
				}
	endCase();

	beginCase("places: a trigger area's");
	PolygonTrigger *const area = newInstance(PolygonTrigger)(4);
	if (area->getPoint(0) == nullptr || area->getPoint(0)->x != 0)
		fail("an area without points has no first one");
	for (const ICoord3D &point : { ICoord3D{ -2147483647, -2147483647, 0 }, ICoord3D{ 2147483647, 0, 0 }, ICoord3D{ 0, 2147483647, 0 } })
		area->addPoint(point);
	Coord3D center;
	area->getCenterPoint(&center);
	// The width wraps to -2, the sums to 0: half of each, and the radius is of those.
	if (center.x != 0.0f || center.y != 0.0f || area->getRadius() != std::sqrt(1.0f + 0.0f))
		fail("an area from end to end is not what the wrapped numbers give");
	ICoord3D point = { 1000000, 1000000, 0 };
	area->pointInTrigger(point);
	deleteInstance(area);
	PolygonTrigger *const corner = newInstance(PolygonTrigger)(4);
	for (int i = 0; i < 3; ++i)
		corner->addPoint(ICoord3D{ 2147483647, 2147483647, 0 });
	corner->getCenterPoint(&center);
	// The bounds begin at 0x7ffff0 (updateBounds).
	const Real wrappedCenter = Int(0x7ffff0u + 0x7fffffffu) / 2.0f;
	if (center.x != wrappedCenter || center.y != wrappedCenter)
		fail("a far area's center is not what the wrapped sums give");
	deleteInstance(corner);
	endCase();

	beginCase("places: a line's");
	IRegion2D window = { { 0, 0 }, { 100, 100 } };
	for (const Int x : { 2147483647, -2147483647 - 1, 1500000000, -1500000000 })
		for (const Int y : { 50, 2147483647, -2147483647 - 1 })
		{
			ICoord2D from = { 50, 50 }, to = { x, y }, clippedFrom, clippedTo;
			ClipLine2D(&from, &to, &clippedFrom, &clippedTo, &window);
		}
	endCase();
	leaveGame();
}

void runScriptsCase(Random &r, int n, Counts &counts)
{
	if (n < kAimedCallCount)
		return runAimedCall(n, counts);
	n -= kAimedCallCount;
	std::string what;
	const std::string map = s_makeMap([&r, &what, n](ChunkWriter &w) {
		for (int s = 0; s < 4; ++s)
		{
			// The actions in turn, so every one is run; the conditions too.
			const Int action = Int(size_t(n * 4 + s) % ScriptAction::NUM_ITEMS), condition = Int(size_t(n * 4 + s) % Condition::NUM_ITEMS);
			const ActionTemplate *a = TheScriptEngine->getActionTemplate(action);
			const ConditionTemplate *c = TheScriptEngine->getConditionTemplate(condition);
			openScript(w, ("NativeScript" + std::to_string(s)).c_str(), r.chance(8), r.chance(8) ? oddInt(r) : 0);
			w.openChunk("OrCondition", 1);
			if (usable(callName(c)))
				writeCall(w, r, "Condition", kConditionVersion, c, condition), what += std::string(" ") + callName(c).str();
			w.closeChunk();
			conditionTrue(w, r);
			if (usable(callName(a)))
			{
				what += std::string(" ") + callName(a).str();
				writeCall(w, r, "ScriptAction", kActionVersion, a, action);
				writeCall(w, r, "ScriptActionFalse", kActionVersion, a, action);
			}
			w.closeChunk();
		}
	});
	beginCase("scripts " + std::to_string(n + kAimedCallCount) + ":" + what);
	const AsciiString path = userMapFile("Damaged.map");
	writeUserFile(path, map);
	playCase(counts, path);
	leaveGame();
	endCase();
}

// The newest message on the screen (a protected member: an explicit
// instantiation may name it).
const UnicodeString &newestMessage(InGameUI &ui);
template <auto Messages> struct MessagesAccess
{
	friend const UnicodeString &newestMessage(InGameUI &ui) { return (ui.*Messages)[0].fullText; }
};
template struct MessagesAccess<&InGameUI::m_uiMessages>;

const char kMapIni[] =
	"; a map's own data\r\n"
	"Locomotor MapWheels\r\n"
	"  Surfaces = GROUND\r\n"
	"  Speed = 25\r\n"
	"  TurnRate = 90\r\n"
	"  Acceleration = 50\r\n"
	"End\r\n"
	"Object NativeTestObject\r\n"
	"  Locomotor = SET_NORMAL MapWheels\r\n"
	"  KindOf = SELECTABLE CAN_ATTACK VEHICLE SCORE\r\n"
	"  VisionRange = 150.0\r\n"
	"  BuildCost = 500\r\n"
	"  BuildTime = 10.0\r\n"
	"  ReplaceModule ModuleTag_02\r\n"
	"    Body = ActiveBody ModuleTag_Override02\r\n"
	"      MaxHealth = 600.0\r\n"
	"      InitialHealth = 600.0\r\n"
	"    End\r\n"
	"  End\r\n"
	"  Geometry = CYLINDER\r\n"
	"  GeometryMajorRadius = 12.0\r\n"
	"  GeometryHeight = 9.0\r\n"
	"End\r\n"
	"Weapon NativeGun\r\n"
	"  PrimaryDamage = 20.0\r\n"
	"  AttackRange = 150.0\r\n"
	"  DelayBetweenShots = Min:100 Max:500\r\n"
	"  WeaponBonus = VETERAN DAMAGE 110%\r\n"
	"End\r\n"
	"Locomotor NativeWheels\r\n"
	"  Speed = 40\r\n"
	"  TurnRate = 180\r\n"
	"  Acceleration = 60\r\n"
	"End\r\n"
	"GameData\r\n"
	"  Gravity = -64\r\n"
	"  MaxParticleCount = 500\r\n"
	"End\r\n"
	"MiscAudio\r\n"
	"End\r\n";

const char kMapStr[] =
	"// a map's own texts\r\n"
	"MAP:Hello\r\n"
	"\"Welcome, %s: 100%% of it\"\r\n"
	"END\r\n"
	"\r\n"
	"MAP:Spoken\r\n"
	"\"Line one\\nline two\" NativeWave01\r\n"
	"END\r\n";

void runIniCase(Random &r, int n, Counts &counts)
{
	std::string ini = kMapIni, str = kMapStr, map, what;
	if (s_retail)
	{
		// A map of the install's with a map.ini or map.str of its own.
		AsciiString source;
		for (int tries = 0; tries < 200; ++tries)
		{
			map = plainMap(r, &source);
			std::string folder = source.str();
			folder.resize(folder.find_last_of("\\/") + 1);
			ini = readGameFile(AsciiString((folder + "map.ini").c_str()));
			str = readGameFile(AsciiString((folder + "map.str").c_str()));
			if (!ini.empty() || !str.empty())
				break;
		}
		what = std::string(source.str()) + ": ";
		if (str.empty())
			str = kMapStr;
	}
	else
		map = plainMap(r);
	// The first synthetic cases are fixed ones: a map.ini as it should be (the
	// next game must not keep its locomotor), one with an object, not on the
	// map, that has an AI and no body, one whose object is larger than any map;
	// then texts.
	const int fixed = s_retail || n > 13 ? -1 : n;
	UnsignedInt crc = 0;
	if (fixed == 0)
		what += "as it should be";
	else if (fixed == 1)
		ini += "Object NativeNoBody\r\n  AddModule\r\n    Behavior = AIUpdateInterface ModuleTag_01\r\n    End\r\n  End\r\nEnd\r\n", what += "an AI and no body";
	// One that is on the map ends the Windows game: no CRC to compare with.
	else if (fixed == 11)
	{
		ini += "Object NativeBodylessAI\r\n  AddModule\r\n    Behavior = AIUpdateInterface ModuleTag_01\r\n    End\r\n  End\r\nEnd\r\n", what += "an AI and no body on the map";
		const std::string name = "NativeTestObject";
		map = s_makeMap(ScriptsWriter());
		const size_t object = map.rfind(name);
		map.replace(object, name.size(), "NativeBodylessAI");
	}
	else if (fixed == 2)
		ini += "Object NativeTestObject\r\n  GeometryMajorRadius = 500000.0\r\nEnd\r\n", what += "a radius of 500000";
	// A map.str's ends: inside a text, inside a wave's name, a name longer than
	// any, and a label that the count of the texts takes for a text.
	else if (fixed == 3)
		str = "MAP:Hello\r\n\"Welcome", what += "map.str ends in a text";
	else if (fixed == 4)
		str = "MAP:Hello\r\n\"Welcome\r\nto you\" Wave", what += "map.str ends in a wave's name";
	else if (fixed == 5)
		str = "MAP:Hello\r\n\"Welcome\r\nto you\" " + std::string(200000, 'W') + "\r\nEND\r\n", what += "a wave's name of 200000 characters";
	// A cave's number, which a list is made as long as: the map.ini's, a script's.
	else if ((fixed >= 8 && fixed <= 10) || fixed == 12)
	{
		ini = "Object NativeTestObject\r\n  AddModule\r\n    Behavior = CaveContain ModuleTag_Cave\r\n      CaveIndex = ";
		ini += std::string(fixed == 8 ? "90000000" : fixed == 10 ? "70000" : "1") + "\r\n    End\r\n  End\r\nEnd\r\n";
		what += fixed == 8 ? "a cave of number 90000000" : fixed == 10 ? "a cave of number 70000" : "a script gives a cave the number " + std::string(fixed == 9 ? "90000000" : "70000");
		if (fixed == 9 || fixed == 12)
			map = s_makeMap([&r, fixed](ChunkWriter &w) {
				openScript(w, "NativeScript0", false, 0);
				conditionTrue(w, r);
				w.openChunk("ScriptAction", kActionVersion);
				w.i32(ScriptAction::SET_CAVE_INDEX);
				if (kCallNames)
					w.nameKey("SET_CAVE_INDEX");
				w.i32(2);
				w.i32(Parameter::UNIT), w.i32(0), w.real(0), w.string("NativeUnit");
				w.i32(Parameter::INT), w.i32(fixed == 9 ? 90000000 : 70000), w.real(0), w.string("");
				w.closeChunk();
				w.closeChunk();
			});
	}
	// What the parser had made of a refused map.ini is freed (the sanitizers' tree).
	else if (fixed == 13)
		ini = "Locomotor NativeNewWheels\r\n  Speed = fast\r\nEnd\r\n", what += "a new locomotor whose speed is no number";
	else if (fixed == 7)
		str = "MAP:Hello\r\n\"" + std::string(10239, 'T') + "\r\nMAP:Next\r\n\"" + std::string(30000, 'T') + "\r\n", what += "texts longer than any";
	else if (fixed == 6)
	{
		what += "labels that are a quote";
		// The count takes every other END for a part of the text that a label opens, and adds 500.
		for (int i = 0; i < 1400; ++i)
			str += "\"" + std::to_string(i) + "\r\nEND\r\n";
	}
	else if (!ini.empty() && r.chance(2))
		for (size_t i = 0, times = 1 + r.below(2); i < times; ++i)
			what += "map.ini: " + damageText(r, ini) + "; ";
	else
		for (size_t i = 0, times = 1 + r.below(2); i < times; ++i)
			what += "map.str: " + damageText(r, str) + "; ";
	beginCase("ini " + std::to_string(n) + ": " + what);
	const AsciiString path = userMapFile("Damaged.map");
	writeUserFile(path, map);
	writeUserFile(userMapFile("map.ini"), ini);
	writeUserFile(userMapFile("map.str"), str);
	AsciiString key = path;
	key.toLower();
	TheMapCache->erase(key);
	TheMapCache->updateCache();
	const bool played = playCase(counts, path, &crc);
	if (fixed >= 0 && played != (fixed != 13))
		fail(played ? "a broken map.ini was accepted" : "the game was not played");
	if ((fixed == 10 || fixed == 12) && played && TheCaveSystem->getTunnelTrackerForCaveIndex(70000) == nullptr)
		fail("the cave of number 70000 is another's");
	if (played)
	{
		// The map's texts, as its scripts show them.
		for (const char *label : { "MAP:Hello", "MAP:Spoken", "MAP:NoSuchText" })
		{
			for (const bool byLabel : { true, false })
			{
				if (byLabel)
					TheInGameUI->message(AsciiString(label));
				else
					TheInGameUI->message(TheGameText->fetch(label));
				// The "%s" in it is text: nobody passed an argument for one.
				if (fixed != 0 || label != std::string("MAP:Hello"))
					continue;
				AsciiString shown;
				shown.translate(newestMessage(*TheInGameUI));
				if (shown.compare("Welcome, %s: 100% of it") != 0)
					fail((std::string("the map's text is shown as '") + shown.str() + "'").c_str());
			}
			TheInGameUI->militarySubtitle(AsciiString(label), 30);
			TheInGameUI->removeMilitarySubtitle();
		}
	}
	leaveGame();
	if (fixed >= 0 && fixed != 11 && played)
		checkGame(fixed == 2 ? "a radius of 500000" : fixed < 8 ? kOwnMapIni : "a cave", crc);
	writeUserFile(userMapFile("map.ini"), std::string("; none\r\n"));
	writeUserFile(userMapFile("map.str"), std::string("// none\r\n"));
	endCase();
}

void runCacheCase(Random &r, int n, Counts &counts, const std::string &good, const AsciiString &cacheFile)
{
	std::string text = good;
	std::string what;
	for (size_t i = 0, times = 1 + r.below(3); i < times; ++i)
		what += damageText(r, text) + "; ";
	beginCase("cache " + std::to_string(n) + ": " + what);
	writeUserFile(cacheFile, text);
	// A fresh start of the game: the cache file is read once (INIMapCache
	// puts its entries into TheMapCache).
	MapCache *const kept = TheMapCache;
	TheMapCache = NEW MapCache;
	TheMapCache->updateCache();
	for (MapCache::iterator it = TheMapCache->begin(); it != TheMapCache->end(); ++it)
	{
		const MapMetaData &map = it->second;
		isValidMap(it->first, map.m_isMultiplayer);
		ICoord2D ul, lr;
		findDrawPositions(0, 0, 100, 100, map.m_extent, &ul, &lr);
		if (map.m_numPlayers < 0 || map.m_numPlayers > MAX_SLOTS)
			fail("a map in the list with more players than the game has");
		++counts.listed;
	}
	const bool found = TheMapCache->findMap(userMapFile("Damaged.map")) != nullptr;
	++(found ? counts.played : counts.refused);
	delete TheMapCache;
	TheMapCache = kept;
	endCase();
}

// ---------------------------------------------------------------- replays

/// A recorded game's bytes, and where its commands begin.
std::string s_replay;
size_t s_replayBody = 0;
Marks s_replayMarks;

void put(std::string &out, const void *data, size_t n) { out.append(static_cast<const char *>(data), n); }
template <class T> void put(std::string &out, T v) { put(out, &v, sizeof(v)); }

/// The end of the replay's header: GENREP, times and flags, texts, versions,
/// the game's options and the fields after them (RecorderClass::startRecording).
size_t replayHeaderEnd(const std::string &rep, Marks &marks)
{
	size_t at = 6 + 4 + 4 + 4 + 2 + MAX_SLOTS;
	auto wide = [&rep, &at]() {
		while (at + 2 <= rep.size() && (rep[at] != 0 || rep[at + 1] != 0))
			at += 2;
		at += 2;
	};
	marks = { 0, 6, 10, 14, 18, 20, at };
	wide();
	marks.push_back(at);
	at += 16; // the date (eight 16-bit numbers)
	marks.push_back(at);
	wide();
	wide();
	marks.push_back(at);
	at += 12;
	marks.push_back(at);
	at = rep.find('\0', at) + 1;	// the options
	marks.push_back(at);
	at = rep.find('\0', at) + 1;	// the local slot
	marks.push_back(at);
	at += 16;
	marks.push_back(at);
	return at;
}

void putArgument(std::string &out, Random &r, int type)
{
	static const int kIds[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 20, 50, 100, 1000, -1 };
	switch (type)
	{
	case ARGUMENTDATATYPE_INTEGER: put(out, oddInt(r)); break;
	case ARGUMENTDATATYPE_REAL: put(out, oddReal(r)); break;
	case ARGUMENTDATATYPE_BOOLEAN: put(out, uint8_t(r.chance(8) ? r.next() : r.below(2))); break;
	case ARGUMENTDATATYPE_OBJECTID:
	case ARGUMENTDATATYPE_DRAWABLEID:
	case ARGUMENTDATATYPE_TEAMID: put(out, r.chance(6) ? oddInt(r) : int32_t(kIds[r.below(16)])); break;
	case ARGUMENTDATATYPE_LOCATION:
		for (int i = 0; i < 3; ++i)
			put(out, r.chance(6) ? oddReal(r) : float(r.below(s_retail ? 2500 : 120)));
		break;
	case ARGUMENTDATATYPE_PIXEL: put(out, oddInt(r)), put(out, oddInt(r)); break;
	case ARGUMENTDATATYPE_PIXELREGION:
		for (int i = 0; i < 4; ++i)
			put(out, oddInt(r));
		break;
	case ARGUMENTDATATYPE_TIMESTAMP: put(out, uint32_t(r.next())); break;
	case ARGUMENTDATATYPE_WIDECHAR: put(out, uint16_t(r.next())); break;
	default: break;
	}
}

/// What the engine's own client puts into each command, loosely: a position,
/// objects and numbers in the orders the logic looks for.
std::vector<int> usualArguments(Random &r)
{
	static const std::vector<std::vector<int>> kinds = {
		{}, { ARGUMENTDATATYPE_LOCATION }, { ARGUMENTDATATYPE_OBJECTID }, { ARGUMENTDATATYPE_INTEGER },
		{ ARGUMENTDATATYPE_BOOLEAN, ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_OBJECTID },
		{ ARGUMENTDATATYPE_INTEGER, ARGUMENTDATATYPE_INTEGER, ARGUMENTDATATYPE_OBJECTID },
		{ ARGUMENTDATATYPE_INTEGER, ARGUMENTDATATYPE_LOCATION, ARGUMENTDATATYPE_INTEGER },
		{ ARGUMENTDATATYPE_INTEGER, ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_INTEGER },
		{ ARGUMENTDATATYPE_INTEGER, ARGUMENTDATATYPE_LOCATION, ARGUMENTDATATYPE_REAL },
		{ ARGUMENTDATATYPE_INTEGER, ARGUMENTDATATYPE_LOCATION, ARGUMENTDATATYPE_REAL, ARGUMENTDATATYPE_LOCATION },
		{ ARGUMENTDATATYPE_INTEGER, ARGUMENTDATATYPE_LOCATION, ARGUMENTDATATYPE_REAL, ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_INTEGER,
			ARGUMENTDATATYPE_OBJECTID },
		{ ARGUMENTDATATYPE_LOCATION, ARGUMENTDATATYPE_INTEGER }, { ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_LOCATION },
		{ ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_OBJECTID }, { ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_INTEGER },
		{ ARGUMENTDATATYPE_PIXELREGION }, { ARGUMENTDATATYPE_LOCATION, ARGUMENTDATATYPE_WIDECHAR, ARGUMENTDATATYPE_WIDECHAR },
		{ ARGUMENTDATATYPE_LOCATION, ARGUMENTDATATYPE_REAL, ARGUMENTDATATYPE_REAL, ARGUMENTDATATYPE_REAL, ARGUMENTDATATYPE_INTEGER,
			ARGUMENTDATATYPE_PIXEL } };
	if (!r.chance(8))
		return kinds[r.below(kinds.size())];
	std::vector<int> any;
	for (size_t i = 0, count = r.below(r.chance(6) ? 300 : 8); i < count; ++i)
		any.push_back(int(r.below(12)));
	return any;
}

/// A replay's commands: every type in turn, any arguments.
std::string commands(Random &r, int n)
{
	std::string out;
	static const int32_t kTypes[] = { GameMessage::MSG_NEW_GAME, GameMessage::MSG_CLEAR_GAME_DATA, GameMessage::MSG_BEGIN_NETWORK_MESSAGES,
		GameMessage::MSG_END_NETWORK_MESSAGES, 0, -1, 0x7FFFFFFF, 1, 50, 400 };
	const int last = GameMessage::MSG_ENABLE_RETALIATION_MODE + 4 - GameMessage::MSG_CREATE_SELECTED_GROUP;
	uint32_t frame = 1;
	for (int i = 0; i < 24; ++i)
	{
		const int32_t type = r.chance(24) ? kTypes[r.below(10)]
			: i % 3 == 0 ? int32_t(GameMessage::MSG_CREATE_SELECTED_GROUP)
						 : int32_t(GameMessage::MSG_CREATE_SELECTED_GROUP) + (n * 16 + i) % last;
		put(out, frame);
		put(out, type);
		put(out, int32_t(r.chance(8) ? oddInt(r) : int32_t(r.below(4))));
		std::vector<int> types = usualArguments(r);
		if (type == GameMessage::MSG_CREATE_SELECTED_GROUP && !r.chance(6))
			types = { ARGUMENTDATATYPE_BOOLEAN, ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_OBJECTID, ARGUMENTDATATYPE_OBJECTID };
		std::vector<std::pair<int, int>> runs;
		for (int t : types)
			if (runs.empty() || runs.back().first != t || runs.back().second == 255)
				runs.emplace_back(t, 1);
			else
				++runs.back().second;
		put(out, uint8_t(runs.size()));
		for (const auto &run : runs)
			put(out, uint8_t(run.first)), put(out, uint8_t(run.second));
		for (int t : types)
			putArgument(out, r, t);
		frame += uint32_t(r.below(3) / 2);
	}
	return out;
}

/// The first cases: one field of the recorded replay changed, and whether the
/// replay simulation must tell of it.
struct AimedReplay
{
	const char *what;
	int errors;
	void (*edit)(std::string &);
};

void replaceText(std::string &data, const char *from, const std::string &to)
{
	const size_t at = data.find(from);
	if (at == std::string::npos)
		fail("the recorded replay's options are not as expected");
	else
		data.replace(at, std::strlen(from), to);
}

const AimedReplay kAimedReplays[] = {
	{ "as it was recorded", 0, [](std::string &) {} },
	{ "of a map there is not", 1, [](std::string &rep) { replaceText(rep, "maps/good;", "maps/nowhere;"); } },
	{ "a CRC every 0 frames", 1, [](std::string &rep) { replaceText(rep, ";C=100;", ";C=0;"); } },
	{ "a CRC every -1 frames", 0, [](std::string &rep) { replaceText(rep, ";C=100;", ";C=-1;"); } },
	{ "options of 5000 characters", 1, [](std::string &rep) { replaceText(rep, "maps/good;", "maps/good" + std::string(5000, 'x') + ";"); } },
	{ "yes and no as 2 and 255", 0, [](std::string &rep) { rep[18] = 2, rep[19] = char(255); for (int i = 20; i < 28; ++i) rep[i] = char(i); } },
	{ "no commands", 1, [](std::string &rep) { rep.resize(s_replayBody); } },
	{ "a command cut after its type", 0, [](std::string &rep) { rep.resize(s_replayBody); put(rep, uint32_t(1)), put(rep, int32_t(GameMessage::MSG_CREATE_SELECTED_GROUP)); } },
	{ "a header cut in the options", 1, [](std::string &rep) { rep.resize(rep.find("MC=")); } },
};

/// Plays the replay LEAF as -replay does; the errors it tells of.
int simulate(const AsciiString &leaf)
{
	dropCommands();
	const int errors = ReplaySimulation::simulateReplays(std::vector<AsciiString>(1, leaf), SIMULATE_REPLAYS_SEQUENTIAL);
	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData(FALSE);
	return errors;
}

void runReplayCase(Random &r, int n, Counts &counts)
{
	std::string rep = s_replay, what;
	if (n < int(sizeof(kAimedReplays) / sizeof(kAimedReplays[0])))
	{
		const AimedReplay &aimed = kAimedReplays[n];
		beginCase("replay " + std::to_string(n) + ": " + aimed.what);
		aimed.edit(rep);
		AsciiString leaf("Damaged");
		leaf.concat(RecorderClass::getReplayExtention());
		AsciiString path = RecorderClass::getReplayDir();
		path.concat(leaf);
		writeUserFile(path, rep);
		RecorderClass::ReplayHeader header;
		TheRecorder->readReplayHeader(header, leaf, FALSE);
		const int errors = simulate(leaf);
		++(errors ? counts.refused : counts.played);
		if (errors != aimed.errors)
			fail(errors ? "the replay simulation tells of an error" : "the replay simulation tells of no error");
		endCase();
		return;
	}
	const size_t mode = r.below(3);
	if (mode != 0)
	{
		rep = rep.substr(0, s_replayBody) + commands(r, n);
		what = "commands of types from " + std::to_string(n * 16 % 120);
	}
	if (mode != 1)
	{
		Marks marks = s_replayMarks;
		what += (what.empty() ? "" : "; ") + damage(r, rep, marks);
	}
	beginCase("replay " + std::to_string(n) + ": " + what);
	AsciiString leaf("Damaged");
	leaf.concat(RecorderClass::getReplayExtention());
	AsciiString path = RecorderClass::getReplayDir();
	path.concat(leaf);
	writeUserFile(path, rep);
	// The replay menu reads the header of each file, then plays one.
	RecorderClass::ReplayHeader header;
	if (TheRecorder->readReplayHeader(header, leaf, FALSE))
	{
		++counts.listed;
		ReplayGameInfo info;
		ParseAsciiStringToGameInfo(&info, header.gameOptions);
		TheMapCache->findMap(info.getMap());
	}
	dropCommands();
	const Int refused = rtsNativeGamesRefused;
	if (TheRecorder->simulateReplay(leaf))
	{
		for (int i = 0; i < 40 && TheRecorder->isPlaybackInProgress() && rtsNativeGamesRefused == refused; ++i)
			TheGameLogic->UPDATE();
		++(rtsNativeGamesRefused == refused ? counts.played : counts.refused);
	}
	else
		++counts.refused;
	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData(FALSE);
	if (TheGameLogic->isInGame())
		fail("the replay's game did not end");
	endCase();
}

/// Records a short game: the skirmish the driver starts. False (and a FAIL line).
bool recordReplay(const AsciiString &map)
{
	beginCase("the game recorded for the replay cases");
	if (!s_startSkirmish(map))
	{
		endCase();
		return false;
	}
	for (int i = 0; i < 40; ++i)
		TheGameEngine->update();
	const bool inGame = TheGameLogic->isInGame();
	leaveGame();
	endCase();
	AsciiString path = RecorderClass::getReplayDir();
	path.concat(RecorderClass::getLastReplayFileName());
	path.concat(RecorderClass::getReplayExtention());
	s_replay = readGameFile(path);
	s_replayBody = replayHeaderEnd(s_replay, s_replayMarks);
	std::printf("damaged: a recorded game of %zu bytes, its commands from %zu on\n", s_replay.size(), s_replayBody);
	if (!inGame || s_replayBody == 0 || s_replayBody > s_replay.size())
	{
		std::printf("damaged: FAIL: no replay to damage (%s, in a game: %d)\n", path.str(), int(inGame));
		++s_failures;
		return false;
	}
	for (size_t at = s_replayBody; at < s_replay.size() && s_replayMarks.size() < 40; at += 13)
		s_replayMarks.push_back(at);
	return true;
}

// ---------------------------------------------------------------- saves

std::string s_save;
Marks s_saveMarks;

/// The blocks of a save: a length, then "CHUNK_..." and the block's size.
Marks saveMarks(const std::string &save)
{
	Marks marks;
	for (size_t at = save.find("CHUNK_"); at != std::string::npos; at = save.find("CHUNK_", at + 1))
	{
		const size_t name = at > 0 ? static_cast<unsigned char>(save[at - 1]) : 0;
		marks.push_back(at > 0 ? at - 1 : 0);
		marks.push_back(at + name);
		marks.push_back(at + name + 4);
	}
	return marks;
}

/// Loads the save LEAF as the main menu does (it lists the saves first).
bool loadSave(const AsciiString &leaf)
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
		return false; // the list leaves it out
	}
	TheGameLogic->prepareNewGame(GAME_SINGLE_PLAYER, DIFFICULTY_NORMAL, 0);
	return TheGameState->loadGame(info) == SC_OK;
}

/// Where the chain of SAVE's blocks has the block NAME (its length byte), or npos.
size_t chainBlock(const std::string &save, const char *name)
{
	for (size_t at = 0; at < save.size();)
	{
		const size_t length = static_cast<unsigned char>(save[at]);
		if (at + 1 + length + 4 > save.size())
			break;
		if (save.compare(at + 1, length, name) == 0 && std::strlen(name) == length)
			return at;
		if (save.compare(at + 1, length, "SG_EOF") == 0 && length == 6)
			break;
		at += 1 + length + 4 + get32(save, at + 1 + length);
	}
	return std::string::npos;
}

/// SAVE without the block NAME.
std::string withoutBlock(const std::string &save, const char *name)
{
	const size_t at = chainBlock(save, name);
	if (at == std::string::npos)
		return save;
	const size_t length = static_cast<unsigned char>(save[at]);
	std::string out = save;
	out.erase(at, 1 + length + 4 + get32(save, at + 1 + length));
	return out;
}

/// SAVE without its native block and its marker (batch 51d): as a Windows
/// build writes it, with nothing to tell the damage by.
std::string windowsSave(const std::string &save)
{
	return withoutBlock(withoutBlock(save, "CHUNK_NativeLogicState"), "CHUNK_NativeSave");
}

/// Where the data of SAVE's block NAME begins (after its version).
size_t saveBlock(const std::string &save, const char *name)
{
	const size_t at = save.find(name);
	return at == std::string::npos ? at : at + std::strlen(name) + 4 + 1;
}

/// Past a text of a save.
size_t afterText(const std::string &save, size_t at) { return at + 1 + static_cast<unsigned char>(save[at]); }

/// The script engine's block: where its counters' number, its flags' first
/// value and number, and its attack priorities' number are.
struct ScriptPlaces
{
	size_t counters, flags, flag, attacks;
};
ScriptPlaces scriptPlaces(const std::string &save)
{
	ScriptPlaces places = {};
	uint16_t n = 0;
	size_t at = saveBlock(save, "CHUNK_ScriptEngine") + 2; // no sequential scripts
	const auto count = [&]() { std::memcpy(&n, &save[at], 2); at += 2; return n; };
	for (int i = count(); i > 0; --i)
		at = afterText(save, at + 4) + 1;
	places.counters = at;
	at += 4;
	const int flags = count();
	places.flag = at;
	for (int i = flags; i > 0; --i)
		at = afterText(save, at + 1);
	places.flags = at;
	at += 4;
	for (int i = count(); i > 0; --i)
	{
		at = afterText(save, at + 1) + 4;
		for (int k = count(); k > 0; --k)
			at = afterText(save, at) + 4;
	}
	places.attacks = at;
	return places;
}

/// Objects of the saved game: two on the radar, two with drawables of other
/// templates, two of other teams. The synthetic game has none on the radar: two
/// become car bombs, which are.
struct SavedObjects
{
	ObjectID radar[2], drawn[2], team[2];
} s_savedObjects;

void chooseSavedObjects()
{
	s_savedObjects = SavedObjects();
	Object *drawn = nullptr, *member = nullptr;
	int radar = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (radar < 2 && obj->friend_getRadarData() == nullptr)
		{
			obj->setStatus(MAKE_OBJECT_STATUS_MASK(OBJECT_STATUS_IS_CARBOMB));
			TheRadar->addObject(obj);
			s_savedObjects.radar[radar++] = obj->getID();
		}
		if (obj->getDrawable() && drawn == nullptr)
			drawn = obj, s_savedObjects.drawn[0] = obj->getID();
		else if (obj->getDrawable() && obj->getTemplate() != drawn->getTemplate())
			s_savedObjects.drawn[1] = obj->getID();
		if (obj->getTeam() && member == nullptr)
			member = obj, s_savedObjects.team[0] = obj->getID();
		else if (obj->getTeam() && obj->getTeam() != member->getTeam())
			s_savedObjects.team[1] = obj->getID();
	}
}

/// Where SAVE's block NAME has ID as IS says (0: nowhere, and the case fails).
size_t idPlace(const std::string &save, const char *name, ObjectID id, bool (*is)(const std::string &save, size_t at, size_t end))
{
	const size_t data = saveBlock(save, name), end = data == std::string::npos ? 0 : data - 1 + get32(save, data - 5);
	for (size_t at = data; id != INVALID_ID && at + 4 <= end && end <= save.size(); ++at)
		if (get32(save, at) == id && is(save, at, end))
			return at;
	fail("the save has no such object where it should");
	return 0;
}

/// Two objects' IDs made one, in one of SAVE's blocks.
void sameObject(std::string &save, const char *name, const ObjectID (&ids)[2], bool (*is)(const std::string &save, size_t at, size_t end))
{
	const size_t place = idPlace(save, name, ids[1], is);
	if (place != 0 && ids[0] != INVALID_ID)
		set32(save, place, ids[0]);
}

/// The first cases: one field of a Windows save changed (nothing in such a save
/// tells of damage), and whether it still loads.
struct AimedSave
{
	const char *what;
	bool loads;
	void (*edit)(std::string &);
};
const AimedSave kAimedSaves[] = {
	{ "as it was written", true, [](std::string &) {} },
	{ "a frame that no update comes after", false, [](std::string &save) { set32(save, saveBlock(save, "CHUNK_GameLogic"), 0x3FFFFFFFu); } },
	{ "a team of no player", false, [](std::string &save) { set32(save, saveBlock(save, "CHUNK_TeamFactory") + 4 + 2 + 4 + 1, 1000); } },
	{ "1000 counters", false, [](std::string &save) { set32(save, scriptPlaces(save).counters, 1000); } },
	{ "-5 flags", false, [](std::string &save) { set32(save, scriptPlaces(save).flags, 0xFFFFFFFBu); } },
	{ "100000 attack priorities", false, [](std::string &save) { set32(save, scriptPlaces(save).attacks, 100000); } },
	{ "a flag of 2", true, [](std::string &save) { save[scriptPlaces(save).flag] = 2; } },
	{ "a network game", false, [](std::string &save) {
		const size_t map = saveBlock(save, "CHUNK_GameStateMap");
		set32(save, afterText(save, afterText(save, map)), GAME_LAN);
	} },
	{ "a map named as a save", false, [](std::string &save) {
		const size_t end = afterText(save, saveBlock(save, "CHUNK_GameStateMap"));
		save.replace(end - 4, 4, ".sav");
	} },
	{ "a map larger than the file", false, [](std::string &save) {
		const size_t map = saveBlock(save, "CHUNK_GameStateMap");
		set32(save, afterText(save, afterText(save, map)) + 4, 0xF0000000u);
	} },
	// Each of these left a pointer to what the load's or the game's end frees (batch 50b).
	{ "an object twice on the radar", false, [](std::string &save) {
		sameObject(save, "CHUNK_Radar", s_savedObjects.radar, [](const std::string &save, size_t at, size_t) { return save[at - 1] == 1; });
	} },
	{ "two drawables of one object", false, [](std::string &save) {
		sameObject(save, "CHUNK_GameClient", s_savedObjects.drawn, [](const std::string &save, size_t at, size_t end) {
			const uint32_t size = get32(save, at - 4);	// the drawable's block
			return size > 100 && size <= end - at;
		});
	} },
	{ "an object in two teams", false, [](std::string &save) {
		sameObject(save, "CHUNK_TeamFactory", s_savedObjects.team, [](const std::string &, size_t, size_t) { return true; });
	} },
};

/// An engine object's load that must be refused, or with LOADS must not be: SAVED's
/// bytes, the four at AT (from the end, if below 0) those of VALUE if AT is not 0,
/// loaded into LOADED.
void checkLoad(const char *what, Snapshot *saved, Snapshot *loaded, long at = 0, uint32_t value = 0, bool loads = false)
{
	std::snprintf(s_case, sizeof(s_case), "save: %s", what);
	const std::string file = runFile("snapshot.bin");
	XferSave save;
	save.open(AsciiString(file.c_str()));
	save.xferSnapshot(saved);
	save.close();
	if (at != 0)
		if (FILE *f = std::fopen(file.c_str(), "r+b"))
		{
			std::fseek(f, at, at < 0 ? SEEK_END : SEEK_SET);
			std::fwrite(&value, 4, 1, f);
			std::fclose(f);
		}
	XferLoad load;
	load.open(AsciiString(file.c_str()));
	try
	{
		load.xferSnapshot(loaded);
		if (!loads)
			fail("it was loaded");
	}
	catch (SaveCode)
	{
		if (loads)
			fail("it was refused");
	}
	catch (XferStatus)
	{
		if (loads)
			fail("it was refused");
	}
	load.close();
	std::remove(file.c_str());
}

/// Names and IDs in a save that are of nothing, which the load took as found
/// (batch 50b): what used them next read through a null pointer. The synthetic
/// game has no such orders to save, so the engine's objects are loaded alone.
void runLoadChecks()
{
	s_inCase = true;
	WorkOrder *const order = newInstance(WorkOrder), *const orderLoaded = newInstance(WorkOrder);
	checkLoad("an AI's order for nothing", order, orderLoaded);
	TeamInQueue *const queued = newInstance(TeamInQueue), *const queuedLoaded = newInstance(TeamInQueue);
	checkLoad("an AI's queued team there is not", queued, queuedLoaded);
	Script *const script = newInstance(Script);
	script->setName("NativeNoSuchScript");
	SequentialScript *const sequence = newInstance(SequentialScript), *const sequenceLoaded = newInstance(SequentialScript);
	sequence->m_scriptToExecuteSequentially = script;
	checkLoad("a sequential script there is not", sequence, sequenceLoaded);
	Energy energy, energyLoaded;
	energy.init(ThePlayerList->getNthPlayer(0));
	checkLoad("the power of a player there is not", &energy, &energyLoaded, 1, 77);
	// (no game's: no cells, and the queue's length comes last)
	checkLoad("a place to be hidden that is not in the file", ThePartitionManager, ThePartitionManager, -4, 1);
	// A save's polygon trigger has its own number of points, whatever the map's had
	// (batch 51): more than there is room for were written past it.
	PolygonTrigger *const area = newInstance(PolygonTrigger)(4), *const areaLoaded = newInstance(PolygonTrigger)(4);
	for (Int i = 0; i < 3000; ++i)
		area->addPoint({ i, 2 * i, -i });
	checkLoad("an area of -1 points", area, areaLoaded, 1, 0xFFFFFFFFu);
	checkLoad("an area of more points than the file has", area, areaLoaded, 1, 0x40000000u);
	checkLoad("an area of 3000 points", area, areaLoaded, 0, 0, true);
	bool same = areaLoaded->getNumPoints() == 3000;
	for (Int i = 0; same && i < 3000; ++i)
		same = areaLoaded->getPoint(i)->x == i && areaLoaded->getPoint(i)->y == 2 * i && areaLoaded->getPoint(i)->z == -i;
	if (!same)
		fail("the area's points are not those saved");
	for (MemoryPoolObject *made : std::initializer_list<MemoryPoolObject *>{ area, areaLoaded, order, orderLoaded, queued, queuedLoaded, sequence, sequenceLoaded, script })
		deleteInstance(made);
	s_inCase = false;
}

void runAimedSave(int n, Counts &counts)
{
	const AimedSave &aimed = kAimedSaves[n];
	beginCase("save " + std::to_string(n) + ": " + aimed.what);
	std::string save = windowsSave(s_save);
	const size_t size = save.size();
	aimed.edit(save);
	if (save.size() != size)
		fail("the save's layout is not as expected");
	const AsciiString leaf("damaged.sav");
	writeUserFile(TheGameState->getFilePathInSaveDirectory(leaf), save);
	const bool loaded = loadSave(leaf);
	++(loaded ? counts.played : counts.refused);
	if (loaded != aimed.loads)
		fail(loaded ? "a damaged save was loaded" : "the save was refused");
	for (int i = 0; i < kFrames && TheGameLogic->isInGame(); ++i)
		TheGameEngine->update();
	if (TheGameLogic->isInGame())
		leaveGame();
	endCase();
}

void runSaveCase(Random &r, int n, Counts &counts)
{
	if (n < int(sizeof(kAimedSaves) / sizeof(kAimedSaves[0])))
	{
		runAimedSave(n, counts);
		return;
	}
	const bool windows = n % 4 != 0;
	std::string save = windows ? windowsSave(s_save) : s_save;
	const size_t before = std::min(s_save.rfind("CHUNK_NativeLogicState"), s_save.size());
	const std::string was = save;
	const std::string what = damage(r, save, windows ? saveMarks(save) : s_saveMarks);
	// Only what comes before the native block was changed.
	const std::string block = s_save.substr(before);	// (the native save's: a Windows one is shorter)
	const bool mustRefuse = !windows && save != was && save.size() >= block.size() &&
		save.compare(save.size() - block.size(), block.size(), block) == 0;
	beginCase("save " + std::to_string(n) + (windows ? " (no native block): " : ": ") + what);
	const AsciiString leaf("damaged.sav");
	writeUserFile(TheGameState->getFilePathInSaveDirectory(leaf), save);
	if (loadSave(leaf))
	{
		++counts.played;
		if (mustRefuse)
			fail("a save damaged before its native block was loaded");
		for (int i = 0; i < kFrames && TheGameLogic->isInGame(); ++i)
			TheGameEngine->update();
	}
	else
		++counts.refused;
	if (TheGameLogic->isInGame())
		leaveGame();
	endCase();
}

/// Saves that hold the native block's name, or nearly so, as text (batch 49b):
/// complete ones load, with the native block or (a Windows build's) without it,
/// and one whose native block is damaged is refused as ever. GOOD's map, in a
/// folder of that name, and counters of such names.
void runNamedSaves(const AsciiString &good, Counts &counts)
{
	const std::string name = "CHUNK_NativeLogicState";
	AsciiString map = TheMapCache->getUserMapDir();
	map.concat(("\\" + name).c_str());
	TheFileSystem->createDirectory(map);
	map.concat(("\\" + name + ".map").c_str());
	writeUserFile(map, readGameFile(good));
	TheMapCache->updateCache();
	std::snprintf(s_case, sizeof(s_case), "a map called %s", name.c_str());
	if (!startGame(map, kFrames))
	{
		std::printf("damaged: FAIL: %s does not start\n", s_case);
		++s_failures;
		return;
	}
	const SaveResult result = TheGameState->saveGame(AsciiString("named.sav"), UnicodeString(L"named"), SAVE_FILE_TYPE_NORMAL);
	leaveGame();
	const std::string saved = result.saveCode == SC_OK ? readGameFile(TheGameState->getFilePathInSaveDirectory(result.filename)) : std::string();
	// The counters' texts, each after its length as a block's name is, and one
	// more: the third has a size's bytes after it, as long as what follows.
	const auto withCounters = [&](std::string save)
	{
		const size_t data = saveBlock(save, "CHUNK_ScriptEngine"), end = scriptPlaces(save).counters;
		size_t count = data + 2;
		uint16_t n = 0;
		std::memcpy(&n, &save[count], 2);
		std::string more;
		for (const std::string &text : { name, std::string("CHUNK_NativeLogicStat2"), "CHUNK_" + name + "s" })
			more += std::string("\1\0\0\0", 4) + char(text.size()) + text + '\0';
		n += 3;
		std::memcpy(&save[count], &n, 2);
		set32(save, data - 5, get32(save, data - 5) + uint32_t(more.size()));
		set32(save, end, get32(save, end) + 3);
		save.insert(end, more);
		return save;
	};
	const auto nativeName = [&](const std::string &save) { return save.rfind(name); };
	const auto sizeBefore = [&](std::string save)	// of the script engine's block: no load reads it
	{
		const size_t at = saveBlock(save, "CHUNK_ScriptEngine") - 5;
		set32(save, at, get32(save, at) + 1);
		return save;
	};
	// The native block's name with N of its bytes changed (batch 51b: from 4 on,
	// the name is no longer "nearly" the block's, and only its contents tell).
	const auto flipped = [&](int n)
	{
		return [&, n](std::string save)
		{
			const size_t at = nativeName(save);
			for (int i = 0; i < n; ++i)
				save[at + 1 + 2 * i] ^= 0x10;
			return save;
		};
	};
	const auto renamed = [&](char (*to)(char))
	{
		return [&, to](std::string save)
		{
			const size_t at = nativeName(save);
			for (size_t i = 0; i < name.size(); ++i)
				save[at + i] = to(save[at + i]);
			return save;
		};
	};
	// The native block's bytes: its version byte (after the name and the
	// size), its contents, its checksum (the last four).
	const auto blockData = [&](const std::string &save) { return nativeName(save) + name.size() + 4; };
	const auto blockEnd = [&](const std::string &save) { return blockData(save) + get32(save, nativeName(save) + name.size()); };
	// The block's checksum made anew (NativeSaveState.cpp's contentsChecksum:
	// a CRC-32 of the contents after the version byte, from version 11 on
	// after the version byte itself).
	const auto crc32 = [](const std::string &bytes, size_t from, size_t to)	// CRC-32 of bytes [FROM, TO)
	{
		uint32_t table[256];
		for (uint32_t n = 0; n < 256; ++n)
		{
			uint32_t c = n;
			for (int k = 0; k < 8; ++k)
				c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
			table[n] = c;
		}
		uint32_t crc = 0xffffffffu;
		for (size_t i = from; i < to; ++i)
			crc = table[(crc ^ (unsigned char)bytes[i]) & 0xff] ^ (crc >> 8);
		return crc ^ 0xffffffffu;
	};
	const auto rechecked = [&](std::string save)
	{
		const size_t data = blockData(save), end = blockEnd(save);
		set32(save, end - 4, crc32(save, (unsigned char)save[data] >= 11 ? data : data + 1, end - 4));
		return save;
	};
	// A block NAME with SIZE bytes, put before the block BEFORE (or before
	// "SG_EOF"), its version 1: a block a Windows build does not know, which it
	// skips (GameState::xferSaveData).
	const auto extraBlock = [&](const std::string &extra, const char *before)
	{
		return [&, extra, before](std::string save)
		{
			const size_t at = before ? save.rfind(before) - 1 : save.rfind("SG_EOF") - 1;
			std::string block(1, char(extra.size()));
			block += extra;
			block += std::string("\x08\0\0\0\x01" "extra..", 12);
			save.insert(at, block);
			return save;
		};
	};
	// Batch 51c: a name changed in 4 or more bytes and one more damaged byte:
	// a Windows build's save until then, as no checksum told the block.
	const auto plus = [&](std::function<std::string(std::string)> first, int which)
	{
		return [&, first, which](std::string save)
		{
			const size_t data = blockData(save), end = blockEnd(save);	// (before the name is changed)
			save = first(save);
			switch (which)
			{
			case 0: save[data] -= 1; break;				// the version, 11
			case 1: save[data] = 13; break;				// the version, a newer one
			case 2: save[data + 1] ^= 0x10; break;		// the side channel's size
			case 3: save[(data + end) / 2] ^= 0x10; break;	// the middle of the contents
			case 4: save[end - 5] ^= 0x10; break;		// their last byte
			default: save[end - 4 + (which - 5)] ^= 0x10; break;	// the checksum's bytes
			}
			return save;
		};
	};
	static const char *const kSecond[] = { "the version 11", "the version 13", "the side channel's size", "the middle of the contents",
		"the contents' last byte", "the checksum's first byte", "the checksum's second byte", "the checksum's third byte", "the checksum's last byte" };
	struct Named
	{
		std::string what;
		bool windows, loads;
		std::function<std::string(std::string)> edit;
	};
	std::vector<Named> cases = {
		{ "the map's folder", true, true, [](std::string save) { return save; } },
		{ "the map's folder, with the native block", false, true, [](std::string save) { return save; } },
		{ "counters' names", true, true, withCounters },
		{ "counters' names, a block's size wrong (which no load reads)", true, true, [&](std::string save) { return sizeBefore(withCounters(save)); } },
		{ "the native block after a wrong size", false, false, sizeBefore },
		{ "the native block's name damaged", false, false, [&](std::string save) { save[nativeName(save) + 9] ^= 0x10; return save; } },
		{ "the native block's name damaged after a wrong size", false, false, [&](std::string save) { save[nativeName(save) + 9] ^= 0x10; return sizeBefore(save); } },
		{ "the native block's name's length damaged", false, false, [&](std::string save) { save[nativeName(save) - 1] ^= 0x10; return save; } },
		{ "the native block's name's length 0", false, false, [&](std::string save) { save[nativeName(save) - 1] = 0; return save; } },
		{ "the native block's size damaged", false, false, [&](std::string save) { save[nativeName(save) + name.size() + 2] ^= 0x10; return save; } },
		{ "the native block's size damaged after a wrong size", false, false, [&](std::string save) { save[nativeName(save) + name.size() + 2] ^= 0x10; return sizeBefore(save); } },
		{ "the native block's size one more", false, false, [&](std::string save) { const size_t at = nativeName(save) + name.size(); set32(save, at, get32(save, at) + 1); return save; } },
		{ "the native block's name, 3 bytes changed", false, false, flipped(3) },
		{ "the native block's name, 4 bytes changed", false, false, flipped(4) },
		{ "the native block's name, 8 bytes changed", false, false, flipped(8) },
		{ "the native block's name, 4 bytes changed, after a wrong size", false, false, [&](std::string save) { return sizeBefore(flipped(4)(save)); } },
		{ "the native block's name zeroed", false, false, renamed([](char) { return '\0'; }) },
		{ "the native block's name in lower case", false, false, renamed([](char c) { return char(std::tolower((unsigned char)c)); }) },
		// Batch 51c's controls: what still loads.
		{ "a Windows build's save, a block it does not know in the middle", true, true, extraBlock("CHUNK_ModExtra", "CHUNK_TerrainVisual") },
		{ "a Windows build's save, a block it does not know last", true, true, extraBlock("CHUNK_ModExtra", nullptr) },
		{ "a Windows build's save, a block of the native name's length it does not know, not last", true, true,
		  extraBlock("CHUNK_ModExtraOf22Char", "CHUNK_TerrainVisual") },
		{ "the native block, a block it does not know before it (the file the block checks changed)", false, false,
		  extraBlock("CHUNK_ModExtra", "CHUNK_NativeLogicState") },
		{ "the native block, a block it does not know after it", false, true, extraBlock("CHUNK_ModExtraOf22Char", nullptr) },
		{ "the native block's version 13, its checksum made anew (skipped: a newer build's)", false, true,
		  [&](std::string save) { save[blockData(save)] = 13; return rechecked(save); } },
		// Batch 51d: a Windows build skips any block it does not know, so its
		// save loads whatever blocks follow (51c refused one whose last block's
		// unknown name had the native block's length).
		{ "a Windows build's save, a block of the native name's length it does not know, last", true, true,
		  extraBlock("CHUNK_ModExtraOf22Char", nullptr) },
		{ "a Windows build's save, three blocks it does not know last (of 22, 16 and 14 characters)", true, true,
		  [&](std::string save) { return extraBlock("CHUNK_ModExtra", nullptr)(extraBlock("CHUNK_ModExtraOf16", nullptr)(extraBlock("CHUNK_ModExtraOf22Char", nullptr)(save))); } },
		{ "a Windows build's save, a last block of the native name's length whose contents look like a native block's", true, true,
		  [&](std::string save) {
			  std::string block = std::string(1, char(22)) + "CHUNK_ModExtraOf22Char" + std::string("\x09\0\0\0", 4) + std::string("\x0b\0\0\0\0", 5) + "1234";
			  save.insert(save.rfind("SG_EOF") - 1, block);
			  return save;
		  } },
	};
	const std::function<std::string(std::string)> names[] = { flipped(4), flipped(8), renamed([](char) { return '\0'; }) };
	static const char *const kNames[] = { "4 bytes changed", "8 bytes changed", "zeroed" };
	// Batch 51d: the marker (CHUNK_NativeSave, the save's second block) tells a
	// native build's save, whatever becomes of its native block.
	const auto markerName = [&](const std::string &save) { return chainBlock(save, "CHUNK_NativeSave") + 1; };
	const auto markerBytes = [&](const std::string &save) { return markerName(save) + 16 + 4 + 1; };
	const auto filler = [&](size_t n) {
		return [n](std::string save) { save.insert(save.rfind("SG_EOF") - 1, std::string(n, '\x16')); return save; };
	};
	// A block of N bytes a Windows build skips, before the terrain visual's,
	// and the size of the map's block one more (Fable's broken chain).
	const auto bigThenBrokenChain = [&](size_t n) {
		return [&, n](std::string save) {
			std::string block = std::string(1, char(14)) + "CHUNK_ModExtra";
			char size[4];
			const uint32_t s = uint32_t(n);
			std::memcpy(size, &s, 4);
			block += std::string(size, 4) + std::string(n, '\x16');
			save.insert(save.rfind("CHUNK_TerrainVisual") - 1, block);
			const size_t at = saveBlock(save, "CHUNK_GameStateMap") - 5;
			set32(save, at, get32(save, at) + 1);
			return save;
		};
	};
	const auto zeroName = renamed([](char) { return '\0'; });
	const auto nameAndMiddle = [&](std::string save) { return plus(zeroName, 3)(save); };
	const auto noMarker = [&](std::string save) { return withoutBlock(save, "CHUNK_NativeSave"); };
	// Batch 51e: a native save as builds before 51d wrote it (block versions 5
	// to 11, no marker): the marker taken out, and the words that end the
	// native block's contents (the offset of its size field, the checksum of
	// the file before it) and its checksum made anew. Only hasLostBlock tells
	// such a save's damaged block (51d's tests had none it decided).
	const auto oldSave = [&](std::string save)
	{
		save = noMarker(save);
		const uint32_t before = uint32_t(nativeName(save) + name.size());
		const size_t end = blockEnd(save);
		set32(save, end - 12, before);
		set32(save, end - 8, crc32(save, 0, before));
		return rechecked(save);
	};
	// The native block's last 12 bytes (the two words and the checksum), each damaged.
	const auto endWords = [&](std::string save)
	{
		const size_t end = blockEnd(save);
		for (size_t i = end - 12; i < end; i += 4)
			save[i] ^= 0x10;
		return save;
	};
	const auto name4 = flipped(4);
	std::vector<Named> more = {
		{ "the marker's name, 1 byte changed", false, false, [&](std::string save) { save[markerName(save) + 9] ^= 0x10; return save; } },
		{ "the marker taken out (the file the block checks changed)", false, false, noMarker },
		{ "the marker's name zeroed, the native block's name zeroed and its contents damaged (the marker's sixteen bytes tell)", false, false,
		  [&](std::string save) { save = nameAndMiddle(save); for (int i = 0; i < 16; ++i) save[markerName(save) + i] = 0; return save; } },
		// (Batch 51e: the marker is its bytes only; the end of the native
		// block's contents, its offset, tells this one.)
		{ "the marker's sixteen bytes damaged, the native block's name zeroed and its contents damaged (the native block's offset word tells)", false, false,
		  [&](std::string save) { save = nameAndMiddle(save); save[markerBytes(save) + 7] ^= 0x10; return save; } },
		// What nothing tells: the marker's name and bytes and the native block's
		// name all gone, its contents and the words at their end damaged. It
		// loads as a Windows build's save.
		{ "the marker's name and sixteen bytes zeroed, the native block's name zeroed, its contents and their end damaged (nothing tells: a Windows build's save)", false, true,
		  [&](std::string save) { save = nameAndMiddle(endWords(save)); const size_t m = markerName(save); for (int i = 0; i < 16 + 4 + 1 + 16; ++i) if (i < 16 || i >= 21) save[m + i] = 0; return save; } },
		// Astra: a block whose name is close to the marker's, with a payload of
		// its own, is a Windows build's extension, which it skips.
		{ "a Windows build's save, a block it does not know named CHUNK_NativeSafe in the middle", true, true, extraBlock("CHUNK_NativeSafe", "CHUNK_TerrainVisual") },
		{ "a Windows build's save, a block it does not know named CHUNK_NativeSave with 1 byte more", true, true, extraBlock("CHUNK_NativeSave1", nullptr) },
		{ "the marker's name 1 byte changed (CHUNK_NativeSafe), the native block's name zeroed and its contents damaged (the marker's sixteen bytes tell)", false, false,
		  [&](std::string save) { save = nameAndMiddle(endWords(save)); save[markerName(save) + 15] = 'f'; return save; } },
		// Batch 51e: old saves (no marker): only hasLostBlock tells them.
		{ "an old save (no marker), whole (with its block)", false, true, oldSave },
		{ "an old save, the native block's name, 1 byte changed", false, false, [&](std::string save) { save = oldSave(save); save[nativeName(save) + 9] ^= 0x10; return save; } },
		{ "an old save, the native block's name, 3 bytes changed", false, false, [&](std::string save) { return flipped(3)(oldSave(save)); } },
		{ "an old save, the native block's name, 4 bytes changed", false, false, [&](std::string save) { return name4(oldSave(save)); } },
		{ "an old save, the native block's name, 8 bytes changed", false, false, [&](std::string save) { return flipped(8)(oldSave(save)); } },
		{ "an old save, the native block's name zeroed", false, false, [&](std::string save) { return zeroName(oldSave(save)); } },
		{ "an old save, the native block after a wrong size (a broken chain)", false, false, [&](std::string save) { return sizeBefore(oldSave(save)); } },
		{ "an old save, the native block's name, 3 bytes changed, after a wrong size", false, false, [&](std::string save) { return sizeBefore(flipped(3)(oldSave(save))); } },
		{ "an old save, the native block's name, 1 byte changed, and its size, after a wrong size", false, false,
		  [&](std::string save) { save = oldSave(save); save[nativeName(save) + name.size() + 2] ^= 0x10; save[nativeName(save) + 9] ^= 0x10; return sizeBefore(save); } },
		// The documented limit: name, contents, both words and the checksum damaged.
		{ "an old save, the native block's name, 4 bytes changed, its contents and their end damaged (nothing tells: a Windows build's save)", false, true,
		  [&](std::string save) { return name4(plus([](std::string s) { return s; }, 3)(endWords(oldSave(save)))); } },
		// Astra: 0x16 filler before the end, and Fable: a broken chain in a big
		// save (each took minutes in batch 51c: hasLostBlock was quadratic).
		{ "the native block's name zeroed and its contents damaged, 32 MiB of 0x16 before the end (timed)", false, false,
		  [&](std::string save) { return filler(32u << 20)(nameAndMiddle(save)); } },
		{ "no marker (a native save before batch 51d), the native block's name zeroed and its contents damaged, 32 MiB of 0x16 before the end (timed)", false, false,
		  [&](std::string save) { return filler(32u << 20)(noMarker(nameAndMiddle(save))); } },
		{ "a Windows build's save, 32 MiB of 0x16 before the end (timed)", true, false, filler(32u << 20) },
		{ "a block of 64 MiB a Windows build skips, then the map block's size wrong (timed)", false, false, bigThenBrokenChain(64u << 20) },
		{ "no marker (a native save before batch 51d), a block of 64 MiB a Windows build skips, then the map block's size wrong (timed)", false, false,
		  [&](std::string save) { return bigThenBrokenChain(64u << 20)(noMarker(save)); } },
		// Batch 51e (Fable): a million small blocks a Windows build skips, each
		// with contents that might be a native block's (a version from 2 on),
		// so each is checksummed (51d allocated 1 MiB for each: 12.7 s).
		{ "a Windows build's save, a million small blocks it does not know (timed 4 s)", true, true,
		  [&](std::string save) {
			  std::string blocks;
			  const std::string one = std::string("\x01X\x09\0\0\0\x02", 7) + std::string(8, '\x16');
			  for (int i = 0; i < 1000000; ++i)
				  blocks += one;
			  save.insert(save.rfind("SG_EOF") - 1, blocks);
			  return save;
		  } },
		{ "a Windows build's save, a block of 64 MiB it skips (timed)", true, true,
		  [&](std::string save) { std::string s = bigThenBrokenChain(64u << 20)(save); const size_t at = saveBlock(s, "CHUNK_GameStateMap") - 5; set32(s, at, get32(s, at) - 1); return s; } },
	};
	// Astra: a damaged native block followed by a block a Windows build skips
	// (51c loaded it as a Windows save: the native block was not the last).
	for (int n = 0; n < 3; ++n)
		for (int k : { 0, 3, 8 })
		{
			const auto damaged = plus(names[n], k);
			more.push_back({ std::string("the native block's name, ") + kNames[n] + ", and " + kSecond[k] + ", a block it does not know after it", false, false,
				[&, damaged](std::string save) { return extraBlock("CHUNK_ModExtraOf22Char", nullptr)(damaged(save)); } });
		}
	more.push_back({ "the native block's name zeroed and its contents damaged, two blocks it does not know after it", false, false,
		[&](std::string save) { return extraBlock("CHUNK_ModExtra", nullptr)(extraBlock("CHUNK_ModExtraOf22Char", nullptr)(nameAndMiddle(save))); } });
	for (int n = 0; n < 3; ++n)
		for (int k = 0; k < int(sizeof(kSecond) / sizeof(kSecond[0])); ++k)
			cases.push_back({ std::string("the native block's name, ") + kNames[n] + ", and " + kSecond[k], false, false, plus(names[n], k) });
	// Astra (batch 51e): an old save whose name is damaged in 4 or more bytes
	// and one more byte damaged (51d loaded it as a Windows build's save): the
	// end of the contents tells it. And each of the two words damaged.
	for (int n = 0; n < 3; ++n)
	{
		for (int k = 0; k < int(sizeof(kSecond) / sizeof(kSecond[0])); ++k)
		{
			const auto damaged = plus(names[n], k);
			more.push_back({ std::string("an old save, the native block's name, ") + kNames[n] + ", and " + kSecond[k], false, false,
				[&, damaged](std::string save) { return damaged(oldSave(save)); } });
		}
		for (int word = 0; word < 2; ++word)
		{
			const auto rename = names[n];
			more.push_back({ std::string("an old save, the native block's name, ") + kNames[n] + ", and " + (word ? "the file checksum word" : "the offset word"),
				false, false, [&, rename, word](std::string save) { save = oldSave(save); save[blockEnd(save) - 12 + 4 * word] ^= 0x10; return rename(save); } });
		}
	}
	// The same where the chain of blocks is broken before them (by its size,
	// or by the checksum of its contents, to the file's end).
	for (int n = 0; n < 3; ++n)
	{
		const int k = n == 0 ? 8 : n == 1 ? 0 : 3;
		const auto damaged = plus(names[n], k);
		cases.push_back({ std::string("the native block's name, ") + kNames[n] + ", and " + kSecond[k] + ", after a wrong size", false, false,
			[&, damaged](std::string save) { return sizeBefore(damaged(save)); } });
	}
	cases.insert(cases.end(), more.begin(), more.end());
	for (const Named &named : cases)
	{
		beginCase(std::string("save with the native block's name: ") + named.what);
		const std::string save = named.edit(named.windows ? windowsSave(saved) : saved);
		if (named.loads && save.find(name) == std::string::npos)
			fail("the save does not hold the name");
		const AsciiString leaf("damaged.sav");
		writeUserFile(TheGameState->getFilePathInSaveDirectory(leaf), save);
		const auto start = std::chrono::steady_clock::now();
		const bool loaded = loadSave(leaf);
		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		++(loaded ? counts.played : counts.refused);
		if (loaded != named.loads)
			fail(loaded ? "a damaged save was loaded" : "the save was refused");
		else if (loaded && named.what.find("(with its block)") != std::string::npos && !rtsNativeLastLoadHadBlock())
			fail("the save was loaded without its native block");
		// Batch 51d: telling a save is linear in its size (51c's broken chain
		// took 329 s for 251 MB). A generous bound for a sanitizer build.
		// Batch 51e: "(timed N s)" bounds it by N seconds of an -O2 build
		// (kTimeScale times that in a sanitizer or unoptimized build).
		const size_t timed = named.what.find("(timed");
		if (timed != std::string::npos)
		{
			double bound = 30.0;
			if (named.what.compare(timed, 7, "(timed ") == 0)
				bound = std::atof(named.what.c_str() + timed + 7) * kTimeScale;
			std::printf("damaged: %s: %.2f s for %zu bytes (bound %.0f s)\n", s_case, seconds, save.size(), bound);
			if (seconds > bound)
				fail("telling the save took longer than its bound");
		}
		for (int i = 0; i < kFrames && TheGameLogic->isInGame(); ++i)
			TheGameEngine->update();
		if (TheGameLogic->isInGame())
			leaveGame();
		endCase();
	}
	std::printf("damaged: save: %zu save(s) with the native block's name as text\n", cases.size());
}

bool makeSave(const AsciiString &map)
{
	if (!startGame(map, kFrames))
	{
		std::printf("damaged: FAIL: no game to save\n");
		++s_failures;
		return false;
	}
	chooseSavedObjects();
	const SaveResult result = TheGameState->saveGame(AsciiString("good.sav"), UnicodeString(L"damaged files"), SAVE_FILE_TYPE_NORMAL);
	leaveGame();
	s_save = result.saveCode == SC_OK ? readGameFile(TheGameState->getFilePathInSaveDirectory(result.filename)) : std::string();
	s_saveMarks = saveMarks(s_save);
	const bool loads = !s_save.empty() && loadSave(result.filename);
	std::printf("damaged: a save of %zu bytes, %zu block places, loads %d\n", s_save.size(), s_saveMarks.size(), int(loads));
	if (TheGameLogic->isInGame())
		leaveGame();
	if (!loads)
	{
		std::printf("damaged: FAIL: no save to damage\n");
		++s_failures;
	}
	return loads;
}

// ---------------------------------------------------------------- the run

long peakMegabytes()
{
	rusage use = {};
	getrusage(RUSAGE_SELF, &use);
#if defined(__APPLE__)
	return use.ru_maxrss / (1024 * 1024);
#else
	return use.ru_maxrss / 1024;
#endif
}

bool parse(const std::string &spec, std::vector<Kind> &kinds)
{
	for (size_t at = 0; at < spec.size();)
	{
		const size_t comma = std::min(spec.find(',', at), spec.size());
		const std::string part = spec.substr(at, comma - at);
		at = comma + 1;
		char name[16] = "";
		Kind kind = { "", 0, 1, -1, 0 };
		char plus = 0;
		if (std::sscanf(part.c_str(), "%15[a-z]:%d:%u:%d%c", name, &kind.cases, &kind.seed, &kind.only, &plus) < 2 || kind.cases <= 0)
			return false;
		if (plus == '+')
			kind.from = kind.only, kind.only = -1;
		kind.name = name;
		if (kind.name != "good" && kind.name != "aimed" && kind.name != "map" && kind.name != "scripts" && kind.name != "ini" && kind.name != "cache" && kind.name != "replay" && kind.name != "save")
			return false;
		kinds.push_back(kind);
	}
	return !kinds.empty();
}

} // namespace

bool assertion(const char *message)
{
	// The good map's games: what the synthetic data raises at each game's start.
	if (!s_inCase)
		return s_inRun && !s_retail && std::strstr(message, "setControlCommand: Window is not a button") != nullptr;
	if (++s_assertionTexts[message] == 1)
		std::printf("damaged: in %s: %s\n", s_case, message);
	return true;
}

int run(const std::string &spec, bool retail, const MapMaker &makeMap, bool (*startSkirmish)(const AsciiString &map))
{
	std::vector<Kind> kinds;
	if (!parse(spec, kinds))
	{
		std::printf("damaged: FAIL: --damaged needs KIND:CASES[:SEED[:ONLY]],... (good, aimed, map, scripts, ini, cache, replay, save), not '%s'\n", spec.c_str());
		return 1;
	}
	s_inRun = true;
	s_retail = retail;
	s_makeMap = makeMap;
	s_startSkirmish = startSkirmish;
	// The partition's cells are of the retail games' size: the synthetic game
	// data's, of one unit, take gigabytes for a map of no more than 600 heights.
	if (!s_retail)
		TheWritableGlobalData->m_partitionCellSize = 40.0f;
	signal(SIGALRM, onAlarm);
	if (const char *scale = std::getenv("RTS_W3D_TEST_TIME_SCALE"))
		s_caseSeconds *= unsigned(std::max(1, std::atoi(scale)));

	TheFileSystem->createDirectory(TheMapCache->getUserMapDir());
	TheFileSystem->createDirectory(userMapFolder());
	AsciiString goodFolder = TheMapCache->getUserMapDir();
	goodFolder.concat("\\Good");
	TheFileSystem->createDirectory(goodFolder);
	AsciiString good = goodFolder;
	good.concat("\\Good.map");
	if (!s_retail)
		writeUserFile(good, s_makeMap([](ChunkWriter &w) { simpleScripts(w); }));
	TheMapCache->updateCache();
	if (!s_retail)
		s_retailMaps.push_back(good);
	else
	{
		// The install's maps, a game's on one of the small ones the good map.
		for (MapCache::iterator it = TheMapCache->begin(); it != TheMapCache->end(); ++it)
			if (it->second.m_isOfficial)
				s_retailMaps.push_back(it->first);
		std::string smallest;
		for (const AsciiString &name : s_retailMaps)
		{
			const MapMetaData *md = TheMapCache->findMap(name);
			const std::string data = md && md->m_isMultiplayer && md->m_numPlayers == 2 ? unpacked(readGameFile(name)) : std::string();
			if (!data.empty() && (smallest.empty() || data.size() < smallest.size()))
				smallest = data;
		}
		if (smallest.empty())
		{
			std::printf("damaged: FAIL: the install has no two player map\n");
			return s_failures + 1;
		}
		writeUserFile(good, smallest);
		TheMapCache->updateCache();
	}
	if (TheMapCache->findMap(good) == nullptr)
	{
		std::printf("damaged: FAIL: the good map %s is not in the list\n", good.str());
		++s_failures;
	}
	std::snprintf(s_case, sizeof(s_case), "the good map");
	const int goodFrames = s_retail ? 30 : 60;
	UnsignedInt before = 0;
	if (!startGame(good, goodFrames, &before))
	{
		std::printf("damaged: FAIL: the good map does not start\n");
		return s_failures + 1;
	}
	leaveGame();
	std::printf("damaged: the good map's logic CRC after %d updates: 0x%08X, peak memory %ld MB\n", goodFrames, before, peakMegabytes());

	for (Kind &kind : kinds)
	{
		Counts counts;
		s_assertionTexts.clear();
		AsciiString cacheFile = TheMapCache->getUserMapDir();
		cacheFile.concat("\\MapCache.ini");
		std::string goodCache;
		if (kind.name == "cache")
		{
			writeUserFile(userMapFile("Damaged.map"), s_makeMap(ScriptsWriter()));
			TheMapCache->updateCache();
			goodCache = readGameFile(cacheFile);
			if (goodCache.find("MapCache") == std::string::npos)
			{
				std::printf("damaged: FAIL: no map cache file %s\n", cacheFile.str());
				++s_failures;
				continue;
			}
		}
		if (kind.name == "replay" && !recordReplay(good))
			continue;
		if (kind.name == "save" && !makeSave(good))
			continue;
		if (!s_retail && kind.only < 0 && kind.from == 0)
		{
			if (kind.name == "save")
			{
				runLoadChecks();
				runNamedSaves(good, counts);
			}
			else if (kind.name == "scripts")
				runScriptFiles(counts);
			else if (kind.name == "aimed")
				runPlaceChecks(good);
		}
		if (kind.name == "good")
			kind.cases = std::min(kind.cases, int(s_retailMaps.size()));
		if (kind.name == "aimed")
			kind.cases = s_retail ? 0 : std::min(kind.cases, int(aimedCases().size()));
		s_oneCase = kind.only >= 0;
		for (int n = kind.from; n < kind.cases; ++n)
		{
			if (kind.only >= 0 && n != kind.only)
				continue;
			Random r = caseRandom(kind.seed, kind.name.c_str(), n);
			try
			{
				if (kind.name == "good")
					runGoodCase(n, counts);
				else if (kind.name == "aimed")
					runAimedCase(n, counts);
				else if (kind.name == "map")
					runMapCase(r, n, counts);
				else if (kind.name == "scripts")
					runScriptsCase(r, n, counts);
				else if (kind.name == "ini")
					runIniCase(r, n, counts);
				else if (kind.name == "cache")
					runCacheCase(r, n, counts, goodCache, cacheFile);
				else if (kind.name == "replay")
					runReplayCase(r, n, counts);
				else
					runSaveCase(r, n, counts);
			}
			catch (...)
			{
				endCase();
				fail("an exception left the engine");
				if (TheGameLogic->isInGame())
					TheGameLogic->clearGameData(FALSE);
			}
		}
		if (kind.name == "cache")
			writeUserFile(cacheFile, goodCache);
		int assertions = 0;
		for (const auto &a : s_assertionTexts)
			assertions += a.second;
		std::printf("damaged: %s: %d case(s), seed %u: %d refused, %d played, %d listed, %d assertion(s) of %zu kind(s), peak memory %ld MB\n",
			kind.name.c_str(), kind.only >= 0 ? 1 : kind.cases - kind.from, kind.seed, counts.refused, counts.played, counts.listed, assertions,
			s_assertionTexts.size(), peakMegabytes());
		// The good map again: nothing of the damaged files stayed.
		std::snprintf(s_case, sizeof(s_case), "the good map after the %s cases", kind.name.c_str());
		UnsignedInt after = 0;
		if (!startGame(good, goodFrames, &after))
			fail("it does not start");
		else if (after != before)
		{
			char text[96];
			std::snprintf(text, sizeof(text), "its logic CRC is 0x%08X, not 0x%08X", after, before);
			fail(text);
		}
		else
			std::printf("damaged: the good map after the %s cases: the same logic CRC 0x%08X\n", kind.name.c_str(), after);
		leaveGame();
	}
	// Far above any file of the game's: a size taken from a damaged file was trusted.
	if (peakMegabytes() > 6000)
	{
		std::printf("damaged: FAIL: peak memory %ld MB\n", peakMegabytes());
		++s_failures;
	}
	s_inRun = false;
	return s_failures;
}

}
