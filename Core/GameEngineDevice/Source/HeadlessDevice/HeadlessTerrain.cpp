// The headless device layer's terrain: the W3D half of WorldHeightMap (its
// destructor and lighting chunk; the engine has the map data half since batch
// 12, Common/WorldHeightMapData.cpp), the terrain logic of a process without a
// renderer (W3DTerrainLogic's role), and the headless game logic that creates it.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "HeadlessDevice/HeadlessGameEngine.h"
#include "HeadlessDevice/HeadlessW3D.h"

#include "Common/DataChunk.h"
#include "Common/GlobalData.h"
#include "Common/MapObject.h"
#include "Common/MapReaderWriterInfo.h"
#include "Common/TileData.h"
#include "Common/WorldHeightMap.h"
#include "Common/Xfer.h"
#include "GameClient/GameClient.h"
#include "GameClient/MapUtil.h"
#include "GameClient/TerrainRoads.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "WWMath/vector3.h"

// ------------------------------------------------------------------------------------------------
// WorldHeightMap, the W3D device's half (W3DDevice/GameClient/WorldHeightMap.cpp)
// ------------------------------------------------------------------------------------------------

// As the device's destructor. The terrain textures are only created by the W3D
// device's getTerrainTexture/getFlatTexture, which do not exist here, so they
// are always null.
WorldHeightMap::~WorldHeightMap()
{
	delete[](m_data);
	m_data = nullptr;
	delete[](m_tileNdxes);
	m_tileNdxes = nullptr;
	delete[](m_blendTileNdxes);
	m_blendTileNdxes = nullptr;
	delete[](m_extraBlendTileNdxes);
	m_extraBlendTileNdxes = nullptr;
	delete[](m_cliffInfoNdxes);
	m_cliffInfoNdxes = nullptr;
	delete[](m_cellFlipState);
	m_cellFlipState = nullptr;
	delete[](m_seismicUpdateFlag);
	m_seismicUpdateFlag = nullptr;
	delete[](m_seismicZVelocities);
	m_seismicZVelocities = nullptr;
	delete[](m_cellCliffState);
	m_cellCliffState = nullptr;

	int i;
	for (i=0; i<NUM_SOURCE_TILES; i++) {
		REF_PTR_RELEASE(m_sourceTiles[i]);
		REF_PTR_RELEASE(m_edgeTiles[i]);
	}
	for (i=0; i<NUM_ALPHA_TILES; i++) {
		REF_PTR_RELEASE(m_alphaTiles[i]);
	}
	DEBUG_ASSERTCRASH(m_terrainTex == nullptr && m_alphaTerrainTex == nullptr && m_alphaEdgeTex == nullptr,
		("headless WorldHeightMap has terrain textures"));
}

