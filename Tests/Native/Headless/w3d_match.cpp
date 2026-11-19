// The native W3D client from the main menu into a match and out again, end
// to end (w3d_frame.h, checkMatch; batch 39): only synthetic SDL events
// pushed into the hidden window's queue (SDL_PushEvent) at the positions of
// the engine's own window objects (GameWindow screen rectangles, the
// objects' projected positions), as a player's clicks: SOLO PLAY, SKIRMISH,
// the skirmish setup's START (human vs. the AI), the map loaded, the local
// dozer selected, a structure ordered from its command card and placed on
// the ground, built, a unit trained, the dozer moved, logic frames played,
// then the control bar's OPTIONS, EXIT GAME, the confirmation, the score
// screen's CONTINUE and the main menu's EXIT GAME. The batch 39 report
// ("could not get into a game": Generals died of SIGSEGV after the menus) was
// reproduced by it.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "w3d_frame.h"
#include "W3DNativeDevice/W3DNativeClient.h"
#include "SDL3Device/GameClient/SDL3Window.h"

#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MapObject.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Shell.h"
#include "GameClient/View.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameNetwork/GameInfo.h"

#include <SDL3/SDL.h>

#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace w3dframe
{

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("match: %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	std::fflush(stdout);
	if (!ok)
		++s_failures;
}

void note(const std::string &what)
{
	std::printf("match: %s\n", what.c_str());
	std::fflush(stdout);
}

std::string fmt(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *format, ...)
{
	char buf[1024];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buf, sizeof(buf), format, args);
	va_end(args);
	return buf;
}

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

/// The engine's pixel (X, Y) (the back buffer's) in the window's coordinates:
/// the GL device stretches the back buffer over the window's pixels (a
/// stored resolution larger than the window), SDL's coordinates are those
/// pixels over the display's density. The pixel's centre, so that the
/// engine's mouse (SDL3Mouse: floored) lands on it.
void toWindow(float &x, float &y)
{
	SDL3Window *w = w3dnative::inputWindow();
	if (!w || !w->getWindow() || !TheDisplay)
		return;
	int pw = 0, ph = 0;
	SDL_GetWindowSizeInPixels(w->getWindow(), &pw, &ph);
	const float density = SDL_GetWindowPixelDensity(w->getWindow());
	const float bw = float(TheDisplay->getWidth()), bh = float(TheDisplay->getHeight());
	if (pw > 0 && ph > 0 && bw > 0 && bh > 0)
	{
		x = (std::floor(x) + 0.5f) * float(pw) / bw;
		y = (std::floor(y) + 0.5f) * float(ph) / bh;
	}
	if (density > 0.0f)
		x /= density, y /= density;
}

void pushMotion(float x, float y)
{
	toWindow(x, y);
	SDL_Event e = {};
	e.type = SDL_EVENT_MOUSE_MOTION;
	e.motion.windowID = windowId();
	e.motion.x = x;
	e.motion.y = y;
	SDL_PushEvent(&e);
}

void pushButton(Uint8 button, bool down, float x, float y)
{
	toWindow(x, y);
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	e.button.windowID = windowId();
	e.button.button = button;
	e.button.down = down;
	e.button.clicks = 1;
	e.button.x = x;
	e.button.y = y;
	SDL_PushEvent(&e);
}

/// Engine frames (GameEngine::update: the client reads the queued input,
/// then the pump fills it; logic runs when the game does).
void frames(int n)
{
	for (int i = 0; i < n; ++i)
		TheGameEngine->update();
}

template <typename Cond> bool framesUntilSeconds(Cond cond, double seconds, int *taken = nullptr)
{
	const auto start = std::chrono::steady_clock::now();
	int n = 0;
	while (!cond() && !TheGameEngine->getQuitting()
		&& std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < seconds)
		frames(1), ++n;
	if (taken)
		*taken = n;
	return cond();
}

GameWindow *windowNamed(const char *name)
{
	return TheWindowManager->winGetWindowFromId(nullptr, (Int)TheNameKeyGenerator->nameToKey(name));
}

bool shown(GameWindow *window)
{
	if (!window)
		return false;
	for (GameWindow *w = window; w; w = w->winGetParent())
		if (w->winIsHidden())
			return false;
	return true;
}

bool shownNamed(const char *name)
{
	return shown(windowNamed(name));
}

