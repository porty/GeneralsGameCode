# Native allocator current supported matrix

Tests/Memory links actual GameMemory.cpp and native recursive locks. The block
layout follows upstream's 8-byte design (#3609): `SINGLEBLOCK_USERDATA_OFFSET`
plus static_asserts that the offset and `WALLSIZE` are multiples of
`MEM_BOUND_ALIGNMENT`. Windows uses upstream's 8. Native builds use
`alignof(std::max_align_t)` (16 on x86_64 and aarch64 Linux) because this
allocator replaces global operator new, which must honour
`__STDCPP_DEFAULT_NEW_ALIGNMENT__`. Native `WALLCOUNT` scales so the walls stay
one alignment unit. Over-aligned allocation is unsupported.

The pooled allocation path does no checked arithmetic. A negative DMA size misses
every subpool (unsigned compare) and, with oversized sizes, is rejected by the
raw-block path. Blob size multiplication stays checked because it runs only when
a blob is created. Global operator new keeps one size_t-to-Int narrowing check,
which LP64 needs.

check_allocator includes nine runtime tests, verified in Release and Release with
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
- debug_w3d: RTS_DEBUG build with global overrides; covers the debug-only DMA
  pointer-alignment check and the W3D pool size asserts with unaligned sizes.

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

Native global new/delete and STL entrypoints serialize through a constant-initialized
process-lifetime pthread gate, including bootstrap, rollback, flags and shutdown.
Concurrent first use publishes once; an exception unlocks the gate and allows retry.
Configuration callbacks may access the factory for registration but must not call
global allocation or explicit initialization before bootstrap completes: recursive
entry aborts with an allocation-free diagnostic. After readiness, nested entry is
allowed. Direct external reads of global pointers require application synchronization.
Shutdown requires application quiescence and no outstanding allocations when it
actually destroys the allocator; the gate alone cannot make stale pointers safe.
Pool/DMA locks must outlive all deletes. Concurrent direct pool operations and
debug/statistics operations outside global entrypoints are not covered by this gate. Cross-translation-unit lock lifetime remains an application
responsibility. C malloc/calloc/free overrides and recursion, Windows runtime/VC6,
native stack capture, and engine headless startup remain unvalidated. Tests use
configuration callbacks, no fake stateful engine services. The global test retains
its process-lifetime allocator; owning tests validate reclamation. This matrix is
allocator coverage, not evidence of engine headless readiness.

concurrent_bootstrap races eight allocation-free pthread workers through production
global new/delete and STL entrypoints (1000 iterations each), with Release-active
checks and a 30-second timeout. The first configuration callback deterministically throws once; workers retry,
and checks require exactly two attempts and one failure. A forked recursive
callback child must emit the bootstrap diagnostic and die with SIGABRT, with a
five-second alarm and the enclosing CTest timeout preventing hangs.

Validation: all eight tests passed in Release and Release ASan+UBSan using the
commands above. TSan concurrent_bootstrap was built with CMAKE_CXX_FLAGS and
CMAKE_EXE_LINKER_FLAGS set to -fsanitize=thread.
The final TSan concurrent_bootstrap run passed, including failure/retry and the
recursive callback child. Global-entrypoint serialization also protects their
link-test counters and shared allocator statistics; this does not extend to
independent factories or direct debug/report calls made concurrently outside it.
The Windows/VC6 branch retains its existing behavior and has not been tested.
