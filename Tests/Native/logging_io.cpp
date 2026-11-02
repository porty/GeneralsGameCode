#include "debug/debug.h"
#include <filesystem>
#include <fstream>
#include <string>
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

const char *DebugGetDefaultCommands() { return ""; }

int main()
{
    char directory[] = "/tmp/native-logging-XXXXXX";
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
    const auto executable = std::filesystem::read_symlink("/proc/self/exe").filename();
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
    std::filesystem::current_path("/tmp");
    std::filesystem::remove_all(directory);
}
