// The native Direct3D 8 compatibility shim (Core/Libraries/Source/RenderBackend/
// D3D8Shim; docs/renderer-backend-design.md, "The D3D8 compatibility shim"):
//
//   native_d3d8_shim_test --unit                  every adapter method's return codes,
//                                                 reference counts and state semantics
//   native_d3d8_shim_test --composite --golden F  the render backend's composite scene
//                                                 issued as D3D8 calls through the shim:
//                                                 image AND command stream equal to the pins
//   native_d3d8_shim_test --wrapper               DX8Wrapper's D3D8 call sequence (Init,
//                                                 Enumerate_Devices, Set_Render_Device,
//                                                 Create_Device, Begin_Scene, Clear, Draw,
//                                                 End_Scene, Reset_Device, Shutdown) drawing
//                                                 a triangle whose pixels are worked out by hand
//
// The expectations are D3D8's as documented (and Wine's d3d8 where the
// documentation is silent, said at the check): return codes, the default
// render and stage states, lock pairing, reference counts. A failed check
// prints FAIL; the exit status is the number of failures.

#include "D3D8Shim/Shim.h"
#include "d3d8.h"
#include "d3dx8.h"
#include "windows.h"
#include <io.h>

#include "alloc_inject.h"

#include "RenderBackend/Recorder.h"
#if defined(RTS_D3D8_SHIM_TEST_GL)
#include "RenderBackend/GL.h"
#include "macos_test_windows.h"
#include <SDL3/SDL.h>
#endif
#include "RenderBackend/Software.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <new>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// Every operator new of the test (and of the shim, linked in) goes through
// alloc_inject.cpp: a test can refuse single allocations above a limit
// (std::bad_alloc, as a failed allocation would) and read the largest request
// made, to show that a file's claimed size is checked before anything is
// allocated for it; --inject (d3d8_shim_inject.cpp) fails each allocation of
// every creation path in turn.
int runInjection();
int runFreshFontInjection(size_t n);
int runFreshFontScenario();
void setInjectionSelf(const char *argv0);
bool injectionSkipped();

namespace
{

int s_failures = 0;

void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		++s_failures;
}

DWORD bitsOf(float f)
{
	DWORD v;
	std::memcpy(&v, &f, 4);
	return v;
}

HWND fakeWindow()
{
	static int window;
	return reinterpret_cast<HWND>(&window);
}

/// An IUnknown that counts its references: put in a resource's private data
/// (D3DSPD_IUNKNOWN), it is released when the resource is destroyed.
struct Tracker : IUnknown
{
	ULONG refs = 1;
	int destroyed = 0;	// how often the count reached 0 (an object would be gone)
	HRESULT QueryInterface(REFIID, void **object) override { *object = nullptr; return E_NOINTERFACE; }
	ULONG AddRef() override { return ++refs; }
	ULONG Release() override
	{
		if (--refs == 0)
			++destroyed;
		return refs;
	}
};
const GUID kTrackerGuid = { 0x12345678, 0x1234, 0x5678, { 1, 2, 3, 4, 5, 6, 7, 8 } };

/// A software device recorded: what the composite test of
/// native_render_backend draws on (16 x 16, then a reset to the scene's size).
struct RecordedSoftware
{
	std::unique_ptr<rb::SoftwareDevice> device;
	RecordedSoftware() : device(rb::createSoftwareDevice(16, 16)) {}
};
struct OwningRecorder : RecordedSoftware, rb::Recorder
{
	OwningRecorder() : RecordedSoftware(), rb::Recorder(*device) {}
};

ULONG refCount(IUnknown *u)
{
	u->AddRef();
	return u->Release();
}

D3DPRESENT_PARAMETERS windowed(UINT w, UINT h, D3DFORMAT back = D3DFMT_A8R8G8B8, D3DFORMAT depth = D3DFMT_D24S8)
{
	D3DPRESENT_PARAMETERS p;
	std::memset(&p, 0, sizeof(p));
	p.BackBufferWidth = w;
	p.BackBufferHeight = h;
	p.BackBufferFormat = back;
	p.BackBufferCount = 1;
	p.SwapEffect = D3DSWAPEFFECT_DISCARD;
	p.hDeviceWindow = fakeWindow();
	p.Windowed = TRUE;
	p.EnableAutoDepthStencil = depth != D3DFMT_UNKNOWN;
	p.AutoDepthStencilFormat = depth;
	return p;
}

/// The default configuration: software devices, an 800 x 600 adapter.
void defaultConfig()
{
	d3d8shim::setConfig(d3d8shim::Config());
}

IDirect3DDevice8 *createDevice(IDirect3D8 *d3d, UINT w, UINT h, D3DFORMAT back = D3DFMT_A8R8G8B8, D3DFORMAT depth = D3DFMT_D24S8)
{
	D3DPRESENT_PARAMETERS p = windowed(w, h, back, depth);
	IDirect3DDevice8 *dev = nullptr;
	if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev)))
		return nullptr;
	return dev;
}

// D3D8's default render states after CreateDevice / Reset (with an automatic
// depth buffer): the SDK documentation's defaults, worked out by hand.
// D3DRS_POINTSIZE_MIN is 0 (Wine's d3d8 sets it to 0 at creation and reset
// over wined3d's 1.0f; its stateblock test expects 0), D3DRS_POINTSIZE_MAX
// the device's D3DCAPS8::MaxPointSize (wined3d's default: the device's
// limit), 1.0 for the software device. Not listed (not pinned):
// D3DRS_SOFTWAREVERTEXPROCESSING.
const std::map<DWORD, DWORD> &defaultRenderStates()
{
	static const std::map<DWORD, DWORD> states = {
		{ D3DRS_ZENABLE, D3DZB_TRUE }, { D3DRS_FILLMODE, D3DFILL_SOLID }, { D3DRS_SHADEMODE, D3DSHADE_GOURAUD },
		{ D3DRS_LINEPATTERN, 0 }, { D3DRS_ZWRITEENABLE, TRUE }, { D3DRS_ALPHATESTENABLE, FALSE }, { D3DRS_LASTPIXEL, TRUE },
		{ D3DRS_SRCBLEND, D3DBLEND_ONE }, { D3DRS_DESTBLEND, D3DBLEND_ZERO }, { D3DRS_CULLMODE, D3DCULL_CCW },
		{ D3DRS_ZFUNC, D3DCMP_LESSEQUAL }, { D3DRS_ALPHAREF, 0 }, { D3DRS_ALPHAFUNC, D3DCMP_ALWAYS },
		{ D3DRS_DITHERENABLE, FALSE }, { D3DRS_ALPHABLENDENABLE, FALSE }, { D3DRS_FOGENABLE, FALSE },
		{ D3DRS_SPECULARENABLE, FALSE }, { D3DRS_ZVISIBLE, 0 }, { D3DRS_FOGCOLOR, 0 }, { D3DRS_FOGTABLEMODE, D3DFOG_NONE },
		{ D3DRS_FOGSTART, bitsOf(0.0f) }, { D3DRS_FOGEND, bitsOf(1.0f) }, { D3DRS_FOGDENSITY, bitsOf(1.0f) },
		{ D3DRS_EDGEANTIALIAS, FALSE }, { D3DRS_ZBIAS, 0 }, { D3DRS_RANGEFOGENABLE, FALSE }, { D3DRS_STENCILENABLE, FALSE },
		{ D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP }, { D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP },
		{ D3DRS_STENCILPASS, D3DSTENCILOP_KEEP }, { D3DRS_STENCILFUNC, D3DCMP_ALWAYS }, { D3DRS_STENCILREF, 0 },
		{ D3DRS_STENCILMASK, 0xffffffff }, { D3DRS_STENCILWRITEMASK, 0xffffffff }, { D3DRS_TEXTUREFACTOR, 0xffffffff },
		{ D3DRS_WRAP0, 0 }, { D3DRS_WRAP1, 0 }, { D3DRS_WRAP2, 0 }, { D3DRS_WRAP3, 0 }, { D3DRS_WRAP4, 0 },
		{ D3DRS_WRAP5, 0 }, { D3DRS_WRAP6, 0 }, { D3DRS_WRAP7, 0 }, { D3DRS_CLIPPING, TRUE }, { D3DRS_LIGHTING, TRUE },
		{ D3DRS_AMBIENT, 0 }, { D3DRS_FOGVERTEXMODE, D3DFOG_NONE }, { D3DRS_COLORVERTEX, TRUE },
		{ D3DRS_LOCALVIEWER, TRUE }, { D3DRS_NORMALIZENORMALS, FALSE }, { D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1 },
		{ D3DRS_SPECULARMATERIALSOURCE, D3DMCS_COLOR2 }, { D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_MATERIAL },
		{ D3DRS_EMISSIVEMATERIALSOURCE, D3DMCS_MATERIAL }, { D3DRS_VERTEXBLEND, D3DVBF_DISABLE },
		{ D3DRS_CLIPPLANEENABLE, 0 }, { D3DRS_POINTSIZE, bitsOf(1.0f) }, { D3DRS_POINTSPRITEENABLE, FALSE },
		{ D3DRS_POINTSCALEENABLE, FALSE }, { D3DRS_POINTSCALE_A, bitsOf(1.0f) }, { D3DRS_POINTSCALE_B, bitsOf(0.0f) },
		{ D3DRS_POINTSCALE_C, bitsOf(0.0f) }, { D3DRS_MULTISAMPLEANTIALIAS, TRUE }, { D3DRS_MULTISAMPLEMASK, 0xffffffff },
		{ D3DRS_PATCHEDGESTYLE, D3DPATCHEDGE_DISCRETE }, { D3DRS_PATCHSEGMENTS, bitsOf(1.0f) },
		{ D3DRS_DEBUGMONITORTOKEN, D3DDMT_ENABLE }, { D3DRS_POINTSIZE_MAX, bitsOf(1.0f) }, { D3DRS_POINTSIZE_MIN, bitsOf(0.0f) },
		{ D3DRS_INDEXEDVERTEXBLENDENABLE, FALSE }, { D3DRS_COLORWRITEENABLE, 0xf }, { D3DRS_TWEENFACTOR, bitsOf(0.0f) },
		{ D3DRS_BLENDOP, D3DBLENDOP_ADD }, { D3DRS_POSITIONORDER, D3DORDER_CUBIC }, { D3DRS_NORMALORDER, D3DORDER_LINEAR },
	};
	return states;
}

DWORD defaultStageState(DWORD stage, DWORD type)
{
	switch (type)
	{
	case D3DTSS_COLOROP: return stage == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
	case D3DTSS_ALPHAOP: return stage == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
	case D3DTSS_COLORARG1: case D3DTSS_ALPHAARG1: return D3DTA_TEXTURE;
	case D3DTSS_COLORARG2: case D3DTSS_ALPHAARG2: return D3DTA_CURRENT;
	case D3DTSS_COLORARG0: case D3DTSS_ALPHAARG0: case D3DTSS_RESULTARG: return D3DTA_CURRENT;
	case D3DTSS_TEXCOORDINDEX: return stage;
	case D3DTSS_ADDRESSU: case D3DTSS_ADDRESSV: case D3DTSS_ADDRESSW: return D3DTADDRESS_WRAP;
	case D3DTSS_MAGFILTER: case D3DTSS_MINFILTER: return D3DTEXF_POINT;
	case D3DTSS_MIPFILTER: return D3DTEXF_NONE;
	case D3DTSS_MAXANISOTROPY: return 1;
	default: return 0;	// bump matrix and offsets, border color, LOD bias, max mip level, transform flags
	}
}

bool defaultStatesHold(IDirect3DDevice8 *dev)
{
	bool ok = true;
	for (const auto &s : defaultRenderStates())
	{
		DWORD v = 0xdeadbeef;
		if (FAILED(dev->GetRenderState(D3DRENDERSTATETYPE(s.first), &v)) || v != s.second)
		{
			std::printf("     render state %u: %08x, expected %08x\n", s.first, v, s.second);
			ok = false;
		}
	}
	for (DWORD stage = 0; stage < 8; ++stage)
		for (DWORD t = 1; t <= 28; ++t)
		{
			if (t == 12)
				continue;
			DWORD v = 0xdeadbeef;
			if (FAILED(dev->GetTextureStageState(stage, D3DTEXTURESTAGESTATETYPE(t), &v)) || v != defaultStageState(stage, t))
			{
				std::printf("     stage %u state %u: %08x, expected %08x\n", stage, t, v, defaultStageState(stage, t));
				ok = false;
			}
		}
	D3DMATRIX m;
	for (DWORD t : { DWORD(D3DTS_VIEW), DWORD(D3DTS_PROJECTION), DWORD(D3DTS_TEXTURE0), DWORD(D3DTS_TEXTURE7), DWORD(256) })
	{
		if (FAILED(dev->GetTransform(D3DTRANSFORMSTATETYPE(t), &m)))
			ok = false;
		for (int i = 0; i < 4; ++i)
			for (int j = 0; j < 4; ++j)
				ok = ok && m.m[i][j] == (i == j ? 1.0f : 0.0f);
	}
	D3DMATERIAL8 mat;
	const D3DMATERIAL8 zero = {};
	ok = ok && SUCCEEDED(dev->GetMaterial(&mat)) && std::memcmp(&mat, &zero, sizeof(mat)) == 0;
	D3DLIGHT8 light;
	ok = ok && dev->GetLight(0, &light) == D3DERR_INVALIDCALL;	// never set
	return ok;
}

// --- Unit tests -------------------------------------------------------------------

void testEntryPoints()
{
	std::printf("-- entry points\n");
	check(Direct3DCreate8(100) == nullptr, "Direct3DCreate8 refuses an SDK version other than 8.0's (120) and 8.1's (220)");
	HMODULE lib = LoadLibrary("D3D8.DLL");
	check(lib != nullptr, "LoadLibrary(\"D3D8.DLL\") is the shim");
	typedef IDirect3D8 *(WINAPI * Create)(UINT);
	const Create create = reinterpret_cast<Create>(GetProcAddress(lib, "Direct3DCreate8"));
	check(create == &Direct3DCreate8, "GetProcAddress(D3D8.DLL, \"Direct3DCreate8\") is the shim's");
	check(GetProcAddress(lib, "Direct3DCreate9") == nullptr, "and nothing else");
	check(LoadLibrary("c:\\windows\\system32\\d3d8.dll") == lib, "with a directory and in lower case too");
	check(FreeLibrary(lib) == TRUE, "FreeLibrary");
	IDirect3D8 *d3d = create(D3D_SDK_VERSION);
	check(d3d && refCount(d3d) == 1, "Direct3DCreate8: one reference");
	IUnknown *u = nullptr;
	check(d3d->QueryInterface(IID_IDirect3D8, reinterpret_cast<void **>(&u)) == S_OK && u == d3d && refCount(d3d) == 2,
		"QueryInterface(IID_IDirect3D8) adds a reference");
	u->Release();
	check(d3d->QueryInterface(IID_IDirect3DDevice8, reinterpret_cast<void **>(&u)) == E_NOINTERFACE && !u,
		"QueryInterface of another interface: E_NOINTERFACE, null");
	check(d3d->Release() == 0, "the last Release returns 0");
}

void testAdapter()
{
	std::printf("-- IDirect3D8: adapter queries\n");
	d3d8shim::Config cfg;
	D3DDISPLAYMODE modes[] = { { 800, 600, 60, D3DFMT_X8R8G8B8 }, { 1024, 768, 60, D3DFMT_X8R8G8B8 }, { 640, 480, 60, D3DFMT_R5G6B5 } };
	cfg.modes.assign(modes, modes + 3);
	d3d8shim::setConfig(cfg);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	check(d3d->GetAdapterCount() == 1, "GetAdapterCount: 1");
	D3DADAPTER_IDENTIFIER8 id;
	check(d3d->GetAdapterIdentifier(0, D3DENUM_NO_WHQL_LEVEL, &id) == D3D_OK && std::strcmp(id.Driver, "rb_software") == 0
		&& id.VendorId == 0 && id.DriverVersion.LowPart == 1 && id.DriverVersion.HighPart == 0,
		"GetAdapterIdentifier: the backend's identity (driver, vendor 0, version)");
	check(d3d->GetAdapterIdentifier(1, 0, &id) == D3DERR_INVALIDCALL && d3d->GetAdapterIdentifier(0, 0, nullptr) == D3DERR_INVALIDCALL,
		"GetAdapterIdentifier: adapter 1 or a null pointer: D3DERR_INVALIDCALL");
	// The detail level's chipset class (batch 41): the GL device on a GPU is
	// hardware, the GL device on a software rasterizer and the software
	// device are not (renderer strings as the drivers here report them).
	{
		struct Case
		{
			const char *driver, *description;
			bool hardware;
		};
		const Case cases[] = {
			{ "rb_gl", "Render backend OpenGL (NVIDIA GeForce RTX 4090/PCIe/SSE2)", true },
			{ "rb_gl", "Render backend OpenGL (AMD Radeon RX 7900 XTX (radeonsi, navi31, LLVM 19.1.7, DRM 3.61, 6.12.1))", true },
			{ "rb_gl", "Render backend OpenGL (Mesa Intel(R) Graphics (RPL-S))", true },
			{ "rb_gl", "Render backend OpenGL (Apple M2)", true },
			{ "rb_gl", "Render backend OpenGL (llvmpipe (LLVM 19.1.7, 256 bits))", false },
			{ "rb_gl", "Render backend OpenGL (LLVMPIPE (LLVM 15.0.0, 128 bits))", false },
			{ "rb_gl", "Render backend OpenGL (softpipe)", false },
			{ "rb_gl", "Render backend OpenGL (Software Rasterizer)", false },
			{ "rb_gl", "Render backend OpenGL (zink Vulkan 1.3(llvmpipe (LLVM 19.1.7, 256 bits) (MESA_LLVMPIPE)))", false },
			{ "rb_gl", "Render backend OpenGL ()", false },
			{ "rb_gl", "OpenGL (NVIDIA GeForce RTX 4090)", false },
			{ "rb_software", "Render backend software reference device", false },
			{ "rb_software", "Render backend OpenGL (NVIDIA GeForce RTX 4090/PCIe/SSE2)", false },
			{ id.Driver, id.Description, false },
			{ nullptr, "Render backend OpenGL (NVIDIA)", false },
			{ "rb_gl", nullptr, false },
		};
		int wrong = 0;
		std::string first;
		for (const Case &c : cases)
			if (d3d8shim::hardwareRenderer(c.driver, c.description) != c.hardware && !wrong++)
				first = std::string(c.description ? c.description : "(null)");
		const std::string what = "hardwareRenderer: GPUs' GL renderers hardware, llvmpipe / softpipe / swrast / zink-on-llvmpipe and the software "
			"device not (" + std::to_string(wrong) + " wrong" + (wrong ? ", first " + first : std::string()) + ")";
		check(wrong == 0, what.c_str());
		// The test renderer (batch 41b) names the OpenGL device's renderer
		// only: the software device's identifier is unchanged.
		d3d8shim::setTestAdapterRenderer("NVIDIA GeForce RTX 3090/PCIe/SSE2");
		D3DADAPTER_IDENTIFIER8 hooked;
		const bool same = d3d->GetAdapterIdentifier(0, 0, &hooked) == D3D_OK && std::strcmp(hooked.Description, id.Description) == 0;
		d3d8shim::setTestAdapterRenderer(nullptr);
		check(same, "setTestAdapterRenderer leaves the software device's description");
	}
	check(d3d->GetAdapterModeCount(0) == 3 && d3d->GetAdapterModeCount(1) == 0, "GetAdapterModeCount: the configured modes; 0 for adapter 1");
	D3DDISPLAYMODE m;
	check(d3d->EnumAdapterModes(0, 1, &m) == D3D_OK && m.Width == 1024 && m.Height == 768 && m.Format == D3DFMT_X8R8G8B8,
		"EnumAdapterModes: mode 1");
	check(d3d->EnumAdapterModes(0, 3, &m) == D3DERR_INVALIDCALL && d3d->EnumAdapterModes(0, 0, nullptr) == D3DERR_INVALIDCALL,
		"EnumAdapterModes past the count or into null: D3DERR_INVALIDCALL");
	check(d3d->GetAdapterDisplayMode(0, &m) == D3D_OK && m.Width == 800 && m.Format == D3DFMT_X8R8G8B8,
		"GetAdapterDisplayMode: the first mode");
	check(d3d->CheckDeviceType(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, TRUE) == D3D_OK,
		"CheckDeviceType: A8R8G8B8 back buffer on the X8R8G8B8 desktop, windowed");
	check(d3d->CheckDeviceType(0, D3DDEVTYPE_HAL, D3DFMT_R5G6B5, D3DFMT_R5G6B5, TRUE) == D3DERR_NOTAVAILABLE,
		"CheckDeviceType: windowed on a format other than the desktop's: D3DERR_NOTAVAILABLE");
	check(d3d->CheckDeviceType(0, D3DDEVTYPE_HAL, D3DFMT_R5G6B5, D3DFMT_R5G6B5, FALSE) == D3D_OK,
		"CheckDeviceType: fullscreen R5G6B5 (a mode has it)");
	check(d3d->CheckDeviceType(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_R5G6B5, FALSE) == D3DERR_NOTAVAILABLE,
		"CheckDeviceType: a back buffer format the display format does not allow");
	check(d3d->CheckDeviceType(0, D3DDEVTYPE_REF, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE) == D3DERR_NOTAVAILABLE
		&& d3d->CheckDeviceType(1, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRUE) == D3DERR_INVALIDCALL,
		"CheckDeviceType: no reference rasterizer; adapter 1 invalid");
	check(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_DXT5) == D3D_OK
		&& d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_X8L8V8U8) == D3D_OK,
		"CheckDeviceFormat: DXT5 and X8L8V8U8 textures");
	check(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_Q8W8V8U8) == D3DERR_NOTAVAILABLE
		&& d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_V16U16) == D3DERR_NOTAVAILABLE,
		"CheckDeviceFormat: formats without an rb::Format (Q8W8V8U8, V16U16): D3DERR_NOTAVAILABLE (the design's policy)");
	check(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8) == D3D_OK
		&& d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE, D3DFMT_DXT1) == D3DERR_NOTAVAILABLE,
		"CheckDeviceFormat: A8R8G8B8 render targets yes, DXT1 no");
	check(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D24S8) == D3D_OK
		&& d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, D3DFMT_D24S8) == D3DERR_NOTAVAILABLE,
		"CheckDeviceFormat: D24S8 depth surfaces yes, depth textures no");
	check(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, 0, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8) == D3DERR_NOTAVAILABLE,
		"CheckDeviceFormat: an adapter format no mode has (A8R8G8B8 is not a display format)");
	check(d3d->CheckDeviceMultiSampleType(0, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, TRUE, D3DMULTISAMPLE_NONE) == D3D_OK
		&& d3d->CheckDeviceMultiSampleType(0, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, TRUE, D3DMULTISAMPLE_4_SAMPLES) == D3DERR_NOTAVAILABLE
		&& d3d->CheckDeviceMultiSampleType(0, D3DDEVTYPE_HAL, D3DFMT_A8R8G8B8, TRUE, D3DMULTISAMPLE_TYPE(1)) == D3DERR_INVALIDCALL,
		"CheckDeviceMultiSampleType: none only; 1 sample is no D3DMULTISAMPLE_TYPE");
	check(d3d->CheckDepthStencilMatch(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_D24S8) == D3D_OK
		&& d3d->CheckDepthStencilMatch(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_A8R8G8B8) == D3DERR_NOTAVAILABLE,
		"CheckDepthStencilMatch");
	D3DCAPS8 caps;
	const rb::Caps rc = rb::softwareDefaultCaps();
	check(d3d->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps) == D3D_OK && caps.DeviceType == D3DDEVTYPE_HAL
		&& caps.MaxTextureWidth == rc.maxTextureWidth && caps.MaxSimultaneousTextures == rc.maxSimultaneousTextures
		&& caps.MaxTextureBlendStages == rc.maxTextureBlendStages && caps.TextureOpCaps == rc.textureOpCaps
		&& caps.TextureFilterCaps == rc.textureFilterCaps && caps.VertexShaderVersion == rc.vertexShaderVersion
		&& caps.PixelShaderVersion == rc.pixelShaderVersion && caps.MaxStreamStride == rc.maxStreamStride
		&& caps.MaxActiveLights == rc.maxActiveLights && caps.MaxPrimitiveCount == rc.maxPrimitiveCount,
		"GetDeviceCaps: D3DCAPS8 from rb::Caps field by field");
	check(((caps.TextureCaps & D3DPTEXTURECAPS_CUBEMAP) != 0) == rc.cubeMaps
		&& ((caps.TextureCaps & D3DPTEXTURECAPS_VOLUMEMAP) != 0) == rc.volumeMaps
		&& ((caps.PrimitiveMiscCaps & D3DPMISCCAPS_COLORWRITEENABLE) != 0) == rc.colorWriteEnable
		&& ((caps.RasterCaps & D3DPRASTERCAPS_WFOG) != 0) == rc.wFog
		&& ((caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) != 0) == rc.hardwareTransformAndLight
		&& ((caps.Caps2 & D3DCAPS2_FULLSCREENGAMMA) != 0) == rc.fullscreenGamma && !(caps.TextureCaps & D3DPTEXTURECAPS_POW2),
		"GetDeviceCaps: the flag fields DX8Caps reads, from rb::Caps; no power-of-two restriction");
	check(d3d->GetDeviceCaps(0, D3DDEVTYPE_REF, &caps) == D3DERR_NOTAVAILABLE && d3d->GetDeviceCaps(0, D3DDEVTYPE_HAL, nullptr) == D3DERR_INVALIDCALL,
		"GetDeviceCaps: REF not available, null invalid");
	check(d3d->GetAdapterMonitor(0) == nullptr, "GetAdapterMonitor: no monitor handle natively");
	check(d3d->RegisterSoftwareDevice(nullptr) == D3DERR_NOTAVAILABLE, "RegisterSoftwareDevice: not available");
	d3d->Release();
	defaultConfig();
}

void testCreateDevice()
{
	std::printf("-- IDirect3D8::CreateDevice parameter checks\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = reinterpret_cast<IDirect3DDevice8 *>(1);
	D3DPRESENT_PARAMETERS p = windowed(64, 48);
	check(d3d->CreateDevice(1, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev) == D3DERR_INVALIDCALL
		&& dev == nullptr, "adapter 1: D3DERR_INVALIDCALL, the out pointer nulled");
	check(d3d->CreateDevice(0, D3DDEVTYPE_REF, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev) == D3DERR_NOTAVAILABLE,
		"D3DDEVTYPE_REF: D3DERR_NOTAVAILABLE");
	check(d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), 0, &p, &dev) == D3DERR_INVALIDCALL
		&& d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(),
			   D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING, &p, &dev) == D3DERR_INVALIDCALL,
		"no vertex processing flag, or two: D3DERR_INVALIDCALL");
	{
		// Hardware vertex processing needs D3DDEVCAPS_HWTRANSFORMANDLIGHT: a
		// backend whose caps say no refuses it.
		d3d8shim::Config cfg;
		cfg.factory = [](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
			rb::Caps caps = rb::softwareDefaultCaps();
			caps.hardwareTransformAndLight = false;
			std::unique_ptr<rb::SoftwareDevice> d = rb::createSoftwareDevice(params.backBufferWidth, params.backBufferHeight, &caps);
			if (d && params.backBufferFormat != rb::FMT_A8R8G8B8 && !d->reset(params))
				return nullptr;
			return std::unique_ptr<rb::Device>(std::move(d));
		};
		d3d8shim::setConfig(cfg);
		IDirect3D8 *noTnl = Direct3DCreate8(D3D_SDK_VERSION);
		D3DPRESENT_PARAMETERS q = windowed(64, 48);
		check(noTnl->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_HARDWARE_VERTEXPROCESSING, &q, &dev) == D3DERR_INVALIDCALL
			&& noTnl->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_MIXED_VERTEXPROCESSING, &q, &dev) == D3DERR_INVALIDCALL,
			"hardware or mixed vertex processing without D3DDEVCAPS_HWTRANSFORMANDLIGHT: D3DERR_INVALIDCALL");
		check(noTnl->Release() == 0, "(that IDirect3D8 released)");
		defaultConfig();
	}
	check(d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, nullptr, &dev) == D3DERR_INVALIDCALL
		&& d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, nullptr) == D3DERR_INVALIDCALL,
		"null parameters or out pointer: D3DERR_INVALIDCALL");
	struct Bad { const char *what; void (*edit)(D3DPRESENT_PARAMETERS &); };
	const Bad bad[] = {
		{ "BackBufferCount 4", [](D3DPRESENT_PARAMETERS &q) { q.BackBufferCount = 4; } },
		{ "multisampling", [](D3DPRESENT_PARAMETERS &q) { q.MultiSampleType = D3DMULTISAMPLE_2_SAMPLES; } },
		{ "swap effect 0", [](D3DPRESENT_PARAMETERS &q) { q.SwapEffect = D3DSWAPEFFECT(0); } },
		{ "COPY with two back buffers", [](D3DPRESENT_PARAMETERS &q) { q.SwapEffect = D3DSWAPEFFECT_COPY; q.BackBufferCount = 2; } },
		{ "windowed with a refresh rate", [](D3DPRESENT_PARAMETERS &q) { q.FullScreen_RefreshRateInHz = 60; } },
		{ "a windowed back buffer on another format", [](D3DPRESENT_PARAMETERS &q) { q.BackBufferFormat = D3DFMT_R5G6B5; } },
		{ "a depth format that is not one", [](D3DPRESENT_PARAMETERS &q) { q.AutoDepthStencilFormat = D3DFMT_A8R8G8B8; } },
		{ "an unknown present flag", [](D3DPRESENT_PARAMETERS &q) { q.Flags = 2; } },
		{ "fullscreen at a size no mode has", [](D3DPRESENT_PARAMETERS &q) { q.Windowed = FALSE; q.BackBufferWidth = 123; } },
		{ "a zero-size window (no window to measure natively)", [](D3DPRESENT_PARAMETERS &q) { q.BackBufferWidth = 0; } },
	};
	for (const Bad &b : bad)
	{
		D3DPRESENT_PARAMETERS q = windowed(64, 48);
		b.edit(q);
		const HRESULT hr = d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &q, &dev);
		const std::string what = std::string("present parameters: ") + b.what + ": D3DERR_INVALIDCALL";
		check(hr == D3DERR_INVALIDCALL && dev == nullptr, what.c_str());
	}
	p = windowed(64, 48);
	p.BackBufferCount = 0;
	p.BackBufferFormat = D3DFMT_UNKNOWN;
	check(d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev) == D3D_OK && dev
		&& p.BackBufferCount == 1 && p.BackBufferFormat == D3DFMT_X8R8G8B8,
		"a windowed device: BackBufferCount 0 written back as 1, D3DFMT_UNKNOWN as the desktop's format");
	check(refCount(dev) == 1 && refCount(d3d) == 2, "the device has one reference and holds one on its IDirect3D8");
	IDirect3D8 *parent = nullptr;
	check(dev->GetDirect3D(&parent) == D3D_OK && parent == d3d && refCount(d3d) == 3, "GetDirect3D adds a reference");
	parent->Release();
	D3DDEVICE_CREATION_PARAMETERS cp;
	check(dev->GetCreationParameters(&cp) == D3D_OK && cp.AdapterOrdinal == 0 && cp.DeviceType == D3DDEVTYPE_HAL
		&& cp.hFocusWindow == fakeWindow() && cp.BehaviorFlags == D3DCREATE_SOFTWARE_VERTEXPROCESSING, "GetCreationParameters");
	D3DSURFACE_DESC sd;
	IDirect3DSurface8 *bb = nullptr;
	check(dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb) == D3D_OK && SUCCEEDED(bb->GetDesc(&sd)) && sd.Width == 64
		&& sd.Height == 48 && sd.Format == D3DFMT_X8R8G8B8 && sd.Usage == D3DUSAGE_RENDERTARGET && sd.Pool == D3DPOOL_DEFAULT,
		"the back buffer: 64 x 48 X8R8G8B8, a default-pool render target");
	check(refCount(dev) == 2 && bb->Release() == 0 && refCount(dev) == 1,
		"a reference on the back buffer holds the device (its last Release returns 0: the device owns it)");
	check(dev->GetBackBuffer(1, D3DBACKBUFFER_TYPE_MONO, &bb) == D3DERR_INVALIDCALL && !bb, "GetBackBuffer past BackBufferCount");
	check(dev->Release() == 0 && refCount(d3d) == 1, "the device's last Release releases its IDirect3D8");
	// Fullscreen at a configured mode.
	d3d8shim::Config cfg;
	D3DDISPLAYMODE modes[] = { { 800, 600, 60, D3DFMT_X8R8G8B8 }, { 64, 48, 60, D3DFMT_X8R8G8B8 } };
	cfg.modes.assign(modes, modes + 2);
	d3d8shim::setConfig(cfg);
	IDirect3D8 *d3d2 = Direct3DCreate8(D3D_SDK_VERSION);
	p = windowed(64, 48);
	p.Windowed = FALSE;
	p.FullScreen_RefreshRateInHz = 60;
	check(d3d2->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev) == D3D_OK,
		"a fullscreen device at a mode's size and rate");
	D3DDISPLAYMODE dm;
	check(dev && dev->GetDisplayMode(&dm) == D3D_OK && dm.Width == 64 && dm.Height == 48, "GetDisplayMode: the fullscreen mode");
	if (dev)
		dev->Release();
	p.hDeviceWindow = nullptr;
	check(d3d2->CreateDevice(0, D3DDEVTYPE_HAL, nullptr, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev) == D3DERR_INVALIDCALL,
		"a fullscreen device without a window: D3DERR_INVALIDCALL");
	d3d2->Release();
	defaultConfig();
	d3d->Release();
}

