// A randomized fuzz test of the render backend: rb::Device calls with random
// and hostile arguments, run in lockstep on a bare software device and on a
// Recorder over a second one (docs/renderer-backend-design.md, section 7).
//
//   native_render_backend_fuzz_test [--seeds N] [--calls N] [--first SEED] [--verbose] [--doc DESIGN.md]
//
// --doc: the design document quotes this run's two "fuzz:" summary lines
// (the default run's: seeds 1-50, 5000 calls); each must appear in it
// verbatim, so that the figures documented cannot go stale.
//
// Each seed's call sequence is fixed (splitmix64 from the seed): the same
// seeds give the same calls on every run and platform. Checked:
//
// - no memory error: the sanitizer trees run it under ASan and UBSan, and
//   every pointer the test passes is sized as Device.h requires, so any
//   report is the library's;
// - at every draw, the recorder's DrawRecord against the device it wraps:
//   the bindings (textures, targets, stream, indices, FVF, shaders: the
//   device's SoftwareDevice::bindings()), the 256 render states and 8x32
//   stage states, and a geometry digest of 0 exactly when the device refused
//   the draw as invalid or it had no primitives;
// - the two devices agree call by call (lock results, readPixels, created
//   handles, memory held) and at the end of the seed (stats, the back buffer,
//   the target): the recorder forwards every call unchanged;
// - geometry digests are exact, not merely nonzero: after a draw the device
//   took, one byte of the vertex memory is changed and the draw repeated;
//   the digest must change when the byte is in a vertex the draw reads (its
//   FVF-sized part; for an indexed draw a vertex an index names, inside
//   minIndex/vertexCount or not) and stay when it is not;
// - shader token arrays (random tokens, unterminated arrays of varied
//   length, each in a heap block of exactly its length) are accepted exactly
//   when an independent parse here finds them valid (budget allowing), and
//   the recorder digests the tokens up to the END;
// - every creation within a small memory budget (4 MiB per device and for
//   the recorder's copies), with sizes up to 2^32 - 1, and on every fourth
//   seed caps without texture size limits: refused, never allocated.
//
// Sizes stay small (textures up to 32 texels, buffers up to 1 KB, a 16x16
// back buffer) so the default 50 seeds of 5000 calls take seconds (about 15
// in a debug ASan tree; the long test runs 250); hostile values
// (wrapping strides and counts, huge offsets, levels and sizes, null
// pointers, invalid enumerators) come from fixed lists mixed with the small
// ones.

#include "RenderBackend/Recorder.h"
#include "RenderBackend/Software.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <new>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using namespace rb;

// No single allocation may exceed kLargestAllocation: the fuzz budget is
// 4 MiB, so a larger one is a size taken from an argument past the budget
// (a 4 GiB buffer copy, say). It is not made: flagged, and std::bad_alloc
// thrown (which the library must also survive).
namespace
{
const size_t kLargestAllocation = size_t(16) << 20;
size_t s_oversized = 0;
}

void *operator new(std::size_t n)
{
	if (n > kLargestAllocation)
	{
		if (!s_oversized)
			s_oversized = n;
		throw std::bad_alloc();
	}
	if (void *p = std::malloc(n ? n : 1))
		return p;
	throw std::bad_alloc();
}
void *operator new[](std::size_t n) { return operator new(n); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }

namespace
{

int s_failures = 0;
uint64_t s_seed = 0;
uint32_t s_call = 0;

void fail(const char *what)
{
	if (s_failures < 40)
		std::printf("FAIL seed %llu call %u: %s\n", (unsigned long long)s_seed, s_call, what);
	++s_failures;
}

struct Rng
{
	uint64_t s;
	uint64_t next()
	{
		uint64_t z = (s += 0x9e3779b97f4a7c15ull);
		z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
		z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
		return z ^ (z >> 31);
	}
	uint32_t below(uint32_t n) { return uint32_t(next() % n); }
	bool chance(uint32_t percent) { return below(100) < percent; }
	template <size_t N> uint32_t pick(const uint32_t (&v)[N]) { return v[below(N)]; }
};

uint32_t fbits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }

// Values a word of vertex data takes: coordinates that land on a 16x16
// target, w and rhw near 1, colors, a few hostile floats.
const float kFloats[] = { 0.0f, 0.5f, 1.0f, -1.0f, 2.0f, 3.0f, 4.0f, 7.5f, 8.0f, 12.0f, 15.0f, 16.0f, -0.5f, 0.25f, 0.75f,
	1.0f, 1.0f, 0.5f, -3.0f, 20.0f, 100.0f, 1.0e30f, -1.0e30f };

/// Fills BYTES bytes at P from a word pattern seeded by SEED: vertex floats
/// and colors, or small indices for an index buffer of INDEXBYTES-byte
/// indices (0: not an index buffer).
void fillPattern(uint8_t *p, size_t bytes, uint64_t seed, unsigned indexBytes)
{
	uint64_t x = seed | 1;
	for (size_t i = 0; i < bytes; i += 4)
	{
		x ^= x << 13, x ^= x >> 7, x ^= x << 17;
		uint32_t w;
		if (indexBytes == 2)
			w = (x & 0xf0) == 0 ? uint32_t(x >> 32) : uint32_t((x >> 8) & 7) | (uint32_t((x >> 24) & 7) << 16);
		else if (indexBytes == 4)
			w = (x & 0xf0) == 0 ? uint32_t(x >> 32) : uint32_t((x >> 8) & 7);
		else if ((x & 7) == 0)
			w = uint32_t(x >> 32) | 0xff000000u;	// an opaque color
		else if ((x & 63) == 1)
			w = uint32_t(x >> 32);	// any bits (NaN, denormals)
		else
			w = fbits(kFloats[(x >> 8) % (sizeof(kFloats) / sizeof(kFloats[0]))]);
		std::memcpy(p + i, &w, bytes - i < 4 ? bytes - i : 4);
	}
}

/// A shader token array of N tokens in a heap block of exactly N (so that ASan
/// sees any read past the length given).
struct Tokens
{
	std::unique_ptr<uint32_t[]> p;
	uint32_t n = 0;
};

/// Random tokens: for a declaration stream, register, D3DVSD_CONST (with up
/// to 15 * 4 data tokens) and extension tokens; for a function a version
/// token (mostly of the right kind) then instructions, parameter tokens,
/// comments (up to 7 data tokens) and defs (a register and four floats, some
/// of them an END's, a comment's or a def's bits); END tokens, terminated or
/// not, at any length from 1 to 65,537 (mostly short).
Tokens randomTokens(Rng &r, bool declaration, bool pixel)
{
	static const uint32_t kLengths[] = { 1, 2, 3, 4, 5, 8, 17, 64, 1000, 4096, 65535, 65536, 65537 };
	Tokens t;
	t.n = r.chance(85) ? 1 + r.below(12) : r.pick(kLengths);
	t.p.reset(new uint32_t[t.n]);
	const uint32_t end = declaration ? 0xffffffffu : 0x0000ffffu;
	for (uint32_t i = 0; i < t.n; ++i)
	{
		uint32_t v;
		const uint32_t what = r.below(100);
		if (declaration)
			v = what < 30 ? 0x20000000u : what < 55 ? 0x40020000u | r.below(16) : what < 65 ? 0x80000000u | (r.below(16) << 25)
				: what < 72 ? 0xa0000000u | (r.below(32) << 24) : what < 76 ? end : uint32_t(r.next());
		else if (what < 8 && i + 5 < t.n)
		{
			// D3DSIO_DEF: a register and four raw floats, among them values that
			// look like an END, a comment or a def.
			static const uint32_t kDefFloats[] = { 0x0000ffffu, 0x3f7ffffeu, 0x0003fffeu, 0x00000051u, 0x3f800000u, 0u, 0xffffffffu };
			t.p[i++] = 0x51;
			t.p[i++] = 0xa00f0000u | r.below(8);
			for (int k = 0; k < 3; ++k)
				t.p[i++] = r.chance(70) ? r.pick(kDefFloats) : uint32_t(r.next());
			v = r.chance(70) ? r.pick(kDefFloats) : uint32_t(r.next());
		}
		else
			v = what < 50 ? r.below(0x60) | (r.chance(30) ? 0x80000000u : 0) : what < 62 ? (r.below(8) << 16) | 0xfffe | (r.chance(10) ? 0x80000000u : 0)
				: what < 66 ? end : uint32_t(r.next());
		t.p[i] = v;
	}
	if (!declaration && r.chance(90))
		t.p[0] = (r.chance(90) ? (pixel ? 0xffff0000u : 0xfffe0000u) : (pixel ? 0xfffe0000u : 0xffff0000u)) | 0x0101;
	if (r.chance(50))
		t.p[t.n - 1] = end;	// terminated at its end (if no earlier END)
	return t;
}

