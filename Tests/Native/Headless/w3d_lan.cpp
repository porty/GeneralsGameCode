// The native W3D client played over a network (w3d_frame.h, checkLan; batch
// 49): one client of several, each in a process and a network namespace of
// its own (Tests/Native/lan_net.py makes them and their private network,
// Tests/Native/lan_test.py is the player). This end is obedient: it runs the
// engine's frames and, between two of them, the commands that arrive on the
// descriptor RTS_W3D_LAN names (a socket pair's end), one line each, its
// words separated by tabs, each answered by one line: "ok JSON" or "err TEXT".
//
// The menus are driven as a player does (w3d_saveload.cpp): synthetic SDL
// events at the places of the engine's own windows, on SDL's offscreen
// driver. In the match the bot (the command "bot") appends the messages the
// command card and the mouse append, of as many kinds as it finds a use for;
// what reaches the simulation is what the network delivers.
//
// Every logic frame of a network game leaves the logic's CRC in
// RUN_DIR/lan_crc_N.txt ("FRAME CRC"; N counts the process's games), so two
// clients are compared frame by frame, not only where the game itself does.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include <windows.h>

#include "w3d_frame.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "SDL3Device/GameClient/SDL3Window.h"

#include "Common/BuildAssistant.h"
#include "Common/FramePacer.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/Money.h"
#include "Common/MultiplayerSettings.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/ProductionPrerequisite.h"
#include "Common/Science.h"
#include "Common/SpecialPower.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/Gadget.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Shell.h"
#include "GameClient/View.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/ObjectIter.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/NativeLANBuild.h"
#include "Common/NativeINIRetailCRC.h"
#include "GameNetwork/NativeNetGuard.h"
#include "GameNetwork/NetCommandList.h"
#include "GameNetwork/NetPacket.h"
#include "GameNetwork/NetworkInterface.h"

#include <SDL3/SDL.h>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <string>
#include <vector>

extern NetworkInterface *TheNetwork;

