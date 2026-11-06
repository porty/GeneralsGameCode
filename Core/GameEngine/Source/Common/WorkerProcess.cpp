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

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#include "Common/WorkerProcess.h"

#ifdef _WIN32

// We need Job-related functions, but these aren't defined in the Windows-headers that VC6 uses.
// So we define them here and load them dynamically.
#if defined(_MSC_VER) && _MSC_VER < 1300
struct JOBOBJECT_BASIC_LIMIT_INFORMATION2
{
	LARGE_INTEGER PerProcessUserTimeLimit;
	LARGE_INTEGER PerJobUserTimeLimit;
	DWORD LimitFlags;
	SIZE_T MinimumWorkingSetSize;
	SIZE_T MaximumWorkingSetSize;
	DWORD ActiveProcessLimit;
	ULONG_PTR Affinity;
	DWORD PriorityClass;
	DWORD SchedulingClass;
};
struct IO_COUNTERS
{
	ULONGLONG ReadOperationCount;
	ULONGLONG WriteOperationCount;
	ULONGLONG OtherOperationCount;
	ULONGLONG ReadTransferCount;
	ULONGLONG WriteTransferCount;
	ULONGLONG OtherTransferCount;
};
struct JOBOBJECT_EXTENDED_LIMIT_INFORMATION
{
	JOBOBJECT_BASIC_LIMIT_INFORMATION2 BasicLimitInformation;
	IO_COUNTERS IoInfo;
	SIZE_T ProcessMemoryLimit;
	SIZE_T JobMemoryLimit;
	SIZE_T PeakProcessMemoryUsed;
	SIZE_T PeakJobMemoryUsed;
};

#define JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE 0x00002000
const int JobObjectExtendedLimitInformation = 9;

typedef HANDLE (WINAPI *PFN_CreateJobObjectW)(LPSECURITY_ATTRIBUTES, LPCWSTR);
typedef BOOL (WINAPI *PFN_SetInformationJobObject)(HANDLE, JOBOBJECTINFOCLASS, LPVOID, DWORD);
typedef BOOL (WINAPI *PFN_AssignProcessToJobObject)(HANDLE, HANDLE);

static PFN_CreateJobObjectW CreateJobObjectW = (PFN_CreateJobObjectW)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateJobObjectW");
static PFN_SetInformationJobObject SetInformationJobObject = (PFN_SetInformationJobObject)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetInformationJobObject");
static PFN_AssignProcessToJobObject AssignProcessToJobObject = (PFN_AssignProcessToJobObject)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "AssignProcessToJobObject");
#endif

WorkerProcess::WorkerProcess()
{
	m_processHandle = nullptr;
	m_readHandle = nullptr;
	m_jobHandle = nullptr;
	m_exitcode = 0;
	m_isDone = false;
}

bool WorkerProcess::startProcess(UnicodeString command)
{
	m_stdOutput.clear();
	m_isDone = false;

	// Create pipe for reading console output
	SECURITY_ATTRIBUTES saAttr = { sizeof(SECURITY_ATTRIBUTES) };
	saAttr.bInheritHandle = TRUE;
	HANDLE writeHandle = nullptr;
	if (!CreatePipe(&m_readHandle, &writeHandle, &saAttr, 0))
		return false;
	SetHandleInformation(m_readHandle, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW si = { sizeof(STARTUPINFOW) };
	si.dwFlags = STARTF_FORCEOFFFEEDBACK; // Prevent cursor wait animation
	si.dwFlags |= STARTF_USESTDHANDLES;
	si.hStdError = writeHandle;
	si.hStdOutput = writeHandle;

	PROCESS_INFORMATION pi = { nullptr };

	if (!CreateProcessW(nullptr, (LPWSTR)command.str(),
			nullptr, nullptr, /*bInheritHandles=*/TRUE, 0,
			nullptr, nullptr, &si, &pi))
	{
		CloseHandle(writeHandle);
		CloseHandle(m_readHandle);
		m_readHandle = nullptr;
		return false;
	}

	CloseHandle(pi.hThread);
	CloseHandle(writeHandle);
	m_processHandle = pi.hProcess;

	// We want to make sure that when our process is killed, our workers automatically terminate as well.
	// In Windows, the way to do this is to attach the worker to a job we own.
	m_jobHandle = CreateJobObjectW != nullptr ? CreateJobObjectW(nullptr, nullptr) : nullptr;
	if (m_jobHandle != nullptr)
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION jobInfo = { 0 };
		jobInfo.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(m_jobHandle, (JOBOBJECTINFOCLASS)JobObjectExtendedLimitInformation, &jobInfo, sizeof(jobInfo));
		AssignProcessToJobObject(m_jobHandle, m_processHandle);
	}

	return true;
}

