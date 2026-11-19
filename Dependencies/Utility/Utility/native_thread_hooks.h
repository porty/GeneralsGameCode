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

// Native builds only (batch 39b): hooks run at the start and the end of every
// thread the engine and its native layers create themselves (the D3D8 shim's
// CreateThread, WWLib's ThreadClass, the OpenAL device's refill thread), so a
// per-thread setting reaches them. The native client's fatal-signal report
// (W3DNativeDevice/FatalSignal.h) gives each such thread its own alternate
// signal stack there: sigaltstack is per thread, and without one a stack
// overflow on the thread could not run the report. Threads that libraries
// create (SDL's, the GL driver's, OpenAL Soft's mixer) cannot be reached.
//
// Header only: the hooks live in one function-local static (an inline
// function's static is one object in the program).

#pragma once

#include <atomic>

namespace rts
{

typedef void (*NativeThreadHook)();

struct NativeThreadHooks
{
	std::atomic<NativeThreadHook> start{ nullptr };
	std::atomic<NativeThreadHook> end{ nullptr };
};

inline NativeThreadHooks &nativeThreadHooks()
{
	static NativeThreadHooks hooks;
	return hooks;
}

/// START runs first thing on each created thread, END last (null: none).
inline void setNativeThreadHooks(NativeThreadHook start, NativeThreadHook end)
{
	nativeThreadHooks().start.store(start);
	nativeThreadHooks().end.store(end);
}

/// At the top of a created thread's body: the start hook now, the end hook
/// when the body leaves (the hook taken at the start, so the pair matches).
class NativeThreadScope
{
public:
	NativeThreadScope() : m_end(nativeThreadHooks().end.load())
	{
		if (NativeThreadHook start = nativeThreadHooks().start.load())
			start();
		else
			m_end = nullptr;
	}
	~NativeThreadScope()
	{
		if (m_end)
			m_end();
	}
	NativeThreadScope(const NativeThreadScope &) = delete;
	NativeThreadScope &operator=(const NativeThreadScope &) = delete;

private:
	NativeThreadHook m_end;
};

} // namespace rts
