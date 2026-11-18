// The real renderer over the D3D8 shim: a retail model drawn by WW3D2 itself
// (WW3D::Init, Set_Render_Device, WW3DAssetManager, a SimpleSceneClass with a
// light, a CameraClass, WW3D::Begin_Render / Render / End_Render, Present),
// DX8Wrapper over the shim over a recorded software device, the model and
// its texture read from the retail archives through the engine's file
// system (W3DFileSystem over TheFileSystem, as the game reads them). The same
// model is also rendered the synthetic way (retail_render.cpp, whose pins
// native_retail_<game>_render checks) in the same process, and the two are
// compared: draws, render and stage states, transforms, lights and
// material, the command streams, the images. Tests/Native/retail_render.sh
// runs it isolated (bwrap; the install is only read):
//
//   native_ww3d2_render_test --data INSTALL --run RUNDIR --model NAME --golden FILE --key retail_<game>_NAME --out DIR [--update]
//
// (retail_render.sh's arguments.) The pins in FILE: retail_<game>_ww3d2_NAME
// (the real path's image and stream; --update rewrites it) and
// retail_<game>_NAME (the synthetic render's, which must still hold here).
// Checked independently of the pins: the device and the model load, the
// texture is created from the file's DXT data, each mesh is one indexed
// triangle-list draw of its triangle count, culled clockwise, nothing
// refused or outside the emulated set, the silhouette agrees with the
// synthetic one (same geometry and camera), the model shows the texture's
// colours, and the back buffer stays the clear colour outside it. DIR gets
// both images, both streams and the comparison (KEY.diff.txt).
// docs/renderer-backend-design.md, section 9.

#include <windows.h>

#include "assetmgr.h"
#include "camera.h"
#include "dx8wrapper.h"
#include "light.h"
#include "rendobj.h"
#include "scene.h"
#include "texture.h"
#include "texturefilter.h"
#include "textureloader.h"
#include "ww3d.h"
#include "WWLib/TARGA.h"
#include "WWMath/aabox.h"
#include "WWMath/matrix3d.h"
#include "WWMath/vector2.h"
#include "WWMath/vector3.h"

#include "D3D8Shim/Shim.h"
#include "D3D8Shim/Window.h"
#include "RenderBackend/Recorder.h"
#include "RenderBackend/Software.h"

#include "retail_render.h"
#include "ww3d2_render_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{

int s_failures = 0;
std::ostringstream s_report;	// the comparison, written to KEY.diff.txt

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

/// Printed and kept for the report.
void note(const std::string &line)
{
	std::printf("     %s\n", line.c_str());
	s_report << line << "\n";
}

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...)
{
	char b[1024];
	va_list a;
	va_start(a, f);
	std::vsnprintf(b, sizeof(b), f, a);
	va_end(a);
	return b;
}

std::string hex(uint64_t v)
{
	return fmt("%016llx", (unsigned long long)v);
}

std::string lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
	return s;
}

// --- The recorded device behind the shim -------------------------------------

struct Owner
{
	std::unique_ptr<rb::Device> target;
};

/// A recorder that owns the software device it records (the shim's factory
/// hands out one rb::Device).
class OwningRecorder : private Owner, public rb::Recorder
{
public:
	explicit OwningRecorder(std::unique_ptr<rb::Device> t) : Owner{ std::move(t) }, rb::Recorder(*target) {}
	rb::SoftwareDevice *software() const { return dynamic_cast<rb::SoftwareDevice *>(target.get()); }
};

OwningRecorder *s_recorder = nullptr;	// the device CreateDevice made (the last one the factory made)
int s_devicesMade = 0;

// --- Comparison helpers ----------------------------------------------------------

/// The transforms a stream set last before its first draw, by state.
std::map<uint32_t, std::vector<float>> transformsBeforeFirstDraw(const std::vector<std::string> &lines)
{
	std::map<uint32_t, std::vector<float>> out;
	for (const std::string &l : lines)
	{
		if (l.rfind("draw", 0) == 0)
			break;
		if (l.rfind("setTransform ", 0) != 0)
			continue;
		std::istringstream ss(l.substr(13));
		uint32_t state = 0;
		ss >> state;
		std::vector<float> m;
		std::string h;
		while (ss >> h && m.size() < 16)
		{
			const uint32_t bits = uint32_t(std::stoul(h, nullptr, 16));
			float f;
			std::memcpy(&f, &bits, 4);
			m.push_back(f);
		}
		if (m.size() == 16)
			out[state] = m;
	}
	return out;
}

/// The command kinds of a stream (a line's first word) and their counts.
std::map<std::string, int> commandKinds(const std::vector<std::string> &lines)
{
	std::map<std::string, int> out;
	for (const std::string &l : lines)
	{
		if (l.empty() || l[0] == ' ')
			continue;
		std::string kind = l.substr(0, l.find(' '));
		if (kind == "RS" || kind == "TSS")
			kind += " (state)";
		++out[kind];
	}
	return out;
}

std::string transformName(uint32_t s)
{
	if (s == rb::TS_VIEW)
		return "VIEW";
	if (s == rb::TS_PROJECTION)
		return "PROJECTION";
	if (s == rb::TS_WORLD)
		return "WORLD";
	if (s >= rb::TS_TEXTURE0 && s <= rb::TS_TEXTURE7)
		return fmt("TEXTURE%u", s - rb::TS_TEXTURE0);
	return fmt("%u", s);
}