bool WorkerProcess::isRunning() const
{
	return m_processHandle != nullptr;
}

bool WorkerProcess::isDone() const
{
	return m_isDone;
}

DWORD WorkerProcess::getExitCode() const
{
	return m_exitcode;
}

AsciiString WorkerProcess::getStdOutput() const
{
	return m_stdOutput;
}

bool WorkerProcess::fetchStdOutput()
{
	while (true)
	{
		// Call PeekNamedPipe to make sure ReadFile won't block
		DWORD bytesAvailable = 0;
		DEBUG_ASSERTCRASH(m_readHandle != nullptr, ("Is not expected null"));
		BOOL success = PeekNamedPipe(m_readHandle, nullptr, 0, nullptr, &bytesAvailable, nullptr);
		if (!success)
			return true;
		if (bytesAvailable == 0)
		{
			// Child process is still running and we have all output so far
			return false;
		}

		DWORD readBytes = 0;
		char buffer[1024];
		success = ReadFile(m_readHandle, buffer, ARRAY_SIZE(buffer)-1, &readBytes, nullptr);
		if (!success)
			return true;
		DEBUG_ASSERTCRASH(readBytes != 0, ("expected readBytes to be non null"));

		// Remove \r, otherwise each new line is doubled when we output it again
		for (int i = 0; i < readBytes; i++)
			if (buffer[i] == '\r')
				buffer[i] = ' ';
		buffer[readBytes] = 0;
		m_stdOutput.concat(buffer);
	}
}

void WorkerProcess::update()
{
	if (!isRunning())
		return;

	if (!fetchStdOutput())
	{
		// There is still potential output pending
		return;
	}

	// Pipe broke, that means the process already exited. But we call this just to make sure
	WaitForSingleObject(m_processHandle, INFINITE);
	GetExitCodeProcess(m_processHandle, &m_exitcode);
	CloseHandle(m_processHandle);
	m_processHandle = nullptr;

	CloseHandle(m_readHandle);
	m_readHandle = nullptr;

	CloseHandle(m_jobHandle);
	m_jobHandle = nullptr;

	m_isDone = true;
}

void WorkerProcess::kill()
{
	if (!isRunning())
		return;

	if (m_processHandle != nullptr)
	{
		TerminateProcess(m_processHandle, 1);
		CloseHandle(m_processHandle);
		m_processHandle = nullptr;
	}

	if (m_readHandle != nullptr)
	{
		CloseHandle(m_readHandle);
		m_readHandle = nullptr;
	}

	if (m_jobHandle != nullptr)
	{
		CloseHandle(m_jobHandle);
		m_jobHandle = nullptr;
	}

	m_stdOutput.clear();
	m_isDone = false;
}

#else // !_WIN32

// Native workers: posix_spawn with stdout and stderr on a non-blocking pipe.
// The command is a Windows-style command line (ReplaySimulation quotes the
// executable and the replay path); it is split into arguments here. Unlike a
// Windows job object, nothing kills a worker if this process dies abruptly;
// kill() and a normal exit through update() reap it.

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string>
#include <vector>

extern char **environ;

namespace
{
// CommandLineToArgvW's main rules: whitespace separates arguments outside
// double quotes; 2n backslashes before a quote are n backslashes and the quote
// toggles quoting, 2n+1 are n backslashes and a literal quote; other
// backslashes are literal.
std::vector<std::string> splitCommandLine(const char *line)
{
	std::vector<std::string> args;
	const char *p = line;
	while (true)
	{
		while (*p == ' ' || *p == '\t')
			++p;
		if (*p == '\0')
			break;
		std::string arg;
		bool quoted = false;
		while (*p != '\0' && (quoted || (*p != ' ' && *p != '\t')))
		{
			if (*p == '\\')
			{
				size_t slashes = 0;
				while (*p == '\\')
				{
					++slashes;
					++p;
				}
				if (*p == '"')
				{
					arg.append(slashes / 2, '\\');
					if (slashes % 2)
					{
						arg += '"';
						++p;
					}
				}
				else
				{
					arg.append(slashes, '\\');
				}
			}
			else if (*p == '"')
			{
				quoted = !quoted;
				++p;
			}
			else
			{
				arg += *p++;
			}
		}
		args.push_back(arg);
	}
	return args;
}
}

