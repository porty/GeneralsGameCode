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
