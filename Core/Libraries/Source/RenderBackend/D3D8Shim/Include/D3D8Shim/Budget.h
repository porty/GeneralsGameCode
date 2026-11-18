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

// The software devices' memory budget policy (D3D8Shim/Shim.h, Config), with
// no other dependency: the retail texture footprint tests check themselves
// against the same function. docs/renderer-backend-design.md, section 9,
// "The memory budget".
//
// The budget is a ceiling on what the software device charges (it charges
// a texture's level storage and its 16-byte-a-texel cache at creation), not
// memory it takes at once: level storage and whole buffers are allocated
// eagerly, caches when first sampled. A budget larger than the host can give
// gets a process killed for memory rather than a D3DERR_OUTOFVIDEOMEMORY the
// engine handles (DX8Wrapper frees unused textures and retries); so the
// default is a share of the memory available when the device is created,
// within a floor and a ceiling, and no single resource may be larger than a
// cap however much budget is left.

#pragma once

#include <cstdint>

namespace d3d8shim
{

/// The ceiling: every texture of the retail archives at once (8377 MiB for
/// Zero Hour with its Generals base archives, 6278 MiB for Generals:
/// native_retail_*_texture_footprint) fits in it.
constexpr uint64_t DEFAULT_BUDGET_CEILING = uint64_t(12) << 30;
/// The share of the host's available memory a device's budget takes.
constexpr unsigned DEFAULT_BUDGET_PERCENT = 50;
/// The floor (a host short of memory still gets a working device; the
/// ceiling bounds it if lower).
constexpr uint64_t DEFAULT_BUDGET_FLOOR = uint64_t(1) << 30;
/// The largest single resource: a buffer's bytes, a texture's or surface's
/// level storage (all faces, all levels). The engine's largest buffers hold
/// 65535 vertices (WW3D2's counts are unsigned short) of at most the caps'
/// 256-byte stride: 16 MiB; the largest texture the caps allow (4096 x 4096
/// A8R8G8B8 with its chain) holds 85.3 MiB.
constexpr uint64_t DEFAULT_MAX_RESOURCE_BYTES = uint64_t(256) << 20;

/// The budget for a host with AVAILABLE bytes of memory available (0: not
/// known): PERCENT of it, at least FLOOR, at most CEILING; CEILING itself
/// when PERCENT is 0 (a fixed budget) or the memory is not known.
inline uint64_t softwareBudgetFor(uint64_t ceiling, unsigned percent, uint64_t floor, uint64_t available)
{
	if (percent == 0 || available == 0)
		return ceiling;
	const uint64_t p = percent > 100 ? 100 : percent;
	const uint64_t share = available / 100 * p + available % 100 * p / 100;	// exact, no overflow
	const uint64_t atLeast = share > floor ? share : floor;
	return atLeast < ceiling ? atLeast : ceiling;
}

} // namespace d3d8shim
