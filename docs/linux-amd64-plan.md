# Native Linux amd64 implementation plan

## Scope and baseline

This is private fork-only work; no upstream submission or approval is planned. Target a native Linux x86-64 ELF build of Zero Hour, first a bounded headless simulation and later a playable client. Preserve existing Windows builds. Original Generals and Windows editor/MFC tools are later scope. Linux platform portability and 64-bit data-model correctness are separate workstreams: neither successful compilation nor passing utility tests establishes game or multiplayer compatibility.

The implementation baseline is fork commit `6f262965149f8589e968da0f1951510d8cb143d1`. Initial port changes are `946bd7c54`, `3ee81120f`, and `a7f50b1ce`. [Build instructions and observed status](linux-amd64.md) describe the five current native tests and their limits. This document is the proposed remaining plan, not a record of completed runtime support.

## Design constraints

- Select native sources and dependencies explicitly in CMake. Keep Windows implementations available; do not emulate Windows APIs with success-returning stubs.
- Establish small library and runtime boundaries before broad source changes. Preserve useful existing platform abstractions and test their actual behavior.
- Keep file, replay, save and network formats independent of host pointer size, `long`, `wchar_t`, alignment and structure padding. Use fixed-width values at external boundaries and native sizes internally where appropriate.
- Make unsupported features explicit. A headless backend may omit presentation and sound, but must preserve any state or callbacks needed by simulation.
- Keep changes in tested, reviewable commits. No PR or external review comments are submitted autonomously, per `AI_POLICY.md`.

## 1. Finish native services and ABI foundations

Prioritize static-initialization ordering and platform consistency before expanding engine work. Audit thread globals and static event lifetime, including construction and shutdown ordering. Add automated CI for the separable native tests before the next broad engine work.

Already implemented: experimental preset/check script, native logging and high-level profiling, core integer aliases, Linux thread identity/sleep, recursive WWLib mutexes and limited platform source/link separation. Five tests cover ABI helpers, logging/profiling, common debug callbacks, WWDebug and synchronization. Windows function instrumentation and exception-context decoding are not ported.

Remaining work:

1. Implement `WWLib/thread.cpp` lifecycle, joining, cooperative stop and thread identity. Audit callers before choosing timeout behavior: Windows forced thread termination cannot safely be translated into arbitrary pthread cancellation. Define ownership and shutdown contracts, then test repeated start/stop, early completion, timeout and destruction. Mutexes are currently process-local on Unix; audit whether any named/inter-process use is required. Assess monotonic timeout support rather than silently relying on wall-clock stability.
2. Audit `Core/Libraries/Source/WWVegas/WWLib/crc.cpp` bulk reads and `sizeof(long)` handling, alongside LP64 assumptions beyond the fixed aliases in `WWLib/bittype.h`: pointer casts, handles, varargs, bit operations, packed records and inline assembly. Fix demonstrated issues with focused tests and compile-time width assertions.
3. Correct or adapt pinned LZHL's `INT32`/`UINT32` defaults (`long` on LP64). Validate compression and decompression against Windows-produced fixtures and boundary-sized streams, not only native round trips. Audit other codecs before claiming asset compatibility.
4. Separate Unicode in-memory representation from serialized encoding. `Dependencies/Precompiled/Precompiled/unichar.h` uses native `wchar_t`, while `Xfer.cpp` and `XferCRC.cpp` use wide-character sizes. Specify legacy UTF-16 byte order/length semantics from existing data, implement explicit conversions at boundaries, and test saves/CRC fixtures including non-ASCII and surrogate pairs. Do not apply `-fshort-wchar` globally across native libraries.
5. Before any headless execution, audit and correct `GameMemory.cpp` pool alignment, block stride, allocation arithmetic and ownership for 64-bit objects. Four-byte pool alignment is insufficient for some native types. Preserve serialized layouts separately from allocator layout. Test representative object alignment and allocator lifecycle under sanitizers.

Acceptance: affected production libraries link into native tests; meaningful positive/error-path tests pass with debug/profile enabled and disabled; ASan/UBSan report no tested-path violations (existing process-lifetime leak exclusions remain documented). Cross-compile changed Windows paths and retain Windows runtime and VC6 validation as outstanding gates until actually run. Explicitly follow up on modern Windows x64 widths and formatting while preserving Win32/VC6 behavior.

## 2. Establish a real headless engine boundary