ICoord2D centreOf(GameWindow *window)
{
	Int x = 0, y = 0, w = 0, h = 0;
	window->winGetScreenPosition(&x, &y);
	window->winGetSize(&w, &h);
	ICoord2D c = { x + w / 2, y + h / 2 };
	return c;
}

void clickAt(int x, int y, Uint8 button = SDL_BUTTON_LEFT)
{
	pushMotion(float(x), float(y));
	frames(2);
	pushButton(button, true, float(x), float(y));
	pushButton(button, false, float(x), float(y));
	frames(2);
}

bool settled();

/// Engine frames until WINDOW lies inside the screen and has stopped moving
/// (the control bar slides in from below after a map loads); its centre
/// then.
ICoord2D onScreenCentre(GameWindow *window)
{
	const int width = TheDisplay->getWidth(), height = TheDisplay->getHeight();
	Int lastX = -1, lastY = -1, still = 0;
	framesUntilSeconds([&] {
		Int x = 0, y = 0, w = 0, h = 0;
		window->winGetScreenPosition(&x, &y);
		window->winGetSize(&w, &h);
		still = x == lastX && y == lastY ? still + 1 : 0;
		lastX = x, lastY = y;
		return x >= 0 && y >= 0 && x + w <= width && y + h <= height && still >= 5;
	}, 30.0);
	return centreOf(window);
}