void testDefaultsAndState()
{
	std::printf("-- device state: defaults, setters and getters\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	check(defaultStatesHold(dev), "after CreateDevice: D3D8's default render states (77), stage states (8 x 27), "
		"transforms (identity), material (zero), no light set");
	check(dev->SetRenderState(D3DRS_FOGCOLOR, 0x123456) == D3D_OK, "SetRenderState");
	DWORD v = 0;
	check(dev->GetRenderState(D3DRS_FOGCOLOR, &v) == D3D_OK && v == 0x123456, "GetRenderState returns it");
	check(dev->SetRenderState(D3DRENDERSTATETYPE(0), 1) == D3DERR_INVALIDCALL && dev->SetRenderState(D3DRENDERSTATETYPE(11), 1) == D3DERR_INVALIDCALL
		&& dev->SetRenderState(D3DRENDERSTATETYPE(174), 1) == D3DERR_INVALIDCALL && dev->GetRenderState(D3DRS_ZENABLE, nullptr) == D3DERR_INVALIDCALL,
		"render states D3D8 does not define (0, 11, 174) and null: D3DERR_INVALIDCALL");
	check(dev->SetRenderState(D3DRS_POSITIONORDER, D3DORDER_QUINTIC) == D3D_OK && dev->GetRenderState(D3DRS_POSITIONORDER, &v) == D3D_OK
		&& v == D3DORDER_QUINTIC, "D3DRS_POSITIONORDER set and read back");
	check(dev->SetRenderState(D3DRS_POINTSIZE_MAX, bitsOf(8.0f)) == D3D_OK && dev->GetRenderState(D3DRS_POINTSIZE_MAX, &v) == D3D_OK
		&& v == bitsOf(8.0f), "D3DRS_POINTSIZE_MAX set and read back");
	check(dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_ADD) == D3D_OK && dev->GetTextureStageState(1, D3DTSS_COLOROP, &v) == D3D_OK
		&& v == D3DTOP_ADD, "SetTextureStageState / GetTextureStageState");
	check(dev->SetTextureStageState(8, D3DTSS_COLOROP, D3DTOP_ADD) == D3DERR_INVALIDCALL
		&& dev->SetTextureStageState(0, D3DTEXTURESTAGESTATETYPE(12), 0) == D3DERR_INVALIDCALL
		&& dev->SetTextureStageState(0, D3DTEXTURESTAGESTATETYPE(29), 0) == D3DERR_INVALIDCALL,
		"stage 8, stage state 12 (not in D3D8) and 29: D3DERR_INVALIDCALL");
	D3DMATRIX m = {}, out;
	for (int i = 0; i < 16; ++i)
		m.m[i / 4][i % 4] = float(i + 1);
	check(dev->SetTransform(D3DTS_VIEW, &m) == D3D_OK && dev->GetTransform(D3DTS_VIEW, &out) == D3D_OK
		&& std::memcmp(&m, &out, sizeof(m)) == 0, "SetTransform / GetTransform (VIEW)");
	D3DMATRIX two = {};
	two._11 = two._22 = two._33 = two._44 = 2.0f;
	check(dev->MultiplyTransform(D3DTS_VIEW, &two) == D3D_OK && dev->GetTransform(D3DTS_VIEW, &out) == D3D_OK && out._11 == 2.0f
		&& out._44 == 32.0f && out._12 == 4.0f, "MultiplyTransform: MATRIX times the current one (2 I * M = 2 M)");
	check(dev->SetTransform(D3DTS_WORLDMATRIX(3), &m) == D3D_OK && dev->GetTransform(D3DTS_WORLDMATRIX(3), &out) == D3D_OK
		&& out._44 == 16.0f, "world matrices 1-255 kept (vertex blending: not drawn with)");
	check(dev->SetTransform(D3DTRANSFORMSTATETYPE(4), &m) == D3DERR_INVALIDCALL && dev->SetTransform(D3DTS_VIEW, nullptr) == D3DERR_INVALIDCALL
		&& dev->SetTransform(D3DTRANSFORMSTATETYPE(512), &m) == D3DERR_INVALIDCALL, "transform 4, 512 or null: D3DERR_INVALIDCALL");
	D3DVIEWPORT8 vp = { 4, 4, 16, 16, 0.25f, 0.75f }, vo;
	check(dev->SetViewport(&vp) == D3D_OK && dev->GetViewport(&vo) == D3D_OK && std::memcmp(&vp, &vo, sizeof(vp)) == 0, "SetViewport / GetViewport");
	D3DVIEWPORT8 big = { 20, 0, 16, 32, 0, 1 };
	check(dev->SetViewport(&big) == D3DERR_INVALIDCALL && dev->GetViewport(&vo) == D3D_OK && vo.X == 4,
		"a viewport outside the render target: D3DERR_INVALIDCALL, unchanged");
	D3DMATERIAL8 mat = {}, mo;
	mat.Diffuse.r = 0.5f;
	mat.Power = 7.0f;
	check(dev->SetMaterial(&mat) == D3D_OK && dev->GetMaterial(&mo) == D3D_OK && std::memcmp(&mat, &mo, sizeof(mat)) == 0
		&& dev->SetMaterial(nullptr) == D3DERR_INVALIDCALL, "SetMaterial / GetMaterial; null invalid");
	D3DLIGHT8 light = {}, lo;
	light.Type = D3DLIGHT_POINT;
	light.Range = 5.0f;
	BOOL on = TRUE;
	check(dev->SetLight(2, &light) == D3D_OK && dev->GetLight(2, &lo) == D3D_OK && lo.Range == 5.0f
		&& dev->GetLightEnable(2, &on) == D3D_OK && on == FALSE, "SetLight / GetLight; a light set is disabled");
	check(dev->LightEnable(5, TRUE) == D3D_OK && dev->GetLight(5, &lo) == D3D_OK && lo.Type == D3DLIGHT_DIRECTIONAL
		&& lo.Diffuse.r == 1.0f && lo.Direction.z == 1.0f && dev->GetLightEnable(5, &on) == D3D_OK && on == TRUE,
		"LightEnable of a light never set: D3D8's default light (white, directional, +z), enabled");
	light.Type = D3DLIGHTTYPE(4);
	check(dev->SetLight(0, &light) == D3DERR_INVALIDCALL && dev->SetLight(8, &lo) == D3DERR_INVALIDCALL
		&& dev->GetLightEnable(0, &on) == D3DERR_INVALIDCALL, "light type 4, index 8, an unset light's enable: D3DERR_INVALIDCALL");
	const float plane[4] = { 1, 2, 3, 4 };
	float po[4];
	check(dev->SetClipPlane(1, plane) == D3D_OK && dev->GetClipPlane(1, po) == D3D_OK && po[3] == 4.0f
		&& dev->SetClipPlane(6, plane) == D3DERR_INVALIDCALL && dev->SetClipPlane(0, nullptr) == D3DERR_INVALIDCALL,
		"SetClipPlane / GetClipPlane; plane 6 (MaxUserClipPlanes) or null invalid");
	D3DCLIPSTATUS8 cs = { 3, 1 }, co;
	check(dev->SetClipStatus(&cs) == D3D_OK && dev->GetClipStatus(&co) == D3D_OK && co.ClipUnion == 3, "clip status kept");
	PALETTEENTRY pal[256] = {}, palo[256];
	pal[7].peRed = 9;
	UINT current = 0;
	check(dev->SetCurrentTexturePalette(3) == D3DERR_INVALIDCALL && dev->SetPaletteEntries(3, pal) == D3D_OK
		&& dev->GetPaletteEntries(3, palo) == D3D_OK && palo[7].peRed == 9 && dev->SetCurrentTexturePalette(3) == D3D_OK
		&& dev->GetCurrentTexturePalette(&current) == D3D_OK && current == 3, "palettes: set, read, made current (unset: invalid)");
	D3DGAMMARAMP ramp, ro;
	dev->GetGammaRamp(&ro);
	check(ro.red[255] == 0xffff && ro.green[1] == 257, "the gamma ramp starts as identity");
	for (int i = 0; i < 256; ++i)
		ramp.red[i] = ramp.green[i] = ramp.blue[i] = WORD(i * 100);
	dev->SetGammaRamp(D3DSGR_NO_CALIBRATION, &ramp);
	dev->GetGammaRamp(&ro);
	check(ro.blue[3] == 300, "SetGammaRamp / GetGammaRamp");
	DWORD passes = 0;
	unsigned long passesLong = 0;
	check(dev->ValidateDevice(&passes) == D3D_OK && passes == 1 && dev->ValidateDevice(&passesLong) == D3D_OK && passesLong == 1
		&& dev->ValidateDevice(static_cast<DWORD *>(nullptr)) == D3DERR_INVALIDCALL,
		"ValidateDevice: one pass (DWORD and Windows' unsigned long out pointers)");
	check(dev->ShowCursor(TRUE) == FALSE && dev->ShowCursor(FALSE) == TRUE, "ShowCursor returns the previous visibility");
	D3DRASTER_STATUS rs;
	check(dev->GetRasterStatus(&rs) == D3DERR_INVALIDCALL, "GetRasterStatus: no D3DCAPS_READ_SCANLINE");
	check(dev->BeginScene() == D3D_OK && dev->BeginScene() == D3DERR_INVALIDCALL && dev->EndScene() == D3D_OK
		&& dev->EndScene() == D3DERR_INVALIDCALL, "BeginScene / EndScene pair; a second of either: D3DERR_INVALIDCALL");
	check(dev->CreateStateBlock(D3DSBT_ALL, &v) == D3DERR_INVALIDCALL && dev->DrawTriPatch(1, nullptr, nullptr) == D3DERR_INVALIDCALL
		&& dev->ProcessVertices(0, 0, 0, nullptr, 0) == D3DERR_INVALIDCALL,
		"not provided (no caller in the engine): state blocks, patches, ProcessVertices");
	dev->Release();
	d3d->Release();
}