std::string matrixText(const std::vector<float> &m)
{
	std::string s;
	for (int r = 0; r < 4; ++r)
		s += fmt("%s[% .5f % .5f % .5f % .5f]", r ? " " : "", m[r * 4], m[r * 4 + 1], m[r * 4 + 2], m[r * 4 + 3]);
	return s;
}

std::string fvfText(uint32_t fvf)
{
	std::string s;
	const uint32_t pos = fvf & 0x00e;
	s += pos == 0x002 ? "XYZ" : pos == 0x004 ? "XYZRHW" : fmt("POS(%x)", pos);
	if (fvf & 0x010) s += "|NORMAL";
	if (fvf & 0x020) s += "|PSIZE";
	if (fvf & 0x040) s += "|DIFFUSE";
	if (fvf & 0x080) s += "|SPECULAR";
	s += fmt("|TEX%u", (fvf >> 8) & 0xf);
	return s;
}

/// Pixels that are not CLEAR (RGB) in RGBA.
std::vector<bool> silhouette(const std::vector<uint8_t> &rgba, uint32_t clear)
{
	std::vector<bool> out(rgba.size() / 4);
	const uint8_t r = uint8_t(clear >> 16), g = uint8_t(clear >> 8), b = uint8_t(clear);
	for (size_t i = 0; i < out.size(); ++i)
		out[i] = !(rgba[i * 4] == r && rgba[i * 4 + 1] == g && rgba[i * 4 + 2] == b);
	return out;
}

/// The colour a stream's first clear used (0 when there is none).
uint32_t clearColor(const std::vector<std::string> &lines)
{
	for (const std::string &l : lines)
		if (l.rfind("clear ", 0) == 0)
		{
			const size_t at = l.find("color=");
			if (at != std::string::npos)
				return uint32_t(std::stoul(l.substr(at + 6, 8), nullptr, 16));
		}
	return 0;
}

/// A camera-to-world Matrix3D for W3D (looking down its -Z, Y up) at EYE
/// toward CENTER: the inverse of D3DXMatrixLookAtRH's view, with the same
/// axes (square roots only, no C library trigonometry).
Matrix3D cameraMatrix(const retail_render::View &v)
{
	auto norm = [](float a[3]) { const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); a[0] /= l, a[1] /= l, a[2] /= l; };
	float z[3] = { v.eye[0] - v.center[0], v.eye[1] - v.center[1], v.eye[2] - v.center[2] };
	norm(z);
	float x[3] = { v.up[1] * z[2] - v.up[2] * z[1], v.up[2] * z[0] - v.up[0] * z[2], v.up[0] * z[1] - v.up[1] * z[0] };
	norm(x);
	const float y[3] = { z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0] };
	Matrix3D m(true);
	for (int i = 0; i < 3; ++i)
	{
		m[i][0] = x[i];
		m[i][1] = y[i];
		m[i][2] = z[i];
		m[i][3] = v.eye[i];
	}
	return m;
}

/// A directional light's transform whose Z axis is DIR (D3D's light
/// direction: DX8Wrapper::Set_Light_Environment passes -(-Z)).
Matrix3D lightMatrix(const float dir[3])
{
	float z[3] = { dir[0], dir[1], dir[2] };
	const float l = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
	z[0] /= l, z[1] /= l, z[2] /= l;
	// Any X perpendicular to Z: Z x (0, 0, 1) normalized (Z is not vertical).
	float x[3] = { z[1], -z[0], 0 };
	const float lx = std::sqrt(x[0] * x[0] + x[1] * x[1]);
	x[0] /= lx, x[1] /= lx;
	const float y[3] = { z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0] };
	Matrix3D m(true);
	for (int i = 0; i < 3; ++i)
	{
		m[i][0] = x[i];
		m[i][1] = y[i];
		m[i][2] = z[i];
		m[i][3] = 0;
	}
	return m;
}

std::string colorText(const D3DCOLORVALUE &c)
{
	return fmt("(%.3f %.3f %.3f %.3f)", c.r, c.g, c.b, c.a);
}

const char *pinValue(const std::string &golden, const std::string &key, std::string &image, std::string &stream)
{
	std::ifstream in(golden);
	std::string line;
	while (std::getline(in, line))
	{
		std::istringstream ss(line);
		std::string k;
		if (ss >> k && k == key)
			ss >> image >> stream;
	}
	return image.empty() ? nullptr : image.c_str();
}

bool updatePin(const std::string &golden, const std::string &key, const std::string &image, const std::string &stream)
{
	std::vector<std::string> keep;
	{
		std::ifstream in(golden);
		std::string line;
		while (std::getline(in, line))
			if (line.rfind(key + " ", 0) != 0)
				keep.push_back(line);
	}
	std::ofstream o(golden);
	for (const std::string &l : keep)
		o << l << "\n";
	o << key << " " << image << " " << stream << "\n";
	return bool(o);
}

