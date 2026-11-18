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

// D3DX 8 core for native builds: ID3DXBuffer, D3DXAssembleShader (ps.1.1-1.4
// and vs.1.1 text to tokens: Source/D3DXAssemble.cpp lists what it accepts),
// D3DXGetErrorStringA.

#pragma once

#include "d3dx8.h"

interface ID3DXBuffer : public IUnknown
{
	virtual LPVOID GetBufferPointer() = 0;
	virtual DWORD GetBufferSize() = 0;
};
typedef ID3DXBuffer *LPD3DXBUFFER;

#define D3DXASM_DEBUG (1 << 0)
#define D3DXASM_SKIPVALIDATION (1 << 1)

#define _FACDD 0x876
#define MAKE_DDHRESULT(code) MAKE_HRESULT(1, _FACDD, code)
enum _D3DXERR
{
	D3DXERR_CANNOTMODIFYINDEXBUFFER = MAKE_DDHRESULT(2900),
	D3DXERR_INVALIDMESH = MAKE_DDHRESULT(2901),
	D3DXERR_CANNOTATTRSORT = MAKE_DDHRESULT(2902),
	D3DXERR_SKINNINGNOTSUPPORTED = MAKE_DDHRESULT(2903),
	D3DXERR_TOOMANYINFLUENCES = MAKE_DDHRESULT(2904),
	D3DXERR_INVALIDDATA = MAKE_DDHRESULT(2905),
	D3DXERR_LOADEDMESHASNODATA = MAKE_DDHRESULT(2906)
};

/// Assembles shader source text (SRCDATA, SRCDATALEN bytes) into tokens:
/// D3D_OK and *CONSTANTS (always null here: no constant declarations are
/// emitted) / *COMPILEDSHADER, or D3DXERR_INVALIDDATA with the reason in
/// *COMPILATIONERRORS (each output pointer may be null).
HRESULT WINAPI D3DXAssembleShader(LPCVOID srcData, UINT srcDataLen, DWORD flags, LPD3DXBUFFER *constants,
	LPD3DXBUFFER *compiledShader, LPD3DXBUFFER *compilationErrors);

/// The name of a Direct3D or D3DX error code (D3DERR_INVALIDCALL, ...), or
/// "Unknown error" with its value.
HRESULT WINAPI D3DXGetErrorStringA(HRESULT hr, LPSTR buffer, UINT bufferLen);
#define D3DXGetErrorString D3DXGetErrorStringA
