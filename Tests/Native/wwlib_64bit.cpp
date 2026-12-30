// Engine structures and casts that assume a 32-bit long, checked natively
// through the native shadows that fix them (Core/Libraries/Source/
// NativeShadow; docs/headless-milestone.md, batch 35b):
//   WWLib/TARGA.h      the Targa 2.0 footer (26 bytes in the file) and
//                      extension area (495) hold 32-bit fields declared long:
//                      natively 34 and 511 bytes, so Targa::Open read past a
//                      file's end and refused every .tga (TGAERR_READ), and
//                      the extension's fields came from the wrong offsets
//   WWLib/TARGA.cpp    an image's size, limited to what a 32-bit long holds
//                      (batch 51b: a 64-bit one let 4 GB images through)
//   WWMath/wwmath.h    Is_Valid_Float / Is_Valid_Double read the value
//                      through an unsigned long * (8 bytes natively): past a
//                      float, and the 8 bytes after a double
// Files written here by hand, byte by byte, from the Targa 2.0 layout.
//
//   native_wwlib_64bit_test DIR   (DIR: a new directory for the files)

#include "WWLib/TARGA.h"
#include "WWLib/base64.h"
#include "WWMath/vector3.h"
#include "WWMath/wwmath.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <unistd.h>

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

void put16(std::vector<uint8_t> &v, unsigned x)
{
	v.push_back(uint8_t(x));
	v.push_back(uint8_t(x >> 8));
}

void put32(std::vector<uint8_t> &v, uint32_t x)
{
	for (int i = 0; i < 4; ++i)
		v.push_back(uint8_t(x >> (8 * i)));
}

std::vector<uint8_t> header(int type, int width, int height, int depth)
{
	std::vector<uint8_t> v = { 0, 0, uint8_t(type) };
	put16(v, 0);
	put16(v, 0);
	v.push_back(0);
	put16(v, 0);
	put16(v, 0);
	put16(v, unsigned(width));
	put16(v, unsigned(height));
	v.push_back(uint8_t(depth));
	v.push_back(depth == 32 ? 8 : 0);	// alpha bits; origin bottom-left (no flip on load)
	return v;
}

/// The 495-byte Targa 2.0 extension area with recognisable fields.
std::vector<uint8_t> extension()
{
	std::vector<uint8_t> v;
	put16(v, 495);
	const char author[41] = "native test";
	v.insert(v.end(), author, author + 41);
	v.resize(v.size() + 324);		// AuthComment
	for (int i = 0; i < 6; ++i)
		put16(v, unsigned(i + 1));	// Date, Time
	v.resize(v.size() + 41);		// JobName
	v.resize(v.size() + 6);			// JobTime
	v.resize(v.size() + 41);		// SoftID
	put16(v, 123);					// SoftVer
	v.push_back('b');
	put32(v, 0x11223344u);			// KeyColor, at 470
	put16(v, 1);					// Aspect
	put16(v, 1);
	put16(v, 22);					// Gamma
	put16(v, 10);
	put32(v, 0);					// ColorCor
	put32(v, 0);					// PostStamp
	put32(v, 0x55667788u);			// ScanLine, at 490
	v.push_back(3);					// Attributes: a useful alpha channel
	return v;
}

void footer(std::vector<uint8_t> &v, uint32_t extensionAt)
{
	put32(v, extensionAt);
	put32(v, 0);
	const char *sig = "TRUEVISION-XFILE";
	v.insert(v.end(), sig, sig + 16);
	v.push_back('.');
	v.push_back(0);
}

void write(const std::string &path, const std::vector<uint8_t> &v)
{
	FILE *f = std::fopen(path.c_str(), "wb");
	if (!f)
	{
		check(false, "write " + path);
		return;
	}
	std::fwrite(v.data(), 1, v.size(), f);
	std::fclose(f);
}

