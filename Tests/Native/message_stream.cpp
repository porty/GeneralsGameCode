// GameEngine::init's TheMessageStream natively: production GameMessages created
// for the local player, appended and inserted, passed through prioritized
// translators and handed to TheCommandList, including WIDECHAR arguments carried
// as UTF-16 units through Common/WideCharWire.h (ControlBarCallback's beacon text
// and GameLogic::onSetBeaconText's join).
#include "Headless/headless_startup.h"
#include "Reference/xfer_crc_inputs.h"

#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/WideCharWire.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)

namespace {

// Records what it sees; destroys one message type.
class RecordingTranslator : public GameMessageTranslator
{
public:
	RecordingTranslator(std::vector<std::string> &log, const char *name, GameMessage::Type destroy)
		: m_log(log), m_name(name), m_destroy(destroy) {}

	virtual GameMessageDisposition translateGameMessage(const GameMessage *msg) override
	{
		m_log.push_back(m_name + ":" + msg->getCommandAsString());
		return msg->getType() == m_destroy ? DESTROY_MESSAGE : KEEP_MESSAGE;
	}

private:
	std::vector<std::string> &m_log;
	std::string m_name;
	GameMessage::Type m_destroy;
};

// The beacon text a player types: one WIDECHAR argument per UTF-16 unit, as
// ControlBarCallback sends it (a non-BMP character is a surrogate pair).
GameMessage *appendBeaconText(const UnicodeString &text)
{
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_SET_BEACON_TEXT);
	std::vector<WideCharWire::Unit> units;
	WideCharWire::appendUnits(text.str(), text.getLength(), units);
	for (size_t i = 0; i < units.size(); ++i)
		msg->appendWideCharArgument(WideCharWire::fromUnit(units[i]));
	return msg;
}

// GameLogic::onSetBeaconText's join of the arguments into native text.
UnicodeString joinBeaconText(const GameMessage *msg)
{
	std::vector<WideCharWire::Unit> units;
	for (Int i = 0; i < msg->getArgumentCount(); ++i)
	{
		CHECK(msg->getArgumentDataType(i) == ARGUMENTDATATYPE_WIDECHAR);
		units.push_back(WideCharWire::toUnit(msg->getArgument(i)->wChar));
	}
	std::vector<wchar_t> text;
	WideCharWire::decodeUnits(units, text);
	return UnicodeString(&text[0]);
}