/// The test's own parse of a token array (the rules of Device.h, written
/// independently of Validation.h): the tokens up to and including the END,
/// 0 when the array is not valid.
uint32_t referenceLength(const uint32_t *p, uint32_t count, bool declaration, bool pixel)
{
	if (!p || count == 0 || count > MAX_SHADER_TOKENS)
		return 0;
	uint64_t i = 0;
	if (!declaration)
	{
		if (count < 2 || p[0] >> 16 != (pixel ? 0xffffu : 0xfffeu))
			return 0;
		i = 1;
	}
	while (i < count)
	{
		const uint32_t t = p[i];
		if (t == (declaration ? 0xffffffffu : 0x0000ffffu))
			return uint32_t(i + 1);
		if (declaration)
			i += 1 + (t >> 29 == 4 ? 4 * ((t >> 25) & 15) : t >> 29 == 5 ? (t >> 24) & 31 : 0);
		else if (t >> 31)
			++i;	// a parameter token (bit 31), whatever its low word
		else if ((t & 0xffff) == 0xfffe)
			i += 1 + ((t >> 16) & 0x7fff);	// a comment and its data
		else if ((t & 0xffff) == 0x51)
			i += 6;	// def: the register and four raw floats
		else
			++i;
	}
	return 0;
}

Matrix4 matrixFrom(Rng &r)
{
	Matrix4 m = Matrix4::identity();
	switch (r.below(6))
	{
	case 0: break;
	case 1:	// a perspective projection (left-handed, fov 1, aspect 1, 0.5..100)
		m = Matrix4{};
		m.m[0][0] = m.m[1][1] = 0x1.d3d1a2p+0f;
		m.m[2][2] = 100.0f / 99.5f;
		m.m[2][3] = 1.0f;
		m.m[3][2] = -0.5f * 100.0f / 99.5f;
		break;
	case 2:	// a view: a translation back
		m.m[3][2] = float(r.below(20));
		m.m[3][0] = float(r.below(5)) - 2.0f;
		break;
	case 3:	// scale
		m.m[0][0] = 0.25f * float(r.below(9));
		m.m[1][1] = 0.25f * float(r.below(9));
		break;
	case 4:	// a 2D texture transform: third-row translation
		m.m[2][0] = 0.125f * float(r.below(9));
		m.m[2][1] = 0.125f * float(r.below(9));
		break;
	default:
		for (int i = 0; i < 4; ++i)
			for (int j = 0; j < 4; ++j)
				m.m[i][j] = r.chance(5) ? std::nanf("") : kFloats[r.below(sizeof(kFloats) / sizeof(kFloats[0]))];
		break;
	}
	return m;
}

const uint32_t kFvfs[] = {
	FVF_XYZRHW | FVF_DIFFUSE, FVF_XYZRHW | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT), FVF_XYZ | FVF_DIFFUSE,
	FVF_XYZ | FVF_NORMAL | (1u << FVF_TEXCOUNT_SHIFT), FVF_XYZ | FVF_NORMAL | FVF_DIFFUSE | (2u << FVF_TEXCOUNT_SHIFT),
	FVF_XYZ | FVF_DIFFUSE | FVF_SPECULAR | (1u << FVF_TEXCOUNT_SHIFT) | (1u << 16),	// a 3D set
	FVF_XYZB4 | FVF_LASTBETA_UBYTE4 | FVF_NORMAL | (1u << FVF_TEXCOUNT_SHIFT), FVF_XYZB5 | FVF_NORMAL | FVF_PSIZE | FVF_DIFFUSE
		| FVF_SPECULAR | (8u << FVF_TEXCOUNT_SHIFT) | 0xaaaa0000u,	// the largest vertex: 184 bytes
	FVF_DIFFUSE, 0, 0xffffffffu, FVF_XYZ | (15u << FVF_TEXCOUNT_SHIFT) };
const uint32_t kStrides[] = { 0, 4, 12, 16, 20, 24, 28, 32, 36, 40, 48, 64, 184, 255, 256, 257, 0x80000000u, 0xffffffffu, 0x7fffffffu };
const uint32_t kCounts[] = { 0, 1, 1, 2, 2, 3, 4, 5, 8, 0xfffffu, 0x100000u, 0x55555556u, 0xffffffffu };
const uint32_t kStarts[] = { 0, 0, 0, 1, 2, 3, 4, 7, 0x7fffffffu, 0xfffffff0u, 0xffffffffu };
const uint32_t kBases[] = { 0, 0, 0, 1, 2, 5, 0x7fffffffu, 0xffffffffu };
const uint32_t kVertexCounts[] = { 0, 1, 2, 3, 4, 6, 8, 16, 64, 0x7fffffffu, 0xffffffffu };
const uint32_t kBufferSizes[] = { 0, 1, 2, 3, 6, 12, 16, 20, 48, 60, 64, 96, 100, 184, 256, 300, 512, 1000, 1024 };
// Beyond the fuzz budget (4 MiB) or near it: refused before any allocation.
const uint32_t kHugeSizes[] = { 1u << 20, 3u << 20, 4u << 20, 1u << 28, 0x7fffffffu, 0xfffffc00u, 0xffffffffu };
const uint64_t kBudget = uint64_t(4) << 20;
const uint32_t kOffsets[] = { 0, 0, 0, 1, 4, 12, 16, 100, 1023, 1024, 1025, 0x7fffffffu, 0xffffffffu };
const uint32_t kLockFlags[] = { 0, 0, LOCK_READONLY, LOCK_DISCARD, LOCK_NOOVERWRITE, LOCK_DISCARD | LOCK_READONLY, LOCK_NO_DIRTY_UPDATE };
const uint32_t kExtents[] = { 1, 2, 3, 4, 5, 8, 16, 32, 0, 256, 512, 4096, 4097, 0x10000u, 0x80000000u, 0xffffffffu };
const uint32_t kUsages[] = { 0, 0, 0, USAGE_RENDERTARGET, USAGE_RENDERTARGET, USAGE_DEPTHSTENCIL, USAGE_RENDERTARGET | USAGE_DEPTHSTENCIL,
	USAGE_DYNAMIC, USAGE_WRITEONLY | USAGE_DYNAMIC };
const uint32_t kLevels[] = { 0, 1, 1, 2, 3, 6, 100 };
const uint32_t kLockLevels[] = { 0, 0, 0, 1, 2, 5, 256, 0xffffffffu };
const uint32_t kFaces[] = { 0, 0, 0, 1, 5, 6, 256 };
const uint32_t kStates[] = {
	RS_ZENABLE, RS_FILLMODE, RS_SHADEMODE, RS_ZWRITEENABLE, RS_ALPHATESTENABLE, RS_SRCBLEND, RS_DESTBLEND, RS_CULLMODE, RS_ZFUNC,
	RS_ALPHAREF, RS_ALPHAFUNC, RS_ALPHABLENDENABLE, RS_FOGENABLE, RS_SPECULARENABLE, RS_FOGCOLOR, RS_FOGTABLEMODE, RS_FOGSTART,
	RS_FOGEND, RS_FOGDENSITY, RS_RANGEFOGENABLE, RS_STENCILENABLE, RS_STENCILFAIL, RS_STENCILZFAIL, RS_STENCILPASS,
	RS_STENCILFUNC, RS_STENCILREF, RS_STENCILMASK, RS_STENCILWRITEMASK, RS_TEXTUREFACTOR, RS_WRAP0, RS_CLIPPING, RS_LIGHTING,
	RS_AMBIENT, RS_FOGVERTEXMODE, RS_COLORVERTEX, RS_LOCALVIEWER, RS_NORMALIZENORMALS, RS_DIFFUSEMATERIALSOURCE,
	RS_SPECULARMATERIALSOURCE, RS_AMBIENTMATERIALSOURCE, RS_EMISSIVEMATERIALSOURCE, RS_VERTEXBLEND, RS_CLIPPLANEENABLE,
	RS_POINTSPRITEENABLE, RS_COLORWRITEENABLE, RS_BLENDOP, RS_ZBIAS };
