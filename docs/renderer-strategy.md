# Renderer strategy (native Linux and macOS)

Status: study only (batch 12). The chosen option, (d), is designed in
[renderer-backend-design.md](renderer-backend-design.md) (batch 28): the
backend seam is the set of Direct3D 8 device calls the engine makes (52
device methods, 11 `IDirect3D8` methods, the resources' lock and describe
methods; counted by receiver in batch 29), not the `DX8Wrapper` API; the interface (`rb::Device`) and an
offscreen software reference backend exist behind `RTS_BUILD_RENDER_BACKEND`,
and the first real backend recommended there is OpenGL 3.3 core. That
document's section 1 re-measures the numbers below with comments removed
and Zero Hour's WW3D2 directory included. Nothing else here is implemented. Numbers were
measured on this tree with grep over `Core/Libraries/Source/WWVegas/WW3D2`
(the renderer library, `z_ww3d2`) and the W3D device
(`Core/GameEngineDevice` and `GeneralsMD/Code/GameEngineDevice`); they count
source occurrences, not runtime calls. External project facts (DXVK, MoltenVK,
SDL, OpenAL, miniaudio) are from general knowledge and were not re-verified
here; they are marked where they decide something.

## Where the port stands

- The whole Zero Hour engine library (`z_gameengine`, 604 units) compiles and
  links natively; `native_headless_engine` runs `GameEngine::init`, loads a
  synthetic map and spawns objects over a headless device layer
  (`Tests/Native/Headless/device/`): a null display, terrain visual,
  in-game UI, null draw modules under the W3D names, the dummy audio manager.
- Nothing native draws, plays sound or reads input. The renderer library does
  not compile natively: 109 of its 110 units stop at `<d3d8.h>`
  ([compile coverage](native-compile-coverage.md)); the W3D device is not in
  the measured set at all.

## The Direct3D 8 surface

| Measure | Value |
| --- | ---: |
| WW3D2 | 75 .cpp, 89 .h, 73,365 lines |
| W3D device | Core 71 .cpp + Zero Hour 22 .cpp, about 84,600 lines (Generals has its own 23,400) |
| Win32 device (window, input, OS display) | 2,479 lines |
| Miles audio device / WWAudio (Miles) | 3,775 / 12,080 lines |
| Video device (Bink, FFmpeg) | 1,763 lines |
| `DX8Wrapper::` call sites (WW3D2 + W3D device) | about 2,100, 190 distinct methods |
| Most used | `Set_DX8_Texture_Stage_State` 701, `Set_DX8_Render_State` 223, `_Get_D3D_Device8` 220, `Set_Texture` 117, `Set_Shader` 76, `Set_Material` 61, `Apply_Render_State_Changes` 61, `Draw_Triangles` 53, `Set_Transform` 52, `Set_Vertex_Buffer` 48, `Set_Index_Buffer` 46, `Get_Current_Caps` 46 |
| Raw `IDirect3DDevice8` calls (around the wrapper) | `SetRenderState` 126, `SetTextureStageState` 89, `SetTexture` 67, `SetVertexShader` 22, `SetPixelShader` 21, `DrawPrimitiveUP` 12, shader constants 23, `DrawIndexedPrimitive` 9, `TestCooperativeLevel` 8, `Present` 2, ... |
| Files bypassing the wrapper (`IDirect3D*`, `_Get_D3D_Device8`) | 30 (device: BaseHeightMap, HeightMap, TerrainTex, W3DDisplay, W3DMouse, W3DProjectedShadow, W3DScene, W3DShaderManager, W3DShroud, W3DSmudge, W3DSnow, W3DTreeBuffer, W3DVolumetricShadow, W3DWater, the frame capture) |
| Fixed-function state used | 76 `D3DRS_*` render states, 31 `D3DTSS_*` stage states, 26 `D3DTOP_*` combiners, 38 `D3DFMT_*` formats |
| Programmable | 16 shader assembly files (`.nvp`/`.nvv`: terrain, water waves, trees, motion blur), 6 create sites, `D3DXAssembleShader` at runtime |
| Resource locking | 142 `Lock`/`Unlock`/`LockRect`/`UnlockRect` sites |
| D3DX | math (`D3DXMatrix*`, `D3DXVECTOR4`: covered natively by `Utility/d3dx8math_compat.h` since batch 10), `D3DXFilterTexture` 6, `D3DXCreateTexture` 4, `D3DXAssembleShader` 4, `D3DXLoadSurfaceFromSurface` 3 |

