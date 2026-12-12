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

// NativeDecode.cpp
// See NativeDecode.h. Written from EAC/refdecode.cpp, btreedecode.cpp and
// huffdecode.cpp; the stream formats are theirs.

#include "NativeDecode.h"

#include <string.h>

namespace
{

// Bytes of input: past the end they are 0, and over() says that there were some.
class ByteReader
{
public:
	ByteReader(const void *data, int size)
		: m_at((const unsigned char *)data), m_left(size > 0 ? size : 0), m_over(false) {}

	unsigned int byte()
	{
		if (m_left == 0)
		{
			m_over = true;
			return 0;
		}
		--m_left;
		return *m_at++;
	}

	unsigned int big(int count)
	{
		unsigned int value = 0;
		while (count--)
			value = (value << 8) | byte();
		return value;
	}

	bool over() const { return m_over; }

private:
	const unsigned char *m_at;
	int m_left;
	bool m_over;
};

class Output
{
public:
	Output(void *data, int size)
		: m_start((unsigned char *)data), m_size(size > 0 ? size : 0), m_used(0), m_over(false) {}

	void byte(unsigned int value)
	{
		if (m_used == m_size)
		{
			m_over = true;
			return;
		}
		m_start[m_used++] = (unsigned char)value;
	}

	// count bytes from distance bytes back (which may reach into what it writes)
	void copy(int distance, int count)
	{
		if (distance <= 0 || distance > m_used || count > m_size - m_used)
		{
			m_over = true;
			return;
		}
		unsigned char *to = m_start + m_used;
		m_used += count;
		for (; count > 0; --count, ++to)
			*to = *(to - distance);
	}

	unsigned char *start() const { return m_start; }
	int used() const { return m_used; }
	int left() const { return m_size - m_used; }
	bool over() const { return m_over; }

private:
	unsigned char *m_start;
	int m_size;
	int m_used;
	bool m_over;
};

int finish(const Output &out, unsigned int length)
{
	return !out.over() && length == (unsigned int)out.used() ? out.used() : 0;
}

} // namespace

int NativeDecodeRefPack(void *dest, int destLen, const void *src, int srcLen)
{
	ByteReader in(src, srcLen);
	Output out(dest, destLen);

	const unsigned int type = in.big(2);
	const int sizeBytes = (type & 0x8000) ? 4 : 3;
	if (type & 0x100) // the compressed length
		in.big(sizeBytes);
	const unsigned int length = in.big(sizeBytes);

	while (!in.over() && !out.over())
	{
		const unsigned int first = in.byte();
		unsigned int literals;
		int distance = 0;
		int count = 0;
		if (!(first & 0x80)) // short form
		{
			const unsigned int second = in.byte();
			literals = first & 3;
			distance = (int)(((first & 0x60) << 3) + second) + 1;
			count = (int)((first & 0x1c) >> 2) + 3;
		}
		else if (!(first & 0x40)) // int form
		{
			const unsigned int second = in.byte();
			const unsigned int third = in.byte();
			literals = second >> 6;
			distance = (int)(((second & 0x3f) << 8) + third) + 1;
			count = (int)(first & 0x3f) + 4;
		}
		else if (!(first & 0x20)) // very int form
		{
			const unsigned int second = in.byte();
			const unsigned int third = in.byte();
			const unsigned int fourth = in.byte();
			literals = first & 3;
			distance = (int)(((first & 0x10) >> 4 << 16) + (second << 8) + third) + 1;
			count = (int)(((first & 0x0c) >> 2 << 8) + fourth) + 5;
		}
		else
		{
			literals = ((first & 0x1f) << 2) + 4;
			if (literals > 112) // the end, with 0 to 3 literals
			{
				for (literals = first & 3; literals; --literals)
					out.byte(in.byte());
				return in.over() ? 0 : finish(out, length);
			}
		}
		for (; literals; --literals)
			out.byte(in.byte());
		if (count)
			out.copy(distance, count);
	}
	return 0;
}

namespace
{

struct BTree
{
	signed char clue[256];
	unsigned char left[256];
	unsigned char right[256];
};

// False when a chain of nodes is longer than the nodes there are (it leads
// back to itself), or the output is full.
bool chaseBTree(const BTree &tree, unsigned int node, Output &out, int depth)
{
	if (!tree.clue[node])
	{
		out.byte(node);
		return !out.over();
	}
	return depth < 256
		&& chaseBTree(tree, tree.left[node], out, depth + 1)
		&& chaseBTree(tree, tree.right[node], out, depth + 1);
}

} // namespace

int NativeDecodeBTree(void *dest, int destLen, const void *src, int srcLen)
{
	ByteReader in(src, srcLen);
	Output out(dest, destLen);

	if (in.big(2) == 0x47fb) // the compressed length
		in.big(3);
	const unsigned int length = in.big(3);

	BTree tree;
	memset(&tree, 0, sizeof(tree));
	const unsigned int clue = in.byte();
	tree.clue[clue] = 1;
	for (unsigned int nodes = in.byte(); nodes; --nodes)
	{
		const unsigned int node = in.byte();
		tree.left[node] = (unsigned char)in.byte();
		tree.right[node] = (unsigned char)in.byte();
		tree.clue[node] = -1;
	}

	while (!in.over() && !out.over())
	{
		unsigned int node = in.byte();
		if (!tree.clue[node])
		{
			out.byte(node);
		}
		else if (tree.clue[node] < 0)
		{
			if (!chaseBTree(tree, node, out, 0))
				return 0;
		}
		else
		{
			node = in.byte();
			if (!node)
				return in.over() ? 0 : finish(out, length);
			out.byte(node);
		}
	}
	return 0;
}

