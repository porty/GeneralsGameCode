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

#ifndef _WIN32
#include <string>
#endif

namespace rts
{

// TheSuperHackers @feature Adds support for launching multiple game clients and keeping track of their instance id.

class ClientInstance
{
public:
	// Can be called N times, but is initialized just once.
	static bool initialize();

	static bool isInitialized();

	static bool isMultiInstance();

	// Change multi instance on runtime. Must be called before initialize.
	static void setMultiInstance(bool v);

	// Skips using the primary instance. Must be called before initialize.
	// Useful when the new process is not meant to collide with another normal Generals process.
	static void skipPrimaryInstance();

	// Returns the instance index of this game client. Starts at 0.
	static UnsignedInt getInstanceIndex();

	// Returns the instance id of this game client. Starts at 1.
	static UnsignedInt getInstanceId();

	// Returns the instance name of the first game client.
	static const char* getFirstInstanceName();

#ifndef _WIN32
	// Path of the per-user lock file that stands in for the named instance mutex.
	static std::string getLockFilePath(const char *instanceName);

	// Gives the instance up (unlocks its lock file), so a process that took it
	// early (GameDebugInit, from the allocator's initialization before main) can
	// hand it to a process it starts.
	static void release();
#endif

private:
	static void* s_mutexHandle; // HANDLE of the instance mutex (Windows) or the held lock (native)
	static UnsignedInt s_instanceIndex;
	static Bool s_isMultiInstance;
};

} // namespace rts
