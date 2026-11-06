// The renderer, Win32 device and W3D device symbols the engine library names,
// for a process without a renderer (headless device layer). Each is the state
// or behaviour its owner has before a device exists or with -headless; the
// owners (named per symbol) are renderer-dependent units that do not build
// natively. Engine-internal owners are never stood in for here.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "GameClient/Display.h"
#include "GameClient/GameWindow.h"
#include "WW3D2/ww3d.h"

class ProjectedShadowManager;
class SmudgeManager;

// WW3D2/dx8wrapper.cpp. CommandLine's -headless clears IsWindowed as in
// production; -FPUPreserve (RTS_DEBUG) sets PreserveFPU.
bool DX8Wrapper_IsWindowed = true;
Int DX8Wrapper_PreserveFPU = 0;

// WW3D2/ww3d.cpp: the render clock (WW3D::Sync, never called headless) and the
// texture reduction the options menu shows (none without textures).
unsigned int WW3D::SyncTime = 0;
unsigned int WW3D::PreviousSyncTime = 0;
int WW3D::Get_Texture_Reduction() { return 0; }

// W3DDevice: W3DShadow.cpp and W3DSmudge.cpp create these with the W3D display
// and terrain visual; without them they stay null, as the engine checks.
ProjectedShadowManager *TheProjectedShadowManager = nullptr;
SmudgeManager *TheSmudgeManager = nullptr;

// W3DDevice/GameClient/W3DAssetManagerExposed.cpp: the script action reloading
// every texture. No textures are loaded.
void ReloadAllTextures() {}

// W3DDevice/GameClient/Water/W3DWater.cpp: the script action showing the sky box.
void doSkyBoxSet(Bool startDraw) {}

// W3DDevice/GameClient/BaseHeightMap.cpp: the script action drawing terrain past
// the map border.
void oversizeTheTerrain(Int amount) {}

// W3DDevice/GameClient/W3DDebugIcons.cpp: the AI/pathfinding debug markers.
void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color) {}

// Win32Device/Common/Win32OSDisplay.cpp: keeps Windows from blanking the screen
// or sleeping during a long load; nothing to tell the OS headless.
void OSDisplaySetBusyState(Bool busyDisplay, Bool busySystem) {}

// W3DDevice/GameClient/GUI/GUICallbacks/W3DMOTD.cpp: the message-of-the-day
// window's system callback, which FunctionLexiconTables names. No window exists
// headless (GameWindowManagerDummy), so it never receives a message.
WindowMsgHandledType MOTDSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	return MSG_IGNORED;
}

// W3DDevice/GameClient/W3DDisplay.cpp: the mouse position the debug picking in
// WindowXlat records, and the debug statistics display page (RTS_DEBUG builds;
// no draw statistics without a renderer).
ICoord2D TheMousePos;
void StatDebugDisplay( DebugDisplayInterface *dd, void *, FILE *fp ) {}

// W3DDevice/GameClient/W3DAssetManager.cpp: the asset load timers GameLogic's
// load-time log prints (debug builds); no assets are loaded.
__int64 Total_Get_Texture_Time = 0;
__int64 Total_Get_HAnim_Time = 0;
__int64 Total_Create_Render_Obj_Time = 0;
__int64 Total_Load_3D_Assets = 0;