/// A left click at the centre of the window NAME (looked up now); whether it
/// was shown.
bool clickNamed(const char *name)
{
	GameWindow *w = windowNamed(name);
	if (!shown(w))
	{
		note(fmt("(the window %s is not shown: no click)", name));
		return false;
	}
	const ICoord2D c = centreOf(w);
	note(fmt("click on %s at (%d, %d)", name, c.x, c.y));
	// Hovered first until the menus' transitions end (hovering a faction
	// button starts its logo's; a click meanwhile is ignored, as for a player).
	pushMotion(float(c.x), float(c.y));
	frames(2);
	framesUntilSeconds([] { return settled(); }, 5.0);
	clickAt(c.x, c.y);
	return true;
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

Player *localPlayer()
{
	return ThePlayerList ? ThePlayerList->getLocalPlayer() : nullptr;
}

Object *localObject(KindOfType kind, const Object *besides = nullptr)
{
	Player *local = localPlayer();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		if (obj != besides && obj->isKindOf(kind) && obj->getControllingPlayer() == local && obj->getDrawable()
			&& !obj->isEffectivelyDead())
			return obj;
	return nullptr;
}

int countLocal(KindOfType kind)
{
	int n = 0;
	Player *local = localPlayer();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		if (obj->isKindOf(kind) && obj->getControllingPlayer() == local && !obj->isEffectivelyDead())
			++n;
	return n;
}

bool screenOf(const Object *obj, ICoord2D &screen)
{
	Coord3D p = *obj->getPosition();
	p.z += obj->getGeometryInfo().getMaxHeightAbovePosition() * 0.5f;
	return TheTacticalView->worldToScreen(&p, &screen);
}

/// The commands of the command card shown now.
struct CardButton
{
	GameWindow *window;
	const CommandButton *command;
};

std::vector<CardButton> commandCard()
{
	std::vector<CardButton> card;
	for (int i = 1; i <= MAX_COMMANDS_PER_SET; ++i)
	{
		GameWindow *w = windowNamed(fmt("ControlBar.wnd:ButtonCommand%02d", i).c_str());
		if (!shown(w))
			continue;
		const CommandButton *command = static_cast<const CommandButton *>(GadgetButtonGetData(w));
		if (command)
			card.push_back({ w, command });
	}
	return card;
}

std::string cardText(const std::vector<CardButton> &card)
{
	std::string s;
	for (const CardButton &b : card)
		s += std::string(s.empty() ? "" : " ") + b.command->getName().str() + (b.window->winGetEnabled() ? "" : "(off)");
	return s.empty() ? "(empty)" : s;
}

void selectObject(const Object *obj)
{
	ICoord2D at = { 0, 0 };
	if (obj && screenOf(obj, at))
		clickAt(at.x, at.y);
}

bool selectedAlone(const Object *obj)
{
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	return obj && TheInGameUI->getSelectCount() == 1 && selected->size() == 1 && selected->front() == obj->getDrawable();
}

/// The camera's look-at point moved onto OBJ (a radar-free jump: the view's
/// own lookAt, as a double click on a unit's portrait does).
void lookAt(const Object *obj)
{
	if (obj)
		TheTacticalView->lookAt(obj->getPosition());
	frames(2);
}

/// Logic frames played (the client drawn meanwhile); false when the game
/// left or the engine quit first.
bool playLogic(UnsignedInt n, double seconds)
{
	const UnsignedInt until = TheGameLogic->getFrame() + n;
	return framesUntilSeconds([&] { return TheGameLogic->getFrame() >= until || !TheGameLogic->isInGame(); }, seconds)
		&& TheGameLogic->isInGame();
}

/// From the main menu into the skirmish setup and START. False on a failure
/// (reported).
bool startSkirmish(int &waited)
{
	if (!clickNamed("MainMenu.wnd:ButtonSinglePlayer"))
		return check(false, "SOLO PLAY is shown"), false;
	const bool solo = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonSkirmish") && settled(); }, 120.0, &waited);
	check(solo, fmt("SOLO PLAY shows SKIRMISH (%d frame(s))", waited));
	if (!solo || !clickNamed("MainMenu.wnd:ButtonSkirmish"))
		return false;
	const bool setup = framesUntilSeconds([] { return shownNamed("SkirmishGameOptionsMenu.wnd:ButtonStart") && settled(); }, 120.0, &waited);
	check(setup, fmt("SKIRMISH shows the skirmish setup, %s on top (%d frame(s))", topScreen().c_str(), waited));
	if (!setup)
		return false;
	frames(10);
	// A character above U+FFFF typed into the player's name (SDL's text input:
	// UTF-8) reaches the entry as Windows' WM_CHAR delivers it, a UTF-16
	// surrogate pair, and is drawn; one held whole in a native 32-bit
	// WideChar string (a decoded file's or the network's text) is drawn too.
	// (Batch 39: the font's Unicode table was indexed with the 32-bit value
	// and the client crashed: Generals' map names, FontCharsClass::Get_Char_Data.)
	if (GameWindow *entry = windowNamed("SkirmishGameOptionsMenu.wnd:TextEntryPlayerName"); shown(entry))
	{
		const UnicodeString original = GadgetTextEntryGetText(entry);
		clickNamed("SkirmishGameOptionsMenu.wnd:TextEntryPlayerName");
		const auto erase = [] {
			for (int i = 0; i < 24; ++i)
			{
				SDL_Event key = {};
				key.type = SDL_EVENT_KEY_DOWN;
				key.key.windowID = windowId();
				key.key.scancode = SDL_SCANCODE_BACKSPACE;
				key.key.key = SDLK_BACKSPACE;
				key.key.down = true;
				SDL_PushEvent(&key);
				key.type = SDL_EVENT_KEY_UP;
				key.key.down = false;
				SDL_PushEvent(&key);
				frames(1);
			}
		};
		static std::string s_typed;	// SDL's text events point at it until taken
		const auto type = [](const std::string &utf8) {
			s_typed = utf8;
			SDL_Event text = {};
			text.type = SDL_EVENT_TEXT_INPUT;
			text.text.windowID = windowId();
			text.text.text = s_typed.c_str();
			SDL_PushEvent(&text);
			frames(4);
		};
		erase();
		type("A\xF0\x9F\x98\x80");	// "A" and U+1F600
		const UnicodeString typed = GadgetTextEntryGetText(entry);
		std::string units;
		for (Int i = 0; i < typed.getLength(); ++i)
			units += fmt("%s%04X", i ? " " : "", unsigned(typed.getCharAt(i)));
		check(typed.getLength() == 3 && typed.getCharAt(0) == L'A' && unsigned(typed.getCharAt(1)) == 0xD83D
			&& unsigned(typed.getCharAt(2)) == 0xDE00,
			fmt("U+1F600 typed into the player's name arrives as Windows' surrogate pair (the entry holds %s)", units.c_str()));
		GadgetTextEntrySetText(entry, UnicodeString(L"B\U0001F600"));
		frames(4);
		check(!TheGameEngine->getQuitting(), "a name holding U+1F600 whole is drawn (the font did not crash)");
		// The original name typed again (the entry's edits are what the
		// setup takes into the player's slot).
		std::string ascii;
		for (Int i = 0; i < original.getLength(); ++i)
			if (original.getCharAt(i) >= 32 && original.getCharAt(i) < 127)
				ascii += char(original.getCharAt(i));
		erase();
		type(ascii.empty() ? std::string("Player") : ascii);
		check(GadgetTextEntryGetText(entry).getLength() == Int(ascii.empty() ? 6 : ascii.size()), "the player's name typed back");
	}
	savePng("w3d_match_setup.png", [] {
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		w3dnative::readBackBuffer(rgba, w, h);
		return rgba;
	}(), TheDisplay->getWidth(), TheDisplay->getHeight());
	if (TheSkirmishGameInfo)
	{
		std::string slots;
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const GameSlot *slot = TheSkirmishGameInfo->getConstSlot(i);
			if (slot && slot->isOccupied())
				slots += fmt(" [%d: state %d, template %d, team %d, start %d]", i, int(slot->getState()), slot->getPlayerTemplate(),
					slot->getTeamNumber(), slot->getStartPos());
		}
		note(fmt("the skirmish setup: map \"%s\", %d player(s):%s; %d map(s) in the map cache", TheSkirmishGameInfo->getMap().str(),
			TheSkirmishGameInfo->getNumPlayers(), slots.c_str(), TheMapCache ? int(TheMapCache->size()) : -1));
	}
	if (!clickNamed("SkirmishGameOptionsMenu.wnd:ButtonStart"))
		return false;
	const bool loaded = framesUntilSeconds([] {
		return TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SKIRMISH && !TheGameLogic->isLoadingMap()
			&& shownNamed("ControlBar.wnd:ControlBarParent");
	}, 600.0, &waited);
	check(loaded, fmt("START loads the map: a skirmish (game mode %d, loading %d), the control bar shown (%d frame(s))",
		int(TheGameLogic->getGameMode()), int(TheGameLogic->isLoadingMap()), waited));
	return loaded;
}

