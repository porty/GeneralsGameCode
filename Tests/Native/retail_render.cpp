// A retail W3D model and its texture through the render backend's software
// reference device (Tests/Native/retail_render.sh runs it, isolated, and
// checks the install is unchanged; docs/renderer-backend-design.md):
//
//   native_retail_render_test --data INSTALL --run RUNDIR --model NAME --golden FILE --key KEY --out DIR [--update]
//   native_retail_render_test --self-test-dds   (no install: a .dds that claims too many levels)
//   native_retail_render_test --data INSTALL --run RUNDIR --texture-footprint BUDGET
//
// RUNDIR (new, writable) gets "install" and "base" directories of symbolic
// links to the install's BIG archives (as native_retail_audio_test), which the
// engine's file system mounts; the install is only read. The model
// (Art/W3D/NAME.W3D) is read through TheFileSystem, its meshes parsed (W3D
// chunks: header, vertices, normals, triangles, the first material pass's
// texture stage), its texture loaded as the game's texture loader finds it
// (the .dds of the same name first, else the .tga) and uploaded as is (DXT
// blocks stay compressed; the backend decodes them), then drawn with W3D's
// conventions: a right-handed camera looking down -z, D3D's right-handed
// projection, back faces culled clockwise (ShaderClass's CULL_MODE_ENABLE),
// one directional light, the texture modulated by the lit color. Checked: the
// recorded draws (one indexed triangle list per mesh with the mesh's triangle
// and vertex counts, the texture's format and size), that culling as the game
// does removes only what the depth test would hide anyway (the image equals
// the unculled one), and the image and command stream digests against the
// pins in FILE under KEY. Images and the stream go to DIR.
//
// --texture-footprint measures what every texture in the archives (Art/Textures
// and Art/Terrain, the .dds where a .tga of the same name also exists, as the
// game's loader picks) would hold of a software device's memory budget at
// once, each created as the engine creates them through the D3D8 shim: its
// file's format (a .tga as A8R8G8B8), its full mip chain, managed. The charge
// is the software device's own (Software.h: storage plus a 16-byte-a-texel
// cache), read from memoryUsed() around each creation. A map loads a subset
// (the drawables it places and the templates marked PRELOAD), so the total
// bounds any map's; it must fit in BUDGET (the D3D8 shim's ceiling,
// d3d8shim::Config::softwareBudget, passed by the CMake test). A device's
// budget is a share of the host's available memory within that ceiling
// (D3D8Shim/Budget.h, the shim's own function, checked here): the test
// reports the memory a host needs available for every texture at once to
// fit, and this host's budget. Not counted: power-of-two rounding of
// textures whose sides are not powers of two (the review of batch 34
// measured +172 MiB for Zero Hour) and the textures outside Art/Textures and
// Art/Terrain (189 localized and map textures, +586 MiB).

#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/headless_startup.h"

#include "Common/ArchiveFileSystem.h"
#include "Common/FileSystem.h"

#include "WW3D2/w3d_file.h"
#include "WW3D2/ww3dformat.h"

#include "RenderBackend/Recorder.h"
#include "RenderBackend/Software.h"
// The shim's budget policy (no other dependency; the shim's include
// directory is not on this engine test's path: its windows.h would shadow).
#include "../../Core/Libraries/Source/RenderBackend/D3D8Shim/Include/D3D8Shim/Budget.h"

#include "retail_render.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// The formats are WW3D2's own enumerations, value for value (also checked
// under MinGW against D3D8 by native_render_backend_d3d8_values).
static_assert(uint32_t(rb::FMT_DXT5) == uint32_t(WW3D_FORMAT_DXT5) && uint32_t(rb::FMT_A8R8G8B8) == uint32_t(WW3D_FORMAT_A8R8G8B8)
	&& uint32_t(rb::FMT_COUNT) == uint32_t(WW3D_FORMAT_COUNT) && uint32_t(rb::ZFMT_D24S8) == uint32_t(WW3D_ZFORMAT_D24S8),
	"rb::Format follows WW3DFormat");

namespace
{

int s_failures = 0;

void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		++s_failures;
}

std::string lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
	return s;
}

bool readGameFile(const std::string &name, std::vector<uint8_t> &out)
{
	File *f = TheFileSystem->openFile(name.c_str(), File::READ | File::BINARY);
	if (f == nullptr)
		return false;
	const Int size = f->size();
	out.resize(size > 0 ? size_t(size) : 0);
	const Int got = size > 0 ? f->read(out.data(), size) : 0;
	f->close();
	return got == size;
}

// --- W3D ---------------------------------------------------------------------

struct Mesh
{
	std::string name;
	W3dMeshHeader3Struct header;
	std::vector<W3dVectorStruct> positions, normals;
	std::vector<W3dTriStruct> triangles;
	std::vector<W3dTexCoordStruct> uv;	// pass 0, stage 0
	std::vector<std::string> textures;
	uint32_t textureId = 0;				// pass 0, stage 0 (the first id)
};

struct Chunk
{
	uint32_t type, size;
	bool hasChildren;
	const uint8_t *data;
};