namespace w3dframe
{

namespace
{

int s_failures = 0;
int s_fd = -1;
std::string s_in;					///< received, not yet a whole line
int s_delayMs = 5;					///< slept after each engine update (another machine's frame rate)
UnsignedInt s_lastFrame = 0;
int s_games = 0;					///< the network games of this process
bool s_inNetGame = false;
FILE *s_crcFile = nullptr;
bool s_played = false;	///< whether the local player was in the network game at the last frame
/// The last network game as this client saw it while it played (batch 51e:
/// the match test judges a match the computer players won after the score
/// screens, where the game's own state is gone). A human player's client
/// leaves when its player is defeated, so each sees the defeats up to its
/// own; those it saw must be at the same frames as everywhere else.
struct LastGame
{
	UnsignedInt endFrame = 0;	///< VictoryConditions' frame a single alliance remained (0: none)
	bool mismatch = false;		///< a CRC mismatch seen
	bool victory = false, defeat = false;	///< the local player's
	std::map<Int, std::pair<UnsignedInt, bool>> defeated;	///< player index: the logic frame its defeat was first seen, human
	std::vector<Int> humans;	///< the human players' indices
} s_lastGame;
std::deque<std::string> s_messages;	///< the in-game messages shown (chat and others), newest last
std::string s_lastMessages[8];

std::string fmt(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *format, ...)
{
	char buf[2048];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buf, sizeof(buf), format, args);
	va_end(args);
	return buf;
}

void note(const std::string &what)
{
	std::printf("lan: %s\n", what.c_str());
	std::fflush(stdout);
}

/// A wide string as UTF-8 (the engine's WideChar: a code point natively).
std::string utf8(const UnicodeString &s)
{
	std::string out;
	for (Int i = 0; i < s.getLength(); ++i)
	{
		const unsigned c = unsigned(s.getCharAt(i));
		if (c < 0x80)
			out += char(c);
		else if (c < 0x800)
			out += char(0xC0 | (c >> 6)), out += char(0x80 | (c & 0x3F));
		else if (c < 0x10000)
			out += char(0xE0 | (c >> 12)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
		else
			out += char(0xF0 | ((c >> 18) & 7)), out += char(0x80 | ((c >> 12) & 0x3F)), out += char(0x80 | ((c >> 6) & 0x3F)), out += char(0x80 | (c & 0x3F));
	}
	return out;
}

std::string quoted(const std::string &s)
{
	std::string out = "\"";
	for (const char ch : s)
	{
		const unsigned char c = (unsigned char)ch;
		if (c == '"' || c == '\\')
			out += '\\', out += ch;
		else if (c < 0x20)
			out += fmt("\\u%04x", c);
		else
			out += ch;
	}
	return out + "\"";
}

std::string quoted(const UnicodeString &s) { return quoted(utf8(s)); }

/// A JSON object, a member at a time.
struct Json
{
	std::string text = "{";
	Json &add(const char *name, const std::string &raw)
	{
		text += (text.size() > 1 ? "," : "") + quoted(std::string(name)) + ":" + raw;
		return *this;
	}
	Json &num(const char *name, long long v) { return add(name, fmt("%lld", v)); }
	Json &real(const char *name, double v) { return add(name, fmt("%.3f", v)); }
	Json &flag(const char *name, bool v) { return add(name, v ? "true" : "false"); }
	Json &str(const char *name, const std::string &v) { return add(name, quoted(v)); }
	Json &str(const char *name, const UnicodeString &v) { return add(name, quoted(v)); }
	std::string done() const { return text + "}"; }
};

std::string listOf(const std::vector<std::string> &raw)
{
	std::string out = "[";
	for (size_t i = 0; i < raw.size(); ++i)
		out += (i ? "," : "") + raw[i];
	return out + "]";
}

// InGameUI's messages are private: reached through an explicit instantiation
// (which may name private members), as save_load_script.cpp does.
struct MessagesTag
{
	friend auto uiMessages(MessagesTag);
};
template <auto M>
struct ReachMessages
{
	friend auto uiMessages(MessagesTag) { return M; }
};
template struct ReachMessages<&InGameUI::m_uiMessages>;

/// The new lines among the messages on the screen (the newest is the first).
void watchMessages()
{
	if (!TheInGameUI)
		return;
	const auto &shown = TheInGameUI->*uiMessages(MessagesTag());
	const size_t n = std::min<size_t>(sizeof(shown) / sizeof(shown[0]), 8);
	std::vector<std::string> now;
	for (size_t i = 0; i < n; ++i)
		now.push_back(utf8(shown[i].fullText));
	// How many lines the old ones moved down by.
	size_t added = 0;
	for (; added < n; ++added)
	{
		bool same = true;
		for (size_t i = 0; i + added < n && same; ++i)
			same = now[i + added] == s_lastMessages[i] || (now[i + added].empty() && !s_lastMessages[i].empty());
		if (same)
			break;
	}
	for (size_t i = added; i-- > 0;)
		if (!now[i].empty())
		{
			s_messages.push_back(now[i]);
			note("message: " + now[i]);
		}
	for (size_t i = 0; i < n; ++i)
		s_lastMessages[i] = now[i];
	while (s_messages.size() > 500)
		s_messages.pop_front();
}

bool inNetGame()
{
	return TheGameLogic && TheGameLogic->isInGame() && !TheGameLogic->isLoadingMap() && TheGameLogic->isInMultiplayerGame();
}

std::string runFile(const std::string &name)
{
	const char *dir = std::getenv("RTS_HEADLESS_RUN_DIR");
	return std::string(dir ? dir : ".") + "/" + name;
}

void bot();

/// Engine frames; the CRC of each logic frame of a network game.
void frames(int n)
{
	for (int i = 0; i < n; ++i)
	{
		if (TheGameEngine->getQuitting())
			return;
		TheGameEngine->update();
		watchMessages();
		const bool net = inNetGame();
		if (net && !s_inNetGame)
		{
			++s_games;
			s_crcFile = std::fopen(runFile(fmt("lan_crc_%d.txt", s_games)).c_str(), "w");
			s_lastFrame = 0;
			s_lastGame = LastGame();
			note(fmt("network game %d begins", s_games));
		}
		else if (!net && s_inNetGame)
		{
			note(fmt("network game %d is over after logic frame %u", s_games, s_lastFrame));
			if (s_crcFile)
				std::fclose(s_crcFile);
			s_crcFile = nullptr;
		}
		s_inNetGame = net;
		// Once the local player leaves, its logic runs on alone until its last
		// packets are acknowledged (Network::isFrameDataReady): no CRC of those
		// frames is anybody else's. (A name it has only while it plays.)
		const bool plays = net && TheNetwork && !TheNetwork->getPlayerName(TheNetwork->getLocalPlayerID()).isEmpty();
		if (s_played && !plays && s_crcFile)
		{
			std::fclose(s_crcFile);
			s_crcFile = nullptr;
		}
		s_played = plays;
		if (net && TheGameLogic->getFrame() != s_lastFrame)
		{
			s_lastFrame = TheGameLogic->getFrame();
			s_lastGame.mismatch = s_lastGame.mismatch || (TheNetwork && TheNetwork->sawCRCMismatch());
			if (plays && TheVictoryConditions)	// (not the frames run on alone after leaving)
			{
				s_lastGame.endFrame = TheVictoryConditions->getEndFrame();
				s_lastGame.victory = TheVictoryConditions->isLocalAlliedVictory();
				s_lastGame.defeat = TheVictoryConditions->isLocalDefeat();
				s_lastGame.humans.clear();
				for (Int i = 0; ThePlayerList && i < ThePlayerList->getPlayerCount(); ++i)
				{
					Player *p = ThePlayerList->getNthPlayer(i);
					if (!p || !p->getPlayerTemplate() || !p->getPlayerTemplate()->isPlayableSide())
						continue;
					const bool human = p->getPlayerType() == PLAYER_HUMAN;
					if (human)
						s_lastGame.humans.push_back(i);
					if (TheVictoryConditions->hasSinglePlayerBeenDefeated(p) && !s_lastGame.defeated.count(i))
						s_lastGame.defeated[i] = std::make_pair(s_lastFrame, human);
				}
			}
			if (s_crcFile)
			{
				std::fprintf(s_crcFile, "%u %08X\n", s_lastFrame, TheGameLogic->getCRC(CRC_RECALC));
				std::fflush(s_crcFile);
			}
			bot();
		}
		if (s_delayMs > 0)
			usleep(useconds_t(s_delayMs) * 1000);
	}
}

template <typename Cond> bool framesUntilSeconds(Cond cond, double seconds)
{
	const auto start = std::chrono::steady_clock::now();
	const double limit = seconds * testTimeScale();
	while (!cond() && !TheGameEngine->getQuitting() && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < limit)
		frames(1);
	return cond();
}

// ------------------------------------------------------------------ the input

SDL_WindowID windowId()
{
	SDL3Window *w = w3dnative::inputWindow();
	return w && w->getWindow() ? SDL_GetWindowID(w->getWindow()) : 0;
}

void pushFocus()
{
	SDL_Event e = {};
	e.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
	e.window.windowID = windowId();
	SDL_PushEvent(&e);
}

void pushMotion(float x, float y)
{
	SDL_Event e = {};
	e.type = SDL_EVENT_MOUSE_MOTION;
	e.motion.windowID = windowId();
	e.motion.x = w3dframe::windowUnits(std::floor(x) + 0.5f);
	e.motion.y = w3dframe::windowUnits(std::floor(y) + 0.5f);
	SDL_PushEvent(&e);
}

void pushButton(Uint8 button, bool down, float x, float y)
{
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.windowID = windowId();
	e.button.button = button;
	e.button.down = down;
	e.button.clicks = 1;
	e.button.x = w3dframe::windowUnits(std::floor(x) + 0.5f);
	e.button.y = w3dframe::windowUnits(std::floor(y) + 0.5f);
	SDL_PushEvent(&e);
}

void pushKey(SDL_Scancode scancode, bool down, SDL_Keymod mod = SDL_KMOD_NONE)
{
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.windowID = windowId();
	e.key.scancode = scancode;
	e.key.key = SDL_GetKeyFromScancode(scancode, mod, false);
	e.key.mod = mod;
	e.key.down = down;
	SDL_PushEvent(&e);
}

void tapKey(SDL_Scancode scancode)
{
	pushKey(scancode, true);
	frames(2);
	pushKey(scancode, false);
	frames(2);
}

std::chrono::steady_clock::time_point s_lastClick;
int s_lastX = -1000, s_lastY = -1000;

void clickAt(int x, int y, Uint8 button = SDL_BUTTON_LEFT, bool twice = false)
{
	// Never a double click by accident (the game list joins on one).
	if (std::abs(x - s_lastX) < 16 && std::abs(y - s_lastY) < 16)
		framesUntilSeconds([] { return std::chrono::steady_clock::now() - s_lastClick > std::chrono::milliseconds(700); }, 2.0);
	pushMotion(float(x), float(y));
	frames(2);
	for (int i = 0; i < (twice ? 2 : 1); ++i)
	{
		pushButton(button, true, float(x), float(y));
		pushButton(button, false, float(x), float(y));
		frames(2);
	}
	s_lastClick = std::chrono::steady_clock::now();
	s_lastX = x, s_lastY = y;
}

GameWindow *windowNamed(const std::string &name)
{
	return TheWindowManager->winGetWindowFromId(nullptr, (Int)TheNameKeyGenerator->nameToKey(name.c_str()));
}

bool shown(GameWindow *window)
{
	for (GameWindow *w = window; w; w = w->winGetParent())
		if (w->winIsHidden())
			return false;
	return window != nullptr;
}

bool enabled(GameWindow *window)
{
	for (GameWindow *w = window; w; w = w->winGetParent())
		if (!w->winGetEnabled())
			return false;
	return shown(window);
}

bool settled()
{
	return TheShell && TheShell->isAnimFinished() && (!TheTransitionHandler || TheTransitionHandler->isFinished());
}

std::string topScreen()
{
	WindowLayout *top = TheShell ? TheShell->top() : nullptr;
	return top ? std::string(top->getFilename().str()) : std::string("(none)");
}

/// A click at the centre of W; why not, else empty.
std::string clickWindow(GameWindow *w, const std::string &name)
{
	if (!enabled(w))
		return name + (shown(w) ? " is disabled" : w ? " is not shown" : " does not exist");
	Int x = 0, y = 0, width = 0, height = 0;
	w->winGetScreenPosition(&x, &y);
	w->winGetSize(&width, &height);
	const int cx = x + width / 2, cy = y + height / 2;
	if (cx < 0 || cy < 0 || cx >= int(TheDisplay->getWidth()) || cy >= int(TheDisplay->getHeight()))
		return fmt("%s is off the screen (%d, %d)", name.c_str(), cx, cy);
	pushMotion(float(cx), float(cy));
	frames(2);
	framesUntilSeconds([] { return settled(); }, 10.0);
	note(fmt("click on %s at (%d, %d)", name.c_str(), cx, cy));
	clickAt(cx, cy);
	return std::string();
}

std::string clickNamed(const std::string &name, double seconds)
{
	framesUntilSeconds([&] { return enabled(windowNamed(name)) && settled(); }, seconds);
	if (!settled())
		return "the menus' transitions did not end for " + name;
	return clickWindow(windowNamed(name), name);
}

/// A click on the list's row INDEX (scrolled to with the list's own means).
std::string clickRow(GameWindow *list, const std::string &name, Int index, bool twice = false)
{
	if (!enabled(list))
		return name + " is not shown or disabled";
	if (index < 0 || index >= GadgetListBoxGetNumEntries(list))
		return fmt("%s has no row %d (%d)", name.c_str(), int(index), int(GadgetListBoxGetNumEntries(list)));
	Int lx = 0, ly = 0, lw = 0, lh = 0;
	list->winGetScreenPosition(&lx, &ly);
	list->winGetSize(&lw, &lh);
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		Int first = -1, last = -1;
		for (Int y = ly + 1; y < ly + lh - 1; ++y)
		{
			Int row = -1, column = -1;
			GadgetListBoxGetEntryBasedOnXY(list, lx + lw / 3, y, row, column);
			if (row == index)
				first = first < 0 ? y : first, last = y;
		}
		if (first >= 0)
		{
			note(fmt("click%s on row %d of %s", twice ? " twice" : "", int(index), name.c_str()));
			clickAt(lx + lw / 3, (first + last) / 2, SDL_BUTTON_LEFT, twice);
			return std::string();
		}
		GadgetListBoxSetTopVisibleEntry(list, index);
		frames(2);
	}
	return fmt("%s does not show its row %d", name.c_str(), int(index));
}

/// The combo box NAME opened by its button and the row INDEX clicked.
std::string pickCombo(const std::string &name, Int index)
{
	GameWindow *combo = windowNamed(name);
	if (!enabled(combo))
		return name + (shown(combo) ? " is disabled" : " is not shown");
	GameWindow *button = GadgetComboBoxGetDropDownButton(combo);
	std::string why = clickWindow(button, name + "'s button");
	if (!why.empty())
		return why;
	GameWindow *list = GadgetComboBoxGetListBox(combo);
	if (!framesUntilSeconds([&] { return shown(list); }, 5.0))
		return name + "'s list did not open";
	return clickRow(list, name + "'s list", index);
}

/// Types TEXT into the text field NAME (CLEAR: what it holds first removed).
/// ENTER (batch 51d): Return pressed in the same frame as the text arrives.
/// The beacon's text field is wiped by any refresh of the control bar
/// (ControlBarBeacon.cpp's populateBeaconContext, from ControlBar::update),
/// upstream's behaviour: between a frame that types and a later one that
/// presses Return the typed text can be gone.
std::string typeInto(const std::string &name, const std::string &text, bool clear, bool enter = false)
{
	GameWindow *entry = windowNamed(name);
	if (entry && BitIsSet(entry->winGetStyle(), GWS_COMBO_BOX))	// its edit box
	{
		framesUntilSeconds([&] { return enabled(entry) && settled(); }, 30.0);
		entry = GadgetComboBoxGetEditBox(entry);
		const std::string why = clickWindow(entry, name + "'s edit box");
		if (!why.empty())
			return why;
	}
	else
	{
		const std::string why = clickNamed(name, 30.0);
		if (!why.empty())
			return why;
	}
	if (clear)
		for (int i = 0; i < 128 && GadgetTextEntryGetText(entry).getLength() > 0; ++i)
		{
			pushKey(SDL_SCANCODE_BACKSPACE, true);
			pushKey(SDL_SCANCODE_BACKSPACE, false);
			frames(1);
		}
	static std::string s_typed;	// SDL's text events point at it until taken
	s_typed = text;
	SDL_Event e = {};
	e.type = SDL_EVENT_TEXT_INPUT;
	e.text.windowID = windowId();
	e.text.text = s_typed.c_str();
	SDL_PushEvent(&e);
	if (enter)
	{
		pushKey(SDL_SCANCODE_RETURN, true);	// the same frame's events, in order
		frames(2);
		pushKey(SDL_SCANCODE_RETURN, false);
		frames(2);
	}
	else
		frames(4);
	return std::string();
}

// ------------------------------------------------------------------ the state

std::string slotsJson(const GameInfo *game)
{
	std::vector<std::string> slots;
	for (Int i = 0; game && i < MAX_SLOTS; ++i)
	{
		const GameSlot *s = game->getConstSlot(i);
		if (!s)
			continue;
		Json j;
		j.num("state", s->getState()).str("name", s->getName()).num("ip", s->getIP()).num("color", s->getColor()).num("start", s->getStartPos())
			.num("template", s->getPlayerTemplate()).num("team", s->getTeamNumber()).flag("accepted", s->isAccepted()).flag("hasMap", s->hasMap())
			.flag("muted", s->isMuted());
		slots.push_back(j.done());
	}
	return listOf(slots);
}

std::string gameJson(LANGameInfo *game)
{
	if (!game)
		return "null";
	Json j;
	j.str("name", game->getName()).str("map", game->getMap().str()).num("mapCRC", game->getMapCRC()).num("mapSize", game->getMapSize())
		.num("mapMask", game->getMapContentsMask()).num("seed", game->getSeed()).num("crcInterval", game->getCRCInterval())
		.flag("inProgress", game->isGameInProgress()).num("cash", game->getStartingCash().countMoney()).num("superweapons", game->getSuperweaponRestriction())
		.num("localSlot", game->getLocalSlotNum()).flag("direct", game->getIsDirectConnect()).num("host", game->getHostIP()).add("slots", slotsJson(game));
	return j.done();
}

std::string playersJson()
{
	std::vector<std::string> out;
	for (Int i = 0; ThePlayerList && i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer(i);
		if (!p || !p->getPlayerTemplate() || !p->getPlayerTemplate()->isPlayableSide())
			continue;
		int objects = 0, structures = 0;
		for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
			if (o->getControllingPlayer() == p && !o->isEffectivelyDead())
				++objects, structures += o->isKindOf(KINDOF_STRUCTURE) ? 1 : 0;
		Player *local = ThePlayerList->getLocalPlayer();
		Json j;
		j.num("index", i).str("name", p->getPlayerDisplayName()).str("side", p->getPlayerTemplate()->getName().str())
			.num("type", int(p->getPlayerType())).flag("active", p->isPlayerActive()).flag("observer", p->isPlayerObserver())
			.flag("dead", p->isPlayerDead()).num("money", p->getMoney()->countMoney()).num("objects", objects).num("structures", structures)
			.flag("defeated", TheVictoryConditions && TheVictoryConditions->hasSinglePlayerBeenDefeated(p)).flag("local", p == local)
			.num("relation", local ? int(local->getRelationship(p->getDefaultTeam())) : -1);
		out.push_back(j.done());
	}
	return listOf(out);
}

std::string stateJson()
{
	Json j;
	j.str("top", topScreen()).flag("settled", settled()).flag("quitting", TheGameEngine->getQuitting()).flag("shell", TheShell && TheShell->isShellActive())
		.flag("inGame", TheGameLogic->isInGame()).num("mode", int(TheGameLogic->getGameMode())).flag("loading", TheGameLogic->isLoadingMap())
		.flag("netGame", inNetGame()).num("frame", TheGameLogic->getFrame()).num("games", s_games).flag("paused", TheGameLogic->isGamePaused());
	j.flag("disconnect", shown(windowNamed("DisconnectScreen.wnd:ButtonQuitGame")));
	j.flag("mismatch", TheNetwork && TheNetwork->sawCRCMismatch());
	{
		// A message box on top of the menus.
		GameWindow *box = windowNamed("MessageBox.wnd:StaticTextMessage");
		j.add("box", shown(box) ? quoted(GadgetStaticTextGetText(box)) : std::string("null"));
	}
	if (TheLAN)
	{
		Json l;
		l.str("name", TheLAN->GetMyName()).flag("host", TheLAN->AmIHost()).add("game", gameJson(TheLAN->GetMyGame()));
		j.add("lan", l.done());
	}
	else
		j.add("lan", "null");
	if (TheNetwork)
	{
		Json n;
		n.num("runAhead", TheNetwork->getRunAhead()).num("fps", TheNetwork->getFrameRate()).flag("router", TheNetwork->isPacketRouter())
			.num("local", TheNetwork->getLocalPlayerID()).num("players", TheNetwork->getNumPlayers()).flag("stalling", TheNetwork->isStalling())
			.real("inPackets", TheNetwork->getIncomingPacketsPerSecond()).real("outPackets", TheNetwork->getOutgoingPacketsPerSecond())
			.real("inBytes", TheNetwork->getIncomingBytesPerSecond()).real("outBytes", TheNetwork->getOutgoingBytesPerSecond())
			.real("unknownPackets", TheNetwork->getUnknownPacketsPerSecond());
		std::vector<std::string> connected;
		for (Int i = 0; i < MAX_SLOTS; ++i)
			connected.push_back(TheNetwork->isPlayerConnected(i) ? "1" : "0");
		n.add("connected", listOf(connected));
		j.add("net", n.done());
	}
	else
		j.add("net", "null");
	if (TheVictoryConditions && TheGameLogic->isInGame())
		j.flag("victory", TheVictoryConditions->isLocalAlliedVictory()).flag("defeat", TheVictoryConditions->isLocalDefeat())
			.num("endFrame", TheVictoryConditions->getEndFrame());
	{
		std::vector<std::string> humans, defeated;
		for (Int i : s_lastGame.humans)
			humans.push_back(fmt("%d", int(i)));
		for (const auto &d : s_lastGame.defeated)
		{
			Json e;
			e.num("index", d.first).num("frame", d.second.first).flag("human", d.second.second);
			defeated.push_back(e.done());
		}
		Json g;
		g.num("endFrame", s_lastGame.endFrame).flag("mismatch", s_lastGame.mismatch).flag("victory", s_lastGame.victory)
			.flag("defeat", s_lastGame.defeat).add("humans", listOf(humans)).add("defeated", listOf(defeated));
		j.add("lastGame", g.done());
	}
	return j.done();
}

std::string windowJson(const std::string &name)
{
	GameWindow *w = windowNamed(name);
	Json j;
	j.flag("exists", w != nullptr).flag("shown", shown(w)).flag("enabled", enabled(w));
	if (!w)
		return j.done();
	ICoord2D at = { 0, 0 }, size = { 0, 0 };
	w->winGetScreenPosition(&at.x, &at.y);
	w->winGetSize(&size.x, &size.y);
	j.num("x", at.x).num("y", at.y).num("w", size.x).num("h", size.y);
	const UnsignedInt style = w->winGetStyle();
	if (BitIsSet(style, GWS_ENTRY_FIELD))
		j.str("text", GadgetTextEntryGetText(w));
	else if (BitIsSet(style, GWS_COMBO_BOX))
	{
		std::vector<std::string> rows, data;
		GameWindow *list = GadgetComboBoxGetListBox(w);
		for (Int i = 0; i < GadgetComboBoxGetLength(w); ++i)
		{
			Color colour = 0;
			rows.push_back(quoted(GadgetListBoxGetTextAndColor(list, &colour, i, 0)));
			data.push_back(fmt("%lld", (long long)(intptr_t)GadgetComboBoxGetItemData(w, i)));
		}
		Int selected = -1;
		GadgetComboBoxGetSelectedPos(w, &selected);
		j.str("text", GadgetComboBoxGetText(w)).add("rows", listOf(rows)).add("data", listOf(data)).num("selected", selected);
	}
	else if (BitIsSet(style, GWS_SCROLL_LISTBOX))
	{
		std::vector<std::string> rows, colours;
		for (Int i = 0; i < GadgetListBoxGetNumEntries(w); ++i)
		{
			std::vector<std::string> cells;
			Color colour = 0, first = 0;
			for (Int c = 0; c < GadgetListBoxGetNumColumns(w); ++c)
			{
				cells.push_back(quoted(GadgetListBoxGetTextAndColor(w, &colour, i, c)));
				if (c == 0)
					first = colour;
			}
			rows.push_back(listOf(cells));
			colours.push_back(fmt("%u", unsigned(first)));
		}
		Int selected = -1;
		GadgetListBoxGetSelected(w, &selected);
		j.add("rows", listOf(rows)).add("colours", listOf(colours)).num("selected", selected);
	}
	else if (BitIsSet(style, GWS_CHECK_BOX))
		j.flag("checked", GadgetCheckBoxIsChecked(w)).str("text", w->winGetText());
	else if (BitIsSet(style, GWS_STATIC_TEXT))
		j.str("text", GadgetStaticTextGetText(w));
	else
		j.str("text", w->winGetText());
	return j.done();
}

// -------------------------------------------------------------------- the bot

unsigned s_wildEvery = 0, s_wildNext = 0;	///< wildOrder's, 0: none
unsigned s_botSeed = 0;				///< 0: no bot
unsigned s_botEvery = 10;			///< logic frames between two orders
std::map<std::string, int> s_botDid;

unsigned roll(unsigned n)
{
	s_botSeed = s_botSeed * 1664525u + 1013904223u;
	return n ? (s_botSeed >> 8) % n : 0;
}

GameMessage *send(GameMessage::Type type)
{
	++s_botDid[GameMessage::getCommandTypeAsString(type)];
	return TheMessageStream->appendMessage(type);
}

void sendSelection(const std::vector<Object *> &objects)
{
	GameMessage *m = send(GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND);
	m->appendBooleanArgument(TRUE);
	for (Object *o : objects)
		m->appendObjectIDArgument(o->getID());
}

/// Whether an inert object (a radiation field, a beacon, a projectile
/// stream) is where WHAT would stand at AT, or among the structures near it
/// that BuildAssistant::isLocationClearOfObjects looks at (batch 51d). That
/// function asks isRemovableForConstruction of each object before it skips
/// the inert ones, and isRemovableForConstruction's debug check
/// (BuildAssistant.cpp, "should not have gotten here.") fires for an inert
/// one: upstream's order, which a player placing a building over a radiation
/// field meets too. The bot places nowhere near one.
bool inertInTheWay(const Coord3D &at, const ThingTemplate *what, Real angle)
{
	ObjectIterator *iter = ThePartitionManager->iteratePotentialCollisions(&at, what->getTemplateGeometryInfo(), angle);
	MemoryPoolObjectHolder hold(iter);
	for (Object *them = iter->first(); them; them = iter->next())
		if (them->isKindOf(KINDOF_INERT))
			return true;
	const Real range = 2 * (what->getTemplateGeometryInfo().getMajorRadius() + what->getTemplateGeometryInfo().getMinorRadius());
	PartitionFilterAcceptByKindOf structures(MAKE_KINDOF_MASK(KINDOF_STRUCTURE), KINDOFMASK_NONE);
	PartitionFilter *filters[] = { &structures, nullptr };
	ObjectIterator *near = ThePartitionManager->iterateObjectsInRange(&at, range, FROM_BOUNDINGSPHERE_2D, filters);
	MemoryPoolObjectHolder holdNear(near);
	for (Object *them = near->first(); them; them = near->next())
		if (them->isKindOf(KINDOF_INERT))
			return true;
	return false;
}

Coord3D pointNear(const Coord3D &c, double radius)
{
	Region3D extent;
	TheTerrainLogic->getExtent(&extent);
	const double angle = roll(6283) / 1000.0, r = radius * (200 + roll(800)) / 1000.0;
	Coord3D p = c;
	p.x = std::min(std::max(Real(c.x + r * std::cos(angle)), extent.lo.x + 20), extent.hi.x - 20);
	p.y = std::min(std::max(Real(c.y + r * std::sin(angle)), extent.lo.y + 20), extent.hi.y - 20);
	p.z = TheTerrainLogic->getGroundHeight(p.x, p.y);
	return p;
}

/// The N-th order no interface gives: an order that takes a place, or a
/// place and an angle, with numbers that are no places; false: no more.
/// They go to every player as any order does.
bool wildOrder(unsigned n)
{
	static const Real kNan = std::nanf(""), kInfinite = HUGE_VALF;
	static const Real values[] = { kNan, kInfinite, -kInfinite, 1e30f, -1e30f, 3e9f, -3e9f, 2.2e7f };
	static const GameMessage::Type types[] = {
		GameMessage::MSG_DO_MOVETO, GameMessage::MSG_DO_FORCEMOVETO, GameMessage::MSG_DO_ATTACKMOVETO, GameMessage::MSG_DO_FORCE_ATTACK_GROUND,
		GameMessage::MSG_DO_GUARD_POSITION, GameMessage::MSG_ADD_WAYPOINT, GameMessage::MSG_DO_SALVAGE, GameMessage::MSG_PLACE_BEACON,
		GameMessage::MSG_SET_RALLY_POINT, GameMessage::MSG_DO_WEAPON_AT_LOCATION, GameMessage::MSG_COMBATDROP_AT_LOCATION,
		GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION, GameMessage::MSG_DO_SPECIAL_POWER_OVERRIDE_DESTINATION,
		GameMessage::MSG_DOZER_CONSTRUCT, GameMessage::MSG_DOZER_CONSTRUCT_LINE, GameMessage::MSG_SET_REPLAY_CAMERA,
	};
	const unsigned kinds = ARRAY_SIZE(types), numbers = ARRAY_SIZE(values);
	if (n >= kinds * numbers * 2)
		return false;
	const GameMessage::Type type = types[n % kinds];
	const Real value = values[n / kinds % numbers];
	const bool angleOnly = n >= kinds * numbers;	// (the place good, the angle not)
	std::vector<Object *> units;
	Object *building = nullptr, *dozer = nullptr;
	for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
	{
		if (o->getControllingPlayer() != ThePlayerList->getLocalPlayer() || o->isEffectivelyDead())
			continue;
		if (o->isKindOf(KINDOF_DOZER))
			dozer = o;
		if (o->isKindOf(KINDOF_COMMANDCENTER))
			building = o;
		if (o->isMobile() && units.size() < 12)
			units.push_back(o);
	}
	if (units.empty() || !building)
		return true;
	Coord3D good = *building->getPosition();
	good.x += 150.0f;
	const Coord3D at = angleOnly ? good : Coord3D{ value, n % 3 ? value : good.y, n % 5 ? good.z : value };
	const Real angle = angleOnly ? value : 0.5f;
	sendSelection(type == GameMessage::MSG_DOZER_CONSTRUCT || type == GameMessage::MSG_DOZER_CONSTRUCT_LINE ? std::vector<Object *>{ dozer ? dozer : units[0] } : units);
	GameMessage *m = send(type);
	switch (type)
	{
	case GameMessage::MSG_SET_RALLY_POINT:
		m->appendObjectIDArgument(building->getID());
		m->appendLocationArgument(at);
		break;
	case GameMessage::MSG_DO_WEAPON_AT_LOCATION:
		m->appendIntegerArgument(PRIMARY_WEAPON);
		m->appendLocationArgument(at);
		m->appendIntegerArgument(1);
		break;
	case GameMessage::MSG_DO_GUARD_POSITION:
		m->appendLocationArgument(at);
		m->appendIntegerArgument(GUARDMODE_NORMAL);
		break;
	case GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION:
	case GameMessage::MSG_DO_SPECIAL_POWER_OVERRIDE_DESTINATION:
	case GameMessage::MSG_COMBATDROP_AT_LOCATION:
		if (type == GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION)
		{
			m->appendIntegerArgument(1 + int(n % 20));
			m->appendLocationArgument(at);
			m->appendRealArgument(angle);
		}
		else
			m->appendLocationArgument(at);
		m->appendObjectIDArgument(INVALID_ID);
		m->appendIntegerArgument(0);
		m->appendObjectIDArgument(building->getID());
		break;
	case GameMessage::MSG_DOZER_CONSTRUCT:
	case GameMessage::MSG_DOZER_CONSTRUCT_LINE:
	{
		const ThingTemplate *what = building->getTemplate();	// (a second one: no prerequisite)
		m->appendIntegerArgument(what->getTemplateID());
		m->appendLocationArgument(at);
		m->appendRealArgument(angle);
		if (type == GameMessage::MSG_DOZER_CONSTRUCT_LINE)
			m->appendLocationArgument(angleOnly ? Coord3D{ value, value, value } : at);
		break;
	}
	case GameMessage::MSG_SET_REPLAY_CAMERA:
		m->appendLocationArgument(at);
		m->appendRealArgument(angle), m->appendRealArgument(angle), m->appendRealArgument(angle);
		m->appendIntegerArgument(n % 2 ? 0x7FFFFFFF : -77);
		m->appendPixelArgument(ICoord2D{ 1, 1 });
		break;
	default:
		m->appendLocationArgument(at);
		break;
	}
	return true;
}

/// One order of the local player, as the command card, the mouse and the
/// hot keys append them.
void botOrder()
{
	Player *local = ThePlayerList->getLocalPlayer();
	if (!local || !local->isPlayerActive())
		return;
	std::vector<Object *> movers, fighters, builders, factories, structures, enemies, damaged, beacons;
	for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
	{
		if (o->isEffectivelyDead() || o->isDestroyed())
			continue;
		const bool mine = o->getControllingPlayer() == local;
		if (mine && o->isKindOf(KINDOF_STRUCTURE) && !o->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION))
		{
			structures.push_back(o);
			if (o->getProductionUpdateInterface())
				factories.push_back(o);
			if (o->getBodyModule() && o->getBodyModule()->getHealth() < o->getBodyModule()->getMaxHealth())
				damaged.push_back(o);
		}
		else if (mine && o->isKindOf(KINDOF_DOZER))
			builders.push_back(o);
		if (mine && o->getAI() && o->isMobile() && !o->isContained() && (o->isKindOf(KINDOF_INFANTRY) || o->isKindOf(KINDOF_VEHICLE)))
		{
			movers.push_back(o);
			if (o->isAbleToAttack() && !o->isKindOf(KINDOF_DOZER))
				fighters.push_back(o);
		}
		if (!mine && o->getControllingPlayer() && o->getControllingPlayer()->getPlayerTemplate()
			&& o->getControllingPlayer()->getPlayerTemplate()->isPlayableSide()
			&& local->getRelationship(o->getTeam()) == ENEMIES)
			enemies.push_back(o);
		if (mine && o->getTemplate()->getName() == local->getPlayerTemplate()->getBeaconTemplate())
			beacons.push_back(o);
	}
	if (structures.empty() && movers.empty())
		return;
	const Coord3D home = *(structures.empty() ? movers : structures)[0]->getPosition();
	const auto some = [&](const std::vector<Object *> &from, size_t most) {
		std::vector<Object *> out;
		const size_t n = from.empty() ? 0 : 1 + roll(unsigned(std::min(from.size(), most)));
		const size_t start = from.empty() ? 0 : roll(unsigned(from.size()));
		for (size_t i = 0; i < n; ++i)
			out.push_back(from[(start + i) % from.size()]);
		return out;
	};
	// The command card's buttons of OBJ.
	const auto buttons = [&](Object *obj) {
		std::vector<const CommandButton *> out;
		const CommandSet *set = obj ? TheControlBar->findCommandSet(obj->getCommandSetString()) : nullptr;
		for (Int i = 0; set && i < MAX_COMMANDS_PER_SET; ++i)
			if (const CommandButton *b = set->getCommandButton(i))
				out.push_back(b);
		return out;
	};
	switch (roll(22))
	{
	case 0: case 1: case 2:	// build
	{
		if (builders.empty())
			return;
		Object *dozer = builders[roll(unsigned(builders.size()))];
		std::vector<const ThingTemplate *> can;
		for (const CommandButton *b : buttons(dozer))
			if (b->getCommandType() == GUI_COMMAND_DOZER_CONSTRUCT && b->getThingTemplate() && local->canBuild(b->getThingTemplate())
				&& local->canAffordBuild(b->getThingTemplate()) && !b->getThingTemplate()->isKindOf(KINDOF_LINEBUILD))
				can.push_back(b->getThingTemplate());
		if (can.empty())
			return;
		const ThingTemplate *what = can[roll(unsigned(can.size()))];
		for (int i = 0; i < 12; ++i)
		{
			const Coord3D at = pointNear(home, 500);
			const Real angle = what->getPlacementViewAngle();
			if (inertInTheWay(at, what, angle))
				continue;
			if (TheBuildAssistant->isLocationLegalToBuild(&at, what, angle, BuildAssistant::USE_QUICK_PATHFIND | BuildAssistant::TERRAIN_RESTRICTIONS
					| BuildAssistant::CLEAR_PATH | BuildAssistant::NO_OBJECT_OVERLAP | BuildAssistant::SHROUD_REVEALED, dozer, nullptr) != LBC_OK)
				continue;
			sendSelection({ dozer });
			GameMessage *m = send(GameMessage::MSG_DOZER_CONSTRUCT);
			m->appendIntegerArgument(what->getTemplateID());
			m->appendLocationArgument(at);
			m->appendRealArgument(angle);
			return;
		}
		return;
	}
	case 3: case 4: case 5: case 6:	// train, research
	{
		if (factories.empty())
			return;
		Object *factory = factories[roll(unsigned(factories.size()))];
		ProductionUpdateInterface *pu = factory->getProductionUpdateInterface();
		std::vector<const CommandButton *> can;
		for (const CommandButton *b : buttons(factory))
			if (b->getCommandType() == GUI_COMMAND_UNIT_BUILD && b->getThingTemplate() && pu->canQueueCreateUnit(b->getThingTemplate()) == CANMAKE_OK)
				can.push_back(b);
			else if ((b->getCommandType() == GUI_COMMAND_OBJECT_UPGRADE || b->getCommandType() == GUI_COMMAND_PLAYER_UPGRADE) && b->getUpgradeTemplate()
				&& TheUpgradeCenter->canAffordUpgrade(local, b->getUpgradeTemplate()) && pu->canQueueUpgrade(b->getUpgradeTemplate()) == CANMAKE_OK
				&& !local->hasUpgradeComplete(b->getUpgradeTemplate()) && !local->hasUpgradeInProduction(b->getUpgradeTemplate()))
				can.push_back(b);
		if (can.empty())
			return;
		const CommandButton *b = can[roll(unsigned(can.size()))];
		sendSelection({ factory });
		if (b->getCommandType() == GUI_COMMAND_UNIT_BUILD)
		{
			GameMessage *m = send(GameMessage::MSG_QUEUE_UNIT_CREATE);
			m->appendIntegerArgument(b->getThingTemplate()->getTemplateID());
			m->appendIntegerArgument(pu->requestUniqueUnitID());
		}
		else
		{
			GameMessage *m = send(GameMessage::MSG_QUEUE_UPGRADE);
			m->appendObjectIDArgument(factory->getID());
			m->appendIntegerArgument(b->getUpgradeTemplate()->getUpgradeNameKey());
		}
		return;
	}
	case 7:	// a queued unit cancelled, seldom
		if (roll(5) != 0)
			return;
		for (Object *f : factories)
			if (const ProductionEntry *e = f->getProductionUpdateInterface()->firstProduction())
				if (e->getProductionType() == PRODUCTION_UNIT)
				{
					sendSelection({ f });
					send(GameMessage::MSG_CANCEL_UNIT_CREATE)->appendIntegerArgument(e->getProductionID());
					return;
				}
		return;
	case 8: case 9:	// move, forced or not
		if (movers.empty())
			return;
		sendSelection(some(movers, 12));
		send(roll(4) ? GameMessage::MSG_DO_MOVETO : GameMessage::MSG_DO_FORCEMOVETO)->appendLocationArgument(pointNear(home, 700));
		return;
	case 10: case 11: case 12:	// attack-move on the enemy, or at one of them
	{
		if (fighters.empty() || enemies.empty())
			return;
		Object *victim = enemies[roll(unsigned(enemies.size()))];
		sendSelection(some(fighters, 20));
		if (roll(3))
			send(GameMessage::MSG_DO_ATTACKMOVETO)->appendLocationArgument(pointNear(*victim->getPosition(), 100));
		else
			send(GameMessage::MSG_DO_ATTACK_OBJECT)->appendObjectIDArgument(victim->getID());
		return;
	}
	case 13:	// force-fire on the ground
		if (fighters.empty())
			return;
		sendSelection(some(fighters, 6));
		send(GameMessage::MSG_DO_FORCE_ATTACK_GROUND)->appendLocationArgument(pointNear(*fighters[0]->getPosition(), 150));
		return;
	case 14:	// guard, a place or an object
		if (fighters.empty() || structures.empty())
			return;
		sendSelection(some(fighters, 8));
		if (roll(2))
		{
			GameMessage *m = send(GameMessage::MSG_DO_GUARD_POSITION);
			m->appendLocationArgument(pointNear(home, 300));
			m->appendIntegerArgument(int(roll(3)));
		}
		else
		{
			GameMessage *m = send(GameMessage::MSG_DO_GUARD_OBJECT);
			m->appendObjectIDArgument(structures[roll(unsigned(structures.size()))]->getID());
			m->appendIntegerArgument(GUARDMODE_NORMAL);
		}
		return;
	case 15:	// stop, scatter, cheer, a formation, waypoints
	{
		if (movers.empty())
			return;
		sendSelection(some(movers, 10));
		static const GameMessage::Type kinds[] = { GameMessage::MSG_DO_STOP, GameMessage::MSG_DO_SCATTER, GameMessage::MSG_DO_CHEER, GameMessage::MSG_CREATE_FORMATION };
		const unsigned k = roll(5);
		if (k < 4)
			send(kinds[k]);
		else
			for (int i = 0; i < 3; ++i)
				send(GameMessage::MSG_ADD_WAYPOINT)->appendLocationArgument(pointNear(home, 600));
		return;
	}
	case 16:	// control groups
	{
		if (movers.empty())
			return;
		const int team = int(roll(10));
		switch (roll(3))
		{
		case 0:
			sendSelection(some(movers, 10));
			send(GameMessage::Type(GameMessage::MSG_CREATE_TEAM0 + team));
			break;
		case 1: send(GameMessage::Type(GameMessage::MSG_SELECT_TEAM0 + team)); break;
		default: send(GameMessage::Type(GameMessage::MSG_ADD_TEAM0 + team)); break;
		}
		return;
	}
	case 17:	// rally point
		if (factories.empty())
			return;
		{
			Object *f = factories[roll(unsigned(factories.size()))];
			sendSelection({ f });
			GameMessage *m = send(GameMessage::MSG_SET_RALLY_POINT);
			m->appendObjectIDArgument(f->getID());
			m->appendLocationArgument(pointNear(*f->getPosition(), 150));
		}
		return;
	case 18:	// a beacon, its text (non-ASCII), or it removed
		if (beacons.empty() || roll(2))
			send(GameMessage::MSG_PLACE_BEACON)->appendLocationArgument(pointNear(home, 800));
		else if (roll(3))
		{
			sendSelection({ beacons[0] });
			GameMessage *m = send(GameMessage::MSG_SET_BEACON_TEXT);
			const uint16_t text[] = { 'B', 0x0411, 0x8A66, 0xD83D, 0xDE00, 0 };
			for (uint16_t u : text)
				m->appendWideCharArgument(WideChar(u));
		}
		else
		{
			sendSelection({ beacons[0] });
			send(GameMessage::MSG_REMOVE_BEACON);
		}
		return;
	case 19:	// repair, resume
		if (builders.empty() || damaged.empty())
			return;
		sendSelection({ builders[0] });
		send(GameMessage::MSG_DO_REPAIR)->appendObjectIDArgument(damaged[roll(unsigned(damaged.size()))]->getID());
		return;
	case 20:	// a general's science
	{
		std::vector<const CommandButton *> can;
		for (const char *rank : { "SCIENCE_RANK_1", "SCIENCE_RANK_3", "SCIENCE_RANK_8" })
		{
			const PlayerTemplate *t = local->getPlayerTemplate();
			const AsciiString name = std::strcmp(rank, "SCIENCE_RANK_1") == 0 ? t->getPurchaseScienceCommandSetRank1()
				: std::strcmp(rank, "SCIENCE_RANK_3") == 0 ? t->getPurchaseScienceCommandSetRank3() : t->getPurchaseScienceCommandSetRank8();
			const CommandSet *set = TheControlBar->findCommandSet(name);
			for (Int i = 0; set && i < MAX_COMMANDS_PER_SET; ++i)
				if (const CommandButton *b = set->getCommandButton(i))
					if (b->getCommandType() == GUI_COMMAND_PURCHASE_SCIENCE)
						can.push_back(b);
		}
		std::vector<ScienceType> sciences;
		for (const CommandButton *b : can)
			for (ScienceType s : b->getScienceVec())
				if (local->isCapableOfPurchasingScience(s) && !local->hasScience(s))
					sciences.push_back(s);
		if (!sciences.empty())
			send(GameMessage::MSG_PURCHASE_SCIENCE)->appendIntegerArgument(sciences[roll(unsigned(sciences.size()))]);
		return;
	}
	case 21:	// sell, seldom; a fighter into a transport, all out again
		if (structures.size() > 8 && roll(4) == 0)
		{
			Object *o = structures[1 + roll(unsigned(structures.size() - 1))];
			if (!o->isKindOf(KINDOF_COMMANDCENTER))
			{
				sendSelection({ o });
				send(GameMessage::MSG_SELL);
			}
			return;
		}
		for (Object *t : movers)
			if (t->getContain() && t->isKindOf(KINDOF_TRANSPORT))
			{
				if (t->getContain()->getContainCount() > 0)
				{
					sendSelection({ t });
					send(GameMessage::MSG_EVACUATE);
				}
				else
				{
					std::vector<Object *> infantry;
					for (Object *o : fighters)
						if (o->isKindOf(KINDOF_INFANTRY) && infantry.size() < 5)
							infantry.push_back(o);
					if (infantry.empty())
						return;
					sendSelection(infantry);
					GameMessage *m = send(GameMessage::MSG_ENTER);
					m->appendObjectIDArgument(INVALID_ID);
					m->appendObjectIDArgument(t->getID());
				}
				return;
			}
		return;
	}
}

