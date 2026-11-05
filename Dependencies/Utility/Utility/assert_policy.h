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
// Fatal release crashes ignore the policy and always terminate. The variable is
// read once, at the first assertion; ResetAssertPolicyForTests re-reads it.

#pragma once

#ifndef _WIN32
#include <atomic>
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

inline AssertPolicy ReadAssertPolicyFromEnvironment()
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

// The policy as of the first assertion, -1 until then. One cache per process
// (inline function statics are shared by every unit). Reading the environment
// once keeps assertions on other threads from calling getenv while the program
// may be calling setenv.
inline std::atomic<int> &AssertPolicyCache()
{
	static std::atomic<int> cache(-1);
	return cache;
}

inline AssertPolicy GetAssertPolicy()
{
	std::atomic<int> &cache = AssertPolicyCache();
	int policy = cache.load(std::memory_order_acquire);
	if (policy < 0)
	{
		int expected = -1;
		policy = static_cast<int>(ReadAssertPolicyFromEnvironment());
		// If another thread got there first, use its value.
		if (!cache.compare_exchange_strong(expected, policy, std::memory_order_acq_rel))
			policy = expected;
	}
	return static_cast<AssertPolicy>(policy);
}

// Test hook: forget the cached policy, so the next assertion reads
// RTS_ASSERT_POLICY again. Not for use while other threads may assert.
inline void ResetAssertPolicyForTests()
{
	AssertPolicyCache().store(-1, std::memory_order_release);
}

inline const char *AssertPolicyHint()
{
	return "Set RTS_ASSERT_POLICY=log to continue past assertions, or =ignore to skip each site after its first hit.\n";
}
} // namespace rts
#endif