std::vector<uint8_t> read(const std::string &path)
{
	std::vector<uint8_t> v;
	if (FILE *f = std::fopen(path.c_str(), "rb"))
	{
		uint8_t b[4096];
		size_t n;
		while ((n = std::fread(b, 1, sizeof(b), f)) > 0)
			v.insert(v.end(), b, b + n);
		std::fclose(f);
	}
	return v;
}

std::vector<uint8_t> pixels(int count, int depth)
{
	std::vector<uint8_t> p;
	for (int i = 0; i < count * depth / 8; ++i)
		p.push_back(uint8_t(17 * i + 5));
	return p;
}

bool same(const Targa &t, const std::vector<uint8_t> &expected)
{
	return t.GetImage() && std::memcmp(t.GetImage(), expected.data(), expected.size()) == 0;
}

/// In DIR (WWLib's default file factory strips a name's directories).
void targa()
{
	check(sizeof(TGAHeader) == 18 && sizeof(TGA2Footer) == 26 && sizeof(TGA2Extension) == 495,
		"the Targa structures have the file's sizes (18, 26, 495): " + std::to_string(sizeof(TGAHeader)) + ", "
			+ std::to_string(sizeof(TGA2Footer)) + ", " + std::to_string(sizeof(TGA2Extension)));
	// A Targa 1.0 file (no footer), uncompressed 24-bit, 5 x 3.
	const std::vector<uint8_t> image24 = pixels(15, 24);
	std::vector<uint8_t> file = header(2, 5, 3, 24);
	file.insert(file.end(), image24.begin(), image24.end());
	const std::string plain = "plain.tga";
	write(plain, file);
	{
		Targa t;
		check(t.Open(plain.c_str(), TGA_READMODE) == 0, "Targa::Open of a Targa 1.0 file (the footer check reads its last 26 bytes)");
		t.Close();
		check(t.Load(plain.c_str(), TGAF_IMAGE, false) == 0 && t.Header.Width == 5 && t.Header.Height == 3 && same(t, image24),
			"Targa::Load: the 24-bit pixels");
	}
	// A Targa 2.0 file: the extension area and the footer, 32-bit, 4 x 2.
	const std::vector<uint8_t> image32 = pixels(8, 32);
	file = header(2, 4, 2, 32);
	file.insert(file.end(), image32.begin(), image32.end());
	const uint32_t extensionAt = uint32_t(file.size());
	const std::vector<uint8_t> ext = extension();
	file.insert(file.end(), ext.begin(), ext.end());
	footer(file, extensionAt);
	const std::string tga2 = "tga2.tga";
	write(tga2, file);
	{
		Targa t;
		check(t.Load(tga2.c_str(), TGAF_IMAGE, false) == 0 && same(t, image32), "Targa::Load of a Targa 2.0 file: the 32-bit pixels");
		const TGA2Extension *e = t.GetExtension();
		check(e && e->ExtSize == 495 && std::strcmp(e->AuthName, "native test") == 0 && e->SoftVer.Number == 123 && e->SoftVer.Letter == 'b',
			"its extension area: size, author, software version");
		check(e && uint32_t(e->KeyColor) == 0x11223344u && e->Gamma.Numer == 22 && e->Gamma.Denom == 10 && uint32_t(e->ScanLine) == 0x55667788u
				&& e->Attributes == 3,
			"the extension's 32-bit fields at the file's offsets (KeyColor 470, ScanLine 490, Attributes 494)");
	}
	// Run-length encoded, 32-bit, 4 x 2: a run of 3, 4 raw pixels, a run of 1.
	const uint8_t a[4] = { 1, 2, 3, 4 }, b[4] = { 9, 8, 7, 6 };
	file = header(10, 4, 2, 32);
	file.push_back(0x80 | 2);
	file.insert(file.end(), a, a + 4);
	file.push_back(3);
	for (int i = 0; i < 4; ++i)
		file.insert(file.end(), image32.begin() + 4 * i, image32.begin() + 4 * i + 4);
	file.push_back(0x80 | 0);
	file.insert(file.end(), b, b + 4);
	const std::string rle = "rle.tga";
	write(rle, file);
	std::vector<uint8_t> decoded;
	for (int i = 0; i < 3; ++i)
		decoded.insert(decoded.end(), a, a + 4);
	decoded.insert(decoded.end(), image32.begin(), image32.begin() + 16);
	decoded.insert(decoded.end(), b, b + 4);
	{
		Targa t;
		check(t.Load(rle.c_str(), TGAF_IMAGE, false) == 0 && t.IsCompressed() && same(t, decoded), "Targa::Load of a run-length encoded file");
	}
	// Targa::Save with the 2.0 extension: the footer and extension at the file's sizes.
	{
		Targa t;
		check(t.Load(tga2.c_str(), TGAF_IMAGE, false) == 0, "load to save");
		const std::string saved = "saved.tga";
		check(t.Save(saved.c_str(), TGAF_IMAGE, true) == 0, "Targa::Save with the 2.0 extension area");
		const std::vector<uint8_t> out = read(saved);
		const size_t n = out.size();
		// The footer's extension offset comes from RawFileClass::Seek: the
		// position (Raw_Seek returned fseek's 0 until upstream's #3679).
		check(n == 18 + 32 + 495 + 26 && std::memcmp(&out[n - 18], "TRUEVISION-XFILE.", 18) == 0 && out[50] == 0xef && out[51] == 0x01
				&& (out[n - 26] | out[n - 25] << 8 | out[n - 24] << 16 | uint32_t(out[n - 23]) << 24) == 50,
			"the saved file: image, a 495-byte extension at 50, a 26-byte footer that gives its offset (" + std::to_string(n) + " bytes)");
		Targa back;
		// Save writes truecolor pixels with their bytes reversed (Load's
		// invert_image undoes it).
		check(back.Load(saved.c_str(), TGAF_IMAGE, true) == 0 && same(back, image32) && out[18] == image32[3] && out[21] == image32[0],
			"and it loads back (the pixels' bytes reversed in the file, restored by Load's invert_image)");
	}
}