std::vector<Chunk> chunks(const uint8_t *p, size_t size)
{
	std::vector<Chunk> out;
	size_t off = 0;
	while (off + 8 <= size)
	{
		uint32_t type, raw;
		std::memcpy(&type, p + off, 4);
		std::memcpy(&raw, p + off + 4, 4);
		const uint32_t len = raw & 0x7fffffff;
		if (off + 8 + len > size)
			break;
		out.push_back(Chunk{ type, len, (raw & 0x80000000u) != 0, p + off + 8 });
		off += 8 + size_t(len);
	}
	return out;
}

template <typename T> std::vector<T> array(const Chunk &c)
{
	std::vector<T> v(c.size / sizeof(T));
	std::memcpy(v.data(), c.data, v.size() * sizeof(T));
	return v;
}

bool parseMesh(const Chunk &mesh, Mesh &m)
{
	bool header = false;
	for (const Chunk &c : chunks(mesh.data, mesh.size))
	{
		switch (c.type)
		{
		case W3D_CHUNK_MESH_HEADER3:
			if (c.size >= sizeof(W3dMeshHeader3Struct))
			{
				std::memcpy(&m.header, c.data, sizeof(m.header));
				m.name = std::string(m.header.ContainerName, strnlen(m.header.ContainerName, W3D_NAME_LEN)) + "."
					+ std::string(m.header.MeshName, strnlen(m.header.MeshName, W3D_NAME_LEN));
				header = true;
			}
			break;
		case W3D_CHUNK_VERTICES: m.positions = array<W3dVectorStruct>(c); break;
		case W3D_CHUNK_VERTEX_NORMALS: m.normals = array<W3dVectorStruct>(c); break;
		case W3D_CHUNK_TRIANGLES: m.triangles = array<W3dTriStruct>(c); break;
		case W3D_CHUNK_TEXTURES:
			for (const Chunk &t : chunks(c.data, c.size))
				if (t.type == W3D_CHUNK_TEXTURE)
					for (const Chunk &n : chunks(t.data, t.size))
						if (n.type == W3D_CHUNK_TEXTURE_NAME)
							m.textures.emplace_back(reinterpret_cast<const char *>(n.data), strnlen(reinterpret_cast<const char *>(n.data), n.size));
			break;
		case W3D_CHUNK_MATERIAL_PASS:
			if (m.uv.empty())
				for (const Chunk &s : chunks(c.data, c.size))
					if (s.type == W3D_CHUNK_TEXTURE_STAGE)
					{
						for (const Chunk &x : chunks(s.data, s.size))
						{
							if (x.type == W3D_CHUNK_TEXTURE_IDS && x.size >= 4)
								std::memcpy(&m.textureId, x.data, 4);
							else if (x.type == W3D_CHUNK_STAGE_TEXCOORDS)
								m.uv = array<W3dTexCoordStruct>(x);
						}
						break;
					}
			break;
		default:
			break;
		}
	}
	return header && m.positions.size() == m.header.NumVertices && m.triangles.size() == m.header.NumTris;
}

// --- Textures ------------------------------------------------------------------

struct TexImage
{
	rb::Format format = rb::FMT_UNKNOWN;
	uint32_t width = 0, height = 0;
	std::vector<std::vector<uint8_t>> levels;	// as stored (DXT blocks or A8R8G8B8 texels)
	std::string file;
};

bool parseDds(const std::vector<uint8_t> &f, TexImage &img)
{
	if (f.size() < 128 || std::memcmp(f.data(), "DDS ", 4) != 0)
		return false;
	auto u32 = [&](size_t o) { uint32_t v; std::memcpy(&v, f.data() + o, 4); return v; };
	img.height = u32(12);
	img.width = u32(16);
	if (img.width == 0 || img.height == 0 || img.width > 4096 || img.height > 4096)
		return false;
	// The header's count may exceed the chain its size has: take at most the chain.
	uint32_t chain = 1;
	for (uint32_t w = img.width, h = img.height; w > 1 || h > 1; ++chain)
		w = std::max(1u, w / 2), h = std::max(1u, h / 2);
	const uint32_t mips = std::min(chain, std::max(1u, u32(28)));
	const uint32_t fourcc = u32(84);
	if (fourcc == 0x31545844) img.format = rb::FMT_DXT1;
	else if (fourcc == 0x33545844) img.format = rb::FMT_DXT3;
	else if (fourcc == 0x35545844) img.format = rb::FMT_DXT5;
	else return false;
	size_t off = 128;
	for (uint32_t l = 0; l < mips; ++l)
	{
		const uint32_t w = std::max(1u, img.width >> l), h = std::max(1u, img.height >> l);
		const size_t bytes = size_t(std::max(1u, (w + 3) / 4)) * std::max(1u, (h + 3) / 4) * rb::formatBytes(img.format);
		if (off + bytes > f.size())
			break;
		img.levels.emplace_back(f.begin() + off, f.begin() + off + bytes);
		off += bytes;
	}
	return !img.levels.empty();
}

