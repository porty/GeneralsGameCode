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

#pragma once

#ifndef RETAIL_COMPATIBLE_CRC
#define RETAIL_COMPATIBLE_CRC (1) // Game is expected to be CRC compatible with retail Generals 1.08, Zero Hour 1.04
#endif

// The native emulations of what the shipped VC6 build computes (float math as
// casts of the double functions, its x87 inverse square root and fistp, the
// retail value of uninitialized variables): native builds, and the MinGW x87
// reference build (cmake/reference-x87.cmake, RTS_REFERENCE_X87) that is
// compared with them. Windows builds otherwise keep their own code.
#if !defined(_WIN32) || defined(RTS_REFERENCE_X87)
#define RTS_VC6_EMULATION (1)
#else
#define RTS_VC6_EMULATION (0)
#endif

// Code that reads an uninitialized variable in the original (AIPlayer::onUnitProduced's
// supplyTruck) takes the value the retail VC6 binary leaves there, as upstream works it
// out (TheSuperHackers PRs #820 and #3379; not verified against the binary here). On for
// VC6 and, with retail-compatible CRCs, wherever RTS_VC6_EMULATION is (native builds and
// the x87 reference); other Windows compilers keep the initialized value. Settable (-D).
#ifndef RTS_EMULATE_RETAIL_UNINITIALIZED
#if (defined(_MSC_VER) && _MSC_VER < 1300) || (RTS_VC6_EMULATION && RETAIL_COMPATIBLE_CRC)
#define RTS_EMULATE_RETAIL_UNINITIALIZED (1)
#else
#define RTS_EMULATE_RETAIL_UNINITIALIZED (0)
#endif
#endif

#ifndef RETAIL_COMPATIBLE_DATA
#define RETAIL_COMPATIBLE_DATA (1) // Game and tool data files are expected to be compatible with retail Generals 1.08 and Zero Hour 1.04
#endif

#ifndef USE_DETERMINISTIC_MATH
#define USE_DETERMINISTIC_MATH (1) // Game uses deterministic math for game simulation compatibility among different system architectures in peer to peer networks
#endif

#if defined(__has_include)
#if __has_include("gmath.h")
#define HAS_GAMEMATH (1)
#endif
#endif

#if !HAS_GAMEMATH || RETAIL_COMPATIBLE_CRC
#undef USE_DETERMINISTIC_MATH // Unfortunately cannot actually use deterministic math
#endif
