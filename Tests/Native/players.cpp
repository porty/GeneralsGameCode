// The production player block natively: Dict, SidesList, TeamFactory,
// PlayerList/Player, over synthetic map-like side and team dictionaries (what a
// map's SidesList chunk holds: one dictionary per side, one per team) and the
// player templates loaded from INI, in GameLogic::startNewGame's order
// (validateSides, then each side's Player::initFromDict as PlayerList::newGame
// does). Teams are not created: every Team writes to TheScriptEngine.
#include "Headless/headless_startup.h"
#include "Reference/xfer_crc_inputs.h"

#include "Common/Dict.h"
#include "Common/GameUtility.h"
#include "Common/GlobalData.h"
#include "Common/Money.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Team.h"
#include "Common/WellKnownKeys.h"
#include "GameLogic/SidesList.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)

namespace {

// Player templates (Default\ then the plain file). No intrinsic sciences: a
// player acquiring a science notifies TheScriptEngine, which is not ported.
const char kDefaultPlayerTemplates[] =
	"PlayerTemplate FactionNative\r\n"
	"  Side = Native\r\n"
	"  BaseSide = Native\r\n"
	"  PlayableSide = Yes\r\n"
	"  StartMoney = 10000\r\n"
	"  PreferredColor = R:0 G:0 B:255\r\n"
	"End\r\n";
const char kPlayerTemplates[] =
	"PlayerTemplate FactionRival\r\n"
	"  Side = Rival\r\n"
	"  BaseSide = Rival\r\n"
	"  PlayableSide = Yes\r\n"
	"  StartMoney = 500\r\n"
	"  PreferredColor = R:255 G:0 B:0\r\n"
	"End\r\n";

// Dict: typed values, copy-on-write sharing, removal and the sorted key order the
// binary search relies on (keys inserted out of order).
void testDict()
{
	const NameKeyType kInt = NAMEKEY("nativeInt");
	const NameKeyType kReal = NAMEKEY("nativeReal");
	const NameKeyType kBool = NAMEKEY("nativeBool");
	const NameKeyType kAscii = NAMEKEY("nativeAscii");
	const NameKeyType kUnicode = NAMEKEY("nativeUnicode");
	const NameKeyType kMissing = NAMEKEY("nativeMissing");

	Dict d;
	CHECK(d.getPairCount() == 0);
	d.setUnicodeString(kUnicode, UnicodeString(L"H\u00e9llo \U0001F600"));
	d.setInt(kInt, -123456789);
	d.setAsciiString(kAscii, AsciiString("ascii value"));
	d.setReal(kReal, 2.5f);
	d.setBool(kBool, TRUE);
	CHECK(d.getPairCount() == 5);
	for (Int i = 1; i < d.getPairCount(); ++i)
		CHECK(d.getNthKey(i - 1) < d.getNthKey(i));

	Bool exists = FALSE;
	CHECK(d.getInt(kInt, &exists) == -123456789 && exists);
	CHECK(d.getReal(kReal) == 2.5f);
	CHECK(d.getBool(kBool) == TRUE);
	CHECK(d.getAsciiString(kAscii) == "ascii value");
	CHECK(d.getUnicodeString(kUnicode) == UnicodeString(L"H\u00e9llo \U0001F600"));
	CHECK(d.getType(kUnicode) == Dict::DICT_UNICODESTRING && d.getType(kReal) == Dict::DICT_REAL);
	d.getInt(kMissing, &exists);
	CHECK(!exists);

	// Copies share the data until one of them changes.
	Dict copy(d);
	copy.setInt(kInt, 7);
	copy.setAsciiString(kAscii, AsciiString("changed"));
	CHECK(d.getInt(kInt) == -123456789 && d.getAsciiString(kAscii) == "ascii value");
	CHECK(copy.getInt(kInt) == 7 && copy.getAsciiString(kAscii) == "changed");
	CHECK(copy.getUnicodeString(kUnicode) == d.getUnicodeString(kUnicode));

	Dict assigned;
	assigned = copy;
	CHECK(assigned.remove(kUnicode) && !assigned.remove(kUnicode));
	CHECK(assigned.getPairCount() == 4 && copy.getPairCount() == 5);
	assigned.copyPairFrom(d, kUnicode);
	CHECK(assigned.getUnicodeString(kUnicode) == d.getUnicodeString(kUnicode));

	// Growing past the first allocation keeps every pair.
	Dict grown;
	for (Int i = 0; i < 40; ++i)
	{
		AsciiString name;
		name.format("nativeGrow%d", i);
		grown.setInt(NAMEKEY(name), i * 3);
	}
	for (Int i = 0; i < 40; ++i)
	{
		AsciiString name;
		name.format("nativeGrow%d", i);
		CHECK(grown.getInt(NAMEKEY(name)) == i * 3);
	}
	grown.clear();
	CHECK(grown.getPairCount() == 0);
}

// One side dictionary as a map stores it.
Dict makeSide(const char *name, const char *faction, Bool human, const char *allies, const char *enemies)
{
	Dict d;
	d.setAsciiString(TheKey_playerName, AsciiString(name));
	d.setUnicodeString(TheKey_playerDisplayName, UnicodeString(L"Native \u00e9 \U0001F600"));
	d.setAsciiString(TheKey_playerFaction, AsciiString(faction));
	d.setBool(TheKey_playerIsHuman, human);
	d.setAsciiString(TheKey_playerAllies, AsciiString(allies));
	d.setAsciiString(TheKey_playerEnemies, AsciiString(enemies));
	return d;
}

Dict makeTeam(const char *name, const char *owner, Bool singleton)
{
	Dict d;
	d.setAsciiString(TheKey_teamName, AsciiString(name));
	d.setAsciiString(TheKey_teamOwner, AsciiString(owner));
	d.setBool(TheKey_teamIsSingleton, singleton);
	return d;
}

void testPlayers()
{
	TheSidesList = MSGNEW("GameEngineSubsystem") SidesList();
	TheSidesList->init();
	TheTeamFactory = MSGNEW("GameEngineSubsystem") TeamFactory();
	TheTeamFactory->init();
	ThePlayerList = MSGNEW("GameEngineSubsystem") PlayerList();
	ThePlayerList->init();

	// Before a game only the neutral player exists, and it is the local one.
	Player *neutral = ThePlayerList->getNeutralPlayer();
	CHECK(neutral != nullptr && ThePlayerList->getPlayerCount() == 1);
	CHECK(ThePlayerList->getLocalPlayer() == neutral && neutral->getPlayerIndex() == 0);
	CHECK(rts::getObservedOrLocalPlayer_Safe() == neutral && rts::getObservedOrLocalPlayerIndex_Safe() == 0);
	CHECK(neutral->getPlayerType() == PLAYER_COMPUTER && neutral->getPlayerTemplate() == nullptr);
	CHECK(neutral->getPlayerColor() == Color(0xFFFFFFFF) && neutral->getSide().isEmpty()); // Player.cpp NEUTRAL_PLAYER_COLOR
	CHECK(ThePlayerList->getNthPlayer(MAX_PLAYER_COUNT - 1) != nullptr && ThePlayerList->getNthPlayer(MAX_PLAYER_COUNT) == nullptr);

	// The map's sides: the neutral side (empty name) and three human sides, with
	// their default teams ("team" + player name, singletons) and one extra team.
	// The third side's default team is missing: validateSides adds it, as it
	// repairs a map in GameLogic::startNewGame.
	Dict neutralSide;
	neutralSide.setAsciiString(TheKey_playerName, AsciiString(""));
	neutralSide.setAsciiString(TheKey_playerFaction, AsciiString(""));
	TheSidesList->addSide(&neutralSide);
	Dict human = makeSide("NativeHuman", "FactionNative", TRUE, "NativeFriend", "NativeRival");
	human.setInt(TheKey_playerColor, 0x00123456);
	TheSidesList->addSide(&human);
	Dict rival = makeSide("NativeRival", "FactionRival", TRUE, "", "NativeHuman NativeFriend");
	TheSidesList->addSide(&rival);
	Dict ally = makeSide("NativeFriend", "FactionNative", TRUE, "NativeHuman", "NativeRival");
	TheSidesList->addSide(&ally);
	const char *const defaultTeams[][2] = { { "team", "" }, { "teamNativeHuman", "NativeHuman" }, { "teamNativeRival", "NativeRival" } };
	for (const auto &team : defaultTeams)
	{
		Dict d = makeTeam(team[0], team[1], TRUE);
		TheSidesList->addTeam(&d);
	}
	Dict extraTeam = makeTeam("NativeStrikeTeam", "NativeRival", FALSE);
	TheSidesList->addTeam(&extraTeam);
	CHECK(TheSidesList->getNumTeams() == 4 && TheSidesList->findTeamInfo("teamNativeFriend") == nullptr);

	TheSidesList->validateSides();
	CHECK(TheSidesList->getNumSides() == 4 && TheSidesList->getNumTeams() == 5);
	Int sideIndex = -1;
	CHECK(TheSidesList->findSideInfo("NativeRival", &sideIndex) != nullptr && sideIndex == 2);
	TeamsInfo *added = TheSidesList->findTeamInfo("teamNativeFriend");
	CHECK(added != nullptr && added->getDict()->getAsciiString(TheKey_teamOwner) == "NativeFriend"
		&& added->getDict()->getBool(TheKey_teamIsSingleton));
	CHECK(TheSidesList->isPlayerDefaultTeam(TheSidesList->findTeamInfo("teamNativeHuman")));
	CHECK(!TheSidesList->isPlayerDefaultTeam(TheSidesList->findTeamInfo("NativeStrikeTeam")));

	// PlayerList::newGame's per-side step (Player::initFromDict on the next slot).
	// newGame itself then creates the teams (TeamFactory::initFromSides), and every
	// Team constructor writes to TheScriptEngine, which is not ported: it cannot
	// run natively yet, so the players are initialized here as it does.
	Player *players[3];
	for (Int i = 1; i < TheSidesList->getNumSides(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer(i);
		p->initFromDict(TheSidesList->getSideInfo(i)->getDict());
		players[i - 1] = p;
	}
	Player *p1 = players[0];
	Player *p2 = players[1];
	Player *p3 = players[2];

	// Templates, money, colors, names and per-player state.
	CHECK(p1->getPlayerType() == PLAYER_HUMAN && p2->getPlayerType() == PLAYER_HUMAN);
	CHECK(p1->getSide() == "Native" && p2->getSide() == "Rival" && p2->getBaseSide() == "Rival");
	CHECK(p1->getPlayerTemplate() == ThePlayerTemplateStore->findPlayerTemplate(NAMEKEY("FactionNative")));
	CHECK(p1->getMoney()->countMoney() == 10000 && p2->getMoney()->countMoney() == 500);
	CHECK(p1->getPlayerColor() == Color(0xFF123456) && p2->getPlayerColor() == Color(0xFFFF0000));
	CHECK(p1->getPlayerDisplayName() == UnicodeString(L"Native \u00e9 \U0001F600"));
	CHECK(p1->getPlayerNameKey() == NAMEKEY("NativeHuman") && p3->getPlayerNameKey() == NAMEKEY("NativeFriend"));
	CHECK(p1->isPlayerActive() && !p1->isPlayerObserver() && p1->isPlayableSide());
	CHECK(!p1->hasAnyObjects() && !p1->hasAnyBuildFacility());
	// (Energy reads TheGameLogic's frame, which is not ported.)
	CHECK(p1->getResourceGatheringManager() != nullptr && p1->getTunnelSystem() != nullptr);
	CHECK(p1->getRankLevel() == 1 && p1->getSciencePurchasePoints() == 0);

	// Player relationships (newGame's allies/enemies step); with no team a
	// relationship query answers NEUTRAL.
	p1->setPlayerRelationship(p2, ENEMIES);
	p1->setPlayerRelationship(p3, ALLIES);
	CHECK(p1->getRelationship(nullptr) == NEUTRAL);
	CHECK(p1->removePlayerRelationship(p2) && !p1->removePlayerRelationship(p2));

	// The local player can be changed, and is never null.
	ThePlayerList->setLocalPlayer(p3);
	CHECK(ThePlayerList->getLocalPlayer() == p3 && rts::getObservedOrLocalPlayer_Safe() == p3);
	CHECK(rts::getObservedOrLocalPlayerIndex_Safe() == p3->getPlayerIndex());
	ThePlayerList->setLocalPlayer(nullptr); // asserts, then picks the neutral player
	CHECK(ThePlayerList->getLocalPlayer() == neutral);
	CHECK(TheTeamFactory->findTeam("teamNativeHuman") == nullptr);

	// GameLogic::reset order: the player list (players back to their initial
	// state), then the sides.
	ThePlayerList->reset();
	CHECK(ThePlayerList->getPlayerCount() == 1 && ThePlayerList->getLocalPlayer() == neutral);
	CHECK(p1->getPlayerTemplate() == nullptr && p1->getSide().isEmpty());
	TheSidesList->reset();
	CHECK(TheSidesList->getNumSides() == 0 && TheSidesList->getNumTeams() == 0);

	delete ThePlayerList;
	ThePlayerList = nullptr;
	delete TheTeamFactory;
	TheTeamFactory = nullptr;
	delete TheSidesList;
	TheSidesList = nullptr;
}

int runCase()
{
	headless::Fixture fixture("players");
	fixture.writeFile("Data/INI/Default/GameData.ini", xfer_crc_inputs::kDefaultGameData);
	fixture.writeFile("Data/INI/GameData.ini", xfer_crc_inputs::kGameDataOverride);
	fixture.writeFile("Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
	// (The shared science and rank data name CSF labels; this test loads no string table.)
	fixture.writeFile("Data/INI/Default/Science.ini", "Science SCIENCE_NativeTest\r\n  SciencePurchasePointCost = 1\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Science.ini", "");
	fixture.writeFile("Data/INI/Rank.ini", "Rank 1\r\n  SkillPointsNeeded = 0\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Default/PlayerTemplate.ini", kDefaultPlayerTemplates);
	fixture.writeFile("Data/INI/PlayerTemplate.ini", kPlayerTemplates);

	// The audio INI AudioManager::init requires (Money::deposit plays its sound).
	fixture.writeFile("Data/INI/AudioSettings.ini", "AudioSettings\r\n  AudioRoot = Data\\Audio\r\nEnd\r\n");
	for (const char *name : { "Music", "SoundEffects", "Speech", "Voice" })
	{
		fixture.writeFile(std::string("Data/INI/Default/") + name + ".ini", "");
		fixture.writeFile(std::string("Data/INI/") + name + ".ini", "");
	}
	fixture.writeFile("Data/INI/MiscAudio.ini", "MiscAudio\r\nEnd\r\n");

	headless::Startup startup;
	startup.initMemory();
	std::vector<std::string> args = { "native_players_test", "-headless", "-setCwd", fixture.root() };
	std::vector<char *> argv;
	for (std::string &arg : args)
		argv.push_back(&arg[0]);
	startup.parseCommandLineForStartup(int(argv.size()), argv.data());
	startup.initFileSystems();
	startup.initGlobalData();
	startup.initScienceStore();
	startup.initAudio();
	startup.initRankAndPlayerTemplates();

	testDict();
	testPlayers();

	startup.shutdownFileSystems();
	startup.shutdownMemory();
	return 0;
}

} // namespace

int main()
{
	const int result = runCase();
	if (result == 0)
		std::printf("native_players: ok\n");
	return result;
}
