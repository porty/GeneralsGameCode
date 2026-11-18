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

// IDirect3DDevice8 over rb::Device (internal). Device8.cpp has the methods;
// what each does beyond forwarding (validation, reference counts, the state
// the shim keeps itself because rb::Device has no getter for it) is said
// there, method by method.

#pragma once

#include "Objects.h"

#include <array>
#include <map>

namespace d3d8shim
{

class Device8 final : public IDirect3DDevice8
{
public:
	Device8(Direct3D8 *parent, std::unique_ptr<rb::Device> backend, const D3DDEVICE_CREATION_PARAMETERS &creation,
		const D3DPRESENT_PARAMETERS &params);

	// IUnknown
	HRESULT QueryInterface(REFIID riid, void **object) override;
	ULONG AddRef() override;
	ULONG Release() override;

	// IDirect3DDevice8
	HRESULT TestCooperativeLevel() override;
	UINT GetAvailableTextureMem() override;
	HRESULT ResourceManagerDiscardBytes(DWORD bytes) override;
	HRESULT GetDirect3D(IDirect3D8 **d3d8) override;
	HRESULT GetDeviceCaps(D3DCAPS8 *caps) override;
	HRESULT GetDisplayMode(D3DDISPLAYMODE *mode) override;
	HRESULT GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *parameters) override;
	HRESULT SetCursorProperties(UINT xHotSpot, UINT yHotSpot, IDirect3DSurface8 *cursorBitmap) override;
	void SetCursorPosition(UINT x, UINT y, DWORD flags) override;
	BOOL ShowCursor(BOOL show) override;
	HRESULT CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *params, IDirect3DSwapChain8 **swapChain) override;
	HRESULT Reset(D3DPRESENT_PARAMETERS *params) override;
	HRESULT Present(CONST RECT *sourceRect, CONST RECT *destRect, HWND destWindowOverride,
		CONST RGNDATA *dirtyRegion) override;
	HRESULT GetBackBuffer(UINT backBuffer, D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **surface) override;
	HRESULT GetRasterStatus(D3DRASTER_STATUS *rasterStatus) override;
	void SetGammaRamp(DWORD flags, CONST D3DGAMMARAMP *ramp) override;
	void GetGammaRamp(D3DGAMMARAMP *ramp) override;
	HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
		IDirect3DTexture8 **texture) override;
	HRESULT CreateVolumeTexture(UINT width, UINT height, UINT depth, UINT levels, DWORD usage, D3DFORMAT format,
		D3DPOOL pool, IDirect3DVolumeTexture8 **volumeTexture) override;
	HRESULT CreateCubeTexture(UINT edgeLength, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
		IDirect3DCubeTexture8 **cubeTexture) override;
	HRESULT CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, D3DPOOL pool,
		IDirect3DVertexBuffer8 **vertexBuffer) override;
	HRESULT CreateIndexBuffer(UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool,
		IDirect3DIndexBuffer8 **indexBuffer) override;
	HRESULT CreateRenderTarget(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE multiSample, BOOL lockable,
		IDirect3DSurface8 **surface) override;
	HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE multiSample,
		IDirect3DSurface8 **surface) override;
	HRESULT CreateImageSurface(UINT width, UINT height, D3DFORMAT format, IDirect3DSurface8 **surface) override;
	HRESULT CopyRects(IDirect3DSurface8 *source, CONST RECT *sourceRects, UINT rectCount, IDirect3DSurface8 *destination,
		CONST POINT *destPoints) override;
	HRESULT UpdateTexture(IDirect3DBaseTexture8 *source, IDirect3DBaseTexture8 *destination) override;
	HRESULT GetFrontBuffer(IDirect3DSurface8 *destSurface) override;
	HRESULT SetRenderTarget(IDirect3DSurface8 *renderTarget, IDirect3DSurface8 *newZStencil) override;
	HRESULT GetRenderTarget(IDirect3DSurface8 **renderTarget) override;
	HRESULT GetDepthStencilSurface(IDirect3DSurface8 **zStencilSurface) override;
	HRESULT BeginScene() override;
	HRESULT EndScene() override;
	HRESULT Clear(DWORD count, CONST D3DRECT *rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil) override;
	HRESULT SetTransform(D3DTRANSFORMSTATETYPE state, CONST D3DMATRIX *matrix) override;
	HRESULT GetTransform(D3DTRANSFORMSTATETYPE state, D3DMATRIX *matrix) override;
	HRESULT MultiplyTransform(D3DTRANSFORMSTATETYPE state, CONST D3DMATRIX *matrix) override;
	HRESULT SetViewport(CONST D3DVIEWPORT8 *viewport) override;
	HRESULT GetViewport(D3DVIEWPORT8 *viewport) override;
	HRESULT SetMaterial(CONST D3DMATERIAL8 *material) override;
	HRESULT GetMaterial(D3DMATERIAL8 *material) override;
	HRESULT SetLight(DWORD index, CONST D3DLIGHT8 *light) override;
	HRESULT GetLight(DWORD index, D3DLIGHT8 *light) override;
	HRESULT LightEnable(DWORD index, BOOL enable) override;
	HRESULT GetLightEnable(DWORD index, BOOL *enable) override;
	HRESULT SetClipPlane(DWORD index, CONST float *plane) override;
	HRESULT GetClipPlane(DWORD index, float *plane) override;
	HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override;
	HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value) override;
	HRESULT BeginStateBlock() override;
	HRESULT EndStateBlock(DWORD *token) override;
	HRESULT ApplyStateBlock(DWORD token) override;
	HRESULT CaptureStateBlock(DWORD token) override;
	HRESULT DeleteStateBlock(DWORD token) override;
	HRESULT CreateStateBlock(D3DSTATEBLOCKTYPE type, DWORD *token) override;
	HRESULT SetClipStatus(CONST D3DCLIPSTATUS8 *clipStatus) override;
	HRESULT GetClipStatus(D3DCLIPSTATUS8 *clipStatus) override;
	HRESULT GetTexture(DWORD stage, IDirect3DBaseTexture8 **texture) override;
	HRESULT SetTexture(DWORD stage, IDirect3DBaseTexture8 *texture) override;
	HRESULT GetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD *value) override;
	HRESULT SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override;
	HRESULT ValidateDevice(DWORD *numPasses) override;
	using IDirect3DDevice8::ValidateDevice;
	HRESULT GetInfo(DWORD devInfoId, void *devInfoStruct, DWORD devInfoStructSize) override;
	HRESULT SetPaletteEntries(UINT paletteNumber, CONST PALETTEENTRY *entries) override;
	HRESULT GetPaletteEntries(UINT paletteNumber, PALETTEENTRY *entries) override;
	HRESULT SetCurrentTexturePalette(UINT paletteNumber) override;
	HRESULT GetCurrentTexturePalette(UINT *paletteNumber) override;
	HRESULT DrawPrimitive(D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount) override;
	HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, UINT minIndex, UINT numVertices, UINT startIndex,
		UINT primitiveCount) override;
	HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitiveCount, CONST void *vertexData,
		UINT vertexStride) override;
	HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE type, UINT minVertexIndex, UINT numVertexIndices,
		UINT primitiveCount, CONST void *indexData, D3DFORMAT indexDataFormat, CONST void *vertexData,
		UINT vertexStride) override;
	HRESULT ProcessVertices(UINT srcStartIndex, UINT destIndex, UINT vertexCount, IDirect3DVertexBuffer8 *destBuffer,
		DWORD flags) override;
	HRESULT CreateVertexShader(CONST DWORD *declaration, CONST DWORD *function, DWORD *handle, DWORD usage) override;
	HRESULT SetVertexShader(DWORD handle) override;
	HRESULT GetVertexShader(DWORD *handle) override;
	HRESULT DeleteVertexShader(DWORD handle) override;
	HRESULT SetVertexShaderConstant(DWORD reg, CONST void *data, DWORD count) override;
	HRESULT GetVertexShaderConstant(DWORD reg, void *data, DWORD count) override;
	HRESULT GetVertexShaderDeclaration(DWORD handle, void *data, DWORD *sizeOfData) override;
	HRESULT GetVertexShaderFunction(DWORD handle, void *data, DWORD *sizeOfData) override;
	HRESULT SetStreamSource(UINT streamNumber, IDirect3DVertexBuffer8 *streamData, UINT stride) override;
	HRESULT GetStreamSource(UINT streamNumber, IDirect3DVertexBuffer8 **streamData, UINT *stride) override;
	HRESULT SetIndices(IDirect3DIndexBuffer8 *indexData, UINT baseVertexIndex) override;
	HRESULT GetIndices(IDirect3DIndexBuffer8 **indexData, UINT *baseVertexIndex) override;
	HRESULT CreatePixelShader(CONST DWORD *function, DWORD *handle) override;
	HRESULT SetPixelShader(DWORD handle) override;
	HRESULT GetPixelShader(DWORD *handle) override;
	HRESULT DeletePixelShader(DWORD handle) override;
	HRESULT SetPixelShaderConstant(DWORD reg, CONST void *data, DWORD count) override;
	HRESULT GetPixelShaderConstant(DWORD reg, void *data, DWORD count) override;
	HRESULT GetPixelShaderFunction(DWORD handle, void *data, DWORD *sizeOfData) override;
	HRESULT DrawRectPatch(UINT handle, CONST float *numSegs, CONST D3DRECTPATCH_INFO *info) override;
	HRESULT DrawTriPatch(UINT handle, CONST float *numSegs, CONST D3DTRIPATCH_INFO *info) override;
	HRESULT DeletePatch(UINT handle) override;

	// --- The shim's side ---
	rb::Device &backend() { return *m_backend; }
	const rb::Caps &caps() const { return m_backend->caps(); }
	/// The resources' device references (not the application's: Release).
	void addResourceReference();
	void releaseResourceReference();
	/// D3DPOOL_DEFAULT resources alive (Reset refuses while there are any).
	void defaultPoolResourceCreated() { ++m_defaultPoolResources; }
	void defaultPoolResourceDestroyed() { --m_defaultPoolResources; }
	bool destroying() const { return m_destroying; }
	/// A surface's storage for CreateRenderTarget / CreateDepthStencilSurface /
	/// CreateImageSurface and the swap chains.
	HRESULT createStorage(UINT width, UINT height, D3DFORMAT format, DWORD usage, D3DPOOL pool, bool lockable,
		std::unique_ptr<TextureStorage> &out);
	/// Counts frames presented through swap chains.
	void swapChainPresented() { m_backend->present(); }