// As the device's lighting chunk: the global terrain and object lights per time
// of day, then the shadow color, which only the W3D shadow manager uses (there
// is none headless). Reads the same fields in the same order.
Bool WorldHeightMap::ParseLightingDataChunk(DataChunkInput &file, DataChunkInfo *info, void *userData)
{
	Int timeOfDay = file.readInt();
	if (timeOfDay < TIME_OF_DAY_INVALID || timeOfDay >= TIME_OF_DAY_COUNT)
		timeOfDay = TIME_OF_DAY_INVALID; // an index into the lighting (batch 50); none of them to GlobalData::setTimeOfDay either way
	TheWritableGlobalData->m_timeOfDay = (TimeOfDay)timeOfDay;
	GlobalData::TerrainLighting initLightValues = { { 0,0,0},{0,0,0},{0,0,-1.0f}};
	for (Int i=0; i<4; i++) {
		for (Int j=0; j<MAX_GLOBAL_LIGHTS; j++) {
			TheWritableGlobalData->m_terrainObjectsLighting[i+TIME_OF_DAY_FIRST][j] = initLightValues;
			TheWritableGlobalData->m_terrainLighting[i+TIME_OF_DAY_FIRST][j] = initLightValues;
		}
	}
	auto readLight = [&file](GlobalData::TerrainLighting &light) {
		light.ambient.red = file.readReal();
		light.ambient.green = file.readReal();
		light.ambient.blue = file.readReal();
		light.diffuse.red = file.readReal();
		light.diffuse.green = file.readReal();
		light.diffuse.blue = file.readReal();
		light.lightPos.x = file.readReal();
		light.lightPos.y = file.readReal();
		light.lightPos.z = file.readReal();
	};
	for (Int i=0; i<4; i++) {
		readLight(TheWritableGlobalData->m_terrainLighting[i+TIME_OF_DAY_FIRST][0]);
		readLight(TheWritableGlobalData->m_terrainObjectsLighting[i+TIME_OF_DAY_FIRST][0]);
		if (info->version >= K_LIGHTING_VERSION_2) {
			for (Int j=1; j<3; j++)
				readLight(TheWritableGlobalData->m_terrainObjectsLighting[i+TIME_OF_DAY_FIRST][j]);
		}
		if (info->version >= K_LIGHTING_VERSION_3) {
			for (Int j=1; j<3; j++)
				readLight(TheWritableGlobalData->m_terrainLighting[i+TIME_OF_DAY_FIRST][j]);
		}
	}
	if (!file.atEndOfChunk()) {
		/* UnsignedInt shadowColor = */ file.readInt();
	}
	DEBUG_ASSERTCRASH(file.atEndOfChunk(), ("Unexpected data left over."));
	return true;
}

