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

// The argument checks the software device and the recorder share (internal):
// draws, and shader token arrays (parsed within the length the caller gives).
// Both refuse the same draws: a recorded draw has geometry 0 exactly when the
// device refuses it as invalid (D3D8's D3DERR_INVALIDCALL), and its digest
// covers exactly the bytes the device reads: each vertex's FVF-sized bytes,
// the vertices an indexed draw's indices name (not its minIndex/vertexCount
// range), and the indices. The rules are Device.h's ("Geometry and drawing").
//
// Every product below is bounded before it is formed: ranges are compared by
// division, so no 32-bit argument (a stride, a base vertex index, a start
// vertex) can wrap a 64-bit size.

#pragma once

#include "RenderBackend/Device.h"

#include <limits>

namespace rb
{
namespace validate
{

enum DrawVerdict { DRAW_EMPTY, DRAW_INVALID, DRAW_OK };

inline bool primitiveTypeValid(uint32_t type) { return type >= PT_POINTLIST && type <= PT_TRIANGLEFAN; }

/// The checks every draw has: no primitives is nothing to do (Wine's d3d8
/// returns D3D_OK and draws nothing); an unknown primitive type, more
/// primitives than the caps allow, or an FVF without a position is invalid.
inline DrawVerdict drawCommon(uint32_t type, uint32_t count, uint32_t fvf, const Caps &caps)
{
	if (count == 0)
		return DRAW_EMPTY;
	if (!primitiveTypeValid(type) || count > caps.maxPrimitiveCount || (fvf & FVF_POSITION_MASK) == 0)
		return DRAW_INVALID;
	return DRAW_OK;
}

/// A stride a draw may use: at least the FVF's vertex size, at most the caps'
/// maxStreamStride.
inline bool strideValid(uint32_t fvf, uint32_t stride, const Caps &caps)
{
	const uint32_t vertexSize = fvfStride(fvf);
	return stride != 0 && stride >= vertexSize && stride <= caps.maxStreamStride;
}

/// The bytes VERTICES vertices from vertex FIRST consume, STRIDE apart: the
/// last vertex needs only the FVF's size, so [first * stride, (first +
/// vertices - 1) * stride + fvfStride). False when the stride is not valid or
/// the range does not lie within BYTES. FIRST is below 2^34 and VERTICES below
/// 2^35 at every caller, so FIRST + VERTICES cannot wrap.
inline bool vertexRange(uint32_t fvf, uint32_t stride, const Caps &caps, uint64_t first, uint64_t vertices, uint64_t bytes,
	uint64_t &offset, uint64_t &size)
{
	if (vertices == 0 || !strideValid(fvf, stride, caps))
		return false;
	const uint64_t vertexSize = fvfStride(fvf);
	if (bytes < vertexSize)
		return false;
	const uint64_t last = first + vertices - 1;
	if (last > (bytes - vertexSize) / stride)	// last * stride + vertexSize > bytes, without the product
		return false;
	offset = first * stride;
	size = (vertices - 1) * stride + vertexSize;
	return true;
}

/// The bytes a user-pointer draw of VERTICES vertices reads from the caller's
/// memory ((vertices - 1) * stride + fvfStride); false for an invalid stride
/// or a size beyond 64 bits (custom caps only).
inline bool userPointerBytes(uint32_t fvf, uint32_t stride, const Caps &caps, uint64_t vertices, uint64_t &size)
{
	if (vertices == 0 || !strideValid(fvf, stride, caps))
		return false;
	const uint64_t vertexSize = fvfStride(fvf);
	if (vertices - 1 > (std::numeric_limits<uint64_t>::max() - vertexSize) / stride)
		return false;
	size = (vertices - 1) * stride + vertexSize;
	return size <= std::numeric_limits<size_t>::max();
}

inline unsigned indexSize(BufferKind kind) { return kind == BufferKind::Index32 ? 4 : 2; }

/// COUNT indices from START in an index buffer of BYTES bytes (START below
/// 2^32, COUNT below 2^35: the product stays below 2^38).
inline bool indexRange(uint64_t start, uint64_t count, unsigned indexBytes, uint64_t bytes)
{
	return (start + count) * indexBytes <= bytes;
}

inline uint32_t readIndex(const uint8_t *p, unsigned indexBytes)
{
	return indexBytes == 4 ? (uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24))
		: uint32_t(p[0] | (p[1] << 8));
}

/// An indexed draw's arguments against its buffers' sizes and the indices
/// themselves: the stream is a vertex buffer and the indices an index buffer;
/// [base + minIndex, + vertexCount) lies in the vertex buffer (D3D8's
/// runtime checks the range), the indices in theirs, and every index's
/// vertex in the vertex buffer (the device fetches each one). An index
/// outside [minIndex, minIndex + vertexCount) is not refused: D3D8 calls the
/// range the vertices the call uses and leaves others undefined, but its
/// retail runtime passes them on and hardware vertex processing reads them,
/// so the device reads the vertex the index names, and the recorder's digest
/// covers exactly those vertices (vertexDigest), not the range.
inline bool indexedDraw(uint32_t fvf, uint32_t stride, const Caps &caps, BufferKind vbKind, uint64_t vbBytes,
	BufferKind ibKind, const uint8_t *indices, uint64_t ibBytes, uint32_t baseVertex, uint32_t minIndex, uint32_t vertexCount,
	uint32_t startIndex, uint64_t indexCount)
{
	if (vbKind != BufferKind::Vertex || (ibKind != BufferKind::Index16 && ibKind != BufferKind::Index32) || vertexCount == 0)
		return false;
	uint64_t rangeOffset = 0, rangeSize = 0;
	if (!vertexRange(fvf, stride, caps, uint64_t(baseVertex) + minIndex, vertexCount, vbBytes, rangeOffset, rangeSize))
		return false;
	const unsigned isz = indexSize(ibKind);
	if (!indexRange(startIndex, indexCount, isz, ibBytes))
		return false;
	// The last vertex any index may name (vertexRange holds for one vertex).
	const uint64_t lastFetchable = (vbBytes - fvfStride(fvf)) / stride;
	for (uint64_t i = 0; i < indexCount; ++i)
		if (uint64_t(baseVertex) + readIndex(indices + (startIndex + i) * isz, isz) > lastFetchable)
			return false;
	return true;
}

// --- Resources and the memory budget ---------------------------------------
//
// What a creation is charged against a device's memory budget (Device.h,
// "Memory"; Software.h lists the software device's charges). The recorder
// charges its buffer copies the same BUFFER charge, so with equal budgets it
// never refuses a buffer its target would hold.

/// A resource's bookkeeping: its object, container entries and allocator
/// headers, rounded up.
const uint64_t RESOURCE_OVERHEAD = 256;
/// A buffer's bookkeeping, including room for its lock stack (MAX_BUFFER_LOCKS
/// records in the recorder).
const uint64_t BUFFER_OVERHEAD = 1024;

/// A buffer description a device creates: a known kind, a size above 0.
inline bool bufferDesc(const BufferDesc &d)
{
	return d.size != 0 && (d.kind == BufferKind::Vertex || d.kind == BufferKind::Index16 || d.kind == BufferKind::Index32);
}
inline uint64_t bufferCharge(const BufferDesc &d) { return uint64_t(d.size) + BUFFER_OVERHEAD; }

/// TOTAL += A * B, false (TOTAL unchanged) when the sum would exceed LIMIT;
/// no product or sum wraps.
inline bool addProduct(uint64_t &total, uint64_t a, uint64_t b, uint64_t limit)
{
	if (total > limit)
		return false;
	const uint64_t room = limit - total;
	if (a != 0 && b > room / a)
		return false;
	total += a * b;
	return true;
}

// --- Shader token arrays ---------------------------------------------------
//
// Parsed within their length: every token is read only after its index was
// checked against COUNT, so an array without its END token (of any length) is
// refused without a read past COUNT tokens.

enum : uint32_t { SHADER_END = 0x0000ffffu, DECLARATION_END = 0xffffffffu };

/// A vertex declaration of COUNT tokens: LENGTH the tokens up to and including
/// its first D3DVSD_END. D3DVSD_CONST tokens (type 4) are followed by 4 *
/// their count (bits 25-28) data tokens, extension tokens (type 5) by their
/// count (bits 24-28): skipped, so data equal to 0xFFFFFFFF is not taken for
/// the END. False for a null array, a count of 0 or above MAX_SHADER_TOKENS,
/// no END within COUNT, or data running past it.
inline bool declarationTokens(const uint32_t *tokens, uint32_t count, uint32_t &length)
{
	if (!tokens || count == 0 || count > MAX_SHADER_TOKENS)
		return false;
	for (uint32_t i = 0; i < count;)
	{
		const uint32_t t = tokens[i];
		if (t == DECLARATION_END)
		{
			length = i + 1;
			return true;
		}
		const uint32_t type = t >> 29;
		uint32_t data = 0;
		if (type == 4)
			data = 4 * ((t >> 25) & 0xf);
		else if (type == 5)
			data = (t >> 24) & 0x1f;
		i += 1 + data;	// at most MAX_SHADER_TOKENS + 61: no wrap
	}
	return false;
}

enum : uint32_t { SHADER_OPCODE_DEF = 0x51, SHADER_OPCODE_COMMENT = 0xfffe, SHADER_PARAMETER_BIT = 0x80000000u };

/// A shader function of COUNT tokens: a version token (0xFFFE.... for a vertex
/// shader, 0xFFFF.... for a pixel shader), then instructions up to and
/// including the first D3DVS_END / D3DPS_END (0x0000FFFF). In version 1.x
/// streams an instruction token has bit 31 clear and its parameter tokens
/// have it set, with two kinds of raw data among them, both skipped: a
/// comment (D3DSIO_COMMENT, low word 0xFFFE, bit 31 clear) is followed by its
/// count (bits 16-30) of data tokens, and D3DSIO_DEF (0x51, bit 31 clear) by
/// its destination register and four raw IEEE floats, any of which may look
/// like an END (0x0000FFFF, a denormal) or a comment (0x3F7FFFFE, 0.9999999).
/// False as declarationTokens, and for a missing or wrong version token.
inline bool functionTokens(const uint32_t *tokens, uint32_t count, bool pixel, uint32_t &length)
{
	if (!tokens || count < 2 || count > MAX_SHADER_TOKENS || (tokens[0] >> 16) != (pixel ? 0xffffu : 0xfffeu))
		return false;
	for (uint32_t i = 1; i < count;)
	{
		const uint32_t t = tokens[i];
		if (t == SHADER_END)
		{
			length = i + 1;
			return true;
		}
		const uint32_t opcode = t & (SHADER_PARAMETER_BIT | 0xffffu);	// 0x8000.... for a parameter token
		if (opcode == SHADER_OPCODE_COMMENT)
			i += 1 + ((t >> 16) & 0x7fff);	// no wrap: below 2^17
		else if (opcode == SHADER_OPCODE_DEF)
			i += 1 + 5;
		else
			++i;
	}
	return false;
}

} // namespace validate
} // namespace rb