Wrapping classes: `DX8Wrapper` (dx8wrapper.cpp/.h, 5,900 lines: device,
render state cache, transforms, lights, draw calls), `DX8Caps`,
`TextureClass`/`TextureBaseClass`/`SurfaceClass`/`TextureLoader`
(textures, 5,400 lines), `DX8VertexBufferClass`/`DX8IndexBufferClass`
(dynamic/sorting buffers), `ShaderClass` (fixed-function state presets),
`DX8MeshRenderer`/`DX8PolygonRenderer`/`SortingRenderer`, `Render2DClass`.
The W3D device then talks to the device directly for terrain, water,
shadows, shroud and the shader manager.

The renderer is a fixed-function Direct3D 8 renderer with a handful of
assembly shaders. Any non-D3D backend has to reproduce the fixed-function
texture stage combiner (26 operations over 2-4 stages), the render-state
semantics and the formats, either by translating D3D8 calls or by
generating shaders for the state combinations the game uses.

## Upstream state

Upstream (TheSuperHackers) has started a backend seam: `WW3D2/Renderer.h`
is a static `Renderer` class "so WW3D2 rendering can be re-targeted to other
backends", with `Backend/DX8Backend.cpp` as the only implementation
(commits #2613, #3453, #3417, #3418, August-October 2026). It covers about 20
entry points (init, device/resolution queries, gamma, begin/end scene, clear,
viewport, ambient, light environment); 61 call sites route through it. The
rest of the 190 `DX8Wrapper` methods and the 220 raw device accesses do not.
The unification work (dx8wrapper, dx8caps, buffers, sorting renderer moved
to Core) means one renderer serves both games. No upstream work on a non-D3D
backend, SDL, OpenAL or a native video path is in this tree; the FFmpeg video
device exists (optional vcpkg feature) but is Windows-built.

## Options

Effort is engineering time for one experienced developer to a first correct
frame of the game's shell and a skirmish map, not to parity; ranges are wide
on purpose.

### (a) Null renderer only: headless simulation, server, replay checking

What exists now, extended: no `z_ww3d2` natively, the headless device layer
in a supported location rather than the test tree, and determinism work.
- For: smallest; useful immediately for dedicated servers, replay
  verification (CRC against Windows) and CI; no graphics dependency.
- Against: no game on Linux/macOS for players.
- Effort: 2-4 weeks to move the headless device layer out of `Tests/`,
  load retail data (BIG archives, retail INI with the null draw modules),
  play back a retail replay and compare CRCs with the Windows build.

### (b) DXVK native (D3D8 on Vulkan)

DXVK translates D3D8/9/10/11 to Vulkan; D3D8 support (the former d8vk) is part
of DXVK (2.4 and later, implemented over its D3D9 layer). "dxvk-native" builds
it as native Linux libraries with SDL or GLFW window integration and its own
copy of the D3D headers. License zlib (GPL-compatible).
- For: keeps WW3D2 and the W3D device as they are (same code as Windows), so
  the fastest route to pixels on Linux; the fixed-function translation is
  DXVK's, mature from running the game under Wine/Proton.
- Against: Vulkan required; D3DX is not part of DXVK (texture filtering,
  creation, surface copies and shader assembly need own implementations or
  precompiled shader bytecode); every `HWND`/`HRESULT`/COM type in the
  renderer must build natively (the `Utility/*_compat.h` pattern); macOS needs
  MoltenVK and DXVK does not support MoltenVK upstream (needed features such as
  transform feedback and some formats are missing; community forks exist but
  are unverified here), so macOS may be blocked on this path; arm64 Linux is
  fine where a Vulkan driver exists. Debugging goes through a large external
  layer.
- Effort: Linux first frame 6-10 weeks (headers and compat for 109 units and
  the W3D device, D3DX replacements, shader bytecode, SDL3 window, DXVK
  build integration); macOS +4-8 weeks with an uncertain outcome.

### (c) A Direct3D 8 to OpenGL wrapper

A library implementing `IDirect3DDevice8` over OpenGL (as Wine's wined3d does
inside Wine; no maintained standalone D3D8-to-GL library suited to embedding
is known to this study).
- For: OpenGL 3.3/4.1 runs on Linux and macOS (deprecated on macOS but
  present, including Apple silicon); no Vulkan dependency.
- Against: writing and owning a D3D8 implementation: fixed-function
  emulation in GLSL for the 76 render states and 26 combiners, D3D8 shader
  assembly translation, resource locking semantics, device loss; Apple's GL is
  frozen at 4.1 and may be removed.
- Effort: 3-6 months to a usable wrapper, plus ongoing correctness work.

### (d) Renderer backend interface with a new backend

Extend upstream's `Renderer` seam over the whole `DX8Wrapper` API and the
device code that bypasses it, then add a backend: SDL3's GPU API (Vulkan,
Metal, D3D12; MIT/zlib), bgfx (BSD-2, GL/Vulkan/Metal/D3D), or direct
Vulkan plus Metal.
- For: the long-term answer: native Metal on macOS, no D3D emulation layer,
  modern features possible; the Windows build keeps the DX8 backend as the
  reference, so retail compatibility is never at risk.
