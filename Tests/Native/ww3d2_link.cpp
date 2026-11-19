// The renderer library linked natively, whole (every object of z_ww3d2 /
// g_ww3d2, $<LINK_LIBRARY:WHOLE_ARCHIVE>), with the D3D8 shim, WWLib, WWMath,
// WWDebug and WWStub's W3D memory pool: the link itself is the check that
// nothing is left undefined (docs/renderer-backend-design.md, section 9: the
// 47 symbols batch 33 measured). Then the native units that closed it,
// through the renderer's own classes, against hand-worked expectations from
// the Windows sources:
//   WWMathD3D.cpp      matrix4.cpp / matrix3d.cpp's element mapping
//   Registry.cpp       registry.cpp's rules (types, defaults, read-only, sizes)
//   render2dsentence   FontCharsClass's glyphs through the shim's GDI
//   FramGrab.cpp       FrameGrabClass's AVI through the shim's AVIFile calls
//   animatedsoundmgr   the real unit, natively (no INI, no sound library)
//   DX8WebBrowser.cpp  no browser
//
//   native_ww3d2_link_<game>_test DIR   (DIR: a new directory for files)

#include <windows.h>

#include <d3dx8math.h>

#include "animatedsoundmgr.h"
#include "dx8webbrowser.h"
#include "framgrab.h"
#include "render2dsentence.h"
#include "WWLib/registry.h"
#include "WWLib/wwstring.h"
#include "WWLib/widestring.h"
#include "WWMath/matrix3d.h"
#include "WWMath/matrix4.h"

#include "D3D8Shim/Window.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string hexWord(uint32_t v)
{
	char b[16];
	std::snprintf(b, sizeof(b), "%08X", unsigned(v));
	return b;
}

void wwmath()
{
	Matrix4x4 m;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			m[i][j] = float(10 * i + j);
	const D3DMATRIX d = To_D3DMATRIX(m);
	bool transposed = true;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			transposed = transposed && d.m[j][i] == float(10 * i + j);
	check(transposed, "To_D3DMATRIX(Matrix4x4): the transpose (WWMath's column vectors, D3D's rows)");
	const Matrix4x4 back = To_Matrix4x4(d);
	bool same = true;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			same = same && back[i][j] == m[i][j];
	check(same, "To_Matrix4x4 undoes it");
	const D3DXMATRIX x = To_D3DXMATRIX(m);
	check(std::memcmp(&x, &d, sizeof(d)) == 0, "To_D3DXMATRIX(Matrix4x4) is the same matrix");
	Matrix3D t;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 4; ++j)
			t[i][j] = float(1 + 10 * i + j);
	const D3DMATRIX e = To_D3DMATRIX(t);
	bool affine = e.m[0][3] == 0 && e.m[1][3] == 0 && e.m[2][3] == 0 && e.m[3][3] == 1;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 4; ++j)
			affine = affine && e.m[j][i] == float(1 + 10 * i + j);
	check(affine, "To_D3DMATRIX(Matrix3D): the transpose, translation in the fourth row, (0 0 0 1) in the fourth column");
	const D3DXMATRIX y = To_D3DXMATRIX(t);
	check(std::memcmp(&y, &e, sizeof(e)) == 0, "To_D3DXMATRIX(Matrix3D) is the same matrix");
}