bool parseTga(const std::vector<uint8_t> &f, TexImage &img)
{
	if (f.size() < 18)
		return false;
	const uint8_t type = f[2], bpp = f[16], desc = f[17];
	const uint32_t w = f[12] | (f[13] << 8), h = f[14] | (f[15] << 8);
	if ((type != 2 && type != 10) || (bpp != 24 && bpp != 32) || w == 0 || h == 0)
		return false;
	const size_t px = bpp / 8;
	std::vector<uint8_t> raw;
	size_t off = 18 + f[0];
	if (type == 2)
	{
		if (off + size_t(w) * h * px > f.size())
			return false;
		raw.assign(f.begin() + off, f.begin() + off + size_t(w) * h * px);
	}
	else
		while (raw.size() < size_t(w) * h * px && off < f.size())
		{
			const uint8_t c = f[off++];
			const size_t n = (c & 0x7f) + 1;
			if (c & 0x80)
			{
				if (off + px > f.size())
					return false;
				for (size_t i = 0; i < n; ++i)
					raw.insert(raw.end(), f.begin() + off, f.begin() + off + px);
				off += px;
			}
			else
			{
				if (off + n * px > f.size())
					return false;
				raw.insert(raw.end(), f.begin() + off, f.begin() + off + n * px);
				off += n * px;
			}
		}
	if (raw.size() < size_t(w) * h * px)
		return false;
	img.width = w;
	img.height = h;
	img.format = rb::FMT_A8R8G8B8;
	std::vector<uint8_t> out(size_t(w) * h * 4);
	const bool topDown = (desc & 0x20) != 0;
	for (uint32_t y = 0; y < h; ++y)
		for (uint32_t x = 0; x < w; ++x)
		{
			const uint8_t *s = &raw[(size_t(topDown ? y : h - 1 - y) * w + x) * px];
			uint8_t *d = &out[(size_t(y) * w + x) * 4];
			d[0] = s[0];
			d[1] = s[1];
			d[2] = s[2];
			d[3] = px == 4 ? s[3] : 0xff;
		}
	img.levels.push_back(std::move(out));
	return true;
}

/// The texture file the game's loader would open for NAME: the .dds first.
bool loadTexture(const std::string &name, TexImage &img)
{
	const std::string base = lower(name.substr(0, name.rfind('.')));
	std::vector<uint8_t> bytes;
	const std::string dds = "Art/Textures/" + base + ".dds", tga = "Art/Textures/" + lower(name);
	if (readGameFile(dds, bytes) && parseDds(bytes, img))
	{
		img.file = dds;
		return true;
	}
	if (readGameFile(tga, bytes) && parseTga(bytes, img))
	{
		img.file = tga;
		return true;
	}
	return false;
}

// --- Rendering ----------------------------------------------------------------------

rb::Matrix4 lookAtRH(const float eye[3], const float at[3], const float up[3])
{
	// D3DXMatrixLookAtRH
	float z[3] = { eye[0] - at[0], eye[1] - at[1], eye[2] - at[2] };
	auto norm = [](float v[3]) { const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); v[0] /= l, v[1] /= l, v[2] /= l; };
	norm(z);
	float x[3] = { up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0] };
	norm(x);
	const float y[3] = { z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0] };
	rb::Matrix4 m = rb::Matrix4::identity();
	for (int i = 0; i < 3; ++i)
	{
		m.m[i][0] = x[i];
		m.m[i][1] = y[i];
		m.m[i][2] = z[i];
	}
	m.m[3][0] = -(x[0] * eye[0] + x[1] * eye[1] + x[2] * eye[2]);
	m.m[3][1] = -(y[0] * eye[0] + y[1] * eye[1] + y[2] * eye[2]);
	m.m[3][2] = -(z[0] * eye[0] + z[1] * eye[1] + z[2] * eye[2]);
	return m;
}

/// tan and sin of FOVY / 2 for the one angle used, as constants (glibc's
/// tanf(0.4f) and sinf(0.4f)): the pin must not depend on the C library.
const float kFov = 0.8f;
float tanHalf(float fovY) { return fovY == kFov ? 0x1.b0f0b6p-2f : (std::printf("FAIL: no tan constant\n"), 1.0f); }
float sinHalf(float fovY) { return fovY == kFov ? 0x1.8ec3aep-2f : (std::printf("FAIL: no sin constant\n"), 1.0f); }

rb::Matrix4 perspectiveRH(float fovY, float aspect, float zn, float zf)
{
	// D3DXMatrixPerspectiveFovRH
	const float ys = 1.0f / tanHalf(fovY);
	rb::Matrix4 m = {};
	m.m[0][0] = ys / aspect;
	m.m[1][1] = ys;
	m.m[2][2] = zf / (zn - zf);
	m.m[2][3] = -1.0f;
	m.m[3][2] = zn * zf / (zn - zf);
	return m;
}

