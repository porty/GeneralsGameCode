// The headless device layer (HeadlessGameEngine.h): the game engine and game
// client factories, and the display, terrain visual, keyboard and in-game UI
// without a device.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "HeadlessDevice/HeadlessGameEngine.h"
#include "HeadlessDevice/HeadlessW3D.h"

#include "Common/AudioManagerDummy.h"
#include "Common/BIGFileSystem.h"
#include "Common/FunctionLexicon.h"
#include "Common/GameState.h"
#include "Common/ModuleFactory.h"
#include "Common/Radar.h"
#include "Common/TerrainTypes.h"
#include "Common/ThingFactory.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Keyboard.h"
#include "GameClient/Mouse.h"
#include "GameClient/ParticleSys.h"
#if RTS_ZEROHOUR
#include "GameClient/Snow.h"
#endif
#include "GameClient/TerrainVisual.h"
#include "GameClient/VideoPlayer.h"
#include "GameClient/Water.h"
#include "GameClient/View.h"
#include "Common/MapReaderWriterInfo.h"
#include "Common/WorldHeightMap.h"
#include "GameLogic/GameLogic.h"
#include "StdDevice/Common/StdLocalFileSystem.h"

namespace headless {

namespace {

// Display without a device: the engine's Display keeps the views, size and
// movie state; every draw and asset call does nothing.
class NullDisplay : public Display
{
public:
	// W3DDisplay::init creates the W3D file factory and asset manager, -headless
	// too; here they serve the headless W3DModelDraw's model bones (HeadlessW3D.h).
	virtual void init() override { Display::init(); w3d::init(); }
	virtual ~NullDisplay() override { w3d::shutdown(); }
	virtual void doSmartAssetPurgeAndPreload(const char* usageFileName) override {}
#if defined(RTS_DEBUG)
	virtual void dumpAssetUsage(const char* mapname) override {}
#endif
	virtual VideoBuffer* createVideoBuffer() override { return nullptr; }
	virtual void setClipRegion( IRegion2D *region ) override {}
	virtual Bool isClippingEnabled() override { return FALSE; }
	virtual void enableClipping( Bool onoff ) override {}
	virtual void setTimeOfDay( TimeOfDay tod ) override {}
	virtual void createLightPulse( const Coord3D *pos, const RGBColor *color, Real innerRadius, Real attenuationWidth,
		UnsignedInt increaseFrameTime, UnsignedInt decayFrameTime ) override {}
	virtual void drawLine( Int startX, Int startY, Int endX, Int endY, Real lineWidth, UnsignedInt lineColor ) override {}
	virtual void drawLine( Int startX, Int startY, Int endX, Int endY, Real lineWidth, UnsignedInt lineColor1, UnsignedInt lineColor2 ) override {}
	virtual void drawOpenRect( Int startX, Int startY, Int width, Int height, Real lineWidth, UnsignedInt lineColor ) override {}
	virtual void drawFillRect( Int startX, Int startY, Int width, Int height, UnsignedInt color ) override {}
	virtual void drawRectClock(Int startX, Int startY, Int width, Int height, Int percent, UnsignedInt color) override {}
	virtual void drawRemainingRectClock(Int startX, Int startY, Int width, Int height, Int percent, UnsignedInt color) override {}
	virtual void drawImage( const Image *image, Int startX, Int startY, Int endX, Int endY, Color color, DrawImageMode mode ) override {}
	virtual void drawScaledVideoBuffer( VideoBuffer *buffer, VideoStreamInterface *stream ) override {}
	virtual void drawVideoBuffer( VideoBuffer *buffer, Int startX, Int startY, Int endX, Int endY ) override {}
	virtual void setShroudLevel(Int x, Int y, CellShroudStatus setting ) override {}
	virtual void clearShroud() override {}
	virtual void setBorderShroudLevel(UnsignedByte level) override {}
#if defined(RTS_DEBUG)
	virtual void dumpModelAssets(const char *path) override {}
#endif
	virtual void preloadModelAssets( AsciiString model ) override {}
	virtual void preloadTextureAssets( AsciiString texture ) override {}
	virtual void takeScreenShot(ScreenshotFormat format, Int jpegQuality) override {}
	virtual void toggleMovieCapture() override {}
	virtual void toggleLetterBox() override {}
	virtual void enableLetterBox(Bool enable) override {}
	virtual Real getAverageFPS() override { return 0.0f; }
	virtual Real getLow1PercentFPS() override { return 0.0f; }
	virtual Real getCurrentFPS() override { return 0.0f; }
	virtual Int getLastFrameDrawCalls() override { return 0; }
};

// Terrain visual without a height map renderer: the engine's TerrainVisual
// keeps the map name and, as W3DTerrainVisual does, the logic height map (the
// whole map, read again in full: heights, blend tiles and cliff flags, the
// global lighting); water, bibs, props and the terrain are not visualised.
class NullTerrainVisual : public TerrainVisual
{
public:
	virtual ~NullTerrainVisual() override
	{
		REF_PTR_RELEASE( m_logicHeightMap );
		// The water renderer W3DTerrainVisual owns deletes the transparency
		// settings the water INI created (W3DWater.cpp); there is none headless.
		deleteInstance((WaterTransparencySetting*)TheWaterTransparency.getNonOverloadedPointer());
		TheWaterTransparency = nullptr;
	}
	virtual Bool load( AsciiString filename ) override
	{
		if( TerrainVisual::load( filename ) == FALSE )
			return FALSE;
		CachedFileInputStream fileStrm;
		if( !fileStrm.open(filename) )
			return FALSE;
		ChunkInputStream *pStrm = &fileStrm;
		REF_PTR_RELEASE( m_logicHeightMap );
		m_logicHeightMap = NEW WorldHeightMap(pStrm);
		return TRUE;
	}
	virtual WorldHeightMap* getLogicHeightMap() override { return m_logicHeightMap; }
	virtual WorldHeightMap* getClientHeightMap() override { return nullptr; }
	virtual void getTerrainColorAt( Real x, Real y, RGBColor *pColor ) override { pColor->red = pColor->green = pColor->blue = 0.0f; }
	// As W3DTerrainVisual: the terrain type of the logic height map's tile under
	// the point. BuildAssistant::isLocationLegalToBuild refuses construction on a
	// type with RestrictConstruction (the retail INI has none).
	virtual TerrainType *getTerrainTile( Real x, Real y ) override
	{
		if( m_logicHeightMap == nullptr )
			return nullptr;
		return TheTerrainTypes->findTerrain( m_logicHeightMap->getTerrainNameAt( x, y ) );
	}
	virtual void enableWaterGrid( Bool enable ) override { m_waterGridEnabled = enable; }
	virtual void setWaterGridHeightClamps( const WaterHandle *waterTable, Real minZ, Real maxZ ) override {}
	virtual void setWaterAttenuationFactors( const WaterHandle *waterTable, Real a, Real b, Real c, Real range ) override {}
	virtual void setWaterTransform( const WaterHandle *waterTable, Real angle, Real x, Real y, Real z ) override {}
	virtual void setWaterTransform( const Matrix3D *transform ) override {}
	virtual void getWaterTransform( const WaterHandle *waterTable, Matrix3D *transform ) override {}
	virtual void setWaterGridResolution( const WaterHandle *waterTable, Real gridCellsX, Real gridCellsY, Real cellSize ) override
	{ m_waterCellsX = (Int)gridCellsX; m_waterCellsY = (Int)gridCellsY; }
	virtual void getWaterGridResolution( const WaterHandle *waterTable, Real *gridCellsX, Real *gridCellsY, Real *cellSize ) override
	{ *gridCellsX = *gridCellsY = *cellSize = 0.0f; }
	virtual void changeWaterHeight( Real x, Real y, Real delta ) override {}
	virtual void addWaterVelocity( Real worldX, Real worldY, Real velocity, Real preferredHeight ) override {}
	virtual Bool getWaterGridHeight( Real worldX, Real worldY, Real *height) override { return FALSE; }
	virtual void setTerrainTracksDetail() override {}
	virtual void setShoreLineDetail() override {}
	virtual void addFactionBib(Object *factionBuilding, Bool highlight, Real extra) override {}
	virtual void removeFactionBib(Object *factionBuilding) override {}
	virtual void addFactionBibDrawable(Drawable *factionBuilding, Bool highlight, Real extra) override {}
	virtual void removeFactionBibDrawable(Drawable *factionBuilding) override {}
	virtual void removeAllBibs() override {}
	virtual void removeBibHighlighting() override {}
	virtual void removeTreesAndPropsForConstruction( const Coord3D* pos, const GeometryInfo& geom, Real angle ) override {}
	virtual void addProp(const ThingTemplate *tt, const Coord3D *pos, Real angle) override {}
	// As W3DTerrainVisual: the logic height map is the one the terrain logic
	// reads ground heights from (TerrainLogic::flattenTerrain under a new
	// structure, createCraterInTerrain), so these change the simulation. A
	// height is only ever lowered; the grid position is without the border.
	virtual void setRawMapHeight(const ICoord2D *gridPos, Int height) override
	{
		if( m_logicHeightMap )
		{
			Int x = gridPos->x + m_logicHeightMap->getBorderSizeInline();
			Int y = gridPos->y + m_logicHeightMap->getBorderSizeInline();
			if( m_logicHeightMap->getHeight( x, y ) > height )
				m_logicHeightMap->setRawHeight( x, y, height );
		}
	}
	virtual Int getRawMapHeight(const ICoord2D *gridPos) override
	{
		if( m_logicHeightMap )
		{
			Int x = gridPos->x + m_logicHeightMap->getBorderSizeInline();
			Int y = gridPos->y + m_logicHeightMap->getBorderSizeInline();
			return m_logicHeightMap->getHeight( x, y );
		}
		return 0;
	}
	virtual void replaceSkyboxTextures(const AsciiString *oldTexName[NumSkyboxTextures], const AsciiString *newTexName[NumSkyboxTextures]) override {}
#ifdef DO_SEISMIC_SIMULATIONS
	virtual void updateSeismicSimulations() override {}
	virtual void addSeismicSimulation( const SeismicSimulationNode& sim ) override {}
#endif