void testResourcesAndReferences()
{
	std::printf("-- resources: creation, reference counts, private data\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	IDirect3DTexture8 *tex = nullptr;
	check(dev->CreateTexture(16, 8, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex) == D3D_OK && tex->GetLevelCount() == 5,
		"CreateTexture 16 x 8, levels 0: the full chain (5)");
	check(refCount(tex) == 1 && refCount(dev) == 2, "a texture: one reference, and one on its device");
	D3DSURFACE_DESC sd;
	check(tex->GetLevelDesc(2, &sd) == D3D_OK && sd.Width == 4 && sd.Height == 2 && sd.Format == D3DFMT_A8R8G8B8
		&& sd.Type == D3DRTYPE_SURFACE && sd.Pool == D3DPOOL_MANAGED && sd.Size == 32,
		"GetLevelDesc(2): 4 x 2, 32 bytes");
	check(tex->GetLevelDesc(5, &sd) == D3DERR_INVALIDCALL, "GetLevelDesc past the levels");
	IDirect3DSurface8 *s1 = nullptr, *s2 = nullptr;
	check(tex->GetSurfaceLevel(1, &s1) == D3D_OK && refCount(tex) == 2, "GetSurfaceLevel adds a reference to the texture (its part)");
	check(tex->GetSurfaceLevel(1, &s2) == D3D_OK && s2 == s1 && refCount(tex) == 3, "the same level is the same surface");
	IDirect3DTexture8 *container = nullptr;
	check(s1->GetContainer(IID_IDirect3DTexture8, reinterpret_cast<void **>(&container)) == D3D_OK && container == tex
		&& refCount(tex) == 4, "GetContainer: the texture, with a reference");
	container->Release();
	s2->Release();
	check(s1->Release() == 1 && refCount(tex) == 1, "a surface's Release is the texture's");
	// D3DSPD_IUNKNOWN: DATA is the interface pointer itself, SIZE the
	// pointer's (Wine's d3d8 test_private_data; testPrivateData below).
	Tracker tracker;
	check(tex->SetPrivateData(kTrackerGuid, &tracker, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK && tracker.refs == 2,
		"SetPrivateData(D3DSPD_IUNKNOWN) holds a reference");
	DWORD size = 0;
	check(tex->GetPrivateData(kTrackerGuid, nullptr, &size) == D3D_OK && size == sizeof(IUnknown *), "GetPrivateData: the size");
	const int bytes[2] = { 7, 9 };
	int back[2] = {};
	const GUID g2 = { 2, 0, 0, { 0 } };
	size = 4;
	check(tex->SetPrivateData(g2, bytes, sizeof(bytes), 0) == D3D_OK && tex->GetPrivateData(g2, back, &size) == D3DERR_MOREDATA
		&& size == 8, "GetPrivateData into too small a buffer: D3DERR_MOREDATA and the size");
	check(tex->GetPrivateData(g2, back, &size) == D3D_OK && back[1] == 9 && tex->FreePrivateData(g2) == D3D_OK
		&& tex->FreePrivateData(g2) == D3DERR_NOTFOUND, "GetPrivateData; FreePrivateData; again: D3DERR_NOTFOUND");
	// Bindings do not count in the reference count (Wine's d3d8
	// test_refcount, run on Windows: SetTexture, SetStreamSource and SetIndices
	// leave it unchanged), but a bound resource the application releases stays
	// alive inside the device until it is unbound.
	check(dev->SetTexture(0, tex) == D3D_OK && refCount(tex) == 1 && tex->AddRef() == 2 && tex->Release() == 1,
		"SetTexture does not change the reference count (AddRef and Release return the application's)");
	IDirect3DBaseTexture8 *got = nullptr;
	check(dev->GetTexture(0, &got) == D3D_OK && got == tex && refCount(tex) == 2, "GetTexture adds one");
	got->Release();
	check(tex->Release() == 0 && refCount(dev) == 1 && tracker.refs == 2,
		"releasing a bound texture: 0, yet alive (its private data still held), the device's reference returned");
	got = nullptr;
	check(dev->GetTexture(0, &got) == D3D_OK && got == tex && refCount(dev) == 2 && got->Release() == 0 && refCount(dev) == 1,
		"GetTexture of it: a reference again (and on the device), released back to 0");
	check(dev->SetTexture(0, nullptr) == D3D_OK && tracker.refs == 1, "unbinding it destroys it (its private data released)");
	check(dev->SetTexture(8, nullptr) == D3DERR_INVALIDCALL && dev->GetTexture(0, &got) == D3D_OK && got == nullptr,
		"stage 8 invalid; stage 0 now empty");
	// Creation rules.
	check(dev->CreateTexture(0, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex) == D3DERR_INVALIDCALL && !tex,
		"a 0-wide texture: D3DERR_INVALIDCALL");
	check(dev->CreateTexture(16, 16, 6, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex) == D3DERR_INVALIDCALL,
		"more levels than the chain has (16 x 16: 5)");
	check(dev->CreateTexture(16, 16, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex) == D3DERR_INVALIDCALL,
		"a managed render target");
	check(dev->CreateTexture(16, 16, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex) == D3DERR_INVALIDCALL,
		"a managed dynamic texture");
	check(dev->CreateTexture(16, 16, 1, 0, D3DFMT_Q8W8V8U8, D3DPOOL_MANAGED, &tex) == D3DERR_INVALIDCALL,
		"a format without an rb::Format (Q8W8V8U8): D3DERR_INVALIDCALL (the design's policy)");
	check(dev->CreateTexture(8192, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex) == D3DERR_INVALIDCALL,
		"wider than MaxTextureWidth");
	check(dev->CreateTexture(16, 16, 1, D3DUSAGE_DEPTHSTENCIL, D3DFMT_D24S8, D3DPOOL_DEFAULT, &tex) == D3DERR_NOTAVAILABLE && !tex,
		"a depth texture: D3DERR_NOTAVAILABLE (CheckDeviceFormat's answer; DX8Wrapper::_Create_DX8_ZTexture handles it)");
	IDirect3DCubeTexture8 *cube = nullptr;
	check(dev->CreateCubeTexture(8, 0, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &cube) == D3D_OK && cube->GetLevelCount() == 4
		&& cube->GetType() == D3DRTYPE_CUBETEXTURE, "CreateCubeTexture 8, DXT1: 4 levels");
	IDirect3DSurface8 *face = nullptr, *none = reinterpret_cast<IDirect3DSurface8 *>(1);
	check(cube->GetCubeMapSurface(D3DCUBEMAP_FACE_NEGATIVE_Z, 3, &face) == D3D_OK && SUCCEEDED(face->GetDesc(&sd)) && sd.Width == 1
		&& cube->GetCubeMapSurface(D3DCUBEMAP_FACES(6), 0, &none) == D3DERR_INVALIDCALL && none == nullptr,
		"GetCubeMapSurface: face 5 level 3 is 1 x 1; face 6 invalid (the out pointer nulled)");
	cube->Release();
	face->Release();	// the cube's last reference
	IDirect3DVolumeTexture8 *vol = nullptr;
	D3DVOLUME_DESC vd;
	check(dev->CreateVolumeTexture(8, 4, 2, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &vol) == D3D_OK && vol->GetLevelCount() == 4
		&& vol->GetLevelDesc(1, &vd) == D3D_OK && vd.Width == 4 && vd.Height == 2 && vd.Depth == 1 && vd.Size == 32,
		"CreateVolumeTexture 8 x 4 x 2: 4 levels, level 1 4 x 2 x 1");
	IDirect3DVolume8 *v1 = nullptr;
	check(vol->GetVolumeLevel(1, &v1) == D3D_OK && refCount(vol) == 2, "GetVolumeLevel adds a reference to the texture");
	v1->Release();
	vol->Release();
	IDirect3DVertexBuffer8 *vb = nullptr;
	D3DVERTEXBUFFER_DESC vbd;
	check(dev->CreateVertexBuffer(64, D3DUSAGE_WRITEONLY, D3DFVF_XYZ, D3DPOOL_MANAGED, &vb) == D3D_OK && vb->GetDesc(&vbd) == D3D_OK
		&& vbd.Size == 64 && vbd.FVF == D3DFVF_XYZ && vbd.Format == D3DFMT_VERTEXDATA && vbd.Type == D3DRTYPE_VERTEXBUFFER,
		"CreateVertexBuffer and its description");
	IDirect3DVertexBuffer8 *vb2 = nullptr;
	check(dev->CreateVertexBuffer(8, 0, D3DFVF_XYZ, D3DPOOL_MANAGED, &vb2) == D3DERR_INVALIDCALL
		&& dev->CreateVertexBuffer(0, 0, 0, D3DPOOL_MANAGED, &vb2) == D3DERR_INVALIDCALL,
		"a vertex buffer smaller than one vertex of its FVF, or empty: D3DERR_INVALIDCALL");
	IDirect3DIndexBuffer8 *ib = nullptr;
	D3DINDEXBUFFER_DESC ibd;
	check(dev->CreateIndexBuffer(12, 0, D3DFMT_INDEX32, D3DPOOL_SYSTEMMEM, &ib) == D3D_OK && ib->GetDesc(&ibd) == D3D_OK
		&& ibd.Format == D3DFMT_INDEX32 && ibd.Pool == D3DPOOL_SYSTEMMEM, "CreateIndexBuffer INDEX32");
	IDirect3DIndexBuffer8 *ib2 = nullptr;
	check(dev->CreateIndexBuffer(12, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &ib2) == D3DERR_INVALIDCALL, "an index format that is not one");
	check(dev->SetStreamSource(0, vb, 12) == D3D_OK && dev->SetIndices(ib, 3) == D3D_OK && refCount(vb) == 1 && refCount(ib) == 1,
		"SetStreamSource / SetIndices do not change the reference counts");
	UINT stride = 0, base = 0;
	IDirect3DVertexBuffer8 *vbo = nullptr;
	IDirect3DIndexBuffer8 *ibo = nullptr;
	check(dev->GetStreamSource(0, &vbo, &stride) == D3D_OK && vbo == vb && stride == 12 && dev->GetIndices(&ibo, &base) == D3D_OK
		&& ibo == ib && base == 3, "GetStreamSource / GetIndices");
	vbo->Release();
	ibo->Release();
	check(dev->SetStreamSource(1, vb, 12) == D3DERR_INVALIDCALL, "a buffer on stream 1: beyond MaxStreams (1)");
	// A device released by the application with resources still bound is
	// destroyed and releases them.
	Tracker vbTracker;
	vb->SetPrivateData(kTrackerGuid, &vbTracker, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
	check(vb->Release() == 0 && ib->Release() == 0 && refCount(dev) == 1 && vbTracker.refs == 2,
		"bound buffers released by the application: 0 each, alive while bound; the device back to one reference");
	check(dev->Release() == 0 && vbTracker.refs == 1, "the device's last Release destroys it and the buffers it bound");
	check(d3d->Release() == 0, "and then its IDirect3D8");
}

void testPrivateData()
{
	// Wine's d3d8 test_private_data (run on Windows by its test bot), case for
	// case where the shim can follow it: D3DSPD_IUNKNOWN takes the interface
	// pointer itself (not its address) and holds a reference until the data is
	// freed, replaced or the resource destroyed.
	std::printf("-- private data (Wine's test_private_data)\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 16, 16);
	IDirect3DSurface8 *surface = nullptr;
	dev->CreateImageSurface(4, 4, D3DFMT_A8R8G8B8, &surface);
	const GUID guid2 = { 0x2e5afac2, 0x87b5, 0x4c10, { 0x9b, 0x4b, 0x89, 0xd7, 0xd1, 0x12, 0xe7, 0x2b } };
	check(surface->SetPrivateData(kTrackerGuid, dev, 0, D3DSPD_IUNKNOWN) == D3DERR_INVALIDCALL
		&& surface->SetPrivateData(kTrackerGuid, dev, 5, D3DSPD_IUNKNOWN) == D3DERR_INVALIDCALL
		&& surface->SetPrivateData(kTrackerGuid, dev, sizeof(IUnknown *) * 2, D3DSPD_IUNKNOWN) == D3DERR_INVALIDCALL,
		"D3DSPD_IUNKNOWN with a size other than a pointer's: D3DERR_INVALIDCALL");
	IUnknown *ptr = nullptr;
	DWORD size = sizeof(ptr);
	check(surface->SetPrivateData(kTrackerGuid, dev, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK
		&& surface->SetPrivateData(kTrackerGuid, dev, sizeof(IUnknown *) * 2, D3DSPD_IUNKNOWN) == D3DERR_INVALIDCALL
		&& surface->GetPrivateData(kTrackerGuid, &ptr, &size) == D3D_OK && ptr == dev,
		"a failing SetPrivateData keeps the old data under the tag");
	if (ptr)
		ptr->Release();
	check(surface->FreePrivateData(kTrackerGuid) == D3D_OK, "FreePrivateData");
	ULONG refs = refCount(dev);
	check(surface->SetPrivateData(kTrackerGuid, dev, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK && refCount(dev) == refs + 1,
		"SetPrivateData(D3DSPD_IUNKNOWN, the device): one reference on the device");
	check(surface->FreePrivateData(kTrackerGuid) == D3D_OK && refCount(dev) == refs, "FreePrivateData releases it");
	check(surface->SetPrivateData(kTrackerGuid, dev, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK
		&& surface->SetPrivateData(kTrackerGuid, surface, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK && refCount(dev) == refs
		&& refCount(surface) == 2, "replacing the device by the surface itself: the device's reference returned, one on the surface");
	Tracker tracker;
	check(surface->SetPrivateData(kTrackerGuid, &tracker, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK && tracker.refs == 2
		&& tracker.Release() == 1 && surface->SetPrivateData(kTrackerGuid, &tracker, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK
		&& tracker.refs == 1 && tracker.destroyed == 0,
		"setting the object the data alone holds again: referenced before the old reference goes (never 0 between)");
	tracker.AddRef();
	ptr = reinterpret_cast<IUnknown *>(0x1);
	size = 2 * sizeof(ptr);
	check(surface->GetPrivateData(kTrackerGuid, &ptr, &size) == D3D_OK && size == sizeof(IUnknown *) && ptr == &tracker
		&& tracker.refs == 3, "GetPrivateData returns the pointer with a reference, and the pointer's size");
	tracker.refs = 2;
	size = 1;
	check(surface->GetPrivateData(kTrackerGuid, nullptr, &size) == D3D_OK && size == sizeof(IUnknown *) && tracker.refs == 2,
		"GetPrivateData into null: the size only");
	ptr = reinterpret_cast<IUnknown *>(0xdeadbeef);
	size = 1;
	check(surface->GetPrivateData(kTrackerGuid, &ptr, &size) == D3DERR_MOREDATA && size == sizeof(IUnknown *)
		&& ptr == reinterpret_cast<IUnknown *>(0xdeadbeef), "too small: D3DERR_MOREDATA, the size, the buffer untouched");
	size = 0xdeadbabe;
	check(surface->GetPrivateData(guid2, nullptr, nullptr) == D3DERR_NOTFOUND
		&& surface->GetPrivateData(guid2, &ptr, &size) == D3DERR_NOTFOUND && size == 0xdeadbabe,
		"an unknown tag: D3DERR_NOTFOUND (with a null size too), the size untouched");
	check(surface->Release() == 0 && tracker.refs == 1, "destroying the surface releases the object it held");
	// A texture's data is its own, not its levels'.
	IDirect3DTexture8 *texture = nullptr;
	IDirect3DSurface8 *level0 = nullptr, *level1 = nullptr;
	dev->CreateTexture(4, 4, 2, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &texture);
	texture->GetSurfaceLevel(0, &level0);
	texture->GetSurfaceLevel(1, &level1);
	DWORD data[4] = { 1, 2, 3, 4 };
	size = sizeof(data);
	check(texture->SetPrivateData(kTrackerGuid, data, sizeof(data), 0) == D3D_OK
		&& level0->GetPrivateData(kTrackerGuid, data, &size) == D3DERR_NOTFOUND
		&& level0->SetPrivateData(kTrackerGuid, data, sizeof(data), 0) == D3D_OK
		&& level1->GetPrivateData(kTrackerGuid, data, &size) == D3DERR_NOTFOUND,
		"a texture and each of its levels keep their own private data");
	level0->Release();
	level1->Release();
	texture->Release();
	check(dev->Release() == 0, "the device goes");
	d3d->Release();
}

/// An IUnknown whose last Release frees another tag of a resource's private
/// data (a re-entrant release, as an application object may do).
struct Reentrant : Tracker
{
	IDirect3DResource8 *owner = nullptr;
	GUID tag = {};
	ULONG Release() override
	{
		const ULONG n = Tracker::Release();
		if (n == 0 && owner)
			owner->FreePrivateData(tag);
		return n;
	}
};

void testPrivateDataReleaseOrder()
{
	// PrivateData takes an entry out of its store before it releases the
	// entry's object: the release may destroy the store (an object holding
	// the store's owner) or change it (an object whose last release frees
	// another tag), and nothing of the store is touched after it.
	std::printf("-- private data: the entry out of the store before its object is released\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 16, 16);
	const GUID g0 = { 0x10, 0, 0, { 0 } }, g1 = { 0x11, 0, 0, { 0 } }, g2 = { 0x12, 0, 0, { 0 } };
	// A level surface holding its own texture: the application releases
	// both, then frees the tag (the release destroys the texture, its level
	// and the store; under ASan the old order's erase was a
	// heap-use-after-free).
	IDirect3DTexture8 *texture = nullptr;
	IDirect3DSurface8 *level = nullptr;
	dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture);
	texture->GetSurfaceLevel(0, &level);
	const ULONG devRefs = refCount(dev);
	check(level->SetPrivateData(g0, texture, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK && texture->Release() == 2
		&& level->Release() == 1, "a level surface holds its own texture in its private data (the texture's count 1)");
	check(level->FreePrivateData(g0) == D3D_OK && refCount(dev) == devRefs - 1,
		"FreePrivateData of that tag: D3D_OK, the texture (and the store with it) destroyed, its device reference returned");
	// An object whose last release frees an earlier tag of the same store:
	// the entry freed is the one asked for, and every other entry is
	// released once (the old order erased the wrong entry: a leak and a
	// dangling pointer released later).
	dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture);
	Tracker b, c, d;
	Reentrant a;
	a.owner = texture;
	a.tag = g0;
	texture->SetPrivateData(g0, &b, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
	texture->SetPrivateData(g1, &a, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
	texture->SetPrivateData(g2, &c, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
	a.Release();
	b.Release();
	c.Release();
	IUnknown *got = nullptr;
	DWORD size = sizeof(got);
	check(texture->FreePrivateData(g1) == D3D_OK && a.destroyed == 1 && b.destroyed == 1 && b.refs == 0 && c.refs == 1
		&& texture->GetPrivateData(g2, &got, &size) == D3D_OK && got == &c,
		"FreePrivateData of an object whose last release frees an earlier tag: both released once, the later tag kept");
	if (got)
		got->Release();
	check(texture->Release() == 0 && c.refs == 0 && c.destroyed == 1,
		"the texture's destruction releases what its store still holds, once");
	// The same through SetPrivateData replacing the object (a fresh store:
	// B, A, E in that order).
	dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture);
	Tracker b2, e;
	Reentrant a2;
	a2.owner = texture;
	a2.tag = g0;
	texture->SetPrivateData(g0, &b2, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
	texture->SetPrivateData(g1, &a2, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
	texture->SetPrivateData(g2, &e, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
	a2.Release();
	b2.Release();
	e.Release();
	got = nullptr;
	size = sizeof(got);
	check(texture->SetPrivateData(g1, &d, sizeof(IUnknown *), D3DSPD_IUNKNOWN) == D3D_OK && a2.destroyed == 1 && b2.destroyed == 1
		&& d.refs == 2 && e.refs == 1 && texture->GetPrivateData(g1, &got, &size) == D3D_OK && got == &d,
		"SetPrivateData replacing that object: the old one and the tag it frees released once, the new one held, the later tag kept");
	if (got)
		got->Release();
	check(texture->Release() == 0 && e.refs == 0 && e.destroyed == 1 && d.refs == 1 && d.destroyed == 0,
		"the texture's destruction releases what its store still holds, once each");
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
}

void testForeignResources()
{
	// D3D8 resources belong to the device that created them; a device refuses
	// another device's (D3DERR_INVALIDCALL, nothing changed). Binding one
	// would let it outlive its device: created on A, bound on B, released,
	// A released, unbound on B: the texture's destruction then reaches A's
	// freed backend.
	std::printf("-- resources of another device\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *a = createDevice(d3d, 16, 16), *b = createDevice(d3d, 16, 16);
	IDirect3DTexture8 *tex = nullptr, *sysTex = nullptr, *vidTex = nullptr, *rtTex = nullptr;
	a->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex);
	a->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sysTex);
	b->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &vidTex);
	a->CreateTexture(8, 8, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &rtTex);
	IDirect3DBaseTexture8 *got = reinterpret_cast<IDirect3DBaseTexture8 *>(1);
	check(b->SetTexture(0, tex) == D3DERR_INVALIDCALL && b->GetTexture(0, &got) == D3D_OK && got == nullptr,
		"SetTexture of another device's texture: D3DERR_INVALIDCALL, the stage unchanged");
	check(b->UpdateTexture(sysTex, vidTex) == D3DERR_INVALIDCALL, "UpdateTexture from another device's texture");
	IDirect3DVertexBuffer8 *vb = nullptr;
	IDirect3DIndexBuffer8 *ib = nullptr;
	a->CreateVertexBuffer(64, 0, 0, D3DPOOL_MANAGED, &vb);
	a->CreateIndexBuffer(64, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib);
	IDirect3DVertexBuffer8 *vbo = reinterpret_cast<IDirect3DVertexBuffer8 *>(1);
	IDirect3DIndexBuffer8 *ibo = reinterpret_cast<IDirect3DIndexBuffer8 *>(1);
	UINT stride = 7, base = 7;
	check(b->SetStreamSource(0, vb, 16) == D3DERR_INVALIDCALL && b->GetStreamSource(0, &vbo, &stride) == D3D_OK && vbo == nullptr,
		"SetStreamSource of another device's buffer: D3DERR_INVALIDCALL, the stream unchanged");
	check(b->SetIndices(ib, 0) == D3DERR_INVALIDCALL && b->GetIndices(&ibo, &base) == D3D_OK && ibo == nullptr,
		"SetIndices of another device's buffer: D3DERR_INVALIDCALL, unchanged");
	IDirect3DSurface8 *rt = nullptr, *ds = nullptr, *img = nullptr, *bImg = nullptr, *level = nullptr, *cur = nullptr;
	a->CreateRenderTarget(16, 16, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, FALSE, &rt);
	a->CreateDepthStencilSurface(16, 16, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, &ds);
	a->CreateImageSurface(16, 16, D3DFMT_A8R8G8B8, &img);
	b->CreateImageSurface(16, 16, D3DFMT_A8R8G8B8, &bImg);
	rtTex->GetSurfaceLevel(0, &level);
	IDirect3DSurface8 *bBack = nullptr, *bDepth = nullptr;
	b->GetRenderTarget(&bBack);
	b->GetDepthStencilSurface(&bDepth);
	check(b->SetRenderTarget(rt, nullptr) == D3DERR_INVALIDCALL && b->SetRenderTarget(level, nullptr) == D3DERR_INVALIDCALL
		&& b->SetRenderTarget(nullptr, ds) == D3DERR_INVALIDCALL && b->GetRenderTarget(&cur) == D3D_OK && cur == bBack,
		"SetRenderTarget with another device's target, texture level or depth surface: D3DERR_INVALIDCALL, unchanged");
	if (cur)
		cur->Release();
	cur = nullptr;
	check(b->GetDepthStencilSurface(&cur) == D3D_OK && cur == bDepth, "(the depth surface unchanged)");
	if (cur)
		cur->Release();
	check(b->CopyRects(img, nullptr, 0, bImg, nullptr) == D3DERR_INVALIDCALL && b->CopyRects(bImg, nullptr, 0, img, nullptr) == D3DERR_INVALIDCALL,
		"CopyRects from or to another device's surface");
	check(b->GetFrontBuffer(img) == D3DERR_INVALIDCALL, "GetFrontBuffer into another device's surface");
	check(b->SetCursorProperties(0, 0, img) == D3DERR_INVALIDCALL, "SetCursorProperties with another device's surface");
	// The sequence that reached a freed device: every step refused or harmless.
	b->SetTexture(0, tex);
	b->SetStreamSource(0, vb, 16);
	b->SetIndices(ib, 0);
	b->SetRenderTarget(rt, ds);
	for (IUnknown *u : std::initializer_list<IUnknown *>{ tex, sysTex, vb, ib, rt, ds, img, level, rtTex })
		u->Release();
	check(a->Release() == 0, "device A goes with its resources released");
	check(b->SetTexture(0, nullptr) == D3D_OK && b->SetStreamSource(0, nullptr, 0) == D3D_OK && b->SetIndices(nullptr, 0) == D3D_OK
		&& b->SetRenderTarget(bBack, bDepth) == D3D_OK, "device B unbinds (nothing of A's was bound)");
	for (IUnknown *u : std::initializer_list<IUnknown *>{ bBack, bDepth, bImg, vidTex })
		u->Release();
	check(b->Release() == 0 && d3d->Release() == 0, "device B and the IDirect3D8 go");
}

void testStreams()
{
	// D3D8 bounds the stream index by 16 (Wine's d3d8: the state's 16
	// streams); a null buffer on any of them is accepted.
	// DX8Wrapper::Apply_Render_State_Changes issues SetStreamSource(1, null, 0)
	// on every vertex buffer change (MAX_VERTEX_STREAMS 2), and WWDEBUG's
	// DX8CALL asserts on any failure: on a backend with one stream that call
	// must succeed, and reaches no backend (it has nothing to unbind there).
	std::printf("-- streams\n");
	OwningRecorder *recorder = nullptr;
	d3d8shim::Config cfg;
	cfg.factory = [&recorder](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
		if (params.backBufferWidth != 24)
			return d3d8shim::softwareBackend(params, uint64_t(256) << 20);	// the adapter's
		std::unique_ptr<OwningRecorder> r(new OwningRecorder);
		if (!r->reset(params))
			return nullptr;
		recorder = r.get();
		return std::unique_ptr<rb::Device>(std::move(r));
	};
	d3d8shim::setConfig(cfg);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 24, 24);
	check(dev && recorder, "a device over a recorded software device (one stream)");
	if (!dev || !recorder)
		return;
	IDirect3DVertexBuffer8 *vb = nullptr;
	dev->CreateVertexBuffer(64, 0, 0, D3DPOOL_MANAGED, &vb);
	const size_t before = recorder->lines().size();
	check(dev->SetStreamSource(1, nullptr, 0) == D3D_OK && dev->SetStreamSource(15, nullptr, 0) == D3D_OK
		&& recorder->lines().size() == before, "SetStreamSource(1 or 15, null): D3D_OK, no backend call");
	check(dev->SetStreamSource(16, nullptr, 0) == D3DERR_INVALIDCALL && dev->SetStreamSource(1, vb, 16) == D3DERR_INVALIDCALL,
		"stream 16: D3DERR_INVALIDCALL; a buffer on a stream the backend lacks: D3DERR_INVALIDCALL");
	IDirect3DVertexBuffer8 *got = reinterpret_cast<IDirect3DVertexBuffer8 *>(1);
	UINT stride = 7;
	check(dev->GetStreamSource(1, &got, &stride) == D3D_OK && got == nullptr && stride == 0
		&& dev->GetStreamSource(16, &got, &stride) == D3DERR_INVALIDCALL, "GetStreamSource of stream 1: null; 16 invalid");
	// Wine's test_set_stream_source (run on Windows): unbinding keeps the
	// stride GetStreamSource reports; binding with stride 0 reports 0.
	check(dev->SetStreamSource(0, vb, 32) == D3D_OK && dev->SetStreamSource(0, nullptr, 0) == D3D_OK
		&& dev->GetStreamSource(0, &got, &stride) == D3D_OK && got == nullptr && stride == 32,
		"SetStreamSource(0, null, 0) after a stride of 32: GetStreamSource answers null, 32");
	check(dev->SetStreamSource(0, vb, 0) == D3D_OK && dev->GetStreamSource(0, &got, &stride) == D3D_OK && got == vb && stride == 0,
		"SetStreamSource(0, vb, 0): vb, 0");
	if (got)
		got->Release();
	dev->SetStreamSource(0, nullptr, 0);
	vb->Release();
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
	defaultConfig();
}

void testOutOfMemory()
{
	// A creation the backend's memory budget refuses is
	// D3DERR_OUTOFVIDEOMEMORY whatever the pool: DX8Wrapper::_Create_DX8_Texture
	// frees unused textures and retries on that code only (an E_OUTOFMEMORY
	// would skip the retry and fail the texture).
	std::printf("-- creations beyond the backend's memory budget\n");
	d3d8shim::Config cfg;
	cfg.softwareBudget = uint64_t(4) << 20;	// the 32 x 32 buffers fit, a 512 x 512 texture's cache does not
	cfg.adapterWidth = cfg.adapterHeight = 32;
	d3d8shim::setConfig(cfg);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	check(dev != nullptr, "a device with a 4 MiB budget");
	if (!dev)
		return;
	for (D3DPOOL pool : { D3DPOOL_DEFAULT, D3DPOOL_MANAGED, D3DPOOL_SYSTEMMEM })
	{
		IDirect3DTexture8 *t = nullptr;
		IDirect3DVertexBuffer8 *vb = nullptr;
		IDirect3DIndexBuffer8 *ib = nullptr;
		const HRESULT th = dev->CreateTexture(512, 512, 1, 0, D3DFMT_A8R8G8B8, pool, &t);
		const HRESULT vh = dev->CreateVertexBuffer(8 << 20, 0, 0, pool, &vb);
		const HRESULT ih = dev->CreateIndexBuffer(8 << 20, 0, D3DFMT_INDEX16, pool, &ib);
		const std::string what = "pool " + std::to_string(int(pool)) + ": texture, vertex and index buffer beyond the budget: D3DERR_OUTOFVIDEOMEMORY";
		check(th == D3DERR_OUTOFVIDEOMEMORY && vh == D3DERR_OUTOFVIDEOMEMORY && ih == D3DERR_OUTOFVIDEOMEMORY && !t && !vb && !ib,
			what.c_str());
	}
	IDirect3DSurface8 *img = nullptr;
	check(dev->CreateImageSurface(512, 512, D3DFMT_A8R8G8B8, &img) == D3DERR_OUTOFVIDEOMEMORY && !img,
		"an image surface (system memory) beyond the budget: D3DERR_OUTOFVIDEOMEMORY");
	IDirect3DTexture8 *t = nullptr;
	check(D3DXCreateTexture(dev, 512, 512, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t) == D3DERR_OUTOFVIDEOMEMORY,
		"D3DXCreateTexture (managed) passes the code on");
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
	defaultConfig();
}

void testDefaultBudget()
{
	// The default budget holds the retail archives' textures
	// (native_retail_*_texture_footprint measures them against the same
	// value); 1 GiB, the first default, ran out after 38 managed 1024 x 1024
	// A8R8G8B8 textures with their chains.
	std::printf("-- the default software budget\n");
	check(d3d8shim::Config().softwareBudget == RTS_D3D8_SHIM_DEFAULT_BUDGET,
		"Config::softwareBudget, the ceiling, is the value the texture footprint tests check (RTS_D3D8_SHIM_DEFAULT_BUDGET)");
	// The ceiling itself (a fixed budget: budgetPercent 0), whatever this
	// host has available.
	d3d8shim::Config fixed;
	fixed.budgetPercent = 0;
	d3d8shim::setConfig(fixed);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	std::vector<IDirect3DTexture8 *> textures;
	HRESULT hr = D3D_OK;
	while (textures.size() < 48 && SUCCEEDED(hr))
	{
		IDirect3DTexture8 *t = nullptr;
		hr = dev->CreateTexture(1024, 1024, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t);
		if (SUCCEEDED(hr))
			textures.push_back(t);
	}
	std::printf("     %zu managed 1024 x 1024 A8R8G8B8 chains created\n", textures.size());
	check(textures.size() == 48, "48 managed 1024 x 1024 A8R8G8B8 textures with their chains fit (1 GiB held 38)");
	for (IDirect3DTexture8 *t : textures)
		t->Release();
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
	defaultConfig();
}

void testBudgetPolicy()
{
	// The budget is a share of the memory the host has available, within a
	// floor and the ceiling (D3D8Shim/Budget.h); no single resource larger
	// than Config::maxResourceBytes (a hostile size refused, not zero-filled).
	std::printf("-- the budget policy and the per-resource cap\n");
	using d3d8shim::softwareBudgetFor;
	const uint64_t G = uint64_t(1) << 30, M = uint64_t(1) << 20;
	const d3d8shim::Config def;
	check(def.softwareBudget == 12 * G && def.budgetPercent == 50 && def.budgetFloor == G && def.maxResourceBytes == 256 * M,
		"the defaults: a 12 GiB ceiling, 50% of the available memory, a 1 GiB floor, 256 MiB per resource");
	check(softwareBudgetFor(12 * G, 50, G, 10 * G) == 5 * G && softwareBudgetFor(12 * G, 50, G, 64 * G) == 12 * G
		&& softwareBudgetFor(12 * G, 50, G, G) == G && softwareBudgetFor(12 * G, 50, G, 0) == 12 * G
		&& softwareBudgetFor(12 * G, 0, G, 2 * G) == 12 * G && softwareBudgetFor(4 * M, 50, G, 64 * G) == 4 * M
		&& softwareBudgetFor(12 * G, 50, G, UINT64_MAX) == 12 * G,
		"softwareBudgetFor: 10 GiB available: 5 GiB; 64: the 12 GiB ceiling; 1: the 1 GiB floor; unknown (0) or a fixed "
		"budget (percent 0): the ceiling; a ceiling below the floor wins; no overflow");
	const uint64_t avail = d3d8shim::availableMemory();
	std::printf("     this host: %llu MiB available, a device's budget %llu MiB\n", (unsigned long long)(avail >> 20),
		(unsigned long long)(d3d8shim::softwareBudgetNow(def) >> 20));
	check(d3d8shim::softwareBudgetNow(def) == softwareBudgetFor(def.softwareBudget, def.budgetPercent, def.budgetFloor, avail)
		|| std::getenv("RTS_D3D8_SHIM_BUDGET_MIB"), "softwareBudgetNow: the policy over this host's available memory");
	// The environment's override, exact; ignored unless a positive number.
	::setenv("RTS_D3D8_SHIM_BUDGET_MIB", "64", 1);
	const uint64_t overridden = d3d8shim::softwareBudgetNow(def);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	const UINT texMem = dev ? dev->GetAvailableTextureMem() : 0;
	::setenv("RTS_D3D8_SHIM_BUDGET_MIB", "0", 1);
	const uint64_t zero = d3d8shim::softwareBudgetNow(def);
	::setenv("RTS_D3D8_SHIM_BUDGET_MIB", "64x", 1);
	const uint64_t junk = d3d8shim::softwareBudgetNow(def);
	::unsetenv("RTS_D3D8_SHIM_BUDGET_MIB");
	const uint64_t policy = d3d8shim::softwareBudgetNow(def);
	check(overridden == 64 * M && texMem > 0 && texMem <= 64 * M && zero == policy && junk == policy,
		"RTS_D3D8_SHIM_BUDGET_MIB=64: a 64 MiB budget (GetAvailableTextureMem within it); 0 or not a number: ignored");
	if (dev)
		dev->Release();
	d3d->Release();
	{
		// A 4 GiB vertex buffer on a device with the 12 GiB ceiling as its
		// budget (budgetPercent 0): refused by the cap before anything is
		// allocated for it (with the budget alone it was created and
		// zero-filled).
		d3d8shim::Config ceiling;
		ceiling.budgetPercent = 0;
		d3d8shim::setConfig(ceiling);
		d3d = Direct3DCreate8(D3D_SDK_VERSION);
		dev = createDevice(d3d, 32, 32);
		IDirect3DVertexBuffer8 *vb = nullptr;
		IDirect3DIndexBuffer8 *ib = nullptr;
		alloc_inject::resetLargest();
		alloc_inject::setLimit(size_t(64) << 20);	// a request past the cap fails rather than taking 4 GiB
		const HRESULT vh = dev->CreateVertexBuffer(0xffffffffu, 0, 0, D3DPOOL_MANAGED, &vb);
		const HRESULT ih = dev->CreateIndexBuffer(0xfffffffeu, 0, D3DFMT_INDEX16, D3DPOOL_SYSTEMMEM, &ib);
		alloc_inject::setLimit(SIZE_MAX);
		check(vh == D3DERR_OUTOFVIDEOMEMORY && ih == D3DERR_OUTOFVIDEOMEMORY && !vb && !ib && alloc_inject::largest() < M,
			"a 12 GiB budget: CreateVertexBuffer(0xffffffff), CreateIndexBuffer(0xfffffffe): D3DERR_OUTOFVIDEOMEMORY by the "
			"cap, nothing large requested");
		check(dev->Release() == 0 && d3d->Release() == 0, "(released)");
	}
	// The cap, set to 1 MiB: a resource of exactly 1 MiB is created, one
	// byte (or one level, or one face) more is not.
	d3d8shim::Config small;
	small.maxResourceBytes = M;
	d3d8shim::setConfig(small);
	d3d = Direct3DCreate8(D3D_SDK_VERSION);
	dev = createDevice(d3d, 32, 32);
	IDirect3DVertexBuffer8 *vb = nullptr;
	IDirect3DIndexBuffer8 *ib = nullptr;
	IDirect3DTexture8 *t = nullptr;
	IDirect3DCubeTexture8 *cube = nullptr;
	IDirect3DVolumeTexture8 *vol = nullptr;
	IDirect3DSurface8 *img = nullptr;
	check(dev->CreateVertexBuffer(UINT(M), 0, 0, D3DPOOL_MANAGED, &vb) == D3D_OK && vb->Release() == 0
		&& dev->CreateVertexBuffer(UINT(M) + 1, 0, 0, D3DPOOL_MANAGED, &vb) == D3DERR_OUTOFVIDEOMEMORY
		&& dev->CreateIndexBuffer(UINT(M) + 2, 0, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib) == D3DERR_OUTOFVIDEOMEMORY,
		"maxResourceBytes 1 MiB: a 1 MiB vertex buffer created; 1 MiB + 1 (and an index buffer past it) refused");
	check(dev->CreateTexture(512, 512, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t) == D3D_OK && t->Release() == 0
		&& dev->CreateTexture(512, 512, 2, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t) == D3DERR_OUTOFVIDEOMEMORY
		&& dev->CreateTexture(1024, 256, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t) == D3D_OK && t->Release() == 0
		&& dev->CreateTexture(1024, 257, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t) == D3DERR_OUTOFVIDEOMEMORY,
		"a 512 x 512 A8R8G8B8 level (1 MiB) created; with its second level, or one row more, refused");
	check(dev->CreateCubeTexture(128, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cube) == D3D_OK && cube->Release() == 0
		&& dev->CreateCubeTexture(256, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cube) == D3DERR_OUTOFVIDEOMEMORY
		&& dev->CreateVolumeTexture(64, 64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &vol) == D3D_OK && vol->Release() == 0
		&& dev->CreateVolumeTexture(64, 64, 65, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &vol) == D3DERR_OUTOFVIDEOMEMORY,
		"a cube's six faces and a volume's depth count: 128 (384 KiB) and 64^3 (1 MiB) created, 256 and 64 x 64 x 65 refused");
	check(dev->CreateImageSurface(512, 512, D3DFMT_A8R8G8B8, &img) == D3D_OK && img->Release() == 0
		&& dev->CreateImageSurface(512, 513, D3DFMT_A8R8G8B8, &img) == D3DERR_OUTOFVIDEOMEMORY
		&& dev->CreateRenderTarget(512, 513, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, FALSE, &img) == D3DERR_OUTOFVIDEOMEMORY,
		"surfaces likewise: 512 x 512 created, 512 x 513 refused (image surface, render target)");
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
	defaultConfig();
}

// --- Hand-worked checks the mutation run asked for --------------------------------
//
// Each block kills mutants of the shim (Tests/Native/tools/d3d8_shim_mutants.py)
// that the other tests let through.

/// A recorded software device whose adapter identity is set by the test.
struct IdentityRecorder : OwningRecorder
{
	rb::AdapterIdentity identity{};
	const rb::AdapterIdentity &adapterIdentity() const override { return identity; }
};

void testHandWorked()
{
	std::printf("-- hand-worked checks (the mutation run's)\n");
	// The inline Win32 helpers.
	char buf[8] = "xxxxxxx";
	check(std::strcmp(lstrcpyn(buf, "hello", 3), "he") == 0 && buf[2] == '\0' && buf[3] == 'x'
		&& std::strcmp(lstrcpyn(buf, "hi", 8), "hi") == 0, "lstrcpyn copies at most n - 1 characters and terminates");
	{
		// Paths as the engine writes them: '\\' separates (batch 48b).
		const std::string dir = "d3d8_shim_paths." + std::to_string(getpid());
		std::error_code ec;
		check(CreateDirectory(dir.c_str(), nullptr) && CreateDirectory((dir + "\\sub").c_str(), nullptr) && std::filesystem::is_directory(dir + "/sub", ec)
			&& !CreateDirectory((dir + "\\sub").c_str(), nullptr), "CreateDirectory takes '\\' as a separator");
		std::ofstream(dir + "/sub/a.txt") << "a";
		const std::string file = dir + "\\sub\\a.txt";
		check(GetFileAttributes(file.c_str()) == FILE_ATTRIBUTE_NORMAL && GetFileAttributes((dir + "\\sub").c_str()) == FILE_ATTRIBUTE_DIRECTORY
			&& GetFileAttributes((file + "x").c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributes(nullptr) == INVALID_FILE_ATTRIBUTES,
			"GetFileAttributes takes '\\' as a separator");
		check(_access(file.c_str(), 0) == 0 && _access(file.c_str(), 6) == 0 && _access((file + "x").c_str(), 0) == -1
			&& _access(std::string(5000, 'a').c_str(), 0) == -1, "_access takes '\\' as a separator");
		std::filesystem::remove_all(dir, ec);
	}
	check(MulDiv(5, 3, 2) == 8 && MulDiv(-5, 3, 2) == -8 && MulDiv(7, 1, 2) == 4 && MulDiv(7, -1, 2) == -4 && MulDiv(6, 1, 4) == 2
		&& MulDiv(1, 1, 0) == -1 && MulDiv(0x7fffffff, 4, 1) == -1 && MulDiv(0x7fffffff, 4, 4) == 0x7fffffff,
		"MulDiv: 7.5 -> 8, -7.5 -> -8, 3.5 -> 4, -3.5 -> -4, 1.5 -> 2 (half away from zero); /0 and overflow -1; 64-bit product");
	// The adapter identity's ids (W3DShaderManager::getChipset reads them).
	{
		d3d8shim::Config cfg;
		cfg.factory = [](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
			std::unique_ptr<IdentityRecorder> r(new IdentityRecorder);
			if (!r->reset(params))
				return nullptr;
			std::snprintf(r->identity.driver, sizeof(r->identity.driver), "test");
			r->identity.vendorId = 0x10de;
			r->identity.deviceId = 0x0201;
			r->identity.subSysId = 0x1234;
			r->identity.revision = 0xa3;
			r->identity.driverVersion = (uint64_t(6) << 48) | (uint64_t(14) << 32) | (uint64_t(10) << 16) | 4523;
			return std::unique_ptr<rb::Device>(std::move(r));
		};
		d3d8shim::setConfig(cfg);
		IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
		D3DADAPTER_IDENTIFIER8 id;
		check(d3d && d3d->GetAdapterIdentifier(0, 0, &id) == D3D_OK && id.VendorId == 0x10de && id.DeviceId == 0x0201
			&& id.SubSysId == 0x1234 && id.Revision == 0xa3 && id.DriverVersion.HighPart == 0x0006000e
			&& id.DriverVersion.LowPart == 0x000a11ab && std::strcmp(id.Driver, "test") == 0,
			"GetAdapterIdentifier: the backend's vendor, device, subsystem, revision and driver version");
		if (d3d)
			d3d->Release();
		defaultConfig();
	}
	// Caps bits the engine reads, from rb::Caps both ways.
	for (int flip = 0; flip < 2; ++flip)
	{
		d3d8shim::Config cfg;
		cfg.factory = [flip](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
			rb::Caps caps = rb::softwareDefaultCaps();
			if (flip)
				caps.zBias = !caps.zBias, caps.fogVertex = !caps.fogVertex, caps.fogTable = !caps.fogTable,
				caps.fogRange = !caps.fogRange, caps.wBuffer = !caps.wBuffer;
			std::unique_ptr<rb::SoftwareDevice> d = rb::createSoftwareDevice(params.backBufferWidth, params.backBufferHeight, &caps);
			if (d && (params.backBufferFormat != rb::FMT_A8R8G8B8 || params.depthFormat != rb::ZFMT_D24S8) && !d->reset(params))
				return nullptr;
			return std::unique_ptr<rb::Device>(std::move(d));
		};
		d3d8shim::setConfig(cfg);
		IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
		rb::Caps rc = rb::softwareDefaultCaps();
		if (flip)
			rc.zBias = !rc.zBias, rc.fogVertex = !rc.fogVertex, rc.fogTable = !rc.fogTable, rc.fogRange = !rc.fogRange, rc.wBuffer = !rc.wBuffer;
		D3DCAPS8 c;
		const bool got = d3d && d3d->GetDeviceCaps(0, D3DDEVTYPE_HAL, &c) == D3D_OK;
		check(got && ((c.RasterCaps & D3DPRASTERCAPS_ZBIAS) != 0) == rc.zBias && ((c.RasterCaps & D3DPRASTERCAPS_FOGVERTEX) != 0) == rc.fogVertex
			&& ((c.RasterCaps & D3DPRASTERCAPS_FOGTABLE) != 0) == rc.fogTable && ((c.RasterCaps & D3DPRASTERCAPS_FOGRANGE) != 0) == rc.fogRange
			&& ((c.RasterCaps & D3DPRASTERCAPS_WBUFFER) != 0) == rc.wBuffer && c.StencilCaps == 0xff && c.ZCmpCaps == 0xff
			&& c.AlphaCmpCaps == 0xff && c.SrcBlendCaps == 0x1fff && c.DestBlendCaps == 0x1fff && c.MaxPointSize == rc.maxPointSize,
			flip ? "GetDeviceCaps with ZBIAS, fog and W-buffer caps inverted: the bits follow (StencilCaps all 8 operations)"
				 : "GetDeviceCaps: ZBIAS, FOGVERTEX, FOGTABLE, FOGRANGE, WBUFFER from rb::Caps; the 8 stencil operations, compare functions, blend factors");
		if (d3d)
			d3d->Release();
		defaultConfig();
	}
	// Reset clears what the shim keeps itself, and the scene.
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	D3DLIGHT8 light = {};
	light.Type = D3DLIGHT_DIRECTIONAL;
	light.Direction.z = 1.0f;
	D3DMATERIAL8 mat = {};
	mat.Power = 3.0f;
	const float plane[4] = { 1, 2, 3, 4 }, c4[4] = { 5, 6, 7, 8 };
	dev->SetLight(0, &light);
	dev->LightEnable(0, TRUE);
	dev->SetMaterial(&mat);
	dev->SetClipPlane(0, plane);
	dev->SetVertexShaderConstant(3, c4, 1);
	dev->SetPixelShaderConstant(2, c4, 1);
	dev->BeginScene();
	D3DPRESENT_PARAMETERS p = windowed(32, 32);
	check(dev->Reset(&p) == D3D_OK, "Reset inside a scene");
	D3DLIGHT8 lo;
	D3DMATERIAL8 mo;
	float po[4] = { 9, 9, 9, 9 }, vco[4] = { 9, 9, 9, 9 }, pco[4] = { 9, 9, 9, 9 };
	BOOL on = TRUE;
	check(dev->GetLight(0, &lo) == D3DERR_INVALIDCALL && dev->GetLightEnable(0, &on) == D3DERR_INVALIDCALL,
		"after Reset no light is set");
	check(dev->GetMaterial(&mo) == D3D_OK && mo.Power == 0.0f && dev->GetClipPlane(0, po) == D3D_OK && po[0] == 0.0f && po[3] == 0.0f,
		"after Reset the material and the clip planes are zero");
	check(dev->GetVertexShaderConstant(3, vco, 1) == D3D_OK && vco[0] == 0.0f && dev->GetPixelShaderConstant(2, pco, 1) == D3D_OK
		&& pco[3] == 0.0f, "after Reset the shader constants are zero");
	check(dev->BeginScene() == D3D_OK && dev->EndScene() == D3D_OK, "after Reset no scene is open (BeginScene succeeds)");
	// Clearing stencil needs stencil bits.
	IDirect3DSurface8 *bb = nullptr, *d16 = nullptr, *d24 = nullptr;
	dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb);
	dev->GetDepthStencilSurface(&d24);
	dev->CreateDepthStencilSurface(32, 32, D3DFMT_D16, D3DMULTISAMPLE_NONE, &d16);
	check(dev->SetRenderTarget(bb, d16) == D3D_OK && dev->Clear(0, nullptr, D3DCLEAR_STENCIL, 0, 1.0f, 0) == D3DERR_INVALIDCALL
		&& dev->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0) == D3D_OK && dev->SetRenderTarget(bb, d24) == D3D_OK
		&& dev->Clear(0, nullptr, D3DCLEAR_STENCIL, 0, 1.0f, 0) == D3D_OK,
		"Clear(STENCIL) on a D16 depth surface: D3DERR_INVALIDCALL; on D24S8: D3D_OK");
	d16->Release();
	d24->Release();
	bb->Release();
	// Present's rectangles belong to D3DSWAPEFFECT_COPY.
	const RECT pr = { 0, 0, 16, 16 };
	check(dev->Present(&pr, nullptr, nullptr, nullptr) == D3DERR_INVALIDCALL && dev->Present(nullptr, &pr, nullptr, nullptr) == D3DERR_INVALIDCALL
		&& dev->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK, "Present with rectangles under D3DSWAPEFFECT_DISCARD: D3DERR_INVALIDCALL");
	p.SwapEffect = D3DSWAPEFFECT_COPY;
	check(dev->Reset(&p) == D3D_OK && dev->Present(&pr, &pr, nullptr, nullptr) == D3D_OK, "under D3DSWAPEFFECT_COPY: D3D_OK");
	// CopyRects: no destination points copy each rectangle to its own place;
	// a surface onto itself is refused even where the rectangles do not overlap.
	IDirect3DSurface8 *a = nullptr, *b = nullptr;
	dev->CreateImageSurface(8, 8, D3DFMT_A8R8G8B8, &a);
	dev->CreateImageSurface(8, 8, D3DFMT_A8R8G8B8, &b);
	D3DLOCKED_RECT lr;
	a->LockRect(&lr, nullptr, 0);
	for (int i = 0; i < 64; ++i)
		static_cast<DWORD *>(lr.pBits)[(i / 8) * (lr.Pitch / 4) + i % 8] = 0xff000000u | DWORD(i);
	a->UnlockRect();
	b->LockRect(&lr, nullptr, 0);
	for (int y = 0; y < 8; ++y)
		std::memset(static_cast<BYTE *>(lr.pBits) + y * lr.Pitch, 0, 32);
	b->UnlockRect();
	const RECT src = { 4, 5, 6, 7 };
	const POINT dst = { 0, 0 };
	check(dev->CopyRects(a, &src, 1, b, nullptr) == D3D_OK, "CopyRects without destination points");
	b->LockRect(&lr, nullptr, D3DLOCK_READONLY);
	const DWORD *px = static_cast<const DWORD *>(lr.pBits);
	const int pitch = lr.Pitch / 4;
	check(px[5 * pitch + 4] == 0xff000000u + 44 && px[6 * pitch + 5] == 0xff000000u + 53 && px[0] == 0,
		"each rectangle lands at its own top left (4, 5), not at (0, 0)");
	b->UnlockRect();
	const RECT corner = { 0, 0, 2, 2 };
	const POINT far = { 5, 5 };
	check(dev->CopyRects(a, &corner, 1, a, &far) == D3DERR_INVALIDCALL && dev->CopyRects(a, &src, 1, b, &dst) == D3D_OK,
		"CopyRects of a surface onto itself (rectangles apart): D3DERR_INVALIDCALL");
	a->Release();
	b->Release();
	// D3DX: the mip count clamped to the chain (DX8Wrapper's MIP_LEVELS_n on
	// small textures), the A4R4G4B4 and DXT5 encoders.
	IDirect3DTexture8 *t = nullptr;
	check(D3DXCreateTexture(dev, 4, 4, 9, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t) == D3D_OK && t && t->GetLevelCount() == 3,
		"D3DXCreateTexture 4 x 4 asked for 9 levels: the 3 the chain has");
	IDirect3DSurface8 *s0 = nullptr, *d0 = nullptr;
	t->GetSurfaceLevel(0, &s0);
	t->LockRect(0, &lr, nullptr, 0);
	for (int i = 0; i < 16; ++i)	// alpha 0x00, 0x11, ... 0xff across the texels; colors (r, g, b) = (0xff, 0x80, 0x00)
		static_cast<DWORD *>(lr.pBits)[(i / 4) * (lr.Pitch / 4) + i % 4] = (DWORD(i * 0x11) << 24) | 0xff8000;
	t->UnlockRect(0);
	IDirect3DTexture8 *t4 = nullptr, *t5 = nullptr;
	D3DXCreateTexture(dev, 4, 4, 1, 0, D3DFMT_A4R4G4B4, D3DPOOL_MANAGED, &t4);
	t4->GetSurfaceLevel(0, &d0);
	check(D3DXLoadSurfaceFromSurface(d0, nullptr, nullptr, s0, nullptr, nullptr, D3DX_FILTER_POINT, 0) == D3D_OK, "A8R8G8B8 to A4R4G4B4");
	d0->Release();
	t4->LockRect(0, &lr, nullptr, D3DLOCK_READONLY);
	const WORD *w4 = static_cast<const WORD *>(lr.pBits);
	// alpha 0x11 * i / 255 * 15 = i; red 0xff -> 15; green 0x80 / 255 * 15 = 7.53 -> 8; blue 0.
	check(w4[0] == 0x0f80 && w4[1] == 0x1f80 && w4[3] == 0x3f80 && w4[lr.Pitch / 2] == 0x4f80, "A4R4G4B4: (alpha i, 15, 8, 0) for texel i");
	t4->UnlockRect(0);
	D3DXCreateTexture(dev, 4, 4, 1, 0, D3DFMT_DXT5, D3DPOOL_MANAGED, &t5);
	t5->GetSurfaceLevel(0, &d0);
	check(D3DXLoadSurfaceFromSurface(d0, nullptr, nullptr, s0, nullptr, nullptr, D3DX_FILTER_POINT, 0) == D3D_OK, "A8R8G8B8 to DXT5");
	d0->Release();
	t5->LockRect(0, &lr, nullptr, D3DLOCK_READONLY);
	const BYTE *b5 = static_cast<const BYTE *>(lr.pBits);
	// The eight-alpha mode: a0 = the largest alpha (0xff), a1 the smallest
	// (0); texel 0 (alpha 0) takes index 1, texel 15 (0xff) index 0; the color
	// endpoints are the one color (0xff, 0x80, 0) in 565: (31, 32, 0) = 0xfc00.
	const uint64_t bits = uint64_t(b5[2]) | (uint64_t(b5[3]) << 8) | (uint64_t(b5[4]) << 16) | (uint64_t(b5[5]) << 24)
		| (uint64_t(b5[6]) << 32) | (uint64_t(b5[7]) << 40);
	check(b5[0] == 0xff && b5[1] == 0x00 && (bits & 7) == 1 && ((bits >> 45) & 7) == 0 && b5[8] == 0x00 && b5[9] == 0xfc
		&& b5[10] == 0x00 && b5[11] == 0xfc, "DXT5: alpha endpoints 0xff and 0, texel 0 index 1, texel 15 index 0; color 0xfc00 twice");
	t5->UnlockRect(0);
	s0->Release();
	t5->Release();
	t4->Release();
	t->Release();
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
	// SetClipPlane and SetGammaRamp reach the backend.
	{
		OwningRecorder *recorder = nullptr;
		d3d8shim::Config cfg;
		cfg.factory = [&recorder](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
			std::unique_ptr<OwningRecorder> r(new OwningRecorder);
			if (!r->reset(params))
				return nullptr;
			recorder = r.get();
			return std::unique_ptr<rb::Device>(std::move(r));
		};
		d3d8shim::setConfig(cfg);
		IDirect3D8 *rd3d = Direct3DCreate8(D3D_SDK_VERSION);
		IDirect3DDevice8 *rdev = createDevice(rd3d, 24, 24);
		D3DGAMMARAMP ramp;
		for (int i = 0; i < 256; ++i)
			ramp.red[i] = ramp.green[i] = ramp.blue[i] = WORD(i * 100);
		const size_t before = recorder ? recorder->lines().size() : 0;
		rdev->SetClipPlane(2, plane);
		rdev->SetGammaRamp(0, &ramp);
		bool clip = false, gamma = false;
		for (size_t i = before; recorder && i < recorder->lines().size(); ++i)
		{
			clip = clip || recorder->lines()[i] == "setClipPlane 2 3f800000 40000000 40400000 40800000";
			gamma = gamma || recorder->lines()[i].rfind("setGammaRamp ", 0) == 0;
		}
		check(clip && gamma, "SetClipPlane and SetGammaRamp reach the backend (the recorder's lines)");
		// A refused CopyRects reaches no backend (the software device would
		// refuse a copy within one level itself; another backend might not).
		IDirect3DSurface8 *img = nullptr;
		rdev->CreateImageSurface(8, 8, D3DFMT_A8R8G8B8, &img);
		const RECT corner = { 0, 0, 2, 2 };
		const POINT far = { 5, 5 };
		const size_t lines = recorder ? recorder->lines().size() : 0;
		check(rdev->CopyRects(img, &corner, 1, img, &far) == D3DERR_INVALIDCALL && recorder && recorder->lines().size() == lines,
			"CopyRects of a surface onto itself: refused before any backend call");
		img->Release();
		// p10 (Fable 5.2's mutants of batch 34): a depth surface smaller than
		// the render target is refused by the shim itself, before the backend
		// is asked (the software device refuses it too; another might not).
		IDirect3DSurface8 *smallDs = nullptr, *bb = nullptr;
		rdev->CreateDepthStencilSurface(16, 16, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, &smallDs);
		rdev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb);
		const size_t rtLines = recorder ? recorder->lines().size() : 0;
		check(smallDs && bb && rdev->SetRenderTarget(bb, smallDs) == D3DERR_INVALIDCALL && recorder && recorder->lines().size() == rtLines,
			"SetRenderTarget with a depth surface smaller than the 24 x 24 target: refused before any backend call");
		if (smallDs)
			smallDs->Release();
		if (bb)
			bb->Release();
		rdev->Release();
		rd3d->Release();
		defaultConfig();
	}
}

void testLocks()
{
	std::printf("-- locks\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	IDirect3DTexture8 *tex = nullptr;
	dev->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex);
	D3DLOCKED_RECT lr = {}, lr2 = {};
	check(tex->LockRect(0, &lr, nullptr, 0) == D3D_OK && lr.pBits && lr.Pitch == 32, "a managed texture locks (pitch 32)");
	check(tex->LockRect(0, &lr2, nullptr, 0) == D3DERR_INVALIDCALL && !lr2.pBits, "a second lock of the level: D3DERR_INVALIDCALL");
	check(tex->UnlockRect(0) == D3D_OK && tex->UnlockRect(0) == D3D_OK, "UnlockRect; a second: D3D_OK for a 2D texture (Wine's test_lockrect_invalid)");
	const RECT r = { 2, 2, 4, 6 };
	check(tex->LockRect(0, &lr2, &r, 0) == D3D_OK && static_cast<BYTE *>(lr2.pBits) == static_cast<BYTE *>(lr.pBits) + 2 * 32 + 2 * 4,
		"a sub-rectangle lock points at its first texel");
	tex->UnlockRect(0);
	check(tex->LockRect(1, &lr2, nullptr, 0) == D3DERR_INVALIDCALL, "a level past the chain: D3DERR_INVALIDCALL");
	check(tex->LockRect(0, &lr2, nullptr, D3DLOCK_DISCARD | D3DLOCK_READONLY) == D3DERR_INVALIDCALL, "DISCARD | READONLY");
	tex->Release();
	IDirect3DTexture8 *def = nullptr, *dyn = nullptr;
	dev->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &def);
	dev->CreateTexture(8, 8, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &dyn);
	check(def->LockRect(0, &lr, nullptr, 0) == D3DERR_INVALIDCALL && dyn->LockRect(0, &lr, nullptr, 0) == D3D_OK,
		"D3DPOOL_DEFAULT textures are not lockable, unless dynamic");
	dyn->UnlockRect(0);
	def->Release();
	dyn->Release();
	IDirect3DSurface8 *rt = nullptr, *rtl = nullptr, *img = nullptr, *ds = nullptr, *bb = nullptr;
	dev->CreateRenderTarget(8, 8, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, FALSE, &rt);
	dev->CreateRenderTarget(8, 8, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, TRUE, &rtl);
	dev->CreateImageSurface(8, 8, D3DFMT_R5G6B5, &img);
	dev->CreateDepthStencilSurface(8, 8, D3DFMT_D16, D3DMULTISAMPLE_NONE, &ds);
	dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb);
	check(rt->LockRect(&lr, nullptr, 0) == D3DERR_INVALIDCALL && rtl->LockRect(&lr, nullptr, 0) == D3D_OK,
		"render targets lock only when created lockable");
	rtl->UnlockRect();
	check(img->LockRect(&lr, nullptr, 0) == D3D_OK && lr.Pitch == 16 && img->UnlockRect() == D3D_OK, "image surfaces lock");
	check(ds->LockRect(&lr, nullptr, 0) == D3DERR_INVALIDCALL, "depth surfaces do not (rb::Device has no depth lock)");
	check(bb->LockRect(&lr, nullptr, 0) == D3DERR_INVALIDCALL, "the back buffer without D3DPRESENTFLAG_LOCKABLE_BACKBUFFER");
	for (IDirect3DSurface8 *s : { rt, rtl, img, ds, bb })
		s->Release();
	IDirect3DVertexBuffer8 *vb = nullptr;
	IDirect3DIndexBuffer8 *ib = nullptr;
	check(dev->CreateVertexBuffer(64, D3DUSAGE_DYNAMIC, 0, D3DPOOL_MANAGED, &vb) == D3DERR_INVALIDCALL && !vb
		&& dev->CreateIndexBuffer(64, D3DUSAGE_DYNAMIC, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib) == D3DERR_INVALIDCALL && !ib,
		"dynamic managed buffers: D3DERR_INVALIDCALL, as dynamic managed textures (D3DUSAGE_DYNAMIC excludes D3DPOOL_MANAGED)");
	dev->CreateVertexBuffer(64, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &vb);
	BYTE *p = nullptr, *q = nullptr;
	check(vb->Lock(16, 16, &p, D3DLOCK_DISCARD) == D3D_OK && p && vb->Lock(0, 0, &q, D3DLOCK_NOOVERWRITE) == D3D_OK
		&& vb->Unlock() == D3D_OK && vb->Unlock() == D3D_OK && vb->Unlock() == D3DERR_INVALIDCALL,
		"buffer locks nest; each Unlock ends one; one more: D3DERR_INVALIDCALL");
	check(vb->Lock(60, 8, &p, 0) == D3DERR_INVALIDCALL && vb->Lock(64, 0, &p, 0) == D3DERR_INVALIDCALL && vb->Lock(0, 4, nullptr, 0) == D3DERR_INVALIDCALL,
		"a range past the end, an empty range at the end, a null pointer: D3DERR_INVALIDCALL");
	vb->Release();
	dev->Release();
	d3d->Release();
}

void testLockRects()
{
	// Wine's d3d8 test_lockrect_invalid (run on Windows): LockRect of a 2D
	// texture's level does not validate the rectangle (D3D_OK, the pointer at
	// its top left), and unlocking a level not locked is D3D_OK; image
	// surfaces and cube faces validate it (D3DERR_INVALIDCALL) and a failed
	// lock zeroes D3DLOCKED_RECT. The shim refuses, for memory safety, a
	// rectangle on a 2D level that would reach outside the level's memory
	// (D3D8 hands out a pointer there).
	std::printf("-- lock rectangles (Wine's test_lockrect_invalid)\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 16, 16);
	const RECT valid[] = { { 60, 60, 68, 68 }, { 120, 60, 128, 68 }, { 60, 120, 68, 128 } };
	struct Invalid { RECT r; bool insideLevel; };
	const Invalid invalid[] = {
		{ { 60, 60, 60, 68 }, true },		// 0 height
		{ { 60, 60, 68, 60 }, true },		// 0 width
		{ { 68, 60, 60, 68 }, true },		// left > right
		{ { 60, 68, 68, 60 }, true },		// top > bottom
		{ { -8, 60, 0, 68 }, false },		// left < surface
		{ { 60, -8, 68, 0 }, false },		// top < surface
		{ { -16, 60, -8, 68 }, false },		// right < surface
		{ { 60, -16, 68, -8 }, false },		// bottom < surface
		{ { 60, 60, 136, 68 }, true },		// right > surface (rows 60-67 reach into the next rows)
		{ { 60, 60, 68, 136 }, false },		// bottom > surface (past the level's last row)
		{ { 136, 60, 144, 68 }, true },		// left > surface (still inside the level's memory)
		{ { 60, 136, 68, 144 }, false },	// top > surface
	};
	IDirect3DTexture8 *tex = nullptr;
	IDirect3DCubeTexture8 *cube = nullptr;
	IDirect3DSurface8 *img = nullptr, *level = nullptr;
	dev->CreateTexture(128, 128, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex);
	dev->CreateCubeTexture(128, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cube);
	dev->CreateImageSurface(128, 128, D3DFMT_A8R8G8B8, &img);
	tex->GetSurfaceLevel(0, &level);
	D3DLOCKED_RECT lr;
	tex->LockRect(0, &lr, nullptr, 0);
	BYTE *texBase = static_cast<BYTE *>(lr.pBits);
	tex->UnlockRect(0);
	img->LockRect(&lr, nullptr, 0);
	BYTE *imgBase = static_cast<BYTE *>(lr.pBits);
	img->UnlockRect();
	bool okValid = true;
	for (const RECT &r : valid)
	{
		okValid = okValid && tex->LockRect(0, &lr, &r, 0) == D3D_OK && static_cast<BYTE *>(lr.pBits) == texBase + r.top * lr.Pitch + r.left * 4
			&& tex->UnlockRect(0) == D3D_OK;
		okValid = okValid && img->LockRect(&lr, &r, 0) == D3D_OK && static_cast<BYTE *>(lr.pBits) == imgBase + r.top * lr.Pitch + r.left * 4
			&& img->UnlockRect() == D3D_OK;
	}
	check(okValid, "valid rectangles: the pointer at top * pitch + left * 4 (texture and image surface)");
	bool okTex = true, okImg = true, okCube = true;
	for (const Invalid &v : invalid)
	{
		lr.pBits = reinterpret_cast<void *>(0xdeadbeef);
		lr.Pitch = 1;
		HRESULT h = level->LockRect(&lr, &v.r, 0);
		if (v.insideLevel)
			okTex = okTex && h == D3D_OK && static_cast<BYTE *>(lr.pBits) == texBase + v.r.top * 512 + v.r.left * 4 && level->UnlockRect() == D3D_OK;
		else
			okTex = okTex && h == D3DERR_INVALIDCALL && lr.pBits == reinterpret_cast<void *>(0xdeadbeef);
		lr.pBits = reinterpret_cast<void *>(0xdeadbeef);
		lr.Pitch = 1;
		h = img->LockRect(&lr, &v.r, 0);
		okImg = okImg && h == D3DERR_INVALIDCALL && !lr.pBits && lr.Pitch == 0;
		lr.pBits = reinterpret_cast<void *>(0xdeadbeef);
		lr.Pitch = 1;
		h = cube->LockRect(D3DCUBEMAP_FACE_NEGATIVE_X, 0, &lr, &v.r, 0);
		okCube = okCube && h == D3DERR_INVALIDCALL && !lr.pBits && lr.Pitch == 0;
	}
	check(okTex, "a 2D texture's level: empty, inverted and overhanging rectangles lock at their top left; ones reaching outside the level's memory are refused");
	check(okImg, "an image surface: every invalid rectangle D3DERR_INVALIDCALL, D3DLOCKED_RECT zeroed");
	check(okCube, "a cube face: likewise");
	lr.pBits = reinterpret_cast<void *>(0xdeadbeef);
	lr.Pitch = 1;
	check(img->LockRect(&lr, nullptr, 0) == D3D_OK && img->LockRect(&lr, nullptr, 0) == D3DERR_INVALIDCALL && !lr.pBits && lr.Pitch == 0
		&& img->UnlockRect() == D3D_OK && img->UnlockRect() == D3DERR_INVALIDCALL,
		"an image surface locked twice: the second D3DERR_INVALIDCALL, zeroed; unlocked twice: D3DERR_INVALIDCALL");
	check(tex->LockRect(0, &lr, nullptr, 0) == D3D_OK, "the texture locked");
	lr.pBits = reinterpret_cast<void *>(0xdeadbeef);
	lr.Pitch = 1;
	check(tex->LockRect(0, &lr, nullptr, 0) == D3DERR_INVALIDCALL && lr.pBits == reinterpret_cast<void *>(0xdeadbeef) && lr.Pitch == 1
		&& level->LockRect(&lr, nullptr, 0) == D3DERR_INVALIDCALL && tex->UnlockRect(0) == D3D_OK && tex->UnlockRect(0) == D3D_OK
		&& level->UnlockRect() == D3D_OK, "a 2D texture locked twice: D3DERR_INVALIDCALL, untouched; unlocked twice: D3D_OK");
	level->Release();
	img->Release();
	cube->Release();
	tex->Release();
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
}

void testResetAndRenderTargets()
{
	std::printf("-- Reset, render targets, copies, clears\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	IDirect3DTexture8 *managed = nullptr;
	dev->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &managed);
	dev->SetTexture(2, managed);
	dev->SetRenderState(D3DRS_LIGHTING, FALSE);
	IDirect3DVertexBuffer8 *vb = nullptr;
	dev->CreateVertexBuffer(64, D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &vb);
	D3DPRESENT_PARAMETERS p = windowed(48, 40);
	check(dev->Reset(&p) == D3DERR_DEVICELOST && dev->TestCooperativeLevel() == D3DERR_DEVICENOTRESET
		&& dev->Present(nullptr, nullptr, nullptr, nullptr) == D3DERR_DEVICELOST,
		"Reset with a D3DPOOL_DEFAULT buffer alive: D3DERR_DEVICELOST; the device needs a reset (DEVICENOTRESET, Present DEVICELOST)");
	IDirect3DBaseTexture8 *still = nullptr;
	check(dev->GetTexture(2, &still) == D3D_OK && still == managed, "the failed Reset changed no binding");
	if (still)
		still->Release();
	vb->Release();
	check(dev->Reset(&p) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK, "after releasing it Reset succeeds");
	check(defaultStatesHold(dev), "after Reset: D3D8's defaults again (LIGHTING back to TRUE)");
	IDirect3DBaseTexture8 *got = nullptr;
	check(dev->GetTexture(2, &got) == D3D_OK && got == nullptr && refCount(managed) == 1, "Reset unbinds textures (the binding's reference returned)");
	IDirect3DSurface8 *bb = nullptr;
	D3DSURFACE_DESC sd;
	check(dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb) == D3D_OK && SUCCEEDED(bb->GetDesc(&sd)) && sd.Width == 48 && sd.Height == 40,
		"the back buffer has the new size");
	IDirect3DSurface8 *ds = nullptr, *cur = nullptr;
	check(dev->GetDepthStencilSurface(&ds) == D3D_OK && SUCCEEDED(ds->GetDesc(&sd)) && sd.Format == D3DFMT_D24S8, "the automatic depth surface");
	// Render targets.
	IDirect3DTexture8 *rtt = nullptr;
	check(dev->CreateTexture(16, 16, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &rtt) == D3D_OK, "a render target texture");
	IDirect3DSurface8 *level0 = nullptr;
	rtt->GetSurfaceLevel(0, &level0);
	check(dev->SetRenderTarget(level0, nullptr) == D3D_OK && refCount(rtt) == 2,
		"SetRenderTarget does not change the reference count (the texture's: its own and its level's)");
	D3DVIEWPORT8 vp;
	check(dev->GetViewport(&vp) == D3D_OK && vp.Width == 16 && vp.Height == 16, "a new render target resets the viewport to it");
	check(dev->GetDepthStencilSurface(&cur) == D3DERR_NOTFOUND && cur == nullptr, "no depth surface: D3DERR_NOTFOUND, null (Wine's d3d8)");
	check(dev->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0) == D3DERR_INVALIDCALL, "clearing a depth buffer that is not bound");
	check(dev->SetRenderTarget(nullptr, ds) == D3D_OK && dev->GetRenderTarget(&cur) == D3D_OK && cur == level0,
		"a null render target keeps the current one");
	cur->Release();
	check(dev->SetRenderTarget(bb, nullptr) == D3D_OK && refCount(rtt) == 2, "back to the back buffer: the count unchanged");
	IDirect3DSurface8 *smallDs = nullptr;
	dev->CreateDepthStencilSurface(8, 8, D3DFMT_D16, D3DMULTISAMPLE_NONE, &smallDs);
	check(dev->SetRenderTarget(level0, smallDs) == D3DERR_INVALIDCALL, "a depth surface smaller than the target: D3DERR_INVALIDCALL");
	check(dev->SetRenderTarget(smallDs, nullptr) == D3DERR_INVALIDCALL, "a depth surface as the render target");
	check(dev->SetRenderTarget(bb, ds) == D3D_OK, "the back buffer and its depth surface again");
	check(dev->Clear(1, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0) == D3DERR_INVALIDCALL && dev->Clear(0, nullptr, 8, 0, 1.0f, 0) == D3DERR_INVALIDCALL
		&& dev->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 2.0f, 0) == D3DERR_INVALIDCALL,
		"Clear: a count without rectangles, an unknown flag, z above 1: D3DERR_INVALIDCALL");
	// Copies and the front buffer.
	const D3DRECT strip = { 4, 4, 12, 8 };
	check(dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xff102030, 1.0f, 0) == D3D_OK
		&& dev->Clear(1, &strip, D3DCLEAR_TARGET, 0xffff8000, 1.0f, 0) == D3D_OK, "Clear, then a rectangle");
	IDirect3DSurface8 *front = nullptr, *tooSmall = nullptr;
	dev->CreateImageSurface(48, 40, D3DFMT_A8R8G8B8, &front);
	dev->CreateImageSurface(40, 40, D3DFMT_A8R8G8B8, &tooSmall);
	check(dev->GetFrontBuffer(front) == D3D_OK && dev->GetFrontBuffer(tooSmall) == D3DERR_INVALIDCALL,
		"GetFrontBuffer into an A8R8G8B8 image surface; one smaller than the screen: D3DERR_INVALIDCALL");
	D3DLOCKED_RECT lr;
	front->LockRect(&lr, nullptr, D3DLOCK_READONLY);
	const DWORD *px = static_cast<const DWORD *>(lr.pBits);
	check((px[0] & 0xffffff) == 0x102030 && (px[5 * (lr.Pitch / 4) + 6] & 0xffffff) == 0xff8000,
		"the front buffer: the clear color, and the rectangle's at (6, 5)");
	front->UnlockRect();
	IDirect3DSurface8 *copy = nullptr;
	dev->CreateImageSurface(16, 16, D3DFMT_A8R8G8B8, &copy);
	const RECT src = { 4, 4, 8, 6 };
	const POINT dst = { 1, 1 };
	check(dev->CopyRects(front, &src, 1, copy, &dst) == D3D_OK, "CopyRects");
	copy->LockRect(&lr, nullptr, D3DLOCK_READONLY);
	px = static_cast<const DWORD *>(lr.pBits);
	check((px[1 * (lr.Pitch / 4) + 1] & 0xffffff) == 0xff8000 && (px[0] & 0xffffff) != 0xff8000, "CopyRects copies the rectangle to the point");
	copy->UnlockRect();
	IDirect3DSurface8 *other = nullptr;
	dev->CreateImageSurface(16, 16, D3DFMT_R5G6B5, &other);
	check(dev->CopyRects(front, nullptr, 0, other, nullptr) == D3DERR_INVALIDCALL && dev->CopyRects(copy, nullptr, 0, copy, nullptr) == D3DERR_INVALIDCALL,
		"CopyRects between formats, or onto itself: D3DERR_INVALIDCALL");
	// UpdateTexture: system memory to default pool.
	IDirect3DTexture8 *sys = nullptr, *vid = nullptr, *vid2 = nullptr;
	dev->CreateTexture(8, 8, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sys);
	dev->CreateTexture(4, 4, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &vid);
	dev->CreateTexture(4, 4, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &vid2);
	check(dev->UpdateTexture(sys, vid) == D3D_OK, "UpdateTexture 8 x 8 (4 levels) into 4 x 4 (3): the top level skipped");
	check(dev->UpdateTexture(sys, vid2) == D3DERR_INVALIDCALL && dev->UpdateTexture(vid, sys) == D3DERR_INVALIDCALL,
		"UpdateTexture into a managed texture, or from the default pool: D3DERR_INVALIDCALL");
	for (IUnknown *u : std::initializer_list<IUnknown *>{ sys, vid, vid2, other, copy, front, tooSmall, smallDs, level0, ds, bb, managed })
		u->Release();
	rtt->Release();
	check(dev->Release() == 0, "everything released: the device goes");
	d3d->Release();
}

void testReset()
{
	// Wine's d3d8 test_reset (run on Windows), where the shim can follow it:
	// Reset fails with D3DERR_DEVICELOST while the application holds a
	// default-pool resource or a reference to an implicit surface, with
	// D3DERR_INVALIDCALL for invalid parameters; either way the device then
	// needs a reset (TestCooperativeLevel: D3DERR_DEVICENOTRESET).
	// Default-pool resources only the device binds do not block it. The shim
	// refuses before it touches the bindings or the backend, so a pointer
	// from a lock of the back buffer stays valid.
	std::printf("-- Reset (Wine's test_reset)\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	D3DPRESENT_PARAMETERS p = windowed(32, 32);
	p.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
	IDirect3DDevice8 *dev = nullptr;
	d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &dev);
	D3DPRESENT_PARAMETERS r = windowed(40, 24);
	r.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
	IDirect3DSurface8 *bb = nullptr;
	D3DLOCKED_RECT lr = {};
	check(dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb) == D3D_OK && bb->LockRect(&lr, nullptr, 0) == D3D_OK && lr.pBits,
		"the back buffer, locked (D3DPRESENTFLAG_LOCKABLE_BACKBUFFER)");
	check(dev->Reset(&r) == D3DERR_DEVICELOST && dev->TestCooperativeLevel() == D3DERR_DEVICENOTRESET,
		"Reset while the application holds the back buffer: D3DERR_DEVICELOST, then DEVICENOTRESET");
	std::memset(lr.pBits, 0x5a, size_t(lr.Pitch) * 32);	// the lock's memory is still the surface's (ASan: no use after free)
	D3DSURFACE_DESC sd;
	check(bb->GetDesc(&sd) == D3D_OK && sd.Width == 32 && bb->UnlockRect() == D3D_OK, "the back buffer is unchanged and unlocks");
	check(bb->Release() == 0 && dev->Reset(&r) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK,
		"released: Reset succeeds and the device is usable");
	IDirect3DSurface8 *ds = nullptr;
	check(dev->GetDepthStencilSurface(&ds) == D3D_OK && dev->Reset(&r) == D3DERR_DEVICELOST && ds->Release() == 0
		&& dev->Reset(&r) == D3D_OK, "a reference to the automatic depth surface blocks Reset too (D3DERR_DEVICELOST)");
	IDirect3DTexture8 *tex = nullptr;
	dev->CreateTexture(16, 16, 1, 0, D3DFMT_R5G6B5, D3DPOOL_DEFAULT, &tex);
	check(dev->Reset(&r) == D3DERR_DEVICELOST && dev->TestCooperativeLevel() == D3DERR_DEVICENOTRESET && tex->Release() == 0
		&& dev->Reset(&r) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK,
		"a default-pool texture: D3DERR_DEVICELOST; released, Reset succeeds");
	IDirect3DSurface8 *rt = nullptr;
	dev->CreateRenderTarget(16, 16, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, FALSE, &rt);
	check(dev->Reset(&r) == D3DERR_DEVICELOST && rt->Release() == 0 && dev->Reset(&r) == D3D_OK, "a render target: likewise");
	// Default-pool resources bound but no longer referenced do not block it.
	IDirect3DVertexBuffer8 *vb = nullptr;
	IDirect3DIndexBuffer8 *ib = nullptr;
	dev->CreateVertexBuffer(16, 0, D3DFVF_XYZ, D3DPOOL_DEFAULT, &vb);
	dev->CreateIndexBuffer(16, 0, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib);
	dev->CreateTexture(16, 16, 0, 0, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &tex);
	check(dev->SetStreamSource(0, vb, 16) == D3D_OK && vb->Release() == 0 && dev->SetIndices(ib, 0) == D3D_OK && ib->Release() == 0
		&& dev->SetTexture(0, tex) == D3D_OK, "bound default-pool buffers released to 0; a bound texture still referenced");
	check(dev->Reset(&r) == D3DERR_DEVICELOST && dev->TestCooperativeLevel() == D3DERR_DEVICENOTRESET, "the referenced texture blocks Reset");
	check(tex->Release() == 0 && dev->Reset(&r) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK,
		"released (still bound): Reset succeeds, the bound-only resources go with the bindings");
	// System-memory and managed resources are fine, locked ones included.
	IDirect3DTexture8 *sys = nullptr, *managed = nullptr;
	dev->CreateTexture(16, 16, 1, 0, D3DFMT_R5G6B5, D3DPOOL_SYSTEMMEM, &sys);
	dev->CreateTexture(16, 16, 1, 0, D3DFMT_R5G6B5, D3DPOOL_MANAGED, &managed);
	check(sys->LockRect(0, &lr, nullptr, 0) == D3D_OK && dev->Reset(&r) == D3D_OK && sys->UnlockRect(0) == D3D_OK,
		"system-memory and managed textures do not block Reset (a locked one neither)");
	sys->Release();
	managed->Release();
	// Invalid parameters: D3DERR_INVALIDCALL, and the device needs a reset.
	D3DPRESENT_PARAMETERS bad = windowed(32, 32);
	bad.Windowed = FALSE;
	bad.BackBufferWidth = 801;
	check(dev->Reset(&bad) == D3DERR_INVALIDCALL && dev->TestCooperativeLevel() == D3DERR_DEVICENOTRESET,
		"fullscreen at a size no mode has: D3DERR_INVALIDCALL, then DEVICENOTRESET");
	check(dev->Reset(&r) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK, "a valid Reset recovers");
	D3DPRESENT_PARAMETERS plain = windowed(40, 24);
	check(dev->Reset(&plain) == D3D_OK && dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb) == D3D_OK
		&& bb->LockRect(&lr, nullptr, 0) == D3DERR_INVALIDCALL && bb->Release() == 0 && dev->Reset(&r) == D3D_OK
		&& dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb) == D3D_OK && bb->LockRect(&lr, nullptr, 0) == D3D_OK
		&& bb->UnlockRect() == D3D_OK && bb->Release() == 0, "the back buffer locks as the last Reset's D3DPRESENTFLAG_LOCKABLE_BACKBUFFER says");
	check(dev->Release() == 0 && d3d->Release() == 0, "everything released");
}

void testShadersAndDraws()
{
	std::printf("-- shaders and draws\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	const DWORD decl[] = { D3DVSD_STREAM(0), D3DVSD_REG(0, D3DVSDT_FLOAT3), D3DVSD_END() };
	const DWORD fn[] = { D3DVS_VERSION(1, 1), D3DSIO_MOV, 0xc00f0000 /* oPos */, 0x90e40000 /* v0 */, D3DVS_END() };
	DWORD h1 = 0, h2 = 0;
	check(dev->CreateVertexShader(decl, fn, &h1, 0) == D3D_OK && dev->CreateVertexShader(decl, fn, &h2, 0) == D3D_OK,
		"CreateVertexShader (the reference backend stores shaders it does not execute)");
	check((h1 & D3DFVF_RESERVED0) && (h2 & D3DFVF_RESERVED0) && h1 != h2 && h1 != D3DFVF_XYZ && h1 != D3DFVF_XYZRHW,
		"vertex shader handles have bit 0 set: never an FVF code (D3DFVF_RESERVED0)");
	DWORD cur = 0;
	check(dev->SetVertexShader(h2) == D3D_OK && dev->GetVertexShader(&cur) == D3D_OK && cur == h2, "SetVertexShader(handle)");
	check(dev->SetVertexShader(D3DFVF_XYZ | D3DFVF_DIFFUSE) == D3D_OK && dev->GetVertexShader(&cur) == D3D_OK
		&& cur == (D3DFVF_XYZ | D3DFVF_DIFFUSE), "SetVertexShader(FVF)");
	check(dev->SetVertexShader(h2 + 2) == D3DERR_INVALIDCALL, "a handle no shader has: D3DERR_INVALIDCALL");
	DWORD size = 0;
	check(dev->GetVertexShaderFunction(h1, nullptr, &size) == D3D_OK && size == sizeof(fn)
		&& dev->GetVertexShaderDeclaration(h1, nullptr, &size) == D3D_OK && size == sizeof(decl),
		"the token arrays are measured to their END tokens (D3D8 takes no lengths)");
	check(dev->DeleteVertexShader(h1) == D3D_OK && dev->DeleteVertexShader(h1) == D3DERR_INVALIDCALL
		&& dev->SetVertexShader(h1) == D3DERR_INVALIDCALL, "DeleteVertexShader; the handle is gone");
	const DWORD unterminatedDecl[] = { D3DVSD_STREAM(0), D3DVSD_END() };
	const DWORD badVersion[] = { D3DPS_VERSION(1, 1), D3DVS_END() };
	check(dev->CreateVertexShader(unterminatedDecl, badVersion, &h1, 0) == D3DERR_INVALIDCALL
		&& dev->CreateVertexShader(decl, nullptr, &h1, 0) == D3DERR_INVALIDCALL,
		"a pixel shader version in a vertex shader, a null function: D3DERR_INVALIDCALL");
	const DWORD ps[] = { D3DPS_VERSION(1, 1), D3DSIO_TEX, 0xb00f0000 /* t0 */, D3DSIO_MOV, 0x800f0000 /* r0 */, 0xb0e40000, D3DPS_END() };
	DWORD hp = 0;
	check(dev->CreatePixelShader(ps, &hp) == D3D_OK && hp != 0 && dev->SetPixelShader(hp) == D3D_OK && dev->GetPixelShader(&cur) == D3D_OK
		&& cur == hp && dev->SetPixelShader(hp + 100) == D3DERR_INVALIDCALL && dev->DeletePixelShader(hp) == D3D_OK
		&& dev->GetPixelShader(&cur) == D3D_OK && cur == 0, "pixel shaders: create, set, delete (the bound one unbound)");
	const float c[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
	float co[8] = {};
	check(dev->SetVertexShaderConstant(94, c, 2) == D3D_OK && dev->GetVertexShaderConstant(95, co, 1) == D3D_OK && co[0] == 5.0f
		&& dev->SetVertexShaderConstant(95, c, 2) == D3DERR_INVALIDCALL && dev->SetPixelShaderConstant(7, c, 2) == D3DERR_INVALIDCALL,
		"shader constants: within 96 vertex / 8 pixel registers");
	// Draw validation.
	dev->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
	struct V { float x, y, z, w; DWORD c; } v[3] = { { 0, 0, 0, 1, 0 }, { 4, 0, 0, 1, 0 }, { 0, 4, 0, 1, 0 } };
	check(dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 1) == D3DERR_INVALIDCALL, "DrawPrimitive without a stream: D3DERR_INVALIDCALL");
	check(dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, v, sizeof(V)) == D3D_OK && dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, v, 4) == D3DERR_INVALIDCALL
		&& dev->DrawPrimitiveUP(D3DPRIMITIVETYPE(7), 1, v, sizeof(V)) == D3DERR_INVALIDCALL
		&& dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, nullptr, sizeof(V)) == D3DERR_INVALIDCALL
		&& dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 0, v, sizeof(V)) == D3D_OK,
		"DrawPrimitiveUP; a stride below the FVF's, an unknown type, null vertices: D3DERR_INVALIDCALL; 0 primitives: D3D_OK");
	IDirect3DVertexBuffer8 *vb = nullptr;
	dev->CreateVertexBuffer(3 * sizeof(V), 0, 0, D3DPOOL_MANAGED, &vb);
	dev->SetStreamSource(0, vb, sizeof(V));
	check(dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 1) == D3D_OK && dev->DrawPrimitive(D3DPT_TRIANGLELIST, 1, 1) == D3DERR_INVALIDCALL,
		"DrawPrimitive within the buffer; one vertex past it: D3DERR_INVALIDCALL");
	dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, v, sizeof(V));
	IDirect3DVertexBuffer8 *after = nullptr;
	UINT stride = 1;
	check(dev->GetStreamSource(0, &after, &stride) == D3D_OK && !after && stride == 0 && refCount(vb) == 1,
		"DrawPrimitiveUP unbinds stream 0 (D3D8), the binding's reference returned");
	IDirect3DIndexBuffer8 *ib = nullptr;
	dev->CreateIndexBuffer(6, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib);
	dev->SetStreamSource(0, vb, sizeof(V));
	dev->SetIndices(ib, 0);
	check(dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 3, 0, 1) == D3D_OK
		&& dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 1, 3, 0, 1) == D3DERR_INVALIDCALL
		&& dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 3, 1, 1) == D3DERR_INVALIDCALL,
		"DrawIndexedPrimitive; a vertex range or indices past their buffers: D3DERR_INVALIDCALL");
	check(dev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 3, 1, v, D3DFMT_INDEX16, v, sizeof(V)) == D3DERR_INVALIDCALL,
		"DrawIndexedPrimitiveUP: not provided");
	dev->SetStreamSource(0, nullptr, 0);
	dev->SetIndices(nullptr, 0);
	vb->Release();
	ib->Release();
	check(dev->Release() == 0, "the device goes (its shaders destroyed)");
	d3d->Release();
}