/// Creates IMG's texture with its levels and fills them through locks.
rb::TextureHandle upload(rb::Device &d, const TexImage &img)
{
	rb::TextureDesc desc = {};
	desc.type = rb::TextureType::Texture2D;
	desc.width = img.width;
	desc.height = img.height;
	desc.depth = 1;
	desc.levels = uint32_t(img.levels.size());
	desc.format = img.format;
	desc.pool = rb::POOL_MANAGED;
	const rb::TextureHandle t = d.createTexture(desc);
	for (uint32_t l = 0; l < img.levels.size() && t.valid(); ++l)
	{
		const rb::Box e = d.levelExtent(t, l);
		const rb::LockedBox box = d.lockTexture(t, l, 0, nullptr, 0);
		const uint32_t rows = rb::formatIsCompressed(img.format) ? std::max(1u, (e.bottom + 3) / 4) : e.bottom;
		const size_t rowBytes = rows ? img.levels[l].size() / rows : 0;
		// The level must exist (the device may have fewer than asked) and the
		// file's rows fit the lock's pitch.
		if (!box.data || rows == 0 || rowBytes > box.pitch || rowBytes * rows != img.levels[l].size())
		{
			check(false, "a texture level locks and its rows fit");
			if (box.data)
				d.unlockTexture(t, l, 0);
			break;
		}
		for (uint32_t y = 0; y < rows; ++y)
			std::memcpy(static_cast<uint8_t *>(box.data) + size_t(y) * box.pitch, img.levels[l].data() + y * rowBytes, rowBytes);
		d.unlockTexture(t, l, 0);
	}
	return t;
}

/// A .dds that claims more mip levels than its size has (10 for 4x4, whose
/// chain is 3), with bytes for all 10: the levels beyond the chain must not
/// be uploaded (the device has no such level to lock).
int selfTestDdsLevels()
{
	std::vector<uint8_t> f(128 + 10 * 8, 0x55);
	auto put = [&](size_t o, uint32_t v) { std::memcpy(f.data() + o, &v, 4); };
	std::memcpy(f.data(), "DDS ", 4);
	put(12, 4);				// height
	put(16, 4);				// width
	put(28, 10);			// mip map count
	put(84, 0x31545844);	// DXT1
	TexImage img;
	check(parseDds(f, img), "the over-claiming .dds parses");
	std::printf("     parsed %zu level(s)\n", img.levels.size());
	check(img.levels.size() == 3, "only the 3 levels of a 4x4 chain are taken");
	std::unique_ptr<rb::SoftwareDevice> sw = rb::createSoftwareDevice(8, 8);
	const rb::TextureHandle t = upload(*sw, img);
	check(t.valid() && sw->textureLevels(t) == 3, "the texture uploads with 3 levels");
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}

struct Vertex { float x, y, z, nx, ny, nz, u, v; };
const uint32_t kFvf = rb::FVF_XYZ | rb::FVF_NORMAL | (1u << rb::FVF_TEXCOUNT_SHIFT);
const uint32_t kSize = retail_render::kSize;

struct Frame
{
	std::vector<uint8_t> rgba;
	uint64_t imageHash = 0, streamHash = 0;
	std::vector<rb::DrawRecord> draws;
	rb::SoftwareStats stats = {};
	std::vector<rb::TextureDesc> textures;
	std::vector<std::string> lines;
	bool readOk = false, streamWritten = false;
};

