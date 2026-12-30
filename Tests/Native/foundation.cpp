#include "rtsdebug/debug.h"
#include <cstring>
#include <fstream>
#include <sstream>
#include <limits>
#include <filesystem>
#include <sys/wait.h>
#include <sys/resource.h>
#include <unistd.h>

// Startup runs these where there is no default.dbgcmd.
static bool defaultCommandsUsed = false;
const char *DebugGetDefaultCommands()
{
    defaultCommandsUsed = true;
    return "debug.add l + default-test";
}

static bool contains(const char *file, const std::string &text)
{
    std::ifstream stream(file);
    std::ostringstream content;
    content << stream.rdbuf();
    return content.str().find(text)!=std::string::npos;
}

#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#expr); return 1; } } while (false)

extern "C" __attribute__((noinline,visibility("default"))) bool NativeApplicationFrame()
{
    char symbol[512];
    DebugStackwalk::Signature frames;
    DebugStackwalk::StackWalk(frames);
    for (unsigned i=0;i<frames.Size();++i) {
        DebugStackwalk::Signature::GetSymbol(frames.GetAddress(i),symbol,sizeof(symbol));
        if (strstr(symbol,"NativeApplicationFrame")) return true;
    }
    return false;
}

int main(int argc, char **argv)
{
    // Every test run gets its own directory, including shutdown output.
    std::string made=(std::filesystem::temp_directory_path()/"generals-foundation-test-XXXXXX").string(); // ($TMPDIR, else /tmp)
    char *const directory=made.data();
    REQUIRE(mkdtemp(directory));
    REQUIRE(chdir(directory)==0);
    const bool fromFile = argc > 1 && std::strcmp(argv[1], "--dbgcmd") == 0;
    if (fromFile) {
        std::ofstream commands("default.dbgcmd");
        commands << "debug.add l + default-test\n";
        REQUIRE(commands.good());
    }
    Debug::Initialize();
    REQUIRE(defaultCommandsUsed != fromFile);
    Debug::Initialize(); // Repeated startup must not re-register or rerun commands.
    REQUIRE(NativeApplicationFrame());
    Debug::Command("debug.io flat add native.log");
    Debug::Command("debug.add l + *");
    Debug::Command("debug.alwaysflush +");
    Debug::Command("debug.timestamp +");
    Debug::SkipNext();
    (Debug::LogBegin("native-test") << "native-log-marker "
        << std::numeric_limits<unsigned long>::max() << " "
        << std::numeric_limits<long>::min() << " "
        << reinterpret_cast<const void *>(uintptr_t(0x123456789abcdef0)) << "\n").LogDone();
    Debug::Command("debug.io flat remove");
    REQUIRE(contains("native.log","native-log-marker"));
    REQUIRE(contains("native.log","18446744073709551615"));
    REQUIRE(contains("native.log","-9223372036854775808"));
    REQUIRE(contains("native.log","123456789abcdef0"));

    Debug::Command("debug.io flat add ring.log 1");
    for (int i=0;i<100;++i) {
        Debug::SkipNext();
        (Debug::LogBegin("ring") << "ring-line-" << i << "\n").LogDone();
    }
    Debug::Command("debug.io flat remove");
    REQUIRE(std::filesystem::file_size("ring.log")==1024);
    REQUIRE(contains("ring.log","ring-line-99"));
    REQUIRE(!contains("ring.log","ring-line-0\n"));

    DebugStackwalk::Signature trace;
    REQUIRE(DebugStackwalk::StackWalk(trace)>0);
    bool wideAddress=false;
    for (unsigned i=0;i<trace.Size();++i) wideAddress |= trace.GetAddress(i)>0xffffffffu;
    REQUIRE(wideAddress);
    char symbol[512];
    DebugStackwalk::Signature::GetSymbol(trace.GetAddress(0),symbol,sizeof(symbol));
    REQUIRE(symbol[0]);

    // Fatal diagnostics must exit, and flush even bounded/ring log output.
    const pid_t child=fork();
    REQUIRE(child>=0);
    if (!child) {
        rlimit limit{0,0};
        setrlimit(RLIMIT_CORE,&limit);
        Debug::Command("debug.io flat add fatal.log 4");
        DCRASH_RELEASE("fatal-native-marker");
        _exit(99);
    }
    int status=0;
    REQUIRE(waitpid(child,&status,0)==child);
    REQUIRE(WIFEXITED(status) && WEXITSTATUS(status)==1);
    REQUIRE(contains("fatal.log","fatal-native-marker"));
    puts("Native logging, ring buffer, stack addresses and fatal-output checks passed");
    // Keep output for inspection; the logs are here.
    printf("Test output: %s\n",directory);
    return 0;
}