WorkerProcess::WorkerProcess()
{
	m_pid = 0;
	m_readFd = -1;
	m_exitcode = 0;
	m_isDone = false;
}

bool WorkerProcess::startProcess(UnicodeString command)
{
	m_stdOutput.clear();
	m_isDone = false;

	AsciiString commandUtf8;
	commandUtf8.translate(command);
	std::vector<std::string> args = splitCommandLine(commandUtf8.str());
	if (args.empty())
		return false;
	std::vector<char *> argv;
	for (size_t i = 0; i < args.size(); ++i)
		argv.push_back(&args[i][0]);
	argv.push_back(nullptr);

	int fds[2];
	if (pipe(fds) != 0)
		return false;
	// The read end stays in this process only; the write end becomes the
	// worker's stdout and stderr.
	fcntl(fds[0], F_SETFD, FD_CLOEXEC);
	fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);

	posix_spawn_file_actions_t actions;
	posix_spawn_file_actions_init(&actions);
	posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
	posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
	posix_spawn_file_actions_addclose(&actions, fds[1]);

	pid_t pid = 0;
	const int result = posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ);
	posix_spawn_file_actions_destroy(&actions);
	close(fds[1]);
	if (result != 0)
	{
		close(fds[0]);
		return false;
	}

	m_pid = (int)pid;
	m_readFd = fds[0];
	return true;
}

bool WorkerProcess::isRunning() const
{
	return m_pid != 0;
}

bool WorkerProcess::isDone() const
{
	return m_isDone;
}

UnsignedInt WorkerProcess::getExitCode() const
{
	return m_exitcode;
}

AsciiString WorkerProcess::getStdOutput() const
{
	return m_stdOutput;
}

bool WorkerProcess::fetchStdOutput()
{
	DEBUG_ASSERTCRASH(m_readFd != -1, ("Is not expected closed"));
	while (true)
	{
		char buffer[1024];
		const ssize_t readBytes = read(m_readFd, buffer, ARRAY_SIZE(buffer) - 1);
		if (readBytes > 0)
		{
			// Remove \r as the Windows build does.
			for (ssize_t i = 0; i < readBytes; i++)
				if (buffer[i] == '\r')
					buffer[i] = ' ';
			buffer[readBytes] = 0;
			m_stdOutput.concat(buffer);
			continue;
		}
		if (readBytes < 0 && errno == EINTR)
			continue;
		if (readBytes < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			return false; // still running, all output so far received
		return true; // end of file: every writer (the worker) closed the pipe
	}
}

void WorkerProcess::update()
{
	if (!isRunning())
		return;

	if (!fetchStdOutput())
	{
		// There is still potential output pending
		return;
	}

	// The pipe closed, so the worker exited (or closed its output); wait for it.
	int status = 0;
	pid_t waited;
	do
		waited = waitpid((pid_t)m_pid, &status, 0);
	while (waited < 0 && errno == EINTR);
	if (waited == (pid_t)m_pid && WIFEXITED(status))
		m_exitcode = (UnsignedInt)WEXITSTATUS(status);
	else if (waited == (pid_t)m_pid && WIFSIGNALED(status))
		m_exitcode = 128 + (UnsignedInt)WTERMSIG(status);
	else
		m_exitcode = 1;
	m_pid = 0;

	close(m_readFd);
	m_readFd = -1;

	m_isDone = true;
}

void WorkerProcess::kill()
{
	if (!isRunning())
		return;

	if (m_pid != 0)
	{
		::kill((pid_t)m_pid, SIGKILL);
		while (waitpid((pid_t)m_pid, nullptr, 0) < 0 && errno == EINTR)
		{
		}
		m_pid = 0;
	}

	if (m_readFd != -1)
	{
		close(m_readFd);
		m_readFd = -1;
	}

	m_stdOutput.clear();
	m_isDone = false;
}

#endif // _WIN32
