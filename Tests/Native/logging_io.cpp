#include "rtsdebug/debug.h"
#include "Utility/executable_path.h"
#include <Utility/assert_policy.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

const char *DebugGetDefaultCommands() { return ""; }

// One stable assertion/crash site each; returns true when the site was skipped.
__attribute__((noinline)) static bool assertSite()
{
    if (Debug::SkipNext()) return true;
    Debug::AssertBegin(__FILE__, __LINE__, "policy assertion").AssertDone();
    return false;
}
__attribute__((noinline)) static bool crashSite()
{
    if (Debug::SkipNext()) return true;
    (Debug::CrashBegin(__FILE__, __LINE__) << "policy crash").CrashDone(false);
    return false;
}

// Runs body in a child with RTS_ASSERT_POLICY=policy; returns its wait status.
template<class F> static int inChild(const char *policy, F body)
{
    const pid_t child = fork();
    if (child < 0) return -1;
    if (child == 0) {
        const rlimit noCore = {0, 0};
        setrlimit(RLIMIT_CORE, &noCore);
        if (policy) setenv("RTS_ASSERT_POLICY", policy, 1); else unsetenv("RTS_ASSERT_POLICY");
        rts::ResetAssertPolicyForTests(); // the child inherits the parent's cached policy
        _exit(body());
    }
    int status = 0;
    return waitpid(child, &status, 0) == child ? status : -1;
}
static bool aborted(int status) { return status != -1 && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT; }
static bool exitedWith(int status, int code) { return status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == code; }

int main()
{
    std::string made = (std::filesystem::temp_directory_path() / "native-logging-XXXXXX").string(); // ($TMPDIR, else /tmp)
    char *const directory = made.data();
    if (!mkdtemp(directory) || chdir(directory)) return 1;
    Debug::Initialize();
    Debug::Command("debug.add l + *");
    const std::string payload(200000, 'x');
    for (const char *name : {"missing/output.log", "/dev/full"}) {
        Debug::Command((std::string("debug.io flat add ") + name).c_str());
        for (int i=0; i<3; ++i) {
            Debug::SkipNext();
            (Debug::LogBegin("io") << payload.c_str()).LogDone();
        }
        Debug::Command("debug.io flat remove");
    }
    std::filesystem::create_directory("copies");
    for (int i=0; i<2; ++i) {
        Debug::Command("debug.io flat add copy.log");
        Debug::Command("debug.io flat copy copies");
        Debug::SkipNext();
        (Debug::LogBegin("io") << "copied marker").LogDone();
        Debug::Command("debug.io flat remove");
    }
    for (const char *name : {"copies/copy.log", "copies/copy(1).log"}) {
        std::ifstream file(name);
        std::string contents((std::istreambuf_iterator<char>(file)), {});
        if (contents.find("copied marker")==std::string::npos) return 2;
    }
    Debug::Command("debug.io flat add *n");
    Debug::Command("debug.io flat remove");
    if (!std::filesystem::exists(".log")) return 3;
    char executablePath[4096];
    if (!getExecutablePath(executablePath, sizeof(executablePath))) return 11;
    const auto executable = std::filesystem::path(executablePath).filename();
    if (executablePath[0] != '/' || !std::filesystem::is_regular_file(executablePath)) return 12;
    Debug::Command("debug.io flat add *e");
    Debug::Command("debug.io flat remove");
    if (!std::filesystem::exists(executable.string() + ".log")) return 4;
    const pid_t child = fork();
    if (child < 0) return 5;
    if (child == 0) {
        const rlimit noCore = {0, 0};
        setrlimit(RLIMIT_CORE, &noCore);
        Debug::SkipNext();
        Debug::AssertBegin(__FILE__, __LINE__, "expected native assertion").AssertDone();
        _exit(0);
    }
    int status = 0;
    if (waitpid(child, &status, 0) != child || !WIFSIGNALED(status) ||
        WTERMSIG(status) != SIGABRT) return 6;
    // RTS_ASSERT_POLICY: abort by default and for unknown values; log continues on
    // every hit ("ignore once"); ignore continues and skips the site afterwards.
    for (auto site : {assertSite, crashSite}) {
        if (!aborted(inChild(nullptr, [site] { site(); return 0; }))) return 7;
        if (!aborted(inChild("bogus", [site] { site(); return 0; }))) return 8;
        if (!exitedWith(inChild("log", [site] {
                for (int i = 0; i < 3; ++i) if (site()) return 1;
                return 0; }), 0)) return 9;
        if (!exitedWith(inChild("ignore", [site] {
                if (site()) return 1;
                for (int i = 0; i < 3; ++i) if (!site()) return 2;
                return 0; }), 0)) return 10;
    }
    std::filesystem::current_path("/");
    std::filesystem::remove_all(directory);
}
