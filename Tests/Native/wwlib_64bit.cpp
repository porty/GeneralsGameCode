// Engine structures and casts that assume a 32-bit long, checked natively
// through the native shadows that fix them (Core/Libraries/Source/
// NativeShadow; docs/headless-milestone.md, batch 35b):
//   WWLib/TARGA.h      the Targa 2.0 footer (26 bytes in the file) and
//                      extension area (495) hold 32-bit fields declared long:
//                      natively 34 and 511 bytes, so Targa::Open read past a
//                      file's end and refused every .tga (TGAERR_READ), and
//                      the extension's fields came from the wrong offsets
//   WWMath/wwmath.h    Is_Valid_Float / Is_Valid_Double read the value
//                      through an unsigned long * (8 bytes natively): past a
//                      float, and the 8 bytes after a double
// Files written here by hand, byte by byte, from the Targa 2.0 layout.
//
//   native_wwlib_64bit_test DIR   (DIR: a new directory for the files)

#include "WWLib/TARGA.h"
#include "WWMath/vector3.h"
#include "WWMath/wwmath.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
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
		// The footer's extension offset is 0: Targa::Save takes it from
		// RawFileClass::Seek, whose Raw_Seek returns fseek's result (0), not the
		// position, on every platform (upstream WWLib; Windows writes 0 too).
		check(n == 18 + 32 + 495 + 26 && std::memcmp(&out[n - 18], "TRUEVISION-XFILE.", 18) == 0 && out[50] == 0xef && out[51] == 0x01
				&& (out[n - 26] | out[n - 25] << 8 | out[n - 24] << 16 | uint32_t(out[n - 23]) << 24) == 0,
			"the saved file: image, a 495-byte extension at 50, a 26-byte footer (its offset 0, as on Windows) (" + std::to_string(n) + " bytes)");
		Targa back;
		// Save writes truecolor pixels with their bytes reversed (Load's
		// invert_image undoes it).
		check(back.Load(saved.c_str(), TGAF_IMAGE, true) == 0 && same(back, image32) && out[18] == image32[3] && out[21] == image32[0],
			"and it loads back (the pixels' bytes reversed in the file, restored by Load's invert_image)");
	}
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
	wwmath();
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}
