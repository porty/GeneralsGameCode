// The window transitions (GameWindowTransitions.cpp, GameWindowTransitionsStyles.cpp)
// when a transition's window is destroyed while the transition runs (batch 45b).
//
// ~GameWindow -> TransitionWindow::unlinkGameWindow nulls the style's window
// (TheSuperHackers' link between the two), but the group goes on driving the
// style: most styles' frames then dereference the null window (batch 45 met
// FadeTransition's in the arm64 tree's W3D display test), and the styles
// whose last frame needs a window never finish, so the handler never starts
// its pending group. The native shadow (Core/Libraries/Source/NativeShadow,
// transitions-window-unlinked*) drops the style with its window. Checked for
// every style (but the control bar's arrow, which has no window and needs a
// control bar), with the window destroyed at several forward frames and
// during the reverse; each case in its own process (a crash fails that case
// alone): the group must finish forward and reversed, skip, and the
// handler must then start its pending group. A window that lives (the same
// cases without the destruction) must still run its style to both ends.
//
// Batch 45c: a group initialised while its window does not exist (never made,
// or destroyed before the handler's setGroup sets the same group again or its
// reverse(name) initialises it) gave the style a null window in
// TransitionWindow::init: the same styles crashed or never finished. The
// shadow's transitions-window-missing makes no style then (the screen fade
// and the reverse sound, which never use their window, keep theirs). The
// window manager here looks windows up as the client's does (the headless
// GameWindowManagerDummy answers any window for a missing name, which hid
// this).
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/headless_startup.h"

#include "Common/FramePacer.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/Image.h"

#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	std::fflush(stdout);
	if (!ok)
		++s_failures;
}

// A Display that draws nothing (as native_sdl3_input's).
class TestDisplay : public Display
{
public:
	virtual void doSmartAssetPurgeAndPreload(const char *) override {}
#if defined(RTS_DEBUG)
	virtual void dumpAssetUsage(const char *) override {}
#endif
	virtual VideoBuffer *createVideoBuffer() override { return nullptr; }
	virtual void setClipRegion(IRegion2D *) override {}
	virtual Bool isClippingEnabled() override { return FALSE; }
	virtual void enableClipping(Bool) override {}
	virtual void setTimeOfDay(TimeOfDay) override {}
	virtual void createLightPulse(const Coord3D *, const RGBColor *, Real, Real, UnsignedInt, UnsignedInt) override {}
	virtual void drawLine(Int, Int, Int, Int, Real, UnsignedInt) override {}
	virtual void drawLine(Int, Int, Int, Int, Real, UnsignedInt, UnsignedInt) override {}
	virtual void drawOpenRect(Int, Int, Int, Int, Real, UnsignedInt) override {}
	virtual void drawFillRect(Int, Int, Int, Int, UnsignedInt) override {}
	virtual void drawRectClock(Int, Int, Int, Int, Int, UnsignedInt) override {}
	virtual void drawRemainingRectClock(Int, Int, Int, Int, Int, UnsignedInt) override {}
	virtual void drawImage(const Image *, Int, Int, Int, Int, Color, DrawImageMode) override {}
	virtual void drawScaledVideoBuffer(VideoBuffer *, VideoStreamInterface *) override {}
	virtual void drawVideoBuffer(VideoBuffer *, Int, Int, Int, Int) override {}
	virtual void setShroudLevel(Int, Int, CellShroudStatus) override {}
	virtual void clearShroud() override {}
	virtual void setBorderShroudLevel(UnsignedByte) override {}
#if defined(RTS_DEBUG)
	virtual void dumpModelAssets(const char *) override {}
#endif
	virtual void preloadModelAssets(AsciiString) override {}
	virtual void preloadTextureAssets(AsciiString) override {}
	virtual void takeScreenShot(ScreenshotFormat, Int) override {}
	virtual void toggleMovieCapture() override {}
	virtual void toggleLetterBox() override {}
	virtual void enableLetterBox(Bool) override {}
	virtual Real getAverageFPS() override { return 0.0f; }
	virtual Real getLow1PercentFPS() override { return 0.0f; }
	virtual Real getCurrentFPS() override { return 0.0f; }
	virtual Int getLastFrameDrawCalls() override { return 0; }
};

struct Style
{
	Int style;
	const char *name;
};

