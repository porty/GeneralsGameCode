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

// Direct3D 8 for native builds: the interfaces as abstract C++ classes, every
// method of the SDK in the SDK's order, implemented by the shim over
// rb::Device (Source/*.cpp; docs/renderer-backend-design.md, "The D3D8
// compatibility shim"). Direct3DCreate8 is the entry point, as in d3d8.dll.

#pragma once

#include "d3d8types.h"
#include "d3d8caps.h"

#define D3D_SDK_VERSION 220

interface IDirect3D8;
interface IDirect3DDevice8;
interface IDirect3DResource8;
interface IDirect3DBaseTexture8;
interface IDirect3DTexture8;
interface IDirect3DVolumeTexture8;
interface IDirect3DCubeTexture8;
interface IDirect3DVertexBuffer8;
interface IDirect3DIndexBuffer8;
interface IDirect3DSurface8;
interface IDirect3DVolume8;
interface IDirect3DSwapChain8;

typedef IDirect3D8 *LPDIRECT3D8, *PDIRECT3D8;
typedef IDirect3DDevice8 *LPDIRECT3DDEVICE8, *PDIRECT3DDEVICE8;
typedef IDirect3DResource8 *LPDIRECT3DRESOURCE8, *PDIRECT3DRESOURCE8;
typedef IDirect3DBaseTexture8 *LPDIRECT3DBASETEXTURE8, *PDIRECT3DBASETEXTURE8;
typedef IDirect3DTexture8 *LPDIRECT3DTEXTURE8, *PDIRECT3DTEXTURE8;
typedef IDirect3DVolumeTexture8 *LPDIRECT3DVOLUMETEXTURE8, *PDIRECT3DVOLUMETEXTURE8;
typedef IDirect3DCubeTexture8 *LPDIRECT3DCUBETEXTURE8, *PDIRECT3DCUBETEXTURE8;
typedef IDirect3DVertexBuffer8 *LPDIRECT3DVERTEXBUFFER8, *PDIRECT3DVERTEXBUFFER8;
typedef IDirect3DIndexBuffer8 *LPDIRECT3DINDEXBUFFER8, *PDIRECT3DINDEXBUFFER8;
typedef IDirect3DSurface8 *LPDIRECT3DSURFACE8, *PDIRECT3DSURFACE8;
typedef IDirect3DVolume8 *LPDIRECT3DVOLUME8, *PDIRECT3DVOLUME8;
typedef IDirect3DSwapChain8 *LPDIRECT3DSWAPCHAIN8, *PDIRECT3DSWAPCHAIN8;

