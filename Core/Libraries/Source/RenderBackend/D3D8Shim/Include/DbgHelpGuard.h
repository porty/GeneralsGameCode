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

// Dependencies/DbgHelp/DbgHelpGuard.h for native builds of the renderer: the
// same class, inline and empty. On Windows it front-loads the system
// dbghelp.dll around Direct3D device creation so that a graphics driver does
// not load the game's old copy (dx8wrapper.cpp); natively there is no
// dbghelp.dll to load, and Dependencies/DbgHelp is a Windows-only library
// (deps_dbghelp is an empty interface natively).

#pragma once

class DbgHelpGuard
{
public:
	DbgHelpGuard() : m_needsUnload(false) {}
	~DbgHelpGuard() {}

	void activate() {}
	void deactivate() {}

private:
	bool m_needsUnload;
};