void testSwapChain()
{
	std::printf("-- additional swap chains\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	D3DPRESENT_PARAMETERS p = windowed(20, 10, D3DFMT_X8R8G8B8, D3DFMT_UNKNOWN);
	IDirect3DSwapChain8 *chain = nullptr;
	check(dev->CreateAdditionalSwapChain(&p, &chain) == D3D_OK && refCount(dev) == 2, "CreateAdditionalSwapChain (it holds the device)");
	IDirect3DSurface8 *bb = nullptr;
	D3DSURFACE_DESC sd;
	check(chain->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb) == D3D_OK && SUCCEEDED(bb->GetDesc(&sd)) && sd.Width == 20
		&& refCount(chain) == 2, "its back buffer: 20 wide; a reference on the swap chain");
	check(chain->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK, "Present on it");
	D3DPRESENT_PARAMETERS full = windowed(800, 600);
	full.Windowed = FALSE;
	IDirect3DSwapChain8 *chain2 = nullptr;
	check(dev->CreateAdditionalSwapChain(&full, &chain2) == D3DERR_INVALIDCALL, "a fullscreen additional swap chain: D3DERR_INVALIDCALL");
	D3DPRESENT_PARAMETERS r = windowed(32, 32);
	check(dev->Reset(&r) == D3DERR_DEVICELOST, "Reset with a swap chain alive: D3DERR_DEVICELOST (D3D8: release them first)");
	chain->Release();
	check(bb->Release() == 0 && refCount(dev) == 1, "the swap chain goes with its back buffer's last reference");
	check(dev->Reset(&r) == D3D_OK, "then Reset succeeds");
	dev->Release();
	d3d->Release();
}