/// In the match: the dozer selected and ordered to build a structure from
/// its command card, placed on the ground near the base; built; a unit
/// trained; the dozer moved. All by clicks.
void playSkirmish(int &waited)
{
	Player *local = localPlayer();
	note(fmt("in the game: local player of %s, logic frame %u, money %u, %d structure(s), %d unit(s)",
		local && local->getPlayerTemplate() ? local->getPlayerTemplate()->getName().str() : "?",
		TheGameLogic->getFrame(), local ? local->getMoney()->countMoney() : 0, countLocal(KINDOF_STRUCTURE), countLocal(KINDOF_INFANTRY)
			+ countLocal(KINDOF_VEHICLE)));
	pushFocus();
	frames(2);
	// Let the control bar slide in.
	framesUntilSeconds([] { return settled(); }, 30.0);
	frames(30);

	Object *dozer = localObject(KINDOF_DOZER);
	check(dozer != nullptr, "the local player has a dozer (or worker)");
	if (!dozer)
		return;
	lookAt(dozer);
	selectObject(dozer);
	check(selectedAlone(dozer), fmt("a left click on the dozer selects it (selected: %d)", int(TheInGameUI->getSelectCount())));
	// The control bar switches to the dozer's context on a later frame.
	std::vector<CardButton> card;
	framesUntilSeconds([&] {
		card = commandCard();
		for (const CardButton &b : card)
			if (b.command->getCommandType() == GUI_COMMAND_DOZER_CONSTRUCT)
				return true;
		return false;
	}, 10.0);
	note(fmt("the dozer's command card: %s", cardText(card).c_str()));
	// The first construction the player can afford, preferring a power plant
	// or a supply centre (no prerequisites).
	const CardButton *build = nullptr;
	for (const CardButton &b : card)
		if (b.command->getCommandType() == GUI_COMMAND_DOZER_CONSTRUCT && b.window->winGetEnabled() && b.command->getThingTemplate()
			&& local->canAffordBuild(b.command->getThingTemplate()))
		{
			const std::string name = b.command->getThingTemplate()->getName().str();
			if (!build || name.find("PowerPlant") != std::string::npos || name.find("Reactor") != std::string::npos)
				build = &b;
		}
	check(build != nullptr, "the dozer's command card has an enabled, affordable construction");
	if (!build)
		return;
	const ThingTemplate *what = build->command->getThingTemplate();
	const int structuresBefore = countLocal(KINDOF_STRUCTURE);
	{
		const ICoord2D c = onScreenCentre(build->window);
		note(fmt("click on the command %s (%s) at (%d, %d)", build->command->getName().str(), what->getName().str(), c.x, c.y));
		clickAt(c.x, c.y);
	}
	check(TheInGameUI->getPendingPlaceType() == what, fmt("the construction button starts its placement (pending %s)",
		TheInGameUI->getPendingPlaceType() ? TheInGameUI->getPendingPlaceType()->getName().str() : "none"));
	// Placed on the ground: candidate points around the dozer, on screen,
	// until the structure exists.
	const int width = TheDisplay->getWidth(), height = TheDisplay->getHeight();
	Object *placed = nullptr;
	ICoord2D dozerAt = { width / 2, height / 3 };
	screenOf(dozer, dozerAt);
	const int offsets[][2] = { { 150, 0 }, { -150, 0 }, { 0, 110 }, { 0, -110 }, { 150, 110 }, { -150, -110 }, { 220, -60 }, { -220, 60 },
		{ 250, 0 }, { -250, 0 } };
	for (const auto &o : offsets)
	{
		// (Offsets of an 800 x 600 screen, scaled to the resolution.)
		const int x = dozerAt.x + o[0] * width / 800, y = dozerAt.y + o[1] * height / 600;
		if (x < 20 || y < 20 || x > width - 20 || y > height * 3 / 4)
			continue;
		if (!TheInGameUI->getPendingPlaceType())
		{
			selectObject(dozer);
			const ICoord2D c = onScreenCentre(build->window);
			clickAt(c.x, c.y);
		}
		note(fmt("place %s at (%d, %d)", what->getName().str(), x, y));
		clickAt(x, y);
		frames(4);
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			if (obj->getTemplate()->isEquivalentTo(what) && obj->getControllingPlayer() == local)
				placed = obj;
		if (placed)
			break;
	}
	check(placed != nullptr, fmt("a click on the ground places the %s (%d structure(s) before)", what->getName().str(), structuresBefore));
	savePng("w3d_match_placed.png", [] {
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		w3dnative::readBackBuffer(rgba, w, h);
		return rgba;
	}(), width, height);
	if (!placed)
		return;
	const ObjectID placedId = placed->getID();
	// Built: the construction finishes (the dozer walks there first).
	const bool built = framesUntilSeconds([&] {
		Object *o = TheGameLogic->findObjectByID(placedId);
		return o && !o->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION);
	}, 600.0, &waited);
	check(built, fmt("the dozer builds it (%d frame(s), logic frame %u)", waited, TheGameLogic->getFrame()));

	// A unit trained at the command centre (or any factory): its first
	// enabled, affordable unit button.
	Object *factory = localObject(KINDOF_COMMANDCENTER);
	if (factory)
	{
		lookAt(factory);
		selectObject(factory);
		framesUntilSeconds([&] {
			card = commandCard();
			for (const CardButton &b : card)
				if (b.command->getCommandType() == GUI_COMMAND_UNIT_BUILD)
					return true;
			return false;
		}, 10.0);
		note(fmt("the command centre's command card: %s", cardText(card).c_str()));
		const CardButton *unit = nullptr;
		for (const CardButton &b : card)
			if (b.command->getCommandType() == GUI_COMMAND_UNIT_BUILD && b.window->winGetEnabled() && b.command->getThingTemplate()
				&& local->canAffordBuild(b.command->getThingTemplate()))
			{
				unit = &b;
				break;
			}
		check(unit != nullptr, "the command centre's card has an enabled, affordable unit");
		if (unit)
		{
			const ThingTemplate *unitType = unit->command->getThingTemplate();
			auto count = [&] {
				int n = 0;
				for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
					if (obj->getTemplate()->isEquivalentTo(unitType) && obj->getControllingPlayer() == local && !obj->isEffectivelyDead())
						++n;
				return n;
			};
			const int before = count();
			const ICoord2D c = onScreenCentre(unit->window);
			note(fmt("click on the command %s (%s) at (%d, %d)", unit->command->getName().str(), unitType->getName().str(), c.x, c.y));
			clickAt(c.x, c.y);
			const bool trained = framesUntilSeconds([&] { return count() > before; }, 600.0, &waited);
			check(trained, fmt("the command centre trains a %s (%d -> %d; %d frame(s))", unitType->getName().str(), before, count(), waited));
		}
	}
	else
		check(false, "the local player has a command centre");

	// The dozer moved by a click on the ground (selected; the classic mouse:
	// a left click on the ground moves).
	dozer = TheGameLogic->findObjectByID(dozer->getID());
	if (dozer)
	{
		lookAt(dozer);
		selectObject(dozer);
		// The unit the click selected (a worker just trained may stand on the
		// dozer and be the one picked: GLA's workers come out where they stand).
		const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
		Object *picked = TheInGameUI->getSelectCount() == 1 && selected->size() == 1 ? selected->front()->getObject() : nullptr;
		check(picked && picked->getControllingPlayer() == local && (picked->isKindOf(KINDOF_INFANTRY) || picked->isKindOf(KINDOF_VEHICLE)),
			fmt("a left click on the dozer selects one of the player's units (%s)", picked ? picked->getTemplate()->getName().str() : "none"));
		if (!picked)
			return;
		dozer = picked;
		const Coord3D from = *dozer->getPosition();
		// A ground point 150 world units away, in the first of eight
		// directions that lies well inside the screen with nothing selectable
		// on it (a click on the new structure would not move the dozer).
		ICoord2D target = { -1, -1 };
		for (int k = 0; k < 8 && target.x < 0; ++k)
		{
			Coord3D p = from;
			p.x += Real(150.0 * std::cos(k * 0.785398));
			p.y += Real(150.0 * std::sin(k * 0.785398));
			ICoord2D s = { 0, 0 };
			if (TheTacticalView->worldToScreen(&p, &s) && s.x > 60 && s.x < width - 60 && s.y > 60 && s.y < height * 2 / 3
				&& TheTacticalView->pickDrawable(&s, FALSE, PICK_TYPE_SELECTABLE) == nullptr)
				target = s;
		}
		check(target.x >= 0, fmt("a ground point near the dozer is on screen (%d, %d)", target.x, target.y));
		if (target.x >= 0)
		{
			note(fmt("move the dozer: a click on the ground at (%d, %d)", target.x, target.y));
			clickAt(target.x, target.y);
			playLogic(150, 120.0);
			const Coord3D to = *dozer->getPosition();
			const double moved = std::hypot(double(to.x - from.x), double(to.y - from.y));
			check(moved > 30.0, fmt("the dozer moves (%.0f world units in 150 logic frames)", moved));
		}
	}
}

