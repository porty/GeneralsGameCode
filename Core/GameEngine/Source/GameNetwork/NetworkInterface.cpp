/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: NetworkInterface.cpp ///////////////////////////////////////////////
// The Network singleton pointer, split out of Network.cpp
///////////////////////////////////////////////////////////////////////////////
//
// TheSuperHackers @build The engine tests TheNetwork for null in many places
// (single player, headless, replays). Defining it apart from Network.cpp lets
// builds without the network implementation (the native headless slice) link
// that code with TheNetwork staying null; Network.cpp still creates it.

#ifdef _WIN32
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#else
#include "Precompiled/PreRTSPortable.h"
#endif

#include "GameNetwork/NetworkInterface.h"

/// The Network singleton instance
NetworkInterface *TheNetwork = nullptr;