- Against: largest; the interface must first absorb 190 wrapper methods and
  about 220 raw device uses in 30 files (terrain, water, shadows, shroud and
  the shader manager need rewrites); the fixed-function pipeline becomes a
  shader generator; the 16 assembly shaders are rewritten.
- Effort: interface completion 6-10 weeks (incremental, upstreamable), a
  backend to first frame 3-5 months, parity longer.

### (e) Others' work

No other backend work is in this repository's history. Community ports of
the game to Linux and macOS are known to exist outside this tree (reportedly
based on DXVK and MoltenVK); they were not inspected or verified for this
study and nothing here depends on them.

## Window, input, audio, video

| Area | Today | Replacement | Effort |
| --- | --- | --- | --- |
| Window, message loop, cursor, gamma | WinMain's window and WndProc, Win32Device (2,479 lines), W3DMouse | SDL3 (zlib): window, events, cursors, display modes, high DPI | 2-3 weeks |
| Keyboard and mouse input | DirectInput keyboard/mouse devices (Win32Device) | SDL3 keyboard/mouse events mapped to the engine's KeyDefs and MouseIO | 1-2 weeks (with the window) |
| Audio | MilesAudioManager (3,775 lines) over Miles; WWAudio (12,080 lines, Miles) | An `AudioManager` over OpenAL Soft (LGPL, 3D positional) or miniaudio (public domain/MIT-0), with MP3/WAV decoding (dr_mp3/minimp3); music and speech streams | 3-5 weeks |
| Video (intro, campaign movies) | Bink device; FFmpeg device exists (optional) | The existing FFmpeg video device natively (libavcodec decodes Bink 1), rendering through the renderer's texture upload | 1-2 weeks once a renderer exists |
| IME, web browser, minidumps | Windows only | none (already disabled natively) | - |

## Recommendation

Phase 0 (now, option a): finish the headless target. Move the headless device
layer from `Tests/Native` into a supported `GameEngineDevice/HeadlessDevice`
(or `NullDevice`), load retail data, and make a retail replay run natively
with the same CRCs as the Windows build. This is useful on its own (servers,
replay verification in CI) and exercises the whole simulation natively.

Phase 1 (platform layer, renderer-independent): SDL3 window and input, an
OpenAL Soft or miniaudio audio manager, the FFmpeg video device, each first
built and tested on Windows next to the existing devices (so the Windows
build stays the reference), then natively.

Phase 2 (first pixels, option b): DXVK native on Linux. Make `z_ww3d2` and the
W3D device compile natively against DXVK's D3D8 headers with a D3DX
replacement and precompiled shader bytecode; window through SDL3. In
parallel, keep extending upstream's `Renderer` seam (option d's first half),
which costs nothing at runtime on Windows.

Phase 3 (macOS and the long term, option d): decide between DXVK on
MoltenVK (if it proves workable) and a native backend behind the completed
`Renderer` interface (SDL3 GPU or Metal plus Vulkan).

First concrete milestone: `native-compile-coverage.md` reports `z_ww3d2`
109 of 110 failing at `<d3d8.h>`. Add an optional native configuration that
puts DXVK-native's D3D8 headers and a D3DX/COM compat header on the
renderer's include path and drive that count to 0 compiled-not-linked
failures, without running anything; then link `z_ww3d2` and the W3D device
against DXVK and show the shell's first frame on Linux. The compile count is
the progress measure, as it was for the engine.
