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

// The native client's report of a fatal signal (native builds; batch 39). A
// client that died of SIGSEGV said nothing (exit 139, no output): Windows has
// the engine's own crash dialog and minidump, natively nothing ran. Now the
// signal's number and name, the faulting address and a backtrace of the
// thread go to stderr, then the signal is raised again with its default action
// (the exit status and a core dump stay what they were).

#pragma once

namespace w3dnative
{

/// Handlers for SIGSEGV, SIGBUS, SIGILL, SIGFPE and SIGABRT that write
/// "TAG: fatal signal N (SIGNAME) ..." and a backtrace (glibc's backtrace,
/// symbol names where the executable exports them) to stderr on an alternate
/// stack, then re-raise. Under AddressSanitizer or ThreadSanitizer only
/// SIGABRT's (the sanitizers report the faults themselves).
void installFatalSignalHandlers(const char *tag);

/// The name of signal SIG ("SIGSEGV"), "signal" for one not listed.
const char *signalName(int sig);

} // namespace w3dnative
