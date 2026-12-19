/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: NativeFileChecks.h ////////////////////////////////////////////////////////////////////////
// Native checks on what a map file says (batch 50), used by the engine's map
// readers through NativeShadow's patches. Players install maps from the
// internet and get them from other players: a map file may be cut short,
// damaged or made to do harm. Only what the Windows game could not play fails a
// check (batch 50b): a map it plays with one bad field in it, as World Builder
// and other tools leave them, gives the same game here. What fails a check throws
// ERROR_CORRUPT_FILE_FORMAT, as the engine's own checks do; the map list
// leaves such a map out, and a game on it is not started.
////////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/Errors.h"
#include "Common/MapReaderWriterInfo.h"
#include "Common/WorldHeightMap.h"
#include "GameNetwork/NetworkDefs.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <vector>

namespace rtsNative
{

// The largest map file (the maps' own limits give some 200 MB at most).
enum { MAX_MAP_FILE_BYTES = 256 * 1024 * 1024 };

inline void requireMapData(Bool ok)
{
	if (!ok)
		throw ERROR_CORRUPT_FILE_FORMAT;
}

// All of size bytes, or the file is cut short.
inline void readMapData(InputStream &stream, void *data, Int size)
{
	requireMapData(size >= 0 && stream.read(data, size) == size);
}

// A map's size with its border: WorldHeightMap::isValidTotalMapSize's answer,
// not called from the map list (MapUtil.cpp), which the tests of the real
// renderer link without the height map.
inline Bool isMapSize(Int width, Int height, Int borderSize)
{
	return width > 0 && width <= MAX_MAP_DIMENSION && height > 0 && height <= MAX_MAP_DIMENSION
		&& borderSize >= 0 && borderSize <= (width - 1) / 2 && borderSize <= (height - 1) / 2
		&& width * height <= MAX_MAP_AREA;
}

// A map's boundaries: its play areas' sizes, of which the logic takes the
// first from the start (some of the retail maps' others are 0 or less, which
// scripts cannot switch to; the partition makes one cell of such a first one).
// The pathfinder's cells are made for the largest width and height of all:
// four times as many as the largest map's take a gigabyte in a Windows game,
// which has two at most.
inline Bool areMapBoundaries(const std::vector<ICoord2D> &sizes)
{
	long long width = 0, height = 0;
	for (size_t i = 0; i < sizes.size(); ++i)
	{
		width = std::max<long long>(width, sizes[i].x);
		height = std::max<long long>(height, sizes[i].y);
	}
	return width * height <= 4LL * MAX_MAP_AREA;
}

// A texture class's tiles, compared as firstTile <= tile < firstTile + numTiles:
// a sum past the numbers' end wraps on Windows, and no tile is below it.
inline void fitTileNumbers(Int firstTile, Int &numTiles)
{
	const long long end = (long long)firstTile + numTiles;
	if (end > INT_MAX || end < INT_MIN)
		numTiles = 0;
}

// What MapCache.ini says of a map: its start positions (one array's elements
// are read by the number of players) and its area, which the map preview
// divides by. A start position may be anywhere, as in the map.
inline Bool isMapCacheEntry(Int numPlayers, const Region3D &extent)
{
	const Real width = extent.hi.x - extent.lo.x, height = extent.hi.y - extent.lo.y;
	const Real most = MAX_MAP_DIMENSION * MAP_XY_FACTOR;
	return numPlayers >= 1 && numPlayers <= MAX_SLOTS && width > 0.0f && width <= most && height > 0.0f && height <= most
		&& fabs(extent.lo.x) <= most && fabs(extent.lo.y) <= most;
}

// The map preview's places, made whole numbers of the window's: one far off the
// map or none at all is off the window.
inline void fitPreviewPlace(Coord3D &place)
{
	const Real most = 1.0e6f;
	place.x = place.x > -most && place.x < most ? place.x : most;
	place.y = place.y > -most && place.y < most ? place.y : most;
}

template<class Waypoints, class Places>
void fitPreviewPlaces(Waypoints &waypoints, Places &supplies, Places &techs)
{
	for (typename Waypoints::iterator w = waypoints.begin(); w != waypoints.end(); ++w)
		fitPreviewPlace(w->second);
	for (typename Places::iterator s = supplies.begin(); s != supplies.end(); ++s)
		fitPreviewPlace(*s);
	for (typename Places::iterator t = techs.begin(); t != techs.end(); ++t)
		fitPreviewPlace(*t);
}

} // namespace rtsNative
