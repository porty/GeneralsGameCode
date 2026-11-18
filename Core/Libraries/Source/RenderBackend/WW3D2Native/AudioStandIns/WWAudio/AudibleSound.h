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

// A stand-in for WWAudio/AudibleSound.h (the Miles SDK's WWAudio library, which
// natively does not build) seen only by WW3D2's animatedsoundmgr.cpp in
// native builds (its -iquote; RenderBackend/WW3D2Native/WW3D2Native.cmake).
// That unit includes the header but uses nothing from it: the sounds it
// triggers go through SoundLibraryBridgeClass, which the game sets. Empty
// on purpose: a use of a WWAudio name in that unit fails to compile.

#pragma once