void registry(const std::string &dir)
{
	const char *key = "SOFTWARE\\Electronic Arts\\EA Games\\Native Test\\Render";
	check(!RegistryClass::Exists(key), "a key that was never created does not exist");
	{
		RegistryClass open(key, false);
		check(!open.Is_Valid(), "opening a missing key without create is invalid");
	}
	{
		RegistryClass r(key);
		check(r.Is_Valid() && RegistryClass::Exists(key) && RegistryClass::Exists("software\\electronic arts\\EA GAMES\\native test\\render\\"),
			"create; key paths compare without case or trailing separator");
		r.Set_Int("Width", 800);
		r.Set_String("Device", "Software");
		r.Set_Float("Gamma", 1.25f);
		r.Set_Bool("Windowed", true);
		const uint8_t blob[5] = { 1, 2, 3, 4, 5 };
		r.Set_Bin("Blob", blob, 5);
		r.Set_String(L"Wide", L"café");
		check(r.Get_Int("width", -1) == 800, "Get_Int (value names without case)");
		check(r.Get_Int("Device", -1) == -1, "a string read as an int is the default (REG_SZ is not REG_DWORD)");
		check(r.Get_Int("Missing", 7) == 7, "a missing value is the default");
		check(r.Get_Float("Gamma", 0) == 1.25f && r.Get_Bool("Windowed", false), "Get_Float (a DWORD of the bits), Get_Bool");
		char buf[16];
		check(std::strcmp(r.Get_String("Device", buf, sizeof(buf), "def"), "Software") == 0, "Get_String into a buffer");
		char small[4];
		check(std::strcmp(r.Get_String("Device", small, sizeof(small), "no"), "no") == 0,
			"a string longer than the buffer reads as the default (ERROR_MORE_DATA)");
		check(std::strcmp(r.Get_String("Width", buf, sizeof(buf), nullptr), "") == 0, "an int read as a string is empty without a default");
		StringClass s;
		r.Get_String("Device", s, "x");
		check(std::strcmp(s.str(), "Software") == 0, "Get_String into a StringClass");
		WideStringClass w;
		r.Get_String(L"Wide", w, L"x");
		check(std::wcscmp(w.Peek_Buffer(), L"café") == 0, "wide strings round-trip");
		check(std::strcmp(r.Get_String("Wide", buf, sizeof(buf), "d"), "caf\xe9") == 0, "a wide string reads narrow as Latin-1");
		check(r.Get_Bin_Size("Blob") == 5 && r.Get_Bin_Size("Device") == 9 && r.Get_Bin_Size("Width") == 4,
			"Get_Bin_Size: binary bytes, a string with its terminator, a DWORD");
		uint8_t out[8] = {};
		r.Get_Bin("Blob", out, 3);
		check(out[0] == 0, "Get_Bin into a buffer too small copies nothing");
		r.Get_Bin("Blob", out, 8);
		check(std::memcmp(out, blob, 5) == 0, "Get_Bin");
		DynamicVectorClass<StringClass> list;
		r.Get_Value_List(list);
		check(list.Count() == 6 && std::strcmp(list[0].str(), "Width") == 0 && std::strcmp(list[5].str(), "Wide") == 0,
			"Get_Value_List in creation order");
		RegistryClass::Set_Read_Only(true);
		r.Set_Int("Width", 1);
		r.Delete_Value("Device");
		check(r.Get_Int("Width", 0) == 800 && r.Get_Int("Missing2", 3) == 3 && r.Get_String("Device", buf, sizeof(buf), "") == buf
			&& std::strcmp(buf, "Software") == 0, "read-only: no write or delete takes effect");
		{
			RegistryClass locked("SOFTWARE\\Native Test Locked");
			check(!locked.Is_Valid(), "read-only: a missing key is not created");
		}
		RegistryClass::Set_Read_Only(false);
		r.Delete_Value("DEVICE");
		check(r.Get_Bin_Size("Device") == 0, "Delete_Value");
	}
	// Save_Registry / Load_Registry: the INI format registry.cpp writes.
	const std::string ini = dir + "/registry.ini";
	char root[] = "SOFTWARE\\Electronic Arts\\EA Games\\Native Test";
	RegistryClass::Save_Registry(ini.c_str(), root);
	std::string text;
	if (FILE *f = std::fopen(ini.c_str(), "rb"))
	{
		char b[4096];
		const size_t n = std::fread(b, 1, sizeof(b), f);
		text.assign(b, n);
		std::fclose(f);
	}
	check(text.find("[SOFTWARE\\Electronic Arts\\EA Games\\Native Test\\Render]") != std::string::npos && text.find("DWORD_Width=800") != std::string::npos
		&& text.find("STRING_Wide=caf\xe9") != std::string::npos && text.find("BIN_Blob") != std::string::npos,
		"Save_Registry writes a section per key, DWORD_ / STRING_ / BIN_ entries");
	RegistryClass::Delete_Registry_Tree(root);
	check(!RegistryClass::Exists("SOFTWARE\\Electronic Arts\\EA Games\\Native Test\\Render"), "Delete_Registry_Tree removes the subkeys");
	char from[] = "SOFTWARE\\Electronic Arts\\EA Games\\Native Test";
	char to[] = "SOFTWARE\\Moved";
	RegistryClass::Load_Registry(ini.c_str(), from, to);
	{
		RegistryClass r("SOFTWARE\\Moved\\Render", false);
		uint8_t out[5] = {};
		r.Get_Bin("Blob", out, 5);
		check(r.Is_Valid() && r.Get_Int("Width", 0) == 800 && r.Get_Float("Gamma", 0) == 1.25f && out[4] == 5,
			"Load_Registry restores the values under the new path");
	}
}