const uint32_t kStateValues[] = { 0, 0, 1, 1, 1, 2, 2, 3, 3, 4, 5, 6, 7, 8, 9, 10, 13, 0xf, 0x3f, 0x80, 0xff, 0xffffffffu,
	0xff808080u, 0x3f000000u /* 0.5f */, 0x3f800000u /* 1.0f */, 0x41200000u /* 10.0f */ };
const uint32_t kStageValues[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 13, 16, 24, 26, 0x10, 0x20, 0xff, 0x100, 0x103, 0x1ff, 0x10000,
	0x20000, 0x30000, 0x40000, 0xffffffffu, 0x3f000000u, 0x3f800000u };

/// One side of the lockstep: a software device, and on the recorded side a
/// Recorder over it.
struct Side
{
	std::unique_ptr<SoftwareDevice> sw;
	std::unique_ptr<Recorder> rec;
	Device &dev() { return rec ? static_cast<Device &>(*rec) : static_cast<Device &>(*sw); }
};

struct Coverage
{
	uint64_t calls = 0, draws = 0, digested = 0, invalid = 0, pixels = 0, triangles = 0, bufferLocks = 0, textureLocks = 0,
		lockRefused = 0, targets = 0, shadersMade = 0, shadersRefused = 0, unterminated = 0, budgetRefusals = 0, touched = 0,
		untouched = 0, outsideRange = 0, largeDraws = 0, hugeArrays = 0, oddBudgetSeeds = 0, copyUndone = 0, basedFlips = 0;
};

void compareDraw(Side &recorded, const SoftwareBindings &b, uint32_t invalidBefore, size_t drawsBefore, uint32_t count, Coverage &cov)
{
	const std::vector<DrawRecord> &draws = recorded.rec->draws();
	if (draws.size() != drawsBefore + 1)
	{
		fail("the recorder recorded the draw");
		return;
	}
	const DrawRecord &r = draws.back();
	const SoftwareDevice &sw = *recorded.sw;
	bool same = std::memcmp(r.textures, b.textures, sizeof(b.textures)) == 0 && r.renderTarget == b.renderTarget
		&& r.depthStencil == b.depthStencil && r.stream == b.stream && r.stride == b.stride && r.indices == b.indices
		&& r.baseVertex == b.baseVertex && r.vertexShader == b.vertexShader && r.pixelShader == b.pixelShader
		&& r.fvf == (b.vertexShader.valid() ? 0 : b.fvf);
	if (!same)
		fail("the draw record's bindings are the device's");
	for (uint32_t i = 0; i < RS_COUNT && same; ++i)
		if (r.renderStates[i] != sw.renderState(RenderState(i)))
		{
			fail("the draw record's render states are the device's");
			same = false;
		}
	for (uint32_t s = 0; s < MAX_TEXTURE_STAGES && same; ++s)
		for (uint32_t i = 0; i < TSS_COUNT && same; ++i)
			if (r.stageStates[s][i] != sw.textureStageState(s, TextureStageState(i)))
			{
				fail("the draw record's stage states are the device's");
				same = false;
			}
	const bool refused = sw.stats().invalidDraws != invalidBefore;
	if ((r.geometryDigest == 0) != (refused || count == 0))
		fail(refused ? "a draw the device refused has geometry in the record" : "a draw the device took has no geometry in the record");
	cov.digested += r.geometryDigest != 0;
	cov.invalid += refused;
}