void bot()
{
	if (s_botSeed != 0 && TheGameLogic->getFrame() % s_botEvery == 0 && TheGameLogic->getFrame() > 30 && TheMessageStream)
		botOrder();
	if (s_wildEvery != 0 && TheGameLogic->getFrame() % s_wildEvery == 0 && TheMessageStream && !wildOrder(s_wildNext++))
	{
		note(fmt("%u orders no interface gives are sent", s_wildNext - 1));
		s_wildEvery = 0;
	}
}

// --------------------------------------------------------------- the commands

std::vector<std::string> words(const std::string &line)
{
	std::vector<std::string> out;
	size_t start = 0;
	for (;;)
	{
		const size_t tab = line.find('\t', start);
		out.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
		if (tab == std::string::npos)
			return out;
		start = tab + 1;
	}
}

void answer(const std::string &line)
{
	const std::string out = line + "\n";
	size_t sent = 0;
	while (sent < out.size())
	{
		const ssize_t n = ::send(s_fd, out.data() + sent, out.size() - sent, MSG_NOSIGNAL);
		if (n <= 0)
		{
			if (n < 0 && errno == EINTR)
				continue;
			if (n < 0 && errno == EAGAIN)
			{
				pollfd p = { s_fd, POLLOUT, 0 };
				poll(&p, 1, 1000);
				continue;
			}
			return;
		}
		sent += size_t(n);
	}
}

