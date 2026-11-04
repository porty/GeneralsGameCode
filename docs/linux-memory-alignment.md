# Native allocator current supported matrix

Tests/Memory links actual GameMemory.cpp and native recursive locks. Native user
pointers and strides support max_align_t; Windows retains its four-byte layout.
Over-aligned allocation is unsupported.

check_allocator includes seven runtime tests, verified in Release and Release with
ALLOCATOR_SANITIZERS=ON (ASan+UBSan, no recovery), built with at most two jobs:

- pool_lifecycle: sizes 1..99, blob growth, reuse, DMA size classes and raw blocks,
  overflow rejection and failed blob cleanup.
- global_lifecycle: production new/new[], filename/line and STL entrypoints,
  oversized rejection, pre-main bootstrap, retry, explicit init/shutdown and
  final static destruction. Its allocator intentionally survives for process life.
- failure_recovery: all 23 bootstrap system allocation failures, callback rejection
  and exceptions, rollback and successful retry with leak detection.
- guard_runtime: debug walls, doubly linked raw list, checkpointing disabled.
- guard_singly: debug walls, singly linked raw list, checkpointing disabled.
- checkpoint_runtime: debug walls, doubly linked raw list, checkpointing enabled.
- checkpoint_singly: debug walls, singly linked raw list, checkpointing enabled.

The four guard variants link native Lib/Debug.cpp, enable crashing assertions in
Release, and explicitly disable stack capture. Checkpoint targets explicitly set
DISABLE_MEMORYPOOL_CHECKPOINTING=0 and reject compilation without the resulting
feature. All checks remain active under NDEBUG; tests have 30-second timeouts.
Guard variants enable leak detection and fatal sanitizer diagnostics.

Guard variants check odd pool sizes through 99, thirteen simultaneous allocations
forcing blob growth, two reuse passes, odd DMA sizes and seven simultaneous raw
blocks above 4096 bytes removed in non-list order. Both real wall corruption
children must print the appropriate native underrun/overrun diagnostic and die
with SIGABRT in every variant.

Checkpoint tests create checkpoints 1 and 2, allocate and free across them, and
inspect real checkpoint reports: live raw allocations appear as potential leaks;
freed allocations remain in transient reports; resetting checkpoints removes
retained reports while remaining raw allocations can still be freed. Factory
reset restores checkpoint zero. Pool/DMA destruction and reset reclaim owned
metadata under LeakSanitizer. Free now tolerates absent checkpoint metadata after
a reset, as the public reset API deliberately clears live block metadata.
Aligned offsets and reverse recovery already agree in these header variants;
no additional padding correction was needed.

Reproduce:

```
cmake -S Tests/Memory -B /tmp/allocator-release -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/allocator-release --target check_allocator -j2
cmake -S Tests/Memory -B /tmp/allocator-san -DCMAKE_BUILD_TYPE=Release -DALLOCATOR_SANITIZERS=ON
cmake --build /tmp/allocator-san --target check_allocator -j2
```

Startup remains single threaded: first-use publication is unsynchronized,
recursively allocating registration callbacks are unsupported, and locks must
outlive all deletes. Cross-translation-unit lock lifetime remains an application
responsibility. C malloc/calloc/free overrides and recursion, Windows runtime/VC6,
native stack capture, and engine headless startup remain unvalidated. Tests use
configuration callbacks, no fake stateful engine services. The global test retains
its process-lifetime allocator; owning tests validate reclamation. This matrix is
allocator coverage, not evidence of engine headless readiness.