void fonts()
{
	const uint32_t objects = d3d8shim::gdiObjectCount();
	{
		// Reference counted (the asset manager hands fonts out): released, not destroyed.
		FontCharsClass *made = NEW_REF(FontCharsClass, ());
		FontCharsClass &font = *made;
		// 9 points at 96 dpi: a 12-pixel em (the shim's GDI: Arial's metrics,
		// batch 39): cell 13, 'A' advances 667 / 1000 x 12 = 8.
		check(font.Initialize_GDI_Font("Arial", 9, false), "FontCharsClass::Initialize_GDI_Font over the shim's GDI");
		check(font.Get_Char_Height() == 13, "the character height is the font's cell (tmHeight: Arial's 12-pixel em, 13)");
		check(font.Get_Char_Width(L'A') == 9 && font.Get_Char_Spacing(L'A') == 8,
			"'A': the advance 8 and FontCharsClass's overlap column (12 / 8 = 1), spacing 8");
		std::vector<uint16_t> texels(16 * 16, 0x1234);
		font.Blit_Char(L'A', texels.data(), 16 * 2, 2, 1);
		// The glyph's coverage as A4R4G4B4: white where covered, alpha the
		// coverage's top four bits (opaque inside, partial at the edges).
		int opaque = 0, partial = 0, wrong = 0;
		for (int y = 0; y < 13; ++y)
			for (int x = 0; x < 9; ++x)
			{
				const uint16_t t = texels[(1 + y) * 16 + 2 + x];
				if (x < 1)
					continue;	// the overlap column, ORed into what is there
				opaque += t == 0xffff;
				partial += (t & 0x0fff) == 0x0fff && (t >> 12) > 0 && (t >> 12) < 15;
				wrong += t != 0 && (t & 0x0fff) != 0x0fff;
			}
		std::string shown;
		for (int y = 0; y < 15; ++y)
		{
			for (int x = 0; x < 16; ++x)
			{
				const uint16_t t = texels[y * 16 + x];
				shown += t == 0x1234 ? ' ' : t == 0 ? '.' : (t >> 12) >= 12 ? '#' : '+';
			}
			shown += '|';
		}
		// 'A''s bar (glyph row 4) at pixel rows 6-7 crosses the middle (x 4),
		// the row above it (5) has only the sides.
		const auto at = [&](int x, int y) { return texels[(1 + y) * 16 + 2 + x]; };
		check(opaque >= 6 && partial >= 4 && wrong == 0 && at(4, 6) != 0 && at(4, 5) == 0 && at(1, 9) != 0,
			"Blit_Char: the glyph's coverage as A4R4G4B4 (white; opaque inside, partial alpha at the edges), the bar across the middle: "
				+ shown);
		check(texels[0] == 0x1234 && texels[1 * 16 + 1] == 0x1234 && texels[1 * 16 + 11] == 0x1234, "nothing outside the glyph's cell");
		// Characters a 16-bit WCHAR cannot hold (batch 39 and 39b; the native
		// shadow of render2dsentence.cpp): above U+FFFF, and the values a
		// signed 32-bit WCHAR holds as negative numbers (0xFFFFFFE9 is -23,
		// 0x80000041 the smallest int plus 0x41), are drawn as U+FFFD. Before
		// 39b the shadow compared `ch > 0xFFFF`, false for a negative value:
		// the font's tables were indexed at -23 (AddressSanitizer) and far
		// below the table (SIGSEGV).
		const WCHAR replacement = WCHAR(0xFFFD);
		const int spacing = font.Get_Char_Spacing(replacement), width = font.Get_Char_Width(replacement);
		for (const uint32_t value : { 0x1F600u, 0x10FFFFu, 0xFFFFFFE9u, 0x80000041u, 0xFFFFFFFFu })
		{
			const WCHAR ch = WCHAR(value);
			check(font.Get_Char_Spacing(ch) == spacing && font.Get_Char_Width(ch) == width,
				"the character 0x" + hexWord(value) + " has U+FFFD's spacing and width");
		}
		made->Release_Ref();
	}
	check(d3d8shim::gdiObjectCount() == objects, "Free_GDI_Font releases every GDI object");
}

