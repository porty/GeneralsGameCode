// Production cpudetect.cpp runs CPUDetectInitClass at static initialization in
// every process that links it. This test links it and checks, on the build's own
// architecture, that the initializer completed and that _rdtsc ticks at the rate
// it reported: on x86 the calibrated TSC rate, elsewhere the counter's fixed rate
// (arm64 CNTFRQ_EL0, or CLOCK_MONOTONIC nanoseconds).
#include "cpudetect.h"
#include <Utility/intrin_compat.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>
#include <thread>
#include <unistd.h>

// WWLib's debug-new overloads (StringClass); the engine allocator is not linked.
void* operator new[](size_t size, const char*, int) { return ::operator new[](size); }
void operator delete[](void* p, const char*, int) { ::operator delete[](p); }

static void checkAt(bool ok, int line)
{
	if (!ok) { std::fprintf(stderr, "cpu_detect check failed at line %d\n", line); std::abort(); }
}
#define check(ok) checkAt((ok), __LINE__)

// The shadow's cgroup reading (Core/Libraries/Source/NativeShadow/patches/
// wwlib-cpudetect.append), over fixture trees.
unsigned long long Native_Cgroup_Memory_Limit(const char *root, unsigned long long *usage);
void Native_Effective_Memory(const char *root, unsigned long long host, unsigned long long &total, unsigned long long &available);

namespace
{

std::string s_fixtures;

void writeFile(const std::string &path, const std::string &text)
{
	std::filesystem::create_directories(std::filesystem::path(path).parent_path());
	std::ofstream(path) << text;
}

/// A fixture root: /proc/self/cgroup and the files given (path, text).
std::string fixture(const char *name, const std::string &procCgroup, const std::vector<std::pair<std::string, std::string>> &files)
{
	const std::string root = s_fixtures + "/" + name;
	std::filesystem::remove_all(root);
	writeFile(root + "/proc/self/cgroup", procCgroup);
	for (const auto &f : files)
		writeFile(root + f.first, f.second);
	return root;
}

void cgroupFixtures()
{
	const char *tmp = std::getenv("TMPDIR");
	std::string pattern = std::string(tmp && *tmp ? tmp : "/tmp") + "/cpu_detect_cgroup_XXXXXX";
	std::vector<char> buf(pattern.begin(), pattern.end());
	buf.push_back(0);
	const char *made = mkdtemp(buf.data());
	check(made != nullptr);
	s_fixtures = made;
	// The host's RAM of this machine (> 4 GiB: no 32-bit truncation anywhere).
	const unsigned long long host = 66963169280ull, free = 60000000000ull;
	struct Case
	{
		const char *name;
		std::string root;
		unsigned long long total, available;
	};
	const std::string scope = "/user.slice/app.slice/game.scope";
	std::vector<Case> cases;
	// v2, a 2 GiB MemoryMax on the scope's parent; the scope uses 512 MiB.
	cases.push_back({ "v2 constrained", fixture("v2c", "0::" + scope + "\n",
		{ { "/sys/fs/cgroup" + scope + "/memory.max", "max\n" }, { "/sys/fs/cgroup" + scope + "/memory.current", "1\n" },
		  { "/sys/fs/cgroup/user.slice/app.slice/memory.max", "2147483648\n" },
		  { "/sys/fs/cgroup/user.slice/app.slice/memory.current", "536870912\n" }, { "/sys/fs/cgroup/user.slice/memory.max", "max\n" } }),
		2147483648ull, 2147483648ull - 536870912ull });
	// v2, a tighter limit lower down wins; then the nearer one does not loosen it.
	cases.push_back({ "v2 nested", fixture("v2n", "0::" + scope + "\n",
		{ { "/sys/fs/cgroup" + scope + "/memory.max", "1073741824\n" }, { "/sys/fs/cgroup/user.slice/memory.max", "4294967296\n" } }),
		1073741824ull, 1073741824ull });
	// v2 unlimited ("max" everywhere, the root has no file): the host's figures.
	cases.push_back({ "v2 unlimited", fixture("v2u", "0::" + scope + "\n",
		{ { "/sys/fs/cgroup" + scope + "/memory.max", "max\n" }, { "/sys/fs/cgroup/user.slice/app.slice/memory.max", "max\n" } }),
		host, free });
	// A cgroup namespace's root ("0::/"): its own memory.max.
	cases.push_back({ "v2 namespace root", fixture("v2r", "0::/\n", { { "/sys/fs/cgroup/memory.max", "3221225472\n" } }), 3221225472ull,
		3221225472ull });
	// Unreadable or absurd: no limit (a directory where the file should be,
	// garbage, 0, a number with trailing text).
	// A number the kernel never writes ("+N", " N"): no limit, as anything not a whole number.
	cases.push_back({ "v2 signed or spaced", fixture("v2s", "0::" + scope + "\n",
		{ { "/sys/fs/cgroup" + scope + "/memory.max", "+1073741824\n" }, { "/sys/fs/cgroup/user.slice/app.slice/memory.max", " 2147483648\n" } }),
		host, free });
	cases.push_back({ "v2 unreadable", fixture("v2x", "0::" + scope + "\n",
		{ { "/sys/fs/cgroup" + scope + "/memory.max/x", "" }, { "/sys/fs/cgroup/user.slice/app.slice/memory.max", "lots\n" },
		  { "/sys/fs/cgroup/user.slice/memory.max", "0\n" }, { "/sys/fs/cgroup/memory.max", "123abc\n" } }),
		host, free });
	// No cgroup file at all.
	cases.push_back({ "no /proc/self/cgroup", s_fixtures + "/none", host, free });
	// v1: the memory controller's hierarchy (with others on its line); 2^63
	// rounded down (the kernel's "unlimited") on the parent is none.
	cases.push_back({ "v1 constrained", fixture("v1c", "12:cpuset:/\n4:memory,hugetlb:/docker/abc\n0::/\n",
		{ { "/sys/fs/cgroup/memory/docker/abc/memory.limit_in_bytes", "6442450944\n" },
		  { "/sys/fs/cgroup/memory/docker/abc/memory.usage_in_bytes", "1073741824\n" },
		  { "/sys/fs/cgroup/memory/docker/memory.limit_in_bytes", "9223372036854771712\n" } }),
		6442450944ull, 6442450944ull - 1073741824ull });
	cases.push_back({ "v1 unlimited", fixture("v1u", "4:memory:/docker/abc\n",
		{ { "/sys/fs/cgroup/memory/docker/abc/memory.limit_in_bytes", "9223372036854771712\n" } }), host, free });
	// Used past the limit: none available, not a wrapped huge figure.
	cases.push_back({ "v2 over the limit", fixture("v2o", "0::/a\n",
		{ { "/sys/fs/cgroup/a/memory.max", "1000000000\n" }, { "/sys/fs/cgroup/a/memory.current", "1500000000\n" } }), 1000000000ull, 0 });
	for (const Case &c : cases)
	{
		unsigned long long total = 0, available = free;
		Native_Effective_Memory(c.root.c_str(), host, total, available);
		const bool ok = total == c.total && available == c.available;
		std::printf("cgroup fixture %s: total %llu, available %llu (expected %llu, %llu): %s\n", c.name, total, available, c.total, c.available,
			ok ? "ok" : "FAIL");
		check(ok);
	}
	std::filesystem::remove_all(s_fixtures);
}

} // namespace