// --- D3DX ---------------------------------------------------------------------------

DWORD pixelAt(IDirect3DTexture8 *t, UINT level, UINT x, UINT y)
{
	D3DLOCKED_RECT lr;
	if (FAILED(t->LockRect(level, &lr, nullptr, D3DLOCK_READONLY)))
		return 0xdeadbeef;
	const DWORD v = static_cast<const DWORD *>(lr.pBits)[y * (lr.Pitch / 4) + x];
	t->UnlockRect(level);
	return v;
}

void testD3dx()
{
	std::printf("-- D3DX\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	check(D3DXGetFVFVertexSize(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX2) == 40
		&& D3DXGetFVFVertexSize(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1 | D3DFVF_TEXCOORDSIZE3(0)) == 32,
		"D3DXGetFVFVertexSize: 12 + 12 + 2 * 8 = 40; 16 + 4 + 12 = 32");
	char text[64];
	check(D3DXGetErrorStringA(D3DERR_INVALIDCALL, text, sizeof(text)) == D3D_OK && std::strcmp(text, "D3DERR_INVALIDCALL") == 0
		&& D3DXGetErrorStringA(0x12345678, text, sizeof(text)) == D3D_OK && std::strcmp(text, "Unknown error 0x12345678") == 0,
		"D3DXGetErrorStringA");
	IDirect3DTexture8 *t = nullptr;
	check(D3DXCreateTexture(dev, 6, 3, D3DX_DEFAULT, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t) == D3D_OK && t->GetLevelCount() == 3,
		"D3DXCreateTexture 6 x 3, D3DX_DEFAULT levels: the full chain (6x3, 3x1, 1x1)");
	t->Release();
	check(D3DXCreateTexture(dev, 8, 8, 1, 0, D3DFMT_Q8W8V8U8, D3DPOOL_MANAGED, &t) == D3D_OK, "an unsupported format gets the closest");
	D3DSURFACE_DESC sd;
	t->GetLevelDesc(0, &sd);
	check(sd.Format == D3DFMT_X8L8V8U8, "Q8W8V8U8 falls back to the bump format X8L8V8U8");
	t->Release();
	IDirect3DCubeTexture8 *cube = nullptr;
	IDirect3DVolumeTexture8 *vol = nullptr;
	check(D3DXCreateCubeTexture(dev, 16, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cube) == D3D_OK && cube->GetLevelCount() == 5,
		"D3DXCreateCubeTexture 16: 5 levels");
	check(D3DXCreateVolumeTexture(dev, 4, 4, 4, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &vol) == D3D_OK && vol->GetLevelCount() == 3,
		"D3DXCreateVolumeTexture 4 x 4 x 4: 3 levels");
	// D3DXFilterTexture: a 4 x 4 checker of two colors boxes to their mean.
	D3DXCreateTexture(dev, 4, 4, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t);
	D3DLOCKED_RECT lr;
	t->LockRect(0, &lr, nullptr, 0);
	for (int y = 0; y < 4; ++y)
		for (int x = 0; x < 4; ++x)
			static_cast<DWORD *>(lr.pBits)[y * (lr.Pitch / 4) + x] = ((x + y) & 1) ? 0xff000000 : 0xfffefcf8;
	t->UnlockRect(0);
	check(D3DXFilterTexture(t, nullptr, 0, D3DX_FILTER_BOX) == D3D_OK, "D3DXFilterTexture (box)");
	check(pixelAt(t, 1, 0, 0) == 0xff7f7e7c && pixelAt(t, 2, 0, 0) == 0xff7f7e7c,
		"each 2 x 2 average: (fe, fc, f8) / 2 rounded = (7f, 7e, 7c), then the same");
	// POINT samples the source texel under the destination's center: level 1
	// texel (x, y) is level 0's (2x + 1, 2y + 1), where x + y is even: the light color.
	check(D3DXFilterTexture(t, nullptr, 0, D3DX_FILTER_POINT) == D3D_OK && pixelAt(t, 1, 1, 0) == 0xfffefcf8
		&& pixelAt(t, 1, 0, 1) == 0xfffefcf8, "D3DX_FILTER_POINT: level 1 texel (x, y) is level 0's (2x + 1, 2y + 1)");
	check(D3DXFilterTexture(t, nullptr, 3, D3DX_FILTER_BOX) == D3DERR_INVALIDCALL && D3DXFilterTexture(t, nullptr, 0, D3DX_FILTER_NONE) == D3DERR_INVALIDCALL,
		"a source level past the chain, D3DX_FILTER_NONE: D3DERR_INVALIDCALL");
	check(D3DXFilterTexture(cube, nullptr, 0, D3DX_DEFAULT) == D3D_OK && D3DXFilterTexture(vol, nullptr, 0, D3DX_DEFAULT) == D3D_OK,
		"D3DXFilterTexture over a cube and a volume texture");
	// D3DXLoadSurfaceFromSurface: A8R8G8B8 to R5G6B5 and DXT1.
	IDirect3DSurface8 *src = nullptr, *dst = nullptr;
	t->GetSurfaceLevel(0, &src);
	IDirect3DTexture8 *t565 = nullptr, *tdxt = nullptr;
	D3DXCreateTexture(dev, 4, 4, 1, 0, D3DFMT_R5G6B5, D3DPOOL_MANAGED, &t565);
	t565->GetSurfaceLevel(0, &dst);
	check(D3DXLoadSurfaceFromSurface(dst, nullptr, nullptr, src, nullptr, nullptr, D3DX_FILTER_POINT, 0) == D3D_OK,
		"D3DXLoadSurfaceFromSurface A8R8G8B8 to R5G6B5");
	t565->LockRect(0, &lr, nullptr, D3DLOCK_READONLY);
	const WORD w0 = static_cast<const WORD *>(lr.pBits)[0], w1 = static_cast<const WORD *>(lr.pBits)[1];
	t565->UnlockRect(0);
	// (fe, fc, f8): 0xfe * 31 / 255 = 30.88 -> 31; 0xfc * 63 / 255 = 62.26 -> 62; 0xf8 * 31 / 255 = 30.15 -> 30.
	check(w0 == ((31 << 11) | (62 << 5) | 30) && w1 == 0, "(fe, fc, f8) rounds to 565 (31, 62, 30); black to 0");
	dst->Release();
	D3DXCreateTexture(dev, 4, 4, 1, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &tdxt);
	tdxt->GetSurfaceLevel(0, &dst);
	const RECT whole = { 0, 0, 4, 4 };
	check(D3DXLoadSurfaceFromSurface(dst, nullptr, &whole, src, nullptr, &whole, D3DX_FILTER_NONE, 0xff000000) == D3D_OK,
		"into DXT1 with a color key (black)");
	tdxt->LockRect(0, &lr, nullptr, D3DLOCK_READONLY);
	const BYTE *b = static_cast<const BYTE *>(lr.pBits);
	const DWORD c0 = DWORD(b[0] | (b[1] << 8)), c1 = DWORD(b[2] | (b[3] << 8));
	const DWORD idx = DWORD(b[4] | (b[5] << 8) | (b[6] << 16) | (DWORD(b[7]) << 24));
	tdxt->UnlockRect(0);
	check(c0 <= c1 && ((idx >> 2) & 3) == 3 && (idx & 3) != 3,
		"DXT1: keyed texels transparent (the three-color mode, index 3), the others opaque");
	dst->Release();
	tdxt->Release();
	src->Release();
	t565->Release();
	t->Release();
	cube->Release();
	vol->Release();
	dev->Release();
	d3d->Release();
}

// --- D3DX: image files ---------------------------------------------------------

/// Files the image tests read, in the test's working directory (ctest's: the
/// build tree), never /tmp.
std::string writeFile(const std::string &name, const std::vector<uint8_t> &bytes)
{
	std::filesystem::create_directories("d3d8_shim_files");
	const std::string path = "d3d8_shim_files/" + name;
	std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
	return path;
}

void put32(std::vector<uint8_t> &v, size_t at, uint32_t x)
{
	for (int i = 0; i < 4; ++i)
		v[at + size_t(i)] = uint8_t(x >> (8 * i));
}

/// A DDS header (128 bytes): a FourCC format, or 32-bit A8R8G8B8 masks when
/// FOURCC is 0; DATA appended.
std::vector<uint8_t> dds(uint32_t w, uint32_t h, uint32_t mips, uint32_t fourcc, const std::vector<uint8_t> &data = {})
{
	std::vector<uint8_t> f(128, 0);
	std::memcpy(f.data(), "DDS ", 4);
	put32(f, 4, 124);
	put32(f, 8, 0x1007 | (mips > 1 ? 0x20000 : 0));
	put32(f, 12, h);
	put32(f, 16, w);
	put32(f, 28, mips);
	put32(f, 76, 32);
	if (fourcc)
	{
		put32(f, 80, 0x4);
		put32(f, 84, fourcc);
	}
	else
	{
		put32(f, 80, 0x41);
		put32(f, 88, 32);
		put32(f, 92, 0xff0000);
		put32(f, 96, 0xff00);
		put32(f, 100, 0xff);
		put32(f, 104, 0xff000000u);
	}
	f.insert(f.end(), data.begin(), data.end());
	return f;
}

/// An 18-byte TGA header: TYPE 2 (true color), 10 (run-length) or 3 (gray).
std::vector<uint8_t> tga(uint8_t type, uint16_t w, uint16_t h, uint8_t bpp, uint8_t descriptor, const std::vector<uint8_t> &data = {})
{
	std::vector<uint8_t> f(18, 0);
	f[2] = type;
	f[12] = uint8_t(w);
	f[13] = uint8_t(w >> 8);
	f[14] = uint8_t(h);
	f[15] = uint8_t(h >> 8);
	f[16] = bpp;
	f[17] = descriptor;
	f.insert(f.end(), data.begin(), data.end());
	return f;
}

/// D3DXCreateTextureFromFileExA as DX8Wrapper::_Create_DX8_Texture calls it
/// (D3DX_DEFAULT size, MIPS levels, the file's format, managed, box filters),
/// with single allocations above LIMIT refused; LARGEST is the largest
/// requested.
HRESULT loadFile(IDirect3DDevice8 *dev, const std::string &path, IDirect3DTexture8 **t, size_t limit, size_t &largest,
	UINT width = D3DX_DEFAULT, UINT height = D3DX_DEFAULT, UINT mips = 0)
{
	*t = nullptr;
	alloc_inject::resetLargest();
	alloc_inject::setLimit(limit);
	const HRESULT hr = D3DXCreateTextureFromFileExA(dev, path.c_str(), width, height, mips, 0, D3DFMT_UNKNOWN, D3DPOOL_MANAGED,
		D3DX_FILTER_BOX, D3DX_FILTER_BOX, 0, nullptr, nullptr, t);
	alloc_inject::setLimit(SIZE_MAX);
	largest = alloc_inject::largest();
	return hr;
}

