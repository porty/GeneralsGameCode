# Native allocator current status

The standalone Tests/Memory target compiles real GameMemory.cpp with real recursive
mutexes. Native pool user offsets and strides use max_align_t alignment; Windows
retains its existing four-byte layout. Allocation counts remain divisible by four,
independently of byte alignment. Over-aligned allocations are unsupported.

Release and ASan+UBSan lifecycle checks pass for pool sizes 1..99 across multiple
blobs and reuse. DMA checks cover default size classes, raw blocks through 4097
bytes, zero initialization, free/reuse, null free, fundamental alignment, and
negative/INT_MAX rejection before allocation. Checks remain active under NDEBUG;
CTest has a 30-second timeout and sanitizer diagnostics terminate the process.
The harness retains requested pool counts through a configuration callback.

Reproduce:

```
cmake -S Tests/Memory -B /tmp/dma-release -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/dma-release --target check_allocator -j2
cmake -S Tests/Memory -B /tmp/dma-san -DCMAKE_BUILD_TYPE=Release -DALLOCATOR_SANITIZERS=ON
cmake --build /tmp/dma-san --target check_allocator -j2
```

Global overrides are explicitly excluded with GAMEMEMORY_NO_GLOBAL_OVERRIDES.
Global entry points now check size_t narrowing before initialization, including
calloc product overflow. Blob initialization failure destroys and system-frees the
constructed blob. Repeated real overflow growth tests exercise this cleanup and
pool recovery with leak detection enabled. Boundary helpers are tested; global
overrides and STL startup paths are not runtime exercised by this harness.
Remaining gates include
debug guard placement with aligned padding, checkpoint/debug combinations, Windows
runtime/VC6, startup recursion and engine headless startup remain gates. Debug
layouts are not validated by this target and must not be enabled based on these
results. Existing engine native tests and CI integration still need validation.
This is partial allocator progress, not headless readiness or allocator completion.

Historical prerequisites established native malloc size accounting, recursive
pthread synchronization, checked signed arithmetic and production-source linking.
Earlier compile failures and four-byte native pool descriptions are superseded.

## Global entrypoint gate

`global_lifecycle` now links production global new/new[] and STLSpecialAlloc
without GAMEMEMORY_NO_GLOBAL_OVERRIDES. It runs through check_allocator (and
therefore the existing CI jobs), with a 30-second subprocess timeout and fatal
sanitizer diagnostics. Release checks are independent of assert/NDEBUG.
It checks oversized scalar, array, filename/line scalar and array, and STL
requests before bootstrap; pre-main allocation; explicit init preserving the
same DMA; normal scalar/array and STL allocation/deallocation; shutdown retaining
the pre-main DMA; and a static destructor deleting its allocation after main.
The application callbacks select default DMA configuration, register no extra
pools, and retain pool counts. No engine lifecycle substitutes are linked.

Runtime contract for this gate: startup is single threaded, callbacks before DMA
publication must not allocate through global new, and real pool/DMA critical
sections must already be constructed and must outlive every delete. The test
orders locks before its allocating global object in one translation unit.
Pre-main bootstrap uses placement construction and native malloc internally;
no global C malloc/calloc/free overrides are enabled. Native malloc override
recursion remains unresolved; calloc override runtime support is not claimed.

Audit: first-use pointer publication is unsynchronized, so concurrent first-use
is not supported by this gate. A callback allocating before DMA publication can
reenter incomplete startup. This change adds coverage, not a concurrency fix.
Pre-main initialization deliberately retains the allocator for process lifetime,
including after explicit init/shutdown, so global owners never reference a freed
allocator. The OS reclaims that retained storage. Applications with main-only
initialization must still ensure all global owners are gone before shutdown;
that alternative destruction path is not validated here. Cross-translation-unit
lock destruction ordering remains the application's responsibility.
Debug-layout/checkpoint combinations, injected DMA initialization failure recovery,
Windows runtime and VC6 remain unvalidated. Filename/line entrypoint checks in
this Release harness do not validate MEMORYPOOL_DEBUG layout. The eleven existing
foundation tests and existing pool lifecycle source are unchanged.

