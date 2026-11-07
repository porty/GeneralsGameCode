#pragma once
// The headless device layer: what a native process supplies in place of the
// W3D, Win32 and Miles devices and of WinMain, so the production GameEngine
// (every z_gameengine unit) runs without a renderer, input or audio device.
// Each class implements an existing engine interface with the behaviour the
// engine's own dummies (AudioManagerDummy, RadarDummy, GameWindowManagerDummy,
// ...) have: nothing is drawn, heard or read from a device. It holds no
// engine-internal stand-ins: those owners are linked from the engine library.
#include "Common/FunctionLexicon.h"
#include "Common/GameEngine.h"
#include "Common/ModuleFactory.h"
#include "GameClient/GameClient.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/TerrainLogic.h"

class WorldHeightMap;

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
#if RTS_ZEROHOUR
	virtual void notifyTerrainObjectMoved(Object *obj) override {}
#endif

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
#if RTS_ZEROHOUR
	virtual SnowManager *createSnowManager() override;
#endif
	virtual void setFrameRate(Real msecsPerFrame) override {}
};

// The terrain logic of a headless process (W3DTerrainLogic's role): the map's
// logical data (size, boundaries, objects, sides, triggers) from the engine's
// WorldHeightMap, and the ground height, cliff and line-of-sight queries over the
// logic height map the terrain visual loaded (TheTerrainVisual->getLogicHeightMap(),
// as W3D's height map render object answers them). The queries repeat the
// render object's arithmetic (BaseHeightMap.cpp) without the render object.
class TerrainLogic : public ::TerrainLogic
{
public:
	TerrainLogic();
	virtual ~TerrainLogic() override;

	virtual void init() override;
	virtual void reset() override;

	virtual Bool loadMap( AsciiString filename, Bool query ) override;
	// W3DTerrainLogic::newMap: the bridges first (W3DBridgeBuffer::loadBridges adds
	// each to the logic, as GenericBridge objects), then the engine's newMap.
	virtual void newMap( Bool saveGame ) override;

	virtual Real getGroundHeight( Real x, Real y, Coord3D* normal = nullptr ) const override;
	virtual Real getLayerHeight( Real x, Real y, PathfindLayerEnum layer, Coord3D* normal = nullptr, Bool clip = true ) const override;
	virtual Bool isCliffCell( Real x, Real y ) const override;
	virtual void getExtent( Region3D *extent ) const override;
	virtual void getMaximumPathfindExtent( Region3D *extent ) const override;
	virtual void getExtentIncludingBorder( Region3D *extent ) const override;
	virtual Bool isClearLineOfSight( const Coord3D& pos, const Coord3D& posOther ) const override;

protected:
	virtual void crc( Xfer *xfer ) override;
	virtual void xfer( Xfer *xfer ) override;
	virtual void loadPostProcess() override;

	Real m_mapMinZ;	///< Minimum terrain z value.
	Real m_mapMaxZ;	///< Maximum terrain z value.
	Int m_borderSize;	///< the map's border, from its logical data
};

// The module factory of a headless process (W3DModuleFactory's role): the
// engine's modules and a null draw module under each W3D draw module name
// (HeadlessDrawModules.cpp).
class ModuleFactory : public ::ModuleFactory
{
public:
	virtual void init() override;
};

// The function lexicon of a headless process (W3DFunctionLexicon's role): the
// engine's tables and W3DFunctionLexicon's device table names without functions,
// so the name key IDs match the Windows client (HeadlessFunctionLexicon.cpp).
class FunctionLexicon : public ::FunctionLexicon
{
public:
	virtual void init() override;
};

// The game logic of a headless process (W3DGameLogic's role): the headless
// terrain logic; everything else is the engine's.
class GameLogic : public ::GameLogic
{
protected:
	virtual ::TerrainLogic *createTerrainLogic() override;
};

// The logic height map of the terrain visual of the last loaded map, or null.
WorldHeightMap *logicHeightMap();

// The game engine of a headless process (Win32GameEngine's role): the Std
// local file system, BIG archives, the device-independent logic, the headless
// client, the engine's module factory and thing factory (with null W3D draw
// modules), the function lexicon with the W3D table names (no device GUI
// callbacks), no web browser, and the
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
	virtual ::ModuleFactory *createModuleFactory() override;
	virtual ThingFactory *createThingFactory() override;
	virtual ::FunctionLexicon *createFunctionLexicon() override;
	virtual Radar *createRadar(Bool dummy) override;
	virtual WebBrowser *createWebBrowser() override;
	virtual ParticleSystemManager* createParticleSystemManager(Bool dummy) override;
	virtual AudioManager *createAudioManager(Bool dummy) override;
};

} // namespace headless