namespace headless {

WorldHeightMap *logicHeightMap()
{
	return TheTerrainVisual ? TheTerrainVisual->getLogicHeightMap() : nullptr;
}

namespace {

void upNormal(Coord3D *normal)
{
	if (normal) {
		normal->x = 0.0f;
		normal->y = 0.0f;
		normal->z = 1.0f;
	}
}

// BaseHeightMapRenderObjClass::getClipHeight over the logic height map.
UnsignedByte clipHeight(WorldHeightMap *map, Int x, Int y)
{
	Int xextent = map->getXExtent() - 1;
	Int yextent = map->getYExtent() - 1;
	if (x < 0) x = 0; else if (x > xextent) x = xextent;
	if (y < 0) y = 0; else if (y > yextent) y = yextent;
	return map->getDataPtr()[x + y*map->getXExtent()];
}

// BaseHeightMapRenderObjClass::getHeightMapHeight: the height on the cell's
// triangles and the smoothed normal.
Real heightMapHeight(WorldHeightMap *logicHeightMap, Real x, Real y, Coord3D *normal)
{
	if (!logicHeightMap) {
		upNormal(normal);
		return 0;
	}
	float height;
	const Real MAP_XY_FACTOR_INV = 1.0f / MAP_XY_FACTOR;
	float xdiv = x * MAP_XY_FACTOR_INV;
	float ydiv = y * MAP_XY_FACTOR_INV;
#if RTS_ZEROHOUR && RETAIL_COMPATIBLE_CRC
	float ixf = fast_float_floor(xdiv);
	float iyf = fast_float_floor(ydiv);
#else
	float ixf = WWMath::Floorf(xdiv);
	float iyf = WWMath::Floorf(ydiv);
#endif
	float fx = xdiv - ixf;
	float fy = ydiv - iyf;
	Int ix = fast_float2long_round(ixf) + logicHeightMap->getBorderSizeInline();
	Int iy = fast_float2long_round(iyf) + logicHeightMap->getBorderSizeInline();
	Int xExtent = logicHeightMap->getXExtent();
	if (ix > (xExtent-3) || iy > (logicHeightMap->getYExtent()-3) || iy < 1 || ix < 1) {
		upNormal(normal);
		return clipHeight(logicHeightMap, ix, iy) * MAP_HEIGHT_SCALE;
	}
	const UnsignedByte* data = logicHeightMap->getDataPtr();
	int idx = ix + iy*xExtent;
	float p0 = data[idx];
	float p2 = data[idx + xExtent + 1];
	if (fy > fx) {
		float p3 = data[idx + xExtent];
		// As VC6 computes them (batch 44; BaseHeightMap.cpp's native shadow).
		height = (((1.0f-fy)*(p0-p3) + fx*(p2-p3)) + p3) * MAP_HEIGHT_SCALE;
	} else {
		float p1 = data[idx + 1];
		height = ((fy*(p2-p1) + (1.0f-fx)*(p0-p1)) + p1) * MAP_HEIGHT_SCALE;
	}
	if (normal) {
		int idx4 = ix + (iy-1)*xExtent;
		int idx0 = ix + iy*xExtent;
		int idx3 = ix + iy*xExtent+xExtent;
		int idx9 = ix + (iy+2)*xExtent;
		UnsignedByte d0, d1, d2, d3, d4, d5, d6, d7, d8, d9, d10, d11;
		d0 = data[idx0];
		d1 = data[idx0+1];
		d2 = data[idx3+1];
		d3 = data[idx3];
		d4 = data[idx4];
		d5 = data[idx4+1];
		d6 = data[idx0+2];
		d7 = data[idx3+2];
		d8 = data[idx9+1];
		d9 = data[idx9];
		d10 = data[idx3-1];
		d11 = data[idx0-1];
		(void)d10;
		Real deltaZ_X0 = d1-d11;
		Real deltaZ_X1 = d6-d0;
		Real deltaZ_X2 = d7-d3;
		Real deltaZ_X3 = d6-d0;
		Real deltaZ_Y0 = d3-d4;
		Real deltaZ_Y1 = d2-d5;
		Real deltaZ_Y2 = d8-d1;
		Real deltaZ_Y3 = d9-d0;
		Real deltaZ_X_Left = deltaZ_X0*(1.0f-fx) + fx*deltaZ_X3;
		Real deltaZ_X_Right = deltaZ_X1*(1.0f-fx) + fx*deltaZ_X2;
		Real deltaZ_X = deltaZ_X_Left*(1.0f-fy) + fy*deltaZ_X_Right;
		Real deltaZ_Y_Left = deltaZ_Y0*(1.0f-fx) + fx*deltaZ_Y3;
		Real deltaZ_Y_Right = deltaZ_Y1*(1.0f-fx) + fx*deltaZ_Y2;
		Real deltaZ_Y = deltaZ_Y_Left*(1.0f-fy) + fy*deltaZ_Y_Right;
		Vector3 l2r, n2f, normalAtTexel;
		l2r.Set(2*MAP_XY_FACTOR/MAP_HEIGHT_SCALE, 0, deltaZ_X);
		n2f.Set(0, 2*MAP_XY_FACTOR/MAP_HEIGHT_SCALE, deltaZ_Y);
		// The cross product as VC6 folds it (the signs of zero).
		normalAtTexel.Set(deltaZ_X * -l2r.X, deltaZ_Y * -n2f.Y, l2r.X * n2f.Y);
		normalAtTexel.Normalize();
		normal->x = normalAtTexel.X;
		normal->y = normalAtTexel.Y;
		normal->z = normalAtTexel.Z;
	}
	return height;
}

// The highest height sample (BaseHeightMapRenderObjClass's m_maxHeight).
Real maxHeight(WorldHeightMap *map)
{
	Int maxHt = 0;
	const UnsignedByte *data = map->getDataPtr();
	for (Int i = 0; i < map->getXExtent() * map->getYExtent(); ++i)
		if (maxHt < data[i]) maxHt = data[i];
	return maxHt * MAP_HEIGHT_SCALE;
}

} // namespace

namespace {

// W3DBridgeBuffer.cpp's constants.
const Real BRIDGE_FLOAT_AMT = 0.25f;
const Int MAX_BRIDGES = 200;

// W3DBridge's logic part: load() finds the bridge template and its model and
// measures the left section's extent across the bridge (its mesh vertices in the
// model's base pose); getBridgeInfo() turns that into the logic's BridgeInfo.
// The drawing data (textures, the other sections' extents) is not kept.
struct HeadlessBridge
{
	Vector3 m_start;
	Vector3 m_end;
	AsciiString m_templateName;
	Real m_scale = 0;
	Real m_minY = 0;
	Real m_maxY = 0;

