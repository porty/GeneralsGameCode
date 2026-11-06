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

// The process's command line from the OS, available before main runs (static
// constructors, the first allocation): what the Windows CRT exposes as
// __argc/__argv. Native only; Windows code keeps using the CRT globals.
#pragma once

#if !defined(_WIN32)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <crt_externs.h>
#endif

// Sets argc/argv to the process arguments (argv[0] is the program, argv[argc] is
// null) and returns true; returns false with argc 0 and argv null when the OS
// does not provide them. The arrays live for the rest of the process and are
// allocated with malloc (never the game allocator), so this is safe to call from
// inside the engine's memory manager initialization. Not thread-safe on its
// first call.
inline bool getProcessArguments(int &argc, char **&argv)
{
	static int s_argc = -1;
	static char **s_argv = NULL;
	if (s_argc < 0)
	{
		s_argc = 0;
#if defined(__APPLE__)
		if (_NSGetArgc() != NULL && _NSGetArgv() != NULL && *_NSGetArgv() != NULL)
		{
			s_argc = *_NSGetArgc();
			s_argv = *_NSGetArgv();
		}
#elif defined(__linux__)
		// NUL-separated arguments; the kernel caps the size, read until EOF.
		if (FILE *file = fopen("/proc/self/cmdline", "rb"))
		{
			size_t size = 0, capacity = 4096;
			char *data = (char *)malloc(capacity + 1);
			while (data != NULL)
			{
				size += fread(data + size, 1, capacity - size, file);
				if (size < capacity)
					break;
				char *grown = (char *)realloc(data, capacity * 2 + 1);
				if (grown == NULL)
				{
					free(data);
					data = NULL;
					break;
				}
				data = grown;
				capacity *= 2;
			}
			fclose(file);
			if (data != NULL)
			{
				data[size] = 0; // terminates a final argument the kernel truncated
				int count = 0;
				for (size_t i = 0; i < size; i += strlen(data + i) + 1)
					++count;
				s_argv = (char **)malloc((count + 1) * sizeof(char *));
				if (s_argv != NULL)
				{
					int index = 0;
					for (size_t i = 0; i < size; i += strlen(data + i) + 1)
						s_argv[index++] = data + i;
					s_argv[count] = NULL;
					s_argc = count;
				}
				else
				{
					free(data);
				}
			}
		}
#endif
	}
	// An empty command line (argc 0, possible on Darwin and with older Linux
	// kernels) counts as not provided.
	if (s_argc <= 0 || s_argv == NULL)
	{
		argc = 0;
		argv = NULL;
		return false;
	}
	argc = s_argc;
	argv = s_argv;
	return true;
}

#endif // !_WIN32