private:
	~Device8();
	struct VertexShader
	{
		rb::ShaderHandle handle;
		std::vector<DWORD> declaration, function;
	};
	struct PixelShader
	{
		rb::ShaderHandle handle;
		std::vector<DWORD> function;
	};

	HRESULT createTextureCommon(rb::TextureType type, UINT width, UINT height, UINT depth, UINT levels, DWORD usage,
		D3DFORMAT format, D3DPOOL pool, TextureCore *&out);
	/// What a creation the backend refused answers (Device8.cpp says why).
	static HRESULT outOfMemory();
	/// Whether BYTES exceeds Config::maxResourceBytes (a single resource).
	bool exceedsResourceCap(uint64_t bytes) const;
	/// The implicit surfaces over the backend's buffers (owned by the
	/// device; may throw std::bad_alloc, leaving none).
	void createImplicitSurfaces();
	std::unique_ptr<Surface8> implicitSurface(rb::TextureHandle handle, D3DFORMAT format, DWORD usage, bool lockable);
	void setDefaultsBeyondBackend();
	void releaseBindings();
	/// Whether the application holds (or has locked) an implicit surface: Reset
	/// refuses then.
	bool implicitSurfacesHeld() const;
	/// The FVF and stride of stream 0 for validation (0 when a vertex shader
	/// is bound: the backend decides).
	bool drawValidation(D3DPRIMITIVETYPE type, UINT count) const;
	/// The shim's object behind an interface the application passed, if it
	/// belongs to this device (null for null or another device's: D3D8
	/// resources are their device's; binding another's would let it outlive
	/// its device).
	TextureCore *textureOf(IDirect3DBaseTexture8 *texture) const;
	Surface8 *surfaceOf(IDirect3DSurface8 *surface) const;
	VertexBuffer8 *vertexBufferOf(IDirect3DVertexBuffer8 *buffer) const;
	IndexBuffer8 *indexBufferOf(IDirect3DIndexBuffer8 *buffer) const;

	Direct3D8 *m_parent;
	std::unique_ptr<rb::Device> m_backend;
	D3DDEVICE_CREATION_PARAMETERS m_creation;
	D3DPRESENT_PARAMETERS m_params;
	std::atomic<ULONG> m_refs{ 1 };
	ULONG m_resourceRefs = 0;
	uint32_t m_defaultPoolResources = 0;
	bool m_destroying = false;
	bool m_notReset = false;	// a failed Reset: TestCooperativeLevel answers D3DERR_DEVICENOTRESET
	bool m_inScene = false;
	bool m_cursorVisible = false;
	bool m_positionOrderSet = false, m_normalOrderSet = false;	// D3DRS_POSITIONORDER / NORMALORDER set since the reset
	bool m_pointSizeMaxSet = false;	// D3DRS_POINTSIZE_MAX set since the reset

	std::unique_ptr<Surface8> m_backBuffer;		// implicit (the backend's buffer: the storage does not own it)
	std::unique_ptr<Surface8> m_depthBuffer;	// implicit (null without EnableAutoDepthStencil)
	Surface8 *m_renderTarget = nullptr;		// bound (a binding reference unless implicit)
	Surface8 *m_depthStencil = nullptr;
	std::array<TextureCore *, rb::MAX_TEXTURE_STAGES> m_textures{};
	enum { MAX_D3D8_STREAMS = 16 };
	VertexBuffer8 *m_stream = nullptr;		// stream 0 (rb::Device has rb::MAX_STREAMS = 1)
	UINT m_strides[MAX_D3D8_STREAMS] = {};	// what GetStreamSource reports
	IndexBuffer8 *m_indices = nullptr;
	UINT m_baseVertex = 0;

	DWORD m_vertexShader = 0;	// SetVertexShader's DWORD: an FVF or vertexShaderCode
	DWORD m_pixelShader = 0;
	std::map<DWORD, VertexShader> m_vertexShaders;	// by vertexShaderCode
	std::map<DWORD, PixelShader> m_pixelShaders;	// by handle id
	float m_vsConstants[rb::MAX_VERTEX_SHADER_CONSTANTS][4] = {};
	float m_psConstants[rb::MAX_PIXEL_SHADER_CONSTANTS][4] = {};
	bool m_lightSet[rb::MAX_LIGHTS] = {};
	bool m_lightEnabled[rb::MAX_LIGHTS] = {};
	D3DLIGHT8 m_lights[rb::MAX_LIGHTS];
	D3DMATERIAL8 m_material;
	float m_clipPlanes[rb::MAX_CLIP_PLANES][4];
	std::map<DWORD, D3DMATRIX> m_worldMatrices;		// D3DTS_WORLDMATRIX(1-255): kept, not drawn with
	D3DCLIPSTATUS8 m_clipStatus = {};
	std::map<UINT, std::array<PALETTEENTRY, 256>> m_palettes;
	UINT m_currentPalette = 0xffff;
	D3DGAMMARAMP m_gamma;
};

} // namespace d3d8shim