const Style kStyles[] = {
	{ TRANSITION_FLASH, "FLASH" },
	{ BUTTON_TRANSITION_FLASH, "BUTTONFLASH" },
	{ WIN_FADE_TRANSITION, "WINFADE" },
	{ WIN_SCALE_UP_TRANSITION, "WINSCALEUP" },
	{ MAINMENU_SCALE_UP_TRANSITION, "MAINMENUSCALEUP" },
	{ TEXT_TYPE_TRANSITION, "TYPETEXT" },
	{ SCREEN_FADE_TRANSITION, "SCREENFADE" },
	{ COUNT_UP_TRANSITION, "COUNTUP" },
	{ FULL_FADE_TRANSITION, "FULLFADE" },
	{ TEXT_ON_FRAME_TRANSITION, "TEXTONFRAME" },
	{ MAINMENU_MEDIUM_SCALE_UP_TRANSITION, "MAINMENUMEDIUMSCALEUP" },
	{ MAINMENU_SMALL_SCALE_DOWN_TRANSITION, "MAINMENUSMALLSCALEDOWN" },
	{ SCORE_SCALE_UP_TRANSITION, "SCORESCALEUP" },
	{ REVERSE_SOUND_TRANSITION, "REVERSESOUND" },
};

const char kWindowName[] = "Transitions.wnd:Window";
// The text the text styles work on: COUNTUP counts up to its number;
// TYPETEXT types it out and finishes on frame 30, which it reaches only for
// a text of 30 characters or more (its length is its frame count).
const wchar_t kWindowText[] = L"25 characters and then some more of them";

// A window that keeps its user data (the headless GameWindowDummy drops it,
// and the text styles read their text from it), as the client's windows do.
class TestWindow : public GameWindow
{
	// Its own pool (a name the pool table does not know needs its sizes);
	// the sanitizer trees have no pools (DISABLE_GAMEMEMORY).
#ifdef DISABLE_GAMEMEMORY
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(TestWindow, "TestWindow")
#else
	MEMORY_POOL_GLUE_WITH_EXPLICIT_CREATE(TestWindow, "TestWindow", 32, 32)
#endif
public:
	virtual void winDrawBorder() override {}
};
EMPTY_DTOR(TestWindow)

class TestWindowManager : public GameWindowManagerDummy
{
public:
	virtual GameWindow *allocateNewWindow() override { return newInstance(TestWindow); }
	// The client's lookup: no window for a name no window has (the dummy's
	// answers some window then).
	virtual GameWindow *winGetWindowFromId(GameWindow *window, Int id) override { return GameWindowManager::winGetWindowFromId(window, id); }
};

// The styles that never use their window (they keep their style without one).
bool windowFree(Int style)
{
	return style == SCREEN_FADE_TRANSITION || style == REVERSE_SOUND_TRANSITION;
}

// A window as a layout makes one: its name key as its id, its decorated
// name (the scale styles look up "<name>Medium" / "<name>Small" beside it)
// and static text (the text styles type it out or count up to it).
GameWindow *makeWindow(const char *name, const wchar_t *text)
{
	// A text window gets static text's system function, which frees its text
	// when the window is destroyed (GameWindow's destructor asserts that).
	GameWindow *win = TheWindowManager->winCreate(nullptr, WIN_STATUS_ENABLED, 40, 30, 200, 40,
		text != nullptr ? GadgetStaticTextSystem : nullptr, nullptr);
	win->winSetWindowId(TheNameKeyGenerator->nameToKey(name));
	win->winGetInstanceData()->m_decoratedNameString = name;
	if (text != nullptr)
	{
		TextData *data = new TextData();
		data->text = TheDisplayStringManager->newDisplayString();
		data->text->setText(UnicodeString(text));
		win->winSetUserData(data);
	}
	return win;
}

// The windows a style looks up beside its own: the main menu's grow marker
// and the decorated name's Medium and Small windows. They outlive the case.
void makeMarkers()
{
	makeWindow("MainMenu.wnd:WinGrowMarker", nullptr);
	makeWindow((std::string(kWindowName) + "Medium").c_str(), nullptr);
	makeWindow((std::string(kWindowName) + "Small").c_str(), nullptr);
}

const Int kFrameLimit = 300;

// The window beside the case's in its group: a fade that starts after every
// destroy frame below and ends after every style's last frame, so the group
// goes on updating (and reversing, and drawing) the case's transition window
// after its window is gone, as a menu's group does when one of its windows
// goes first.
const char kCompanionName[] = "Transitions.wnd:Companion";

TransitionWindow *companionTransition()
{
	TransitionWindow *tWin = NEW TransitionWindow;
	tWin->m_winName = kCompanionName;
	tWin->m_frameDelay = 20;
	tWin->m_style = WIN_FADE_TRANSITION;
	return tWin;
}

