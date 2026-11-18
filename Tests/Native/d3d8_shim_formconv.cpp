// The shim's D3DFORMAT tables (D3D8Shim/Shim.h) against the engine's own:
// WW3D2's formconv.cpp, compiled natively against the shim's <d3d8.h> and
// linked here. Every WW3DFormat / WW3DZFormat and every D3DFORMAT value from 0
// to 255, the FourCCs and a few beyond must convert the same way both ways.
//
//   native_d3d8_shim_formconv_test

#include "formconv.h"

#include "D3D8Shim/Shim.h"

#include <cstdio>
#include <vector>

int main()
{
	Init_D3D_To_WW3_Conversion();
	int failures = 0, compared = 0;
	for (int f = 0; f < WW3D_FORMAT_COUNT; ++f, ++compared)
		if (WW3DFormat_To_D3DFormat(WW3DFormat(f)) != d3d8shim::fromRbFormat(rb::Format(f)))
		{
			std::printf("FAIL WW3DFormat %d: formconv %u, shim %u\n", f, unsigned(WW3DFormat_To_D3DFormat(WW3DFormat(f))),
				unsigned(d3d8shim::fromRbFormat(rb::Format(f))));
			++failures;
		}
	for (int f = 0; f < WW3D_ZFORMAT_COUNT; ++f, ++compared)
		if (WW3DZFormat_To_D3DFormat(WW3DZFormat(f)) != d3d8shim::fromRbDepthFormat(rb::DepthFormat(f)))
		{
			std::printf("FAIL WW3DZFormat %d\n", f);
			++failures;
		}
	std::vector<unsigned> values;
	for (unsigned v = 0; v < 256; ++v)
		values.push_back(v);
	for (D3DFORMAT f : { D3DFMT_UYVY, D3DFMT_YUY2, D3DFMT_DXT1, D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5 })
		values.push_back(unsigned(f));
	values.push_back(0x7fffffffu);
	for (unsigned v : values)
	{
		++compared;
		const D3DFORMAT d = D3DFORMAT(v);
		if (unsigned(D3DFormat_To_WW3DFormat(d)) != unsigned(d3d8shim::toRbFormat(d)))
		{
			std::printf("FAIL D3DFORMAT %u to WW3DFormat: formconv %u, shim %u\n", v, unsigned(D3DFormat_To_WW3DFormat(d)),
				unsigned(d3d8shim::toRbFormat(d)));
			++failures;
		}
		// formconv's depth table covers D3DFORMAT values up to D3DFMT_D16 (80).
		if (v <= 255 && unsigned(D3DFormat_To_WW3DZFormat(d)) != unsigned(d3d8shim::toRbDepthFormat(d)))
		{
			std::printf("FAIL D3DFORMAT %u to WW3DZFormat: formconv %u, shim %u\n", v, unsigned(D3DFormat_To_WW3DZFormat(d)),
				unsigned(d3d8shim::toRbDepthFormat(d)));
			++failures;
		}
	}
	std::printf("%s: %d conversions compared with formconv.cpp's, %d differ\n", failures ? "FAIL" : "ok", compared, failures);
	return failures ? 1 : 0;
}
