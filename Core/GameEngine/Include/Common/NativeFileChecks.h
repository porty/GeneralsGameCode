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
// damaged or made to do harm. What fails a check throws
// ERROR_CORRUPT_FILE_FORMAT, as the engine's own checks do; the map list
// leaves such a map out, and a game on it is not started.
////////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/Errors.h"
#include "Common/MapReaderWriterInfo.h"
#include "Common/WorldHeightMap.h"
#include "GameNetwork/NetworkDefs.h"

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

// A chunk's data, size bytes from here, lies within the file.
inline void requireChunkInFile(ChunkInputStream &stream, Int size)
{
	requireMapData(size >= 0);
	const UnsignedInt start = stream.tell();
	stream.absoluteSeek(start + (UnsignedInt)size); // stops at the end
	const Bool fits = stream.tell() == start + (UnsignedInt)size;
	stream.absoluteSeek(start);
	requireMapData(fits);
}

// A coordinate: no NaN or infinity, and not so far off that the logic's
// conversions to cells overflow (the largest map is 81920 across; objects
// of the game's own maps lie up to 940000 off).
inline Bool isMapCoordinate(Real value)
{
	return value > -1.0e7f && value < 1.0e7f;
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

// One of a map's boundaries: its play areas' sizes, the first in use from the
// start (some of the retail maps' others are 0 or less, which scripts cannot
// switch to; the partition's cells are made for it).
inline Bool isMapBoundary(const ICoord2D &size, Bool first)
{
	if (first && (size.x <= 0 || size.y <= 0))
		return false;
	if (size.x < -MAX_MAP_DIMENSION || size.x > MAX_MAP_DIMENSION || size.y < -MAX_MAP_DIMENSION || size.y > MAX_MAP_DIMENSION)
		return false;
	return size.x <= 0 || size.y <= 0 || size.x * size.y <= MAX_MAP_AREA;
}

inline Bool isMapCoordinate(const Coord3D &pos)
{
	return isMapCoordinate(pos.x) && isMapCoordinate(pos.y) && isMapCoordinate(pos.z);
}

// What MapCache.ini says of a map: its start positions (one array's elements
// are read by the number of players) and its area, which the map preview
// divides by.
inline Bool isMapCacheEntry(Int numPlayers, const Region3D &extent, const Coord3D *starts, const Coord3D &camera)
{
	if (numPlayers < 1 || numPlayers > MAX_SLOTS || !isMapCoordinate(extent.lo) || !isMapCoordinate(extent.hi))
		return false;
	for (Int i = 0; i < numPlayers; ++i)
		if (!isMapCoordinate(starts[i]))
			return false;
	return extent.hi.x > extent.lo.x && extent.hi.y > extent.lo.y && isMapCoordinate(camera);
}

} // namespace rtsNative
