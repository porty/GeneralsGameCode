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

// The compressed data readers within bounds (batch 50): what the encoders
// write decodes to the same bytes as through the engine's own decoders, and a
// stream cut short at any byte, with a byte changed or with another length
// reads and writes nothing outside its buffers and never claims a length it
// did not write. The buffers are exact heap blocks between guard bytes (ASan
// and the guards both see a step outside). No arguments; "long" for more
// changed bytes.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#include "Compression.h"
#include "EAC/btreecodex.h"
#include "EAC/huffcodex.h"
#include "EAC/refcodex.h"

namespace
{

typedef std::vector<unsigned char> Bytes;

int g_failures = 0;
unsigned int g_random = 1;

unsigned int nextRandom()
{
	g_random = g_random * 1664525u + 1013904223u;
	return g_random >> 8;
}

#define CHECK(condition, ...) \
	do { if (!(condition)) { ++g_failures; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

enum { GUARD = 64, GUARD_BYTE = 0xA5 };

// Decodes a copy of the data in a block of exactly its size. The result's
// size, or 0; the output checked against its guards.
int decode(const unsigned char *data, int size, int capacity, Bytes &out, const char *what, int at)
{
	unsigned char *const in = (unsigned char *)malloc(size ? size : 1);
	memcpy(in, data, size);
	unsigned char *const block = (unsigned char *)malloc(capacity + 2 * GUARD);
	memset(block, GUARD_BYTE, capacity + 2 * GUARD);
	const int got = CompressionManager::decompressData(in, size, block + GUARD, capacity);
	bool clean = true;
	for (int i = 0; i < GUARD; ++i)
		clean = clean && block[i] == GUARD_BYTE && block[GUARD + capacity + i] == GUARD_BYTE;
	CHECK(clean, "%s at %d: wrote outside the output", what, at);
	CHECK(got >= 0 && got <= capacity, "%s at %d: %d bytes of %d", what, at, got, capacity);
	out.assign(block + GUARD, block + GUARD + (got > 0 && got <= capacity ? got : 0));
	free(block);
	free(in);
	return got;
}

Bytes source(int kind, int size)
{
	Bytes data(size);
	unsigned char value = 0;
	for (int i = 0; i < size; ++i)
	{
		switch (kind)
		{
			case 0: data[i] = (unsigned char)(i % 61); break;                     // repeats
			case 1: data[i] = (unsigned char)nextRandom(); break;                 // does not pack
			case 2: data[i] = (unsigned char)(i / 400); break;                    // long runs
			case 3: data[i] = value = (unsigned char)(value + nextRandom() % 3 - 1); break; // heights
			default: data[i] = (unsigned char)"the quick brown fox "[(i % 1000) * (i % 1000) / 7 % 20]; break; // text
		}
	}
	return data;
}

void checkStream(CompressionType type, int kind, int size, int changes)
{
	char what[64];
	snprintf(what, sizeof(what), "%s, source %d of %d bytes", CompressionManager::getCompressionNameByType(type), kind, size);
	Bytes data = source(kind, size);
	Bytes packed(CompressionManager::getMaxCompressedSize(size, type) * 2 + 4096);
	const int packedSize = CompressionManager::compressData(type, &data[0], size, &packed[0], (int)packed.size());
	if (packedSize <= 0)
	{
		CHECK(false, "%s: not compressed", what);
		return;
	}
	packed.resize(packedSize);

	Bytes out;
	CHECK(CompressionManager::getUncompressedSize(&packed[0], packedSize) == size, "%s: the length", what);
	CHECK(decode(&packed[0], packedSize, size, out, what, -1) == size && out == data, "%s: does not decode to its source", what);

	// The engine's own decoder: the same bytes, for the delta forms too (the
	// encoder writes plain streams; the form is in the stream's type word).
	if (type == COMPRESSION_REFPACK || type == COMPRESSION_BTREE || type == COMPRESSION_HUFF)
	{
		for (int form = 0; form < (type == COMPRESSION_HUFF ? (size > 5000 ? 2 : 3) : 1); ++form)
		{
			Bytes stream = packed;
			stream[8] = (unsigned char)(stream[8] + 2 * form);
			Bytes theirs(size + 4096);
			int used = packedSize - 8;
			Bytes padded = stream; // it fetches ahead
			padded.resize(stream.size() + 16);
			const int length = type == COMPRESSION_REFPACK ? REF_decode(&theirs[0], &padded[8], &used)
				: type == COMPRESSION_BTREE ? BTREE_decode(&theirs[0], &padded[8], &used) : HUFF_decode(&theirs[0], &padded[8], &used);
			theirs.resize(size);
			CHECK(length == size, "%s: the engine's decoder gives %d", what, length);
			CHECK(decode(&stream[0], packedSize, size, out, what, form) == size && out == theirs, "%s, form %d: not the engine's decoder's bytes", what, form);
		}
	}

	// Cut short: never all of the data from less than the whole stream, but for
	// trailing bytes the decoder does not need (a checksum, padding).
	const int step = packedSize > 4000 ? packedSize / 2000 : 1;
	for (int cut = 0; cut < packedSize; cut += step)
	{
		const int got = decode(&packed[0], cut, size, out, what, cut);
		CHECK(got == 0 || got != size || out == data, "%s cut at %d: other data", what, cut);
		if (cut < packedSize - 16)
			CHECK(got != size, "%s cut at %d: whole", what, cut);
	}
	// An output too small for it.
	for (int less = 1; less <= size; less += size / 16 + 1)
		CHECK(decode(&packed[0], packedSize, size - less, out, what, less) != size, "%s: %d bytes in fewer", what, size);
	// Bytes changed: in the header and tables each, then anywhere.
	for (int i = 0; i < changes; ++i)
	{
		Bytes bad = packed;
		const int at = i < 1024 && i / 4 + 8 < packedSize ? i / 4 + 8 : 8 + (int)(nextRandom() % (unsigned int)(packedSize - 8));
		static const unsigned char values[] = { 0, 0xFF, 0x80 };
		bad[at] = i % 4 < 3 ? values[i % 4] : (unsigned char)nextRandom();
		if (i % 5 == 4)
			bad[8 + nextRandom() % (unsigned int)(packedSize - 8)] ^= (unsigned char)(1 << nextRandom() % 8);
		decode(&bad[0], packedSize, size, out, what, at);
	}
}

} // namespace

int main(int argc, char **argv)
{
	const bool isLong = argc > 1 && strcmp(argv[1], "long") == 0;
	static const CompressionType types[] = { COMPRESSION_REFPACK, COMPRESSION_BTREE, COMPRESSION_HUFF, COMPRESSION_NOXLZH, COMPRESSION_ZLIB1, COMPRESSION_ZLIB9 };
	static const int sizes[] = { 16, 300, 5000, 70000 };
	for (unsigned int t = 0; t < sizeof(types) / sizeof(types[0]); ++t)
		for (int kind = 0; kind < 5; ++kind)
			for (unsigned int s = 0; s < sizeof(sizes) / sizeof(sizes[0]); ++s)
				checkStream(types[t], kind, sizes[s], isLong ? 40000 : sizes[s] > 5000 ? 60 : 600);
	printf("%s\n", g_failures ? "FAIL" : "PASS");
	return g_failures ? 1 : 0;
}