	// The save game's block in W3DTerrainVisual's layout (batch 46), version 2:
	// the base class's, the water grid flag, then the logic height map's
	// heights, which the logic reads (structures flatten the ground under
	// them): a loaded game continues on the saved ground. A W3D build loads
	// the block as its own (a water grid, which nothing here animates, as at
	// rest); a Windows -headless build skips it (it registers no terrain
	// block). Loading a W3D save's version 3 skips its trees and props.
	virtual void xfer( Xfer *xfer ) override
	{
		XferVersion version = 2;
		xfer->xferVersion( &version, 3 );
		TerrainVisual::xfer( xfer );
		Bool gridEnabled = m_waterGridEnabled;
		xfer->xferBool( &gridEnabled );
		if( gridEnabled )
			xferWaterGrid( xfer );
		if( version >= 2 )
		{
			Int len = m_logicHeightMap ? m_logicHeightMap->getXExtent() * m_logicHeightMap->getYExtent() : 0;
			Int xferLen = len;
			xfer->xferInt( &xferLen );
			if( xferLen != len || len == 0 )
			{
				DEBUG_CRASH(( "NullTerrainVisual::xfer - height map size %d, not %d", xferLen, len ));
				throw SC_INVALID_DATA;
			}
			xfer->xferUser( m_logicHeightMap->getDataPtr(), len );
		}
		if( version >= 3 )
			skipTreesAndProps( xfer );
	}

private:
	// WaterRenderObjClass::xfer: version 1, the grid's cells, then for each of
	// its (cells + 1 + 2)^2 points the height, the velocity, the status and the
	// preferred height (W3DWater.cpp); written at rest (WaterRenderObjClass::reset).
	void xferWaterGrid( Xfer *xfer )
	{
		XferVersion version = 1;
		xfer->xferVersion( &version, 1 );
		Int cellsX = m_waterCellsX, cellsY = m_waterCellsY;
		xfer->xferInt( &cellsX );
		xfer->xferInt( &cellsY );
		if( cellsX < 0 || cellsY < 0 || cellsX > 4096 || cellsY > 4096 )
			throw SC_INVALID_DATA;
		const Int points = ( cellsX + 1 + 2 ) * ( cellsY + 1 + 2 );
		for( Int i = 0; i < points; ++i )
		{
			Real height = 0.0f, velocity = 0.0f;
			UnsignedByte status = 0, preferredHeight = 0;	// AT_REST
			xfer->xferReal( &height );
			xfer->xferReal( &velocity );
			xfer->xferUnsignedByte( &status );
			xfer->xferUnsignedByte( &preferredHeight );
		}
	}
	// BaseHeightMapRenderObjClass::xfer (load only): version 1, W3DTreeBuffer's
	// (version, count, per tree its model and texture names, 60 bytes, the
	// matrix as Xfer::xferMatrix3D writes it, with its own version byte, and 4
	// bytes), W3DPropBuffer's (version only). Batch 51c: the matrix's version
	// byte was missed (112 bytes a tree), so no save the W3D client made on a
	// map with trees loaded here.
	static void skipTreesAndProps( Xfer *xfer )
	{
		XferVersion version = 1;
		xfer->xferVersion( &version, 1 );
		xfer->xferVersion( &version, 2 );
		Int trees = 0;
		xfer->xferInt( &trees );
		if( trees < 0 )
			throw SC_INVALID_DATA;
		for( Int i = 0; i < trees; ++i )
		{
			AsciiString model, texture;
			xfer->xferAsciiString( &model );
			xfer->xferAsciiString( &texture );
			// location, scale, sin, cos, drawable ID, angular velocity and
			// acceleration, topple direction, state, accumulation, options
			// (4 * 15 bytes), the matrix, the sink frames (4 bytes, an
			// UnsignedInt in version 1, a Real in 2)
			UnsignedByte fixed[ 60 ], sink[ 4 ];
			Matrix3D matrix( true );
			xfer->xferUser( fixed, sizeof( fixed ) );
			xfer->xferMatrix3D( &matrix );
			xfer->xferUser( sink, sizeof( sink ) );
		}
		xfer->xferVersion( &version, 1 );
	}

