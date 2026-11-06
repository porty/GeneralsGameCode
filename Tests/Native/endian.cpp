// Endian helpers (Utility/endian_compat.h): every width converts the whole value.
// letoh once routed 4- and 8-byte values (and float/double) through le16toh,
// which truncates to 16 bits on glibc and Darwin (identity on Windows).
#include "Utility/endian_compat.h"
#include <cstdint>
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

template <typename T> static T fromLittleBytes(const unsigned char (&bytes)[sizeof(T)])
{
	T value;
	std::memcpy(&value, bytes, sizeof(T));
	return letoh(value);
}

template <typename T> static T fromBigBytes(const unsigned char (&bytes)[sizeof(T)])
{
	T value;
	std::memcpy(&value, bytes, sizeof(T));
	return betoh(value);
}

int main()
{
	const unsigned char le16[2] = { 0x34, 0x12 };
	const unsigned char le32[4] = { 0x78, 0x56, 0x34, 0x12 };
	const unsigned char le64[8] = { 0xEF, 0xCD, 0xAB, 0x89, 0x67, 0x45, 0x23, 0x01 };
	const unsigned char be32[4] = { 0x12, 0x34, 0x56, 0x78 };
	const unsigned char be64[8] = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF };

	CHECK(fromLittleBytes<uint16_t>(le16) == 0x1234u);
	CHECK(fromLittleBytes<uint32_t>(le32) == 0x12345678u);
	CHECK(fromLittleBytes<int32_t>(le32) == 0x12345678);
	CHECK(fromLittleBytes<uint64_t>(le64) == 0x0123456789ABCDEFull);
	CHECK(fromBigBytes<uint32_t>(be32) == 0x12345678u);
	CHECK(fromBigBytes<uint64_t>(be64) == 0x0123456789ABCDEFull);

	// float and double: 1.5f is 0x3FC00000, 1.5 is 0x3FF8000000000000.
	const unsigned char leFloat[4] = { 0x00, 0x00, 0xC0, 0x3F };
	const unsigned char leDouble[8] = { 0, 0, 0, 0, 0, 0, 0xF8, 0x3F };
	CHECK(fromLittleBytes<float>(leFloat) == 1.5f);
	CHECK(fromLittleBytes<double>(leDouble) == 1.5);

	// Round trips through every helper.
	const uint32_t u32 = 0xA1B2C3D4u;
	const uint64_t u64 = 0xA1B2C3D4E5F60718ull;
	CHECK(letoh(htole(u32)) == u32 && betoh(htobe(u32)) == u32);
	CHECK(letoh(htole(u64)) == u64 && betoh(htobe(u64)) == u64);
	CHECK(letoh(htole(2.25f)) == 2.25f && letoh(htole(-3.5)) == -3.5);
	CHECK(betoh(htobe(2.25f)) == 2.25f && betoh(htobe(-3.5)) == -3.5);

	if (failures == 0)
		std::puts("native endian checks passed");
	return failures == 0 ? 0 : 1;
}
