// The function lexicon of a headless process (W3DFunctionLexicon's role).
//
// W3DFunctionLexicon::init loads two device tables after the engine's. Loading a
// table creates a name key for each entry, and TheScienceStore and
// TheUpgradeCenter are initialized after that: their ScienceType values and
// upgrade keys are name key IDs, which travel in replays and network messages
// and must match the Windows client's (GameEngine::init checks the next ID for
// retail data under RETAIL_COMPATIBLE_CRC). So the headless lexicon registers the
// same names in the same order, without functions: a lookup finds no device
// function and falls back to the engine's tables, as it did before.
//
// The names are W3DFunctionLexicon.cpp's tables; native_headless_lexicon_names
// compares them with that file.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/device/headless_game_engine.h"

namespace headless {

namespace {

FunctionLexicon::TableEntry gameWinDrawTable[] =
{
	{ NAMEKEY_INVALID, "GameWinDefaultDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGameWinDefaultDraw", nullptr },

	{ NAMEKEY_INVALID, "W3DGadgetPushButtonDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetPushButtonImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetCheckBoxDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetCheckBoxImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetRadioButtonDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetRadioButtonImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetTabControlDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetTabControlImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetListBoxDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetListBoxImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetComboBoxDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetComboBoxImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetHorizontalSliderDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetHorizontalSliderImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetVerticalSliderDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetVerticalSliderImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetProgressBarDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetProgressBarImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetStaticTextDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetStaticTextImageDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetTextEntryDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DGadgetTextEntryImageDraw", nullptr },

	{ NAMEKEY_INVALID, "W3DLeftHUDDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DCameoMovieDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DRightHUDDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DPowerDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DMainMenuDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DMainMenuFourDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DMetalBarMenuDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DCreditsMenuDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DClockDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DMainMenuMapBorder", nullptr },
	{ NAMEKEY_INVALID, "W3DMainMenuButtonDropShadowDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DMainMenuRandomTextDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DThinBorderDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DShellMenuSchemeDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DCommandBarBackgroundDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DCommandBarTopDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DCommandBarGenExpDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DCommandBarHelpPopupDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DCommandBarGridDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DCommandBarForegroundDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DNoDraw", nullptr },
	{ NAMEKEY_INVALID, "W3DDrawMapPreview", nullptr },

	{ NAMEKEY_INVALID, nullptr, nullptr }
};

FunctionLexicon::TableEntry layoutInitTable[] =
{
	{ NAMEKEY_INVALID, "W3DMainMenuInit", nullptr },

	{ NAMEKEY_INVALID, nullptr, nullptr }
};

} // namespace

void FunctionLexicon::init()
{
	::FunctionLexicon::init();
	loadTable(gameWinDrawTable, TABLE_GAME_WIN_DEVICEDRAW);
	loadTable(layoutInitTable, TABLE_WIN_LAYOUT_DEVICEINIT);
}

} // namespace headless
