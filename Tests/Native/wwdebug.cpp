#include "WWDebug/wwdebug.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

static std::string assertion;
static void onAssert(const char *message) { assertion = message; }

int main()
{
    char message[256] = {};
    Convert_System_Error_To_String(ENOENT, message, sizeof(message));
    check(std::strcmp(message, std::strerror(ENOENT)) == 0, "system error text incorrect");
    char bounded[3] = {'x', 'y', 'z'};
    Convert_System_Error_To_String(ENOENT, bounded, 2);
    check(bounded[1] == '\0' && bounded[2] == 'z', "system error output exceeded buffer");
    Convert_System_Error_To_String(ENOENT, bounded, 0);
    Convert_System_Error_To_String(ENOENT, nullptr, 0);
    errno = EACCES;
    check(Get_Last_System_Error() == EACCES, "last error did not preserve errno");
#ifdef WWDEBUG
    WWDebug_Install_Assert_Handler(onAssert);
    WWDebug_Assert_Fail("sample assertion", "native-test", 42);
    check(assertion.find("sample assertion") != std::string::npos, "assert callback missing");
    WWDebug_Install_Assert_Handler(nullptr);
    const pid_t child = fork();
    check(child >= 0, "fork failed");
    if (child == 0) {
        WWDebug_Assert_Fail("expected abort", "native-test", 1);
        _exit(0);
    }
    int status = 0;
    check(waitpid(child, &status, 0) == child && WIFSIGNALED(status) &&
        WTERMSIG(status) == SIGABRT, "unhandled assertion did not abort");
#endif
    return 0;
}