Frame render(const std::vector<Mesh> &meshes, const std::vector<TexImage> &images, uint32_t cull, const std::string &streamOut)
{
	std::unique_ptr<rb::SoftwareDevice> sw = rb::createSoftwareDevice(kSize, kSize);
	rb::Recorder d(*sw);
	Frame frame;
	d.reset(rb::PresentParams{ kSize, kSize, rb::FMT_A8R8G8B8, rb::ZFMT_D24S8, true, 0, nullptr });
	// Textures, uploaded level by level as the game's loader locks and fills them.
	std::vector<rb::TextureHandle> handles;
	for (const TexImage &img : images)
	{
		const rb::TextureHandle t = upload(d, img);
		handles.push_back(t);
		frame.textures.push_back(d.textureDesc(t));
	}
	// The camera frames the meshes' bounding sphere from the front right, above.
	float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
	for (const Mesh &m : meshes)
	{
		const float a[3] = { m.header.Min.X, m.header.Min.Y, m.header.Min.Z }, b[3] = { m.header.Max.X, m.header.Max.Y, m.header.Max.Z };
		for (int k = 0; k < 3; ++k)
			lo[k] = std::min(lo[k], a[k]), hi[k] = std::max(hi[k], b[k]);
	}
	const retail_render::View view = retail_render::viewFor(lo, hi);
	d.setTransform(rb::TS_VIEW, lookAtRH(view.eye, view.center, view.up));
	d.setTransform(rb::TS_PROJECTION, perspectiveRH(kFov, 1.0f, view.zn, view.zf));
	d.beginScene();
	d.clear(rb::CLEAR_TARGET | rb::CLEAR_ZBUFFER, 0xff304050, 1.0f, 0, nullptr, 0);
	d.setRenderState(rb::RS_CULLMODE, cull);
	d.setRenderState(rb::RS_AMBIENT, 0xff404040);
	rb::Material mat = {};
	mat.diffuse = rb::Color4{ 1, 1, 1, 1 };
	mat.ambient = rb::Color4{ 1, 1, 1, 1 };
	d.setMaterial(mat);
	d.setRenderState(rb::RS_DIFFUSEMATERIALSOURCE, rb::MCS_MATERIAL);
	rb::Light sun = {};
	sun.type = rb::LIGHT_DIRECTIONAL;
	sun.diffuse = rb::Color4{ 0.85f, 0.85f, 0.8f, 1 };
	sun.direction = rb::Vec3{ -0.4f, 0.5f, -0.77f };
	d.setLight(0, sun);
	d.enableLight(0, true);
	d.setRenderState(rb::RS_NORMALIZENORMALS, 1);
	d.setTextureStageState(0, rb::TSS_COLOROP, rb::TOP_MODULATE);
	d.setTextureStageState(0, rb::TSS_COLORARG1, rb::TA_TEXTURE);
	d.setTextureStageState(0, rb::TSS_COLORARG2, rb::TA_DIFFUSE);
	d.setTextureStageState(0, rb::TSS_ALPHAOP, rb::TOP_SELECTARG1);
	d.setTextureStageState(0, rb::TSS_ALPHAARG1, rb::TA_TEXTURE);
	d.setTextureStageState(0, rb::TSS_MINFILTER, rb::TEXF_LINEAR);
	d.setTextureStageState(0, rb::TSS_MAGFILTER, rb::TEXF_LINEAR);
	d.setTextureStageState(0, rb::TSS_MIPFILTER, rb::TEXF_LINEAR);
	size_t imageIndex = 0;
	for (const Mesh &m : meshes)
	{
		std::vector<Vertex> verts(m.positions.size());
		for (size_t i = 0; i < verts.size(); ++i)
		{
			const W3dVectorStruct &p = m.positions[i];
			const W3dVectorStruct n = i < m.normals.size() ? m.normals[i] : W3dVectorStruct{ 0, 0, 1 };
			const W3dTexCoordStruct uv = i < m.uv.size() ? m.uv[i] : W3dTexCoordStruct{ 0, 0 };
			// W3D stores v up; D3D samples v down (MeshModelClass flips it on load).
			verts[i] = Vertex{ p.X, p.Y, p.Z, n.X, n.Y, n.Z, uv.U, 1.0f - uv.V };
		}
		std::vector<uint16_t> indices;
		for (const W3dTriStruct &t : m.triangles)
			for (int k = 0; k < 3; ++k)
				indices.push_back(uint16_t(t.Vindex[k]));
		const rb::BufferHandle vb = d.createBuffer(rb::BufferDesc{ rb::BufferKind::Vertex, uint32_t(verts.size() * sizeof(Vertex)),
			rb::USAGE_WRITEONLY, kFvf, rb::POOL_MANAGED });
		std::memcpy(d.lockBuffer(vb, 0, 0, 0), verts.data(), verts.size() * sizeof(Vertex));
		d.unlockBuffer(vb);
		const rb::BufferHandle ib = d.createBuffer(rb::BufferDesc{ rb::BufferKind::Index16, uint32_t(indices.size() * 2),
			rb::USAGE_WRITEONLY, 0, rb::POOL_MANAGED });
		std::memcpy(d.lockBuffer(ib, 0, 0, 0), indices.data(), indices.size() * 2);
		d.unlockBuffer(ib);
		d.setTexture(0, imageIndex < handles.size() ? handles[imageIndex] : rb::TextureHandle{ 0 });
		++imageIndex;
		d.setStreamSource(0, vb, sizeof(Vertex));
		d.setIndices(ib, 0);
		d.setFvf(kFvf);
		d.drawIndexedPrimitive(rb::PT_TRIANGLELIST, 0, uint32_t(verts.size()), 0, uint32_t(m.triangles.size()));
	}
	d.endScene();
	d.present();
	frame.rgba.resize(size_t(kSize) * kSize * 4);
	frame.readOk = d.readPixels(d.renderTarget(), frame.rgba.data(), kSize, kSize);
	frame.imageHash = rb::imageHash(frame.rgba.data(), kSize, kSize);
	frame.streamHash = d.hash();
	frame.draws = d.draws();
	frame.lines = d.lines();
	frame.stats = sw->stats();
	frame.streamWritten = streamOut.empty() || d.write(streamOut.c_str());
	return frame;
}

std::string hex(uint64_t v)
{
	char b[20];
	std::snprintf(b, sizeof(b), "%016llx", (unsigned long long)v);
	return b;
}

} // namespace