int main()
{
	cgroupFixtures();
	const long long ticksPerSecond = CPUDetectClass::Get_Processor_Ticks_Per_Second();
	std::printf("ticks/s %lld, CPUID %d, speed %d MHz\n", ticksPerSecond,
		int(CPUDetectClass::Has_CPUID_Instruction()), CPUDetectClass::Get_Processor_Speed());
	check(ticksPerSecond > 0);
	check(CPUDetectClass::Get_Inv_Processor_Ticks_Per_Second() > 0.0);
#if RTS_TICK_COUNTER_IS_X86_TSC
	check(CPUDetectClass::Has_CPUID_Instruction());
#else
	check(!CPUDetectClass::Has_CPUID_Instruction());
	check(CPUDetectClass::Get_Processor_Speed() == 0); // unknown, not the timer rate
	check((unsigned long long)ticksPerSecond == rts_tick_counter_frequency());
#endif

	// The counter is monotonic and its reported rate matches wall time within a
	// generous tolerance (loaded CI machines and emulators).
	const auto wall0 = std::chrono::steady_clock::now();
	const unsigned long long tick0 = _rdtsc();
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	const unsigned long long tick1 = _rdtsc();
	const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();
	check(tick1 > tick0);
	const double measured = double(tick1 - tick0) * CPUDetectClass::Get_Inv_Processor_Ticks_Per_Second();
	std::printf("100 ms sleep: wall %.3f s, counter %.3f s\n", wall, measured);
	check(measured > wall * 0.5 && measured < wall * 2.0);
	// The system's memory (batch 38: natively 0 before, which failed GameLOD's
	// 256 MB check and turned the shell map off): the total is the system's
	// physical memory, the available part at most that.
	const unsigned long long total = (unsigned long long)sysconf(_SC_PHYS_PAGES) * (unsigned long long)sysconf(_SC_PAGESIZE);
	std::printf("physical memory %llu bytes (system %llu), available %llu\n", (unsigned long long)CPUDetectClass::Get_Total_Physical_Memory(),
		total, (unsigned long long)CPUDetectClass::Get_Available_Physical_Memory());
	// The process's cgroup limits (review of batch 38): the effective memory
	// is the smallest of the RAM and every memory.max (cgroup v2) from the
	// process's cgroup up to the root; read here independently.
	unsigned long long expected = total, cgroupLimit = 0;
	if (FILE *f = std::fopen("/proc/self/cgroup", "r"))
	{
		char line[4096];
		std::string path;
		while (std::fgets(line, sizeof(line), f))
			if (std::strncmp(line, "0::", 3) == 0)
			{
				path = line + 3;
				while (!path.empty() && (path.back() == '\n' || path.back() == '\r'))
					path.pop_back();
			}
		std::fclose(f);
		while (!path.empty())
		{
			if (FILE *m = std::fopen(("/sys/fs/cgroup" + (path == "/" ? std::string() : path) + "/memory.max").c_str(), "r"))
			{
				unsigned long long v = 0;
				if (std::fscanf(m, "%llu", &v) == 1 && v > 0 && (cgroupLimit == 0 || v < cgroupLimit))
					cgroupLimit = v;
				std::fclose(m);
			}
			if (path == "/")
				break;
			const size_t slash = path.find_last_of('/');
			path = slash == 0 ? "/" : path.substr(0, slash);
		}
	}
	if (cgroupLimit != 0 && cgroupLimit < expected)
		expected = cgroupLimit;
	std::printf("cgroup v2 limit %llu (0: none), expected total %llu\n", cgroupLimit, expected);
	check(CPUDetectClass::Get_Total_Physical_Memory() == expected);
	check(CPUDetectClass::Get_Available_Physical_Memory() > 0 && CPUDetectClass::Get_Available_Physical_Memory() <= total);
	check(CPUDetectClass::Get_Total_Virtual_Memory() >= CPUDetectClass::Get_Total_Physical_Memory());
	return 0;
}
