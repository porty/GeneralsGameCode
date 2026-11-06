#pragma once
// The headless device layer: what a native process supplies in place of the
// W3D, Win32 and Miles devices and of WinMain, so the production GameEngine
// (every z_gameengine unit) runs without a renderer, input or audio device.
// Each class implements an existing engine interface with the behaviour the
// engine's own dummies (AudioManagerDummy, RadarDummy, GameWindowManagerDummy,
// ...) have: nothing is drawn, heard or read from a device. It holds no
// engine-internal stand-ins: those owners are linked from the engine library.
#include "Common/GameEngine.h"
#include "GameClient/GameClient.h"

namespace headless {

// The game client without a display, input or video device. With -headless
// (how native_headless_engine runs) GameClient::init creates the display, the
// in-game UI, the terrain visual, the snow manager and the video player through
// the overrides below, and itself picks the engine's dummies for the window
// manager, font library, display string manager and mouse, and creates no
// keyboard (TheKeyboard stays null). The keyboard, mouse, window manager, font
// library and display string manager overrides are therefore not reached by a
// -headless run; they exist so the client also links (and could run) without
// -headless.
class GameClient : public ::GameClient
{
public:
	virtual Drawable *friend_createDrawable( const ThingTemplate *thing, DrawableStatusBits statusBits = DRAWABLE_STATUS_DEFAULT ) override;
	virtual void addScorch(const Coord3D *pos, Real radius, Scorches type) override {}
	virtual void createRayEffectByTemplate( const Coord3D *start, const Coord3D *end, const ThingTemplate* tmpl ) override {}
	virtual void setTeamColor( Int red, Int green, Int blue ) override {}
	virtual void setTextureLOD( Int level ) override {}
	virtual void notifyTerrainObjectMoved(Object *obj) override {}

protected:
	virtual Display *createGameDisplay() override;
	virtual InGameUI *createInGameUI() override;
	virtual GameWindowManager *createWindowManager() override;
	virtual FontLibrary *createFontLibrary() override;
	virtual DisplayStringManager *createDisplayStringManager() override;
	virtual VideoPlayerInterface *createVideoPlayer() override;
	virtual TerrainVisual *createTerrainVisual() override;
	virtual Keyboard *createKeyboard() override;
	virtual Mouse *createMouse() override;
	virtual SnowManager *createSnowManager() override;
	virtual void setFrameRate(Real msecsPerFrame) override {}
};

// The game engine of a headless process (Win32GameEngine's role): the Std
// local file system, BIG archives, the device-independent logic, the headless
// client, the engine's module factory, thing factory and function lexicon
// (without W3D draw modules or device GUI callbacks), no web browser, and the
// engine's dummy radar, particle system manager and audio manager.
class GameEngine : public ::GameEngine
{
public:
	virtual void serviceWindowsOS() override {}

protected:
	virtual LocalFileSystem *createLocalFileSystem() override;
	virtual ArchiveFileSystem *createArchiveFileSystem() override;
	virtual ::GameLogic *createGameLogic() override;
	virtual ::GameClient *createGameClient() override;
	virtual ModuleFactory *createModuleFactory() override;
	virtual ThingFactory *createThingFactory() override;
	virtual FunctionLexicon *createFunctionLexicon() override;
	virtual Radar *createRadar(Bool dummy) override;
	virtual WebBrowser *createWebBrowser() override;
	virtual ParticleSystemManager* createParticleSystemManager(Bool dummy) override;
	virtual AudioManager *createAudioManager(Bool dummy) override;
};

} // namespace headless
