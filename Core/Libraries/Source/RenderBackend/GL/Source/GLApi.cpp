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


// Loading the GL backend's entry points (GLApi.h).

#include "GLApi.h"

#include <cstdio>
#include <cstring>

namespace rb
{
namespace gl
{

bool GLApi::load(void *(*lookup)(const char *name), const char **missing)
{
	*missing = nullptr;
#define RB_GL_LOAD(ret, fname, params, args) \
	fname.fn = reinterpret_cast<PFN_##fname>(lookup("gl" #fname)); \
	fname.name = "gl" #fname; \
	fname.api = this; \
	if (!fname.fn && !*missing) \
		*missing = "gl" #fname;
	RB_GL_FUNCTIONS(RB_GL_LOAD)
#undef RB_GL_LOAD
#define RB_GL_LOAD_OPTIONAL(ret, fname, params, args) \
	fname.fn = reinterpret_cast<PFN_##fname>(lookup("gl" #fname)); \
	fname.name = "gl" #fname; \
	fname.api = this;
	RB_GL_OPTIONAL_FUNCTIONS(RB_GL_LOAD_OPTIONAL)
#undef RB_GL_LOAD_OPTIONAL
	return *missing == nullptr;
}

void GLApi::forget(const char *name)
{
#define RB_GL_FORGET(ret, fname, params, args) \
	if (std::strcmp(name, "gl" #fname) == 0) \
		fname.fn = nullptr;
	RB_GL_OPTIONAL_FUNCTIONS(RB_GL_FORGET)
#undef RB_GL_FORGET
}

bool GLApi::injectNow(const char *name)
{
	if (std::strcmp(name, injectName) != 0)
		return false;
	if (injectSkip)
	{
		--injectSkip;
		return false;
	}
	injectName = nullptr;
	++injected;
	return true;
}

void GLApi::drainErrors(const char *where)
{
	for (; injected; --injected)
	{
		++errors;
		std::snprintf(lastError, sizeof(lastError), "%s: 0x%04x (injected)", where, GL_OUT_OF_MEMORY);
		if (!firstError[0])
			std::memcpy(firstError, lastError, sizeof(firstError));
	}
	// A lost context reports errors forever: at most a bounded number per call.
	for (int i = 0; i < 16; ++i)
	{
		const GLenum e = GetError.fn();
		if (e == GL_NO_ERROR)
			return;
		++errors;
		std::snprintf(lastError, sizeof(lastError), "%s: 0x%04x", where, e);
		if (!firstError[0])
			std::memcpy(firstError, lastError, sizeof(firstError));
	}
}

} // namespace gl
} // namespace rb