	WorldHeightMap *m_logicHeightMap = nullptr;
	Bool m_waterGridEnabled = FALSE;
	Int m_waterCellsX = 128, m_waterCellsY = 128;	// WATER_MESH_X_VERTICES, WATER_MESH_Y_VERTICES (W3DWater.cpp)
};

#if RTS_ZEROHOUR
// The engine's snow settings without drawing (Zero Hour only).
class NullSnowManager : public SnowManager
{
public:
	virtual void update() override {}
};
#endif

// Keyboard without a device: no key is ever pressed.
class NullKeyboard : public Keyboard
{
public:
	virtual Bool getCapsState() override { return FALSE; }

protected:
	virtual void getKey( KeyboardIO *key ) override
	{
		key->key = KEY_NONE;
		key->status = KeyboardIO::STATUS_UNUSED;
		key->state = 0;
	}
};

// The engine's in-game UI without drawing; its views are the engine's ViewDummy.
class NullInGameUI : public InGameUI
{
public:
	virtual void draw() override {}
	virtual View *createView(bool dummy) override { return NEW ViewDummy; }
};

} // namespace

Drawable *GameClient::friend_createDrawable( const ThingTemplate *thing, DrawableStatusBits statusBits )
{
	// As W3DGameClient: the engine's Drawable (its draw modules are whatever the
	// module factory registered; the headless engine registers no W3D draw module).
	if( thing == nullptr )
		return nullptr;
	return newInstance(Drawable)( thing, statusBits );
}

Display *GameClient::createGameDisplay() { return NEW NullDisplay; }
InGameUI *GameClient::createInGameUI() { return NEW NullInGameUI; }
GameWindowManager *GameClient::createWindowManager() { return NEW GameWindowManagerDummy; }
FontLibrary *GameClient::createFontLibrary() { return NEW FontLibraryDummy; }
DisplayStringManager *GameClient::createDisplayStringManager() { return NEW DisplayStringManagerDummy; }
VideoPlayerInterface *GameClient::createVideoPlayer() { return NEW NullVideoPlayer; }
TerrainVisual *GameClient::createTerrainVisual() { return NEW NullTerrainVisual; }
Keyboard *GameClient::createKeyboard() { return NEW NullKeyboard; }
Mouse *GameClient::createMouse() { return NEW MouseDummy; }
#if RTS_ZEROHOUR
SnowManager *GameClient::createSnowManager() { return NEW NullSnowManager; }
#endif

LocalFileSystem *GameEngine::createLocalFileSystem() { return NEW StdLocalFileSystem; }
ArchiveFileSystem *GameEngine::createArchiveFileSystem() { return NEW BIGFileSystem; }
::GameLogic *GameEngine::createGameLogic() { return NEW GameLogic; }
::GameClient *GameEngine::createGameClient() { return NEW GameClient; }
::ModuleFactory *GameEngine::createModuleFactory() { return NEW ModuleFactory; }
ThingFactory *GameEngine::createThingFactory() { return NEW ThingFactory; }
::FunctionLexicon *GameEngine::createFunctionLexicon() { return NEW headless::FunctionLexicon; }
Radar *GameEngine::createRadar(Bool dummy) { return NEW RadarDummy; }
ParticleSystemManager* GameEngine::createParticleSystemManager(Bool dummy) { return NEW ParticleSystemManagerDummy; }
AudioManager *GameEngine::createAudioManager(Bool dummy) { return NEW AudioManagerDummy; }

} // namespace headless

// WinMain.cpp's factory, which GameMain calls: the headless engine.
GameEngine *CreateGameEngine()
{
	return NEW headless::GameEngine;
}