// One frame as GameWindowManager::update and the display run it: windows
// waiting to be destroyed go first, then the group (as the handler does,
// only while it is unfinished), then its drawing.
void frame(TransitionGroup *group, GameWindow **destroy)
{
	if (destroy != nullptr && *destroy != nullptr)
	{
		TheWindowManager->winDestroy(*destroy);
		*destroy = nullptr;
	}
	TheWindowManager->update();
	if (!group->isFinished())
		group->update();
	group->draw();
}

// Runs the group until it finishes; false when it has not within the limit.
bool runToEnd(TransitionGroup *group)
{
	for (Int i = 0; i < kFrameLimit; ++i)
	{
		if (group->isFinished())
			return true;
		frame(group, nullptr);
	}
	return group->isFinished();
}

// destroyAt for a window never made (the group initialised without it).
const Int kNeverMade = 1000;

// A case: the style on a window (with the companion's fade beside it), the
// window destroyed before forward frame destroyAt (0: never; negative: before
// reverse frame -destroyAt; kNeverMade: there is none), then the group run to
// its end, reversed and run to its start, and skipped. Exit status 0 when the
// group finished both ways (the companion's fade too), 1 when it did not.
int runCase(Int style, Int destroyAt)
{
	makeMarkers();
	GameWindow *win = destroyAt == kNeverMade ? nullptr : makeWindow(kWindowName, kWindowText);
	TransitionGroup *group = NEW TransitionGroup;
	TransitionWindow *tWin = NEW TransitionWindow;
	tWin->m_winName = kWindowName;
	tWin->m_frameDelay = 0;
	tWin->m_style = style;
	group->addWindow(tWin);
	GameWindow *companion = makeWindow(kCompanionName, nullptr);
	group->addWindow(companionTransition());
	group->init();
	if (tWin->m_win != win)
	{
		std::printf("the transition did not find its window (or found one that does not exist)\n");
		return 1;
	}
	if (win == nullptr && (tWin->m_transition != nullptr) != windowFree(style))
	{
		std::printf("without its window the transition has %s style\n", tWin->m_transition != nullptr ? "a" : "no");
		return 1;
	}

	for (Int i = 1; i < kFrameLimit && !group->isFinished(); ++i)
		frame(group, i == destroyAt ? &win : nullptr);
	if (destroyAt > 0 && win != nullptr)
		frame(group, &win);	// a style shorter than the frame: destroyed at its end
	if (!runToEnd(group))
	{
		std::printf("forward: not finished after %d frames\n", int(kFrameLimit));
		return 1;
	}
	if (companion->winIsHidden())
	{
		std::printf("forward: the companion's fade did not show its window\n");
		return 1;
	}
	group->reverse();
	for (Int i = 1; i < kFrameLimit && !group->isFinished(); ++i)
		frame(group, i == -destroyAt ? &win : nullptr);
	if (destroyAt < 0 && win != nullptr)
		frame(group, &win);
	if (!runToEnd(group))
	{
		std::printf("reversed: not finished after %d frames\n", int(kFrameLimit));
		return 1;
	}
	group->skip();
	group->draw();
	// The window lived: the style ran on it to both ends (the reverse hides it
	// again for the styles that hide it at their start).
	if (destroyAt == 0 && tWin->m_win != win)
	{
		std::printf("the living window was unlinked\n");
		return 1;
	}
	if (destroyAt != 0 && tWin->m_win != nullptr)
	{
		std::printf("the destroyed window is still linked\n");
		return 1;
	}
	if (destroyAt != 0 && (tWin->m_transition != nullptr) != windowFree(style))
	{
		std::printf("after its window the transition has %s style\n", tWin->m_transition != nullptr ? "a" : "no");
		return 1;
	}
	delete group;
	return 0;
}

// How group A meets the handler again in a handler case (batch 45c).
enum HandlerAgain
{
	kThenB,				///< group B asked for (A reversed, B pending)
	kSetAAgain,			///< setGroup(A) again (A reversed and set pending: initialised without its window)
	kReverseA,			///< B set, then reverse(A), A neither current nor pending: initialised without its window, skipped, reversed
	kNeverMadeThenB,	///< A's window never made: setGroup(A) initialises A without it; then B
};

const char *describeAgain(Int again)
{
	switch (again)
	{
	case kThenB: return "a group asked for next starts and runs to its end";
	case kSetAAgain: return "the same group set again finishes, then a group asked for next runs to its end";
	case kReverseA: return "reverse(name) of the group (neither current nor pending) finishes, then a group asked for next runs to its end";
	default: return "the group set without its window finishes, then a group asked for next runs to its end";
	}
}