void pushKey(SDL_Scancode scancode, bool down)
{
	SDL_Event e = {};
	e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	e.key.windowID = windowId();
	e.key.scancode = scancode;
	e.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
	e.key.down = down;
	SDL_PushEvent(&e);
}

/// Out of the match by the control bar's OPTIONS (or ESC while the bar is
/// hidden: a mission's opening cinematic), EXIT GAME and its confirmation;
/// then the score screen's OK (a skirmish's: back to the skirmish setup,
/// whose BACK returns to the main menu) or the main menu directly.
bool leaveMatch(int &waited)
{
	if (shownNamed("ControlBar.wnd:ButtonOptions"))
		clickNamed("ControlBar.wnd:ButtonOptions");
	else
	{
		note("the control bar is hidden: ESC");
		pushKey(SDL_SCANCODE_ESCAPE, true);
		frames(2);
		pushKey(SDL_SCANCODE_ESCAPE, false);
	}
	const bool menu = framesUntilSeconds([] { return shownNamed("QuitMenu.wnd:ButtonExit") || shownNamed("QuitNoSave.wnd:ButtonExit"); },
		60.0, &waited);
	check(menu, fmt("OPTIONS shows the in-game menu (%d frame(s))", waited));
	if (!menu)
		return false;
	frames(10);
	if (!clickNamed("QuitMenu.wnd:ButtonExit") && !clickNamed("QuitNoSave.wnd:ButtonExit"))
		return false;
	const bool confirm = framesUntilSeconds([] { return shownNamed("QuitMessageBox.wnd:ButtonYes") || shownNamed("MessageBox.wnd:ButtonYes"); },
		60.0, &waited);
	check(confirm, fmt("EXIT GAME asks for a confirmation (%d frame(s))", waited));
	if (!confirm)
		return false;
	frames(5);
	if (!clickNamed("QuitMessageBox.wnd:ButtonYes"))
		clickNamed("MessageBox.wnd:ButtonYes");
	const auto mainMenu = [] { return shownNamed("MainMenu.wnd:ButtonExit") && settled(); };
	const auto scoreScreen = [] { return (shownNamed("ScoreScreen.wnd:ButtonContinue") || shownNamed("ScoreScreen.wnd:ButtonOk")) && settled(); };
	const bool left = framesUntilSeconds([&] { return scoreScreen() || mainMenu(); }, 300.0, &waited);
	check(left, fmt("YES leaves the game: the score screen or the main menu (%s on top; game mode %d; %d frame(s))", topScreen().c_str(),
		int(TheGameLogic->getGameMode()), waited));
	if (!left)
		return false;
	if (scoreScreen())
	{
		frames(10);
		if (!clickNamed("ScoreScreen.wnd:ButtonOk"))
			clickNamed("ScoreScreen.wnd:ButtonContinue");
		const auto setup = [] { return shownNamed("SkirmishGameOptionsMenu.wnd:ButtonBack") && settled(); };
		const bool next = framesUntilSeconds([&] { return setup() || mainMenu(); }, 300.0, &waited);
		check(next, fmt("the score screen's OK returns to the skirmish setup or the main menu (%s on top; %d frame(s))", topScreen().c_str(),
			waited));
		if (!next)
			return false;
		if (setup())
		{
			frames(10);
			clickNamed("SkirmishGameOptionsMenu.wnd:ButtonBack");
		}
	}
	const bool main = framesUntilSeconds(mainMenu, 300.0, &waited);
	check(main, fmt("the main menu again (%s on top; %d frame(s))", topScreen().c_str(), waited));
	return main;
}

