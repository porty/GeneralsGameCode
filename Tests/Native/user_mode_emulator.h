#pragma once
// The user-mode emulator running this process (batch 45; one copy since 45b):
// under qemu-user through binfmt_misc (an arm64 build tested on an x86-64
// host) /proc/self/exe answers the program and /proc/thread-self/exe the
// emulator; natively both are the program. Its path, else empty (also when
// /proc cannot say).
#include <cstring>
#include <string>
#include <unistd.h>

inline std::string userModeEmulator()
{
	char self[4096] = {}, thread[4096] = {};
	if (readlink("/proc/self/exe", self, sizeof(self) - 1) <= 0 || readlink("/proc/thread-self/exe", thread, sizeof(thread) - 1) <= 0)
		return std::string();
	return std::strcmp(self, thread) == 0 ? std::string() : std::string(thread);
}
