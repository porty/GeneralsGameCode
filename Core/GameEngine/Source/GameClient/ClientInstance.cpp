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
#ifdef _WIN32
#include "PreRTS.h"
#else
#include "Precompiled/PreRTSPortable.h"
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#endif
#include "GameClient/ClientInstance.h"

#define GENERALS_GUID "685EAFF2-3216-4265-B047-251C5F4B82F3"

namespace rts
{
#ifdef _WIN32
HANDLE ClientInstance::s_mutexHandle = nullptr;
#else
void* ClientInstance::s_mutexHandle = nullptr;

// Native stand-in for the named mutex: an exclusive flock on a per-instance file,
// released by the OS when the process exits. The file is per user, like the
// session-local Windows mutex: in $XDG_RUNTIME_DIR (private to the user) when it
// is set, otherwise in $TMPDIR or /tmp with the user id in the name, so another
// user's lock file cannot block or be blocked by this user. Returns the held
// descriptor, -1 if another process holds the lock (ERROR_ALREADY_EXISTS), or -2
// if the lock file cannot be opened.
static int s_lockFile = -1;

std::string ClientInstance::getLockFilePath(const char *name)
{
	const char *runtime = std::getenv("XDG_RUNTIME_DIR");
	if (runtime != nullptr && runtime[0] == '/')
		return std::string(runtime) + "/" + name + ".lock";
	const char *tmp = std::getenv("TMPDIR");
	std::string path = (tmp != nullptr && tmp[0] != '\0') ? tmp : "/tmp";
	if (path.size() > 1 && path[path.size() - 1] == '/')
		path.erase(path.size() - 1);
	return path + "/" + name + "-" + std::to_string(static_cast<unsigned long>(::getuid())) + ".lock";
}

static int lockInstanceName(const std::string &name)
{
	const std::string path = ClientInstance::getLockFilePath(name.c_str());
	// O_NOFOLLOW: a shared temporary directory must not redirect the lock file.
	const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (fd < 0)
	{
		const int error = errno;
		std::fprintf(stderr, "ClientInstance: cannot open the instance lock file '%s': %s\n",
			path.c_str(), std::strerror(error));
		DEBUG_LOG(("ClientInstance: cannot open the instance lock file '%s': %s", path.c_str(), std::strerror(error)));
		return -2;
	}
	if (::flock(fd, LOCK_EX | LOCK_NB) != 0)
	{
		::close(fd);
		return -1;
	}
	return fd;
}
#endif
UnsignedInt ClientInstance::s_instanceIndex = 0;

#if defined(RTS_MULTI_INSTANCE)
Bool ClientInstance::s_isMultiInstance = true;
#else
Bool ClientInstance::s_isMultiInstance = false;
#endif

bool ClientInstance::initialize()
{
	if (isInitialized())
	{
		return true;
	}

#ifdef _WIN32
	// Create a mutex with a unique name to Generals in order to determine if our app is already running.
	// WARNING: DO NOT use this number for any other application except Generals.
	while (true)
	{
		if (isMultiInstance())
		{
			std::string guidStr = getFirstInstanceName();
			if (s_instanceIndex > 0u)
			{
				char idStr[33];
				itoa(s_instanceIndex, idStr, 10);
				guidStr.push_back('-');
				guidStr.append(idStr);
			}
			s_mutexHandle = CreateMutex(nullptr, FALSE, guidStr.c_str());
			if (GetLastError() == ERROR_ALREADY_EXISTS)
			{
				if (s_mutexHandle != nullptr)
				{
					CloseHandle(s_mutexHandle);
					s_mutexHandle = nullptr;
				}
				// Try again with a new instance.
				++s_instanceIndex;
				continue;
			}
		}
		else
		{
			s_mutexHandle = CreateMutex(nullptr, FALSE, getFirstInstanceName());
			if (GetLastError() == ERROR_ALREADY_EXISTS)
			{
				if (s_mutexHandle != nullptr)
				{
					CloseHandle(s_mutexHandle);
					s_mutexHandle = nullptr;
				}
				return false;
			}
		}
		break;
	}

#else
	while (true)
	{
		std::string name = getFirstInstanceName();
		if (isMultiInstance() && s_instanceIndex > 0u)
		{
			name.push_back('-');
			name.append(std::to_string(s_instanceIndex));
		}
		s_lockFile = lockInstanceName(name);
		if (s_lockFile == -2)
			return false;
		if (s_lockFile < 0)
		{
			if (!isMultiInstance())
				return false;
			// Try again with a new instance.
			++s_instanceIndex;
			continue;
		}
		s_mutexHandle = &s_lockFile;
		break;
	}
#endif

	return true;
}

#ifndef _WIN32
void ClientInstance::release()
{
	if (s_mutexHandle == nullptr)
		return;
	::close(s_lockFile);
	s_lockFile = -1;
	s_mutexHandle = nullptr;
}
#endif

bool ClientInstance::isInitialized()
{
	return s_mutexHandle != nullptr;
}

bool ClientInstance::isMultiInstance()
{
	return s_isMultiInstance;
}

void ClientInstance::setMultiInstance(bool v)
{
	if (isInitialized())
	{
		DEBUG_CRASH(("ClientInstance::setMultiInstance(%d) - cannot set multi instance after initialization", (int)v));
		return;
	}
	s_isMultiInstance = v;
}

void ClientInstance::skipPrimaryInstance()
{
	if (isInitialized())
	{
		DEBUG_CRASH(("ClientInstance::skipPrimaryInstance() - cannot skip primary instance after initialization"));
		return;
	}
	s_instanceIndex = 1;
}

UnsignedInt ClientInstance::getInstanceIndex()
{
	DEBUG_ASSERTLOG(isInitialized(), ("ClientInstance::isInitialized() failed"));
	return s_instanceIndex;
}

UnsignedInt ClientInstance::getInstanceId()
{
	return getInstanceIndex() + 1;
}

const char* ClientInstance::getFirstInstanceName()
{
	return GENERALS_GUID;
}

} // namespace rts