// Interface identifiers (d3d8.h's), for QueryInterface
DEFINE_GUID(IID_IDirect3D8, 0x1dd9e8da, 0x1c77, 0x4d40, 0xb0, 0xcf, 0x98, 0xfe, 0xfd, 0xff, 0x95, 0x12);
DEFINE_GUID(IID_IDirect3DDevice8, 0x7385e5df, 0x8fe8, 0x41d5, 0x86, 0xb6, 0xd7, 0xb4, 0x85, 0x47, 0xb6, 0xcf);
DEFINE_GUID(IID_IDirect3DResource8, 0x1b36bb7b, 0x9b7, 0x410a, 0xb4, 0x45, 0x7d, 0x14, 0x30, 0xd7, 0xb3, 0x3f);
DEFINE_GUID(IID_IDirect3DBaseTexture8, 0xb4211cfa, 0x51b9, 0x4a9f, 0xab, 0x78, 0xdb, 0x99, 0xb2, 0xbb, 0x67, 0x8e);
DEFINE_GUID(IID_IDirect3DTexture8, 0xe4cdd575, 0x2866, 0x4f01, 0xb1, 0x2e, 0x7e, 0xec, 0xe1, 0xec, 0x93, 0x58);
DEFINE_GUID(IID_IDirect3DCubeTexture8, 0x3ee5b968, 0x2aca, 0x4c34, 0x8b, 0xb5, 0x7e, 0x0c, 0x3d, 0x19, 0xb7, 0x50);
DEFINE_GUID(IID_IDirect3DVolumeTexture8, 0x4b8aaafa, 0x140f, 0x42ba, 0x91, 0x31, 0x59, 0x7e, 0xaf, 0xaa, 0x2e, 0xad);
DEFINE_GUID(IID_IDirect3DVertexBuffer8, 0x8aeeeac7, 0x05f9, 0x44d4, 0xb5, 0x91, 0x00, 0x0b, 0x0d, 0xf1, 0xcb, 0x95);
DEFINE_GUID(IID_IDirect3DIndexBuffer8, 0x0e689c9a, 0x053d, 0x44a0, 0x9d, 0x92, 0xdb, 0x0e, 0x3d, 0x75, 0x0f, 0x86);
DEFINE_GUID(IID_IDirect3DSurface8, 0xb96eebca, 0xb326, 0x4ea5, 0x88, 0x2f, 0x2f, 0xf5, 0xba, 0xe0, 0x21, 0xdd);
DEFINE_GUID(IID_IDirect3DVolume8, 0xbd7349f5, 0x14f1, 0x42e4, 0x9c, 0x79, 0x97, 0x23, 0x80, 0xdb, 0x40, 0xc0);
DEFINE_GUID(IID_IDirect3DSwapChain8, 0x928c088b, 0x76b9, 0x4c6b, 0xa5, 0x36, 0xa5, 0x90, 0x85, 0x38, 0x76, 0xcd);

// Return codes
#define _FACD3D 0x876
#define MAKE_D3DHRESULT(code) MAKE_HRESULT(1, _FACD3D, code)
#define D3D_OK S_OK
#define D3DERR_WRONGTEXTUREFORMAT MAKE_D3DHRESULT(2072)
#define D3DERR_UNSUPPORTEDCOLOROPERATION MAKE_D3DHRESULT(2073)
#define D3DERR_UNSUPPORTEDCOLORARG MAKE_D3DHRESULT(2074)
#define D3DERR_UNSUPPORTEDALPHAOPERATION MAKE_D3DHRESULT(2075)
#define D3DERR_UNSUPPORTEDALPHAARG MAKE_D3DHRESULT(2076)
#define D3DERR_TOOMANYOPERATIONS MAKE_D3DHRESULT(2077)
#define D3DERR_CONFLICTINGTEXTUREFILTER MAKE_D3DHRESULT(2078)
#define D3DERR_UNSUPPORTEDFACTORVALUE MAKE_D3DHRESULT(2079)
#define D3DERR_CONFLICTINGRENDERSTATE MAKE_D3DHRESULT(2081)
#define D3DERR_UNSUPPORTEDTEXTUREFILTER MAKE_D3DHRESULT(2082)
#define D3DERR_CONFLICTINGTEXTUREPALETTE MAKE_D3DHRESULT(2086)
#define D3DERR_DRIVERINTERNALERROR MAKE_D3DHRESULT(2087)
#define D3DERR_NOTFOUND MAKE_D3DHRESULT(2150)
#define D3DERR_MOREDATA MAKE_D3DHRESULT(2151)
#define D3DERR_DEVICELOST MAKE_D3DHRESULT(2152)
#define D3DERR_DEVICENOTRESET MAKE_D3DHRESULT(2153)
#define D3DERR_NOTAVAILABLE MAKE_D3DHRESULT(2154)
#define D3DERR_OUTOFVIDEOMEMORY MAKE_D3DHRESULT(380)
#define D3DERR_INVALIDDEVICE MAKE_D3DHRESULT(2155)
#define D3DERR_INVALIDCALL MAKE_D3DHRESULT(2156)
#define D3DERR_DRIVERINVALIDCALL MAKE_D3DHRESULT(2157)

