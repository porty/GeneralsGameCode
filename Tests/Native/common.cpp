#include "Lib/Debug.h"
#include "rtsdebug/debug.h"
#include <Utility/assert_policy.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <thread>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

static void check(bool ok, const char *message) { if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); } }
static std::string crashMessage;
static void crashHandler(const char *message) { crashMessage = message; }
#ifdef ALLOW_DEBUG_UTILS
static std::vector<std::string> messages;
static void logHandler(const char *message, const char *end) { messages.push_back(std::string(message) + end); }
static void recursiveHandler(const char *message, const char *end) {
    if (std::strcmp(message, "outer") == 0) DebugLog("inner");
    messages.push_back(std::string(message) + end);
}
static bool ignoreAsserts() { return true; }
static int ignored;
static void ignoredHandler() { ++ignored; }
#endif
int main()
{
  Debug::Initialize();
    DebugSetCrashHandler(crashHandler);
    check(DebugGetCrashHandler() == crashHandler, "crash handler registration failed");
#ifdef ALLOW_DEBUG_UTILS
    DebugInit(DEBUG_FLAG_LOG_TO_FILE);
    check(DebugGetFlags() == DEBUG_FLAG_LOG_TO_FILE, "initial flags incorrect");
#ifdef DEBUG_LOGGING
    DebugSetLogHandler(logHandler);
    DebugLog("formatted %d", 42);
    DebugLogRaw("raw");
    check(messages.size() == 2 && messages[0] == "formatted 42\n" && messages[1] == "raw", "log callback incorrect");
    messages.clear();
    DebugSetLogHandler(recursiveHandler);
    DebugLog("outer");
    check(messages.size() == 2 && messages[0] == "inner\n" && messages[1] == "outer\n", "recursive log callback corrupted messages");
    DebugSetLogHandler(logHandler);
    DebugOpenLogFile("native_common_test_", "");
    const std::string filename = DebugGetLogFileName();
    const std::string previous = DebugGetLogFileNamePrev();
    DebugLog("file marker");
    messages.clear();
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) threads.emplace_back([t] { for (int i = 0; i < 100; ++i) DebugLog("thread %d item %d", t, i); });
    for (auto &thread : threads) thread.join();
    check(messages.size() == 400, "concurrent log messages lost");
    for (int t = 0; t < 4; ++t) for (int i = 0; i < 100; ++i) {
        const std::string expected = "thread " + std::to_string(t) + " item " + std::to_string(i) + "\n";
        int count = 0; for (const auto &message : messages) if (message == expected) ++count;
        check(count == 1, "concurrent log message corrupted or duplicated");
    }
    DebugShutdown();
    FILE *file = std::fopen(filename.c_str(), "r"); check(file != nullptr, "log file missing");
    std::string contents; char buffer[512]; while (std::fgets(buffer, sizeof(buffer), file)) contents += buffer; std::fclose(file);
    check(contents.find("file marker\n") != std::string::npos && contents.find("Log closed:") != std::string::npos, "log file contents incorrect");
    DebugInit(DEBUG_FLAG_LOG_TO_FILE); DebugOpenLogFile("native_common_test_", ""); DebugLog("second session"); DebugShutdown();
    file = std::fopen(previous.c_str(), "r"); check(file != nullptr, "previous log missing"); std::fclose(file);
    std::remove(filename.c_str()); std::remove(previous.c_str());
    DebugSetLogHandler(nullptr);
#endif
    check(DebugGetFlags() == 0, "shutdown did not reset flags");
#ifdef DEBUG_CRASHING
    DebugCrash("handler %d", 7); check(crashMessage.find("handler 7") != std::string::npos, "crash handler message incorrect");
    DebugSetCrashHandler(nullptr); DebugSetIgnoreAssertsQuery(ignoreAsserts); DebugSetCrashIgnoredHandler(ignoredHandler);
    char ignore = 0; TheCurrentIgnoreCrashPtr = &ignore; DebugCrash("ignored"); TheCurrentIgnoreCrashPtr = nullptr;
    check(ignore == 1 && ignored == 1, "ignored crash callback incorrect");
    DebugSetIgnoreAssertsQuery(nullptr); DebugSetCrashIgnoredHandler(nullptr);
#ifndef _WIN32
    pid_t child = fork(); check(child >= 0, "fork failed"); if (child == 0) { DebugCrash("expected abort"); _exit(0); }
    int status = 0; check(waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT, "crash did not abort");
    // RTS_ASSERT_POLICY=log continues on every hit; =ignore also marks the site ignored.
    setenv("RTS_ASSERT_POLICY", "log", 1); rts::ResetAssertPolicyForTests();
    int hits = 0;
    for (int i = 0; i < 3; ++i) { ++hits; DEBUG_CRASH(("policy log %d", i)); }
    check(hits == 3, "log policy did not continue");
    char site = 0; TheCurrentIgnoreCrashPtr = &site; DebugCrash("policy log"); TheCurrentIgnoreCrashPtr = nullptr;
    check(site == 0, "log policy ignored the site");
    // The policy is cached: without the reset the change is not seen.
    setenv("RTS_ASSERT_POLICY", "ignore", 1);
    check(rts::GetAssertPolicy() == rts::AssertPolicy::Log, "assert policy not cached");
    rts::ResetAssertPolicyForTests();
    check(rts::GetAssertPolicy() == rts::AssertPolicy::Ignore, "assert policy reset did not re-read");
    DebugSetCrashIgnoredHandler(ignoredHandler);
    TheCurrentIgnoreCrashPtr = &site; DebugCrash("policy ignore"); TheCurrentIgnoreCrashPtr = nullptr;
    check(site == 1 && ignored == 2, "ignore policy did not ignore the site");
    DebugSetCrashIgnoredHandler(nullptr);
    unsetenv("RTS_ASSERT_POLICY"); rts::ResetAssertPolicyForTests();
#endif
#endif
#endif
    DebugSetCrashHandler(nullptr);
    return 0;
}