// Steps the handler (GameWindowManager::update runs it) until it is finished
// and WAITFOR (when given) is shown; whether it got there.
bool handlerToEnd(GameWindow *waitFor)
{
	for (Int i = 0; i < kFrameLimit; ++i)
	{
		if (TheTransitionHandler->isFinished() && (waitFor == nullptr || !waitFor->winIsHidden()))
			return true;
		TheWindowManager->update();
		TheTransitionHandler->draw();
	}
	return TheTransitionHandler->isFinished() && (waitFor == nullptr || !waitFor->winIsHidden());
}

// The handler (Astra's case): group A runs on a window that is destroyed
// mid-transition; then group B is asked for, which reverses A and waits for
// it. B must start and run to its end (its window shown again by its last
// frame), driven by GameWindowManager::update as in the game. AGAIN: what
// comes before B (HandlerAgain; batch 45c).
int runHandlerCase(Int style, Int destroyAt, Int again)
{
	makeMarkers();
	GameWindow *win = again == kNeverMadeThenB ? nullptr : makeWindow(kWindowName, kWindowText);
	GameWindow *other = makeWindow("Transitions.wnd:Other", nullptr);
	TheTransitionHandler = NEW GameWindowTransitionsHandler;
	TheTransitionHandler->init();
	TransitionGroup *a = TheTransitionHandler->getNewGroup("GroupA");
	TransitionWindow *aWin = NEW TransitionWindow;
	aWin->m_winName = kWindowName;
	aWin->m_frameDelay = 0;
	aWin->m_style = style;
	a->addWindow(aWin);
	makeWindow(kCompanionName, nullptr);
	a->addWindow(companionTransition());
	TransitionGroup *b = TheTransitionHandler->getNewGroup("GroupB");
	TransitionWindow *bWin = NEW TransitionWindow;
	bWin->m_winName = "Transitions.wnd:Other";
	bWin->m_frameDelay = 0;
	bWin->m_style = WIN_FADE_TRANSITION;
	b->addWindow(bWin);

	if (again == kReverseA)
	{
		// B first, A's window gone meanwhile; then A reversed by name.
		TheTransitionHandler->setGroup("GroupB");
		TheWindowManager->winDestroy(win);
		for (Int i = 1; i <= destroyAt; ++i)
		{
			TheWindowManager->update();
			TheTransitionHandler->draw();
		}
		TheTransitionHandler->reverse("GroupA");
		if (!handlerToEnd(nullptr))
		{
			std::printf("reverse(GroupA) without its window: the handler did not finish within %d frames\n", int(kFrameLimit));
			return 1;
		}
	}
	else
	{
		TheTransitionHandler->setGroup("GroupA");
		for (Int i = 1; i <= destroyAt; ++i)
		{
			if (i == destroyAt && win != nullptr)
				TheWindowManager->winDestroy(win);
			TheWindowManager->update();
			TheTransitionHandler->draw();
		}
		if (again == kSetAAgain || again == kNeverMadeThenB)
		{
			if (again == kSetAAgain)
				TheTransitionHandler->setGroup("GroupA");
			if (!handlerToEnd(nullptr))
			{
				std::printf("group A without its window: the handler did not finish within %d frames\n", int(kFrameLimit));
				return 1;
			}
		}
	}
	TheTransitionHandler->setGroup("GroupB");
	if (!other->winIsHidden())
	{
		std::printf("group B's fade did not hide its window at its start\n");
		return 1;
	}
	handlerToEnd(other);
	if (other->winIsHidden() || !TheTransitionHandler->isFinished())
	{
		std::printf("group B did not run to its end within %d frames (its window %s, the handler %s)\n", int(kFrameLimit),
			other->winIsHidden() ? "hidden" : "shown", TheTransitionHandler->isFinished() ? "finished" : "unfinished");
		return 1;
	}
	return 0;
}

// Runs fn(style, at, extra...) in a child process: its exit status, or the signal.
template <typename Fn, typename... Extra>
std::string inChild(Fn fn, Int style, Int at, Extra... extra)
{
	std::fflush(stdout);
	const pid_t pid = fork();
	if (pid == 0)
	{
		// (A style that never finishes would run to the frame limits; a
		// crash or a hang ends in the parent's report, not a wait.)
		alarm(60);
		const int rc = fn(style, at, extra...);
		std::fflush(stdout);
		_exit(rc);
	}
	int status = 0;
	if (pid < 0 || waitpid(pid, &status, 0) != pid)
		return "fork/wait failed";
	if (WIFEXITED(status))
		return WEXITSTATUS(status) == 0 ? std::string() : "exit " + std::to_string(WEXITSTATUS(status));
	if (WIFSIGNALED(status))
		return std::string("signal ") + strsignal(WTERMSIG(status));
	return "stopped";
}

