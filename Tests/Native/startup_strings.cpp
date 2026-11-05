#include "Utility/compat.h"
#include "Precompiled/BasePrecomp.h"
#include "Common/NameKeyGenerator.h"
#include "Common/UnicodeString.h"
#include "Common/CriticalSection.h"
#include <cstdlib>
#define CHECK(x) do { if (!(x)) std::abort(); } while (0)
SubsystemInterfaceList *TheSubsystemList = nullptr;
CriticalSection poolLock, dmaLock, asciiLock, unicodeLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
CriticalSection *TheAsciiStringCriticalSection = &asciiLock;
CriticalSection *TheUnicodeStringCriticalSection = &unicodeLock;
// initMemoryManager's debug hook. The engine's (Debug.cpp) also parses the
// command line into GlobalData, whose memory pools this minimal pool table does
// not have; this test checks strings and name keys only.
#ifdef ALLOW_DEBUG_UTILS
DEBUG_EXTERN_C void GameDebugInit(int flags)
{
 if (DebugGetFlags() == 0) DebugInit(flags);
}
#endif
#ifndef DISABLE_GAMEMEMORY // RTS_BUILD_OPTION_ASAN builds use the null allocator
void userMemoryAdjustPoolSize(const char *, Int&, Int&) {}
void userMemoryManagerGetDmaParms(Int *count, const PoolInitRec **params)
{ *count = 0; *params = nullptr; }
void userMemoryManagerInitPools() { TheMemoryPoolFactory->createMemoryPool("NameKeyBucketPool", sizeof(Bucket), 64, 64); }
#endif
int main() {
 initMemoryManager();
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
 shutdownMemoryManager();
}
