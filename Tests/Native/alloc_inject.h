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

// Allocation-failure injection for native tests (a harness of the tests',
// reusable by any test executable that links alloc_inject.cpp, which replaces
// the executable's operator new and delete: link it into one executable at a
// time, never into a library).
//
// Every operator new of the executable (its own code and the libraries linked
// in) goes through the replacement, which
// - counts the allocations not yet deleted (live()): a scenario that releases
//   everything it made must leave the count where it found it, at any
//   optimization level, with or without a sanitizer;
// - refuses single requests above a limit (setLimit) and records the largest
//   request (largest()), to show a size claim is checked before anything is
//   allocated for it;
// - fails the Nth allocation made inside Injector::call (std::bad_alloc, as
//   an allocation that cannot be satisfied throws), one allocation at a time:
//   injectEach runs a scenario with N = 1, 2, ... until the scenario's calls
//   make fewer than N allocations, so every allocation the code under test
//   makes on that path fails once, in its own run.
//
// The nothrow forms return null where the others throw. Aligned forms are
// the standard library's (not counted, never failed).

#pragma once

#include <cstddef>
#include <functional>
#include <string>

namespace alloc_inject
{

/// Single requests above LIMIT throw std::bad_alloc (SIZE_MAX: none).
void setLimit(size_t limit);
/// The largest request made since resetLargest().
size_t largest();
void resetLargest();
/// Allocations made through operator new and not deleted yet.
long live();

/// What injectEach hands a scenario: run the calls under test through call().
class Injector
{
public:
	/// Runs F with the injection armed: allocations made inside (and only
	/// those) are counted, and the Nth of them in the whole scenario fails.
	/// An exception F lets out is caught and recorded (escaped()): the
	/// result is then ESCAPEDVALUE.
	template <typename F, typename R> R call(F &&f, R escapedValue)
	{
		enter();
		try
		{
			R r = f();
			leave();
			return r;
		}
		catch (...)
		{
			leave();
			m_escaped = true;
			return escapedValue;
		}
	}
	/// Whether an exception left a call() in this run.
	bool escaped() const { return m_escaped; }
	/// Whether this run's injected failure happened (false in the reference
	/// run, N = 0, and once N exceeds the allocations the calls make).
	bool fired() const;
	/// The allocation that fails in this run (0: none).
	size_t failing() const { return m_n; }

private:
	friend struct Driver;
	void enter();
	void leave();
	size_t m_n = 0;
	bool m_escaped = false;
};

struct Outcome
{
	size_t points = 0;		// allocations the scenario's calls make (each failed once)
	size_t failedRuns = 0;	// runs whose invariants broke
	size_t first = 0;		// the first of them (its N)
	std::string why;		// what broke in it
};

/// Runs SCENARIO once as a warm-up (statics, caches), once with no failure
/// (the reference run, N = 0), then with the Nth allocation inside its
/// call()s failing, N = 1, 2, ..., until a run in which no injected failure
/// happened, or MAXPOINTS. SCENARIO returns "" when its own invariants hold,
/// else what broke; the harness adds two of its own: no exception left a
/// call(), and the whole scenario left no allocation live (it must release
/// everything it made, setup included).
Outcome injectEach(const std::function<std::string(Injector &)> &scenario, size_t maxPoints = 200000);

/// Runs BODY once with the Nth allocation inside its call()s failing (no
/// warm-up, no reference run): for a scenario that must run in a fresh
/// process, one N per process (batch 41b: the shim's first font search,
/// whose one-time state a warm-up would make). Returns whether the failure
/// happened (false: the calls made fewer than N allocations).
bool injectOnce(size_t n, const std::function<void(Injector &)> &body);

} // namespace alloc_inject