/// One command run; false: the end.
bool run(const std::vector<std::string> &a)
{
	const std::string &op = a[0];
	const auto arg = [&](size_t i) { return i < a.size() ? a[i] : std::string(); };
	const auto number = [&](size_t i, double otherwise) { return i < a.size() && !a[i].empty() ? std::atof(a[i].c_str()) : otherwise; };
	std::string why, result = "{}";
	if (op == "state")
		result = stateJson();
	else if (op == "players")
		result = playersJson();
	else if (op == "window")
		result = windowJson(arg(1));
	else if (op == "click")
		why = clickNamed(arg(1), number(2, 30.0));
	else if (op == "clickat")
		clickAt(int(number(1, 0)), int(number(2, 0)), arg(3) == "right" ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT);
	else if (op == "row" || op == "row2")
		why = clickRow(windowNamed(arg(1)), arg(1), Int(number(2, -1)), op == "row2");
	else if (op == "combo")
		why = pickCombo(arg(1), Int(number(2, -1)));
	else if (op == "type" || op == "append")
		why = typeInto(arg(1), arg(2), op == "type");
	else if (op == "enter")	// (typed anew and Return pressed in one frame)
		why = typeInto(arg(1), arg(2), true, true);
	else if (op == "key")
	{
		const SDL_Scancode s = SDL_GetScancodeFromName(arg(1).c_str());
		if (s == SDL_SCANCODE_UNKNOWN)
			why = "no key " + arg(1);
		else
			tapKey(s);
	}
	else if (op == "frames")
		frames(int(number(1, 1)));
	else if (op == "allow")	// (an assertion of the original's that the scenario provokes, so many times)
		w3dframe::alsoAllowAssertion(arg(1).c_str(), int(number(2, 1)));
	else if (op == "delay")
		s_delayMs = int(number(1, 5));
	else if (op == "freeze")	// (a client that hangs: no update, no packet)
	{
		note("frozen for " + arg(1) + " ms");
		usleep(useconds_t(number(1, 1000) * 1000.0));
	}
	else if (op == "bot")
	{
		s_botSeed = unsigned(number(1, 0)), s_botEvery = std::max(1u, unsigned(number(2, 10)));
		Json j;
		for (const auto &d : s_botDid)
			j.num(d.first.c_str(), d.second);
		result = j.done();
	}
	else if (op == "wild")	// (wildOrder: the next of them, every so many logic frames)
		s_wildEvery = std::max(1u, unsigned(number(1, 2))), s_wildNext = 0;
	else if (op == "messages")	// the in-game messages since the last one asked for
	{
		std::vector<std::string> out;
		for (const std::string &m : s_messages)
			out.push_back(quoted(m));
		s_messages.clear();
		result = listOf(out);
	}
	else if (op == "maps")	// the map cache: path, CRC, size
	{
		std::vector<std::string> out;
		for (const auto &m : *TheMapCache)
			if (arg(1).empty() || std::strstr(m.first.str(), arg(1).c_str()))
			{
				Json j;
				j.str("path", m.first.str()).str("name", m.second.m_displayName).num("crc", m.second.m_CRC).num("size", m.second.m_filesize)
					.flag("official", m.second.m_isOfficial).num("players", m.second.m_numPlayers).flag("multi", m.second.m_isMultiplayer);
				out.push_back(j.done());
			}
		result = listOf(out);
	}
	else if (op == "objects")	// those whose template's name holds arg 1: place, owner, caption, seen here or hidden
	{
		std::vector<std::string> out;
		for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
			if (std::strstr(o->getTemplate()->getName().str(), arg(1).c_str()))
			{
				Drawable *d = o->getDrawable();
				Json j;
				j.num("id", o->getID()).str("template", o->getTemplate()->getName().str()).num("owner", o->getControllingPlayer() ? o->getControllingPlayer()->getPlayerIndex() : -1)
					.real("x", o->getPosition()->x).real("y", o->getPosition()->y).flag("hidden", !d || d->isDrawableEffectivelyHidden())
					.str("caption", d ? d->getCaptionText() : UnicodeString::TheEmptyString);
				out.push_back(j.done());
			}
		result = listOf(out);
	}
	else if (op == "packets")	// the match packets (hex, a line each) of file 1 read and written again: what came out instead
	{
		std::vector<std::string> out;
		std::ifstream file(arg(1));
		std::string line;
		int number = 0;
		while (std::getline(file, line))
		{
			TransportMessage raw;
			std::memset(&raw, 0, sizeof(raw));
			raw.length = Int(line.size() / 2);
			for (int i = 0; i < raw.length && i < Int(sizeof(raw.data)); ++i)
				raw.data[i] = (UnsignedByte)std::strtoul(line.substr(i * 2, 2).c_str(), nullptr, 16);
			NetPacket packet(raw);
			NetCommandList *list = packet.getCommandList();
			NetPacket again;
			Int count = 0, left = 0;
			for (NetCommandRef *ref = list->getFirstMessage(); ref; ref = ref->getNext(), ++count)
				if (!again.addCommand(ref))
					++left;
			std::string hex;
			for (int i = 0; i < again.getLength(); ++i)
			{
				char byte[3];
				std::snprintf(byte, sizeof(byte), "%02x", again.getData()[i]);
				hex += byte;
			}
			if (hex != line || left)
			{
				Json j;
				j.num("line", number).num("commands", count).num("left", left).str("again", hex);
				out.push_back(j.done());
			}
			deleteInstance(list);
			++number;
		}
		result = listOf(out);
	}
	else if (op == "lanmessages")	// the lobby messages (hex, a line each) of file 1 as the client reads them: usable, and the bytes then
	{
		std::vector<std::string> out;
		std::ifstream file(arg(1));
		std::string line;
		while (std::getline(file, line))
		{
			std::vector<UnsignedByte> bytes(sizeof(LANMessage));
			for (size_t i = 0; i < bytes.size() && i * 2 + 1 < line.size(); ++i)
				bytes[i] = (UnsignedByte)std::strtoul(line.substr(i * 2, 2).c_str(), nullptr, 16);
			Json j;
			j.flag("usable", makeNativeLANMessageUsable(reinterpret_cast<LANMessage *>(bytes.data())));
			std::string hex;
			for (const UnsignedByte value : bytes)
			{
				char byte[3];
				std::snprintf(byte, sizeof(byte), "%02x", value);
				hex += byte;
			}
			j.str("again", hex);
			out.push_back(j.done());
		}
		result = listOf(out);
	}
	else if (op == "buildcrcs")	// this client's executable and INI CRCs (and retail Generals 1.08's INI CRC), and the Windows builds' of this version (batch 52, 52b)
	{
		Json j;
		j.num("exe", TheGlobalData->m_exeCRC);
		j.num("ini", TheGlobalData->m_iniCRC);
		j.num("iniRetail", nativeINIRetailCRC());	// (Generals: retail 1.08's, batch 52b; Zero Hour 0)
		std::vector<std::string> windows;
		for (Int build = 0; build < NATIVE_LAN_WINDOWS_COUNT; ++build)
			windows.push_back(fmt("%u", nativeLANWindowsExeCRC(build)));
		j.add("windows", listOf(windows));
		result = j.done();
	}
	else if (op == "execrc")	// this client's executable CRC as another build's (arg 1): Generals' host refuses a join otherwise
	{
		TheWritableGlobalData->m_exeCRC = (UnsignedInt)std::strtoul(arg(1).c_str(), nullptr, 0);
	}
	else if (op == "selfdestruct")	// what the quit menu's surrender appends
	{
		GameMessage *m = TheMessageStream->appendMessage(GameMessage::MSG_SELF_DESTRUCT);
		m->appendBooleanArgument(TRUE);
	}
	else if (op == "desync")	// a logic state no other client has (the mismatch must be seen)
	{
		Player *local = ThePlayerList->getLocalPlayer();
		for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
			if (o->getControllingPlayer() == local && o->isKindOf(KINDOF_STRUCTURE))
			{
				Coord3D p = *o->getPosition();
				p.x += 1.0f;
				o->setPosition(&p);
				break;
			}
	}
	else if (op == "shot")
	{
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		w3dnative::readBackBuffer(rgba, w, h);
		savePng(arg(1) + ".png", rgba, w, h);
	}
	else if (op == "gl")
	{
		std::vector<std::string> out;
		for (const std::string &p : deviceProblems(w3dnative::deviceReport()))
			out.push_back(quoted(p));
		result = listOf(out);
	}
	else if (op == "where")
	{
		Json j;
		j.str("run", runFile("")).str("user", TheGlobalData->getPath_UserData().str()).num("pid", getpid());
		result = j.done();
	}
	else if (op == "die")
	{
		answer("ok {}");
		raise(SIGKILL);
	}
	else if (op == "done")
	{
		answer("ok {}");
		return false;
	}
	else
		why = "no command " + op;
	answer(why.empty() ? "ok " + result : "err " + why);
	return true;
}