// CreateDevice behavior flags
#define D3DCREATE_FPU_PRESERVE 0x00000002L
#define D3DCREATE_MULTITHREADED 0x00000004L
#define D3DCREATE_PUREDEVICE 0x00000010L
#define D3DCREATE_SOFTWARE_VERTEXPROCESSING 0x00000020L
#define D3DCREATE_HARDWARE_VERTEXPROCESSING 0x00000040L
#define D3DCREATE_MIXED_VERTEXPROCESSING 0x00000080L

#define D3DADAPTER_DEFAULT 0
#define D3DENUM_NO_WHQL_LEVEL 0x00000002L
#define D3DPRESENT_BACK_BUFFERS_MAX 3L
#define D3DSGR_NO_CALIBRATION 0x00000000L
#define D3DSGR_CALIBRATE 0x00000001L
#define D3DCURSOR_IMMEDIATE_UPDATE 0x00000001L
#define D3DSPD_IUNKNOWN 0x00000001L
#define D3DCURRENT_DISPLAY_MODE 0x00EFFFFFL

// GetInfo's information identifiers (the shim answers S_FALSE: none supported)
#define D3DDEVINFOID_RESOURCEMANAGER 5
#define D3DDEVINFOID_VERTEXSTATS 6

interface IDirect3D8 : public IUnknown
{
	virtual HRESULT RegisterSoftwareDevice(void *initializeFunction) = 0;
	virtual UINT GetAdapterCount() = 0;
	virtual HRESULT GetAdapterIdentifier(UINT adapter, DWORD flags, D3DADAPTER_IDENTIFIER8 *identifier) = 0;
	virtual UINT GetAdapterModeCount(UINT adapter) = 0;
	virtual HRESULT EnumAdapterModes(UINT adapter, UINT mode, D3DDISPLAYMODE *displayMode) = 0;
	virtual HRESULT GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *displayMode) = 0;
	virtual HRESULT CheckDeviceType(UINT adapter, D3DDEVTYPE checkType, D3DFORMAT displayFormat,
		D3DFORMAT backBufferFormat, BOOL windowed) = 0;
	virtual HRESULT CheckDeviceFormat(UINT adapter, D3DDEVTYPE deviceType, D3DFORMAT adapterFormat, DWORD usage,
		D3DRESOURCETYPE resourceType, D3DFORMAT checkFormat) = 0;
	virtual HRESULT CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE deviceType, D3DFORMAT surfaceFormat,
		BOOL windowed, D3DMULTISAMPLE_TYPE multiSampleType) = 0;
	virtual HRESULT CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE deviceType, D3DFORMAT adapterFormat,
		D3DFORMAT renderTargetFormat, D3DFORMAT depthStencilFormat) = 0;
	virtual HRESULT GetDeviceCaps(UINT adapter, D3DDEVTYPE deviceType, D3DCAPS8 *caps) = 0;
	virtual HMONITOR GetAdapterMonitor(UINT adapter) = 0;
	virtual HRESULT CreateDevice(UINT adapter, D3DDEVTYPE deviceType, HWND focusWindow, DWORD behaviorFlags,
		D3DPRESENT_PARAMETERS *presentationParameters, IDirect3DDevice8 **returnedDeviceInterface) = 0;
};

