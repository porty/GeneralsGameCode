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