void testMessageStream()
{
	CHECK(TheMessageStream != nullptr && TheMessageStream->isReadyForMessages());

	std::vector<std::string> log;
	// Lower priority values run first; equal priorities keep their attach order.
	const TranslatorID late = TheMessageStream->attachTranslator(
		NEW RecordingTranslator(log, "late", GameMessage::MSG_INVALID), 30);
	TheMessageStream->attachTranslator(NEW RecordingTranslator(log, "first", GameMessage::MSG_META_CHAT_ALLIES), 10);
	TheMessageStream->attachTranslator(NEW RecordingTranslator(log, "second", GameMessage::MSG_INVALID), 10);
	CHECK(TheMessageStream->findTranslator(late) != nullptr);

	// Typed arguments, created for the local (neutral) player.
	GameMessage *crc = TheMessageStream->appendMessage(GameMessage::MSG_LOGIC_CRC);
	crc->appendIntegerArgument(-7);
	crc->appendRealArgument(1.5f);
	crc->appendBooleanArgument(TRUE);
	Coord3D where = { 10.0f, -20.0f, 0.5f };
	crc->appendLocationArgument(where);
	crc->appendObjectIDArgument(ObjectID(42));
	CHECK(crc->getPlayerIndex() == ThePlayerList->getLocalPlayer()->getPlayerIndex());
	CHECK(crc->getArgumentCount() == 5 && crc->getArgumentDataType(3) == ARGUMENTDATATYPE_LOCATION);

	const UnicodeString beaconText(L"B\u00e9 \U0001F600!");
	GameMessage *beacon = appendBeaconText(beaconText);
	// 'B', U+00E9, ' ', a surrogate pair for U+1F600, '!': six units, five native characters.
	CHECK(beaconText.getLength() == 5 && beacon->getArgumentCount() == 6);
	CHECK(WideCharWire::toUnit(beacon->getArgument(3)->wChar) == 0xD83D
		&& WideCharWire::toUnit(beacon->getArgument(4)->wChar) == 0xDE00);

	TheMessageStream->appendMessage(GameMessage::MSG_META_CHAT_ALLIES);
	GameMessage *inserted = TheMessageStream->insertMessage(GameMessage::MSG_CLEAR_GAME_DATA, crc);
	CHECK(crc->next() == inserted && inserted->next() == beacon);
	CHECK(TheMessageStream->containsMessageOfType(GameMessage::MSG_META_CHAT_ALLIES));

	TheMessageStream->propagateMessages();
	CHECK(TheMessageStream->getFirstMessage() == nullptr);

	// Each translator saw the stream in order; "first" destroyed the chat message.
	const std::vector<std::string> expected = {
		"first:MSG_LOGIC_CRC", "first:MSG_CLEAR_GAME_DATA", "first:MSG_SET_BEACON_TEXT", "first:MSG_META_CHAT_ALLIES",
		"second:MSG_LOGIC_CRC", "second:MSG_CLEAR_GAME_DATA", "second:MSG_SET_BEACON_TEXT",
		"late:MSG_LOGIC_CRC", "late:MSG_CLEAR_GAME_DATA", "late:MSG_SET_BEACON_TEXT",
	};
	for (size_t i = 0; i < log.size() && i < expected.size(); ++i)
		if (log[i] != expected[i])
			std::fprintf(stderr, "translator log %zu: %s, expected %s\n", i, log[i].c_str(), expected[i].c_str());
	CHECK(log == expected);

	// The survivors reached TheCommandList, arguments intact.
	GameMessage *msg = TheCommandList->getFirstMessage();
	CHECK(msg != nullptr && msg->getType() == GameMessage::MSG_LOGIC_CRC);
	CHECK(msg->getArgument(0)->integer == -7 && msg->getArgument(1)->real == 1.5f && msg->getArgument(2)->boolean);
	CHECK(msg->getArgument(3)->location.x == 10.0f && msg->getArgument(3)->location.y == -20.0f);
	CHECK(msg->getArgument(4)->objectID == ObjectID(42));
	msg = msg->next();
	CHECK(msg != nullptr && msg->getType() == GameMessage::MSG_CLEAR_GAME_DATA && msg->getArgumentCount() == 0);
	msg = msg->next();
	CHECK(msg != nullptr && msg->getType() == GameMessage::MSG_SET_BEACON_TEXT);
	CHECK(joinBeaconText(msg) == beaconText);
	CHECK(msg->next() == nullptr);
	CHECK(!TheCommandList->containsMessageOfType(GameMessage::MSG_META_CHAT_ALLIES));

	// A removed translator no longer sees messages.
	TheMessageStream->removeTranslator(late);
	CHECK(TheMessageStream->findTranslator(late) == nullptr);
	log.clear();
	TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
	TheMessageStream->propagateMessages();
	CHECK(log.size() == 2 && log[1] == "second:MSG_CLEAR_GAME_DATA");

	// GameLogic consumes the command list each frame; the engine's reset clears it.
	TheCommandList->reset();
	CHECK(TheCommandList->getFirstMessage() == nullptr);
}

int runCase()
{
	headless::Fixture fixture("message_stream");
	fixture.writeFile("Data/INI/Default/GameData.ini", xfer_crc_inputs::kDefaultGameData);
	fixture.writeFile("Data/INI/GameData.ini", xfer_crc_inputs::kGameDataOverride);
	fixture.writeFile("Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Rank.ini", "Rank 1\r\n  SkillPointsNeeded = 0\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Default/PlayerTemplate.ini", "");
	fixture.writeFile("Data/INI/PlayerTemplate.ini", "");

	headless::Startup startup;
	startup.initMemory();
	std::vector<std::string> args = { "native_message_stream_test", "-headless", "-setCwd", fixture.root() };
	std::vector<char *> argv;
	for (std::string &arg : args)
		argv.push_back(&arg[0]);
	startup.parseCommandLineForStartup(int(argv.size()), argv.data());
	startup.initFileSystems();
	startup.initGlobalData();
	startup.initMessageStream();
	startup.initRankAndPlayerTemplates();
	// GameMessage's constructor reads the local player (ThePlayerList, created
	// after the stream in GameEngine::init but before any message).
	startup.initTeamsAndPlayers();

	testMessageStream();

	startup.shutdownFileSystems();
	startup.shutdownMemory();
	return 0;
}

} // namespace

int main()
{
	const int result = runCase();
	if (result == 0)
		std::printf("native_message_stream: ok\n");
	return result;
}