interface IDirect3DDevice8 : public IUnknown
{
	virtual HRESULT TestCooperativeLevel() = 0;
	virtual UINT GetAvailableTextureMem() = 0;
	virtual HRESULT ResourceManagerDiscardBytes(DWORD bytes) = 0;
	virtual HRESULT GetDirect3D(IDirect3D8 **d3d8) = 0;
	virtual HRESULT GetDeviceCaps(D3DCAPS8 *caps) = 0;
	virtual HRESULT GetDisplayMode(D3DDISPLAYMODE *mode) = 0;
	virtual HRESULT GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *parameters) = 0;
	virtual HRESULT SetCursorProperties(UINT xHotSpot, UINT yHotSpot, IDirect3DSurface8 *cursorBitmap) = 0;
	virtual void SetCursorPosition(UINT xScreenSpace, UINT yScreenSpace, DWORD flags) = 0;
	virtual BOOL ShowCursor(BOOL show) = 0;
	virtual HRESULT CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *presentationParameters,
		IDirect3DSwapChain8 **swapChain) = 0;
	virtual HRESULT Reset(D3DPRESENT_PARAMETERS *presentationParameters) = 0;
	virtual HRESULT Present(CONST RECT *sourceRect, CONST RECT *destRect, HWND destWindowOverride,
		CONST RGNDATA *dirtyRegion) = 0;
	virtual HRESULT GetBackBuffer(UINT backBuffer, D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **surface) = 0;
	virtual HRESULT GetRasterStatus(D3DRASTER_STATUS *rasterStatus) = 0;
	virtual void SetGammaRamp(DWORD flags, CONST D3DGAMMARAMP *ramp) = 0;
	virtual void GetGammaRamp(D3DGAMMARAMP *ramp) = 0;
	virtual HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
		IDirect3DTexture8 **texture) = 0;
	virtual HRESULT CreateVolumeTexture(UINT width, UINT height, UINT depth, UINT levels, DWORD usage, D3DFORMAT format,
		D3DPOOL pool, IDirect3DVolumeTexture8 **volumeTexture) = 0;
	virtual HRESULT CreateCubeTexture(UINT edgeLength, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
		IDirect3DCubeTexture8 **cubeTexture) = 0;
	virtual HRESULT CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, D3DPOOL pool,
		IDirect3DVertexBuffer8 **vertexBuffer) = 0;
	virtual HRESULT CreateIndexBuffer(UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool,
		IDirect3DIndexBuffer8 **indexBuffer) = 0;
	virtual HRESULT CreateRenderTarget(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE multiSample,
		BOOL lockable, IDirect3DSurface8 **surface) = 0;
	virtual HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format,
		D3DMULTISAMPLE_TYPE multiSample, IDirect3DSurface8 **surface) = 0;
	virtual HRESULT CreateImageSurface(UINT width, UINT height, D3DFORMAT format, IDirect3DSurface8 **surface) = 0;
	virtual HRESULT CopyRects(IDirect3DSurface8 *sourceSurface, CONST RECT *sourceRects, UINT rectCount,
		IDirect3DSurface8 *destinationSurface, CONST POINT *destPoints) = 0;
	virtual HRESULT UpdateTexture(IDirect3DBaseTexture8 *sourceTexture, IDirect3DBaseTexture8 *destinationTexture) = 0;
	virtual HRESULT GetFrontBuffer(IDirect3DSurface8 *destSurface) = 0;
	virtual HRESULT SetRenderTarget(IDirect3DSurface8 *renderTarget, IDirect3DSurface8 *newZStencil) = 0;
	virtual HRESULT GetRenderTarget(IDirect3DSurface8 **renderTarget) = 0;
	virtual HRESULT GetDepthStencilSurface(IDirect3DSurface8 **zStencilSurface) = 0;
	virtual HRESULT BeginScene() = 0;
	virtual HRESULT EndScene() = 0;
	virtual HRESULT Clear(DWORD count, CONST D3DRECT *rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil) = 0;
	virtual HRESULT SetTransform(D3DTRANSFORMSTATETYPE state, CONST D3DMATRIX *matrix) = 0;
	virtual HRESULT GetTransform(D3DTRANSFORMSTATETYPE state, D3DMATRIX *matrix) = 0;
	virtual HRESULT MultiplyTransform(D3DTRANSFORMSTATETYPE state, CONST D3DMATRIX *matrix) = 0;
	virtual HRESULT SetViewport(CONST D3DVIEWPORT8 *viewport) = 0;
	virtual HRESULT GetViewport(D3DVIEWPORT8 *viewport) = 0;
	virtual HRESULT SetMaterial(CONST D3DMATERIAL8 *material) = 0;
	virtual HRESULT GetMaterial(D3DMATERIAL8 *material) = 0;
	virtual HRESULT SetLight(DWORD index, CONST D3DLIGHT8 *light) = 0;
	virtual HRESULT GetLight(DWORD index, D3DLIGHT8 *light) = 0;
	virtual HRESULT LightEnable(DWORD index, BOOL enable) = 0;
	virtual HRESULT GetLightEnable(DWORD index, BOOL *enable) = 0;
	virtual HRESULT SetClipPlane(DWORD index, CONST float *plane) = 0;
	virtual HRESULT GetClipPlane(DWORD index, float *plane) = 0;
	virtual HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value) = 0;
	virtual HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value) = 0;
	virtual HRESULT BeginStateBlock() = 0;
	virtual HRESULT EndStateBlock(DWORD *token) = 0;
	virtual HRESULT ApplyStateBlock(DWORD token) = 0;
	virtual HRESULT CaptureStateBlock(DWORD token) = 0;
	virtual HRESULT DeleteStateBlock(DWORD token) = 0;
	virtual HRESULT CreateStateBlock(D3DSTATEBLOCKTYPE type, DWORD *token) = 0;
	virtual HRESULT SetClipStatus(CONST D3DCLIPSTATUS8 *clipStatus) = 0;
	virtual HRESULT GetClipStatus(D3DCLIPSTATUS8 *clipStatus) = 0;
	virtual HRESULT GetTexture(DWORD stage, IDirect3DBaseTexture8 **texture) = 0;
	virtual HRESULT SetTexture(DWORD stage, IDirect3DBaseTexture8 *texture) = 0;
	virtual HRESULT GetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD *value) = 0;
	virtual HRESULT SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) = 0;
	virtual HRESULT ValidateDevice(DWORD *numPasses) = 0;
	virtual HRESULT GetInfo(DWORD devInfoId, void *devInfoStruct, DWORD devInfoStructSize) = 0;
	virtual HRESULT SetPaletteEntries(UINT paletteNumber, CONST PALETTEENTRY *entries) = 0;
	virtual HRESULT GetPaletteEntries(UINT paletteNumber, PALETTEENTRY *entries) = 0;
	virtual HRESULT SetCurrentTexturePalette(UINT paletteNumber) = 0;
	virtual HRESULT GetCurrentTexturePalette(UINT *paletteNumber) = 0;
	virtual HRESULT DrawPrimitive(D3DPRIMITIVETYPE primitiveType, UINT startVertex, UINT primitiveCount) = 0;
	virtual HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, UINT minIndex, UINT numVertices,
		UINT startIndex, UINT primitiveCount) = 0;
	virtual HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE primitiveType, UINT primitiveCount,
		CONST void *vertexStreamZeroData, UINT vertexStreamZeroStride) = 0;
	virtual HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE primitiveType, UINT minVertexIndex, UINT numVertexIndices,
		UINT primitiveCount, CONST void *indexData, D3DFORMAT indexDataFormat, CONST void *vertexStreamZeroData,
		UINT vertexStreamZeroStride) = 0;
	virtual HRESULT ProcessVertices(UINT srcStartIndex, UINT destIndex, UINT vertexCount,
		IDirect3DVertexBuffer8 *destBuffer, DWORD flags) = 0;
	virtual HRESULT CreateVertexShader(CONST DWORD *declaration, CONST DWORD *function, DWORD *handle, DWORD usage) = 0;
	virtual HRESULT SetVertexShader(DWORD handle) = 0;
	virtual HRESULT GetVertexShader(DWORD *handle) = 0;
	virtual HRESULT DeleteVertexShader(DWORD handle) = 0;
	virtual HRESULT SetVertexShaderConstant(DWORD reg, CONST void *constantData, DWORD constantCount) = 0;
	virtual HRESULT GetVertexShaderConstant(DWORD reg, void *constantData, DWORD constantCount) = 0;
	virtual HRESULT GetVertexShaderDeclaration(DWORD handle, void *data, DWORD *sizeOfData) = 0;
	virtual HRESULT GetVertexShaderFunction(DWORD handle, void *data, DWORD *sizeOfData) = 0;
	virtual HRESULT SetStreamSource(UINT streamNumber, IDirect3DVertexBuffer8 *streamData, UINT stride) = 0;
	virtual HRESULT GetStreamSource(UINT streamNumber, IDirect3DVertexBuffer8 **streamData, UINT *stride) = 0;
	virtual HRESULT SetIndices(IDirect3DIndexBuffer8 *indexData, UINT baseVertexIndex) = 0;
	virtual HRESULT GetIndices(IDirect3DIndexBuffer8 **indexData, UINT *baseVertexIndex) = 0;
	virtual HRESULT CreatePixelShader(CONST DWORD *function, DWORD *handle) = 0;
	virtual HRESULT SetPixelShader(DWORD handle) = 0;
	virtual HRESULT GetPixelShader(DWORD *handle) = 0;
	virtual HRESULT DeletePixelShader(DWORD handle) = 0;
	virtual HRESULT SetPixelShaderConstant(DWORD reg, CONST void *constantData, DWORD constantCount) = 0;
	virtual HRESULT GetPixelShaderConstant(DWORD reg, void *constantData, DWORD constantCount) = 0;
	virtual HRESULT GetPixelShaderFunction(DWORD handle, void *data, DWORD *sizeOfData) = 0;
	virtual HRESULT DrawRectPatch(UINT handle, CONST float *numSegs, CONST D3DRECTPATCH_INFO *rectPatchInfo) = 0;
	virtual HRESULT DrawTriPatch(UINT handle, CONST float *numSegs, CONST D3DTRIPATCH_INFO *triPatchInfo) = 0;
	virtual HRESULT DeletePatch(UINT handle) = 0;

	/// ValidateDevice for code written against Windows' DWORD, which is an
	/// unsigned long there (dx8wrapper.cpp's snapshot logging passes an
	/// unsigned long *); natively DWORD is 32 bits and unsigned long 64.
	/// Not part of the COM interface: forwards to ValidateDevice(DWORD *).
	HRESULT ValidateDevice(unsigned long *numPasses)
	{
		DWORD passes = 0;
		const HRESULT hr = ValidateDevice(numPasses ? &passes : nullptr);
		if (numPasses)
			*numPasses = passes;
		return hr;
	}
};