namespace retail_render
{

View viewFor(const float lo[3], const float hi[3])
{
	View v;
	for (int k = 0; k < 3; ++k)
		v.center[k] = (lo[k] + hi[k]) * 0.5f;
	const float radius = 0.5f * std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
	const float fov = kFov, dist = radius / sinHalf(fov) * 1.05f;
	const float dir[3] = { 0.62f, -0.62f, 0.48f };	// W3D is z-up
	for (int k = 0; k < 3; ++k)
		v.eye[k] = v.center[k] + dir[k] * dist;
	v.up[0] = 0, v.up[1] = 0, v.up[2] = 1;
	v.zn = dist - radius * 1.5f > 0.01f ? dist - radius * 1.5f : 0.01f;
	v.zf = dist + radius * 1.5f;
	v.tanHalfFov = tanHalf(fov);
	return v;
}

bool renderSynthetic(const std::string &model, Synthetic &out)
{
	std::vector<uint8_t> w3d;
	if (!readGameFile("Art/W3D/" + model + ".W3D", w3d) || w3d.empty())
		return false;
	std::vector<Mesh> meshes;
	for (const Chunk &c : chunks(w3d.data(), w3d.size()))
		if (c.type == W3D_CHUNK_MESH)
		{
			Mesh m;
			if (!parseMesh(c, m))
				return false;
			meshes.push_back(std::move(m));
		}
	std::vector<TexImage> images;
	for (const Mesh &m : meshes)
	{
		TexImage img;
		const std::string tex = m.textureId < m.textures.size() ? m.textures[m.textureId] : std::string();
		if (tex.empty() || !loadTexture(tex, img))
			return false;
		Synthetic::MeshInfo info;
		info.name = m.name;
		info.texture = tex;
		info.textureFile = img.file;
		info.vertices = m.header.NumVertices;
		info.triangles = m.header.NumTris;
		const float a[3] = { m.header.Min.X, m.header.Min.Y, m.header.Min.Z }, b[3] = { m.header.Max.X, m.header.Max.Y, m.header.Max.Z };
		for (int k = 0; k < 3; ++k)
			info.min[k] = a[k], info.max[k] = b[k];
		out.meshes.push_back(info);
		images.push_back(std::move(img));
	}
	if (meshes.empty())
		return false;
	const Frame frame = render(meshes, images, rb::CULL_CW, std::string());
	out.rgba = frame.rgba;
	out.imageHash = frame.imageHash;
	out.streamHash = frame.streamHash;
	out.draws = frame.draws;
	out.lines = frame.lines;
	out.stats = frame.stats;
	return frame.readOk;
}

} // namespace retail_render

#ifndef RTS_RETAIL_RENDER_LIBRARY

// --- The texture footprint -----------------------------------------------------------

struct TextureHeader
{
	rb::Format format = rb::FMT_UNKNOWN;
	uint32_t width = 0, height = 0;
};

/// A .dds's or .tga's size and the format the shim would create it in.
bool textureHeader(const std::string &name, const std::vector<uint8_t> &f, TextureHeader &h)
{
	auto u32 = [&](size_t o) { uint32_t v; std::memcpy(&v, f.data() + o, 4); return v; };
	if (lower(name).size() > 4 && lower(name).compare(lower(name).size() - 4, 4, ".dds") == 0)
	{
		if (f.size() < 128 || std::memcmp(f.data(), "DDS ", 4) != 0)
			return false;
		h.height = u32(12);
		h.width = u32(16);
		const uint32_t fourcc = u32(84);
		h.format = fourcc == 0x31545844 ? rb::FMT_DXT1 : fourcc == 0x33545844 ? rb::FMT_DXT3 : fourcc == 0x35545844 ? rb::FMT_DXT5
			: (u32(80) & 0x4) ? rb::FMT_UNKNOWN : rb::FMT_A8R8G8B8;
		return h.format != rb::FMT_UNKNOWN && h.width && h.height;
	}
	if (f.size() < 18)
		return false;
	h.width = f[12] | (f[13] << 8);
	h.height = f[14] | (f[15] << 8);
	h.format = rb::FMT_A8R8G8B8;
	return h.width && h.height;
}