## Initialization failure recovery gate

`failure_recovery` is now a check_allocator dependency (including CI). Its
always-active checks fail each of the 23 system allocations in default bootstrap:
factory, DMA, and each of seven pool objects, blob objects, and blob backing
allocations. Each failure clears the globals, retries initialization, allocates
and frees, and shuts down. It also exercises actual pool-count callback rejection
and a throwing pool-registration callback. Release and ASan+UBSan pass with leak
detection explicitly enabled for this owning lifecycle. `global_lifecycle` also
fails all 23 bootstrap allocations through real global new before successful
pre-main retry, and retains its final-delete coverage. Instrumentation is a
nonallocating countdown at sysAllocateDoNotZero, compiled only with
GAMEMEMORY_FAILURE_TEST; C malloc overrides remain disabled.

Failed pool/DMA construction now releases partial storage; DMA rollback removes
only pools created by that attempt. Factory destruction disposes of DMAs before
remaining pools. Fresh bootstrap rolls back its factory and globals if any init
step throws. An already live pre-main manager is still preserved by explicit
init/shutdown. Callbacks must not retain allocations from a failed fresh startup.
Publication remains temporary during pool-registration callbacks, which require
the globals. This is single-threaded, nonrecursive startup recovery; concurrent
or recursively allocating callbacks remain unsupported. Debug layouts, Windows
runtime/VC6, cross-translation-unit lock lifetime, and C malloc override recursion
remain unvalidated; no optional engine debug dependencies were added.

## Partial debug wall audit

Trailing walls follow the logical byte count, so they can be unaligned even
when the user pointer has max_align_t alignment. Wall initialization and checking
now copy Int words with memcpy, preserving the existing bytes and immediate
under/overrun boundaries without misaligned typed accesses. Header recovery and
user offsets are unchanged. Release and ASan/UBSan check_allocator pass after
this change, but those configurations do not execute debug guards.

The native debug validation gate is still incomplete: no debug/checkpoint or
MPSB_DLINK runtime matrix is supported by the standalone harness yet. Stacktrace,
checkpoint retention, filler and cookie validation, fatal guard subprocess tests,
and optional engine service isolation remain outstanding. No claim of native
stack capture support or debug-without-stacktrace runtime validation is made.
Bootstrap concurrency, recursive callbacks, C malloc overrides, Windows runtime
and VC6 limitations described above remain unchanged.

## Guard runtime gate

`Tests/Memory` now registers `guard_runtime` in `check_allocator`, linking actual
GameMemory.cpp and Lib/Debug.cpp (native logger and aborting assertions).
MEMORYPOOL_DEBUG and MEMORYPOOL_BOUNDINGWALL are enabled; stacktrace and
checkpointing are explicitly disabled, with no RTS_DEBUG requirement. C++20 and
the normal native BasePrecomp forced headers support the existing debug library.
GlobalData is included only for stack capture; disabled performance timers no
longer import GameCommon. Debug filler selection uses an allocator-local,
thread-local random generator rather than client random services.

The test checks aligned pool allocations for odd requested sizes and DMA
allocations of odd byte counts with valid writes and frees. Two forked children
corrupt actual leading/trailing pool walls; the parent requires the corresponding
native diagnostic and SIGABRT. Pool corruption uses the rounded allocation size.
Assertions are explicitly enabled even in Release and checked at compile time.

Verified with CMake Release in /tmp/guard-build and Release with
ALLOCATOR_SANITIZERS=ON in /tmp/guard-san, using cmake --build <directory>
--target check_allocator -j2. All four registered tests pass in each build;
the sanitizer build uses ASan+UBSan with no sanitizer recovery. Checkpoint,
MPSB_DLINK and stack capture variants remain separate, unvalidated work.