interface IDirect3DResource8 : public IUnknown
{
	virtual HRESULT GetDevice(IDirect3DDevice8 **device) = 0;
	virtual HRESULT SetPrivateData(REFGUID guid, CONST void *data, DWORD sizeOfData, DWORD flags) = 0;
	virtual HRESULT GetPrivateData(REFGUID guid, void *data, DWORD *sizeOfData) = 0;
	virtual HRESULT FreePrivateData(REFGUID guid) = 0;
	virtual DWORD SetPriority(DWORD priorityNew) = 0;
	virtual DWORD GetPriority() = 0;
	virtual void PreLoad() = 0;
	virtual D3DRESOURCETYPE GetType() = 0;
};

interface IDirect3DBaseTexture8 : public IDirect3DResource8
{
	virtual DWORD SetLOD(DWORD lodNew) = 0;
	virtual DWORD GetLOD() = 0;
	virtual DWORD GetLevelCount() = 0;
};

interface IDirect3DTexture8 : public IDirect3DBaseTexture8
{
	virtual HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) = 0;
	virtual HRESULT GetSurfaceLevel(UINT level, IDirect3DSurface8 **surfaceLevel) = 0;
	virtual HRESULT LockRect(UINT level, D3DLOCKED_RECT *lockedRect, CONST RECT *rect, DWORD flags) = 0;
	virtual HRESULT UnlockRect(UINT level) = 0;
	virtual HRESULT AddDirtyRect(CONST RECT *dirtyRect) = 0;
};