/// From the main menu into the USA campaign's first mission at the medium
/// difficulty: SOLO PLAY, USA, MEDIUM. (No briefing movie natively: no Bink.)
bool startCampaign(int &waited)
{
	if (!clickNamed("MainMenu.wnd:ButtonSinglePlayer"))
		return check(false, "SOLO PLAY is shown"), false;
	const bool solo = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonUSA") && settled(); }, 120.0, &waited);
	check(solo, fmt("SOLO PLAY shows the USA campaign (%d frame(s))", waited));
	if (!solo || !clickNamed("MainMenu.wnd:ButtonUSA"))
		return false;
	// (Not "settled": the group's type-text transition of "Select Difficulty"
	// reports finished only for a text of 30 characters or more, so the
	// handler never finishes here; the buttons take clicks meanwhile.)
	const bool difficulty = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonMedium"); }, 120.0, &waited);
	check(difficulty, fmt("USA shows the difficulty buttons (%d frame(s))", waited));
	if (!difficulty || !clickNamed("MainMenu.wnd:ButtonMedium"))
		return false;
	const bool loaded = framesUntilSeconds([] {
		return TheGameLogic->isInGame() && TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER && !TheGameLogic->isLoadingMap()
			&& TheGameLogic->getFrame() > 0;
	}, 900.0, &waited);
	check(loaded, fmt("MEDIUM loads the campaign's first mission \"%s\" (game mode %d, loading %d; %d frame(s))",
		TheGlobalData->m_mapName.str(), int(TheGameLogic->getGameMode()), int(TheGameLogic->isLoadingMap()), waited));
	return loaded;
}

} // namespace