void testD3dxFiles()
{
	std::printf("-- D3DX: image files (sizes checked before allocation)\n");
	// Level sizes in 64 bits, checked: no 32-bit block rounding, no wrap.
	check(d3d8shim::levelBytes(D3DFMT_DXT1, 0xffffffffu, 0xffffffffu) == (uint64_t(1) << 63),
		"levelBytes: DXT1 at 2^32 - 1 square: 2^30 x 2^30 blocks of 8 bytes = 2^63 (not 0)");
	check(d3d8shim::levelBytes(D3DFMT_A8R8G8B8, 0x80000000u, 0x80000000u) == UINT64_MAX
		&& d3d8shim::levelBytes(D3DFMT_A8R8G8B8, 0x10000u, 0x10000u, 0x10000u) == (uint64_t(1) << 50),
		"levelBytes: 2^31 square A8R8G8B8 (2^64 bytes) saturates instead of wrapping to 0; 2^48 texels x 4 = 2^50");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 16, 16);
	const ULONG devRefs = refCount(dev);
	IDirect3DTexture8 *t = nullptr;
	size_t largest = 0;
	const size_t kLimit = size_t(64) << 20;
	// Files that claim more than they hold: refused before anything is
	// allocated for the claim (the largest single allocation stays small).
	const std::string dxtHuge = writeFile("dxt1_uintmax.dds", dds(0xffffffffu, 0xffffffffu, 1, MAKEFOURCC('D', 'X', 'T', '1')));
	check(loadFile(dev, dxtHuge, &t, kLimit, largest, 1, 1, 1) == D3DXERR_INVALIDDATA && !t && largest < 4096,
		"a 128-byte DXT1 .dds claiming (2^32 - 1)^2 texels, asked for 1 x 1: D3DXERR_INVALIDDATA, nothing large allocated");
	const std::string argbHuge = writeFile("argb_2e31.dds", dds(0x80000000u, 0x80000000u, 1, 0, std::vector<uint8_t>(64, 0)));
	check(loadFile(dev, argbHuge, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t && largest < 4096,
		"a 192-byte A8R8G8B8 .dds claiming 2^31 x 2^31 (its level size wrapped to 0): D3DXERR_INVALIDDATA");
	// 8192 x 16 DXT1 with all its 64 KiB: whole, but wider than the caps' 4096.
	const std::string overCaps = writeFile("dxt1_8192.dds", dds(8192, 16, 1, MAKEFOURCC('D', 'X', 'T', '1'), std::vector<uint8_t>(65536, 0)));
	check(loadFile(dev, overCaps, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t && largest < (size_t(1) << 20),
		"a whole .dds wider than the device's maximum texture size: D3DXERR_INVALIDDATA before decoding");
	const std::string tgaHuge = writeFile("huge.tga", tga(2, 65535, 65535, 32, 8));
	check(loadFile(dev, tgaHuge, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t && largest < 4096,
		"an 18-byte .tga claiming 65535 x 65535 x 32 bits: D3DXERR_INVALIDDATA, not 17 GB zero-filled first");
	const std::string rleHuge = writeFile("huge_rle.tga", tga(10, 65535, 65535, 32, 8, { 0xff, 1, 2, 3, 4 }));
	check(loadFile(dev, rleHuge, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t && largest < 4096,
		"a 23-byte run-length .tga claiming the same: D3DXERR_INVALIDDATA");
	// Within the caps (2048 x 2048 x 32: 16 MiB claimed), still checked
	// against the file's bytes before the buffer is allocated.
	const std::string tgaClaim = writeFile("claim.tga", tga(2, 2048, 2048, 32, 8));
	const std::string rleClaim = writeFile("claim_rle.tga", tga(10, 2048, 2048, 32, 8, { 0xff, 1, 2, 3, 4 }));
	check(loadFile(dev, tgaClaim, &t, kLimit, largest) == D3DXERR_INVALIDDATA && largest < 4096
		&& loadFile(dev, rleClaim, &t, kLimit, largest) == D3DXERR_INVALIDDATA && largest < 4096,
		"18- and 23-byte .tga files claiming 2048 x 2048 x 32 (within the caps): D3DXERR_INVALIDDATA, nothing allocated for the claim");
	// A FourCC no D3DFORMAT has, at or above 0x80000000 (outside the
	// enumeration's range: converting it to D3DFORMAT is what UBSan reported):
	// compared as an integer, refused.
	const std::string highFourcc = writeFile("fourcc_high.dds", dds(4, 4, 1, 0x80000001u, std::vector<uint8_t>(8, 0)));
	const std::string maxFourcc = writeFile("fourcc_max.dds", dds(4, 4, 1, 0xffffffffu, std::vector<uint8_t>(8, 0)));
	check(loadFile(dev, highFourcc, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t
		&& loadFile(dev, maxFourcc, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t,
		"a .dds whose FourCC is 0x80000001 or 0xffffffff: D3DXERR_INVALIDDATA (and no out-of-range D3DFORMAT made)");
	check(refCount(dev) == devRefs, "(no texture left behind)");
	// A .dds's own levels, at their offsets: 8 x 8 DXT1, 4 levels (4, 1, 1, 1
	// blocks), each block a different solid color (c0 = c1, indices 0).
	std::vector<uint8_t> blocks;
	const WORD colors[7] = { 0xf800, 0x07e0, 0x001f, 0xffff, 0x8410, 0xffe0, 0x07ff };
	for (WORD c : colors)
	{
		const uint8_t b[8] = { uint8_t(c), uint8_t(c >> 8), uint8_t(c), uint8_t(c >> 8), 0, 0, 0, 0 };
		blocks.insert(blocks.end(), b, b + 8);
	}
	const std::string levels = writeFile("levels.dds", dds(8, 8, 4, MAKEFOURCC('D', 'X', 'T', '1'), blocks));
	check(loadFile(dev, levels, &t, kLimit, largest) == D3D_OK && t && t->GetLevelCount() == 4, "an 8 x 8 DXT1 .dds with 4 levels loads");
	bool same = t != nullptr;
	for (UINT l = 0; same && l < 4; ++l)
	{
		D3DLOCKED_RECT lr;
		same = SUCCEEDED(t->LockRect(l, &lr, nullptr, D3DLOCK_READONLY));
		const size_t first = l == 0 ? 0 : 3 + l;	// level 0: blocks 0-3; level l: block 3 + l
		const size_t count = l == 0 ? 4 : 1;
		for (size_t b = 0; same && b < count; ++b)
		{
			const uint8_t *row = static_cast<const uint8_t *>(lr.pBits) + (b / 2) * size_t(lr.Pitch) + (b % 2) * 8;
			same = std::memcmp(row, &blocks[(first + b) * 8], 8) == 0;
		}
		t->UnlockRect(l);
	}
	check(same, "each level holds its own blocks (the file's level offsets: 32, 8, 8, 8 bytes)");
	if (t)
		t->Release();
	// A .tga's rows are bottom-up unless descriptor bit 5 says top-down.
	const std::vector<uint8_t> px = { 0x10, 0x20, 0x30, 0xff, 0x11, 0x21, 0x31, 0xff,	// file row 0
		0x40, 0x50, 0x60, 0xff, 0x41, 0x51, 0x61, 0xff };								// file row 1
	const std::string up = writeFile("bottom_up.tga", tga(2, 2, 2, 32, 8, px));
	const std::string down = writeFile("top_down.tga", tga(2, 2, 2, 32, 8 | 0x20, px));
	const HRESULT upHr = loadFile(dev, up, &t, kLimit, largest, D3DX_DEFAULT, D3DX_DEFAULT, 1);
	check(upHr == D3D_OK && pixelAt(t, 0, 0, 0) == 0xff605040
		&& pixelAt(t, 0, 1, 1) == 0xff312111, "a bottom-up .tga: the file's last row is the texture's first (B, G, R, A bytes)");
	if (t)
		t->Release();
	check(loadFile(dev, down, &t, kLimit, largest, D3DX_DEFAULT, D3DX_DEFAULT, 1) == D3D_OK && pixelAt(t, 0, 0, 0) == 0xff302010,
		"a top-down .tga (descriptor bit 5): the file's first row first");
	if (t)
		t->Release();
	// An allocation failing inside D3DX is an HRESULT, never an exception
	// leaving the function (and nothing it created is left behind).
	IDirect3DTexture8 *big = nullptr;
	D3DXCreateTexture(dev, 64, 64, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &big);
	alloc_inject::setLimit(1024);
	const HRESULT filterHr = D3DXFilterTexture(big, nullptr, 0, D3DX_FILTER_BOX);
	alloc_inject::setLimit(SIZE_MAX);
	D3DLOCKED_RECT unlocked;
	check(filterHr == E_OUTOFMEMORY && big->LockRect(0, &unlocked, nullptr, 0) == D3D_OK && big->UnlockRect(0) == D3D_OK,
		"D3DXFilterTexture when an allocation fails: E_OUTOFMEMORY, no level left locked");
	big->Release();
	const std::string small = writeFile("small.dds", dds(4, 4, 1, MAKEFOURCC('D', 'X', 'T', '1'), std::vector<uint8_t>(8, 0)));
	check(loadFile(dev, small, &t, 2048, largest, 64, 64, 0) == E_OUTOFMEMORY && !t && refCount(dev) == devRefs,
		"D3DXCreateTextureFromFileExA when an allocation fails: E_OUTOFMEMORY, its texture released");
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
}

// --- The batch 34 review's surviving mutants ---------------------------------------
//
// Fable 5.2's 70 independent mutants of batch 34 (Tests/Native/tools/
// d3d8_shim_mutants.py lists them): each check below kills one or more that
// every other check let through (the mutant named in the check's comment).

/// A software device with CAPS (the adapter's size within them).
d3d8shim::Config capsConfig(const rb::Caps &caps)
{
	d3d8shim::Config cfg;
	cfg.adapterWidth = cfg.adapterHeight = 32;
	cfg.factory = [caps](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
		std::unique_ptr<rb::SoftwareDevice> d = rb::createSoftwareDevice(params.backBufferWidth, params.backBufferHeight, &caps);
		if (d && params.backBufferFormat != rb::FMT_A8R8G8B8 && !d->reset(params))
			return nullptr;
		return std::unique_ptr<rb::Device>(std::move(d));
	};
	return cfg;
}

void testMutationSurvivors()
{
	std::printf("-- the batch 34 review's surviving mutants\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 32, 32);
	D3DPRESENT_PARAMETERS same = windowed(32, 32);
	{
		// n01: a Release past 0 answers 0 and changes nothing (a bound
		// texture the application released stays alive until unbound).
		IDirect3DTexture8 *t = nullptr;
		dev->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t);
		Tracker tr;
		t->SetPrivateData(kTrackerGuid, &tr, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
		tr.Release();
		dev->SetTexture(0, t);
		check(t->Release() == 0 && t->Release() == 0 && tr.destroyed == 0,
			"a bound texture released to 0, then once more: 0 again, still alive (bound)");
		IDirect3DBaseTexture8 *got = nullptr;
		check(dev->GetTexture(0, &got) == D3D_OK && got == t && got->Release() == 0 && dev->SetTexture(0, nullptr) == D3D_OK
			&& tr.destroyed == 1, "GetTexture regains it at 1 (not past a wrapped count); unbound, it goes once");
	}
	{
		// n03: a bound-only default-pool texture regained through GetTexture
		// is the application's again: Reset refuses while it is held.
		IDirect3DTexture8 *t = nullptr;
		dev->CreateTexture(4, 4, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t);
		dev->SetTexture(0, t);
		t->Release();
		IDirect3DBaseTexture8 *got = nullptr;
		dev->GetTexture(0, &got);
		check(got == t && dev->Reset(&same) == D3DERR_DEVICELOST,
			"a default-pool texture only bound, regained through GetTexture: Reset D3DERR_DEVICELOST while it is held");
		check(got && got->Release() == 0 && dev->Reset(&same) == D3D_OK, "released again: Reset succeeds");
	}
	{
		// n05, p02: a texture level bound as the render target keeps its
		// texture alive after the application's last Release; Reset and
		// the device's destruction unbind it, and it goes then.
		IDirect3DTexture8 *t = nullptr;
		IDirect3DSurface8 *level = nullptr, *ds = nullptr;
		dev->CreateTexture(32, 32, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t);
		t->GetSurfaceLevel(0, &level);
		dev->GetDepthStencilSurface(&ds);
		Tracker tr;
		t->SetPrivateData(kTrackerGuid, &tr, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
		tr.Release();
		check(dev->SetRenderTarget(level, ds) == D3D_OK && level->Release() == 1 && t->Release() == 0 && tr.destroyed == 0,
			"a render target texture's level bound, the application's references released: the texture lives (bound)");
		ds->Release();
		check(dev->Reset(&same) == D3D_OK && tr.destroyed == 1, "Reset unbinds it: the texture goes");
		IDirect3DDevice8 *other = createDevice(d3d, 32, 32);
		Tracker tr2;
		other->CreateTexture(32, 32, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t);
		t->GetSurfaceLevel(0, &level);
		t->SetPrivateData(kTrackerGuid, &tr2, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
		tr2.Release();
		other->SetRenderTarget(level, nullptr);
		level->Release();
		t->Release();
		check(tr2.destroyed == 0 && other->Release() == 0 && tr2.destroyed == 1,
			"bound likewise on a device released by the application: the device's destruction unbinds it, it goes");
	}
	{
		// n06: SetRenderTarget replacing an explicit depth surface the
		// application released unbinds it: it goes then (not leaked).
		IDirect3DSurface8 *ds = nullptr, *autoDs = nullptr, *bb = nullptr;
		dev->CreateDepthStencilSurface(32, 32, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, &ds);
		dev->GetDepthStencilSurface(&autoDs);
		dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb);
		Tracker tr;
		ds->SetPrivateData(kTrackerGuid, &tr, sizeof(IUnknown *), D3DSPD_IUNKNOWN);
		tr.Release();
		check(dev->SetRenderTarget(bb, ds) == D3D_OK && ds->Release() == 0 && tr.destroyed == 0
			&& dev->SetRenderTarget(bb, autoDs) == D3D_OK && tr.destroyed == 1,
			"an explicit depth surface bound and released, then replaced: unbound, it goes");
		bb->Release();
		autoDs->Release();
		// p10: a depth surface smaller than the render target is refused.
		IDirect3DSurface8 *small = nullptr;
		dev->CreateDepthStencilSurface(16, 16, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, &small);
		dev->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb);
		check(dev->SetRenderTarget(bb, small) == D3DERR_INVALIDCALL,
			"SetRenderTarget: a 16 x 16 depth surface with the 32 x 32 back buffer: D3DERR_INVALIDCALL");
		bb->Release();
		small->Release();
	}
	{
		// n07: the back buffer locked (lockable), its reference released:
		// Reset refuses while the lock lasts (its pointer is still usable).
		IDirect3DDevice8 *lockable = nullptr;
		D3DPRESENT_PARAMETERS p = windowed(32, 32);
		p.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
		d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &lockable);
		IDirect3DSurface8 *bb = nullptr;
		D3DLOCKED_RECT lr = {};
		lockable->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb);
		D3DPRESENT_PARAMETERS r = p;
		check(bb->LockRect(&lr, nullptr, 0) == D3D_OK && bb->Release() == 0 && lockable->Reset(&r) == D3DERR_DEVICELOST,
			"the back buffer locked and not referenced: Reset D3DERR_DEVICELOST");
		r = p;
		check(bb->UnlockRect() == D3D_OK && lockable->Reset(&r) == D3D_OK, "unlocked: Reset succeeds");
		lockable->Release();
	}
	{
		// n12, n35: GetStreamSource of stream 1 is stream 1's (null, stride
		// 0), not stream 0's; stream 0 unbound keeps its stride (Wine's
		// test_set_stream_source) until Reset clears every stride.
		IDirect3DVertexBuffer8 *vb = nullptr, *got = reinterpret_cast<IDirect3DVertexBuffer8 *>(1);
		dev->CreateVertexBuffer(64, 0, D3DFVF_XYZ, D3DPOOL_MANAGED, &vb);
		UINT stride = 99;
		check(dev->SetStreamSource(0, vb, 12) == D3D_OK && dev->GetStreamSource(1, &got, &stride) == D3D_OK && got == nullptr
			&& stride == 0, "GetStreamSource(1) with a buffer on stream 0: null and stride 0, not stream 0's buffer");
		dev->SetStreamSource(0, nullptr, 0);
		vb->Release();
		check(dev->GetStreamSource(0, &got, &stride) == D3D_OK && got == nullptr && stride == 12 && dev->Reset(&same) == D3D_OK
			&& dev->GetStreamSource(0, &got, &stride) == D3D_OK && got == nullptr && stride == 0,
			"stream 0 unbound keeps its stride 12; after Reset, 0");
	}
	{
		// n33: Reset forgets that D3DRS_POINTSIZE_MAX was set: the caps'
		// MaxPointSize again (1.0 for the software device), not the backend's 64.
		const float eight = 8.0f;
		DWORD v = 0;
		dev->SetRenderState(D3DRS_POINTSIZE_MAX, bitsOf(eight));
		check(dev->Reset(&same) == D3D_OK && dev->GetRenderState(D3DRS_POINTSIZE_MAX, &v) == D3D_OK && v == bitsOf(1.0f),
			"D3DRS_POINTSIZE_MAX set, then Reset: the caps' MaxPointSize again");
	}
	{
		// n23: a volume level's Size counts its depth.
		IDirect3DVolumeTexture8 *vt = nullptr;
		D3DVOLUME_DESC vd = {};
		check(dev->CreateVolumeTexture(8, 8, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &vt) == D3D_OK
			&& vt->GetLevelDesc(0, &vd) == D3D_OK && vd.Size == 8 * 8 * 4 * 4, "an 8 x 8 x 4 A8R8G8B8 volume: Size 1024 bytes");
		vt->Release();
		// n50: levelBytes saturates when the depth makes it overflow.
		check(d3d8shim::levelBytes(D3DFMT_A8R8G8B8, 1u << 20, 1u << 20, 1u << 30) == UINT64_MAX,
			"levelBytes: 2^20 x 2^20 x 2^30 x 4 bytes (2^72) saturates (not 0)");
	}
	{
		// p09: SetLOD clamps to the last level.
		IDirect3DTexture8 *t = nullptr;
		dev->CreateTexture(8, 8, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t);
		check(t->SetLOD(100) == 0 && t->GetLOD() == 3, "SetLOD(100) on a 4-level managed texture: GetLOD 3");
		// p11: GetPrivateData of a known tag with a null size pointer.
		DWORD data = 7;
		check(t->SetPrivateData(kTrackerGuid, &data, sizeof(data), 0) == D3D_OK
			&& t->GetPrivateData(kTrackerGuid, &data, nullptr) == D3DERR_INVALIDCALL,
			"GetPrivateData of a known tag with a null size: D3DERR_INVALIDCALL");
		t->Release();
		// p16: UpdateTexture from a source with fewer levels than the
		// destination is refused.
		IDirect3DTexture8 *src = nullptr, *dst = nullptr;
		dev->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &src);
		dev->CreateTexture(8, 8, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &dst);
		check(dev->UpdateTexture(src, dst) == D3DERR_INVALIDCALL, "UpdateTexture: a 1-level source, a 4-level destination");
		src->Release();
		dst->Release();
	}
	{
		// n18, n19: another device's source in UpdateTexture and CopyRects,
		// made where this device has a resource under the same handle number
		// (both devices create the same objects in the same order): only the
		// device check can refuse it.
		IDirect3DDevice8 *a = createDevice(d3d, 32, 32), *b = createDevice(d3d, 32, 32);
		IDirect3DTexture8 *srcA = nullptr, *srcB = nullptr, *dstB = nullptr;
		IDirect3DSurface8 *imgA = nullptr, *imgB = nullptr, *imgB2 = nullptr;
		a->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &srcA);
		b->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &srcB);
		a->CreateImageSurface(8, 8, D3DFMT_A8R8G8B8, &imgA);
		b->CreateImageSurface(8, 8, D3DFMT_A8R8G8B8, &imgB);
		b->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &dstB);
		b->CreateImageSurface(8, 8, D3DFMT_A8R8G8B8, &imgB2);
		check(b->UpdateTexture(srcB, dstB) == D3D_OK && b->UpdateTexture(srcA, dstB) == D3DERR_INVALIDCALL,
			"UpdateTexture with another device's source (its handle number one of this device's): D3DERR_INVALIDCALL");
		check(b->CopyRects(imgB, nullptr, 0, imgB2, nullptr) == D3D_OK && b->CopyRects(imgA, nullptr, 0, imgB2, nullptr) == D3DERR_INVALIDCALL,
			"CopyRects with another device's source surface likewise: D3DERR_INVALIDCALL");
		for (IUnknown *u : std::initializer_list<IUnknown *>{ srcA, srcB, dstB, imgA, imgB, imgB2 })
			u->Release();
		check(a->Release() == 0 && b->Release() == 0, "(released)");
	}
	check(dev->Release() == 0 && d3d->Release() == 0, "released");

	// p06: a cube map's edge lies within both of the caps' limits (D3DX's
	// requirements on caps whose limits differ: the smaller, and the chain
	// of that edge).
	rb::Caps caps = rb::softwareDefaultCaps();
	caps.maxTextureWidth = 64;
	caps.maxTextureHeight = 256;
	d3d8shim::setConfig(capsConfig(caps));
	d3d = Direct3DCreate8(D3D_SDK_VERSION);
	dev = d3d ? createDevice(d3d, 32, 32) : nullptr;
	IDirect3DCubeTexture8 *cube = nullptr;
	D3DSURFACE_DESC cd = {};
	check(dev && D3DXCreateCubeTexture(dev, 256, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cube) == D3D_OK && cube
		&& cube->GetLevelDesc(0, &cd) == D3D_OK && cd.Width == 64 && cd.Height == 64 && cube->GetLevelCount() == 7,
		"D3DXCreateCubeTexture(256) with caps of 64 x 256: a 64 edge, its 7 levels");
	if (cube)
		cube->Release();
	if (dev)
		dev->Release();
	if (d3d)
		d3d->Release();
	defaultConfig();
}

