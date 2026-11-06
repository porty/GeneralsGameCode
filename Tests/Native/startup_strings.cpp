#include "Utility/compat.h"
#include "Headless/headless_startup.h"
#include "Precompiled/BasePrecomp.h"
#include "Common/NameKeyGenerator.h"
#include "Common/UnicodeString.h"
#include "Common/CriticalSection.h"
#include <cstdlib>
#define CHECK(x) do { if (!(x)) std::abort(); } while (0)
// The engine's WinMain memory setup: critical sections, then initMemoryManager
// with the production pool tables and GameDebugInit (headless::Startup).
int main() {
 headless::Startup startup;
 startup.initMemory();
 {
 NameKeyGenerator names;
 TheNameKeyGenerator = &names;
 names.init();
 auto first = names.nameToKey("Alpha");
 CHECK(first == names.nameToKey("Alpha"));
 CHECK(first != names.nameToKey("alpha"));
 auto lower = names.nameToLowercaseKey("BRAVO");
 CHECK(lower == names.nameToLowercaseKey("Bravo"));
 CHECK(lower == names.nameToKey("bravo"));
 CHECK(names.keyToName(first).compare("Alpha") == 0);
 // "ab" and "bA" have identical polynomial hashes (33 * first + second).
 auto collision = names.nameToKey("ab");
 CHECK(collision != names.nameToKey("bA"));
 CHECK(collision == names.nameToKey("ab"));
 CHECK(names.keyToName(collision).compare("ab") == 0);
 AsciiString a("copy"); AsciiString b(a); b.concat(" changed");
 CHECK(a.compare("copy") == 0 && b.compare("copy changed") == 0);
 UnicodeString u; u.translate(a); UnicodeString v(u); v.concat(u);
 CHECK(u.getLength() == 4 && v.getLength() == 8);
 TheNameKeyGenerator = nullptr;
 }
 startup.shutdownFileSystems(); // GlobalData, which GameDebugInit created
 startup.shutdownMemory();
}
