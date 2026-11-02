# GameMemory arithmetic prerequisite

This bounded step does not complete the amd64 alignment gate. Production
round-up, raw-block overhead addition and blob product now reject signed Int
overflow with ERROR_OUT_OF_MEMORY before arithmetic. Valid Win32 layout remains
unchanged. The test includes the same production arithmetic header; it is not
an allocator lifecycle test and is deliberately not registered as one.

Validation: direct header boundary test with ASan/UBSan and without sanitizers;
MinGW i686 compilation of that test; existing nine native tests passed in both
provided ON and OFF build directories. Full changed GameMemory.cpp compilation,
Windows runtime and VC6 remain unvalidated.

The actual pool contract remains four-byte rounding, insufficient for native
fundamental alignment. No over-aligned allocation contract has been established.
Do not execute the headless engine with this allocator on amd64 yet.

Remaining work requires extracting real GameMemory.cpp from PreRTS dependencies,
replacing its Windows GlobalAlloc/GlobalSize/GlobalFree platform boundary with
real native allocation and size accounting, and linking real critical sections.
Debug paths additionally depend on GlobalData, stack capture and client random
services. No success-returning substitutes were introduced.

Layout work must coordinate aligned header/user offsets, reverse recovery,
guard wall positioning and every blob stride across debug/checkpoint variants.
Allocation counts must not become tied to the new byte alignment. Tests must
exercise multiple blobs, reuse, max_align_t construction, ownership, and failures.
DMA/global new size_t-to-Int narrowing, calloc multiplication, statistics overflow,
exception cleanup after blob initialization failure, and startup recursion/locking
remain to audit. Header arithmetic tests do not establish any of those properties.

Follow-up extraction (incomplete): GameMemory.cpp now selects the minimal
Precompiled/precompiled.h and Precompiled/BaseTypes.h on non-Windows, with
standard C allocation headers. GameMemory.h selects <new> there. GlobalData
and PerfTimer are direct dependencies only when MEMORYPOOL_DEBUG is enabled.
The native OS boundary uses malloc/free with a max_align_t-aligned prefix
recording requested bytes for system statistics. Windows retains GlobalAlloc,
GlobalSize and GlobalFree. This does not fix the pool header offset or stride.

Reproducible compile probe (GCC, C++17, release/no RTS_DEBUG):

```
g++ -std=c++17 -fsyntax-only \
 -I Dependencies/Precompiled -I Dependencies/Utility \
 -I Core/GameEngine/Include -I Generals/Code/GameEngine/Include \
 -I Core/Libraries/Source/Lib/Include \
 -I Core/Libraries/Source/WWVegas \
 Core/GameEngine/Source/Common/System/GameMemory.cpp
```

This fails: GameMemory.h:858 and following declarations require __cdecl;
CriticalSection.h:39 requires CRITICAL_SECTION and its four Windows lifecycle
functions. Its PerfTimer/GameCommon transitive includes also require PI and
unqualified min/max in RealRange.h. No link was reached. No stateful services
were stubbed. Native synchronization still needs extraction or a real platform
implementation. No supported native allocator configuration or lifecycle test
has been established. Debug walls, checkpointing, global new, startup and
size_t narrowing remain unvalidated. Over-aligned types are unsupported.

The existing build/linux-amd64-check directory reports "No tests were found"
with ctest; this follow-up does not claim the nine tests passed. No build
processes were launched or left running by this probe.

Synchronization prerequisite update: both engine CriticalSection headers now provide
recursive pthread mutexes on native builds, and avoid PerfTimer dependencies unless
PERF_TIMERS is enabled. The GameMemory compile probe still fails on __cdecl;
allocator lifecycle and alignment remain unvalidated. Windows source probing with
MinGW is blocked by the unavailable ATL header atlbase.h.

Native pool layout follow-up: production GameMemory.cpp now compiles and links
with a direct Utility/compat.h include. Native header/user offsets and complete
strides round to alignof(std::max_align_t); Windows retains four-byte rounding.
Allocation-count divisibility stays four independently of byte alignment.
Tests/Memory is a standalone CMake boundary; its check_allocator target builds
production GameMemory.cpp with UBSan and real engine recursive critical sections.
The release pool lifecycle test passed for sizes 1..99, twenty simultaneous blocks
(across growth blobs), two reuse passes, free/header recovery and placement
construction of max_align_t when the block is large enough.
Global operator overrides are explicitly excluded from this harness; unrelated
services are discarded by linker section collection. DMA, overflow lifecycle,
debug walls/checkpoint layouts and Windows runtime remain unvalidated. This is
partial progress, not completion of the native allocator gate. Over-aligned types
remain outside the supported fundamental-alignment contract.
Reproduce: cmake -S Tests/Memory -B /tmp/generals-allocator-test, then
cmake --build /tmp/generals-allocator-test --target check_allocator -j2.