	Bool load()
	{
		TerrainRoadType *bridge = TheTerrainRoads->findBridge(m_templateName);
		if (!bridge)
			return false;
		m_scale = bridge->getBridgeScale();
		char modelName[_MAX_PATH];
		strlcpy(modelName, bridge->getBridgeModel().str(), ARRAY_SIZE(modelName));
		char leftName[_MAX_PATH];
		strcpy(leftName, modelName);
		strlcat(leftName, ".BRIDGE_LEFT", ARRAY_SIZE(leftName));
		std::string left = leftName;
		Matrix3D leftMtx(true);

		std::unique_ptr<w3d::Model> pObj = w3d::Model::create(modelName, 1.0f);
		if (!pObj)
			return false;
		// The prefix grows with each match, as strlen(left) is taken per sub-object.
		w3d::matchSubObjectPrefix(*pObj, left, leftMtx);
		const std::vector<Vector3> *pVert = w3d::meshVertices(left.c_str());
		if (pVert == nullptr)
			return false;
		m_minY = FLT_MAX;
		m_maxY = -FLT_MAX;
		for (const Vector3 &v : *pVert)
		{
			Vector3 vert;
			Matrix3D::Transform_Vector(leftMtx, v, &vert);
			if (m_minY > vert.Y) m_minY = vert.Y;
			if (vert.Y > m_maxY) m_maxY = vert.Y;
		}
		return true;
	}