/// Loads FILE as the texture loader does (its palette, 256 colors of 4 bytes);
/// whether nothing around the palette changed and an image that loaded can be read.
bool loadSafely(const std::string &path, const std::vector<uint8_t> &file, long &error)
{
	write(path, file);
	struct
	{
		char before[64], palette[256 * 4], after[4096];
	} b;
	std::memset(&b, 0x5A, sizeof(b));
	Targa t;
	t.SetPalette(b.palette, sizeof(b.palette));
	error = t.Load(path.c_str(), TGAF_IMAGE, false);
	bool ok = true;
	for (char c : b.before)
		ok = ok && c == 0x5A;
	for (char c : b.after)
		ok = ok && c == 0x5A;
	if (error != 0)
		return ok;
	const size_t size = size_t(t.Header.Width) * t.Header.Height * ((t.Header.PixelDepth + 7) / 8);
	unsigned sum = 0;
	for (size_t i = 0; t.GetImage() && i < size; ++i)
		sum += uint8_t(t.GetImage()[i]);
	static volatile unsigned s_sum;
	s_sum = sum;
	return ok && t.GetImage() != nullptr;
}

/// A map's preview is a .tga from the map's folder (batch 50): cut short or
/// damaged it must give an error. (What an image's run writes past its end
/// shows with AddressSanitizer only.)
void damagedTarga()
{
	const std::string name = "damaged.tga";
	long error = 0;
	// 4 x 2 at 32 bits.
	const std::vector<uint8_t> image = pixels(8, 32);
	std::vector<uint8_t> plain = header(2, 4, 2, 32);
	plain.insert(plain.end(), image.begin(), image.end());
	std::vector<uint8_t> runs = header(10, 4, 2, 32);
	for (int i = 0; i < 2; ++i)
		runs.insert(runs.end(), { 0x83, 1, 2, 3, 4 });
	runs.resize(runs.size() + 600, 0xFF);	// more runs, after the image's
	check(loadSafely(name, plain, error) && error == 0 && loadSafely(name, runs, error) && error == 0, "the undamaged files load");

	// The first run 128 pixels long, in an image of 8; then raw pixels.
	std::vector<uint8_t> file = runs;
	file[18] = 0xFF;
	check(loadSafely(name, file, error) && error != 0, "a run past the image's end is an error");
	file[18] = 0x7F;
	check(loadSafely(name, file, error) && error != 0, "raw pixels past the image's end are an error");

	// Colors: 8-bit pixels, 256 of 32 bits; then past the palette.
	const auto colors = [](unsigned start, unsigned count, int depth)
	{
		std::vector<uint8_t> v = header(1, 4, 2, 8);
		v[1] = 1;
		v[3] = uint8_t(start);
		v[4] = uint8_t(start >> 8);
		v[5] = uint8_t(count);
		v[6] = uint8_t(count >> 8);
		v[7] = uint8_t(depth);
		v.resize(v.size() + count * size_t(depth / 8) + 8, 0x33);
		return v;
	};
	check(loadSafely(name, colors(0, 256, 32), error) && error == 0 && loadSafely(name, colors(16, 240, 24), error) && error == 0,
		"images with up to 256 colors load");
	check(loadSafely(name, colors(0, 300, 32), error) && error != 0, "300 colors are an error");
	check(loadSafely(name, colors(255, 2, 32), error) && error != 0, "colors past the 256th are an error");
	check(loadSafely(name, colors(0, 200, 64), error) && error != 0, "colors of 8 bytes are an error");
	check(loadSafely(name, colors(0, 0, 248), error) && error == 0, "a color size of 31 bytes is harmless without colors");
	{
		// Targa's own palette.
		write(name, colors(200, 56, 32));
		Targa t;
		check(t.Load(name.c_str(), TGAF_IMAGE | TGAF_PAL, false) == 0 && t.GetPalette() != nullptr, "a palette of Targa's own, from color 200 on");
	}

	// Sizes: the product overflows 32 bits; none; more than 4 bytes a pixel.
	for (const auto &wh : { std::pair<int, int>{ 65535, 65535 }, { 32768, 32768 }, { 0, 2 }, { 4, 0 }, { 8193, 1 } })
	{
		file = runs;
		file[12] = uint8_t(wh.first);
		file[13] = uint8_t(wh.first >> 8);
		file[14] = uint8_t(wh.second);
		file[15] = uint8_t(wh.second >> 8);
		check(loadSafely(name, file, error) && error != 0, "an image of " + std::to_string(wh.first) + " x " + std::to_string(wh.second) + " is an error");
	}
	// Too large for Windows' 32-bit size (pixels x bytes over 2^31 - 1): refused
	// before any memory is taken, as there (batch 51b: a 64-bit long let them
	// through, 4 GB for 32767 x 32767 at 32 bits).
	// (32767 x 21846 at 24 bits, 2^31 - 2 bytes, and 32767 x 32767 at 16 are
	// allowed there: 2 GB taken, so not tried here.)
	for (const auto &whd : { std::array<int, 3>{ 32767, 32767, 32 }, { 32767, 32767, 24 }, { 32767, 16385, 32 }, { 32767, 21847, 24 } })
		for (const std::vector<uint8_t> *g : { &plain, &runs })
		{
			file = *g;
			file[12] = uint8_t(whd[0]);
			file[13] = uint8_t(whd[0] >> 8);
			file[14] = uint8_t(whd[1]);
			file[15] = uint8_t(whd[1] >> 8);
			file[16] = uint8_t(whd[2]);
			const bool untouched = loadSafely(name, file, error);
			check(untouched && error == TGAERR_NOTSUPPORTED, "an image of " + std::to_string(whd[0]) + " x " + std::to_string(whd[1]) + " at "
				+ std::to_string(whd[2]) + " bits is refused by its size (" + std::to_string(error) + ")");
		}
	file = runs;
	file[16] = 255;
	check(loadSafely(name, file, error) && error != 0, "255 bits a pixel are an error");

	// Every length of the files, and bytes changed.
	int loaded = 0, refused = 0;
	bool safe = true;
	const auto load = [&](const std::vector<uint8_t> &f)
	{
		safe = loadSafely(name, f, error) && safe;
		++(error == 0 ? loaded : refused);
	};
	const std::vector<std::vector<uint8_t>> good = { plain, runs, colors(0, 8, 24) };
	for (const std::vector<uint8_t> &g : good)
		for (size_t n = 0; n < g.size() && n < 60; ++n)
			load(std::vector<uint8_t>(g.begin(), g.begin() + n));
	uint32_t seed = 1;
	const auto random = [&seed](unsigned n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
	for (int i = 0; i < 3000; ++i)
	{
		file = good[i % good.size()];
		for (unsigned n = 1 + random(3); n > 0; --n)
			file[random(i % 2 ? 18 : unsigned(file.size() < 40 ? file.size() : 40))] = uint8_t(random(256));
		// (An image of up to 8192 x 8192 takes its time.)
		if (file[13] > 2 || file[15] > 2)
			file[13] = file[15] = 0;
		load(file);
	}
	check(safe && loaded > 300 && refused > 300,
		"files cut short and with bytes changed: " + std::to_string(loaded) + " loaded, " + std::to_string(refused) + " refused");
}

void wwmath()
{
	const float nanf = std::numeric_limits<float>::quiet_NaN();
	const double nand = std::numeric_limits<double>::quiet_NaN();
	const double inf = std::numeric_limits<double>::infinity();
	check(WWMath::Is_Valid_Float(1.0f) && WWMath::Is_Valid_Float(-3.4e38f) && WWMath::Is_Valid_Float(0.0f)
			&& WWMath::Is_Valid_Float(std::numeric_limits<float>::denorm_min()),
		"Is_Valid_Float: finite values are valid");
	check(!WWMath::Is_Valid_Float(nanf) && !WWMath::Is_Valid_Float(-nanf) && !WWMath::Is_Valid_Float(float(inf)) && !WWMath::Is_Valid_Float(float(-inf)),
		"Is_Valid_Float: NaN and infinities are not");
	// Doubles in an array whose neighbours are NaN and 1.0 alternately: the
	// value's own high word decides, not the 8 bytes after it.
	volatile double values[6] = { 1.0, nand, 1e300, nand, -2.5, inf };
	bool ok = true;
	for (int i = 0; i < 6; ++i)
	{
		const bool valid = WWMath::Is_Valid_Double(values[i]);
		ok = ok && valid == std::isfinite(values[i]);
	}
	check(ok, "Is_Valid_Double: the double's own exponent (1, NaN, 1e300, NaN, -2.5, inf)");
	check(!Vector3(nanf, 0, 0).Is_Valid() && Vector3(1, 2, 3).Is_Valid(), "Vector3::Is_Valid through Is_Valid_Float");
}

/// (Batch 53) The packet's byte order: BIG_ENDIAN is a value the C libraries
/// define on every processor, not a statement about this one.
void base64()
{
	char text[16] = {}, back[16] = {};
	const int n = Base64_Encode("Many", 4, text, 15);
	check(n == 8 && std::strcmp(text, "TWFueQ==") == 0, std::string("Base64_Encode: Many is TWFueQ== (") + text + ")");
	const int m = Base64_Decode("TWFueQ==", 8, back, 15);
	check(m == 4 && std::strcmp(back, "Many") == 0, std::string("Base64_Decode: and back (") + back + ")");
}

} // namespace

int main(int argc, char **argv)
{
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc != 2)
	{
		std::printf("usage: native_wwlib_64bit_test DIR\n");
		return 2;
	}
	if (::chdir(argv[1]) != 0)
	{
		std::printf("FAIL cannot enter %s\n", argv[1]);
		return 1;
	}
	targa();
	damagedTarga();
	wwmath();
	base64();
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
