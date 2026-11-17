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

// The software backend's texel codecs (internal).

#pragma once

#include "RenderBackend/Types.h"

namespace rb
{

/// A decoded texel: R, G, B, A in [0, 1]; bump formats put du, dv (signed) in
/// R, G and luminance in B.
struct Texel { float c[4]; };

/// Decodes a WIDTH x HEIGHT level stored as FORMAT (rows PITCH bytes apart;
/// block rows for DXT) into DST (WIDTH * HEIGHT texels, row major).
void decodeLevel(Format format, const uint8_t *src, uint32_t pitch, uint32_t width, uint32_t height, Texel *dst);
void decodeTexel(Format format, const uint8_t *src, float c[4]);
/// The formats a render target may have.
bool canEncode(Format format);
void encodeTexel(Format format, const float c[4], uint8_t *dst);
/// [0, 1] to 0..255, rounded to nearest.
uint8_t quantize8(float v);

} // namespace rb
