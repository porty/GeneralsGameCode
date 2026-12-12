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

// NativeDecode.h
// The three EAC decoders (RefPack, BTree, Huffman) within bounds, for native
// builds: REF_decode, BTREE_decode and HUFF_decode trust the compressed data,
// and a file cut short or damaged made them read past its end and write past
// the output. These give the same bytes for every stream the EAC encoders
// write, and refuse anything else. Natively CompressionManager::decompressData
// calls them (Core/Libraries/Source/NativeShadow).

#pragma once

// Each returns the number of bytes written to dest, which is the length the
// stream's header states, or 0 when the stream does not decode to exactly that
// many bytes within srcLen bytes of input and destLen bytes of output.
int NativeDecodeRefPack(void *dest, int destLen, const void *src, int srcLen);
int NativeDecodeBTree(void *dest, int destLen, const void *src, int srcLen);
int NativeDecodeHuff(void *dest, int destLen, const void *src, int srcLen);