void testHostileFiles()
{
	std::printf("-- D3DX: hostile files the review confirmed (overruns) and the caps' height\n");
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 16, 16);
	IDirect3DTexture8 *t = nullptr;
	size_t largest = 0;
	const size_t kLimit = size_t(64) << 20;
	// n27: a run-length packet whose pixels overrun the image (a repeat
	// packet of 8 pixels, a raw one of 8, into a 2 x 2 image): refused (the
	// review wrote the packet past the buffer without the bound).
	const std::string rleRepeat = writeFile("rle_overrun_repeat.tga", tga(10, 2, 2, 32, 8, { 0x87, 1, 2, 3, 4 }));
	std::vector<uint8_t> raw = { 0x07 };
	raw.resize(1 + 8 * 4, 0x55);
	const std::string rleRaw = writeFile("rle_overrun_raw.tga", tga(10, 2, 2, 32, 8, raw));
	check(loadFile(dev, rleRepeat, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t
		&& loadFile(dev, rleRaw, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t,
		"a run-length .tga whose packet holds more pixels than the image (repeat and raw): D3DXERR_INVALIDDATA");
	// p13: a .dds claiming more levels than it holds: the levels it holds
	// (each its own blocks), the rest filtered from them, nothing read past
	// the file (the review read past its buffer without the bound).
	std::vector<uint8_t> blocks;
	const WORD colors[5] = { 0xf800, 0xf800, 0xf800, 0xf800, 0x07e0 };	// level 0: red, level 1: green
	for (WORD c : colors)
	{
		const uint8_t b[8] = { uint8_t(c), uint8_t(c >> 8), uint8_t(c), uint8_t(c >> 8), 0, 0, 0, 0 };
		blocks.insert(blocks.end(), b, b + 8);
	}
	const std::string shortChain = writeFile("short_chain.dds", dds(8, 8, 4, MAKEFOURCC('D', 'X', 'T', '1'), blocks));
	bool levelsOk = loadFile(dev, shortChain, &t, kLimit, largest) == D3D_OK && t && t->GetLevelCount() == 4;
	for (UINT l = 1; levelsOk && l < 4; ++l)
	{
		D3DLOCKED_RECT lr;
		levelsOk = SUCCEEDED(t->LockRect(l, &lr, nullptr, D3DLOCK_READONLY));
		// Level 1 is the file's green block; 2 and 3 are filtered from it: green.
		levelsOk = levelsOk && std::memcmp(lr.pBits, &blocks[32], 4) == 0;
		t->UnlockRect(l);
	}
	check(levelsOk, "an 8 x 8 DXT1 .dds claiming 4 levels holding 2: levels 0-1 the file's, 2-3 filtered from level 1");
	if (t)
		t->Release();
	// n24, n25: images taller than the caps' maximum (4096), whole and
	// narrow (the width within the caps): refused before decoding.
	const std::string tallTga = writeFile("tall.tga", tga(2, 1, 8192, 32, 8, std::vector<uint8_t>(8192 * 4, 0x7f)));
	const std::string tallDds = writeFile("tall.dds", dds(4, 8192, 1, MAKEFOURCC('D', 'X', 'T', '1'), std::vector<uint8_t>(2048 * 8, 0)));
	check(loadFile(dev, tallTga, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t
		&& loadFile(dev, tallDds, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t,
		"a whole 1 x 8192 .tga and a whole 4 x 8192 .dds (taller than the caps): D3DXERR_INVALIDDATA");
	// p14: a .tga's image id (ID length bytes after the header) is skipped.
	std::vector<uint8_t> withId = tga(2, 1, 1, 32, 8 | 0x20, { 'i', 'd', '!', 0x10, 0x20, 0x30, 0xff });
	withId[0] = 3;
	const std::string idTga = writeFile("with_id.tga", withId);
	check(loadFile(dev, idTga, &t, kLimit, largest, D3DX_DEFAULT, D3DX_DEFAULT, 1) == D3D_OK && pixelAt(t, 0, 0, 0) == 0xff302010,
		"a .tga with a 3-byte image id: the pixel after it (B, G, R, A 0x10, 0x20, 0x30, 0xff)");
	if (t)
		t->Release();
	// n26: a file over 512 MiB (sparse: a valid 2 x 2 .tga, then zeros) is
	// refused by its size, before anything is read.
	const std::string big = writeFile("over_512mib.tga", tga(2, 2, 2, 32, 8, std::vector<uint8_t>(16, 0x40)));
	std::filesystem::resize_file(big, (uint64_t(512) << 20) + 1);
	check(loadFile(dev, big, &t, kLimit, largest) == D3DXERR_INVALIDDATA && !t && largest < (size_t(1) << 20),
		"a valid .tga padded past 512 MiB: D3DXERR_INVALIDDATA by its size, nothing read for it");
	std::filesystem::remove(big);
	check(dev->Release() == 0 && d3d->Release() == 0, "released");
}

// --- The assembler's operand rules, table-driven; and its fuzz -------------------
//
// The D3D8 pixel shader reference's source rules per instruction, operand and
// version (D3DXAssemble.cpp's header lists them), empty write masks, ps.1.4's
// texld / texcrd selectors, c[n]. Expected tokens worked out by hand from
// d3d8types.h: a source is 0x80000000 | type << 28 | modifier << 24 |
// swizzle << 16 | number (t: type 3, r: 0, c: 2, v: 1); .xyz is swizzle 0xa4
// (x y z z), .xyw 0xf4 (x y w w); _dz is modifier 9, _dw 10.

struct AsmCase
{
	const char *src;
	bool accepted;
	std::vector<DWORD> tokens;	// when accepted and non-empty: the exact tokens
	const char *what;
};

const std::vector<AsmCase> &asmCases()
{
	static const std::vector<AsmCase> cases = {
		// Refused: sources of the wrong class for the instruction (the review's).
		{ "ps.1.4\ntexld r0, c0\n", false, {}, "ps.1.4 texld of a constant" },
		{ "ps.1.4\ntexld r0, v0\n", false, {}, "ps.1.4 texld of a color register" },
		{ "ps.1.4\ntexcrd r0.rgb, c1\n", false, {}, "ps.1.4 texcrd of a constant" },
		{ "ps.1.4\ntexcrd r0.rgb, r1\n", false, {}, "ps.1.4 texcrd of a temporary (t registers only)" },
		{ "ps.1.4\nmov r0, t0\n", false, {}, "ps.1.4 arithmetic reading a t register" },
		{ "ps.1.1\ntex t0\ntexbem t1, c0\n", false, {}, "ps.1.1 texbem of a constant" },
		{ "ps.1.1\ntex t1\ntexbem t0, t1\n", false, {}, "ps.1.1 texbem t0, t1 (the source numbered above the destination)" },
		{ "ps.1.1\ntexm3x2pad t1, v0\n", false, {}, "ps.1.1 texm3x2pad of a color register" },
		{ "ps.1.1\ntex t0\ntexreg2ar t1, r0\n", false, {}, "ps.1.1 texreg2ar of a temporary" },
		{ "ps.1.1\ntex t0\ntexbem t1, -t0\n", false, {}, "ps.1.1 texbem of a negated source (no modifier but _bx2)" },
		{ "ps.1.1\ntex t0\ntexbem t1, t0.a\n", false, {}, "ps.1.1 texbem of a swizzled source" },
		{ "ps.1.1\ntex t0\ntexm3x3pad t1, t0\ntexm3x3pad t2, t0\ntexm3x3spec t3, t0, t1\n", false, {},
			"ps.1.1 texm3x3spec whose eye-ray vector is not a constant" },
		// Refused: empty write masks.
		{ "ps.1.1\nmov r0., r1\n", false, {}, "an empty write mask (mov r0., r1)" },
		{ "vs.1.1\nmov r0., v0\n", false, {}, "an empty write mask in a vertex shader" },
		{ "ps.1.1\ndef c0., 1, 1, 1, 1\n", false, {}, "def with an empty write mask" },
		// Refused: write masks out of order or repeated (p12).
		{ "vs.1.1\nmov r0.yx, v0\n", false, {}, "a write mask out of order (.yx)" },
		{ "vs.1.1\nmov r0.xxy, v0\n", false, {}, "a write mask repeating a component (.xxy)" },
		// Refused: _dz / _dw before ps.1.4 (n46), and where ps.1.4 has none.
		{ "ps.1.1\ntex t0\nmov r0, t0_dz\n", false, {}, "_dz before ps.1.4" },
		{ "ps.1.3\ntex t0\nmov r0, t0_dw\n", false, {}, "_dw before ps.1.4" },
		{ "ps.1.4\nmov r0, r1_dz\n", false, {}, "ps.1.4 _dz on an arithmetic source" },
		{ "ps.1.4\ntexld r0, t0_dz.xyw\n", false, {}, "ps.1.4 _dz with .xyw" },
		{ "ps.1.4\ntexld r0, t0_dw.xyz\n", false, {}, "ps.1.4 _dw with .xyz" },
		{ "ps.1.4\ntexcrd r0.rgb, t0_bx2\n", false, {}, "ps.1.4 texcrd with _bx2 (no modifier but _dz / _dw)" },
		// Refused: selectors.
		{ "ps.1.4\ntexld r0, t0.xyy\n", false, {}, "ps.1.4 texld with .xyy (selectors .xyz and .xyw)" },
		{ "ps.1.4\ntexld r0, t0.xw\n", false, {}, "a two-component swizzle" },
		{ "ps.1.4\nmov r0, r1.xyz\n", false, {}, "ps.1.4 a selector on an arithmetic source" },
		{ "ps.1.1\ntex t0\nmov r0, t0.xyz\n", false, {}, "a three-component swizzle before ps.1.4" },
		{ "ps.1.4\ntexld r0, t0\nphase\ntexld r1, r0.xyw\n", false, {}, "ps.1.4 texld of an r register with .xyw" },
		// Refused: what ps.1.4 allows in phase 2 only, used in phase 1.
		{ "ps.1.4\ntexld r1, t0\ntexld r0, r1\nphase\nmov r0, r0\n", false, {}, "ps.1.4 texld of an r register in phase 1" },
		{ "ps.1.4\nmov r0, v0\nphase\ntexld r1, t0\n", false, {}, "ps.1.4 a color register in phase 1" },
		{ "ps.1.4\nphase\nphase\n", false, {}, "phase twice" },
		{ "vs.1.1\nmov r0, c[a0.x+8]\n", false, {}, "relative addressing (c[a0.x + 8])" },
		// Accepted, with their tokens.
		{ "ps.1.4\ntexld r0, t0.xyz\n", true, { 0xffff0104, D3DSIO_TEX, 0x800f0000, 0xb0a40000, 0x0000ffff },
			"ps.1.4 texld r0, t0.xyz (selector .xyz: swizzle 0xa4)" },
		{ "ps.1.4\ntexcrd r0.rgb, t0_dw.xyw\n", true, { 0xffff0104, D3DSIO_TEXCOORD, 0x80070000, 0xbaf40000, 0x0000ffff },
			"ps.1.4 texcrd r0.rgb, t0_dw.xyw (_dw 10, selector .xyw: swizzle 0xf4)" },
		{ "ps.1.4\ntexld r2, t1.xyw_da\n", true, { 0xffff0104, D3DSIO_TEX, 0x800f0002, 0xbaf40001, 0x0000ffff },
			"ps.1.4 texld r2, t1.xyw_da (the modifier after the selector; _da is _dw)" },
		{ "ps.1.4\ntexld r0, t0_dz\n", true, { 0xffff0104, D3DSIO_TEX, 0x800f0000, 0xb9e40000, 0x0000ffff },
			"ps.1.4 texld r0, t0_dz (_dz 9)" },
		{ "ps.1.4\ntexcrd r1.rgb, t1\ntexld r0, t0\nphase\ntexld r2, r1.xyz\nmul r0, r0, v0\n", true,
			{ 0xffff0104, D3DSIO_TEXCOORD, 0x80070001, 0xb0e40001, D3DSIO_TEX, 0x800f0000, 0xb0e40000, D3DSIO_PHASE,
				D3DSIO_TEX, 0x800f0002, 0x80a40001, D3DSIO_MUL, 0x800f0000, 0x80e40000, 0x90e40000, 0x0000ffff },
			"ps.1.4 phase 2: texld of an r register (.xyz), a color register" },
		{ "ps.1.4\ntexld r0, t0\nmul r0, r0, v0\n", true, {}, "ps.1.4 without phase: all phase 2 (a color register)" },
		{ "ps.1.1\ntex t0\ntexbem t1, t0\n", true, { 0xffff0101, D3DSIO_TEX, 0xb00f0000, D3DSIO_TEXBEM, 0xb00f0001, 0xb0e40000, 0x0000ffff },
			"ps.1.1 texbem t1, t0" },
		{ "ps.1.1\ntex t0\ntexm3x2pad t1, t0_bx2\ntexm3x2tex t2, t0_bx2\n", true,
			{ 0xffff0101, D3DSIO_TEX, 0xb00f0000, D3DSIO_TEXM3x2PAD, 0xb00f0001, 0xb4e40000, D3DSIO_TEXM3x2TEX, 0xb00f0002, 0xb4e40000,
				0x0000ffff },
			"ps.1.1 texm3x2pad / texm3x2tex of t0_bx2" },
		{ "ps.1.1\ntex t0\ntexm3x3pad t1, t0\ntexm3x3pad t2, t0\ntexm3x3spec t3, t0, c0\n", true, {},
			"ps.1.1 texm3x3spec t3, t0, c0" },
		{ "vs.1.1\ndp4 oPos.x, v0, c[4]\n", true, { 0xfffe0101, D3DSIO_DP4, 0xc0010000, 0x90e40000, 0xa0e40004, 0x0000ffff },
			"vs.1.1 c[4] is c4" },
		{ "vs.1.1\nmad oT1.xy, r1.xy, c6.xy, c6.zw\n", true,
			{ 0xfffe0101, D3DSIO_MAD, 0xe0030001, 0x80540001, 0xa0540006, 0xa0fe0006, 0x0000ffff },
			"vs.1.1 two-component swizzles replicate their last (.xy 0x54, .zw 0xfe: the retail wave.vso's encoding)" },
	};
	return cases;
}

std::vector<DWORD> assembled(const char *src, size_t len, HRESULT &hr)
{
	ID3DXBuffer *b = nullptr, *e = nullptr;
	hr = D3DXAssembleShader(src, UINT(len), 0, nullptr, &b, &e);
	std::vector<DWORD> out;
	if (b)
	{
		const DWORD *t = static_cast<const DWORD *>(b->GetBufferPointer());
		out.assign(t, t + b->GetBufferSize() / 4);
		b->Release();
	}
	if (e)
		e->Release();
	return out;
}

void testAssemblerOperands()
{
	for (const AsmCase &c : asmCases())
	{
		HRESULT hr = D3D_OK;
		const std::vector<DWORD> tok = assembled(c.src, std::strlen(c.src), hr);
		const bool ok = c.accepted ? (hr == D3D_OK && (c.tokens.empty() || tok == c.tokens)) : (hr == D3DXERR_INVALIDDATA && tok.empty());
		const std::string what = std::string(c.accepted ? "assembles: " : "refused: ") + c.what;
		check(ok, what.c_str());
	}
}

/// The assembler fuzz: every table source, the engine's run-time shaders and
/// their mutations (characters replaced, inserted and deleted from the
/// assembly alphabet; a fixed seed): never a crash or a sanitizer report; the
/// answer D3D_OK or D3DXERR_INVALIDDATA; an accepted shader's tokens pass
/// the shim's own parse (CreatePixelShader / CreateVertexShader).
void testAssemblerFuzz(const std::vector<std::string> &engineShaders)
{
	std::printf("-- D3DXAssembleShader fuzz\n");
	std::vector<std::string> seeds = engineShaders;
	for (const AsmCase &c : asmCases())
		seeds.push_back(c.src);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 16, 16);
	const DWORD decl[] = { D3DVSD_STREAM(0), D3DVSD_REG(0, D3DVSDT_FLOAT4), D3DVSD_END() };
	const char alphabet[] = "rtvc0123456789._,-+xyzwrgba \n;dszbx2[]";
	uint32_t seed = 0x2545f491u;
	auto next = [&seed]() {
		seed ^= seed << 13;
		seed ^= seed >> 17;
		seed ^= seed << 5;
		return seed;
	};
	size_t runs = 0, accepted = 0, badAnswers = 0, badTokens = 0;
	for (const std::string &base : seeds)
		for (int m = 0; m < 300; ++m)
		{
			std::string text = base;
			const int edits = 1 + int(next() % 4);
			for (int e = 0; e < edits && !text.empty(); ++e)
			{
				const size_t at = next() % text.size();
				const char c = alphabet[next() % (sizeof(alphabet) - 1)];
				switch (next() % 3)
				{
				case 0: text[at] = c; break;
				case 1: text.insert(text.begin() + std::ptrdiff_t(at), c); break;
				default: text.erase(at, 1); break;
				}
			}
			HRESULT hr = D3D_OK;
			const std::vector<DWORD> tok = assembled(text.data(), text.size(), hr);
			++runs;
			if (hr != D3D_OK && hr != D3DXERR_INVALIDDATA && hr != D3DERR_INVALIDCALL)
				++badAnswers;
			if (hr != D3D_OK)
				continue;
			++accepted;
			DWORD h = 0;
			const bool pixel = !tok.empty() && (tok[0] >> 16) == 0xffff;
			const HRESULT created = pixel ? dev->CreatePixelShader(tok.data(), &h) : dev->CreateVertexShader(decl, tok.data(), &h, 0);
			if (FAILED(created))
				++badTokens;
			else if (pixel)
				dev->DeletePixelShader(h);
			else
				dev->DeleteVertexShader(h);
		}
	std::printf("     %zu sources (%zu seeds), %zu assembled\n", runs, seeds.size(), accepted);
	check(badAnswers == 0, "every mutated source: D3D_OK or D3DXERR_INVALIDDATA");
	check(badTokens == 0, "every source assembled passes the shim's token parse (CreatePixelShader / CreateVertexShader)");
	check(accepted > 0 && accepted < runs, "(the fuzz both assembles and refuses)");
	dev->Release();
	d3d->Release();
}

/// The engine's four run-time pixel shaders (W3DWater.cpp, W3DProfilerFrameCapture.cpp).
void testAssembler()
{
	std::printf("-- D3DXAssembleShader\n");
	const char *trapezoid =
		"ps.1.1\n \
			tex t0 ;get water texture\n\
			tex t1 ;get white highlights on black background\n\
			tex t2 ;get white highlights with more tiling\n\
			tex t3	; get black shroud \n\
			mul r0,v0,t0 ; blend vertex color and alpha into base texture. \n\
			mad r0.rgb, t1, t2, r0	; blend sparkles and noise \n\
			mul r0.rgb, r0, t3 ; blend in black shroud \n\
			;\n";
	ID3DXBuffer *out = nullptr, *errors = nullptr;
	check(D3DXAssembleShader(trapezoid, UINT(std::strlen(trapezoid)), 0, nullptr, &out, &errors) == D3D_OK && out && !errors,
		"W3DWater's trapezoid water shader assembles");
	// Worked out by hand from d3d8types.h's encoding.
	const DWORD expected[] = {
		0xffff0101,								// ps.1.1
		D3DSIO_TEX, 0xb00f0000,					// tex t0
		D3DSIO_TEX, 0xb00f0001,
		D3DSIO_TEX, 0xb00f0002,
		D3DSIO_TEX, 0xb00f0003,
		D3DSIO_MUL, 0x800f0000, 0x90e40000, 0xb0e40000,			// mul r0, v0, t0
		D3DSIO_MAD, 0x80070000, 0xb0e40001, 0xb0e40002, 0x80e40000,	// mad r0.rgb, t1, t2, r0
		D3DSIO_MUL, 0x80070000, 0x80e40000, 0xb0e40003,			// mul r0.rgb, r0, t3
		0x0000ffff };
	check(out && out->GetBufferSize() == sizeof(expected) && std::memcmp(out->GetBufferPointer(), expected, sizeof(expected)) == 0,
		"its tokens: the version, 4 tex, mul, mad and mul with .rgb write masks, END");
	if (out)
		out->Release();
	const char *river =
		"ps.1.1\n \
			tex t0 \n\
			tex t1	\n\
			tex t2	\n\
			tex t3\n\
			mul r0.rgb, v0, t0 ; blend vertex color into t0. \n\
			mov r0.a, t0 ; keep vertex alpha from fading the base water. \n\
			mul r1, t1, t2 ; mul\n\
			add r1.rgb, r1, t3\n\
			mul r1.rgb, r1, v0.a\n\
			+mul r0.a, r0, t3\n\
			add r0.rgb, r0, r1\n";
	check(D3DXAssembleShader(river, UINT(std::strlen(river)), 0, nullptr, &out, nullptr) == D3D_OK && out, "the river shader assembles");
	if (out)
	{
		const DWORD *tok = static_cast<const DWORD *>(out->GetBufferPointer());
		const size_t n = out->GetBufferSize() / 4;
		// mul r1.rgb, r1, v0.a: the replicated alpha swizzle; +mul: co-issued.
		bool replicate = false, coissue = false;
		for (size_t i = 0; i + 3 < n; ++i)
		{
			replicate = replicate || (tok[i] == D3DSIO_MUL && tok[i + 1] == 0x80070001 && tok[i + 3] == 0x90ff0000);
			coissue = coissue || tok[i] == (D3DSIO_MUL | D3DSI_COISSUE);
		}
		// 1 version + 4 tex (2 tokens) + 7 arithmetic (4 tokens; mov 3) + END:
		// 1 + 8 + 4 + 3 + 4 * 5 + 1 = 37.
		std::printf("     river shader: %zu tokens\n", n);
		check(n == 37 && replicate && coissue && tok[n - 1] == 0xffff, "37 tokens; v0.a replicated (swizzle 0xff); +mul co-issued");
		out->Release();
	}
	const char *bump =
		"ps.1.1\n \
			tex t0 \n\
			tex t1	\n\
			texbem t2, t1 ; use t1 as env map adjustment on t2.\n\
			mul r0,v0,t0 ; blend vertex color into t0. \n\
			mul r1.rgb,t2,c0 ; reduce t2 (environment mapped reflection) by constant\n\
			add r0.rgb, r0, r1";
	check(D3DXAssembleShader(bump, UINT(std::strlen(bump)), 0, nullptr, &out, nullptr) == D3D_OK && out
		&& static_cast<const DWORD *>(out->GetBufferPointer())[5] == D3DSIO_TEXBEM
		&& static_cast<const DWORD *>(out->GetBufferPointer())[6] == 0xb00f0002
		&& static_cast<const DWORD *>(out->GetBufferPointer())[7] == 0xb0e40001,
		"the bump-mapped water shader: texbem t2, t1");
	if (out)
		out->Release();
	const char *swizzle =
		"ps.1.4\n"
		"texld r0, t0\n"
		"mov r1.a, r0.r\n"
		"mov r2.a, r0.g\n"
		"mov r3.a, r0.b\n"
		"mul r0.rgb, r3.a, c0\n"
		"mad r0.rgb, r2.a, c1, r0\n"
		"mad r0.rgb, r1.a, c2, r0\n";
	check(D3DXAssembleShader(swizzle, UINT(std::strlen(swizzle)), 0, nullptr, &out, nullptr) == D3D_OK && out
		&& static_cast<const DWORD *>(out->GetBufferPointer())[0] == 0xffff0104
		&& static_cast<const DWORD *>(out->GetBufferPointer())[1] == D3DSIO_TEX
		&& static_cast<const DWORD *>(out->GetBufferPointer())[2] == 0x800f0000
		&& static_cast<const DWORD *>(out->GetBufferPointer())[3] == 0xb0e40000
		&& static_cast<const DWORD *>(out->GetBufferPointer())[6] == 0x80000000,
		"the frame capture's ps.1.4 swizzle: texld r0, t0; mov r1.a, r0.r (replicated red: swizzle 0)");
	if (out)
		out->Release();
	const char *bad = "ps.1.1\ntexld r0, t0\n";
	check(D3DXAssembleShader(bad, UINT(std::strlen(bad)), 0, nullptr, &out, &errors) == D3DXERR_INVALIDDATA && !out && errors
		&& std::strstr(static_cast<const char *>(errors->GetBufferPointer()), "texld"),
		"texld in ps.1.1: D3DXERR_INVALIDDATA with a message naming it");
	if (errors)
		errors->Release();
	// Modifiers, worked out by hand from d3d8types.h's encoding: _sat is
	// D3DSPDM_SATURATE (bit 20), shifts are bits 24-27 of the destination
	// (_x2 1, _d2 0xf), source modifiers bits 24-27 of the source (1- is
	// D3DSPSM_COMP 6, _bx2 D3DSPSM_SIGN 4, -..._bx2 D3DSPSM_SIGNNEG 5).
	auto tokensOf = [](const char *src, std::vector<DWORD> &out) {
		ID3DXBuffer *b = nullptr;
		const HRESULT h = D3DXAssembleShader(src, UINT(std::strlen(src)), 0, nullptr, &b, nullptr);
		out.clear();
		if (b)
		{
			const DWORD *t = static_cast<const DWORD *>(b->GetBufferPointer());
			out.assign(t, t + b->GetBufferSize() / 4);
			b->Release();
		}
		return h;
	};
	std::vector<DWORD> tok;
	check(tokensOf("ps.1.1\nmul_sat r0, 1-v0, t0_bx2\n", tok) == D3D_OK
		&& tok == std::vector<DWORD>{ 0xffff0101, D3DSIO_MUL, 0x801f0000, 0x96e40000, 0xb4e40000, 0x0000ffff },
		"mul_sat r0, 1-v0, t0_bx2: 0x801f0000 (saturate), 0x96e40000 (complement), 0xb4e40000 (bias x2)");
	check(tokensOf("ps.1.1\nmad_x2 r0, -t0_bx2, v1, r1\nmul_d2 r1.a, r0, c7\n", tok) == D3D_OK && tok.size() == 11
		&& tok[2] == 0x810f0000 && tok[3] == 0xb5e40000 && tok[7] == 0x8f080001 && tok[9] == 0xa0e40007,
		"mad_x2 (shift 1), -t0_bx2 (SIGNNEG 5), mul_d2 r1.a (shift 0xf, mask .a), c7");
	check(tokensOf("ps.1.4\nmov_x8 r5, v1\nmul_d8 r0, r5, c7\ntexld r1, t5\n", tok) == D3D_OK,
		"ps.1.4: r0-r5, t0-t5, _x8 and _d8 assemble");
	check(tokensOf("vs.1.1\nmov oD1, v15\nmov oT7, c95\nmov r11, v0\nmov oFog.x, r0\nmov a0.x, c0\n", tok) == D3D_OK,
		"vs.1.1: oD1, oT7, v15, c95, r11, oFog, a0.x assemble");
	struct BadShader { const char *src, *what; };
	const BadShader badShaders[] = {
		{ "vs.1.1\nmov r4294967296, c99999\n", "a register number past 32 bits (mov r4294967296, c99999)" },
		{ "vs.1.1\nmov r0, c4294967296\n", "a constant number that wraps in 32 bits" },
		{ "vs.1.1\nmov r12, v0\n", "vs.1.1 r12 (r0-r11)" },
		{ "vs.1.1\nmov r0, v16\n", "vs.1.1 v16 (v0-v15)" },
		{ "vs.1.1\nmov r0, c96\n", "vs.1.1 c96 (c0-c95)" },
		{ "vs.1.1\nmov oD2, v0\n", "vs.1.1 oD2 (oD0-oD1)" },
		{ "vs.1.1\nmov oT8, v0\n", "vs.1.1 oT8 (oT0-oT7)" },
		{ "vs.1.1\nmov v0, r0\n", "vs.1.1: an input register as the destination" },
		{ "vs.1.1\nmov r0, oPos\n", "vs.1.1: an output register as a source" },
		{ "vs.1.1\nmov_sat r0, v0\n", "vs.1.1: a destination modifier (vertex shaders have none)" },
		{ "vs.1.1\nmov r0, v0_bx2\n", "vs.1.1: a source modifier other than negation" },
		{ "ps.1.1\nmov r2, v0\n", "ps.1.1 r2 (r0-r1)" },
		{ "ps.1.1\ntex t4\n", "ps.1.1 t4 (t0-t3)" },
		{ "ps.1.1\nmov r0, c8\n", "ps.1.1 c8 (c0-c7)" },
		{ "ps.1.1\nmov r0, v2\n", "ps.1.1 v2 (v0-v1)" },
		{ "ps.1.4\nmov r6, v0\n", "ps.1.4 r6 (r0-r5)" },
		{ "ps.1.1\nmov c0, v0\n", "ps.1.1: a constant as the destination" },
		{ "ps.1.1\nmov v0, r0\n", "ps.1.1: a color input as the destination" },
		{ "ps.1.1\ntex r0\n", "ps.1.1: tex into a temporary (texture registers only)" },
		{ "ps.1.4\nmov t0, v0\n", "ps.1.4: a texture register as an arithmetic destination" },
		{ "ps.1.1\ndef_sat c0, 1, 1, 1, 1\n", "def_sat (def takes no modifier)" },
		{ "ps.1.1\ndef r0, 1, 1, 1, 1\n", "def of a temporary (constants only)" },
		{ "ps.1.1\ndef c8, 1, 1, 1, 1\n", "def c8 in ps.1.1" },
		{ "ps.1.1\nmul_x2_d2 r0, v0, v1\n", "contradictory shifts (_x2_d2)" },
		{ "ps.1.1\nmul_sat_sat r0, v0, v1\n", "_sat twice" },
		{ "ps.1.1\nmul_x8 r0, v0, v1\n", "_x8 before ps.1.4" },
	};
	for (const BadShader &b : badShaders)
	{
		ID3DXBuffer *o = nullptr, *e = nullptr;
		const HRESULT h = D3DXAssembleShader(b.src, UINT(std::strlen(b.src)), 0, nullptr, &o, &e);
		const std::string what = std::string("refused: ") + b.what + " (D3DXERR_INVALIDDATA, a message)";
		check(h == D3DXERR_INVALIDDATA && !o && e, what.c_str());
		if (o)
			o->Release();
		if (e)
			e->Release();
	}
	testAssemblerOperands();
	// Assembled shaders go to CreatePixelShader as the engine passes them.
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 16, 16);
	DWORD handle = 0;
	D3DXAssembleShader(trapezoid, UINT(std::strlen(trapezoid)), 0, nullptr, &out, nullptr);
	check(dev->CreatePixelShader(static_cast<const DWORD *>(out->GetBufferPointer()), &handle) == D3D_OK && handle,
		"an assembled shader creates a pixel shader");
	out->Release();
	dev->Release();
	d3d->Release();
	testAssemblerFuzz({ trapezoid, river, bump, swizzle });
}

// --- The composite scene through the shim -------------------------------------------

std::map<std::string, std::pair<std::string, std::string>> loadGolden(const std::string &path)
{
	std::map<std::string, std::pair<std::string, std::string>> out;
	std::ifstream in(path);
	std::string line;
	while (std::getline(in, line))
	{
		if (line.empty() || line[0] == '#')
			continue;
		std::istringstream ss(line);
		std::string name, image, stream;
		if (ss >> name >> image >> stream)
			out[name] = { image, stream };
	}
	return out;
}

std::string hex(uint64_t v)
{
	char b[20];
	std::snprintf(b, sizeof(b), "%016llx", (unsigned long long)v);
	return b;
}

struct LVertex { float x, y, z, nx, ny, nz; float u, v; };
const DWORD kL = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
struct CVertex { float x, y, z; DWORD diffuse; };
const DWORD kC = D3DFVF_XYZ | D3DFVF_DIFFUSE;
struct TLTVertex { float x, y, z, rhw; DWORD diffuse; float u, v; };
const DWORD kTLT = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;

/// render_backend.cpp's composite(), call for call, as D3D8 calls (NUDGEU,
/// NUDGEV: its cutout's texture coordinates moved, as composite()'s).
bool compositeThroughShim(IDirect3DDevice8 *d, float nudgeU = 0.0f, float nudgeV = 0.0f)
{
	bool ok = true;
	auto hr = [&ok](HRESULT h) { ok = ok && SUCCEEDED(h); };
	hr(d->BeginScene());
	hr(d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xff203040, 1.0f, 0));
	// perspective(1, 1, 1, 50): D3DXMatrixPerspectiveFovLH with tanf(0.5f) as a constant.
	D3DMATRIX proj = {};
	const float ys = 1.0f / 0x1.17b4f6p-1f;
	proj._11 = ys;
	proj._22 = ys;
	proj._33 = 50.0f / 49.0f;
	proj._34 = 1.0f;
	proj._43 = -1.0f * 50.0f / 49.0f;
	hr(d->SetTransform(D3DTS_PROJECTION, &proj));
	D3DMATRIX view = {};
	view._11 = view._22 = view._33 = view._44 = 1.0f;
	view._43 = 6.0f;
	hr(d->SetTransform(D3DTS_VIEW, &view));
	IDirect3DTexture8 *checker = nullptr;
	hr(d->CreateTexture(16, 16, 0, 0, D3DFMT_R5G6B5, D3DPOOL_MANAGED, &checker));
	if (!ok)
		return false;
	for (UINT l = 0; l < checker->GetLevelCount(); ++l)
	{
		D3DSURFACE_DESC e;
		checker->GetLevelDesc(l, &e);
		D3DLOCKED_RECT b;
		hr(checker->LockRect(l, &b, nullptr, 0));
		for (UINT y = 0; y < e.Height; ++y)
			for (UINT x = 0; x < e.Width; ++x)
			{
				const bool on = ((x >> (l < 2 ? 2 - l : 0)) ^ (y >> (l < 2 ? 2 - l : 0))) & 1;
				const WORD c = l >= 2 ? 0x7bef : (on ? 0xffe0 : 0x001f);
				std::memcpy(static_cast<BYTE *>(b.pBits) + y * b.Pitch + x * 2, &c, 2);
			}
		hr(checker->UnlockRect(l));
	}
	IDirect3DVertexBuffer8 *vb = nullptr;
	hr(d->CreateVertexBuffer(4 * sizeof(LVertex), D3DUSAGE_WRITEONLY, kL, D3DPOOL_MANAGED, &vb));
	const LVertex floorV[4] = { { -4, -1, -2, 0, 1, 0, 0, 0 }, { 4, -1, -2, 0, 1, 0, 4, 0 }, { -4, -1, 12, 0, 1, 0, 0, 8 }, { 4, -1, 12, 0, 1, 0, 4, 8 } };
	BYTE *p = nullptr;
	hr(vb->Lock(0, 0, &p, 0));
	std::memcpy(p, floorV, sizeof(floorV));
	hr(vb->Unlock());
	IDirect3DIndexBuffer8 *ib = nullptr;
	hr(d->CreateIndexBuffer(12, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib));
	const WORD idx[6] = { 0, 2, 1, 1, 2, 3 };
	hr(ib->Lock(0, 0, &p, 0));
	std::memcpy(p, idx, sizeof(idx));
	hr(ib->Unlock());
	D3DMATERIAL8 m = {};
	m.Diffuse = { 1, 1, 1, 1 };
	m.Ambient = { 1, 1, 1, 1 };
	hr(d->SetMaterial(&m));
	hr(d->SetRenderState(D3DRS_AMBIENT, 0xff303030));
	D3DLIGHT8 sun = {};
	sun.Type = D3DLIGHT_DIRECTIONAL;
	sun.Diffuse = { 0.9f, 0.85f, 0.7f, 1 };
	sun.Direction = { 0.3f, -0.8f, 0.5f };
	hr(d->SetLight(0, &sun));
	hr(d->LightEnable(0, TRUE));
	D3DLIGHT8 lamp = {};
	lamp.Type = D3DLIGHT_POINT;
	lamp.Diffuse = { 0.6f, 0.2f, 0.1f, 1 };
	lamp.Position = { -1.5f, -0.5f, 3.0f };
	lamp.Range = 6.0f;
	lamp.Attenuation0 = 0.2f;
	lamp.Attenuation1 = 0.3f;
	hr(d->SetLight(1, &lamp));
	hr(d->LightEnable(1, TRUE));
	hr(d->SetRenderState(D3DRS_FOGENABLE, 1));
	hr(d->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR));
	hr(d->SetRenderState(D3DRS_FOGCOLOR, 0xff203040));
	hr(d->SetRenderState(D3DRS_FOGSTART, bitsOf(6.0f)));
	hr(d->SetRenderState(D3DRS_FOGEND, bitsOf(18.0f)));
	hr(d->SetTexture(0, checker));
	hr(d->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR));
	hr(d->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR));
	hr(d->SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR));
	hr(d->SetStreamSource(0, vb, sizeof(LVertex)));
	hr(d->SetIndices(ib, 0));
	hr(d->SetVertexShader(kL));
	hr(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 4, 0, 2));
	hr(d->SetRenderState(D3DRS_FOGENABLE, 0));
	hr(d->SetRenderState(D3DRS_LIGHTING, 0));
	hr(d->SetTexture(0, nullptr));
	hr(d->SetRenderState(D3DRS_STENCILENABLE, 1));
	hr(d->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE));
	hr(d->SetRenderState(D3DRS_STENCILREF, 1));
	hr(d->SetRenderState(D3DRS_COLORWRITEENABLE, 0));
	hr(d->SetRenderState(D3DRS_ZWRITEENABLE, 0));
	const CVertex mask[4] = { { -1, -1, 2, 0xffffffff }, { 1, -1, 2, 0xffffffff }, { -1, 1, 2, 0xffffffff }, { 1, 1, 2, 0xffffffff } };
	hr(d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE));
	hr(d->SetVertexShader(kC));
	hr(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, mask, sizeof(CVertex)));
	hr(d->SetRenderState(D3DRS_COLORWRITEENABLE, 0xf));
	hr(d->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP));
	hr(d->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL));
	hr(d->SetRenderState(D3DRS_ALPHABLENDENABLE, 1));
	hr(d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA));
	hr(d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA));
	hr(d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2));
	hr(d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2));
	const CVertex tri[3] = { { -2, 1.5f, 3, 0xc0ff4000 }, { 2, 1.0f, 3, 0x6000ff80 }, { 0, -2, 3, 0xa08040ff } };
	hr(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, tri, sizeof(CVertex)));
	hr(d->SetRenderState(D3DRS_STENCILENABLE, 0));
	hr(d->SetRenderState(D3DRS_ALPHABLENDENABLE, 0));
	std::vector<DWORD> ring(64);
	for (int y = 0; y < 8; ++y)
		for (int x = 0; x < 8; ++x)
		{
			const int dx = 2 * x - 7, dy = 2 * y - 7, r2 = dx * dx + dy * dy;
			ring[size_t(y) * 8 + x] = (r2 >= 20 && r2 <= 52 ? 0xff000000u : 0x00000000u) | 0x00ffd040u;
		}
	IDirect3DTexture8 *cut = nullptr;
	hr(d->CreateTexture(8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cut));
	D3DLOCKED_RECT box;
	hr(cut->LockRect(0, &box, nullptr, 0));
	for (UINT y = 0; y < 8; ++y)
		std::memcpy(static_cast<BYTE *>(box.pBits) + y * box.Pitch, &ring[size_t(y) * 8], 32);
	hr(cut->UnlockRect(0));
	hr(d->SetTexture(0, cut));
	hr(d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE));
	hr(d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
	hr(d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE));
	hr(d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
	hr(d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE));
	hr(d->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT));
	hr(d->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT));
	hr(d->SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_NONE));
	hr(d->SetRenderState(D3DRS_ALPHATESTENABLE, 1));
	hr(d->SetRenderState(D3DRS_ALPHAREF, 0x80));
	hr(d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL));
	hr(d->SetRenderState(D3DRS_ZENABLE, 0));
	const float u0 = nudgeU, v0 = nudgeV, u1 = 1.0f + nudgeU, v1 = 1.0f + nudgeV;
	const TLTVertex q[4] = { { 60, 4, 0.5f, 1, 0xffffffff, u0, v0 }, { 92, 4, 0.5f, 1, 0xffffffff, u1, v0 },
		{ 60, 36, 0.5f, 1, 0xffffffff, u0, v1 }, { 92, 36, 0.5f, 1, 0xffffffff, u1, v1 } };
	hr(d->SetVertexShader(kTLT));
	hr(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(TLTVertex)));
	hr(d->SetRenderState(D3DRS_ALPHATESTENABLE, 0));
	hr(d->SetRenderState(D3DRS_ZENABLE, 1));
	hr(d->SetRenderState(D3DRS_ZWRITEENABLE, 1));
	hr(d->EndScene());
	hr(d->Present(nullptr, nullptr, nullptr, nullptr));
	hr(d->SetTexture(0, nullptr));
	// The composite destroys the cutout, the checker, then the buffers; the
	// shim's last Release of each is that destroy. The index buffer is still
	// bound (SetIndices): unbinding it first keeps the order.
	cut->Release();
	checker->Release();
	vb->Release();
	hr(d->SetIndices(nullptr, 0));
	ib->Release();
	return ok;
}

/// The composite's recorded stream against its pin (render_backend_golden.txt).
void checkPinnedStream(const rb::Recorder &rec, const std::string &pinned)
{
	// The scene destroys its index buffer while it is bound; in D3D8 a
	// bound buffer is held by the device (SetIndices adds a reference), so
	// the D3D8 version unbinds it first: one "setIndices #0" the direct
	// scene does not issue, right before the buffer's destroy. Without that
	// line the stream must be the pinned one, line for line: the shim adds
	// no backend call of its own and drops none.
	const std::vector<std::string> &lines = rec.lines();
	uint64_t all = 0xcbf29ce484222325ull, without = all;
	int extra = 0;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		all = rb::fnv1a64("\n", 1, rb::fnv1a64(lines[i].data(), lines[i].size(), all));
		const bool unbind = lines[i] == "setIndices #0 base=0" && i + 1 < lines.size()
			&& lines[i + 1].rfind("destroyBuffer #", 0) == 0 && i + 3 >= lines.size();
		if (unbind)
		{
			++extra;
			continue;
		}
		without = rb::fnv1a64("\n", 1, rb::fnv1a64(lines[i].data(), lines[i].size(), without));
	}
	check(!rec.truncated() && all == rec.hash(), "the stream's lines digest to the recorder's hash");
	std::printf("     stream without the unbind: %s (%zu lines)\n", hex(without).c_str(), lines.size() - size_t(extra));
	check(extra == 1 && pinned == hex(without),
		"the command stream equals its pin but for that one unbind: the shim adds no backend call of its own");
}