namespace
{

// Bits, most significant first; past the end they are 0.
class BitReader
{
public:
	BitReader(const void *data, int size)
		: m_data((const unsigned char *)data), m_bits(size > 0 ? (long long)size * 8 : 0), m_at(0) {}

	unsigned int peek16() const
	{
		const long long byte = m_at >> 3;
		unsigned int value = 0;
		for (int i = 0; i < 3; ++i)
			value = (value << 8) | (byte + i < (m_bits >> 3) ? m_data[byte + i] : 0);
		return (value >> (8 - (int)(m_at & 7))) & 0xffff;
	}

	void skip(int count) { m_at += count; }

	unsigned int get(int count) // up to 16
	{
		const unsigned int value = count ? peek16() >> (16 - count) : 0;
		m_at += count;
		return value;
	}

	bool over() const { return m_at > m_bits; }

private:
	const unsigned char *m_data;
	long long m_bits;
	long long m_at;
};

// huffdecode.cpp's SQgetnum. False when the number is longer than any in a
// stream whose length fits 32 bits.
bool getNumber(BitReader &in, int &value)
{
	const unsigned int next = in.peek16();
	if (next & 0x8000)
	{
		value = (int)in.get(3) - 4;
		return true;
	}
	int n = 2;
	if (next)
	{
		int zeros = 0;
		while (!(next & (0x8000u >> zeros)))
			++zeros;
		n += zeros;
		in.skip(zeros + 1);
	}
	else // the long form counts one more than the short form (as SQgetnum does)
	{
		do
		{
			if (++n > 30)
				return false;
		}
		while (!in.get(1));
	}
	unsigned int bits = 0;
	if (n > 16)
	{
		bits = in.get(n - 16) << 16;
		bits |= in.get(16);
	}
	else
	{
		bits = in.get(n);
	}
	value = (int)(bits + (1u << n) - 4);
	return true;
}

} // namespace

int NativeDecodeHuff(void *dest, int destLen, const void *src, int srcLen)
{
	BitReader in(src, srcLen);
	Output out(dest, destLen);

	unsigned int type = in.get(16);
	const int highBits = (type & 0x8000) ? 16 : 8;
	if (type & 0x100) // the compressed length
		in.skip(highBits + 16);
	type &= ~0x100u;
	unsigned int length = in.get(highBits) << 16;
	length |= in.get(16);

	const unsigned int clue = in.get(8);

	// How many codes there are of each length, and the first 16-bit value past them.
	unsigned int deltas[17];
	unsigned int ends[17];
	unsigned int numChars = 0;
	unsigned int base = 0;
	int longest = 0;
	for (;;)
	{
		if (++longest > 16)
			return 0;
		int count;
		base <<= 1;
		deltas[longest] = base - numChars;
		if (!getNumber(in, count) || count < 0 || count > 256 - (int)numChars)
			return 0;
		numChars += count;
		base += count;
		ends[longest] = count ? (base << (16 - longest)) & 0xffff : 0;
		if (count && !ends[longest])
			break;
		if (in.over())
			return 0;
	}
	ends[longest] = 0x10000; // every value is below the longest code's end

	// The characters in code order, each by how many unused ones it skips.
	unsigned char codes[256];
	bool used[256];
	memset(used, 0, sizeof(used));
	unsigned char next = 255;
	for (unsigned int i = 0; i < numChars; ++i)
	{
		int skips;
		if (!getNumber(in, skips) || skips < 0 || skips > 255 - (int)i)
			return 0;
		++skips;
		do
		{
			++next;
			if (!used[next])
				--skips;
		}
		while (skips);
		used[next] = true;
		codes[i] = next;
	}

	for (;;)
	{
		if (in.over() || out.over())
			return 0;
		const unsigned int bits = in.peek16();
		int size = 1;
		while (bits >= ends[size])
			++size;
		const unsigned int index = (bits >> (16 - size)) - deltas[size];
		if (index >= numChars)
			return 0;
		in.skip(size);
		if (codes[index] != clue)
		{
			out.byte(codes[index]);
			continue;
		}
		int run;
		if (!getNumber(in, run))
			return 0;
		if (run) // the last byte again
		{
			if (run < 0)
				return 0;
			out.copy(1, run);
			continue;
		}
		if (in.get(1)) // the end
			break;
		out.byte(in.get(8));
	}
	if (in.over() || !finish(out, length))
		return 0;

	unsigned char *at = out.start();
	unsigned char *const end = at + out.used();
	if (type == 0x32fb || type == 0xb2fb) // differences
	{
		unsigned char value = 0;
		for (; at < end; ++at)
			*at = value = (unsigned char)(value + *at);
	}
	else if (type == 0x34fb || type == 0xb4fb) // differences of differences
	{
		unsigned char step = 0;
		unsigned char value = 0;
		for (; at < end; ++at)
		{
			step = (unsigned char)(step + *at);
			*at = value = (unsigned char)(value + step);
		}
	}
	return out.used();
}