bool writeLines(const std::string &path, const std::vector<std::string> &lines)
{
	FILE *f = rb::createNew(path.c_str(), false);
	if (!f)
		return false;
	for (const std::string &l : lines)
		std::fprintf(f, "%s\n", l.c_str());
	return std::fclose(f) == 0;
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	std::string data, run, model, golden, key, out;
	bool update = false;
	for (int i = 1; i < argc; ++i)
	{
		const std::string a = argv[i];
		if (a == "--update")
			update = true;
		else if (i + 1 < argc)
		{
			if (a == "--data") data = argv[++i];
			else if (a == "--run") run = argv[++i];
			else if (a == "--model") model = argv[++i];
			else if (a == "--golden") golden = argv[++i];
			else if (a == "--key") key = argv[++i];
			else if (a == "--out") out = argv[++i];
		}
	}
	// KEY names the synthetic render's pin (retail_<game>_NAME, as retail_render.sh
	// passes it); the real path's pin is retail_<game>_ww3d2_NAME.
	const std::string synKeyArg = key;
	if (key.rfind("retail_", 0) == 0 && key.size() > 7 && key.find('_', 7) != std::string::npos)
		key = key.substr(0, key.find('_', 7) + 1) + "ww3d2_" + key.substr(key.find('_', 7) + 1);
	if (data.empty() || run.empty() || model.empty() || golden.empty() || key.empty() || out.empty() || key == synKeyArg)
	{
		std::printf("usage: native_ww3d2_render_test --data INSTALL --run RUNDIR --model NAME --golden FILE --key KEY --out DIR [--update]\n");
		return 2;
	}
	std::error_code ec;
	const fs::path install = fs::canonical(data, ec);
	const fs::path runDir = fs::canonical(run, ec);
	if (ec || !fs::is_directory(install) || !fs::is_directory(runDir) || runDir == install)
	{
		std::printf("FAIL: --data and --run must be directories\n");
		return 2;
	}
	// The archives, linked into the run directory (only the links are written),
	// as native_retail_render_test does.
	auto linkArchives = [&](const fs::path &from, const fs::path &to) {
		int n = 0;
		fs::create_directories(to, ec);
		for (const fs::directory_entry &e : fs::directory_iterator(from, ec))
			if (e.is_regular_file() && lower(e.path().extension().string()) == ".big")
			{
				fs::create_symlink(e.path(), to / e.path().filename(), ec);
				n += ec ? 0 : 1;
			}
		return n;
	};
	const fs::path overlay = runDir / "install", base = runDir / "base";
	const int archives = linkArchives(install, overlay);
	const int baseArchives = fs::is_directory(install / "ZH_Generals", ec) ? linkArchives(install / "ZH_Generals", base) : 0;
	std::printf("ww3d2 render: %d archive(s) linked from %s, %d from its ZH_Generals\n", archives, install.c_str(), baseArchives);
	if (archives == 0)
	{
		std::printf("FAIL: no archives in %s\n", install.c_str());
		return 1;
	}
	check(ww3d2_render::engineInit(overlay.string(), baseArchives > 0 ? base.string() : std::string()),
		"the engine's file systems and W3DFileSystem are up");
	const std::string game = key.rfind("retail_zh_", 0) == 0 ? "zh" : "generals";
	const uint32_t kSize = retail_render::kSize;

	// --- 1. The synthetic render, as native_retail_<game>_render pins it -------
	retail_render::Synthetic syn;
	check(retail_render::renderSynthetic(model, syn), "the synthetic render of " + model + " (retail_render.cpp) runs here");
	{
		std::string image, stream;
		const std::string synKey = "retail_" + game + "_" + model;
		pinValue(golden, synKey, image, stream);
		check(!image.empty() && image == hex(syn.imageHash) && stream == hex(syn.streamHash),
			"the synthetic render here equals its pin (" + synKey + ")");
	}
	if (syn.meshes.empty())
	{
		std::printf("FAIL (%d failure(s))\n", s_failures + 1);
		return 1;
	}

	// --- 2. The real renderer ---------------------------------------------------
	d3d8shim::Config config = d3d8shim::config();
	// The budget the shim's own factory would give (D3D8Shim/Budget.h: a share
	// of the host's available memory within the floor and the ceiling, or
	// RTS_D3D8_SHIM_BUDGET_MIB), not the ceiling: the engine's devices get the
	// policy's budget, so this one does too.
	const uint64_t budget = d3d8shim::softwareBudgetNow(config);
	std::printf("software budget %.0f MiB (available %.0f MiB)\n", double(budget) / 1048576.0,
		double(d3d8shim::availableMemory()) / 1048576.0);
	if (const char *env = std::getenv("RTS_D3D8_SHIM_BUDGET_MIB"))
		check(budget == uint64_t(std::strtoull(env, nullptr, 10)) << 20,
			std::string("the software budget is RTS_D3D8_SHIM_BUDGET_MIB's ") + env + " MiB");
	config.adapterWidth = kSize;
	config.adapterHeight = kSize;
	config.factory = [budget](const rb::PresentParams &params) -> std::unique_ptr<rb::Device> {
		std::unique_ptr<rb::Device> sw = d3d8shim::softwareBackend(params, budget);
		if (!sw)
			return nullptr;
		std::unique_ptr<OwningRecorder> r(new OwningRecorder(std::move(sw)));
		s_recorder = r.get();
		++s_devicesMade;
		return r;
	};
	d3d8shim::setConfig(config);

	const HWND window = d3d8shim::createWindow(int(kSize), int(kSize));
	check(window != nullptr, "a native window of the frame's size");
	check(WW3D::Init(window) == WW3D_ERROR_OK, "WW3D::Init (DX8Wrapper::Init: D3D8.DLL, Direct3DCreate8, the adapter)");
	// W3DDisplay::init's settings.
	WW3D::Set_Prelit_Mode(WW3D::PRELIT_MODE_LIGHTMAP_MULTI_PASS);
	WW3D::Set_Collision_Box_Display_Mask(0x00);
	WW3D::Enable_Static_Sort_Lists(true);
	WW3D::Set_Thumbnail_Enabled(false);
	WW3D::Set_Screen_UV_Bias(TRUE);
	const int adapterDevices = s_devicesMade;
	check(WW3D::Set_Render_Device(0, int(kSize), int(kSize), 32, 1, true) == WW3D_ERROR_OK,
		"WW3D::Set_Render_Device (CreateDevice, windowed, 32 bits)");
	check(s_devicesMade == adapterDevices + 1 && s_recorder != nullptr, "CreateDevice made one recorded software device");
	WW3D::Set_Texture_Bitdepth(32);
	{
		d3d8shim::WindowState ws;
		const bool known = d3d8shim::windowState(window, ws);
		check(known && ws.width == int(kSize) && ws.height == int(kSize),
			fmt("the window keeps the resolution's client size (%dx%d)", ws.width, ws.height));
	}

	WW3DAssetManager *assets = new WW3DAssetManager;
	assets->Set_WW3D_Load_On_Demand(true);
	RenderObjClass *robj = assets->Create_Render_Obj(model.c_str());
	check(robj != nullptr, "WW3DAssetManager::Create_Render_Obj(\"" + model + "\") loads the model through W3DFileSystem");

	// The scene: the synthetic render's camera (the same box, so the same
	// view), its light direction and colours as a W3D light environment.
	float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
	for (const retail_render::Synthetic::MeshInfo &m : syn.meshes)
		for (int k = 0; k < 3; ++k)
			lo[k] = std::min(lo[k], m.min[k]), hi[k] = std::max(hi[k], m.max[k]);
	const retail_render::View view = retail_render::viewFor(lo, hi);
	SimpleSceneClass *scene = new SimpleSceneClass;
	scene->Set_Ambient_Light(Vector3(64.0f / 255.0f, 64.0f / 255.0f, 64.0f / 255.0f));
	LightClass *sun = new LightClass(LightClass::DIRECTIONAL);
	sun->Set_Diffuse(Vector3(0.85f, 0.85f, 0.8f));
	sun->Set_Ambient(Vector3(0, 0, 0));
	const float sunDir[3] = { -0.4f, 0.5f, -0.77f };
	sun->Set_Transform(lightMatrix(sunDir));
	// Zero Hour's SimpleSceneClass lights through a light environment, which
	// takes a directional light's direction from its transform (its Z axis);
	// Generals' sets scene lights with DX8Wrapper::Set_Light(LightClass),
	// which takes the spot direction (world space). The same direction both ways.
	{
		const float l = std::sqrt(sunDir[0] * sunDir[0] + sunDir[1] * sunDir[1] + sunDir[2] * sunDir[2]);
		sun->Set_Spot_Direction(Vector3(sunDir[0] / l, sunDir[1] / l, sunDir[2] / l));
	}
	scene->Add_Render_Object(sun);
	if (robj)
		scene->Add_Render_Object(robj);
	CameraClass *camera = new CameraClass;
	camera->Set_Transform(cameraMatrix(view));
	camera->Set_View_Plane(Vector2(-view.tanHalfFov, -view.tanHalfFov), Vector2(view.tanHalfFov, view.tanHalfFov));
	camera->Set_Clip_Planes(view.zn, view.zf);
	camera->Set_Viewport(Vector2(0, 0), Vector2(1, 1));

	WW3D::Sync(true);
	check(WW3D::Begin_Render(true, true, Vector3(48.0f / 255.0f, 64.0f / 255.0f, 80.0f / 255.0f)) == WW3D_ERROR_OK, "WW3D::Begin_Render");
	check(WW3D::Render(scene, camera) == WW3D_ERROR_OK, "WW3D::Render(scene, camera)");
	check(WW3D::End_Render(true) == WW3D_ERROR_OK, "WW3D::End_Render (Present)");

	// The state the device holds after the frame (lights, material): what the
	// mesh's draw used, there being one mesh and nothing drawn after it.
	IDirect3DDevice8 *d3d = DX8Wrapper::_Get_D3D_Device8();
	D3DMATERIAL8 material = {};
	const bool haveMaterial = d3d && d3d->GetMaterial(&material) == D3D_OK;
	std::vector<std::string> lightText;
	D3DLIGHT8 light0 = {};
	for (DWORD i = 0; d3d && i < 4; ++i)
	{
		BOOL on = FALSE;
		D3DLIGHT8 l = {};
		if (d3d->GetLightEnable(i, &on) == D3D_OK && on && d3d->GetLight(i, &l) == D3D_OK && i == 0)
			light0 = l;
		if (on && (i != 0 || light0.Type != 0))
			lightText.push_back(fmt("light %u: type %d diffuse %s specular %s ambient %s direction (%.4f %.4f %.4f)", i, int(l.Type),
				colorText(l.Diffuse).c_str(), colorText(l.Specular).c_str(), colorText(l.Ambient).c_str(), l.Direction.x,
				l.Direction.y, l.Direction.z));
	}

	OwningRecorder *rec = s_recorder;
	std::vector<uint8_t> rgba(size_t(kSize) * kSize * 4);
	bool readOk = false;
	if (rec)
		readOk = rec->readPixels(rec->renderTarget(), rgba.data(), kSize, kSize);
	check(readOk, "the frame reads back from the render target");
	const uint64_t imageHash = rb::imageHash(rgba.data(), kSize, kSize);
	const uint64_t streamHash = rec ? rec->hash() : 0;
	const std::vector<std::string> lines = rec ? rec->lines() : std::vector<std::string>();
	const std::vector<rb::DrawRecord> draws = rec ? rec->draws() : std::vector<rb::DrawRecord>();
	const rb::SoftwareStats stats = rec && rec->software() ? rec->software()->stats() : rb::SoftwareStats{};

	// A second frame, not pinned: the same scene with WW3D's trilinear filter
	// (W3DDisplay sets the filter from GlobalData; this harness keeps WW3D's
	// default for the pinned frame), to attribute the residual to sampling.
	std::vector<uint8_t> trilinear(rgba.size());
	bool trilinearOk = false;
	WW3D::Set_Texture_Filter(TextureFilterClass::TEXTURE_FILTER_TRILINEAR);
	if (rec && WW3D::Begin_Render(true, true, Vector3(48.0f / 255.0f, 64.0f / 255.0f, 80.0f / 255.0f)) == WW3D_ERROR_OK
		&& WW3D::Render(scene, camera) == WW3D_ERROR_OK && WW3D::End_Render(true) == WW3D_ERROR_OK)
		trilinearOk = rec->readPixels(rec->renderTarget(), trilinear.data(), kSize, kSize);
	check(trilinearOk, "a second frame with WW3D's trilinear texture filter renders");

	// --- 3. The comparison ---------------------------------------------------------
	note("== " + key + ": the real WW3D2 path against the synthetic render (" + "retail_" + game + "_" + model + ")");
	note(fmt("draws: synthetic %zu, real %zu", syn.draws.size(), draws.size()));
	for (size_t i = 0; i < draws.size(); ++i)
	{
		const rb::DrawRecord &r = draws[i];
		note(fmt("  real draw %zu: %s%s %s count=%u vertices=%u fvf=%s stride=%u", i, r.indexed ? "indexed " : "",
			r.userPointer ? "user-pointer" : "", rb::primitiveTypeName(r.type), r.primitiveCount, r.vertexCount, fvfText(r.fvf).c_str(),
			r.stride));
	}
	for (size_t i = 0; i < syn.draws.size(); ++i)
	{
		const rb::DrawRecord &r = syn.draws[i];
		note(fmt("  synthetic draw %zu: %s%s count=%u vertices=%u fvf=%s stride=%u", i, r.indexed ? "indexed " : "",
			rb::primitiveTypeName(r.type), r.primitiveCount, r.vertexCount, fvfText(r.fvf).c_str(), r.stride));
	}
	// The textures: what each stream created.
	for (const std::string &l : lines)
		if (l.rfind("createTexture", 0) == 0)
			note("  real " + l);
	// States at the first draw of each (each differing one, with both values,
	// is also checked below against the batch 35 measurement).
	std::vector<std::string> stateDiffs;
	if (!draws.empty() && !syn.draws.empty())
	{
		const rb::DrawRecord &a = syn.draws.front(), &b = draws.front();
		int differ = 0;
		for (uint32_t s = 0; s < rb::RS_COUNT; ++s)
			if (a.renderStates[s] != b.renderStates[s])
			{
				note(fmt("  RS %-24s synthetic %-10u real %u", rb::renderStateName(s), a.renderStates[s], b.renderStates[s]));
				stateDiffs.push_back(fmt("RS %s %u %u", rb::renderStateName(s), a.renderStates[s], b.renderStates[s]));
				++differ;
			}
		note(fmt("render states differing at the first draw: %d", differ));
		differ = 0;
		for (uint32_t t = 0; t < rb::MAX_TEXTURE_STAGES; ++t)
			for (uint32_t s = 0; s < rb::TSS_COUNT; ++s)
				if (a.stageStates[t][s] != b.stageStates[t][s])
				{
					const bool op = s == rb::TSS_COLOROP || s == rb::TSS_ALPHAOP;
					note(fmt("  TSS %u %-22s synthetic %-14s real %s", t, rb::textureStageStateName(s),
						op ? rb::textureOpName(a.stageStates[t][s]) : fmt("%u", a.stageStates[t][s]).c_str(),
						op ? rb::textureOpName(b.stageStates[t][s]) : fmt("%u", b.stageStates[t][s]).c_str()));
					stateDiffs.push_back(fmt("TSS %u %s %u %u", t, rb::textureStageStateName(s), a.stageStates[t][s], b.stageStates[t][s]));
					++differ;
				}
		note(fmt("stage states differing at the first draw: %d", differ));
		note(fmt("textures bound at the first draw: synthetic stage 0 %s, real stage 0 %s, real stage 1 %s", a.textures[0].valid() ? "yes" : "no",
			b.textures[0].valid() ? "yes" : "no", b.textures[1].valid() ? "yes" : "no"));
	}
	// Transforms set before the first draw.
	{
		const auto ta = transformsBeforeFirstDraw(syn.lines), tb = transformsBeforeFirstDraw(lines);
		std::set<uint32_t> all;
		for (const auto &t : ta)
			all.insert(t.first);
		for (const auto &t : tb)
			all.insert(t.first);
		for (uint32_t s : all)
		{
			const auto ia = ta.find(s), ib = tb.find(s);
			note("  transform " + transformName(s) + ": synthetic " + (ia == ta.end() ? std::string("(identity, not set)") : matrixText(ia->second)));
			note("  transform " + transformName(s) + ": real      " + (ib == tb.end() ? std::string("(identity, not set)") : matrixText(ib->second)));
			if (ia != ta.end() && ib != tb.end())
			{
				float worst = 0;
				for (int k = 0; k < 16; ++k)
					worst = std::max(worst, std::fabs(ia->second[k] - ib->second[k]));
				note(fmt("    largest element difference %.3g", worst));
			}
		}
	}
	note("synthetic lighting: material diffuse/ambient (1 1 1 1), source MATERIAL; ambient ff404040; light 0 directional diffuse (0.85 0.85 0.8) "
		"direction (-0.4 0.5 -0.77), no specular");
	if (haveMaterial)
		note("real material after the frame: diffuse " + colorText(material.Diffuse) + " ambient " + colorText(material.Ambient) + " specular " +
			colorText(material.Specular) + " emissive " + colorText(material.Emissive) + fmt(" power %.3f", material.Power));
	for (const std::string &l : lightText)
		note("real " + l);
	// The streams by command.
	{
		const auto ka = commandKinds(syn.lines), kb = commandKinds(lines);
		std::set<std::string> all;
		for (const auto &k : ka)
			all.insert(k.first);
		for (const auto &k : kb)
			all.insert(k.first);
		note(fmt("stream lines: synthetic %zu, real %zu", syn.lines.size(), lines.size()));
		for (const std::string &k : all)
		{
			const auto ia = ka.find(k), ib = kb.find(k);
			note(fmt("  %-22s synthetic %4d real %4d", k.c_str(), ia == ka.end() ? 0 : ia->second, ib == kb.end() ? 0 : ib->second));
		}
	}
	// The images.
	const uint32_t synClear = clearColor(syn.lines) & 0xffffff, realClear = clearColor(lines) & 0xffffff;
	note(fmt("clear colour: synthetic %06x, real %06x", synClear, realClear));
	const std::vector<bool> sa = silhouette(syn.rgba, synClear), sb = silhouette(rgba, realClear);
	uint32_t both = 0, either = 0, onlySyn = 0, onlyReal = 0, differ = 0;
	double sum[3] = {}, sumSyn[3] = {};
	std::set<uint32_t> colours;
	uint32_t channelDiff = 0;
	for (size_t i = 0; i < sa.size(); ++i)
	{
		both += sa[i] && sb[i];
		either += sa[i] || sb[i];
		onlySyn += sa[i] && !sb[i];
		onlyReal += !sa[i] && sb[i];
		differ += std::memcmp(&syn.rgba[i * 4], &rgba[i * 4], 3) != 0;
		if (sb[i])
		{
			for (int c = 0; c < 3; ++c)
				sum[c] += rgba[i * 4 + c];
			colours.insert(uint32_t(rgba[i * 4]) << 16 | uint32_t(rgba[i * 4 + 1]) << 8 | rgba[i * 4 + 2]);
		}
		if (sa[i])
			for (int c = 0; c < 3; ++c)
				sumSyn[c] += syn.rgba[i * 4 + c];
		if (sa[i] && sb[i])
			for (int c = 0; c < 3; ++c)
				channelDiff = std::max<uint32_t>(channelDiff, uint32_t(std::abs(int(syn.rgba[i * 4 + c]) - int(rgba[i * 4 + c]))));
	}
	const uint32_t synCovered = uint32_t(std::count(sa.begin(), sa.end(), true)), realCovered = uint32_t(std::count(sb.begin(), sb.end(), true));
	const double iou = either ? double(both) / either : 0.0;
	note(fmt("model pixels: synthetic %u, real %u; both %u, only synthetic %u, only real %u; silhouette IoU %.4f", synCovered, realCovered,
		both, onlySyn, onlyReal, iou));
	note(fmt("pixels differing in colour: %u of %u; largest channel difference where both show the model: %u", differ, kSize * kSize,
		channelDiff));
	if (realCovered && synCovered)
		note(fmt("mean model colour (RGB): synthetic (%.1f %.1f %.1f), real (%.1f %.1f %.1f); distinct real model colours %zu",
			sumSyn[0] / synCovered, sumSyn[1] / synCovered, sumSyn[2] / synCovered, sum[0] / realCovered, sum[1] / realCovered,
			sum[2] / realCovered, colours.size()));
	{
		uint32_t triDiffer = 0, triWorst = 0, alphaInside = 0, alphaOutside = 0;
		std::map<std::pair<int, int>, int> alphaPairs;
		for (size_t i = 0; trilinearOk && i < sa.size(); ++i)
		{
			triDiffer += std::memcmp(&syn.rgba[i * 4], &trilinear[i * 4], 3) != 0;
			for (int c = 0; c < 3; ++c)
				triWorst = std::max<uint32_t>(triWorst, uint32_t(std::abs(int(syn.rgba[i * 4 + c]) - int(trilinear[i * 4 + c]))));
			if (syn.rgba[i * 4 + 3] != trilinear[i * 4 + 3])
			{
				(sa[i] ? alphaInside : alphaOutside) += 1;
				++alphaPairs[{ syn.rgba[i * 4 + 3], trilinear[i * 4 + 3] }];
			}
		}
		note(fmt("trilinear frame alpha: %u model pixels and %u others differ from the synthetic image's", alphaInside, alphaOutside));
		for (const auto &p : alphaPairs)
			note(fmt("  alpha synthetic %d, real %d: %d pixels", p.first.first, p.first.second, p.second));
		note(fmt("with WW3D's trilinear filter (second frame, not pinned): pixels differing %u, largest channel difference %u", triDiffer,
			triWorst));
		// The synthetic render samples trilinearly (MIPFILTER LINEAR): with the
		// same sampling the real path gives its image exactly in RGB, and in
		// alpha where the model is; the background's alpha is the clear's
		// (WW3D::Begin_Render clears alpha to 0, the synthetic render to 255).
		check(trilinearOk && triDiffer == 0, "with WW3D's trilinear filter the real path's image equals the synthetic image exactly (RGB)");
		check(trilinearOk && alphaInside == 0 && (alphaPairs.empty() || (alphaPairs.size() == 1 && alphaPairs.begin()->first == std::make_pair(255, 0))),
			"and in alpha on the model; elsewhere only the clear's alpha differs (255 synthetic, 0 WW3D)");
	}
	note(fmt("real stats: %u draw(s), %u triangles submitted, %u culled, %u clipped, %u rasterized, %u pixels written; invalid draws %u, "
		"unsupported draws %u, unsupported states %u, budget refusals %u",
		stats.draws, stats.trianglesSubmitted, stats.trianglesCulled, stats.trianglesClipped, stats.trianglesRasterized, stats.pixelsWritten,
		stats.invalidDraws, stats.unsupportedDraws, stats.unsupportedStates, stats.budgetRefusals));
	note(fmt("synthetic stats: %u draw(s), %u triangles submitted, %u culled, %u rasterized, %u pixels written", syn.stats.draws,
		syn.stats.trianglesSubmitted, syn.stats.trianglesCulled, syn.stats.trianglesRasterized, syn.stats.pixelsWritten));

	// --- 4. Checks independent of the pins --------------------------------------------
	uint32_t meshTriangles = 0;
	for (const retail_render::Synthetic::MeshInfo &m : syn.meshes)
		meshTriangles += m.triangles;
	uint32_t drawnTriangles = 0;
	bool drawsOk = !draws.empty();
	for (const rb::DrawRecord &r : draws)
	{
		drawnTriangles += r.primitiveCount;
		drawsOk = drawsOk && r.indexed && r.type == rb::PT_TRIANGLELIST && r.textures[0].valid() && r.renderStates[rb::RS_CULLMODE] == rb::CULL_CW
			&& r.renderStates[rb::RS_ZENABLE] != 0;
	}
	check(drawsOk && draws.size() == syn.meshes.size() && drawnTriangles == meshTriangles,
		fmt("one indexed, textured, clockwise-culled, depth-tested triangle-list draw per mesh with its triangles (%u of %u)", drawnTriangles,
			meshTriangles));
	bool textureMade = false;
	for (const std::string &l : lines)
		if (l.rfind("createTexture 2D 32x32", 0) == 0 && l.find("DXT5") != std::string::npos)
			textureMade = true;
	check(textureMade, "the texture is created from the file's DXT5 data (TextureLoader through W3DFileSystem)");
	check(stats.invalidDraws == 0 && stats.unsupportedDraws == 0 && stats.unsupportedStates == 0 && stats.budgetRefusals == 0
		&& stats.allocationFailures == 0, "nothing refused or outside the emulated set");
	check(stats.trianglesCulled > 0 && stats.trianglesRasterized > 0
		&& stats.trianglesCulled + stats.trianglesClipped + stats.trianglesRasterized == stats.trianglesSubmitted,
		"back faces are culled and the rest rasterized");
	// DX8Wrapper::Set_Light_Environment writes the light's colour through a
	// Vector3 reference into a zeroed D3DLIGHT8: with type-based aliasing
	// that store can be lost (batch 35; the renderer is built
	// -fno-strict-aliasing natively, as MinGW builds are).
	check(light0.Type == D3DLIGHT_DIRECTIONAL && light0.Diffuse.r == 0.85f && light0.Diffuse.g == 0.85f && light0.Diffuse.b == 0.8f,
		fmt("the D3D light carries the light environment's diffuse colour (0.85 0.85 0.8): (%.3f %.3f %.3f)", light0.Diffuse.r,
			light0.Diffuse.g, light0.Diffuse.b));
	check(realClear == synClear, "the clear colour is the synthetic render's");
	check(iou >= 0.95, fmt("the silhouette agrees with the synthetic one (same geometry and camera): IoU %.4f >= 0.95", iou));
	check(colours.size() >= 32, fmt("the model shows the texture's colours (%zu distinct colours >= 32)", colours.size()));
	check(onlyReal * 100 <= realCovered * 3, fmt("the real path draws nothing the synthetic does not (%u pixels outside, at most 3%%)", onlyReal));
	// The same work for the rasterizer as the synthetic render's.
	check(stats.draws == syn.stats.draws && stats.trianglesSubmitted == syn.stats.trianglesSubmitted
			&& stats.trianglesCulled == syn.stats.trianglesCulled && stats.trianglesClipped == 0
			&& stats.trianglesRasterized == syn.stats.trianglesRasterized && stats.pixelsWritten == syn.stats.pixelsWritten,
		fmt("the statistics equal the synthetic render's (%u draw(s), %u submitted, %u culled, %u rasterized, %u pixels)", stats.draws,
			stats.trianglesSubmitted, stats.trianglesCulled, stats.trianglesRasterized, stats.pixelsWritten));
	// The states that differ from the synthetic render at the draw, with both
	// values: batch 35's measurement (headless-milestone.md); any change in
	// what DX8Wrapper sets fails here until the table is looked at again.
	{
		static const char *const expected[] = { "RS FOGEND 1065353216 1148846080", "RS RANGEFOGENABLE 0 1", "RS AMBIENT 4282400832 4210752",
			"RS FOGVERTEXMODE 0 3", "RS NORMALIZENORMALS 1 0", "RS SPECULARMATERIALSOURCE 2 0", "TSS 0 ALPHAOP 2 4", "TSS 0 ALPHAARG2 1 0",
			"TSS 0 BUMPENVMAT00 0 1065353216", "TSS 0 BUMPENVMAT11 0 1065353216", "TSS 0 MIPFILTER 2 1", "TSS 1 TEXCOORDINDEX 1 0",
			"TSS 1 BUMPENVLSCALE 0 1065353216" };
		const std::vector<std::string> want(std::begin(expected), std::end(expected));
		std::string got;
		for (const std::string &d : stateDiffs)
			got += (got.empty() ? "" : "; ") + d;
		check(stateDiffs == want, "the 6 render and 7 stage states that differ at the draw are batch 35's, with their values: " + got);
	}

	// --- 5. Outputs and pins ------------------------------------------------------------
	fs::create_directories(out, ec);
	const std::string synKey = "retail_" + game + "_" + model;
	check(rb::writePpm((out + "/" + key + ".ppm").c_str(), rgba.data(), kSize, kSize), "the real-path image is written");
	check(rb::writePpm((out + "/" + synKey + ".ppm").c_str(), syn.rgba.data(), kSize, kSize), "the synthetic image is written");
	check(writeLines(out + "/" + key + ".stream.txt", lines), "the real-path stream (the pinned frame) is written");
	check(writeLines(out + "/" + synKey + ".stream.txt", syn.lines), "the synthetic stream is written");
	{
		FILE *f = rb::createNew((out + "/" + key + ".diff.txt").c_str(), false);
		check(f && std::fputs(s_report.str().c_str(), f) >= 0 && std::fclose(f) == 0, "the comparison is written");
	}
	const std::string image = hex(imageHash), stream = hex(streamHash);
	std::printf("     %s: image %s stream %s\n", key.c_str(), image.c_str(), stream.c_str());
	if (update)
	{
		check(updatePin(golden, key, image, stream), "the pin is updated");
		std::printf("     updated %s\n", golden.c_str());
	}
	else
	{
		std::string pinnedImage, pinnedStream;
		pinValue(golden, key, pinnedImage, pinnedStream);
		check(!pinnedImage.empty(), "the golden file pins " + key);
		check(pinnedImage == image, "the real-path image hash equals the pin");
		check(pinnedStream == stream, "the real-path command stream hash equals the pin");
	}

	// --- 5b. Retail Targa textures (batch 35b) -----------------------------------------
	// Uncompressed textures come through Targa (TextureLoader): with WWLib's
	// TARGA.h declaring its 32-bit file fields long, Targa::Open read 34
	// bytes of a 26-byte footer and every .tga came up as the missing
	// texture. Read here through W3DFileSystem (the archives), once by Targa
	// itself and once by WW3D's texture loader; after the pins (the stream's
	// hash was taken above).
	{
		struct Tga
		{
			const char *name;
			int size, depth;
		};
		const std::vector<Tga> tgas = game == "zh"
			? std::vector<Tga>{ { "zhca_abair.tga", 64, 32 }, { "zhca_aihero3.tga", 64, 24 }, { "zhca_aimissletm.tga", 32, 32 } }
			: std::vector<Tga>{ { "caust00.tga", 64, 32 }, { "caust01.tga", 64, 32 } };
		for (const Tga &t : tgas)
		{
			Targa targa;
			const long error = targa.Load(t.name, TGAF_IMAGE, false);
			bool opaque = false;
			if (error == 0 && targa.GetImage())
				for (int i = 0; i < t.size * t.size * t.depth / 8 && !opaque; ++i)
					opaque = targa.GetImage()[i] != 0;
			check(error == 0 && targa.Header.Width == t.size && targa.Header.Height == t.size && targa.Header.PixelDepth == t.depth && opaque,
				fmt("Targa::Load of the retail %s through the archives: %dx%d, %d bits (error %ld)", t.name, t.size, t.size, t.depth, error));
			TextureClass *tex = assets->Get_Texture(t.name);
			if (tex)
				TextureLoader::Request_Foreground_Loading(tex);
			check(tex && tex->Is_Initialized() && !tex->Is_Missing_Texture() && tex->Get_Width() == t.size,
				fmt("WW3D's texture loader loads %s (not the missing texture), %d wide", t.name, tex ? tex->Get_Width() : 0));
			if (tex)
				tex->Release_Ref();
		}
	}

	// --- 6. Shutdown, as W3DDisplay does it -----------------------------------------------
	scene->Remove_Render_Object(sun);
	if (robj)
	{
		scene->Remove_Render_Object(robj);
		robj->Release_Ref();
	}
	sun->Release_Ref();
	scene->Release_Ref();
	camera->Release_Ref();
	assets->Free_Assets();
	delete assets;
	check(WW3D::Shutdown() == WW3D_ERROR_OK, "WW3D::Shutdown");
	check(d3d8shim::destroyWindow(window), "the window is destroyed");
	ww3d2_render::engineShutdown();
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