	void getBridgeInfo(BridgeInfo *pInfo) const
	{
		pInfo->from.x = m_start.X;
		pInfo->from.y = m_start.Y;
		pInfo->from.z = m_start.Z;
		pInfo->to.x = m_end.X;
		pInfo->to.y = m_end.Y;
		pInfo->to.z = m_end.Z;
		pInfo->bridgeWidth = (m_maxY - m_minY) *m_scale;

		Vector3 vec = m_end-m_start;
		Vector3 vecNormal(-vec.Y, vec.X, 0);
		vecNormal.Normalize();

		pInfo->fromLeft.x = m_start.X + vecNormal.X * m_maxY * m_scale;
		pInfo->fromLeft.y = m_start.Y + vecNormal.Y * m_maxY * m_scale;
		pInfo->fromLeft.z = m_start.Z + vecNormal.Z * m_maxY * m_scale;

		pInfo->fromRight.x = m_start.X + vecNormal.X * m_minY * m_scale;
		pInfo->fromRight.y = m_start.Y + vecNormal.Y * m_minY * m_scale;
		pInfo->fromRight.z = m_start.Z + vecNormal.Z * m_minY * m_scale;

		pInfo->toLeft.x = m_end.X + vecNormal.X * m_maxY * m_scale;
		pInfo->toLeft.y = m_end.Y + vecNormal.Y * m_maxY * m_scale;
		pInfo->toLeft.z = m_end.Z + vecNormal.Z * m_maxY * m_scale;

		pInfo->toRight.x = m_end.X + vecNormal.X * m_minY * m_scale;
		pInfo->toRight.y = m_end.Y + vecNormal.Y * m_minY * m_scale;
		pInfo->toRight.z = m_end.Z + vecNormal.Z * m_minY * m_scale;
	}
};

} // namespace

void TerrainLogic::newMap( Bool saveGame )
{
	// W3DBridgeBuffer::loadBridges (through BaseHeightMapRenderObjClass::
	// loadRoadsAndBridges, which goes on without a device as under -headless).
	Int numBridges = 0;
	for (MapObject *pMapObj = MapObject::getFirstMapObject(); pMapObj; pMapObj = pMapObj->getNext())
	{
		if (pMapObj->getFlag(FLAG_BRIDGE_POINT1))
		{
			MapObject *pMapObj2 = pMapObj->getNext();
			if (pMapObj2 == nullptr)
				break;
			if (!pMapObj2->getFlag(FLAG_BRIDGE_POINT2))
				continue;
			Vector3 from, to;
			from.Set(pMapObj->getLocation()->x, pMapObj->getLocation()->y, 0);
			from.Z = heightMapHeight(logicHeightMap(), from.X, from.Y, nullptr) + BRIDGE_FLOAT_AMT;
			to.Set(pMapObj2->getLocation()->x, pMapObj2->getLocation()->y, 0);
			to.Z = heightMapHeight(logicHeightMap(), to.X, to.Y, nullptr) + BRIDGE_FLOAT_AMT;
			// W3DBridgeBuffer::addBridge.
			if (numBridges < MAX_BRIDGES)
			{
				HeadlessBridge bridge;
				bridge.m_start = from;
				bridge.m_end = to;
				bridge.m_templateName = pMapObj->getName();
				if (bridge.load())
				{
					BridgeInfo info;
					bridge.getBridgeInfo(&info);
					info.bridgeIndex = numBridges;
					addBridgeToLogic(&info, pMapObj->getProperties(), pMapObj->getName());
					numBridges++;
				}
			}
			pMapObj = pMapObj2;
		}
	}
	updateBridgeDamageStates();
	::TerrainLogic::newMap( saveGame );
}

TerrainLogic::TerrainLogic() : m_mapMinZ(0), m_mapMaxZ(1), m_borderSize(0)
{
}

TerrainLogic::~TerrainLogic()
{
}

void TerrainLogic::init()
{
	::TerrainLogic::init();
	m_mapDX = 0;
	m_mapDY = 0;
	m_mapMinZ = 0;
	m_mapMaxZ = 1;
	m_borderSize = 0;
}

void TerrainLogic::reset()
{
	::TerrainLogic::reset();
	m_mapDX = 0;
	m_mapDY = 0;
	m_mapMinZ = 0;
	m_mapMaxZ = 1;
	m_borderSize = 0;
	WorldHeightMap::freeListOfMapObjects();
}

// As W3DTerrainLogic::loadMap: the logical map data (objects, sides, triggers,
// world dict, heights for the extent), then the engine's TerrainLogic::loadMap
// (waypoints, the terrain visual) and the map's time of day.
Bool TerrainLogic::loadMap( AsciiString filename, Bool query )
{
	if(!TheMapCache)
		return FALSE;
	CachedFileInputStream fileStrm;
	if ( !fileStrm.open(filename) )
		return FALSE;
	ChunkInputStream *pStrm = &fileStrm;
	WorldHeightMap *terrainHeightMap = NEW WorldHeightMap(pStrm, true);
	if (terrainHeightMap == nullptr)
		return FALSE;
	m_mapDX = terrainHeightMap->getXExtent();
	m_mapDY = terrainHeightMap->getYExtent();
	m_borderSize = terrainHeightMap->getBorderSizeInline();
	m_boundaries = terrainHeightMap->getAllBoundaries();
	m_activeBoundary = 0;
	Int i, j, minHt, maxHt;
	minHt = terrainHeightMap->getMaxHeightValue();
	maxHt = 0;
	for (j=0; j<m_mapDY; j++) {
		for (i=0; i<m_mapDX; i++) {
			Short cur = terrainHeightMap->getHeight(i,j);
			if (cur<minHt) minHt = cur;
			if (maxHt<cur) maxHt = cur;
		}
	}
	m_mapMinZ = minHt * MAP_HEIGHT_SCALE;
	m_mapMaxZ = maxHt * MAP_HEIGHT_SCALE;
	REF_PTR_RELEASE(terrainHeightMap);

	if( ::TerrainLogic::loadMap( filename, query ) == false )
		return FALSE;

	if( TheWritableGlobalData->setTimeOfDay( TheGlobalData->m_timeOfDay ) )
		TheGameClient->setTimeOfDay( TheGlobalData->m_timeOfDay );
	return TRUE;
}

void TerrainLogic::getExtent( Region3D *extent ) const
{
	extent->lo.x = 0.0f;
	extent->lo.y = 0.0f;
	if (!m_boundaries.empty()) {
		extent->hi.x = m_boundaries[m_activeBoundary].x*MAP_XY_FACTOR;
		extent->hi.y = m_boundaries[m_activeBoundary].y*MAP_XY_FACTOR;
	} else {
		extent->hi.x = 0.0f;
		extent->hi.y = 0.0f;
	}
	extent->lo.z = m_mapMinZ;
	extent->hi.z = m_mapMaxZ;
}

void TerrainLogic::getMaximumPathfindExtent( Region3D *extent ) const
{
	extent->lo.x = 0.0f;
	extent->lo.y = 0.0f;
	extent->hi.x = 0.0f;
	extent->hi.y = 0.0f;
	for (size_t i=0; i<m_boundaries.size(); i++) {
		if (extent->hi.x < m_boundaries[i].x*MAP_XY_FACTOR)
			extent->hi.x = m_boundaries[i].x*MAP_XY_FACTOR;
		if (extent->hi.y < m_boundaries[i].y*MAP_XY_FACTOR)
			extent->hi.y = m_boundaries[i].y*MAP_XY_FACTOR;
	}
	extent->lo.z = m_mapMinZ;
	extent->hi.z = m_mapMaxZ;
}

// W3D reads the border from the render object's height map; the logical map's
// is the same map's.
void TerrainLogic::getExtentIncludingBorder( Region3D *extent ) const
{
	extent->lo.x = 0.0f;
	extent->lo.y = 0.0f;
	Real border = m_borderSize * MAP_XY_FACTOR;
	extent->lo.x -= border;
	extent->lo.y -= border;
	extent->hi.x = (m_mapDX * MAP_XY_FACTOR)-border;
	extent->hi.y = (m_mapDY * MAP_XY_FACTOR)-border;
}

// BaseHeightMapRenderObjClass::isClearLineOfSight (its Bresenham walk) over the
// logic height map.
Bool TerrainLogic::isClearLineOfSight( const Coord3D& pos, const Coord3D& posOther ) const
{
	WorldHeightMap *map = logicHeightMap();
	if (map == nullptr)
		return false;
	const Real MAP_XY_FACTOR_INV = 1.0f / MAP_XY_FACTOR;
	Int borderSize = map->getBorderSizeInline();
	Int start_x = REAL_TO_INT_FLOOR(pos.x * MAP_XY_FACTOR_INV) + borderSize;
	Int start_y = REAL_TO_INT_FLOOR(pos.y * MAP_XY_FACTOR_INV) + borderSize;
	Int end_x = REAL_TO_INT_FLOOR(posOther.x * MAP_XY_FACTOR_INV) + borderSize;
	Int end_y = REAL_TO_INT_FLOOR(posOther.y * MAP_XY_FACTOR_INV) + borderSize;
	Int delta_x = abs(end_x - start_x);
	Int delta_y = abs(end_y - start_y);
	Int x = start_x;
	Int y = start_y;
	Int xinc1, xinc2, yinc1, yinc2;
	if (end_x >= start_x) { xinc1 = 1; xinc2 = 1; } else { xinc1 = -1; xinc2 = -1; }
	if (end_y >= start_y) { yinc1 = 1; yinc2 = 1; } else { yinc1 = -1; yinc2 = -1; }
	Int den, num, numadd, numpixels;
	if (delta_x >= delta_y) {
		xinc1 = 0; yinc2 = 0; den = delta_x; num = delta_x / 2; numadd = delta_y; numpixels = delta_x;
	} else {
		xinc2 = 0; yinc1 = 0; den = delta_y; num = delta_y / 2; numadd = delta_x; numpixels = delta_y;
	}
	Real nsInv = 1.0f / numpixels;
	Real z = pos.z;
	Real dz = posOther.z - z;
	Real zinc = dz * nsInv;
	const Real terrainMaxHeight = maxHeight(map);
	Bool result = true;
	const UnsignedByte* data = map->getDataPtr();
	Int xExtent = map->getXExtent();
	Int yExtent = map->getYExtent();
	for (Int curpixel = 0; curpixel < numpixels; curpixel++) {
		if (x < 0 || y < 0 || x >= xExtent-1 || y >= yExtent-1)
			break;
		Int idx = x + y*xExtent;
		float height = data[idx];
		height = __max(height, data[idx + 1]);
		height = __max(height, data[idx + xExtent]);
		height = __max(height, data[idx + xExtent + 1]);
		height *= MAP_HEIGHT_SCALE;
		const Real LOS_FUDGE = 0.5f;
		if (height > z + LOS_FUDGE) {
			result = false;
			break;
		}
		if (z >= terrainMaxHeight && zinc > 0.0f)
			break;
		z += zinc;
		num += numadd;
		if (num >= den) {
			num -= den;
			x += xinc1;
			y += yinc1;
		}
		x += xinc2;
		y += yinc2;
	}
	return result;
}

Real TerrainLogic::getGroundHeight( Real x, Real y, Coord3D* normal ) const
{
	return heightMapHeight(logicHeightMap(), x, y, normal);
}

// As W3DTerrainLogic::getLayerHeight, with the headless ground height.
Real TerrainLogic::getLayerHeight( Real x, Real y, PathfindLayerEnum layer, Coord3D* normal, Bool clip ) const
{
	WorldHeightMap *map = logicHeightMap();
	if (!map) {
		upNormal(normal);
		return 0;
	}
	Real height = heightMapHeight(map, x, y, normal);
	if (layer != LAYER_GROUND) {
		Coord3D loc;
		loc.x = x;
		loc.y = y;
		loc.z = height;
		if (layer == LAYER_WALL) {
			if (!clip || TheAI->pathfinder()->isPointOnWall(&loc))
				return TheAI->pathfinder()->getWallHeight();
			return height;
		}
		Bridge* pBridge;
		if ((pBridge = findBridgeLayerAt(&loc, layer, clip)) != nullptr) {
			Real bridgeHeight = pBridge->getBridgeHeight(&loc, normal);
			if (bridgeHeight > height)
				return bridgeHeight;
		}
	}
	return height;
}

// BaseHeightMapRenderObjClass::isCliffCell over the logic height map.
Bool TerrainLogic::isCliffCell( Real x, Real y ) const
{
	WorldHeightMap *map = logicHeightMap();
	if (map == nullptr)
		return false;
	Int iX = x/MAP_XY_FACTOR;
	Int iY = y/MAP_XY_FACTOR;
	iX += map->getBorderSizeInline();
	iY += map->getBorderSizeInline();
	if (iX<0) iX = 0;
	if (iY<0) iY = 0;
	if (iX >= (map->getXExtent()-1)) iX = map->getXExtent()-2;
	if (iY >= (map->getYExtent()-1)) iY = map->getYExtent()-2;
	return map->getCliffState(iX, iY);
}

void TerrainLogic::crc( Xfer *xfer )
{
	::TerrainLogic::crc( xfer );
}

// W3DTerrainLogic's snapshot: version 1 around the engine's.
void TerrainLogic::xfer( Xfer *xfer )
{
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );
	::TerrainLogic::xfer( xfer );
}

void TerrainLogic::loadPostProcess()
{
	::TerrainLogic::loadPostProcess();
}

::TerrainLogic *GameLogic::createTerrainLogic()
{
	return NEW TerrainLogic;
}

} // namespace headless
