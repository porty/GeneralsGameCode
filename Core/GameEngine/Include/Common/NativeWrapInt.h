/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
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

// FILE: NativeWrapInt.h //////////////////////////////////////////////////////////////////////////
// An Int whose sums, differences and products wrap, as x86's do; native builds only (batch 50b).
// Windows computes with cells and points of any size a map, an order or a script gives, and VC6's
// code takes what the registers hold; in C++ such an overflow is undefined. Where a game goes on with
// the number, it must be the same one.
////////////////////////////////////////////////////////////////////////////////////////////////////
#pragma once

#ifndef _WIN32

#include "Common/SimulationRealToInt.h"
#include "Lib/BaseType.h"

struct NativeWrapInt
{
	NativeWrapInt() = default;
	NativeWrapInt( Int v ) : value( v ) { }
	operator Int() const { return value; }

	NativeWrapInt &operator+=( Int b ) { return *this = *this + b; }
	NativeWrapInt &operator-=( Int b ) { return *this = *this - b; }

	friend NativeWrapInt operator+( NativeWrapInt a, NativeWrapInt b ) { return Int( UnsignedInt( a.value ) + UnsignedInt( b.value ) ); }
	friend NativeWrapInt operator-( NativeWrapInt a, NativeWrapInt b ) { return Int( UnsignedInt( a.value ) - UnsignedInt( b.value ) ); }
	friend NativeWrapInt operator*( NativeWrapInt a, NativeWrapInt b ) { return Int( UnsignedInt( a.value ) * UnsignedInt( b.value ) ); }
	/// (INT_MIN / -1 ends a Windows game, x86 traps at it; here it is INT_MIN.)
	friend NativeWrapInt operator/( NativeWrapInt a, NativeWrapInt b ) { return b.value == -1 ? NativeWrapInt( 0 ) - a : NativeWrapInt( a.value / b.value ); }

	friend NativeWrapInt operator+( NativeWrapInt a, Int b ) { return a + NativeWrapInt( b ); }
	friend NativeWrapInt operator-( NativeWrapInt a, Int b ) { return a - NativeWrapInt( b ); }
	friend NativeWrapInt operator*( NativeWrapInt a, Int b ) { return a * NativeWrapInt( b ); }
	friend NativeWrapInt operator/( NativeWrapInt a, Int b ) { return a / NativeWrapInt( b ); }
	friend NativeWrapInt operator+( Int a, NativeWrapInt b ) { return NativeWrapInt( a ) + b; }
	friend NativeWrapInt operator-( Int a, NativeWrapInt b ) { return NativeWrapInt( a ) - b; }
	friend NativeWrapInt operator*( Int a, NativeWrapInt b ) { return NativeWrapInt( a ) * b; }

	Int value;
};

#endif