interface IDirect3DVolumeTexture8 : public IDirect3DBaseTexture8
{
	virtual HRESULT GetLevelDesc(UINT level, D3DVOLUME_DESC *desc) = 0;
	virtual HRESULT GetVolumeLevel(UINT level, IDirect3DVolume8 **volumeLevel) = 0;
	virtual HRESULT LockBox(UINT level, D3DLOCKED_BOX *lockedVolume, CONST D3DBOX *box, DWORD flags) = 0;
	virtual HRESULT UnlockBox(UINT level) = 0;
	virtual HRESULT AddDirtyBox(CONST D3DBOX *dirtyBox) = 0;
};

interface IDirect3DCubeTexture8 : public IDirect3DBaseTexture8
{
	virtual HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc) = 0;
	virtual HRESULT GetCubeMapSurface(D3DCUBEMAP_FACES faceType, UINT level, IDirect3DSurface8 **cubeMapSurface) = 0;
	virtual HRESULT LockRect(D3DCUBEMAP_FACES faceType, UINT level, D3DLOCKED_RECT *lockedRect, CONST RECT *rect,
		DWORD flags) = 0;
	virtual HRESULT UnlockRect(D3DCUBEMAP_FACES faceType, UINT level) = 0;
	virtual HRESULT AddDirtyRect(D3DCUBEMAP_FACES faceType, CONST RECT *dirtyRect) = 0;
};

