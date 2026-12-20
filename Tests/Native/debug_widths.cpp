#include "rtsdebug/debug.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unistd.h>

const char *DebugGetDefaultCommands() { return ""; }

int main()
{
    char directory[] = "/tmp/fable-widths-XXXXXX";
    if (!mkdtemp(directory) || chdir(directory)) return 1;
    Debug::Initialize();
    Debug::Command("debug.io flat add widths.log");
    Debug::Command("debug.add l + *");
    Debug::SkipNext();
    (Debug::LogBegin("widths") << Debug::HResult(-1L) << " "
        << Debug::HResult(-2147467259L) << " " << Debug::HResult(0L) << "\n").LogDone();
    Debug::Command("debug.io flat remove");
    std::ifstream file("widths.log");
    std::ostringstream output;
    output << file.rdbuf();
    const bool ok = output.str().find("HResult:0xffffffff HResult:0x80004005 HResult:0x0") != std::string::npos;
    if (!ok) std::fprintf(stderr, "Unexpected output: %s\n", output.str().c_str());
    return ok ? 0 : 1;
}