void run(uint64_t seed, uint32_t calls, bool verbose, Coverage &cov)
{
	s_seed = seed;
	Rng rng{ seed * 0x2545f4914f6cdd1dull + 1 };
	Side sides[2];
	// Every fourth seed: caps without texture size limits, so that extents
	// up to 2^32 - 1 reach the budget's arithmetic.
	Caps caps = softwareDefaultCaps();
	if (seed % 4 == 0)
		caps.maxTextureWidth = caps.maxTextureHeight = caps.maxVolumeExtent = 0xffffffffu;
	for (int i = 0; i < 2; ++i)
	{
		sides[i].sw = createSoftwareDevice(16, 16, &caps, kBudget);
		if (!sides[i].sw)
		{
			fail("the software device is created");
			return;
		}
	}
	// On the same seeds a third device with a budget of 2^64 - 1, given only
	// textures whose arrays would exceed PTRDIFF_MAX bytes (the budget does
	// not refuse them; the arrays' limits must, before any allocation).
	std::unique_ptr<SoftwareDevice> unbounded;
	if (seed % 4 == 0)
		unbounded = createSoftwareDevice(4, 4, &caps, UINT64_MAX);
	RecorderLimits limits;
	limits.copyBudget = kBudget;
	// Every fifth seed a copy budget below the target's (which then creates
	// buffers the recorder destroys again): the bare side would decide
	// differently, so both sides are recorders with the same limits there,
	// and the draw records are still checked against the device.
	static const uint64_t kOddCopyBudgets[] = { 4096, 16384, 65536, uint64_t(1) << 20, (uint64_t(3) << 20) + 7 };
	const bool oddBudget = seed % 5 == 2;
	if (oddBudget)
	{
		limits.copyBudget = kOddCopyBudgets[(seed / 5) % 5];
		sides[0].rec.reset(new Recorder(*sides[0].sw, limits));
		++cov.oddBudgetSeeds;
	}
	sides[1].rec.reset(new Recorder(*sides[1].sw, limits));
	uint32_t textures = 3, buffers = 1, shaders = 1;	// next ids (approximately: the handles picked range a bit beyond)
	static float constants[MAX_VERTEX_SHADER_CONSTANTS * 4];
	static uint8_t upVertices[8192];
	// Buffer locks left outstanding (they nest), per buffer. A draw from a
	// locked buffer is the caller's error in D3D8, and the two sides differ
	// there by design (the recorder's copy reaches the device at the unlock):
	// before each draw and at the end, they are all unlocked.
	std::map<uint32_t, uint32_t> outstanding;
	// Texture levels left locked (texture, level, face): unlocks and destroys
	// often pick them, so that a lock outliving its texture is exercised.
	std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> textureLocks;
	// Live buffers of each kind, for the state that makes draws drawable.
	std::vector<uint32_t> vertexBuffers, indexBuffers;
	auto forget = [](std::vector<uint32_t> &v, uint32_t id) {
		for (size_t i = 0; i < v.size(); ++i)
			if (v[i] == id)
				v[i] = v.back(), v.pop_back(), --i;
	};
	auto unlockAll = [&]() {
		for (const auto &o : outstanding)
			for (uint32_t i = 0; i < o.second; ++i)
				for (Side &s : sides)
					s.dev().unlockBuffer(BufferHandle{ o.first });
		outstanding.clear();
	};
	for (s_call = 0; s_call < calls; ++s_call)
	{
		++cov.calls;
		const uint32_t op = rng.below(100);
		auto texture = [&]() { return TextureHandle{ rng.below(textures + 2) }; };
		auto buffer = [&]() { return BufferHandle{ rng.below(buffers + 2) }; };
		if (op < 4)
		{
			TextureDesc d = {};
			const uint32_t type = rng.below(10);
			d.type = TextureType(type < 6 ? 0 : type < 8 ? 1 : type < 9 ? 2 : 3);
			d.width = rng.chance(85) ? rng.pick(kExtents) % 33 + (rng.chance(50) ? 1 : 0) : rng.pick(kExtents);
			d.height = rng.chance(30) ? d.width : (rng.chance(85) ? rng.pick(kExtents) % 33 : rng.pick(kExtents));
			d.depth = rng.chance(90) ? 1 + rng.below(4) : rng.pick(kExtents);
			d.levels = rng.pick(kLevels);
			d.format = Format(rng.below(FMT_COUNT + 2));
			d.depthFormat = DepthFormat(rng.below(8));
			d.usage = rng.pick(kUsages);
			d.pool = Pool(rng.below(3));
			TextureHandle h[2];
			for (int i = 0; i < 2; ++i)
				h[i] = sides[i].dev().createTexture(d);
			if (!(h[0] == h[1]))
				fail("both devices create the same texture handle");
			if (h[0].valid())
				textures = h[0].id + 1;
			if (unbounded && rng.chance(20))
			{
				// A depth surface of more than 2^61 pixels (4 bytes of depth
				// each: beyond PTRDIFF_MAX), or a 1-byte volume of more than
				// 2^59 texels (16 bytes of cache each).
				TextureDesc u = {};
				const bool depth = rng.chance(50);
				u.type = depth ? TextureType::Texture2D : TextureType::Volume;
				u.width = depth ? 0x5a827a00u + uint32_t(rng.next() % 0xa57d8600u) : 65536;
				u.height = depth ? 0x5a827a00u + uint32_t(rng.next() % 0xa57d8600u) : 65535 + rng.below(2);
				u.depth = depth ? 1 : 0x08100000u + uint32_t(rng.next() % 0xf7f00000u);
				u.levels = rng.below(3);
				u.format = depth ? FMT_UNKNOWN : rng.chance(50) ? FMT_A8 : FMT_L8;
				u.depthFormat = depth ? (rng.chance(50) ? ZFMT_D24S8 : ZFMT_D16) : ZFMT_UNKNOWN;
				u.usage = depth ? USAGE_DEPTHSTENCIL : 0;
				const uint64_t used = unbounded->memoryUsed();
				try
				{
					if (unbounded->createTexture(u).valid() || unbounded->memoryUsed() != used || unbounded->stats().allocationFailures)
						fail("a texture whose arrays exceed PTRDIFF_MAX bytes is refused before any allocation (budget 2^64 - 1)");
				}
				catch (...)
				{
					fail("no exception leaves createTexture (budget 2^64 - 1, arrays beyond PTRDIFF_MAX bytes)");
				}
				++cov.hugeArrays;
			}
		}
		else if (op < 6)
		{
			const bool locked = !textureLocks.empty() && rng.chance(40);
			const TextureHandle t = locked ? TextureHandle{ std::get<0>(textureLocks[rng.below(uint32_t(textureLocks.size()))]) } : texture();
			for (Side &s : sides)
				s.dev().destroyTexture(t);
		}
		else if (op < 14)
		{
			// Lock a level (or region), write into what the lock grants, unlock (mostly).
			const TextureHandle t = texture();
			const uint32_t level = rng.pick(kLockLevels), face = rng.pick(kFaces), flags = rng.pick(kLockFlags);
			const bool useRegion = rng.chance(40);
			Box region = {};
			region.left = rng.below(6);
			region.top = rng.below(6);
			region.right = region.left + rng.below(9);
			region.bottom = region.top + rng.below(9);
			region.front = rng.below(3);
			region.back = region.front + rng.below(3);
			if (rng.chance(5))
				region.right = 0xffffffffu, region.back = 0x80000000u;
			const uint64_t data = rng.next();
			const bool unlock = rng.chance(85);
			LockedBox b[2];
			for (int i = 0; i < 2; ++i)
			{
				Device &d = sides[i].dev();
				b[i] = d.lockTexture(t, level, face, useRegion ? &region : nullptr, flags);
				if (b[i].data && !(flags & LOCK_READONLY))	// a read-only lock is not written
				{
					// Every row and slice of the locked region.
					const TextureDesc desc = d.textureDesc(t);
					const Box e = d.levelExtent(t, level);
					const Box r = useRegion ? region : Box{ 0, 0, e.right, e.bottom, 0, e.back };
					const uint32_t unit = formatIsCompressed(desc.format) ? 4 : 1;
					const uint32_t rows = (r.bottom - r.top + unit - 1) / unit, rowBytes = (r.right - r.left + unit - 1) / unit * formatBytes(desc.format);
					const uint32_t slices = desc.type == TextureType::Volume ? (useRegion ? r.back - r.front : e.back) : 1;
					for (uint32_t z = 0; z < slices; ++z)
						for (uint32_t y = 0; y < rows; ++y)
							fillPattern(static_cast<uint8_t *>(b[i].data) + size_t(z) * b[i].slicePitch + size_t(y) * b[i].pitch, rowBytes,
								data + z * 977 + y, 0);
				}
				if (unlock)
					d.unlockTexture(t, level, face);
			}
			if (!b[0].data != !b[1].data || b[0].pitch != b[1].pitch)
				fail("both devices answer a texture lock alike");
			if (b[0].data && !unlock)
				textureLocks.emplace_back(t.id, level, face);
			cov.textureLocks += b[0].data != nullptr;
			cov.lockRefused += b[0].data == nullptr;
		}
		else if (op < 16)
		{
			TextureHandle t = texture();
			uint32_t level = rng.pick(kLockLevels), face = rng.pick(kFaces);
			if (!textureLocks.empty() && rng.chance(70))
			{
				const uint32_t i = rng.below(uint32_t(textureLocks.size()));
				t.id = std::get<0>(textureLocks[i]);
				level = std::get<1>(textureLocks[i]);
				face = std::get<2>(textureLocks[i]);
				textureLocks[i] = textureLocks.back();
				textureLocks.pop_back();
			}
			for (Side &s : sides)
				s.dev().unlockTexture(t, level, face);
		}
		else if (op < 18)
		{
			const TextureHandle a = texture(), b = rng.chance(20) ? a : texture();
			const uint32_t sl = rng.pick(kLockLevels) % 4, dl = rng.pick(kLockLevels) % 4;
			Rect r = { int32_t(rng.below(6)) - 1, int32_t(rng.below(6)) - 1, int32_t(rng.below(12)), int32_t(rng.below(12)) };
			if (rng.chance(5))
				r.right = 0x7fffffff;
			const int32_t x = rng.chance(90) ? int32_t(rng.below(6)) : int32_t(0x7ffffff0), y = rng.chance(90) ? int32_t(rng.below(6)) : -1;
			const bool whole = rng.chance(30);
			bool ok[2];
			for (int i = 0; i < 2; ++i)
				ok[i] = sides[i].dev().copyTexture(a, sl, whole ? nullptr : &r, b, dl, x, y);
			if (ok[0] != ok[1])
				fail("both devices answer a copy alike");
		}
		else if (op < 19)
		{
			const TextureHandle t = texture();
			const uint32_t lod = rng.pick(kLockLevels);
			for (Side &s : sides)
				s.dev().setTextureLod(t, lod);
		}
		else if (op < 22)
		{
			BufferDesc d = {};
			const uint32_t kind = rng.below(10);
			d.kind = BufferKind(kind < 6 ? 0 : kind < 8 ? 1 : kind < 9 ? 2 : 3);
			d.size = rng.chance(92) ? rng.pick(kBufferSizes) : rng.pick(kHugeSizes);
			d.usage = rng.pick(kUsages) & ~uint32_t(USAGE_RENDERTARGET | USAGE_DEPTHSTENCIL);
			d.fvf = rng.pick(kFvfs);
			d.pool = Pool(rng.below(3));
			BufferHandle h[2];
			for (int i = 0; i < 2; ++i)
				h[i] = sides[i].dev().createBuffer(d);
			if (!(h[0] == h[1]))
				fail("both devices create the same buffer handle");
			const std::string &created = sides[1].rec->lines().back();
			const char *const undone = " (recorder: beyond the copy budget)";
			if (created.size() > std::strlen(undone) && created.compare(created.size() - std::strlen(undone), std::string::npos, undone) == 0)
				++buffers, ++cov.copyUndone;	// the target consumed a handle number
			if (h[0].valid())
			{
				buffers = h[0].id + 1;
				if (d.kind == BufferKind::Vertex && d.size >= 48)
					vertexBuffers.push_back(h[0].id);
				else if ((d.kind == BufferKind::Index16 || d.kind == BufferKind::Index32) && d.size >= 6)
					indexBuffers.push_back(h[0].id);
			}
		}
		else if (op < 23)
		{
			const BufferHandle b = buffer();
			for (Side &s : sides)
				s.dev().destroyBuffer(b);
			outstanding.erase(b.id);
			forget(vertexBuffers, b.id);
			forget(indexBuffers, b.id);
		}
		else if (op < 32)
		{
			// Lock a range, write all of it, unlock (mostly: locks nest).
			const BufferHandle b = buffer();
			const uint32_t offset = rng.pick(kOffsets), size = rng.chance(40) ? 0 : rng.pick(kOffsets), flags = rng.pick(kLockFlags);
			const uint64_t data = rng.next();
			const bool unlock = rng.chance(80);
			void *p[2];
			for (int i = 0; i < 2; ++i)
			{
				Device &d = sides[i].dev();
				p[i] = d.lockBuffer(b, offset, size, flags);
				if (p[i] && !(flags & LOCK_READONLY))	// a read-only lock is not written
				{
					const BufferDesc desc = d.bufferDesc(b);
					fillPattern(static_cast<uint8_t *>(p[i]), size ? size : desc.size - offset, data,
						desc.kind == BufferKind::Index16 ? 2 : desc.kind == BufferKind::Index32 ? 4 : 0);
				}
				if (unlock)
					d.unlockBuffer(b);
			}
			if (!p[0] != !p[1])
				fail("both devices answer a buffer lock alike");
			if (p[0] && !unlock)
				++outstanding[b.id];
			cov.bufferLocks += p[0] != nullptr;
			cov.lockRefused += p[0] == nullptr;
		}
		else if (op < 34 && rng.chance(10))
		{
			// Locks nested around MAX_BUFFER_LOCKS deep (the deeper ones are
			// refused by both devices alike), then as many unlocks.
			const BufferHandle b = buffer();
			const uint32_t depth = MAX_BUFFER_LOCKS - 2 + rng.below(6);
			uint32_t granted[2] = { 0, 0 };
			for (int i = 0; i < 2; ++i)
				for (uint32_t k = 0; k < depth; ++k)
					granted[i] += sides[i].dev().lockBuffer(b, 0, 0, LOCK_READONLY) != nullptr;
			if (granted[0] != granted[1])
				fail("both devices grant nested buffer locks alike");
			for (int i = 0; i < 2; ++i)
				for (uint32_t k = 0; k < granted[i]; ++k)
					sides[i].dev().unlockBuffer(b);
		}
		else if (op < 34)
		{
			const BufferHandle b = buffer();
			for (Side &s : sides)
				s.dev().unlockBuffer(b);
			auto it = outstanding.find(b.id);
			if (it != outstanding.end() && --it->second == 0)
				outstanding.erase(it);
		}
		else if (op < 36)
		{
			// A vertex shader (a declaration and a function) or a pixel shader
			// from random token arrays; sometimes a shorter count than the array
			// (a prefix), a null array, or a count beyond MAX_SHADER_TOKENS over
			// a one-token array (refused before any token is read).
			const bool vertex = rng.chance(50);
			Tokens decl = randomTokens(rng, true, false), fn = randomTokens(rng, false, !vertex);
			uint32_t declCount = decl.n, fnCount = fn.n;
			if (rng.chance(10))
				declCount = rng.below(decl.n + 1);
			if (rng.chance(10))
				fnCount = rng.below(fn.n + 1);
			if (rng.chance(3))
				fnCount = rng.chance(50) ? MAX_SHADER_TOKENS + 1 : 0xffffffffu, fn.n = 1;
			const bool nullDecl = rng.chance(4), nullFn = rng.chance(4);
			const uint32_t *dp = nullDecl ? nullptr : decl.p.get(), *fp = nullFn ? nullptr : fn.p.get();
			if (fn.n == 1 && fnCount > 1)
				fp = fn.p.get();	// the hostile count: the array really is one token long
			const uint32_t declLength = referenceLength(dp, declCount, true, false);
			const uint32_t fnLength = referenceLength(fp, fnCount, false, !vertex);
			const bool valid = fnLength && (!vertex || declLength);
			cov.unterminated += !valid;
			ShaderHandle h[2];
			const uint32_t refusalsBefore = sides[0].sw->stats().budgetRefusals;
			for (int i = 0; i < 2; ++i)
			{
				Device &d = sides[i].dev();
				h[i] = vertex ? d.createVertexShader(dp, declCount, fp, fnCount) : d.createPixelShader(fp, fnCount);
			}
			if (!(h[0] == h[1]))
				fail("both devices create the same shader handle");
			if (h[0].valid() && !valid)
				fail("a shader token array the reference parse refuses was accepted");
			if (!h[0].valid() && valid && sides[0].sw->stats().budgetRefusals == refusalsBefore)
				fail("a valid shader token array was refused (not for the budget)");
			// The recorder digests the tokens up to the END, and only for a
			// shader created.
			char expect[160];
			const unsigned long long fd = h[0].valid() ? (unsigned long long)fnv1a64(fp, size_t(fnLength) * 4) : 0;
			if (vertex)
				std::snprintf(expect, sizeof(expect), "createVertexShader decl=%016llx code=%016llx tokens=%u,%u -> #%u",
					h[0].valid() ? (unsigned long long)fnv1a64(dp, size_t(declLength) * 4) : 0ull, fd, declCount, fnCount, h[0].id);
			else
				std::snprintf(expect, sizeof(expect), "createPixelShader code=%016llx tokens=%u -> #%u", fd, fnCount, h[0].id);
			if (sides[1].rec->lines().empty() || sides[1].rec->lines().back() != expect)
				fail("the recorder's shader line digests the tokens up to the END (nothing for a refused one)");
			cov.shadersMade += h[0].valid();
			cov.shadersRefused += !h[0].valid();
			if (h[0].valid())
				shaders = h[0].id + 1;
		}
		else if (op < 38)
		{
			const ShaderHandle s = { rng.below(shaders + 2) };
			const uint32_t what = rng.below(4);
			const uint32_t code = rng.chance(50) ? vertexShaderCode(s) : rng.pick(kFvfs);
			for (Side &side : sides)
			{
				Device &d = side.dev();
				if (what == 0)
					d.destroyShader(s);
				else if (what == 1)
					d.setVertexShader(s);
				else if (what == 2)
					d.setPixelShader(s);
				else
					setVertexShaderCode(d, code);
			}
		}
		else if (op < 40)
		{
			const uint32_t reg = rng.chance(80) ? rng.below(100) : rng.pick(kStarts), count = rng.chance(80) ? rng.below(100) : rng.pick(kStarts);
			const bool pixel = rng.chance(50), null = rng.chance(10);
			for (Side &s : sides)
			{
				if (pixel)
					s.dev().setPixelShaderConstants(reg, null ? nullptr : constants, count);
				else
					s.dev().setVertexShaderConstants(reg, null ? nullptr : constants, count);
			}
		}
		else if (op < 43)
		{
			const TextureHandle c = rng.chance(30) ? sides[0].sw->backBuffer() : texture();
			const TextureHandle z = rng.chance(30) ? sides[0].sw->depthBuffer() : rng.chance(30) ? TextureHandle{ 0 } : texture();
			for (Side &s : sides)
				s.dev().setRenderTarget(c, z);
			cov.targets += !(sides[0].sw->renderTarget() == sides[0].sw->backBuffer());
		}
		else if (op < 44)
		{
			const TextureHandle t = rng.chance(50) ? sides[0].sw->renderTarget() : texture();
			const TextureDesc desc = sides[0].dev().textureDesc(t);
			const bool exact = rng.chance(80), null = rng.chance(10);
			const uint32_t w = exact ? desc.width : rng.pick(kExtents), h = exact ? desc.height : rng.pick(kExtents);
			std::vector<uint8_t> px[2];
			bool ok[2];
			for (int i = 0; i < 2; ++i)
			{
				px[i].assign(size_t(desc.width) * desc.height * 4 + 4, 0);
				ok[i] = sides[i].dev().readPixels(t, null ? nullptr : px[i].data(), w, h);
			}
			if (ok[0] != ok[1] || px[0] != px[1])
				fail("both devices read the same pixels");
		}
		else if (op < 54)
		{
			const RenderState st = RenderState(rng.chance(90) ? rng.pick(kStates) : rng.below(RS_COUNT + 4));
			const uint32_t v = rng.chance(85) ? rng.pick(kStateValues) : uint32_t(rng.next());
			for (Side &s : sides)
				s.dev().setRenderState(st, v);
		}
		else if (op < 62)
		{
			const uint32_t stage = rng.chance(90) ? rng.below(3) : rng.below(MAX_TEXTURE_STAGES + 2);
			const TextureStageState st = TextureStageState(rng.below(TSS_COUNT + 2));
			const uint32_t v = rng.chance(85) ? rng.pick(kStageValues) : uint32_t(rng.next());
			for (Side &s : sides)
				s.dev().setTextureStageState(stage, st, v);
		}
		else if (op < 66)
		{
			const uint32_t stage = rng.chance(90) ? rng.below(3) : rng.below(MAX_TEXTURE_STAGES + 2);
			const TextureHandle t = texture();
			for (Side &s : sides)
				s.dev().setTexture(stage, t);
		}
		else if (op < 69)
		{
			static const uint32_t kTransforms[] = { TS_WORLD, TS_VIEW, TS_PROJECTION, TS_TEXTURE0, TS_TEXTURE0 + 1 };
			const TransformState ts = TransformState(rng.chance(90) ? rng.pick(kTransforms) : rng.below(300));
			const Matrix4 m = matrixFrom(rng);
			for (Side &s : sides)
				s.dev().setTransform(ts, m);
		}
		else if (op < 71)
		{
			const uint32_t what = rng.below(4);
			// Material and Light are D3D8's layouts: all floats, after the
			// light's type.
			Material mat = {};
			Light l = {};
			float f[32];
			for (float &v : f)
				v = kFloats[rng.below(sizeof(kFloats) / sizeof(kFloats[0]))];
			static_assert(sizeof(Material) <= sizeof(f) && sizeof(Light) - 4 <= sizeof(f), "the float pool covers both");
			std::memcpy(&mat, f, sizeof(Material));
			std::memcpy(reinterpret_cast<uint8_t *>(&l) + 4, f, sizeof(Light) - 4);
			l.type = LightType(rng.below(5));
			const uint32_t index = rng.below(MAX_LIGHTS + 2);
			const bool enable = rng.chance(60);
			float plane[4] = { kFloats[rng.below(5)], kFloats[rng.below(5)], kFloats[rng.below(5)], kFloats[rng.below(8)] };
			const bool nullPlane = rng.chance(20);
			for (Side &s : sides)
			{
				Device &d = s.dev();
				if (what == 0)
					d.setMaterial(mat);
				else if (what == 1)
					d.setLight(index, l);
				else if (what == 2)
					d.enableLight(index, enable);
				else
					d.setClipPlane(index % (MAX_CLIP_PLANES + 1), nullPlane ? nullptr : plane);
			}
		}
		else if (op < 73)
		{
			Viewport vp = { rng.below(6), rng.below(6), rng.below(20), rng.below(20), 0.0f, 1.0f };
			if (rng.chance(10))
				vp.x = 0x80000000u, vp.width = 0xffffffffu;
			if (rng.chance(10))
				vp.minZ = 0.5f, vp.maxZ = 0.25f;
			for (Side &s : sides)
				s.dev().setViewport(vp);
		}
		else if (op < 76)
		{
			const uint32_t fvf = rng.chance(80) ? kFvfs[rng.below(8)] : rng.pick(kFvfs);	// mostly with a position
			for (Side &s : sides)
				s.dev().setFvf(fvf);
		}
		else if (op < 79)
		{
			const BufferHandle b = buffer();
			const uint32_t stream = rng.chance(90) ? 0 : 1 + rng.below(3);
			const uint32_t stride = rng.chance(60) ? fvfStride(sides[0].sw->bindings().fvf) + (rng.chance(80) ? 0 : 4 * rng.below(5))
				: rng.pick(kStrides);
			for (Side &s : sides)
				s.dev().setStreamSource(stream, b, stride);
		}
		else if (op < 81)
		{
			const BufferHandle b = buffer();
			const uint32_t base = rng.pick(kBases);
			for (Side &s : sides)
				s.dev().setIndices(b, base);
		}
		else if (op < 83)
		{
			Rect rects[4];
			for (Rect &r : rects)
				r = Rect{ int32_t(rng.below(20)) - 2, int32_t(rng.below(20)) - 2, int32_t(rng.below(20)), int32_t(rng.below(20)) };
			if (rng.chance(10))
				rects[0] = Rect{ -2147483647 - 1, -2147483647 - 1, 2147483647, 2147483647 };
			const uint32_t flags = rng.below(8), color = uint32_t(rng.next()), stencil = rng.below(256);
			const float z = kFloats[rng.below(sizeof(kFloats) / sizeof(kFloats[0]))];
			const bool useRects = rng.chance(40);
			const uint32_t count = useRects ? rng.below(5) : (rng.chance(80) ? 0 : 0xffffffffu);
			for (Side &s : sides)
				s.dev().clear(flags, color, z, stencil, useRects ? rects : nullptr, count);
		}
		else if (op < 97)
		{
			// Draws.
			unlockAll();
			const uint32_t kind = rng.below(3);
			PrimitiveType type = PrimitiveType(rng.chance(85) ? PT_TRIANGLELIST + rng.below(3) : rng.below(8));
			// Mostly arguments a buffer of up to 1 KB can satisfy; the rest
			// from the hostile lists.
			const bool sane = rng.chance(75);
			uint32_t count = sane ? 1 + rng.below(4) : rng.pick(kCounts);
			uint32_t start = sane ? rng.below(3) : rng.pick(kStarts), minIndex = rng.chance(70) ? rng.below(4) : rng.pick(kStarts);
			const uint32_t vertexCount = rng.chance(70) ? 1 + rng.below(16) : rng.pick(kVertexCounts);
			const uint64_t data = rng.next();
			uint32_t stride = rng.chance(70) ? fvfStride(sides[0].sw->bindings().fvf) + (rng.chance(80) ? 0 : 4 * rng.below(4))
				: rng.pick(kStrides);
			const bool null = rng.chance(5);
			// Often rebind a live buffer first (a drawPrimitiveUP unbinds the
			// stream; random handles rarely name a live vertex buffer).
			const bool rebind = sane && kind != 2 && rng.chance(60) && !vertexBuffers.empty();
			const BufferHandle vb = { rebind ? vertexBuffers[rng.below(uint32_t(vertexBuffers.size()))] : 0 };
			const BufferHandle ib = { rebind && !indexBuffers.empty() ? indexBuffers[rng.below(uint32_t(indexBuffers.size()))] : 0 };
			// Half the indexed draws through a base vertex (the digest must
			// follow it: the vertex an index names is base + index).
			const uint32_t base = rng.chance(50) ? 1 + rng.below(3) : 0;
			if (rebind)
				for (Side &s : sides)
				{
					s.dev().setStreamSource(0, vb, fvfStride(sides[0].sw->bindings().fvf));
					if (kind == 1)
						s.dev().setIndices(ib, base);
				}
			// Sometimes a valid draw of every vertex of a large buffer (a strip
			// of up to some 270,000 triangles): its scratch must not scale
			// with it (the 16 MiB allocation guard).
			bool large = false;
			if (rebind && kind == 0 && rng.chance(10))
			{
				const BufferDesc d = sides[0].sw->bufferDesc(vb);
				const uint32_t vertexStride = fvfStride(sides[0].sw->bindings().fvf);
				if (d.size >= 65536 && vertexStride && (sides[0].sw->bindings().fvf & FVF_POSITION_MASK))
					large = true, count = d.size / vertexStride - 2, type = PT_TRIANGLESTRIP;
			}
			// A user-pointer draw reads (n - 1) * stride + the FVF's size of the
			// caller's memory (Device.h): the vertices are a heap array of exactly
			// that size when the draw is one the device may take (so ASan sees
			// any read past it), else upVertices, which a refused draw must not
			// read beyond either. Counts the device may read are kept to 8; larger
			// ones only above the caps' maximum (refused before any vertex is read).
			std::unique_ptr<uint8_t[]> exact;
			const uint8_t *vertices = upVertices;
			if (kind == 2)
			{
				if (count > 8 && count <= sides[0].sw->caps().maxPrimitiveCount)
					count = 8;
				fillPattern(upVertices, sizeof(upVertices), data, 0);
				const uint32_t fvf = sides[0].sw->bindings().fvf, vertexSize = fvfStride(fvf);
				const uint64_t n = primitiveVertexCount(type, count);
				if (n && count <= 8 && (fvf & FVF_POSITION_MASK) && stride >= vertexSize && stride <= sides[0].sw->caps().maxStreamStride)
				{
					const size_t size = size_t(n - 1) * stride + vertexSize;
					exact.reset(new uint8_t[size]);
					std::memcpy(exact.get(), upVertices, size);
					vertices = exact.get();
				}
			}
			if (large)
				start = 0, ++cov.largeDraws;
			const SoftwareBindings before = sides[1].sw->bindings();
			const uint32_t invalidBefore = sides[1].sw->stats().invalidDraws;
			const size_t drawsBefore = sides[1].rec->draws().size();
			for (Side &s : sides)
			{
				Device &d = s.dev();
				if (kind == 0)
					d.drawPrimitive(type, start, count);
				else if (kind == 1)
					d.drawIndexedPrimitive(type, minIndex, vertexCount, start % 64, count);
				else
					d.drawPrimitiveUP(type, count, null ? nullptr : vertices, stride);
			}
			compareDraw(sides[1], before, invalidBefore, drawsBefore, count, cov);
			++cov.draws;
			// The digest is exact: one byte of the vertex memory changed, the
			// same draw again. A byte of a vertex the draw reads (its FVF-sized
			// part; an indexed draw's vertices are the ones its indices name)
			// must change the digest, any other byte must not.
			const uint64_t g = sides[1].rec->draws().size() == drawsBefore + 1 ? sides[1].rec->draws().back().geometryDigest : 0;
			if (g != 0 && rng.chance(30))
			{
				const uint32_t vertexSize = fvfStride(before.fvf), drawStride = kind == 2 ? stride : before.stride;
				const uint64_t n = primitiveVertexCount(type, count);
				std::vector<uint8_t> vbBytes, ibBytes;
				auto copyOf = [&](BufferHandle b, std::vector<uint8_t> &out) {
					Device &d = sides[1].dev();
					const uint32_t size = d.bufferDesc(b).size;
					if (const void *p = d.lockBuffer(b, 0, 0, LOCK_READONLY))
					{
						out.assign(static_cast<const uint8_t *>(p), static_cast<const uint8_t *>(p) + size);
						d.unlockBuffer(b);
					}
				};
				uint64_t memory = 0;
				if (kind == 2)
					memory = (n - 1) * drawStride + vertexSize;	// exactly the array (the device took the draw)
				else
				{
					copyOf(before.stream, vbBytes);
					memory = vbBytes.size();
					if (kind == 1)
						copyOf(before.indices, ibBytes);
				}
				const uint64_t offset = rng.next() % memory, vertex = offset / drawStride;
				bool touched = offset % drawStride < vertexSize;
				if (kind == 0)
					touched = touched && vertex >= start && vertex < start + n;
				else if (kind == 1)
				{
					const unsigned isz = sides[1].dev().bufferDesc(before.indices).kind == BufferKind::Index32 ? 4 : 2;
					bool named = false, outside = false;
					for (uint64_t i = 0; i < n; ++i)
					{
						const uint8_t *q = ibBytes.data() + (start % 64 + i) * isz;
						const uint32_t index = isz == 4 ? uint32_t(q[0] | (q[1] << 8) | (q[2] << 16) | (uint32_t(q[3]) << 24)) : uint32_t(q[0] | (q[1] << 8));
						named = named || uint64_t(before.baseVertex) + index == vertex;
						outside = outside || index < minIndex || uint64_t(index) >= uint64_t(minIndex) + vertexCount;
					}
					touched = touched && named;
					cov.outsideRange += outside;
					cov.basedFlips += before.baseVertex != 0;
				}
				if (kind == 2)
					exact[offset] ^= 0x5a;
				else
					for (Side &side : sides)
						if (uint8_t *p = static_cast<uint8_t *>(side.dev().lockBuffer(before.stream, uint32_t(offset), 1, 0)))
						{
							*p ^= 0x5a;
							side.dev().unlockBuffer(before.stream);
						}
				const SoftwareBindings again = sides[1].sw->bindings();
				const uint32_t invalidAgain = sides[1].sw->stats().invalidDraws;
				const size_t drawsAgain = sides[1].rec->draws().size();
				for (Side &side : sides)
				{
					Device &d = side.dev();
					if (kind == 0)
						d.drawPrimitive(type, start, count);
					else if (kind == 1)
						d.drawIndexedPrimitive(type, minIndex, vertexCount, start % 64, count);
					else
						d.drawPrimitiveUP(type, count, exact.get(), stride);
				}
				compareDraw(sides[1], again, invalidAgain, drawsAgain, count, cov);
				const uint64_t g2 = sides[1].rec->draws().size() == drawsAgain + 1 ? sides[1].rec->draws().back().geometryDigest : 0;
				if (touched && g2 == g)
					fail("a byte of a vertex the draw reads changed, the geometry digest did not");
				if (!touched && g2 != g)
					fail("a byte the draw does not read changed the geometry digest");
				cov.touched += touched;
				cov.untouched += !touched;
			}
		}
		else if (op < 98 && rng.chance(60))
		{
			// A drawable state, so that draws reach the rasterizer often:
			// solid fill, no shaders, no culling, no depth/alpha/stencil test,
			// the identity or a perspective transform, the FVF a buffer has.
			const bool perspective = rng.chance(40);
			Matrix4 proj = Matrix4::identity(), view = Matrix4::identity();
			if (perspective)
			{
				proj = Matrix4{};
				proj.m[0][0] = proj.m[1][1] = 0x1.d3d1a2p+0f;
				proj.m[2][2] = 100.0f / 99.5f;
				proj.m[2][3] = 1.0f;
				proj.m[3][2] = -0.5f * 100.0f / 99.5f;
				view.m[3][2] = 4.0f;
			}
			const uint32_t fvf = kFvfs[rng.below(6)];
			const BufferHandle vb = { vertexBuffers.empty() ? 0 : vertexBuffers[rng.below(uint32_t(vertexBuffers.size()))] };
			const BufferHandle ib = { indexBuffers.empty() ? 0 : indexBuffers[rng.below(uint32_t(indexBuffers.size()))] };
			const bool lighting = rng.chance(30);
			for (Side &side : sides)
			{
				Device &d = side.dev();
				d.setRenderState(RS_FILLMODE, FILL_SOLID);
				d.setRenderState(RS_CULLMODE, CULL_NONE);
				d.setRenderState(RS_ZENABLE, 0);
				d.setRenderState(RS_ALPHATESTENABLE, 0);
				d.setRenderState(RS_STENCILENABLE, 0);
				d.setRenderState(RS_LIGHTING, lighting);
				d.setRenderState(RS_COLORWRITEENABLE, 0xf);
				d.setRenderState(RS_CLIPPLANEENABLE, 0);
				d.setPixelShader(ShaderHandle{ 0 });
				d.setFvf(fvf);
				d.setTransform(TS_WORLD, Matrix4::identity());
				d.setTransform(TS_VIEW, view);
				d.setTransform(TS_PROJECTION, proj);
				d.setStreamSource(0, vb, fvfStride(fvf));
				d.setIndices(ib, 0);
				d.setViewport(Viewport{ 0, 0, 16, 16, 0.0f, 1.0f });
			}
		}
		else if (op < 98)
		{
			const uint32_t what = rng.below(5);
			for (Side &s : sides)
			{
				Device &d = s.dev();
				if (what == 0)
					d.beginScene();
				else if (what == 1)
					d.endScene();
				else if (what == 2)
					d.present();
				else if (what == 3)
					d.evictManagedResources();
				else
				{
					GammaRamp g;
					std::memset(&g, 0x5a, sizeof(g));
					d.setGammaRamp(g);
				}
			}
		}
		else
		{
			// Reset, sometimes to a size or format it refuses.
			PresentParams p = { 16, 16, FMT_A8R8G8B8, ZFMT_D24S8, true, 0, nullptr };
			if (rng.chance(30))
				p.backBufferWidth = rng.pick(kExtents);
			if (rng.chance(20))
				p.backBufferFormat = Format(rng.below(FMT_COUNT + 1));
			if (rng.chance(20))
				p.depthFormat = DepthFormat(rng.below(8));
			if (p.backBufferWidth > 32)
				p.backBufferWidth = 0;	// refused either way; never a large allocation
			bool ok[2];
			for (int i = 0; i < 2; ++i)
				ok[i] = sides[i].dev().reset(p);
			if (ok[0] != ok[1])
				fail("both devices answer a reset alike");
			if (sides[0].sw->depthBuffer().id + 1 > textures)
				textures = sides[0].sw->depthBuffer().id + 1;
			if (sides[0].sw->backBuffer().id + 1 > textures)
				textures = sides[0].sw->backBuffer().id + 1;
		}
		// The recorder forwards each call unchanged: the devices' counters
		// agree after every call (the first divergent call is the one named).
		if (std::memcmp(&sides[0].sw->stats(), &sides[1].sw->stats(), sizeof(SoftwareStats)) != 0
			|| sides[0].sw->memoryUsed() != sides[1].sw->memoryUsed())
		{
			fail("both devices have the same stats and hold the same memory after the call (op above)");
			std::printf("     op %u\n", op);
			break;
		}
		if (sides[0].sw->memoryUsed() > kBudget || sides[1].rec->copyBytes() > limits.copyBudget || sides[1].rec->truncated())
		{
			fail("the devices and the recorder's copies stay within their budgets, the record within its own");
			break;
		}
		if (s_oversized)
		{
			std::printf("     an allocation of %zu bytes\n", s_oversized);
			fail("no allocation larger than 16 MiB (an argument-sized one past the budget)");
			s_oversized = 0;
			break;
		}
		if (s_failures > 40)
			break;
	}
	// The recorder forwarded everything: the two devices are the same.
	unlockAll();
	if (std::memcmp(&sides[0].sw->stats(), &sides[1].sw->stats(), sizeof(SoftwareStats)) != 0)
	{
		fail("both devices end with the same stats");
		const uint32_t *a = reinterpret_cast<const uint32_t *>(&sides[0].sw->stats());
		const uint32_t *b = reinterpret_cast<const uint32_t *>(&sides[1].sw->stats());
		for (size_t i = 0; i < sizeof(SoftwareStats) / 4; ++i)
			std::printf("     stats word %zu: %u (bare) %u (recorded)\n", i, a[i], b[i]);
	}
	for (int which = 0; which < 2; ++which)
	{
		const TextureHandle t = which ? sides[0].sw->renderTarget() : sides[0].sw->backBuffer();
		const TextureDesc desc = sides[0].sw->textureDesc(t);
		std::vector<uint8_t> px[2];
		bool ok[2];
		for (int i = 0; i < 2; ++i)
		{
			px[i].assign(size_t(desc.width) * desc.height * 4, 0);
			ok[i] = sides[i].sw->readPixels(t, px[i].data(), desc.width, desc.height);
		}
		if (ok[0] != ok[1] || px[0] != px[1])
			fail("both devices end with the same back buffer and target");
	}
	const SoftwareStats &st = sides[0].sw->stats();
	cov.budgetRefusals += st.budgetRefusals;
	cov.pixels += st.pixelsWritten;
	cov.triangles += st.trianglesRasterized;
	if (verbose)
		std::printf("seed %llu: %u draws, %u invalid, %u triangles rasterized, %u pixels written, %zu stream lines\n",
			(unsigned long long)seed, st.draws, st.invalidDraws, st.trianglesRasterized, st.pixelsWritten, sides[1].rec->lines().size());
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	uint64_t seeds = 50, first = 1;	// native_render_backend_fuzz; native_render_backend_fuzz_long (label long) runs 250
	uint32_t calls = 5000;
	bool verbose = false;
	const char *doc = nullptr;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--doc") == 0 && i + 1 < argc)
		{
			doc = argv[++i];
			continue;
		}
		if (std::strcmp(argv[i], "--seeds") == 0 && i + 1 < argc)
			seeds = std::strtoull(argv[++i], nullptr, 10);
		else if (std::strcmp(argv[i], "--calls") == 0 && i + 1 < argc)
			calls = uint32_t(std::strtoul(argv[++i], nullptr, 10));
		else if (std::strcmp(argv[i], "--first") == 0 && i + 1 < argc)
			first = std::strtoull(argv[++i], nullptr, 10);
		else if (std::strcmp(argv[i], "--verbose") == 0)
			verbose = true;
		else
		{
			std::printf("usage: native_render_backend_fuzz_test [--seeds N] [--calls N] [--first SEED] [--verbose] [--doc DESIGN.md]\n");
			return 2;
		}
	}
	Coverage cov;
	for (uint64_t s = first; s < first + seeds && s_failures <= 40; ++s)
		run(s, calls, verbose, cov);
	char summary[2][1024];
	std::snprintf(summary[0], sizeof(summary[0]), "fuzz: seeds %llu..%llu, %llu calls: %llu draws (%llu with geometry, %llu refused as invalid), %llu triangles "
		"rasterized, %llu pixels written, %llu buffer and %llu texture locks granted, %llu refused, %llu target switches",
		(unsigned long long)first, (unsigned long long)(first + seeds - 1), (unsigned long long)cov.calls,
		(unsigned long long)cov.draws, (unsigned long long)cov.digested, (unsigned long long)cov.invalid,
		(unsigned long long)cov.triangles, (unsigned long long)cov.pixels, (unsigned long long)cov.bufferLocks,
		(unsigned long long)cov.textureLocks, (unsigned long long)cov.lockRefused, (unsigned long long)cov.targets);
	std::snprintf(summary[1], sizeof(summary[1]), "fuzz: %llu shaders created, %llu refused (%llu token arrays invalid); %llu creations refused by the budget; "
		"digests exact: %llu bytes read changed the digest, %llu bytes not read left it (%llu indexed draws naming vertices "
		"outside minIndex/vertexCount, %llu through a base vertex); %llu draws of a whole large buffer; %llu textures beyond PTRDIFF_MAX refused; %llu seeds with a copy budget below the target's, %llu buffers the recorder destroyed again",
		(unsigned long long)cov.shadersMade, (unsigned long long)cov.shadersRefused, (unsigned long long)cov.unterminated,
		(unsigned long long)cov.budgetRefusals, (unsigned long long)cov.touched, (unsigned long long)cov.untouched,
		(unsigned long long)cov.outsideRange, (unsigned long long)cov.basedFlips, (unsigned long long)cov.largeDraws, (unsigned long long)cov.hugeArrays,
		(unsigned long long)cov.oddBudgetSeeds, (unsigned long long)cov.copyUndone);
	std::printf("%s\n%s\n", summary[0], summary[1]);
	if (doc)
	{
		std::ifstream f(doc);
		std::stringstream text;
		text << f.rdbuf();
		if (!f.is_open() || text.str().find(summary[0]) == std::string::npos || text.str().find(summary[1]) == std::string::npos)
			fail("the design document quotes this run's two summary lines verbatim (update them from the lines above)");
	}
	// The generator must reach the pipeline, not only its refusals: a change
	// that made every draw invalid would otherwise pass.
	if (seeds >= 20 && (cov.digested * 20 < cov.draws || cov.pixels < seeds * 50 || cov.triangles < seeds * 5 || cov.textureLocks < seeds
		|| cov.bufferLocks < seeds))
		fail("coverage: draws with geometry, triangles, pixels and locks reached");
	if (seeds >= 20 && (cov.shadersMade < seeds || cov.shadersRefused < seeds || cov.budgetRefusals < seeds || cov.touched < seeds
		|| cov.untouched < seeds || cov.outsideRange < seeds / 4 || cov.largeDraws < seeds / 20 || cov.hugeArrays < seeds / 4 || cov.copyUndone < seeds / 5 || cov.basedFlips < seeds / 2))
		fail("coverage: shaders made and refused, budget refusals, exact-digest checks both ways, indices outside their range");
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