interface IDirect3DVertexBuffer8 : public IDirect3DResource8
{
	virtual HRESULT Lock(UINT offsetToLock, UINT sizeToLock, BYTE **data, DWORD flags) = 0;
	virtual HRESULT Unlock() = 0;
	virtual HRESULT GetDesc(D3DVERTEXBUFFER_DESC *desc) = 0;
};

interface IDirect3DIndexBuffer8 : public IDirect3DResource8
{
	virtual HRESULT Lock(UINT offsetToLock, UINT sizeToLock, BYTE **data, DWORD flags) = 0;
	virtual HRESULT Unlock() = 0;
	virtual HRESULT GetDesc(D3DINDEXBUFFER_DESC *desc) = 0;
};

interface IDirect3DSurface8 : public IUnknown
{
	virtual HRESULT GetDevice(IDirect3DDevice8 **device) = 0;
	virtual HRESULT SetPrivateData(REFGUID guid, CONST void *data, DWORD sizeOfData, DWORD flags) = 0;
	virtual HRESULT GetPrivateData(REFGUID guid, void *data, DWORD *sizeOfData) = 0;
	virtual HRESULT FreePrivateData(REFGUID guid) = 0;
	virtual HRESULT GetContainer(REFIID riid, void **container) = 0;
	virtual HRESULT GetDesc(D3DSURFACE_DESC *desc) = 0;
	virtual HRESULT LockRect(D3DLOCKED_RECT *lockedRect, CONST RECT *rect, DWORD flags) = 0;
	virtual HRESULT UnlockRect() = 0;
};

interface IDirect3DVolume8 : public IUnknown
{
	virtual HRESULT GetDevice(IDirect3DDevice8 **device) = 0;
	virtual HRESULT SetPrivateData(REFGUID guid, CONST void *data, DWORD sizeOfData, DWORD flags) = 0;
	virtual HRESULT GetPrivateData(REFGUID guid, void *data, DWORD *sizeOfData) = 0;
	virtual HRESULT FreePrivateData(REFGUID guid) = 0;
	virtual HRESULT GetContainer(REFIID riid, void **container) = 0;
	virtual HRESULT GetDesc(D3DVOLUME_DESC *desc) = 0;
	virtual HRESULT LockBox(D3DLOCKED_BOX *lockedVolume, CONST D3DBOX *box, DWORD flags) = 0;
	virtual HRESULT UnlockBox() = 0;
};

interface IDirect3DSwapChain8 : public IUnknown
{
	virtual HRESULT Present(CONST RECT *sourceRect, CONST RECT *destRect, HWND destWindowOverride,
		CONST RGNDATA *dirtyRegion) = 0;
	virtual HRESULT GetBackBuffer(UINT backBuffer, D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **backBufferSurface) = 0;
};

/// d3d8.dll's entry point: an IDirect3D8 over the shim's device factory
/// (D3D8Shim/Shim.h), or null for an SDK version other than D3D_SDK_VERSION.
IDirect3D8 *WINAPI Direct3DCreate8(UINT sdkVersion);
