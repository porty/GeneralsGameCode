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

// Native (non-Windows) replacement for the abort/retry/ignore assertion dialog.
// Windows keeps its dialog and never consults this policy.
//
// RTS_ASSERT_POLICY selects what a failed, non-fatal assertion does:
//   abort  (default, also for unset or unknown values) - report and abort().
//   log    - report every hit and continue ("ignore once" each time).
//   ignore - report the first hit, then skip that site ("ignore always").
// Fatal release crashes ignore the policy and always terminate.

#pragma once

#ifndef _WIN32
#include <cstdlib>
#include <cstring>

namespace rts
{
enum class AssertPolicy
{
	Abort,
	Log,
	Ignore,
};

inline AssertPolicy GetAssertPolicy()
{
	const char *value = std::getenv("RTS_ASSERT_POLICY");
	if (value != nullptr)
	{
		if (std::strcmp(value, "log") == 0)
			return AssertPolicy::Log;
		if (std::strcmp(value, "ignore") == 0)
			return AssertPolicy::Ignore;
	}
	return AssertPolicy::Abort;
}

inline const char *AssertPolicyHint()
{
	return "Set RTS_ASSERT_POLICY=log to continue past assertions, or =ignore to skip each site after its first hit.\n";
}
} // namespace rts
#endif