int checkMatch(const char *kind)
{
	s_failures = 0;
	int waited = 0;
	const int width = TheDisplay ? TheDisplay->getWidth() : 0, height = TheDisplay ? TheDisplay->getHeight() : 0;
	// RTS_W3D_MATCH_WINDOW=WxH: the window made that size (a stored
	// resolution larger than the window: the back buffer stretched over it).
	SDL3Window *sdlWindow = w3dnative::inputWindow();
	if (const char *size = std::getenv("RTS_W3D_MATCH_WINDOW"); size && sdlWindow && sdlWindow->getWindow())
	{
		int ww = 0, wh = 0;
		if (std::sscanf(size, "%dx%d", &ww, &wh) == 2 && ww > 0 && wh > 0)
		{
			SDL_SetWindowSize(sdlWindow->getWindow(), ww, wh);
			framesUntilSeconds([&] {
				int cw = 0, ch = 0;
				SDL_SyncWindow(sdlWindow->getWindow());
				SDL_GetWindowSize(sdlWindow->getWindow(), &cw, &ch);
				return cw == ww && ch == wh;
			}, 30.0);
			frames(2);
		}
	}
	if (sdlWindow && sdlWindow->getWindow())
	{
		int pw = 0, ph = 0;
		SDL_GetWindowSizeInPixels(sdlWindow->getWindow(), &pw, &ph);
		note(fmt("the engine's resolution %d x %d (the back buffer), the window %d x %d pixels", width, height, pw, ph));
		if (const char *size = std::getenv("RTS_W3D_MATCH_WINDOW"))
			check(fmt("%dx%d", pw, ph) == size && (pw != width || ph != height),
				fmt("the back buffer is stretched over a window of another size (%s)", size));
	}
	pushFocus();
	frames(2);
	// The main menu waits hidden for a mouse move of more than 20 pixels.
	pushMotion(float(width) * 0.3f, float(height) * 0.5f);
	frames(2);
	pushMotion(float(width) * 0.3f + 60.0f, float(height) * 0.5f + 40.0f);
	frames(2);
	const bool ready = framesUntilSeconds([] { return shownNamed("MainMenu.wnd:ButtonSinglePlayer") && settled(); }, 300.0, &waited);
	check(ready, fmt("the main menu's buttons are shown (%d frame(s))", waited));
	if (!ready)
		return s_failures;
	const std::string what = kind ? kind : "skirmish";
	if (what != "skirmish" && what != "campaign")
	{
		check(false, "RTS_W3D_MATCH names a known match kind (skirmish, campaign): " + what);
		return s_failures;
	}
	if (!(what == "skirmish" ? startSkirmish(waited) : startCampaign(waited)))
		return s_failures;
	const UnsignedInt startFrame = TheGameLogic->getFrame();
	if (what == "skirmish")
		playSkirmish(waited);
	// More logic: a few minutes of game time in all (30 logic frames a second;
	// a mission: its opening).
	const char *env = std::getenv("RTS_W3D_MATCH_LOGIC_FRAMES");
	const UnsignedInt total = env ? UnsignedInt(std::strtoul(env, nullptr, 10)) : what == "skirmish" ? 5400u : 1800u;
	const UnsignedInt played = TheGameLogic->getFrame() - startFrame;
	if (played < total)
	{
		const bool more = playLogic(total - played, 1800.0);
		check(more, fmt("the match plays on to %u logic frames (frame %u; in game %d)", total, TheGameLogic->getFrame() - startFrame,
			int(TheGameLogic->isInGame())));
	}
	{
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		w3dnative::readBackBuffer(rgba, w, h);
		savePng("w3d_match_game.png", rgba, w, h);
	}
	note(fmt("after %u logic frames: %d structure(s), %d unit(s), money %u", TheGameLogic->getFrame() - startFrame, countLocal(KINDOF_STRUCTURE),
		countLocal(KINDOF_INFANTRY) + countLocal(KINDOF_VEHICLE), localPlayer() ? localPlayer()->getMoney()->countMoney() : 0));
	{
		const w3dnative::DeviceReport r = w3dnative::deviceReport();
		std::string problems;
		for (const std::string &p : deviceProblems(r))
			problems += (problems.empty() ? "" : "; ") + p;
		check(problems.empty(), fmt("the GL device through the menus and the match: %u frames, %u draws, %u texture uploads, %u GL errors%s%s",
			r.frames, r.draws, r.textures, r.glErrors, problems.empty() ? "" : ": ", problems.c_str()));
	}
	// The fonts the menus and the match loaded (the shim's GDI text: their
	// pixel heights are the cells of Arial's metrics).
	if (TheFontLibrary)
	{
		std::string fonts;
		int count = 0;
		for (GameFont *f = TheFontLibrary->firstFont(); f; f = TheFontLibrary->nextFont(f), ++count)
			fonts += fmt("%s%s %d%s (%d px)", fonts.empty() ? "" : ", ", f->nameString.str(), f->pointSize, f->bold ? " bold" : "", f->height);
		note(fmt("%d font(s) loaded: %s", count, fonts.c_str()));
	}
	if (!leaveMatch(waited))
		return s_failures;
	check(!TheGameEngine->getQuitting(), "the engine is not quitting before EXIT GAME");
	clickNamed("MainMenu.wnd:ButtonExit");
	const bool quitting = framesUntilSeconds([] { return TheGameEngine->getQuitting(); }, 120.0, &waited);
	check(quitting, fmt("the main menu's EXIT GAME quits the engine (%d frame(s))", waited));
	return s_failures;
}

} // namespace w3dframe