/// The next whole line received, without waiting; false: none. CLOSED: the
/// other end is gone.
bool nextLine(std::string &line, bool &closed)
{
	for (;;)
	{
		const size_t end = s_in.find('\n');
		if (end != std::string::npos)
		{
			line = s_in.substr(0, end);
			s_in.erase(0, end + 1);
			return true;
		}
		char buf[4096];
		const ssize_t n = recv(s_fd, buf, sizeof(buf), MSG_DONTWAIT);
		if (n > 0)
			s_in.append(buf, size_t(n));
		else
		{
			closed = n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR);
			return false;
		}
	}
}

} // namespace

int checkLan(const char *fd)
{
	s_fd = std::atoi(fd);
	int type = 0;
	socklen_t size = sizeof(type);
	if (s_fd < 3 || getsockopt(s_fd, SOL_SOCKET, SO_TYPE, &type, &size) != 0)
	{
		std::printf("lan: FAIL: RTS_W3D_LAN=%s names no socket\n", fd);
		return 1;
	}
	if (const char *delay = std::getenv("RTS_W3D_LAN_DELAY"))
		s_delayMs = std::atoi(delay);
	pushFocus();
	frames(2);
	note("ready");
	answer("ready");
	for (bool more = true; more && !TheGameEngine->getQuitting();)
	{
		std::string line;
		bool closed = false;
		if (nextLine(line, closed))
			more = run(words(line));
		else if (closed)
		{
			std::printf("lan: FAIL: the player's end is gone\n");
			++s_failures;
			break;
		}
		else
			frames(1);
	}
	if (s_crcFile)
		std::fclose(s_crcFile);
	s_crcFile = nullptr;
	const std::vector<std::string> gl = deviceProblems(w3dnative::deviceReport());
	for (const std::string &p : gl)
		std::printf("lan: FAIL: the GL device: %s\n", p.c_str());
	s_failures += int(gl.size());
	for (const auto &d : s_botDid)
		note(fmt("the bot sent %d %s", d.second, d.first.c_str()));
	return s_failures;
}

} // namespace w3dframe