void movie(const std::string &dir)
{
	const std::string base = dir + "/movie";
	{
		FrameGrabClass grab(base.c_str(), FrameGrabClass::AVI, 4, 2, 24, 30.0f);
		std::vector<uint8_t> frame(((24 * 4 + 31) & ~31) / 8 * 2, 0x42);	// biSizeImage: 2 rows of 12 bytes
		grab.Grab(frame.data());
		grab.Grab(frame.data());
	}
	std::vector<uint8_t> f;
	if (FILE *in = std::fopen((base + "0.AVI").c_str(), "rb"))
	{
		uint8_t b[4096];
		size_t n;
		while ((n = std::fread(b, 1, sizeof(b), in)) > 0)
			f.insert(f.end(), b, b + n);
		std::fclose(in);
	}
	auto u32 = [&](size_t at) { return at + 4 <= f.size() ? uint32_t(f[at] | f[at + 1] << 8 | f[at + 2] << 16 | uint32_t(f[at + 3]) << 24) : 0u; };
	check(f.size() > 64 && std::memcmp(f.data(), "RIFF", 4) == 0 && u32(4) == f.size() - 8, "FrameGrabClass writes movie0.AVI (RIFF)");
	check(u32(48) == 2 && u32(64) == 4 && u32(68) == 2 && u32(32) == 33333, "two 4x2 frames at 30 frames a second (avih)");
}

/// FrameGrabClass::ConvertGrab (batch 35b): ConvertFrame flips a 32-bit
/// frame vertically and swaps red and blue into its bitmap, then writes it
/// as an AVI frame. Natively the engine text indexed the pixels as long (8
/// bytes) and wrote rows 1 to height (one past the bitmap); the native shadow
/// of FramGrab.cpp indexes 32-bit pixels and rows 0 to height - 1.
void frameConvert(const std::string &dir)
{
	const std::string base = dir + "/convert";
	std::vector<uint32_t> src(8 * 4);
	for (uint32_t i = 0; i < src.size(); ++i)
		src[i] = 0xa0000000u | i << 16 | (3 * i) << 8 | (5 * i);	// bytes: 5i, 3i, i, 0xa0
	std::vector<uint8_t> bitmap;
	{
		FrameGrabClass grab(base.c_str(), FrameGrabClass::AVI, 8, 4, 32, 30.0f);
		grab.ConvertGrab(src.data());
		const uint8_t *b = reinterpret_cast<const uint8_t *>(grab.GetBuffer());
		if (b)
			bitmap.assign(b, b + src.size() * 4);
	}
	bool exact = bitmap.size() == src.size() * 4;
	for (int y = 0; exact && y < 4; ++y)
		for (int x = 0; x < 8; ++x)
		{
			const uint32_t s = src[y * 8 + x];
			const uint8_t *d = &bitmap[((3 - y) * 8 + x) * 4];
			exact = exact && d[0] == uint8_t(s >> 16) && d[1] == uint8_t(s >> 8) && d[2] == uint8_t(s) && d[3] == 0;
		}
	check(exact, "FrameGrabClass::ConvertGrab of an 8x4 frame: rows flipped, red and blue swapped, the fourth byte 0, 32-bit pixels");
	std::vector<uint8_t> f;
	if (FILE *in = std::fopen((base + "0.AVI").c_str(), "rb"))
	{
		uint8_t b[4096];
		size_t n;
		while ((n = std::fread(b, 1, sizeof(b), in)) > 0)
			f.insert(f.end(), b, b + n);
		std::fclose(in);
	}
	// The header (224 bytes: RIFF, hdrl, strl with a 40-byte strf, LIST movi) and the 00db chunk's 8.
	check(f.size() > 232 + 128 && std::memcmp(&f[224], "00db", 4) == 0 && std::equal(bitmap.begin(), bitmap.end(), f.begin() + 232),
		"and writes that bitmap as the AVI's frame");
}

void sounds()
{
	AnimatedSoundMgrClass::Initialize("native_test_missing_w3danimsound.ini");
	check(AnimatedSoundMgrClass::Get_Embedded_Sound_Name(nullptr) == nullptr, "no embedded sound without the INI");
	Matrix3D tm(true);
	check(AnimatedSoundMgrClass::Trigger_Sound(nullptr, 3.0f, 4.0f, tm) == 3.0f, "Trigger_Sound without a sound library returns the old frame");
	AnimatedSoundMgrClass::Shutdown();
}

void browser()
{
	check(!DX8WebBrowser::Initialize(), "DX8WebBrowser::Initialize: no browser natively");
	DX8WebBrowser::CreateBrowser("native", "about:blank", 0, 0, 10, 10);
	check(!DX8WebBrowser::Is_Browser_Open("native"), "no browser opens");
	DX8WebBrowser::Update();
	DX8WebBrowser::Render(0);
	DX8WebBrowser::Shutdown();
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc != 2)
	{
		std::printf("usage: native_ww3d2_link_<game>_test DIR\n");
		return 2;
	}
	wwmath();
	registry(argv[1]);
	fonts();
	movie(argv[1]);
	frameConvert(argv[1]);
	sounds();
	browser();
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
