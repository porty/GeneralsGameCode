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

// D3DX 8 texture functions for native builds: the ones the engine calls
// (D3DXCreateTexture, D3DXCreateCubeTexture, D3DXCreateVolumeTexture,
// D3DXCreateTextureFromFileExA, D3DXFilterTexture, D3DXLoadSurfaceFromSurface)
// over the shim's device (Source/D3DX8.cpp), and the declarations the SDK
// puts beside them.

#pragma once

#include "d3dx8.h"

#define D3DX_FILTER_NONE (1 << 0)
#define D3DX_FILTER_POINT (2 << 0)
#define D3DX_FILTER_LINEAR (3 << 0)
#define D3DX_FILTER_TRIANGLE (4 << 0)
#define D3DX_FILTER_BOX (5 << 0)
#define D3DX_FILTER_MIRROR_U (1 << 16)
#define D3DX_FILTER_MIRROR_V (2 << 16)
#define D3DX_FILTER_MIRROR_W (4 << 16)
#define D3DX_FILTER_MIRROR (7 << 16)
#define D3DX_FILTER_DITHER (8 << 16)

typedef enum _D3DXIMAGE_FILEFORMAT
{
	D3DXIFF_BMP = 0,
	D3DXIFF_JPG = 1,
	D3DXIFF_TGA = 2,
	D3DXIFF_PNG = 3,
	D3DXIFF_DDS = 4,
	D3DXIFF_PPM = 5,
	D3DXIFF_DIB = 6,
	D3DXIFF_FORCE_DWORD = 0x7fffffff
} D3DXIMAGE_FILEFORMAT;

typedef struct _D3DXIMAGE_INFO
{
	UINT Width, Height, Depth, MipLevels;
	D3DFORMAT Format;
	D3DRESOURCETYPE ResourceType;
	D3DXIMAGE_FILEFORMAT ImageFileFormat;
} D3DXIMAGE_INFO;

/// D3DXCheckTextureRequirements: the size, levels and format a texture of
/// the arguments gets on DEVICE (D3DX_DEFAULT or 0 for the full chain; the
/// closest supported format when FORMAT is not supported).
HRESULT WINAPI D3DXCheckTextureRequirements(LPDIRECT3DDEVICE8 device, UINT *width, UINT *height, UINT *numMipLevels,
	DWORD usage, D3DFORMAT *format, D3DPOOL pool);

HRESULT WINAPI D3DXCreateTexture(LPDIRECT3DDEVICE8 device, UINT width, UINT height, UINT mipLevels, DWORD usage,
	D3DFORMAT format, D3DPOOL pool, LPDIRECT3DTEXTURE8 *texture);
HRESULT WINAPI D3DXCreateCubeTexture(LPDIRECT3DDEVICE8 device, UINT size, UINT mipLevels, DWORD usage,
	D3DFORMAT format, D3DPOOL pool, LPDIRECT3DCUBETEXTURE8 *cubeTexture);
HRESULT WINAPI D3DXCreateVolumeTexture(LPDIRECT3DDEVICE8 device, UINT width, UINT height, UINT depth,
	UINT mipLevels, DWORD usage, D3DFORMAT format, D3DPOOL pool, LPDIRECT3DVOLUMETEXTURE8 *volumeTexture);

/// Reads a .dds (DXT1-5, uncompressed RGB(A)/L/A formats) or .tga (8/16/24/32
/// bits, uncompressed or run-length) file into a new texture; other file
/// formats return D3DXERR_INVALIDDATA (Source/D3DX8.cpp).
HRESULT WINAPI D3DXCreateTextureFromFileExA(LPDIRECT3DDEVICE8 device, LPCSTR srcFile, UINT width, UINT height,
	UINT mipLevels, DWORD usage, D3DFORMAT format, D3DPOOL pool, DWORD filter, DWORD mipFilter, D3DCOLOR colorKey,
	D3DXIMAGE_INFO *srcInfo, PALETTEENTRY *palette, LPDIRECT3DTEXTURE8 *texture);
#define D3DXCreateTextureFromFileEx D3DXCreateTextureFromFileExA

/// Converts and copies SRCRECT of SRCSURFACE into DESTRECT of DESTSURFACE
/// (null rectangles: whole surfaces), scaling with FILTER (point, or box /
/// linear / triangle as a box filter) and converting between the formats.
HRESULT WINAPI D3DXLoadSurfaceFromSurface(LPDIRECT3DSURFACE8 destSurface, CONST PALETTEENTRY *destPalette,
	CONST RECT *destRect, LPDIRECT3DSURFACE8 srcSurface, CONST PALETTEENTRY *srcPalette, CONST RECT *srcRect,
	DWORD filter, D3DCOLOR colorKey);

/// Fills the levels below SRCLEVEL of TEXTURE (a 2D, cube or volume texture)
/// from SRCLEVEL down, each level from the one above it, with FILTER
/// (D3DX_DEFAULT: box).
HRESULT WINAPI D3DXFilterTexture(LPDIRECT3DBASETEXTURE8 baseTexture, CONST PALETTEENTRY *palette, UINT srcLevel,
	DWORD filter);