int runComposite(const std::string &goldenPath, std::vector<uint8_t> *imageOut = nullptr, std::vector<std::string> *linesOut = nullptr)
{
	std::printf("-- the composite scene through the shim, against native_render_backend's pins\n");
	OwningRecorder *recorder = nullptr;
	d3d8shim::Config cfg;
	cfg.factory = [&recorder](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
		if (params.backBufferWidth != 96)
			return d3d8shim::softwareBackend(params, uint64_t(256) << 20);	// the adapter's
		std::unique_ptr<OwningRecorder> r(new OwningRecorder);
		if (!r->reset(params))
			return nullptr;
		recorder = r.get();
		return std::unique_ptr<rb::Device>(std::move(r));
	};
	d3d8shim::setConfig(cfg);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 96, 96, D3DFMT_A8R8G8B8, D3DFMT_D24S8);
	check(dev && recorder && d3d8shim::backendOf(dev) == recorder, "a 96 x 96 device over a recorded software device");
	if (!dev || !recorder)
		return 1;
	check(compositeThroughShim(dev), "every D3D8 call of the scene succeeds");
	// Read back as the composite test does: through the recorder.
	std::vector<uint8_t> rgba(96 * 96 * 4);
	check(recorder->readPixels(recorder->renderTarget(), rgba.data(), 96, 96), "the image reads back");
	const std::string image = hex(rb::imageHash(rgba.data(), 96, 96)), stream = hex(recorder->hash());
	std::printf("     through the shim: image %s stream %s\n", image.c_str(), stream.c_str());
	if (imageOut)
		*imageOut = rgba;
	if (linesOut)
		*linesOut = recorder->lines();
	const auto golden = loadGolden(goldenPath);
	const auto it = golden.find("composite");
	check(it != golden.end(), "the golden file pins the composite");
	if (it != golden.end())
	{
		check(it->second.first == image, "the image equals native_render_backend's composite pin");
		checkPinnedStream(*recorder, it->second.second);
	}
	check(recorder->device->stats().invalidDraws == 0 && recorder->device->stats().unsupportedDraws == 0, "no draw refused or unsupported");
	dev->Release();
	d3d->Release();
	defaultConfig();
	return s_failures;
}


#if defined(RTS_D3D8_SHIM_TEST_GL)
/// The composite's tie analysis (render_backend_gl.cpp's): the scene through
/// the shim on software devices with the cutout's coordinates nudged by
/// -1/1024, 0 or +1/1024 in u and v independently (eight images).
std::vector<std::vector<uint8_t>> compositeAlternatives()
{
	std::vector<std::vector<uint8_t>> alts;
	const float n[3] = { -1.0f / 1024.0f, 0.0f, 1.0f / 1024.0f };
	for (int u = 0; u < 3; ++u)
		for (int v = 0; v < 3; ++v)
			if (u != 1 || v != 1)
			{
				defaultConfig();
				IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
				IDirect3DDevice8 *dev = createDevice(d3d, 96, 96, D3DFMT_A8R8G8B8, D3DFMT_D24S8);
				std::vector<uint8_t> rgba(96 * 96 * 4);
				rb::Device *b = dev ? d3d8shim::backendOf(dev) : nullptr;
				if (!b || !compositeThroughShim(dev, n[u], n[v]) || !b->readPixels(b->renderTarget(), rgba.data(), 96, 96))
					check(false, "a nudged composite through the shim");
				alts.push_back(rgba);
				if (dev)
					dev->Release();
				d3d->Release();
			}
	return alts;
}

/// The composite as D3D8 calls through the shim onto a GL device (llvmpipe
/// through SDL's offscreen driver, as native_render_backend_gl): the software
/// run's command stream (pinned), the image within the composite's
/// tolerance of the same calls on a software device (renderer-backend-
/// design.md, section 11), and no GL error. 77 without a GL context.
int runCompositeGL(const std::string &goldenPath)
{
	std::vector<uint8_t> reference;
	std::vector<std::string> referenceLines;
	runComposite(goldenPath, &reference, &referenceLines);
	const std::vector<std::vector<uint8_t>> alternatives = compositeAlternatives();
	std::printf("-- the composite scene through the shim onto a GL device\n");
	if (!macosTestWindows(false))
	{
		setenv("SDL_VIDEO_DRIVER", "offscreen", 0);
		setenv("LIBGL_ALWAYS_SOFTWARE", "1", 0);
		setenv("GALLIUM_DRIVER", "llvmpipe", 0);
		for (const char *vendor : { "/usr/share/glvnd/egl_vendor.d/50_mesa.json", "/etc/glvnd/egl_vendor.d/50_mesa.json" })
			if (access(vendor, R_OK) == 0)
			{
				setenv("__EGL_VENDOR_LIBRARY_FILENAMES", vendor, 0);
				break;
			}
	}
	struct RecordedGL
	{
		std::unique_ptr<rb::GLDevice> device;
	};
	struct OwningGLRecorder : RecordedGL, rb::Recorder
	{
		explicit OwningGLRecorder(std::unique_ptr<rb::GLDevice> d) : RecordedGL{ std::move(d) }, rb::Recorder(*device) {}
	};
	// SDL's video subsystem and GL library held to the process's end: Mesa
	// stays loaded, so LeakSanitizer's suppressions for its allocations
	// (Data/render_backend_gl.lsan.supp, by library) can name it.
	SDL_InitSubSystem(SDL_INIT_VIDEO);
	SDL_GL_LoadLibrary(nullptr);
	std::string why;
	OwningGLRecorder *recorder = nullptr;
	rb::GLDeviceOptions options;
	options.debug = true;
	options.dxt = rb::DxtUpload::Decode;
	std::unique_ptr<rb::GLDevice> probe = rb::createGLDevice(16, 16, nullptr, rb::DEFAULT_MEMORY_BUDGET, options, &why);
	if (!probe)
	{
		std::printf("SKIP: no OpenGL 3.3 core context: %s\n", why.c_str());
		return 77;
	}
	std::printf("     GL: %s\n", probe->renderer().c_str());
	d3d8shim::Config cfg;
	cfg.factory = [&](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
		if (params.backBufferWidth != 96)
			return d3d8shim::softwareBackend(params, uint64_t(256) << 20);
		std::unique_ptr<OwningGLRecorder> r(new OwningGLRecorder(std::move(probe)));
		if (!r->reset(params))
			return nullptr;
		recorder = r.get();
		return std::unique_ptr<rb::Device>(std::move(r));
	};
	d3d8shim::setConfig(cfg);
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 96, 96, D3DFMT_A8R8G8B8, D3DFMT_D24S8);
	check(dev && recorder && d3d8shim::backendOf(dev) == recorder, "a 96 x 96 device over a recorded GL device");
	if (!dev || !recorder)
		return 1;
	check(compositeThroughShim(dev), "every D3D8 call of the scene succeeds");
	std::vector<uint8_t> rgba(96 * 96 * 4);
	check(recorder->readPixels(recorder->renderTarget(), rgba.data(), 96, 96), "the image reads back");
	// The software run's stream, which equals its pin (above), line for line
	// but for readPixels' image digests.
	auto masked = [](std::vector<std::string> lines) {
		for (std::string &l : lines)
			if (l.rfind("readPixels ", 0) == 0)
				l = l.substr(0, l.find(" -> "));
		return lines;
	};
	check(!referenceLines.empty() && masked(referenceLines) == masked(recorder->lines()),
		"the command stream equals the software run's (readPixels' digests aside): the same backend calls");
	// render_backend_gl.cpp's tolerance: at most 700 pixels differ, each by
	// at most 2, but for at most 48 identified ties (a nudged software image
	// differs there and GL's pixel is within 2 of it).
	auto diff = [](const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, size_t i) {
		int m = 0;
		for (int c = 0; c < 4; ++c)
			m = std::max(m, std::abs(int(a[i * 4 + c]) - int(b[i * 4 + c])));
		return m;
	};
	uint32_t differ = 0, ties = 0, unexplained = 0, maxDiff = 0;
	for (size_t i = 0; i < 96 * 96 && reference.size() == rgba.size(); ++i)
	{
		const int m = diff(rgba, reference, i);
		differ += m != 0;
		maxDiff = std::max<uint32_t>(maxDiff, uint32_t(m));
		if (m <= 2)
			continue;
		bool tie = false;
		for (const std::vector<uint8_t> &alt : alternatives)
			tie = tie || (alt.size() == rgba.size() && diff(alt, reference, i) != 0 && diff(alt, rgba, i) <= 2);
		ties += tie;
		unexplained += !tie;
	}
	std::printf("     against the software device: %u of 9216 pixels differ (max %u), %u identified ties, %u beyond 2 unexplained\n", differ, maxDiff,
		ties, unexplained);
	check(reference.size() == rgba.size() && differ <= 700 && ties <= 48 && unexplained == 0,
		"the image within the composite's tolerance of the software device's (700 pixels, 2, 48 identified texel-boundary ties)");
	const rb::GLStats &st = recorder->device->stats();
	check(st.invalidDraws == 0 && st.unsupportedDraws == 0 && st.drawsIssued == 4, "the four draws reach GL");
	check(st.glErrors == 0 && st.debugMessages == 0 && st.shaderLogs == 0, "no GL error, debug message or shader log");
	dev->Release();
	d3d->Release();
	defaultConfig();
	return s_failures;
}
#endif

// --- DX8Wrapper's call sequence ----------------------------------------------------------

struct TLVertex { float x, y, z, rhw; DWORD diffuse; };

/// The triangle DX8Wrapper::Draw would issue: a dynamic vertex and index
/// buffer (DynamicVBAccessClass's D3DUSAGE_DYNAMIC | WRITEONLY default-pool
/// buffers, locked with DISCARD), DrawIndexedPrimitive.
bool drawTriangle(IDirect3DDevice8 *dev, IDirect3DVertexBuffer8 *vb, IDirect3DIndexBuffer8 *ib)
{
	bool ok = true;
	auto hr = [&ok](HRESULT h) { ok = ok && SUCCEEDED(h); };
	const TLVertex v[3] = { { 8, 8, 0.5f, 1, 0xffff0000 }, { 56, 8, 0.5f, 1, 0xffff0000 }, { 8, 40, 0.5f, 1, 0xffff0000 } };
	BYTE *p = nullptr;
	hr(vb->Lock(0, sizeof(v), &p, D3DLOCK_DISCARD));
	if (p)
		std::memcpy(p, v, sizeof(v));
	hr(vb->Unlock());
	const WORD idx[3] = { 0, 1, 2 };
	hr(ib->Lock(0, sizeof(idx), &p, D3DLOCK_DISCARD));
	if (p)
		std::memcpy(p, idx, sizeof(idx));
	hr(ib->Unlock());
	// Apply_Render_State_Changes: every stream of MAX_VERTEX_STREAMS (2), the
	// empty one unbound.
	hr(dev->SetStreamSource(0, vb, sizeof(TLVertex)));
	hr(dev->SetStreamSource(1, nullptr, 0));
	hr(dev->SetIndices(ib, 0));
	hr(dev->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
	hr(dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 3, 0, 1));
	return ok;
}

/// DX8Wrapper::Clear: the depth surface's format decides the stencil flag.
bool wrapperClear(IDirect3DDevice8 *dev, D3DCOLOR color)
{
	IDirect3DSurface8 *depth = nullptr;
	bool hasStencil = false;
	dev->GetDepthStencilSurface(&depth);
	if (depth)
	{
		D3DSURFACE_DESC desc;
		depth->GetDesc(&desc);
		hasStencil = desc.Format == D3DFMT_D15S1 || desc.Format == D3DFMT_D24S8 || desc.Format == D3DFMT_D24X4S4;
		depth->Release();
	}
	return SUCCEEDED(dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | (hasStencil ? D3DCLEAR_STENCIL : 0), color, 1.0f, 0));
}

/// The back buffer's pixels as 0xAARRGGBB (GetFrontBuffer after Present).
std::vector<DWORD> frontBuffer(IDirect3DDevice8 *dev, UINT w, UINT h)
{
	std::vector<DWORD> out;
	IDirect3DSurface8 *s = nullptr;
	if (FAILED(dev->CreateImageSurface(w, h, D3DFMT_A8R8G8B8, &s)))
		return out;
	if (SUCCEEDED(dev->GetFrontBuffer(s)))
	{
		D3DLOCKED_RECT lr;
		s->LockRect(&lr, nullptr, D3DLOCK_READONLY);
		for (UINT y = 0; y < h; ++y)
			for (UINT x = 0; x < w; ++x)
				out.push_back(static_cast<const DWORD *>(lr.pBits)[y * (lr.Pitch / 4) + x]);
		s->UnlockRect();
	}
	s->Release();
	return out;
}

/// The pixels the triangle (8, 8), (56, 8), (8, 40) covers under D3D8's
/// top-left rule, worked out by hand: rows y = 8 + k (k = 0..31) cover x - 8
/// in [0, 48 - 1.5 k), i.e. 48 - 1.5 k pixels for even k and 48.5 - 1.5 k for
/// odd k: 800 in all. Everything else keeps the clear color.
bool triangleImage(const std::vector<DWORD> &px, UINT w, UINT h, D3DCOLOR clear, unsigned &covered)
{
	covered = 0;
	bool ok = px.size() == size_t(w) * h;
	for (UINT y = 0; ok && y < h; ++y)
		for (UINT x = 0; x < w; ++x)
		{
			const int k = int(y) - 8;
			const bool inside = k >= 0 && k < 32 && x >= 8 && double(x) - 8.0 < 48.0 - 1.5 * k;
			const DWORD want = inside ? 0xffff0000 : clear;
			covered += inside;
			if ((px[size_t(y) * w + x] & 0x00ffffff) != (want & 0x00ffffff))
			{
				std::printf("     pixel (%u, %u): %08x, expected %08x\n", x, y, px[size_t(y) * w + x], want);
				return false;
			}
		}
	return ok;
}

int runWrapperSequence()
{
	std::printf("-- DX8Wrapper's D3D8 call sequence through the shim\n");
	d3d8shim::Config cfg;
	D3DDISPLAYMODE modes[] = { { 64, 48, 60, D3DFMT_X8R8G8B8 }, { 800, 600, 60, D3DFMT_X8R8G8B8 }, { 800, 600, 60, D3DFMT_R5G6B5 } };
	cfg.modes.assign(modes, modes + 3);
	d3d8shim::setConfig(cfg);
	// DX8Wrapper::Init
	HMODULE lib = LoadLibrary("D3D8.DLL");
	typedef IDirect3D8 *(WINAPI * Direct3DCreate8Type)(UINT);
	Direct3DCreate8Type create = reinterpret_cast<Direct3DCreate8Type>(GetProcAddress(lib, "Direct3DCreate8"));
	IDirect3D8 *d3d = create ? create(D3D_SDK_VERSION) : nullptr;
	check(lib && create && d3d, "Init: LoadLibrary(D3D8.DLL), GetProcAddress(Direct3DCreate8), Direct3DCreate8(D3D_SDK_VERSION)");
	if (!d3d)
		return 1;
	// DX8Wrapper::Enumerate_Devices
	unsigned resolutions = 0;
	for (UINT adapter = 0; adapter < d3d->GetAdapterCount(); ++adapter)
	{
		D3DADAPTER_IDENTIFIER8 id;
		std::memset(&id, 0, sizeof(id));
		if (d3d->GetAdapterIdentifier(adapter, D3DENUM_NO_WHQL_LEVEL, &id) != D3D_OK)
			continue;
		char buf[64];
		std::snprintf(buf, sizeof(buf), "%d.%d.%d.%d", HIWORD(id.DriverVersion.HighPart), LOWORD(id.DriverVersion.HighPart),
			HIWORD(id.DriverVersion.LowPart), LOWORD(id.DriverVersion.LowPart));
		check(std::strcmp(buf, "0.0.0.1") == 0, "Enumerate_Devices: the driver version through HIWORD / LOWORD");
		D3DCAPS8 caps;
		d3d->GetDeviceCaps(adapter, D3DDEVTYPE_HAL, &caps);
		for (UINT mode = 0; mode < d3d->GetAdapterModeCount(adapter); ++mode)
		{
			D3DDISPLAYMODE m;
			std::memset(&m, 0, sizeof(m));
			if (d3d->EnumAdapterModes(adapter, mode, &m) == D3D_OK
				&& (m.Format == D3DFMT_X8R8G8B8 || m.Format == D3DFMT_R5G6B5 || m.Format == D3DFMT_R8G8B8))
				++resolutions;
		}
	}
	check(resolutions == 3, "Enumerate_Devices: one adapter, three resolutions");
	// DX8Caps::Check_Texture_Format_Support / Check_Render_To_Texture_Support /
	// Check_Depth_Stencil_Support over the WW3D formats.
	unsigned textures = 0, targets = 0, depths = 0;
	for (uint32_t f = 1; f < rb::FMT_COUNT; ++f)
	{
		const D3DFORMAT d = d3d8shim::fromRbFormat(rb::Format(f));
		textures += d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, d) == D3D_OK;
		targets += d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE, d) == D3D_OK;
	}
	for (uint32_t f = 1; f < rb::ZFMT_COUNT; ++f)
		depths += d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE,
			d3d8shim::fromRbDepthFormat(rb::DepthFormat(f))) == D3D_OK;
	std::printf("     DX8Caps: %u of 24 texture formats, %u render target formats, %u of 7 depth formats\n", textures, targets, depths);
	check(textures == 24 && targets == 7 && depths == 5,
		"DX8Caps' format checks: every WW3D texture format, the 7 renderable ones, D16_LOCKABLE/D32/D24S8/D16/D24X8");
	// DX8Wrapper::Set_Render_Device (windowed) and Create_Device.
	D3DPRESENT_PARAMETERS pp;
	std::memset(&pp, 0, sizeof(pp));
	pp.BackBufferWidth = 64;
	pp.BackBufferHeight = 48;
	pp.BackBufferCount = 1;
	pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
	pp.hDeviceWindow = fakeWindow();
	pp.Windowed = TRUE;
	pp.EnableAutoDepthStencil = TRUE;
	pp.FullScreen_PresentationInterval = D3DPRESENT_INTERVAL_DEFAULT;
	pp.FullScreen_RefreshRateInHz = D3DPRESENT_RATE_DEFAULT;
	D3DDISPLAYMODE desktop;
	std::memset(&desktop, 0, sizeof(desktop));
	d3d->GetAdapterDisplayMode(0, &desktop);
	pp.BackBufferFormat = desktop.Format;
	if (d3d->CheckDeviceType(0, D3DDEVTYPE_HAL, desktop.Format, D3DFMT_A8R8G8B8, TRUE) == D3D_OK)
		pp.BackBufferFormat = D3DFMT_A8R8G8B8;	// promote 32-bit modes to include destination alpha
	check(pp.BackBufferFormat == D3DFMT_A8R8G8B8, "Set_Render_Device: X8R8G8B8 desktop, A8R8G8B8 back buffer");
	// Find_Z_Mode: the first of D24S8, D24X4S4, D32, D16 that both checks accept.
	const D3DFORMAT zModes[] = { D3DFMT_D24S8, D3DFMT_D24X4S4, D3DFMT_D32, D3DFMT_D16 };
	pp.AutoDepthStencilFormat = D3DFMT_UNKNOWN;
	for (D3DFORMAT z : zModes)
		if (SUCCEEDED(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, desktop.Format, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, z))
			&& SUCCEEDED(d3d->CheckDepthStencilMatch(0, D3DDEVTYPE_HAL, desktop.Format, pp.BackBufferFormat, z)))
		{
			pp.AutoDepthStencilFormat = z;
			break;
		}
	check(pp.AutoDepthStencilFormat == D3DFMT_D24S8, "Find_Z_Mode: D24S8");
	D3DCAPS8 caps;
	D3DADAPTER_IDENTIFIER8 current;
	check(d3d->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps) == D3D_OK && d3d->GetAdapterIdentifier(0, D3DENUM_NO_WHQL_LEVEL, &current) == D3D_OK,
		"Create_Device: GetDeviceCaps, GetAdapterIdentifier");
	const DWORD behavior = (caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) ? D3DCREATE_MIXED_VERTEXPROCESSING
																		   : D3DCREATE_SOFTWARE_VERTEXPROCESSING;
	IDirect3DDevice8 *dev = nullptr;
	check(d3d->CreateDevice(0, D3DDEVTYPE_HAL, fakeWindow(), behavior, &pp, &dev) == D3D_OK && dev, "Create_Device: CreateDevice");
	if (!dev)
		return 1;
	// Do_Onetime_Device_Dependent_Inits / Set_Default_Global_Render_States
	bool ok = true;
	ok = ok && dev->SetRenderState(D3DRS_RANGEFOGENABLE, (caps.RasterCaps & D3DPRASTERCAPS_FOGRANGE) ? TRUE : FALSE) == D3D_OK;
	ok = ok && dev->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE) == D3D_OK;
	ok = ok && dev->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR) == D3D_OK;
	ok = ok && dev->SetRenderState(D3DRS_SPECULARMATERIALSOURCE, D3DMCS_MATERIAL) == D3D_OK;
	ok = ok && dev->SetRenderState(D3DRS_COLORVERTEX, TRUE) == D3D_OK;
	ok = ok && dev->SetRenderState(D3DRS_ZBIAS, 0) == D3D_OK;
	ok = ok && dev->SetTextureStageState(1, D3DTSS_BUMPENVLSCALE, bitsOf(1.0f)) == D3D_OK;
	ok = ok && dev->SetTextureStageState(1, D3DTSS_BUMPENVLOFFSET, bitsOf(0.0f)) == D3D_OK;
	ok = ok && dev->SetTextureStageState(0, D3DTSS_BUMPENVMAT00, bitsOf(1.0f)) == D3D_OK;
	ok = ok && dev->SetTextureStageState(0, D3DTSS_BUMPENVMAT11, bitsOf(1.0f)) == D3D_OK;
	for (DWORD s = 0; s < 8; ++s)
		ok = ok && dev->SetTexture(s, nullptr) == D3D_OK;	// Invalidate_Cached_Render_States
	check(ok, "Set_Default_Global_Render_States and Invalidate_Cached_Render_States");
	// The dynamic buffers DynamicVBAccessClass / DynamicIBAccessClass create.
	IDirect3DVertexBuffer8 *vb = nullptr;
	IDirect3DIndexBuffer8 *ib = nullptr;
	check(dev->CreateVertexBuffer(1000 * sizeof(TLVertex), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &vb) == D3D_OK
		&& dev->CreateIndexBuffer(3000 * 2, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib) == D3D_OK,
		"the dynamic vertex and index buffers (default pool, dynamic, write-only)");
	// A frame: Begin_Scene, Clear, the render states a shader sets, Draw, End_Scene.
	const D3DCOLOR clear = 0xff000040;
	ok = dev->BeginScene() == D3D_OK && wrapperClear(dev, clear);
	ok = ok && dev->SetRenderState(D3DRS_LIGHTING, FALSE) == D3D_OK && dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE) == D3D_OK
		&& dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL) == D3D_OK && dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2) == D3D_OK
		&& dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE) == D3D_OK;
	ok = ok && drawTriangle(dev, vb, ib);
	ok = ok && dev->EndScene() == D3D_OK && dev->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK;
	// End_Scene releases the buffers of the frame.
	ok = ok && dev->SetStreamSource(0, nullptr, 0) == D3D_OK && dev->SetStreamSource(1, nullptr, 0) == D3D_OK
		&& dev->SetIndices(nullptr, 0) == D3D_OK;
	check(ok, "a frame: BeginScene, Clear (with stencil: D24S8), DrawIndexedPrimitive, EndScene, Present");
	const std::vector<DWORD> before = frontBuffer(dev, 64, 48);
	unsigned covered = 0;
	check(triangleImage(before, 64, 48, clear, covered) && covered == 800,
		"the triangle covers exactly the 800 pixels the top-left rule gives, in red; the rest is the clear color");
	// Reset_Device: release the default-pool resources first (the dynamic
	// buffers: DynamicVBAccessClass::_Deinit), TestCooperativeLevel, Reset.
	D3DPRESENT_PARAMETERS again = pp;
	check(dev->Reset(&again) == D3DERR_DEVICELOST, "Reset_Device without releasing the dynamic buffers: D3DERR_DEVICELOST");
	vb->Release();
	ib->Release();
	check(dev->TestCooperativeLevel() == D3DERR_DEVICENOTRESET, "TestCooperativeLevel then says D3DERR_DEVICENOTRESET");
	check(dev->Reset(&again) == D3D_OK && dev->TestCooperativeLevel() == D3D_OK, "Reset_Device: Reset succeeds once they are released");
	DWORD lighting = 0;
	check(dev->GetRenderState(D3DRS_LIGHTING, &lighting) == D3D_OK && lighting == TRUE, "the reset restored D3D8's default states");
	// The same frame again, the buffers re-created.
	check(dev->CreateVertexBuffer(1000 * sizeof(TLVertex), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &vb) == D3D_OK
		&& dev->CreateIndexBuffer(3000 * 2, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib) == D3D_OK,
		"the dynamic buffers re-created");
	ok = dev->BeginScene() == D3D_OK && wrapperClear(dev, clear);
	ok = ok && dev->SetRenderState(D3DRS_LIGHTING, FALSE) == D3D_OK && dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE) == D3D_OK
		&& dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2) == D3D_OK
		&& dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE) == D3D_OK;
	ok = ok && drawTriangle(dev, vb, ib) && dev->EndScene() == D3D_OK && dev->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK;
	check(ok && frontBuffer(dev, 64, 48) == before, "after the reset the same frame gives the same image");
	// DX8Wrapper::Shutdown / Release_Device
	ok = true;
	for (DWORD s = 0; s < 8; ++s)
		ok = ok && dev->SetTexture(s, nullptr) == D3D_OK;
	ok = ok && dev->SetStreamSource(0, nullptr, 0) == D3D_OK && dev->SetStreamSource(1, nullptr, 0) == D3D_OK
		&& dev->SetIndices(nullptr, 0) == D3D_OK;
	vb->Release();
	ib->Release();
	check(ok && dev->Release() == 0, "Release_Device: unbind everything, the device's last Release");
	check(d3d->Release() == 0 && FreeLibrary(lib) == TRUE, "Shutdown: the IDirect3D8's last Release, FreeLibrary");
	defaultConfig();
	return s_failures;
}

} // namespace

/// --assemble FILE: D3DXAssembleShader of FILE's text; prints the tokens
/// (hex, one line) or the error. --validate FILE: FILE's tokens (a compiled
/// .pso / .vso) through CreatePixelShader / CreateVertexShader. For
/// d3d8_shim_shaders.py (the retail shaders). Exit 0 when assembled /
/// accepted.
int shaderTool(const std::string &mode, const std::string &path)
{
	std::ifstream f(path, std::ios::binary);
	const std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	if (!f.good() && !f.eof())
	{
		std::printf("cannot read %s\n", path.c_str());
		return 2;
	}
	if (mode == "--assemble")
	{
		ID3DXBuffer *b = nullptr, *e = nullptr;
		const HRESULT hr = D3DXAssembleShader(bytes.data(), UINT(bytes.size()), 0, nullptr, &b, &e);
		if (hr == D3D_OK && b)
		{
			const DWORD *t = static_cast<const DWORD *>(b->GetBufferPointer());
			std::printf("tokens:");
			for (DWORD i = 0; i < b->GetBufferSize() / 4; ++i)
				std::printf(" %08x", unsigned(t[i]));
			std::printf("\n");
		}
		else
			std::printf("refused: %s\n", e ? static_cast<const char *>(e->GetBufferPointer()) : "(no message)");
		if (b)
			b->Release();
		if (e)
			e->Release();
		return hr == D3D_OK ? 0 : 1;
	}
	std::vector<DWORD> tokens(bytes.size() / 4);
	std::memcpy(tokens.data(), bytes.data(), tokens.size() * 4);
	tokens.push_back(0x0000ffff);	// a guard: the parse stops at the file's own END
	IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
	IDirect3DDevice8 *dev = createDevice(d3d, 16, 16);
	const DWORD decl[] = { D3DVSD_STREAM(0), D3DVSD_REG(0, D3DVSDT_FLOAT4), D3DVSD_END() };
	DWORD h = 0;
	const bool pixel = !tokens.empty() && (tokens[0] >> 16) == 0xffff;
	const HRESULT hr = tokens.size() < 2 ? D3DERR_INVALIDCALL
		: pixel ? dev->CreatePixelShader(tokens.data(), &h) : dev->CreateVertexShader(decl, tokens.data(), &h, 0);
	std::printf("%s: %s\n", pixel ? "pixel shader" : "vertex shader", hr == D3D_OK ? "accepted" : "refused");
	dev->Release();
	d3d->Release();
	return hr == D3D_OK ? 0 : 1;
}

int main(int argc, char **argv)
{
	setInjectionSelf(argc > 0 ? argv[0] : nullptr);
	if (argc == 3 && (std::string(argv[1]) == "--assemble" || std::string(argv[1]) == "--validate"))
		return shaderTool(argv[1], argv[2]);
	// One run of the injection's fresh-process font scenario (d3d8_shim_inject.cpp).
	if (argc == 3 && std::string(argv[1]) == "--inject-fresh-font")
		return runFreshFontInjection(size_t(std::strtoull(argv[2], nullptr, 10)));
	std::string mode, golden;
	for (int i = 1; i < argc; ++i)
	{
		const std::string a = argv[i];
		if (a == "--golden" && i + 1 < argc)
			golden = argv[++i];
		else
			mode = a;
	}
	if (mode == "--unit")
	{
		testEntryPoints();
		testAdapter();
		testCreateDevice();
		testDefaultsAndState();
		testResourcesAndReferences();
		testPrivateData();
		testPrivateDataReleaseOrder();
		testForeignResources();
		testStreams();
		testOutOfMemory();
		testDefaultBudget();
		testBudgetPolicy();
		testHandWorked();
		testLocks();
		testLockRects();
		testResetAndRenderTargets();
		testReset();
		testShadersAndDraws();
		testSwapChain();
		testD3dx();
		testD3dxFiles();
		testMutationSurvivors();
		testHostileFiles();
		testAssembler();
	}
	else if (mode == "--composite" && !golden.empty())
		runComposite(golden);
#if defined(RTS_D3D8_SHIM_TEST_GL)
	else if (mode == "--composite-gl" && !golden.empty())
	{
		if (runCompositeGL(golden) == 77)
			return 77;
	}
#endif
	else if (mode == "--wrapper")
		runWrapperSequence();
	else if (mode == "--inject")
		s_failures += runInjection();
	else if (mode == "--inject-fresh")
		s_failures += runFreshFontScenario();
	else
	{
		std::printf("usage: native_d3d8_shim_test --unit | --composite --golden FILE | --wrapper | --inject | --inject-fresh\n");
		return 2;
	}
	std::printf("%s: %d failure(s)\n", s_failures ? "FAIL" : "ok", s_failures);
	// A scenario that could not run (the fresh-process one where this program
	// cannot find itself, batch 41c): the test is skipped, not passed.
	if (s_failures == 0 && (mode == "--inject" || mode == "--inject-fresh") && injectionSkipped())
	{
		std::printf("SKIP: a scenario could not run here (above)\n");
		return 77;
	}
	return s_failures ? 1 : 0;
}