std::string describe(Int at)
{
	if (at == 0)
		return "window lives";
	if (at == kNeverMade)
		return "window never made";
	if (at > 0)
		return "window destroyed before forward frame " + std::to_string(at);
	return "window destroyed before reverse frame " + std::to_string(-at);
}

} // namespace

int main(int argc, char **argv)
{
	headless::Fixture fixture("window_transitions");
	fixture.writeFile("Data/INI/Default/GameData.ini", "GameData\r\nEnd\r\n");
	fixture.writeFile("Data/INI/GameData.ini", "GameData\r\nEnd\r\n");
	fixture.writeFile("Data/INI/GameDataDebug.ini", "GameData\r\nEnd\r\n");
	headless::Startup startup;
	startup.initMemory();
	std::vector<std::string> args = { "native_window_transitions_test", "-setCwd", fixture.root() };
	std::vector<char *> engineArgv;
	for (std::string &arg : args)
		engineArgv.push_back(&arg[0]);
	startup.parseCommandLineForStartup(int(engineArgv.size()), engineArgv.data());
	startup.initFileSystems();
	startup.initGlobalData();

	// What the client has made when a menu's transitions run.
	TestDisplay *display = new TestDisplay;
	display->setWidth(800);
	display->setHeight(600);
	TheDisplay = display;
	TheFramePacer = new FramePacer;
	TheFontLibrary = NEW FontLibraryDummy;
	TheFontLibrary->init();
	TheDisplayStringManager = NEW DisplayStringManagerDummy;
	TheMappedImageCollection = NEW ImageCollection;
	// (Its init would create TheTransitionHandler from WindowTransitions.ini:
	// the handler cases make their own, the group cases run without one.)
	TheWindowManager = NEW TestWindowManager;
	// The pacer is never updated, so its update time stays 1/BaseFps: a
	// group steps one frame per update (the ratio is 1 within a float's
	// rounding, which the group's truncation only delays by one update).
	const Real stepPerUpdate = TheFramePacer->getBaseOverUpdateFpsRatio() * TheGlobalData->m_gameWindowTransitionSpeedMultiplier;
	check(std::fabs(stepPerUpdate - 1.0f) < 1e-5f, "a group steps one frame per update (speed 1, base frame rate)");

	// (One case in this process, for a debugger: case STYLE AT.)
	if (argc == 4 && std::strcmp(argv[1], "case") == 0)
	{
		const int rc = runCase(std::atoi(argv[2]), std::atoi(argv[3]));
		std::fflush(stdout);
		_exit(rc);
	}

	const Int destroyAts[] = { 0, 1, 2, 3, 5, 9, 14, -1, -2, -5, kNeverMade };
	for (const Style &s : kStyles)
	{
		for (Int at : destroyAts)
		{
			const std::string failure = inChild(runCase, s.style, at);
			check(failure.empty(), std::string(s.name) + ", " + describe(at) + ": the group finishes both ways and skips"
				+ (failure.empty() ? "" : " (" + failure + ")"));
		}
		for (Int at : { 1, 3, 9 })
		{
			const std::string failure = inChild(runHandlerCase, s.style, at, Int(kThenB));
			check(failure.empty(), std::string(s.name) + ", " + describe(at)
				+ ": " + describeAgain(kThenB) + (failure.empty() ? "" : " (" + failure + ")"));
		}
		// (batch 45c) The group initialised again without its window.
		const Int agains[][2] = { { kSetAAgain, 3 }, { kReverseA, 3 }, { kNeverMadeThenB, 3 } };
		for (const auto &c : agains)
		{
			const std::string failure = inChild(runHandlerCase, s.style, c[1], c[0]);
			check(failure.empty(), std::string(s.name) + ", " + (c[0] == kNeverMadeThenB ? describe(kNeverMade) : describe(c[1]))
				+ ": " + describeAgain(c[0]) + (failure.empty() ? "" : " (" + failure + ")"));
		}
	}

	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	std::fflush(stdout);
	// The engine's teardown is not this test's subject (and the windows,
	// display and pacer are the client's to free): leave without it.
	_exit(s_failures == 0 ? 0 : 1);
}
