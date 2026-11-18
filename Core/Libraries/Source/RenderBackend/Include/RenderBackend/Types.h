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

// The render backend's vocabulary (docs/renderer-backend-design.md).
//
// Every enumerator that names Direct3D 8 state has the numeric value of its
// D3D8 counterpart (D3DRS_ZENABLE is 7, so is RS_ZENABLE): the engine's state
// caches (DX8Wrapper's RenderStates[256] and TextureStageStates[stage][32])
// keep their indexing, a DX8 backend maps every call by a cast, and a command
// stream recorded natively reads like a D3D8 trace. The values are checked
// against the D3D8 SDK headers by native_render_backend_d3d8_values.
//
// Formats follow WW3D2's WW3DFormat / WW3DZFormat (ww3dformat.h), which the
// engine already uses as its backend-neutral format, value for value.
//
// Nothing here includes a platform or WW3D2 header.

#pragma once

#include <cstddef>
#include <cstdint>

namespace rb
{

// ---------------------------------------------------------------------------
// Formats (values of WW3DFormat and WW3DZFormat)

enum Format : uint32_t
{
	FMT_UNKNOWN = 0,
	FMT_R8G8B8,
	FMT_A8R8G8B8,
	FMT_X8R8G8B8,
	FMT_R5G6B5,
	FMT_X1R5G5B5,
	FMT_A1R5G5B5,
	FMT_A4R4G4B4,
	FMT_R3G3B2,
	FMT_A8,
	FMT_A8R3G3B2,
	FMT_X4R4G4B4,
	FMT_A8P8,
	FMT_P8,
	FMT_L8,
	FMT_A8L8,
	FMT_A4L4,
	FMT_U8V8,		// bump map (D3DFMT_V8U8)
	FMT_L6V5U5,		// bump map with luminance
	FMT_X8L8V8U8,	// bump map with luminance
	FMT_DXT1,
	FMT_DXT2,
	FMT_DXT3,
	FMT_DXT4,
	FMT_DXT5,
	FMT_COUNT
};

enum DepthFormat : uint32_t
{
	ZFMT_UNKNOWN = 0,
	ZFMT_D16_LOCKABLE,
	ZFMT_D32,
	ZFMT_D15S1,
	ZFMT_D24S8,
	ZFMT_D16,
	ZFMT_D24X8,
	ZFMT_D24X4S4,
	ZFMT_COUNT
};

/// Bytes per texel, or for the block-compressed formats bytes per 4x4 block.
unsigned formatBytes(Format format);
bool formatIsCompressed(Format format);
bool formatHasAlpha(Format format);
const char *formatName(Format format);

// ---------------------------------------------------------------------------
// Render states (D3DRENDERSTATETYPE). Only the states the engine sets, plus
// the ones a D3D8 default-state reset touches.

enum RenderState : uint32_t
{
	RS_ZENABLE = 7,
	RS_FILLMODE = 8,
	RS_SHADEMODE = 9,
	RS_ZWRITEENABLE = 14,
	RS_ALPHATESTENABLE = 15,
	RS_LASTPIXEL = 16,
	RS_SRCBLEND = 19,
	RS_DESTBLEND = 20,
	RS_CULLMODE = 22,
	RS_ZFUNC = 23,
	RS_ALPHAREF = 24,
	RS_ALPHAFUNC = 25,
	RS_DITHERENABLE = 26,
	RS_ALPHABLENDENABLE = 27,
	RS_FOGENABLE = 28,
	RS_SPECULARENABLE = 29,
	RS_FOGCOLOR = 34,
	RS_FOGTABLEMODE = 35,
	RS_FOGSTART = 36,		// float bits
	RS_FOGEND = 37,			// float bits
	RS_FOGDENSITY = 38,		// float bits
	RS_ZBIAS = 47,
	RS_RANGEFOGENABLE = 48,
	RS_STENCILENABLE = 52,
	RS_STENCILFAIL = 53,
	RS_STENCILZFAIL = 54,
	RS_STENCILPASS = 55,
	RS_STENCILFUNC = 56,
	RS_STENCILREF = 57,
	RS_STENCILMASK = 58,
	RS_STENCILWRITEMASK = 59,
	RS_TEXTUREFACTOR = 60,
	RS_WRAP0 = 128,
	RS_WRAP7 = 135,
	RS_CLIPPING = 136,
	RS_LIGHTING = 137,
	RS_AMBIENT = 139,
	RS_FOGVERTEXMODE = 140,
	RS_COLORVERTEX = 141,
	RS_LOCALVIEWER = 142,
	RS_NORMALIZENORMALS = 143,
	RS_DIFFUSEMATERIALSOURCE = 145,
	RS_SPECULARMATERIALSOURCE = 146,
	RS_AMBIENTMATERIALSOURCE = 147,
	RS_EMISSIVEMATERIALSOURCE = 148,
	RS_VERTEXBLEND = 151,
	RS_CLIPPLANEENABLE = 152,
	RS_SOFTWAREVERTEXPROCESSING = 153,
	RS_POINTSIZE = 154,		// float bits
	RS_POINTSIZE_MIN = 155,	// float bits
	RS_POINTSPRITEENABLE = 156,
	RS_POINTSCALEENABLE = 157,
	RS_POINTSCALE_A = 158,	// float bits
	RS_POINTSCALE_B = 159,	// float bits
	RS_POINTSCALE_C = 160,	// float bits
	RS_MULTISAMPLEANTIALIAS = 161,
	RS_MULTISAMPLEMASK = 162,
	RS_PATCHSEGMENTS = 164,	// float bits
	RS_POINTSIZE_MAX = 166,	// float bits
	RS_INDEXEDVERTEXBLENDENABLE = 167,
	RS_COLORWRITEENABLE = 168,
	RS_TWEENFACTOR = 170,	// float bits
	RS_BLENDOP = 171,
	RS_COUNT = 256			// size of a render state table
};

// Texture stage states (D3DTEXTURESTAGESTATETYPE)
enum TextureStageState : uint32_t
{
	TSS_COLOROP = 1,
	TSS_COLORARG1 = 2,
	TSS_COLORARG2 = 3,
	TSS_ALPHAOP = 4,
	TSS_ALPHAARG1 = 5,
	TSS_ALPHAARG2 = 6,
	TSS_BUMPENVMAT00 = 7,	// float bits
	TSS_BUMPENVMAT01 = 8,	// float bits
	TSS_BUMPENVMAT10 = 9,	// float bits
	TSS_BUMPENVMAT11 = 10,	// float bits
	TSS_TEXCOORDINDEX = 11,
	TSS_ADDRESSU = 13,
	TSS_ADDRESSV = 14,
	TSS_BORDERCOLOR = 15,
	TSS_MAGFILTER = 16,
	TSS_MINFILTER = 17,
	TSS_MIPFILTER = 18,
	TSS_MIPMAPLODBIAS = 19,	// float bits
	TSS_MAXMIPLEVEL = 20,
	TSS_MAXANISOTROPY = 21,
	TSS_BUMPENVLSCALE = 22,	// float bits
	TSS_BUMPENVLOFFSET = 23,	// float bits
	TSS_TEXTURETRANSFORMFLAGS = 24,
	TSS_ADDRESSW = 25,
	TSS_COLORARG0 = 26,
	TSS_ALPHAARG0 = 27,
	TSS_RESULTARG = 28,
	TSS_COUNT = 32			// size of a stage's table
};

enum { MAX_TEXTURE_STAGES = 8, MAX_LIGHTS = 8, MAX_CLIP_PLANES = 6, MAX_STREAMS = 1 };
/// D3D8's shader constant register files: vs.1.1 has 96 (c0-c95), ps.1.1-1.4
/// have 8 (c0-c7). Constant ranges beyond them are refused.
enum { MAX_VERTEX_SHADER_CONSTANTS = 96, MAX_PIXEL_SHADER_CONSTANTS = 8 };
/// The longest shader token array (a vertex declaration or a shader function)
/// a device takes, in 32-bit tokens: 256 KiB, far beyond vs.1.1's 128
/// instructions and ps.1.x's fewer, comments included (Device.h,
/// createVertexShader).
enum { MAX_SHADER_TOKENS = 65536 };
/// How deep buffer locks nest (Device.h, lockBuffer): a deeper lock fails.
enum { MAX_BUFFER_LOCKS = 16 };
/// The memory a device may hold for the resources created through it, by
/// default (Device.h, "Memory"): 256 MiB.
const uint64_t DEFAULT_MEMORY_BUDGET = uint64_t(256) << 20;

// D3DTEXTUREOP
enum TextureOp : uint32_t
{
	TOP_DISABLE = 1, TOP_SELECTARG1, TOP_SELECTARG2,
	TOP_MODULATE, TOP_MODULATE2X, TOP_MODULATE4X,
	TOP_ADD, TOP_ADDSIGNED, TOP_ADDSIGNED2X, TOP_SUBTRACT, TOP_ADDSMOOTH,
	TOP_BLENDDIFFUSEALPHA, TOP_BLENDTEXTUREALPHA, TOP_BLENDFACTORALPHA,
	TOP_BLENDTEXTUREALPHAPM, TOP_BLENDCURRENTALPHA,
	TOP_PREMODULATE, TOP_MODULATEALPHA_ADDCOLOR, TOP_MODULATECOLOR_ADDALPHA,
	TOP_MODULATEINVALPHA_ADDCOLOR, TOP_MODULATEINVCOLOR_ADDALPHA,
	TOP_BUMPENVMAP, TOP_BUMPENVMAPLUMINANCE, TOP_DOTPRODUCT3,
	TOP_MULTIPLYADD, TOP_LERP
};

// D3DTA_* texture arguments and modifiers
enum : uint32_t
{
	TA_SELECTMASK = 0x0f,
	TA_DIFFUSE = 0, TA_CURRENT = 1, TA_TEXTURE = 2, TA_TFACTOR = 3, TA_SPECULAR = 4, TA_TEMP = 5,
	TA_COMPLEMENT = 0x10, TA_ALPHAREPLICATE = 0x20
};

// D3DTSS_TCI_* texture coordinate generation (high word of TSS_TEXCOORDINDEX)
enum : uint32_t
{
	TCI_PASSTHRU = 0x00000, TCI_CAMERASPACENORMAL = 0x10000,
	TCI_CAMERASPACEPOSITION = 0x20000, TCI_CAMERASPACEREFLECTIONVECTOR = 0x30000
};

// D3DTEXTURETRANSFORMFLAGS
enum : uint32_t { TTFF_DISABLE = 0, TTFF_COUNT1 = 1, TTFF_COUNT2, TTFF_COUNT3, TTFF_COUNT4, TTFF_PROJECTED = 256 };

enum Blend : uint32_t
{
	BLEND_ZERO = 1, BLEND_ONE, BLEND_SRCCOLOR, BLEND_INVSRCCOLOR, BLEND_SRCALPHA, BLEND_INVSRCALPHA,
	BLEND_DESTALPHA, BLEND_INVDESTALPHA, BLEND_DESTCOLOR, BLEND_INVDESTCOLOR, BLEND_SRCALPHASAT,
	BLEND_BOTHSRCALPHA, BLEND_BOTHINVSRCALPHA
};
enum BlendOp : uint32_t { BLENDOP_ADD = 1, BLENDOP_SUBTRACT, BLENDOP_REVSUBTRACT, BLENDOP_MIN, BLENDOP_MAX };
enum Cmp : uint32_t { CMP_NEVER = 1, CMP_LESS, CMP_EQUAL, CMP_LESSEQUAL, CMP_GREATER, CMP_NOTEQUAL, CMP_GREATEREQUAL, CMP_ALWAYS };
enum StencilOp : uint32_t
{
	STENCILOP_KEEP = 1, STENCILOP_ZERO, STENCILOP_REPLACE, STENCILOP_INCRSAT, STENCILOP_DECRSAT,
	STENCILOP_INVERT, STENCILOP_INCR, STENCILOP_DECR
};
enum Cull : uint32_t { CULL_NONE = 1, CULL_CW, CULL_CCW };
enum Fill : uint32_t { FILL_POINT = 1, FILL_WIREFRAME, FILL_SOLID };
enum Shade : uint32_t { SHADE_FLAT = 1, SHADE_GOURAUD, SHADE_PHONG };
enum FogMode : uint32_t { FOG_NONE = 0, FOG_EXP, FOG_EXP2, FOG_LINEAR };
enum MaterialSource : uint32_t { MCS_MATERIAL = 0, MCS_COLOR1, MCS_COLOR2 };
enum TextureFilter : uint32_t { TEXF_NONE = 0, TEXF_POINT, TEXF_LINEAR, TEXF_ANISOTROPIC, TEXF_FLATCUBIC, TEXF_GAUSSIANCUBIC };
enum TextureAddress : uint32_t { TADDRESS_WRAP = 1, TADDRESS_MIRROR, TADDRESS_CLAMP, TADDRESS_BORDER, TADDRESS_MIRRORONCE };
enum : uint32_t { WRAP_U = 1, WRAP_V = 2, WRAP_W = 4 };
enum : uint32_t { COLORWRITE_RED = 1, COLORWRITE_GREEN = 2, COLORWRITE_BLUE = 4, COLORWRITE_ALPHA = 8 };

enum PrimitiveType : uint32_t
{
	PT_POINTLIST = 1, PT_LINELIST, PT_LINESTRIP, PT_TRIANGLELIST, PT_TRIANGLESTRIP, PT_TRIANGLEFAN
};

// D3DTRANSFORMSTATETYPE
enum TransformState : uint32_t
{
	TS_VIEW = 2, TS_PROJECTION = 3,
	TS_TEXTURE0 = 16, TS_TEXTURE7 = 23,
	TS_WORLD = 256
};

// D3DFVF_* flexible vertex format bits
enum : uint32_t
{
	FVF_RESERVED0 = 0x001,	// never set in an FVF code: SetVertexShader's shader handles have it (vertexShaderCode)
	FVF_POSITION_MASK = 0x00e,
	FVF_XYZ = 0x002, FVF_XYZRHW = 0x004,
	FVF_XYZB1 = 0x006, FVF_XYZB2 = 0x008, FVF_XYZB3 = 0x00a, FVF_XYZB4 = 0x00c, FVF_XYZB5 = 0x00e,
	FVF_NORMAL = 0x010, FVF_PSIZE = 0x020, FVF_DIFFUSE = 0x040, FVF_SPECULAR = 0x080,
	FVF_TEXCOUNT_MASK = 0xf00, FVF_TEXCOUNT_SHIFT = 8,
	FVF_LASTBETA_UBYTE4 = 0x1000
};
/// D3DFVF_TEXCOORDSIZEn(set): 2 floats is 0, 3 is 1, 4 is 2, 1 is 3.
constexpr uint32_t fvfTexCoordSize3(unsigned set) { return 1u << (set * 2 + 16); }
constexpr uint32_t fvfTexCoordSize4(unsigned set) { return 2u << (set * 2 + 16); }
constexpr uint32_t fvfTexCoordSize1(unsigned set) { return 3u << (set * 2 + 16); }
/// Floats in texture coordinate set SET of FVF.
unsigned fvfTexCoordFloats(uint32_t fvf, unsigned set);
/// Bytes per vertex of FVF (D3DXGetFVFVertexSize).
unsigned fvfStride(uint32_t fvf);

enum : uint32_t { CLEAR_TARGET = 1, CLEAR_ZBUFFER = 2, CLEAR_STENCIL = 4 };

enum : uint32_t
{
	LOCK_READONLY = 0x10, LOCK_NOSYSLOCK = 0x800, LOCK_NOOVERWRITE = 0x1000, LOCK_DISCARD = 0x2000,
	LOCK_NO_DIRTY_UPDATE = 0x8000
};

enum : uint32_t
{
	USAGE_RENDERTARGET = 0x1, USAGE_DEPTHSTENCIL = 0x2, USAGE_WRITEONLY = 0x8,
	USAGE_SOFTWAREPROCESSING = 0x10, USAGE_DONOTCLIP = 0x20, USAGE_POINTS = 0x40,
	USAGE_NPATCHES = 0x100, USAGE_DYNAMIC = 0x200
};

enum Pool : uint32_t { POOL_DEFAULT = 0, POOL_MANAGED, POOL_SYSTEMMEM };

enum LightType : uint32_t { LIGHT_POINT = 1, LIGHT_SPOT, LIGHT_DIRECTIONAL };

// D3DPTFILTERCAPS_* (Caps::textureFilterCaps)
enum : uint32_t
{
	FILTERCAPS_MINFPOINT = 0x100, FILTERCAPS_MINFLINEAR = 0x200, FILTERCAPS_MINFANISOTROPIC = 0x400,
	FILTERCAPS_MIPFPOINT = 0x10000, FILTERCAPS_MIPFLINEAR = 0x20000,
	FILTERCAPS_MAGFPOINT = 0x1000000, FILTERCAPS_MAGFLINEAR = 0x2000000, FILTERCAPS_MAGFANISOTROPIC = 0x4000000
};

// ---------------------------------------------------------------------------
// Plain data

struct Color4 { float r, g, b, a; };
struct Vec3 { float x, y, z; };

/// Row-major 4x4 matrix with D3D's row-vector convention (v' = v * M), the
/// layout of D3DMATRIX and of WWMath's Matrix4x4 after the wrapper's transpose.
struct Matrix4
{
	float m[4][4];
	static Matrix4 identity();
};
Matrix4 operator*(const Matrix4 &a, const Matrix4 &b);

struct Viewport { uint32_t x, y, width, height; float minZ, maxZ; };	// D3DVIEWPORT8
struct Material { Color4 diffuse, ambient, specular, emissive; float power; };	// D3DMATERIAL8
struct Light	// D3DLIGHT8
{
	LightType type;
	Color4 diffuse, specular, ambient;
	Vec3 position, direction;
	float range, falloff, attenuation0, attenuation1, attenuation2, theta, phi;
};
struct Rect { int32_t left, top, right, bottom; };	// RECT
struct Box { uint32_t left, top, right, bottom, front, back; };	// D3DBOX

/// What a backend can do: the fields of D3DCAPS8 that DX8Caps and the device
/// code read. The engine chooses its paths from these (W3DShaderManager::
/// getChipset: a pixel shader version of 0 selects the fixed-function terrain
/// and water paths).
struct Caps
{
	unsigned maxTextureWidth, maxTextureHeight, maxVolumeExtent;
	unsigned maxSimultaneousTextures, maxTextureBlendStages;
	unsigned maxActiveLights, maxUserClipPlanes, maxVertexBlendMatrices;
	unsigned maxPrimitiveCount, maxVertexIndex, maxStreams;
	unsigned maxStreamStride;	// MaxStreamStride: the largest vertex stride a draw may use
	unsigned vertexShaderVersion, pixelShaderVersion;	// D3DVS_VERSION / D3DPS_VERSION encoding, 0 = none
	unsigned maxAnisotropy;
	float maxPointSize;
	bool cubeMaps, volumeMaps, mipCubeMaps, mipVolumeMaps;
	bool bumpEnvMap, bumpEnvMapLuminance, dotProduct3;
	bool hardwareTransformAndLight, fogRange, fogTable, fogVertex;
	bool zBias, wBuffer, separateAlphaBlendOps;
	uint32_t textureOpCaps;	// bit (1 << (op - 1)) per supported TextureOp (D3DTEXOPCAPS_* order)
	// Further fields the engine reads (dx8caps.cpp, texturefilter.cpp,
	// textureloader.cpp, W3DScene.cpp, W3DVolumetricShadow.cpp):
	uint32_t textureFilterCaps;		// TextureFilterCaps: FILTERCAPS_* (the texture filter settings choose by them)
	unsigned maxTextureAspectRatio;	// MaxTextureAspectRatio, 0 for no limit (the texture loader widens to it)
	bool colorWriteEnable;			// PrimitiveMiscCaps & D3DPMISCCAPS_COLORWRITEENABLE (shadow volumes, W3DScene)
	bool fullscreenGamma;			// Caps2 & D3DCAPS2_FULLSCREENGAMMA (the gamma ramp is used)
	bool nPatches;					// DevCaps & D3DDEVCAPS_NPATCHES
	bool wFog;						// RasterCaps & D3DPRASTERCAPS_WFOG: table fog on w for perspective projections
};

/// D3DADAPTER_IDENTIFIER8's fields the engine reads (getChipset matches the
/// vendor and device ids).
struct AdapterIdentity
{
	char driver[64];
	char description[128];
	uint32_t vendorId, deviceId, subSysId, revision;
	uint64_t driverVersion;
};

struct DisplayMode { uint32_t width, height, refreshRate; Format format; };

struct PresentParams
{
	uint32_t backBufferWidth, backBufferHeight;
	Format backBufferFormat;
	DepthFormat depthFormat;	// ZFMT_UNKNOWN: no depth buffer
	bool windowed;
	uint32_t swapInterval;
	void *window;				// the platform window (an SDL_Window, an HWND); unused offscreen
};

enum DeviceStatus { STATUS_OK, STATUS_LOST, STATUS_NOT_RESET };

struct GammaRamp { uint16_t red[256], green[256], blue[256]; };

// ---------------------------------------------------------------------------
// Resources. Handles are small integers in creation order (0 is null), so a
// recorded stream is the same from run to run.

enum class TextureType : uint32_t { Texture2D, Cube, Volume };

struct TextureHandle { uint32_t id; bool valid() const { return id != 0; } };
struct BufferHandle { uint32_t id; bool valid() const { return id != 0; } };
struct ShaderHandle { uint32_t id; bool valid() const { return id != 0; } };

// D3D8's SetVertexShader(DWORD), and DX8Wrapper::Set_Vertex_Shader and its
// Vertex_Shader member above it, carry an FVF code or a vertex shader handle
// in one DWORD. FVF codes never have bit 0 (FVF_RESERVED0) set; D3D8 runtimes
// hand out handles that cannot be FVF codes (DXVK's d3d8: (index << 1) | 1;
// Wine's: a range above 0xF0000000). A D3D8 adapter must give the engine
// these codes, never a ShaderHandle's id, which is a small integer in creation
// order and equals FVF codes (id 2 is FVF_XYZ, 4 is FVF_XYZRHW).
constexpr uint32_t vertexShaderCode(ShaderHandle h) { return (h.id << 1) | FVF_RESERVED0; }
constexpr bool isVertexShaderCode(uint32_t code) { return (code & FVF_RESERVED0) != 0; }
constexpr ShaderHandle vertexShaderFromCode(uint32_t code) { return ShaderHandle{ code >> 1 }; }
inline bool operator==(TextureHandle a, TextureHandle b) { return a.id == b.id; }
inline bool operator==(BufferHandle a, BufferHandle b) { return a.id == b.id; }
inline bool operator==(ShaderHandle a, ShaderHandle b) { return a.id == b.id; }

struct TextureDesc
{
	TextureType type;
	uint32_t width, height, depth;	// depth: volume textures only (1 otherwise)
	uint32_t levels;					// 0 = the full chain
	Format format;					// FMT_UNKNOWN for a depth-stencil surface
	DepthFormat depthFormat;			// depth-stencil surfaces (USAGE_DEPTHSTENCIL)
	uint32_t usage;					// USAGE_*
	Pool pool;
};

enum class BufferKind : uint32_t { Vertex, Index16, Index32 };

struct BufferDesc
{
	BufferKind kind;
	uint32_t size;		// bytes
	uint32_t usage;		// USAGE_*
	uint32_t fvf;		// vertex buffers: the FVF the buffer was created with (may be 0)
	Pool pool;
};

/// A locked texture level region: data points at the region's first texel (or
/// 4x4 block), pitch is the bytes between rows (block rows when compressed),
/// slicePitch between the slices of a volume.
struct LockedBox
{
	void *data;
	uint32_t pitch, slicePitch;
};

// Names for logs (the D3D8 enumerator names without the D3D prefix).
const char *renderStateName(uint32_t state);
const char *textureStageStateName(uint32_t state);
const char *textureOpName(uint32_t op);
const char *primitiveTypeName(uint32_t type);

} // namespace rb
