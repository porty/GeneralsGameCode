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

// The replaceable operator new / delete of a test executable, with
// allocation-failure injection (alloc_inject.h).

#include "alloc_inject.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <new>

namespace
{
std::atomic<size_t> g_limit{ SIZE_MAX };
std::atomic<size_t> g_largest{ 0 };
std::atomic<long> g_live{ 0 };
// Injection: allocations inside Injector::call (depth > 0) are counted; the
// FAILAT-th throws once.
std::atomic<int> g_depth{ 0 };
std::atomic<size_t> g_counted{ 0 };
std::atomic<size_t> g_failAt{ 0 };
std::atomic<bool> g_fired{ false };

void *allocate(size_t n)
{
	size_t largest = g_largest.load(std::memory_order_relaxed);
	while (n > largest && !g_largest.compare_exchange_weak(largest, n, std::memory_order_relaxed))
	{
	}
	if (n > g_limit.load(std::memory_order_relaxed))
		throw std::bad_alloc();
	if (g_depth.load(std::memory_order_relaxed) > 0)
	{
		const size_t index = ++g_counted;
		if (index == g_failAt.load(std::memory_order_relaxed))
		{
			g_fired = true;
			throw std::bad_alloc();
		}
	}
	void *p = std::malloc(n ? n : 1);
	if (!p)
		throw std::bad_alloc();
	++g_live;
	return p;
}

void deallocate(void *p) noexcept
{
	if (!p)
		return;
	--g_live;
	std::free(p);
}
} // namespace

void *operator new(size_t n) { return allocate(n); }
void *operator new[](size_t n) { return allocate(n); }
void *operator new(size_t n, const std::nothrow_t &) noexcept
{
	try
	{
		return allocate(n);
	}
	catch (...)
	{
		return nullptr;
	}
}
void *operator new[](size_t n, const std::nothrow_t &t) noexcept { return operator new(n, t); }
void operator delete(void *p) noexcept { deallocate(p); }
void operator delete[](void *p) noexcept { deallocate(p); }
void operator delete(void *p, size_t) noexcept { deallocate(p); }
void operator delete[](void *p, size_t) noexcept { deallocate(p); }
void operator delete(void *p, const std::nothrow_t &) noexcept { deallocate(p); }
void operator delete[](void *p, const std::nothrow_t &) noexcept { deallocate(p); }

namespace alloc_inject
{

void setLimit(size_t limit) { g_limit = limit; }
size_t largest() { return g_largest; }
void resetLargest() { g_largest = 0; }
long live() { return g_live; }

void Injector::enter() { ++g_depth; }
void Injector::leave() { --g_depth; }
bool Injector::fired() const { return g_fired; }

struct Driver
{
	static void start(Injector &inj, size_t n)
	{
		inj.m_n = n;
		inj.m_escaped = false;
		g_counted = 0;
		g_fired = false;
		g_failAt = n;
	}
	static void stop()
	{
		g_failAt = 0;
		g_counted = 0;
	}
};

bool injectOnce(size_t n, const std::function<void(Injector &)> &body)
{
	Injector inj;
	Driver::start(inj, n);
	body(inj);
	const bool fired = inj.fired();
	Driver::stop();
	return fired;
}

Outcome injectEach(const std::function<std::string(Injector &)> &scenario, size_t maxPoints)
{
	Outcome out;
	for (size_t n = 0;; ++n)
	{
		Injector inj;
		if (n == 0)
		{
			Driver::start(inj, 0);
			scenario(inj);	// the warm-up: one-time allocations (statics) are not leaks
			Driver::stop();
		}
		const long before = live();
		Driver::start(inj, n);
		std::string why = scenario(inj);
		const bool fired = inj.fired();
		Driver::stop();
		const long left = live() - before;
		if (inj.escaped())
			why = "an exception left the call" + (why.empty() ? std::string() : "; " + why);
		else if (why.empty() && left != 0)
			why = std::to_string(left) + " allocation(s) left live";
		if (!why.empty())
		{
			if (out.failedRuns++ == 0)
			{
				out.first = n;
				out.why = why;
			}
		}
		if (n > 0 && !fired)
		{
			out.points = n - 1;	// run N made fewer than N allocations
			break;
		}
		if (n >= maxPoints)
		{
			out.points = n;
			if (out.failedRuns++ == 0)
			{
				out.first = n;
				out.why = "more than " + std::to_string(maxPoints) + " allocations: the scenario does not converge";
			}
			break;
		}
	}
	return out;
}

} // namespace alloc_inject