int textureFootprint(uint64_t budget)
{
	std::unique_ptr<rb::SoftwareDevice> device = rb::createSoftwareDevice(16, 16, nullptr, uint64_t(1) << 40);
	check(device != nullptr, "a software device with a 1 TiB budget (charges only: one texture exists at a time)");
	if (!device)
		return 1;
	std::map<std::string, std::string> files;	// base name (lower case) -> the file the loader opens
	for (const char *dir : { "Art/Textures/", "Art/Terrain/" })
		for (const char *pattern : { "*.tga", "*.dds" })	// the .dds replaces a .tga of the same name
		{
			FilenameList list;
			TheFileSystem->getFileListInDirectory(dir, pattern, list, TRUE);
			for (const AsciiString &n : list)
			{
				const std::string name = n.str();
				files[lower(name.substr(0, name.rfind('.')))] = name;
			}
		}
	uint64_t total = 0, texels = 0, largestCharge = 0;
	uint32_t dds = 0, tga = 0, failed = 0, maxW = 0, maxH = 0;
	std::string largest;
	std::vector<uint8_t> bytes;
	for (const auto &f : files)
	{
		TextureHeader h;
		if (!readGameFile(f.second, bytes) || !textureHeader(f.second, bytes, h))
		{
			++failed;
			continue;
		}
		rb::TextureDesc desc = {};
		desc.type = rb::TextureType::Texture2D;
		desc.width = h.width;
		desc.height = h.height;
		desc.depth = 1;
		desc.levels = 0;	// the full chain
		desc.format = h.format;
		desc.pool = rb::POOL_MANAGED;
		const uint64_t before = device->memoryUsed();
		const rb::TextureHandle t = device->createTexture(desc);
		if (!t.valid())
		{
			std::printf("     %s: %ux%u not created\n", f.second.c_str(), h.width, h.height);
			++failed;
			continue;
		}
		const uint64_t charge = device->memoryUsed() - before;
		device->destroyTexture(t);
		total += charge;
		texels += uint64_t(h.width) * h.height;
		(lower(f.second).find(".dds") != std::string::npos ? dds : tga) += 1;
		if (charge > largestCharge)
			largestCharge = charge, largest = f.second;
		maxW = std::max(maxW, h.width), maxH = std::max(maxH, h.height);
	}
	const double mib = 1.0 / (1 << 20);
	std::printf("     texture footprint: %zu textures (%u .dds, %u .tga, %u unreadable), %.1f Mtexels at level 0, "
		"largest %ux%u; charged with full chains: %.1f MiB (largest one %s, %.1f MiB); budget %.1f MiB\n",
		files.size(), dds, tga, failed, double(texels) / 1e6, maxW, maxH, double(total) * mib, largest.c_str(),
		double(largestCharge) * mib, double(budget) * mib);
	check(failed == 0, "every texture's header reads and every texture is created");
	check(total <= budget, "every texture of the archives at once fits in the budget's ceiling");
	// The policy (Budget.h): the budget is DEFAULT_BUDGET_PERCENT of the
	// available memory within the floor and the ceiling. The least memory
	// available for which it holds every texture, found by the shim's own
	// function (a binary search), and this host's.
	using namespace d3d8shim;
	uint64_t lo = 0, hi = uint64_t(1) << 50;
	while (lo + 1 < hi)
	{
		const uint64_t mid = lo + (hi - lo) / 2;
		(softwareBudgetFor(budget, DEFAULT_BUDGET_PERCENT, DEFAULT_BUDGET_FLOOR, mid) >= total ? hi : lo) = mid;
	}
	uint64_t avail = 0;
	if (FILE *mi = std::fopen("/proc/meminfo", "r"))
	{
		char line[256];
		unsigned long long kib = 0;
		while (std::fgets(line, sizeof(line), mi))
			if (std::sscanf(line, "MemAvailable: %llu kB", &kib) == 1)
				break;
		std::fclose(mi);
		avail = uint64_t(kib) << 10;
	}
	const uint64_t here = softwareBudgetFor(budget, DEFAULT_BUDGET_PERCENT, DEFAULT_BUDGET_FLOOR, avail);
	std::printf("     the budget policy (%u%% of the available memory, floor %.0f MiB, ceiling %.0f MiB): every texture "
		"at once needs %.1f MiB available; this host has %.1f MiB available: a budget of %.1f MiB (%s)\n",
		DEFAULT_BUDGET_PERCENT, double(DEFAULT_BUDGET_FLOOR) * mib, double(budget) * mib, double(hi) * mib,
		double(avail) * mib, double(here) * mib, here >= total ? "every texture fits" : "a subset fits");
	check(softwareBudgetFor(budget, DEFAULT_BUDGET_PERCENT, DEFAULT_BUDGET_FLOOR, hi) >= total
		&& softwareBudgetFor(budget, DEFAULT_BUDGET_PERCENT, DEFAULT_BUDGET_FLOOR, hi - 1) < total
		&& hi <= total / DEFAULT_BUDGET_PERCENT * 100 + 100,
		"the policy's budget holds every texture from total / share of available memory on (not before)");
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc == 2 && std::strcmp(argv[1], "--self-test-dds") == 0)
		return selfTestDdsLevels();
	std::string data, run, model, golden, key, out, footprint;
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
			else if (a == "--texture-footprint") footprint = argv[++i];
		}
	}
	if (data.empty() || run.empty() || (footprint.empty() && (model.empty() || golden.empty() || key.empty() || out.empty())))
	{
		std::printf("usage: native_retail_render_test --data INSTALL --run RUNDIR --model NAME --golden FILE --key KEY --out DIR [--update]\n");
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
	// The archives, linked into the run directory (only the links are written);
	// Zero Hour's ZH_Generals archives into "base", loaded after the install's.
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
	std::printf("retail render: %d archive(s) linked from %s, %d from its ZH_Generals\n", archives, install.c_str(), baseArchives);
	if (archives == 0)
	{
		std::printf("FAIL: no archives in %s\n", install.c_str());
		return 1;
	}

	std::vector<Mesh> meshes;
	std::vector<TexImage> images;
	{
		headless::Startup startup;
		startup.initMemory();
		std::vector<std::string> args = { "native_retail_render_test", "-setCwd", overlay.string() };
		std::vector<char *> argv2;
		for (std::string &arg : args)
			argv2.push_back(&arg[0]);
		startup.parseCommandLineForStartup(int(argv2.size()), argv2.data());
		startup.initFileSystems();
		if (baseArchives > 0)
			TheArchiveFileSystem->loadArchiveFilesFromDirectory((base.string() + "/").c_str(), "*.big");
		if (!footprint.empty())
		{
			const int status = textureFootprint(std::strtoull(footprint.c_str(), nullptr, 10));
			startup.shutdownFileSystems();
			startup.shutdownMemory();
			return status;
		}

		std::vector<uint8_t> w3d;
		const std::string file = "Art/W3D/" + model + ".W3D";
		check(readGameFile(file, w3d) && !w3d.empty(), ("the model " + file + " is in the archives").c_str());
		for (const Chunk &c : chunks(w3d.data(), w3d.size()))
			if (c.type == W3D_CHUNK_MESH)
			{
				Mesh m;
				if (parseMesh(c, m))
					meshes.push_back(std::move(m));
				else
					check(false, "a mesh chunk parses");
			}
		for (const Mesh &m : meshes)
		{
			TexImage img;
			const std::string tex = m.textureId < m.textures.size() ? m.textures[m.textureId] : std::string();
			const bool ok = !tex.empty() && loadTexture(tex, img);
			std::printf("     mesh %s: %u vertices, %u triangles, %zu texture coordinates, texture '%s' -> %s %ux%u %s, %zu level(s)\n",
				m.name.c_str(), m.header.NumVertices, m.header.NumTris, m.uv.size(), tex.c_str(), ok ? img.file.c_str() : "(none)",
				img.width, img.height, rb::formatName(img.format), img.levels.size());
			check(ok, "the mesh's texture loads (the .dds first, as the game's loader)");
			images.push_back(std::move(img));
		}
		startup.shutdownFileSystems();
		startup.shutdownMemory();
	}
	if (meshes.empty() || s_failures)
	{
		std::printf("FAIL (%d failure(s))\n", s_failures + (meshes.empty() ? 1 : 0));
		return 1;
	}

	fs::create_directories(out, ec);
	const Frame frame = render(meshes, images, rb::CULL_CW, out + "/" + key + ".stream.txt");
	const Frame unculled = render(meshes, images, rb::CULL_NONE, std::string());

	// The recorded draws: one indexed list per mesh, its counts and its texture.
	bool drawsOk = frame.draws.size() == meshes.size();
	for (size_t i = 0; drawsOk && i < meshes.size(); ++i)
	{
		const rb::DrawRecord &r = frame.draws[i];
		drawsOk = r.indexed && r.type == rb::PT_TRIANGLELIST && r.primitiveCount == meshes[i].header.NumTris && r.fvf == kFvf
			&& r.textures[0].valid() && r.renderStates[rb::RS_CULLMODE] == rb::CULL_CW && r.renderStates[rb::RS_LIGHTING] == 1
			&& r.stageStates[0][rb::TSS_COLOROP] == rb::TOP_MODULATE;
	}
	check(drawsOk, "the command stream has one indexed lit textured draw per mesh with the mesh's triangle count");
	bool texturesOk = frame.textures.size() == images.size();
	for (size_t i = 0; texturesOk && i < images.size(); ++i)
		texturesOk = frame.textures[i].format == images[i].format && frame.textures[i].width == images[i].width
			&& frame.textures[i].levels == images[i].levels.size();
	check(texturesOk, "the textures were created in their file's format, size and level count");
	check(frame.stats.unsupportedDraws == 0 && frame.stats.unsupportedStates == 0, "nothing outside the emulated set");
	std::printf("     stats: %u triangles submitted, %u culled, %u rasterized, %u pixels written\n", frame.stats.trianglesSubmitted,
		frame.stats.trianglesCulled, frame.stats.trianglesRasterized, frame.stats.pixelsWritten);
	check(frame.stats.trianglesCulled > 0 && frame.stats.trianglesRasterized > 0, "clockwise culling removes some triangles and keeps others");

	uint32_t covered = 0, differ = 0;
	for (size_t i = 0; i < size_t(kSize) * kSize; ++i)
	{
		const uint8_t *p = &frame.rgba[i * 4];
		covered += !(p[0] == 0x30 && p[1] == 0x40 && p[2] == 0x50);
		differ += std::memcmp(p, &unculled.rgba[i * 4], 4) != 0;
	}
	std::printf("     %u of %u pixels show the model; %u differ from the unculled image\n", covered, kSize * kSize, differ);
	check(covered > kSize * kSize / 20, "the model covers more than 5% of the frame");
	check(differ * 200 <= covered, "culling as the game does changes at most 0.5% of the model's pixels (front faces are clockwise-culled correctly)");

	const std::string ppm = out + "/" + key + ".ppm";
	check(frame.readOk && unculled.readOk, "the frames are read back from the render target");
	check(frame.streamWritten, "the command stream is written");
	check(rb::writePpm(ppm.c_str(), frame.rgba.data(), kSize, kSize), "the image is written");
	const std::string image = hex(frame.imageHash), stream = hex(frame.streamHash);
	std::printf("     %s: image %s stream %s (%s)\n", key.c_str(), image.c_str(), stream.c_str(), ppm.c_str());
	if (update)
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
		std::printf("     updated %s\n", golden.c_str());
	}
	else
	{
		std::ifstream in(golden);
		std::string line, pinnedImage, pinnedStream;
		while (std::getline(in, line))
		{
			std::istringstream ss(line);
			std::string k;
			if (ss >> k && k == key)
				ss >> pinnedImage >> pinnedStream;
		}
		check(!pinnedImage.empty(), ("the golden file pins " + key).c_str());
		check(pinnedImage == image, "the image hash equals the pin");
		check(pinnedStream == stream, "the command stream hash equals the pin");
	}
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}

#endif // RTS_RETAIL_RENDER_LIBRARY