- First produce an artifact inventorying GameLogic-to-GameClient symbols and their required simulation contracts.
- Introduce a separate native `main` through `GeneralsMD/Code/Main/CMakeLists.txt`. Extract reusable initialization/shutdown from `WinMain.cpp`: memory system, command line, configuration, version, assets and subsystem ownership.
- Split the necessary simulation sources/dependencies in `GeneralsMD/Code/GameEngine/CMakeLists.txt`. Its current WWVegas dependency pulls in renderer and downloader code. Trace actual symbols and calls before excluding targets.
- Separate Windows includes in `Core/GameEngine/Include/Precompiled/PreRTS.h` and platform sources in `Core/GameEngineDevice/CMakeLists.txt`. Exclude browser/ATL, WWDownload and MiniDumper at callers as well as build targets where they are not part of the offline headless feature set.
- Inspect existing `-headless` branches and client dependencies. `CommandLine.cpp` still touches DX8 state, and simulation needs parts of `GameClient`; simply omitting the client is not viable. Define explicit headless implementations only for services whose simulation contract is understood.
- Reuse and validate `StdLocalFileSystem.cpp` with real BIG archives, loose files and mixed-case paths. Define read-only asset roots and writable user-data roots; handle absent or invalid assets with useful errors. Do not redistribute proprietary game assets in tests.
- Implement native timing, process and filesystem services actually required by the selected path. Initially exclude online browser/download functionality explicitly.

Investigate an asset-free initialization test only if the actual initialization path permits it; determine its real input needs before choosing fixtures. Arbitrary synthetic INI or map data is not assumed sufficient. Deliver frame/state CRC diagnostics with the headless milestone to locate divergence.

Acceptance, in order: (a) native executable links without Windows renderer/service libraries; (b) initializes and shuts down using real supplied assets; (c) runs a bounded actual simulation update; (d) runs a repeatable map/skirmish or supported replay workload and reports a reproducible result. A stub entry point, successful compiler probe or utility-only executable does not meet this milestone. Replay version/compatibility constraints must be stated.

## 3. Complete rendering, input and text

`WW3D2/Renderer.h` is an incomplete boundary; many users still call `DX8Wrapper` directly. Inventory resource and draw APIs, then prototype representative terrain, model and UI draws before choosing the native graphics/windowing backend. Backend choice remains open.

Cover textures/locks, vertex/index buffers, fixed-function materials, shaders, render targets, capabilities, reset and screenshots. Validate terrain, water, shadows, particles, fog/shroud and UI. Replace GDI glyph rasterization in `render2dsentence.cpp` with native font handling, preserving metrics and text behavior. Add real window/events, keyboard/mouse, focus, capture, cursor, fullscreen and text input where used.

Acceptance: reach menus and play a representative skirmish with rendering/input correctness checks; document unsupported features and measured performance. Maintain the Windows renderer path and compare representative scenes.

## 4. Audio, video and playable coverage

Miles and Bink loaders only implement loading for 32-bit Windows. Implement native audio sample/streaming/spatial/loop/completion contracts. Evaluate existing FFmpeg video integration with actual assets and audio synchronization; enabling its option is not a runtime validation. Headless audio omission must remain explicit and simulation-safe.

Exercise save/load, maps/mod assets, campaigns, locales, installation discovery and user settings. Package runtime dependencies and document asset provisioning.

Acceptance: representative end-to-end gameplay, save/load and media tests pass; failures and feature omissions are documented. Add Linux CI for separable tests early, then asset-dependent integration tests where assets can legitimately be provisioned.

## 5. Networking and deterministic compatibility

Port Winsock usage in `udp.cpp`, `Transport.cpp` and `IPEnumeration.cpp` with real socket lifetimes, nonblocking/error semantics and interface discovery. Validate GameSpy integration separately from successful dependency compilation.

Proposed first compatibility target is matching native builds; this remains a release decision, not an existing promise. Test repeated seeded simulations, same-build LAN peers, saves and supported replays. Then use the headless frame/state CRC diagnostics to compare native and Windows builds. Investigate x87/SSE, compiler optimization, floating-point state and ordering differences using the earliest divergence.

Retail compatibility is a separate gate: `cmake/config-retail.cmake` warns that GCC is not retail CRC-compatible, and `TESTING.md` requires optimized VC6 replay checks. GameMath and disabled FP contraction do not prove equivalence. Do not advertise retail replay/network compatibility without evidence.

Acceptance: explicit matrix of supported peer/build/replay combinations with reproducible tests. Only then consider original Generals and distribution/release support.

## Review questions and unresolved decisions

- Does the current foundation preserve Windows behavior and ABI, including static initialization, logging failures and synchronization semantics?
- Are tests exercising production targets and meaningful error paths, and are sanitizer exclusions appropriately narrow?
- Which real simulation slice establishes the headless boundary with the fewest unsupported dependencies?
- Are Unicode serialization, compression, pool alignment and determinism gates early enough to prevent a compiling but incorrect port?
- Which native graphics/audio dependencies should be chosen after prototypes, and which compatibility combinations should be release requirements?

No reliable calendar estimate is assigned before the headless and renderer prototypes. Full game execution, Windows runtime regression, VC6 regression and multiplayer compatibility remain unverified.

Allocator prerequisite progress: checked pool size arithmetic is implemented;
[remaining layout and isolation blockers](linux-memory-alignment.md) still block
step 1.5 and headless execution. Native allocator lifecycle coverage now exists; see linux-memory-alignment.md for tested paths and remaining integration limits.
