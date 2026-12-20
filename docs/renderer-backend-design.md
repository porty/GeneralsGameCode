# Renderer backend design (phase 3a)

Status: batch 28, 2026-11-18, with batch 29's, batch 30's, batch 31's and
batch 32's review fixes (the same day; `headless-milestone.md`, batches
29-32, list what changed and why), batch 33 (phase 3b stage 1: the native
D3D8 compatibility shim, section 9), batch 34 (the review fixes for
batch 33, section 9), batch 34b (the review fixes for batch 34, section
9), batch 35 (phase 3b stage 2: the renderer linked natively and the real
`DX8Wrapper` run over the shim, section 9), batch 35b (the review fixes
for batch 35, section 9), batch 36 (phase 3c: the OpenGL 3.3 core
backend, section 11, behind its own default-off option), batch 36b
(its review fixes and its merge after 35/35b, section 11), batch 36c (the
review fixes for 36b, section 11) and batch 37 (the engine's rendering path
on GL in an SDL3 window, section 12), written in parallel from the same
commit and merged one after the other, and batch 37b (the review fixes for
batch 37, section 12), batches 38-39b (the interactive native client,
section 13) and batch 41 (TrueType text behind the shim's GDI calls and
the native detail level, section 14). The
interface (`rb::Device`) and an offscreen software reference backend exist
as a library behind the default-off CMake option `RTS_BUILD_RENDER_BACKEND`;
with it, native builds also get the D3D8 shim over them, and the renderer
library (`z_ww3d2`, `g_ww3d2`) compiles and links against it and draws a
retail model through the real `DX8Wrapper` in a test; nothing in the game
or the Windows builds uses them yet. This document records how the engine reaches the renderer
today (measured on this tree), where the backend seam is and why, the
interface, what of Direct3D 8's fixed-function pipeline a backend has to
emulate, the recommended first real backend, the software backend and its
tests, and the first wiring step with its risks. What was verified and what
was not is listed at the end.

The decision recorded in [renderer-strategy.md](renderer-strategy.md) and the
handoff is option (d), a new backend interface. This study keeps that
decision but moves the seam: the evidence below shows that the
`DX8Wrapper` API is neither narrow nor complete, and that the layer below
which only GPU calls remain is the set of Direct3D 8 calls the engine makes:
52 device methods, 11 `IDirect3D8` methods and about a dozen resource
methods.

## 1. How the engine reaches the renderer

Measured by `python3 -I Tests/Native/tools/d3d8_usage.py . D3D8_H` (D3D8_H
is a `d3d8.h` for the interfaces' method names: MinGW's
`/usr/i686-w64-mingw32/include/d3d8.h`) over the renderer library
(`Core/Libraries/Source/WWVegas/WW3D2` plus the game's own WW3D2 directory:
meshes, shaders, materials, scene, camera, particles, 2D) and the W3D device
(`Core/GameEngineDevice` plus the game's), for Zero Hour and for vanilla
Generals; the numbers below are Zero Hour's, Generals' differ only in
`DX8Wrapper::` sites (2,319 and 192 methods) and call the same D3D8 methods.
What is counted is live source text: comments removed (string literals
kept), and the preprocessor blocks no build compiles (`#if 0`, `#ifdef
PRE_TRANSFORM_VERTEX`); other conditionals count in all their branches. The
state lists also exclude `dx8wrapper.cpp`'s debug name tables (its lines
3800-4445, which name every D3D8 enumerator). A method's count is the number
of call sites whose *receiver* is that interface (the device as
`_Get_D3D_Device8()->`, `DX8CALL(...)`, `m_pDev`, `pDev`, `device`,
`D3DDevice`; `IDirect3D8` as `D3DInterface`, `Direct3D`, `d3d8Interface`,
`DX8CALL_D3D(...)`; `--receivers` lists every receiver of a D3D8 method
name, to check the list). Batch 28's version matched method names alone and
so counted `m_2DRender->Reset`, DirectInput's `CreateDevice`,
`pRoad->GetIndices` and `data->Clear` as device calls (54 methods, `Reset`
22, `Clear` 11); it also missed `GetAdapterCount` (MinGW's header pads the
names) and counted `ProcessVertices`, whose only calls are under `#ifdef
PRE_TRANSFORM_VERTEX` (`BaseHeightMap.h` defines `no_PRE_TRANSFORM_VERTEX`).
`renderer-strategy.md`'s 76 render states, 31 stage states and 26 combiner
operations counted the debug tables and comments, and its 220 raw device
uses did not include Zero Hour's WW3D2 directory.

### The layers

```
GameClient (Display, Drawable, InGameUI, TerrainVisual)        engine, platform-neutral
  W3DDisplay, W3DScene (RTS3DScene), W3DAssetManager,            W3D device: Core + GeneralsMD/GameEngineDevice
  W3DTerrainVisual, W3DModelDraw, W3DShaderManager, ...
    WW3D::Begin_Render / Render(scene, camera) / End_Render      WW3D2
      render objects: MeshClass (MeshModelClass), HLodClass,      WW3D2 (GeneralsMD part: mesh*, hlod, part_*, render2d, scene, shader, vertmaterial)
      ParticleBufferClass, PointGroupClass, SegmentedLineClass,
      StreakLineClass, Render2DClass, DazzleRenderObjClass, ...
        DX8MeshRenderer / DX8PolygonRenderer / DX8FVFCategoryContainer, SortingRendererClass
          ShaderClass::Apply, VertexMaterialClass::Apply, TextureClass::Apply, LightEnvironmentClass
            DX8Wrapper (state cache, transforms, lights, buffers, draws)   2,333 call sites, 193 methods
              DX8CALL(...) -> IDirect3DDevice8                            the device calls
    ...and directly, around DX8Wrapper:                            212 _Get_D3D_Device8 sites in 23 files
      terrain (HeightMap, BaseHeightMap, TerrainTex, W3DTerrainBackground), water (W3DWater, wave
      shaders), shadows (W3DProjectedShadow: render-to-texture projection; W3DVolumetricShadow:
      stencil volumes), W3DShroud, W3DSmudge, W3DSnow (point sprites), W3DTreeBuffer (vertex shader),
      W3DShaderManager (terrain/road/filter shaders and 433 texture stage state sets), W3DMouse
      (hardware cursor), W3DProfilerFrameCapture
```

Upstream's `Renderer` facade (`WW3D2/Renderer.h`, `Backend/DX8Backend.cpp`)
sits beside `DX8Wrapper`: 21 static methods (init, device and resolution
queries, gamma, begin/end scene, clear, viewport, ambient, light
environment), 75 call sites; the rest of the engine calls `DX8Wrapper` or the
device.

### Where the calls go (measured)

| Measure | Value |
| --- | ---: |
| `DX8Wrapper::` call sites / distinct methods | 2,333 / 193 |
| Most used | `Set_DX8_Texture_Stage_State` 690, `Set_DX8_Render_State` 231, `_Get_D3D_Device8` 202 (212 with the unqualified uses inside the wrapper), `Set_Texture` 119, `Set_Transform` 81, `Set_Shader` 76, `Set_Material` 63, `Draw_Triangles` 58 |
| Where the stage states are set (`Set_DX8_Texture_Stage_State` and `SetTextureStageState` sites) | W3DShaderManager 436, TerrainTex 119, W3DWater 93, shader.cpp 32, mapper.cpp 29, dx8wrapper 17, ... |
| Files using the device directly (`_Get_D3D_Device8`, `IDirect3DDevice8`) | 23 by file name (14 W3D device files, 9 in WW3D2: the wrapper, caps, buffers, the web browser, `ww3d.cpp`) |
| `IDirect3DDevice8` methods called (of 94 besides `QueryInterface`/`AddRef`/`Release`) | **52**, 483 call sites: `SetRenderState` 89, `SetTextureStageState` 85, `SetTexture` 72, `SetPixelShader` 22, `SetVertexShader` 22, `DeletePixelShader` 15, `DrawPrimitiveUP` 13, `SetStreamSource` 13, `SetIndices` 12, `SetVertexShaderConstant` 12, `DrawIndexedPrimitive` 11, `SetTransform` 11, `SetPixelShaderConstant` 9, `TestCooperativeLevel` 8, `SetRenderTarget` 7, `CreateVertexBuffer` 6, `CreateIndexBuffer` 5, `CreatePixelShader` 5, `UpdateTexture` 5, `CreateImageSurface` 4, `CreateTexture` 4, `GetDepthStencilSurface` 4, `GetRenderState` 4, `GetRenderTarget` 4, `ShowCursor` 4, `CopyRects` 3, 2 each `DeleteVertexShader`, `GetDeviceCaps`, `GetDisplayMode`, `GetTransform`, `LightEnable`, `Present`, `ResourceManagerDiscardBytes`, `SetCursorProperties`, and once each `BeginScene`, `Clear`, `CreateAdditionalSwapChain`, `CreateVertexShader`, `DrawPrimitive`, `EndScene`, `GetAvailableTextureMem`, `GetBackBuffer`, `GetFrontBuffer`, `GetViewport`, `Reset`, `SetClipPlane`, `SetCursorPosition`, `SetGammaRamp`, `SetLight`, `SetMaterial`, `SetViewport`, `ValidateDevice`. Each count is call sites in the source, not calls at run time: the wrapper's one `SetRenderState` site runs for every render state change |
| `IDirect3D8` methods called (of 13) | 11: `CheckDeviceFormat` 4, `GetAdapterIdentifier` 4, `EnumAdapterModes` 3, 2 each `CheckDeviceMultiSampleType`, `CheckDeviceType`, `CreateDevice`, `GetAdapterModeCount`, `GetDeviceCaps`, once each `CheckDepthStencilMatch`, `GetAdapterCount`, `GetAdapterDisplayMode` (not `GetAdapterMonitor`, `RegisterSoftwareDevice`) |
| Resource methods called | textures/surfaces: `LockRect`/`UnlockRect`, `GetSurfaceLevel`, `GetLevelCount`, `GetLevelDesc`, `GetDesc`, `SetLOD`, `Get/SetPriority`, `LockBox`/`UnlockBox`; buffers: `Lock`/`Unlock`, `GetDesc`; swap chain: `Present`, `GetBackBuffer` (not counted by receiver: the receivers are many local variables) |
| D3DX (not a GPU API) | **9** functions: `D3DXFilterTexture` 5, `D3DXAssembleShader` 4, `D3DXCreateCubeTexture` 4, `D3DXCreateTexture` 4, `D3DXLoadSurfaceFromSurface` 3, `D3DXCreateVolumeTexture` 2, `D3DXGetErrorStringA` 2, `D3DXCreateTextureFromFileExA` 1, `D3DXGetFVFVertexSize` 1. `D3DXCreateCubeTexture` (dx8wrapper.cpp:2663-2746) and `D3DXCreateVolumeTexture` (:2800-2823) are live, so cube and volume textures are created through D3DX. The math is `Utility/d3dx8math_compat.h` natively already |
| Render states set | 53: alpha blend/test (`ALPHABLENDENABLE`, `ALPHAFUNC`, `ALPHAREF`, `ALPHATESTENABLE`, `SRCBLEND`, `DESTBLEND`, `BLENDOP`), depth (`ZENABLE`, `ZFUNC`, `ZWRITEENABLE`, `ZBIAS`: 8 in `dx8renderer.cpp`), stencil (all 8), fog (`FOGENABLE`, `FOGCOLOR`, `FOGSTART`, `FOGEND`, `FOGTABLEMODE`, `FOGVERTEXMODE`, `RANGEFOGENABLE`), lighting (`LIGHTING`, `AMBIENT`, 4 material sources, `COLORVERTEX`, `NORMALIZENORMALS`, `SPECULARENABLE`), `CULLMODE`, `FILLMODE`, `SHADEMODE`, `DITHERENABLE`, `CLIPPING`, `COLORWRITEENABLE`, `TEXTUREFACTOR`, `WRAP0` (W3DWater), `SOFTWAREVERTEXPROCESSING`, `PATCHSEGMENTS`, point sprites (`POINTSIZE*`, `POINTSCALE*`, `POINTSPRITEENABLE`; W3DSnow). Only in commented-out code: `LOCALVIEWER`, `VERTEXBLEND`, `WRAP1-7`, `CLIPPLANEENABLE` (W3DWater's clip plane) |
| Texture stage states set | 27 (all but `MIPMAPLODBIAS`, `MAXMIPLEVEL`, `ALPHAARG0`, `RESULTARG`), with `TCI_PASSTHRU`, `TCI_CAMERASPACEPOSITION`, `TCI_CAMERASPACENORMAL`, `TCI_CAMERASPACEREFLECTIONVECTOR` and `TTFF_COUNT2/COUNT3/PROJECTED` |
| Combiner operations | 17 of 26: `DISABLE`, `SELECTARG1/2`, `MODULATE`, `MODULATE2X`, `ADD`, `ADDSIGNED`, `ADDSIGNED2X`, `SUBTRACT`, `ADDSMOOTH`, `BLENDTEXTUREALPHA`, `BLENDCURRENTALPHA`, `MODULATEALPHA_ADDCOLOR`, `BUMPENVMAP`, `BUMPENVMAPLUMINANCE`, `DOTPRODUCT3`, `MULTIPLYADD`; arguments `DIFFUSE`, `CURRENT`, `TEXTURE`, `TFACTOR` with `COMPLEMENT` and `ALPHAREPLICATE` |
| Blend factors / compare / stencil ops | 9 / 7 / 5 |
| Formats named | 38 (`formconv.cpp` maps all of them; the textures the game ships are DXT1/3/5 `.dds`, 16/32-bit `.tga`) |
| Vertex formats | FVF bits `XYZ`, `XYZRHW`, `XYZB4` with `LASTBETA_UBYTE4`, `NORMAL`, `DIFFUSE`, `SPECULAR`, `TEX1-8`, `TEXCOORDSIZE1-4`; primitive types: triangle lists, strips, fans; point lists (W3DSnow only) |
| Programmable | 16 shader sources (`.nvp`/`.nvv`: terrain, road and noise variants, trees, water waves, motion blur, monochrome) loaded at run time as compiled `.pso`/`.vso` from the shader archives; 4 pixel shaders assembled at run time (`D3DXAssembleShader`: three in W3DWater, one in the frame capture) |
| Render to texture | `Create_Render_Target`/`Set_Render_Target`: W3DProjectedShadow (shadow decals), W3DWater (reflection), texproject (projectors), the frame capture; depth textures for shadow maps (`Set_Shadow_Map`) |
| Other | `WRAP0` only in W3DWater; user clip planes only in the wrapper (W3DWater's use is commented out); `ProcessVertices` only under `#ifdef PRE_TRANSFORM_VERTEX`, which no build defines (so nothing to plan for); the `D3DUSAGE_DYNAMIC` buffer users (W3DProjectedShadow, W3DVolumetricShadow, W3DSnow, W3DWater) plus the dynamic VB/IB pools (dx8vertexbuffer, dx8indexbuffer) |

Each of these is the source of a row in section 4's emulation list.

## 2. The seam

Three candidates were measured.

**(A) Upstream's `Renderer` facade (21 methods).** Too high: it covers the
frame and the device lifecycle, nothing that draws. Extending it upward
(to `Set_Shader`, `Set_Material`, `Set_Texture`) means each backend
re-implements `ShaderClass::Apply`, `VertexMaterialClass::Apply` and the
light environment, which are backend-independent translations from W3D
concepts to D3D8 state, and duplicates them.

**(B) The `DX8Wrapper` API (193 methods).** Neither narrow nor complete:

- its signatures carry Direct3D types (`D3DRENDERSTATETYPE`,
  `D3DTEXTURESTAGESTATETYPE`, `D3DMATERIAL8`, `D3DLIGHT8`, `D3DVIEWPORT8`,
  `IDirect3DBaseTexture8*`, `IDirect3DSurface8*`, `IDirect3DSwapChain8*`,
  `D3DFORMAT`, `D3DMULTISAMPLE_TYPE`), and resources store them
  (`TextureBaseClass::D3DTexture`, `DX8VertexBufferClass::VertexBuffer`,
  `SurfaceClass::D3DSurface`), so a backend at this level still speaks D3D8
  types;
- 212 call sites in 23 files bypass it: the terrain, water, shadow, shroud,
  smudge, snow, tree and shader manager code holds the device and calls it
  directly (`DX8Wrapper::_Get_D3D_Device8()->SetTextureStageState(...)`).
  Routing them through the wrapper is a rewrite of the W3D device, touching
  Windows text in every one of those files;
- about half of its methods are not GPU work: statistics, registry,
  enumeration of name strings, the state cache.

**(C) The device calls (chosen).** Every path, through the wrapper or around
it, ends in the same 52 `IDirect3DDevice8` methods, 11 `IDirect3D8` methods
and about a dozen resource methods. Their semantics are fixed by the D3D8
specification; their arguments are numbers, enumerators, plain structs and
resource handles; state changes are (enumerator, value) pairs through two
setters; geometry goes through four draw calls and two buffer bindings;
resources through create/lock/unlock. Below them only GPU API calls remain.
This is the narrowest complete seam, and it leaves every line of WW3D2 and
the W3D device above it shared with Windows.

So `rb::Device` is defined at level (C), in backend-neutral types. Upstream's
`Renderer` facade stays as it is (the lifecycle entry points above the seam);
`DX8Wrapper`'s state cache, `ShaderClass`, `VertexMaterialClass`, the
texture loader and the mesh renderers stay above it unchanged.

The 75-odd methods are not a D3D8 emulation in the sense of option (c) of
the strategy study: there is no COM, no `HRESULT`, no `D3DX`, no device
enumeration beyond what the engine reads, and only the subset the engine
uses. It is an interface whose semantics are D3D8's because the engine's
state machine is D3D8's.

## 3. The interface

`Core/Libraries/Source/RenderBackend/Include/RenderBackend/`:

- `Types.h`: the vocabulary. Formats (`rb::Format`, `rb::DepthFormat`) are
  WW3D2's `WW3DFormat` / `WW3DZFormat` value for value: the engine already
  uses them as its neutral format. Render states, stage states, combiner
  operations and arguments, blend factors, compare functions, stencil
  operations, address modes, filters, FVF bits, lock and usage flags,
  primitive and transform types have their D3D8 numeric values. Plain data
  (`Matrix4`, `Viewport`, `Material`, `Light`, `Rect`, `Box`) has D3D8's
  layout (sizes and every field's offset checked against D3D8's). `Caps`
  holds the `D3DCAPS8` fields the engine reads (DX8Caps, `getChipset`,
  texturefilter.cpp's filter caps, textureloader.cpp's aspect ratio, the
  shadow code's `COLORWRITEENABLE`, gamma, N-patches, w fog);
  `AdapterIdentity` the identifier fields. Resources are handles
  (`TextureHandle`, `BufferHandle`, `ShaderHandle`): small integers in
  creation order. Because D3D8's `SetVertexShader(DWORD)` (and
  `DX8Wrapper::Set_Vertex_Shader`, dx8wrapper.h:716-724, with its
  `Vertex_Shader` member) carries an FVF code *or* a shader handle in one
  DWORD, and handle ids collide with FVF codes (id 2 is `D3DFVF_XYZ`, 4 is
  `D3DFVF_XYZRHW`), `Types.h` also defines the encoding the adapter hands
  the engine: `vertexShaderCode(handle)` = `(id << 1) | 1`, disjoint from
  every FVF code by bit 0 (`D3DFVF_RESERVED0`, which no FVF sets), as D3D8
  runtimes do (DXVK's d3d8 the same way, Wine with a range above
  0xF0000000); `setVertexShaderCode(device, dword)` splits it back into
  `setFvf` / `setVertexShader`. Pixel shader handles travel alone
  (`SetPixelShader`), so they need no tag beyond 0 meaning none.
- `Device.h`: `rb::Device`, an abstract class. Groups: adapter and caps;
  lifetime and presentation (`reset` = `CreateDevice`/`Reset`, `status` =
  `TestCooperativeLevel`, begin/end scene, present, gamma ramp); resources
  (`createTexture` covers 2D/cube/volume textures, render targets,
  depth-stencil and image surfaces; `lockTexture`/`unlockTexture`,
  `copyTexture` = `CopyRects`/`UpdateTexture`, `setTextureLod`;
  `createBuffer`/`lockBuffer`/`unlockBuffer`; `createVertexShader`/
  `createPixelShader` from D3D8 shader tokens, each array with its length
  in tokens: D3D8 takes them unterminated-length and reads to their END
  tokens, which no backend can bound; the adapter measures the engine's
  arrays once, as D3D8 would, and every backend reads only within the
  length, batch 31); render targets
  (`setRenderTarget`, `backBuffer`, `depthBuffer`, `readPixels` =
  `GetFrontBuffer`); fixed-function state (render, stage, texture,
  transform, material, lights, clip planes, viewport); programmable state
  (`setFvf` and `setVertexShader` split D3D8's overloaded
  `SetVertexShader(DWORD)`, constants); geometry and drawing (stream source,
  indices, clear, `drawPrimitive`, `drawIndexedPrimitive`,
  `drawPrimitiveUP`). Each method's comment names the D3D8 call(s) it
  stands for.
- `Software.h`: the software reference backend (section 6).
- `Recorder.h`: the command stream recorder (section 6).

Decisions and reasons:

1. **D3D8 numeric values for states.** `DX8Wrapper` indexes
   `RenderStates[256]` and `TextureStageStates[stage][32]` by D3D8 value and
   the 23 bypassing files pass D3D8 enumerators; equal values mean that for
   render states, stage states, blend/compare/stencil/address/filter
   values, FVF bits, lock and usage flags, primitive and transform types,
   wiring is a type change, not a translation table, and a DX8 backend
   (Windows) is a cast. Checked against the SDK headers by
   `native_render_backend_d3d8_values` (section 7). **Not for formats** (2).
2. **WW3DFormat values for formats; the shim translates.** The engine's
   texture code chooses formats in `WW3DFormat` (`formconv.cpp` maps them to
   D3D8), and `rb::Format` has its values. But `D3DFORMAT` itself cannot be
   given the `rb` values: `ddsfile.cpp:90` casts a file's FourCC to
   `D3DFORMAT` (`D3DFMT_DXT1` is `MAKEFOURCC('D','X','T','1')`), and the
   engine names formats `rb::Format` does not have (`Q8W8V8U8`, `V16U16`,
   `W11V11U10`, `UYVY`, `YUY2`: only in the debug name functions,
   dx8wrapper.cpp:854-858 and assetmgr.cpp; `INDEX16`, the index buffers'
   format, which is `BufferKind::Index16` here). So the D3D8 shim keeps the
   real `D3DFMT_*` values and translates at the seam with `formconv.cpp`'s
   tables (`D3DFormat_To_WW3DFormat`, `WW3DFormat_To_D3DFormat`). The policy
   for a `D3DFORMAT` with no `rb::Format`: `CheckDeviceFormat` answers
   unsupported and `CreateTexture` fails with `D3DERR_INVALIDCALL`, which the
   engine already handles (DX8Caps asks before it uses the bump formats);
   no new `rb::Format` is added for formats the engine never creates.
3. **Handles, not interface pointers.** No reference counting in the
   interface (the engine's own classes own their resources and the adapter
   keeps COM-style counts where the engine relies on them), and a recorded
   stream is the same from run to run (pointer values are not).
4. **A virtual interface.** One backend per binary would allow static
   dispatch (as upstream's `Renderer` does), but the recorder wraps another
   backend (capture of a real GPU run, image comparison against the software
   backend), and D3D8 itself is a vtable call per method, so the cost is
   unchanged. The DX8 backend on Windows is not needed at all for the first
   wiring step (section 8), so Windows pays nothing.
5. **Not in the interface:** the hardware cursor (`SetCursorProperties`,
   `ShowCursor`, `SetCursorPosition`: the platform layer's, SDL3Mouse),
   `D3DX` (a CPU library: mip filtering, surface conversion, cube and volume
   texture creation, shader assembly; it goes into the adapter, natively),
   the registry and device name strings, `ValidateDevice` (answered from
   caps). `ProcessVertices` needs nothing: no build compiles its calls.
6. **One device thread, but locks live across threads and frames.** The
   engine creates the D3D8 device without `D3DCREATE_MULTITHREADED` and
   calls it from the main thread. The texture loader, though, writes into
   *locked device memory* from its own thread (verified in
   textureloader.cpp): `TextureLoadTaskClass::Begin_Load` (main thread,
   from `TextureClass::Apply` via `Request_Background_Loading`) creates a
   `D3DPOOL_MANAGED` texture (`USE_MANAGED_TEXTURES` is defined) and
   `LockRect`s every level (`Lock_Surfaces`, :1632); the loader thread's
   `Load` (`LoaderThreadClass::Thread_Function`, :974) decodes the mip
   levels through those pointers; `End_Load` unlocks on the main thread in
   a later `TextureLoader::Update`, frames having been drawn and presented
   meanwhile. So a backend's `lockTexture` pointer must stay valid until
   `unlockTexture` whatever happens in between (other draws, `present`, a
   new frame) and be writable from another thread while the device is used
   on the main one: CPU staging memory owned by the lock, not a slot of a
   per-frame ring, uploaded at unlock. The software device's level storage
   satisfies this; a GL backend's must be designed for it.
7. **A memory budget per device; creation transactional** (batch 31).
   Every creation is charged against a budget fixed when the device is
   created (`DEFAULT_MEMORY_BUDGET`, 256 MiB, unless the factory is given
   another), computed in checked 64-bit arithmetic from the description
   before anything is allocated, and refused (D3D8's `E_OUTOFMEMORY` /
   `D3DERR_OUTOFVIDEOMEMORY`) when it does not fit: no argument makes a
   device try to allocate more than its budget. A failed creation changes
   nothing and consumes no handle number; `std::bad_alloc` never leaves a
   `Device` method (a creation is refused, a draw or `readPixels`
   abandoned and counted). `GetAvailableTextureMem` reports what the budget
   has left. A GPU backend charges its staging copies the same way.

## 4. What a backend must emulate of D3D8's fixed-function pipeline

Every item is used by the engine (section 1). "Reference" says what the
software backend does with it.

| Area | D3D8 semantics to reproduce | Reference |
| --- | --- | --- |
| Vertex formats | FVF decoding: position (`XYZ`, pretransformed `XYZRHW`, `XYZB1-5` blend weights with `LASTBETA_UBYTE4` indices), normal, point size, diffuse and specular `D3DCOLOR` (BGRA bytes), up to 8 texture coordinate sets of 1-4 floats; strides; `DrawPrimitiveUP` resets stream 0 | yes, except blend weights (counted) |
| Transform | row vectors, `v * World * View * Projection`; normals by the inverse transpose of world-view; `NORMALIZENORMALS` | yes |
| Clipping | homogeneous near (`z >= 0`) and far (`z <= w`) planes, guard band; user clip planes in world space (`CLIPPLANEENABLE`: the wrapper supports them, no live caller); pretransformed vertices are only scissored | yes |
| Lighting | per vertex in camera space: `emissive + ambient * RS_AMBIENT + sum(atten * spot * (ambient * La + diffuse * Ld * max(N.L, 0)))`, alpha from the diffuse source; directional, point (range, `1/(a0 + a1 d + a2 d^2)`), spot (theta/phi/falloff); material sources (`COLOR1`/`COLOR2`/`MATERIAL`) gated by `COLORVERTEX` and the vertex having the color; specular (the game never sets `LOCALVIEWER`, so D3D8's default, a local viewer, applies); lighting on with no normal in the FVF still lights, with N = 0 (emissive and ambient terms only; the vertex color is a material source, not passed through); without lighting the vertex colors pass (white / black when absent) | yes; the non-local view vector, (0,0,-1), is unverified and unused |
| Texture coordinates | `TEXCOORDINDEX` set selection and generation (`TCI_*` camera-space position, normal, reflection); coordinates padded with 1 then 0; texture matrices per stage (`TTFF_COUNTn`): a 2D coordinate is `(u, v, 1, 0)`, so a 2D transform's translation lives in the third row. Generation and the matrices are vertex processing: pretransformed (`XYZRHW`) vertices bypass both and take their set as given (Wine's `compute_texture_matrix` returns identity for them); the `PROJECTED` divide is the rasterizer's and applies to both. D3D8 defines `COUNT1`-`COUNT4`; counts 5-255 are treated as `DISABLE` (the `PROJECTED` bit kept) | yes (tests: the third-row rule on `XYZ` vertices, its absence on `XYZRHW`, `TCI` ignored there, the divide kept, counts above 4) |
| Stage combiner | 8 stages, all 26 operations (17 used), arguments `DIFFUSE`/`CURRENT`/`TEXTURE`/`TFACTOR`/`SPECULAR`/`TEMP` with `COMPLEMENT`/`ALPHAREPLICATE`, `ARG0` for the triadic ops, `RESULTARG`; color and alpha separately; `DOTPRODUCT3` replicates into alpha; each stage saturates; stage 0's `CURRENT` is the diffuse color; a disabled color op ends the cascade; `BUMPENVMAP(LUMINANCE)` perturbs the next stage's coordinates by the 2x2 matrix (and scales its color) | yes; what an unbound stage's `TEXTURE` argument returns is not specified by D3D8 and W3D never relies on it (untextured shaders select `DIFFUSE`); the reference answers opaque white |
| Sampling | point/linear magnification and minification, mipmaps (`MIPFILTER` none/point/linear, `MIPMAPLODBIAS`, `MAXMIPLEVEL`, `SetLOD`), anisotropic (used by the texture filter settings), wrap/clamp/border(`BORDERCOLOR`) per axis (mirror modes exist in D3D8, unused), cube maps (face selection as D3D), volume maps; texel centers at half-texel offsets; `WRAP0` cylindrical coordinate wrapping (W3DWater) | yes; anisotropic and cubic sample as linear, `WRAPn` not emulated (both counted) |
| Formats | the 25 `WW3DFormat`s as textures: 8/16/24/32-bit RGB(A), L8/A8L8/A4L4, A8, DXT1-5 (DXT1's 1-bit alpha mode; the palettes as the DX8 SDK's pseudo-code computes them, with its rounding: `(2 c0 + c1 + 1) / 3`, `(6 a0 + a1 + 3) / 7`, `(4 a0 + a1 + 2) / 5`, the three-color mode's `(c0 + c1) / 2` unrounded; hardware differs in the low bits), signed bump formats; `P8` has no palette support anywhere in the game's paths | yes (P8 reads as luminance) |
| Per pixel | specular add (`SPECULARENABLE`), fog: vertex fog on the eye distance \|z\| (W3D's right-handed camera has z < 0 in front; Wine: `abs(ec_pos.z)`) or the range with `RANGEFOGENABLE`; table fog on w (1/rhw) when the projection is a perspective one, else on the depth value z (D3D8's w-based fog needs `D3DPRASTERCAPS_WFOG` and a perspective projection; the projection set decides for pretransformed vertices too; Wine fogs pretransformed vertices on z always); linear/exp/exp2; for pretransformed vertices or without vertex fog the specular alpha is the fog factor; alpha test on the 8-bit alpha, stencil (func, ref, mask, write mask, 8 ops incl. wrapping/saturating), depth (`ZFUNC`, `ZWRITEENABLE`, `ZBIAS` 0-16), blending (13 factors, 5 ops; `SRCBLEND` `BOTHSRCALPHA`/`BOTHINVSRCALPHA` set the destination factor too, whatever `DESTBLEND` says; the engine uses neither), `COLORWRITEENABLE`; dithering may be ignored | yes; `ZBIAS` is implementation-defined in D3D8: one unit is 256/2^24 of the depth range |
| Rasterization | D3D8/9 pixel centers on integer coordinates (GL and Vulkan sample at +0.5: a GPU backend shifts by half a pixel), top-left fill rule, culling by screen-space winding with y down (`CULL_CCW` default, W3D culls `CW`), flat shading from the first vertex (second for fans), `FILLMODE` wireframe/point | yes, except non-solid fill (counted) |
| Primitives | triangle lists/strips/fans; point lists with point sprites and scale (W3DSnow; D3D8's defaults: `POINTSIZE_MIN` 0, `POINTSIZE_MAX` the caps' `MaxPointSize`); lines are not used | points not rasterized (counted); its `POINTSIZE_MAX` default is 64, the D3D8 shim answers the caps' 1.0 (section 9) |
| Render targets | render-to-texture (shadows, water reflection, projectors), separate depth-stencil surfaces and depth textures (shadow maps), `CopyRects`/`UpdateTexture`, front buffer read-back | yes, except depth textures: a depth surface samples as unbound (corrected in batch 33, section 9) |
| Resources | lock semantics (`DISCARD`/`NOOVERWRITE` on dynamic buffers, read-only locks, sub-rectangle and volume box locks, compressed formats lock whole blocks; a 2D texture level's rectangle is not validated, a surface's or cube face's is), managed vs default pool (default-pool resources are lost on `Reset`, which fails with `D3DERR_DEVICELOST` while the application holds one or an implicit surface), reference counts that never include bindings, `SetLOD` | locks yes; nothing is ever lost in memory; the D3D8 shim keeps the D3D8 rules (section 9) |
| Shaders | vs.1.1 and ps.1.1-1.4 token streams from the shader archives and `D3DXAssembleShader`; constants | not executed: caps report version 0, which makes `W3DShaderManager::getChipset` choose the fixed-function terrain, road and water paths (`DC_GENERIC_PIXEL_SHADER_1_1` and above select the shader paths); W3DTreeBuffer's vertex shader and the water's pixel shaders need checking for fallbacks |
| Gamma | `SetGammaRamp` | accepted, ignored |

## 5. The first real backend: OpenGL 3.3 core, then SDL3 GPU

(Implemented in batch 36: section 11.)

Recommendation: **OpenGL 3.3 core profile** (4.x features where present)
through SDL3's GL context, with the fixed-function pipeline emulated by GLSL
programs generated from a state key and cached; then, for macOS's long term
and modern platforms, an **SDL3 GPU** backend reusing the same generator.

Reasons:

1. **State model.** D3D8 sets state at any time and draws with whatever is
   current; so does GL. `DISCARD`/`NOOVERWRITE` locks map to buffer
   orphaning and unsynchronized mapping, render-to-texture to framebuffer
   objects, `CopyRects` to `glCopyImageSubData`/blits. SDL3 GPU (like
   Vulkan, Metal, D3D12) bakes blend, depth-stencil and rasterizer state
   into immutable pipelines and records uploads in copy passes, so a D3D8
   backend there needs a pipeline cache keyed by state and a ring of
   transfer buffers before anything draws: more work before the first
   frame, nothing that GL does not also eventually want.
2. **Shader generation.** The fixed-function pipeline becomes generated
   shaders either way. GL compiles GLSL at run time, so a program per state
   key (FVF, lighting on/off and light types, the 8 stages' operations and
   arguments, texgen modes, fog mode, alpha test) is a string built and
   compiled on first use. SDL3 GPU takes SPIR-V, MSL or DXIL: generating at
   run time needs a shader compiler in the game (SDL_shadercross / glslang /
   SPIRV-Cross), or an uber-shader with the state in uniforms. Both are
   possible; neither is needed for GL.
3. **Testing without a GPU.** Mesa's llvmpipe provides GL 4.5 in software on
   any CI machine; the GL backend can be compared against the software
   reference backend (section 6) image by image in ctest, with a tolerance,
   on machines with no GPU. Vulkan has lavapipe for the same, but the
   comparison harness is the same either way and GL gets there first.
4. **Platforms.** GL 3.3 core runs on Linux (Mesa, NVIDIA, AMD) and arm64
   Linux; macOS provides 4.1 core, deprecated but present on Apple silicon,
   so macOS gets pixels from the same backend. Its removal risk is why SDL3
   GPU (Metal on macOS) is the second backend, not a replacement plan for
   GL.
5. **Tooling.** RenderDoc and apitrace capture GL natively; the recorder's
   command stream can be diffed against a GL run's.

bgfx was considered: its per-draw state packing fits D3D8 well and it targets
GL, Vulkan, Metal and D3D. Against it: a large dependency with its own build
(GENie/bx/bimg), its own shader language and offline compiler (shaderc), so
the generated fixed-function shaders would need the offline toolchain or an
uber-shader, as with SDL3 GPU. Direct Vulkan plus Metal is the most work and
was not considered for the first backend.

## 6. The software reference backend and the recorder

`rb::createSoftwareDevice(width, height)` gives an `rb::SoftwareDevice`: the
pipeline of section 4 on the CPU into memory (`Source/SoftwareDevice.cpp`,
`Source/Texels.cpp`), with the D3D8 default state after `reset`. It is a
reference and a test oracle, not a renderer for play (no SIMD, no threads).

- **Deterministic:** the library is compiled with `-ffp-contract=off` (no
  fused multiply-add: GCC contracts by default where the target has FMA,
  e.g. arm64); arithmetic is IEEE single (double for barycentrics) in a
  fixed order; positions snap to 1/16 pixel and coverage is decided with
  64-bit integer edge functions; colors quantize by round-to-nearest.
  No C library transcendental is called: `std::sqrt` is exact, and log2
  (mip LOD and the trilinear weight), exp (exp fog), pow (specular, spot
  falloff) and cos (spot cones) come from `RenderBackend/DetMath.h`: exact
  range reduction (`frexp`, `ldexp`, `floor`, `fmod`) and double-precision
  series in a fixed order. log2, exp and pow are within one float ulp of
  glibc's (two for pow); cos is within half an ulp of `cosl` for every
  float with |x| <= 1.6e6 (checked exhaustively in batch 30; [-pi, pi] by
  its series directly, beyond by a Cody-Waite reduction by quadrant) and
  bounded beyond (batch 29's reduction by a rounded 2 pi was 72.8 ulp off
  at -39086.125 and gave inf for huge arguments). Batch 28 called libm's,
  and log2f reached the pinned images through the trilinear weights.
  `native_render_backend_no_libm` fails if the library references any C
  library math function outside an allowlist of the IEEE-exact ones (floor,
  ceil, trunc, frexp, ldexp, fmod, sqrt, fabs, copysign and their float
  forms), checked against the names libm actually exports; its self-test
  must fail on a library calling asinh, acosh, atanh, erf, lgamma and tgamma
  (batch 29's pattern missed them). The tests' own matrices take tan and sin
  of their angles as hex-float constants. "The same bits" holds where float
  and double arithmetic is evaluated in its own precision (`FLT_EVAL_METHOD`
  0: x86-64, x86 with SSE2 math, arm64); `DetMath.h` refuses anything else
  with `#error`, x87 extended precision (i686's default) included: batch 30
  found no difference there in samples of all five functions under GCC and
  Clang `-m32`, and the composite pin held, but nothing established it. That
  guard is about the compiled unit's evaluation precision only (batch 31,
  `DetMath.h` lists it): it does not enforce round-to-nearest (the bits
  assume it; `fesetround` or the x87 control word anywhere in the process
  changes them), nor IEEE subnormals (FTZ/DAZ are runtime state, which
  `crtfastmath.o` sets at startup when any object in the program was built
  with `-ffast-math`), nor the absence of `-ffast-math` (which leaves
  `FLT_EVAL_METHOD` 0). A second `#error` refuses `__FAST_MATH__` and
  `__FINITE_MATH_ONLY__` in every unit including `DetMath.h`; the separate
  flags behind them (`-fassociative-math`, `-freciprocal-math`,
  `-ffp-contract=fast`, ...) define no macro and are not detected. What
  remains platform-dependent is IEEE single and double arithmetic itself
  (and the compiler not contracting it), so the pins should hold on arm64;
  that was not run.
- **Validated** as the D3D8 runtime validates before a driver sees a call
  (batches 29 and 30, after the reviews reproduced out-of-bounds accesses,
  overflow and use-after-free): the rules are in `Device.h` and the draw
  checks in `Source/Validation.h`, shared with the recorder (batch 31 adds
  shader token arrays and the budget's charges, batch 32 the `def`
  instruction). Draws with an
  unknown primitive type, more primitives than `maxPrimitiveCount`, no
  position, a stride below the FVF's vertex size or above
  `caps().maxStreamStride` (256: the largest FVF vertex is 184 bytes), a
  stream that is not a vertex buffer or indices that are not an index
  buffer, ranges or indexed vertices outside their buffers, or null
  user-pointer vertices are refused and counted in `stats().invalidDraws`;
  ranges are compared by division, so no 32-bit argument wraps a 64-bit
  size, and the scratch a draw allocates is bounded by the caps' primitive
  count, never by an argument such as `vertexCount`. A draw reads (n - 1) *
  stride + the FVF's vertex size bytes: the last vertex's padding is not
  read (D3D8 documents no size; Wine's d3d8 copies n * stride from a UP
  pointer). An indexed draw reads the vertex each index names, also outside
  [minIndex, minIndex + vertexCount): D3D8 documents the range as the
  vertices the call uses and leaves others undefined, but its retail
  runtime passes such indices on and hardware vertex processing reads the
  vertex they name (as remembered: no Windows run checked it), so refusing
  them could refuse draws that render on Windows (batch 31; every named
  vertex must still lie in the buffer).
  `drawPrimitiveUP` unbinds stream 0 whatever becomes of the
  draw. `TTFF` counts above 4 are `DISABLE`. Render targets are 2D textures
  of a format the pixel stage encodes, never also depth-stencil surfaces;
  `setRenderTarget` refuses a depth surface smaller than the target. A
  texture level is locked once at a time; buffer locks nest; `DISCARD |
  READONLY` locks fail; a copy onto its own level fails; null clip planes,
  pixel buffers and shader constants are refused. Shader token arrays are
  parsed within the length given (declarations skipping `D3DVSD_CONST` and
  extension data; functions skipping comments and a `def`'s register and
  four raw floats, which may hold any bits, an END's 0x0000FFFF or a
  comment's 0x....FFFE among them (batch 32: batch 31 read 0.9999999 as a
  comment of 16,255 tokens and refused a valid ps.1.1 shader); an
  instruction token, comments included, has bit 31 clear, a parameter
  token bit 31 set; the version token checked)
  and refused without their END, above `MAX_SHADER_TOKENS` (65,536) or null;
  buffer locks nest at most `MAX_BUFFER_LOCKS` (16) deep. A destroy unbinds its
  handle wherever bound, whether or not it names a resource. Viewports clip
  to the target in 64-bit arithmetic; pretransformed coordinates beyond 2^24
  pixels are refused (the setup's range); locks outside a level, a volume's
  front/back or a compressed block grid fail; creation and `reset` fail,
  keeping the previous buffers, when the back buffer cannot be created (0x0,
  beyond the caps, beyond the budget). A `reset` counts the old buffers'
  memory as free for the new ones, as D3D8 releases them first (batch 32:
  batch 31 created the new ones beside the old, so a 3840x2160 device,
  197.8 MiB of the default 256, could not reset to its own mode); the old
  buffers stay until both new ones exist, so a failed reset changes
  nothing. Only memory the caller passes a pointer to is the
  caller's to size (`Software.h` lists it).
- **Within a memory budget** (batch 31; decision 7 in section 3):
  `createSoftwareDevice`'s fourth argument, 256 MiB by default. Charged up
  front: a texture's level storage *and* every level's decoded texel cache
  (16 bytes a texel; built on first sampling, so charged at creation so that
  no draw can exceed the budget later), depth surfaces' 5 bytes a pixel,
  buffers' bytes plus 1 KiB, shaders' tokens, 256 bytes of bookkeeping per
  resource, 8 bytes per handle number issued (never reused). The default
  holds no 4096 x 4096 A8R8G8B8 texture with mipmaps (85 MiB of texels,
  341 MiB of cache): a device for that is given more. Outside the budget,
  bounded by constants: the draw scratch (4096 triangles transformed at a
  time, 2.5 MiB reserved with the device; batch 30's scratch was sized by
  the draw, 640 MiB for the caps' largest valid draw) and clipping's
  per-triangle polygons (at most 15 vertices). Every argument-derived
  allocation batch 30 had is now one of these: texture storage and caches,
  buffers, shader tokens (charged); draw scratch (constant); the handle
  tables (charged per number); lock state (a flag per level, a count per
  buffer); the recorder's copies, lock stacks and texture lock records
  (its copy budget, reserved with the copy, bounded by the target's live
  levels) and its record (its record budget). `stats()` counts
  `budgetRefusals` and `allocationFailures`. Since batch 32 every array is
  also held to PTRDIFF_MAX bytes before anything is allocated (with a budget
  near 2^64 the charge alone admitted a 0x60000000^2 depth surface, whose
  `std::vector` threw `std::length_error`), and every method boundary
  catches `std::exception`, not only `std::bad_alloc`.
- **What it does not do is counted**, never guessed: `stats()` has
  `unsupportedDraws` (points, lines, vertex or pixel shaders bound,
  non-solid fill) and `unsupportedStates` (vertex blending, `WRAPn`, point
  sprites, anisotropic/cubic filters). The tests assert both are zero for
  their scenes.
- **Caps** report no shaders, 4 simultaneous textures, 8 blend stages, cube
  and volume maps, bump mapping and `DOTPRODUCT3`, all 26 operations, point
  and linear min/mag/mip filtering without anisotropy (anisotropic would
  sample as linear and count as unsupported, and texturefilter.cpp chooses
  it when reported), any aspect ratio, `COLORWRITEENABLE`, no fullscreen
  gamma (the ramp is ignored), no N-patches, w fog; the adapter identity has
  vendor id 0, so `getChipset` classifies by caps.

`rb::Recorder` wraps any `rb::Device` and records every call as a line of
text: handles as creation-ordered integers, floats as bit patterns, the
bytes written into a locked resource as an FNV-1a 64 digest at unlock, the
bytes each draw reads as a digest (0 for a draw the device refuses, by the
same checks: since batch 31 exactly those bytes: its indices, then each
vertex it reads in order, the FVF's size of each, so neither the padding up
to the stride nor, for an indexed draw, the vertices of the minIndex /
vertexCount range that no index names; batch 30 digested the range, so
two scenes differing only in vertices drawn through out-of-range indices
had one digest), shader tokens up to their END and only for a shader the
target created, and for each draw a `DrawRecord` (type, counts, FVF, bound
textures, targets, stream, indices, the 256 render states and 8x32 stage
states, and a digest of the whole fixed-function state: transforms,
material, enabled lights, viewport, color and depth-stencil targets, shader
bindings, enabled clip planes). `hash()` digests the stream; `write()`
saves it (a new file: a link planted at the name is replaced, not written
through). It never read-locks the device it wraps and never asks it for
state per draw, so it can wrap a GPU backend: it keeps its own copy of every
buffer created through it (a buffer lock hands the caller the copy, the
unlock copies the locked range to the device's lock; locks nest, each
unlock ends the innermost; draws digest from the copies, never read-locking
a write-only dynamic buffer) and of the state set through it, taken from the
device once at construction and after each successful `reset` (D3D8's
defaults: nothing bound, the default lights). It does ask about the call it
records: each call's result, a locked texture's description and extent,
the targets and viewport after `setRenderTarget`, `destroyTexture` and
`reset`, the caps with the defaults (`Recorder.cpp` lists them). A
`DISCARD` lock zero-fills the locked range of the copy (a texture's
`DISCARD` lock its locked region) so whatever the device's memory held
never reaches a digest, and the unlock copies the zeros on, so the copy
keeps matching the device's bytes. A texture lock is the device's memory;
its digest reads what the caller left there. Its own memory is bounded
(`RecorderLimits`, batch 31): buffer copies within a copy budget (by
default the device default's 256 MiB, charged as the device charges
buffers), staged before the call is forwarded so that a copy the recorder
cannot make refuses the call with nothing created anywhere (beyond the
copy budget the call is forwarded, the target's own budget refuses it when
it is no larger, and a buffer the target creates anyway is destroyed
again, and unbound in the recorder's shadow as the destroy unbinds it in
the target: batch 32; batch 31's shadow kept a stream or index binding made
before the buffer existed); lines and draw records up to a record budget
(64 MiB), after which `truncated()` is set and `hash()`, a running digest,
still covers the whole stream. The copy is staged within the recorder's
own budget, not the target's: with the default `RecorderLimits` (256 MiB)
over a device of 16 MiB, a 217 MiB buffer is allocated and zero-filled as
a copy and freed again when the target refuses it (the batch 31 review's
measurement). That is within the recorder's bound, but wasted work and
memory: give the recorder the target's budget.

## 7. Tests

All `native_`-prefixed, registered with `RTS_BUILD_RENDER_BACKEND=ON`
(`Tests/Native/render_backend.cmake`); pins in
`Tests/Native/Data/render_backend_golden.txt` (`NAME IMAGE-HASH STREAM-HASH`).

- `native_render_backend` (`Tests/Native/render_backend.cpp`): 184 checks
  (the same number in every build: the one a sanitizer build cannot make,
  the address-space limit below, is printed as "skip" and counted; the
  test is given this document, `--doc`, and fails when the number here is
  not its own)
  with values worked out by hand: the deterministic math (against the C
  library, exact cases and edges, bit patterns at six arguments pinned);
  the top-left rule (a right triangle covers exactly the 10 pixels with x +
  y < 4; a quad split along either diagonal, drawn additively, covers the
  same pixels once each, with 12 pixel centers on the shared edge; a closed
  12-triangle fan), Gouraud and flat shading (the flat colour's vertex
  worked out for a strip of four triangles, two of them odd, and a fan of
  four: a strip triangle i takes vertex i, a fan triangle i vertex i + 1;
  the odd triangles keep the strip's winding), point and bilinear sampling
  (D3D9 texel mapping), DXT1 four- and three-color blocks and blocks whose
  palettes tell the SDK's rounding from truncation (DXT1, DXT5's eight- and
  six-alpha modes), the combiner (`ADD`, `MODULATE2X`, `COMPLEMENT`,
  `DOTPRODUCT3` alpha replication, `BLENDTEXTUREALPHA`), blending
  (including `BOTHSRCALPHA`/`BOTHINVSRCALPHA` overriding `DESTBLEND`), alpha
  test, depth order and write mask, stencil `INCR`/`EQUAL`, color write
  mask, culling, near-plane and behind-camera clipping, a user clip plane,
  directional lighting head-on and at 45 degrees, lighting without a normal
  (a red vertex color, no lights, ambient 0 gives black; a light's ambient
  term remains), linear vertex fog with a left- and a right-handed camera
  (eye z = 5 and -5 both give half fog), table fog on w (perspective) and on
  z (affine), specular-alpha fog for pretransformed vertices, mip level
  selection on 8x8/4x4/2x2 pixels, the 2D texture transform's third-row
  translation on `XYZ` vertices and its absence, with `TCI` generation's,
  on `XYZRHW` ones (the `PROJECTED` divide kept); the deterministic math's
  bit patterns, `cos` at the review's -39086.125 and bounded for huge
  arguments; twenty-eight hostile-argument cases (each runnable alone:
  `--hostile NAME`; batch 29's stride, primitive count, viewport, RHW range,
  volume lock, device size, indexed ranges, copy offsets, the recorder's
  digests; batch 30's `TTFF` counts, wrapping strides, render target
  formats, overlapping copies, `drawPrimitiveUP` unbinding, nested buffer
  locks, destroying a handle before it exists, padded strides, texture lock
  keys and `DISCARD | READONLY`, null pointers; batch 31's unterminated
  shader token arrays of 1 to 65,536 tokens in exact-size heap blocks,
  geometry digests of indices outside minIndex / vertexCount and of
  padding, the memory budget (4 GiB buffers, the caps' largest textures,
  extents of 2^32 - 1 under caps without limits, a 64 KiB budget, lock
  depth, a recorder copy budget below its target's, the record budget),
  draws across the 4096-triangle batches and the caps' largest valid draw,
  an allocation failure injected at each of a sequence's 69 allocations in
  turn by the test's own `operator new` (no exception escapes, no handle
  number consumed, the accounting back to its start), and the review's
  256 MiB `RLIMIT_AS` in a forked child (skipped under the sanitizers,
  where it cannot work; the injection covers them); batch 32's `def`
  instructions (`shader-def`: ps.1.1 `def c0, 0.9999999, ...`, a vs.1.1
  def holding 0x0000FFFF, a def cut by the length, a parameter token
  0x800FFFFE), arrays beyond PTRDIFF_MAX bytes under a budget of 2^64 - 1
  (`huge-arrays`), resets within the budget (`reset-budget`: 3840x2160 to
  its own mode, to 1920x1080 and back; a 1920x1080 device with 4 KiB to
  spare), the recorder's shadow after a buffer it undid (`memory-budget`),
  valid shaders refused for the budget digesting nothing, indexed digests
  through a base vertex (`indexed-digest`), and `large-draws` rewritten:
  strips, fans and lists of 4095, 4096, 4097, 8193 and 9000 triangles from
  user memory, a vertex buffer and an indexed buffer with a base, every
  vertex its own colour, blended `SRCALPHA`/`INVSRCALPHA` so the order
  shows, compared (image, pixels written, triangles rasterized and culled)
  with each triangle drawn alone by D3D8's rules (batch 31's version
  coloured one vertex in 7, a fan's one in 97, additively, and shared the
  strip's flat-colour rule with what it compared against: the review's
  mutants passed it)), which must neither
  trip ASan/UBSan nor draw; the recorder over a GPU-like target (`DISCARD` locks return a
  per-run pattern, write-only buffers refuse read locks: no read lock, the
  same stream from two patterns, the records after `reset` and
  `destroyShader`); the caps fields and the `SetVertexShader` codes; then a
  composite scene (perspective, two lights, a mipmapped bilinear R5G6B5
  checker from vertex and index buffers, fog, a stencil mask, a blended
  triangle through it, an alpha-tested cutout) rendered twice through the
  recorder (same image, same stream), its 4 draw records checked field by
  field, and its image and stream digests compared with the pins. Writes
  `composite.ppm` and `composite.stream.txt` to the build tree, after
  planting a symbolic and a hard link at those names: the victims must
  keep their contents.
- `native_render_backend_fuzz` (`render_backend_fuzz.cpp`, batch 30): 50
  seeds (1-50; `native_render_backend_fuzz_long`, label `long`, runs seeds
  51-300, `ctest_matrix.sh --long`) of 5000 calls of every `rb::Device`
  method with random and hostile arguments (splitmix64 per seed: the same
  calls everywhere), in lockstep on
  a bare software device and a `Recorder` over a second one. Checked: no
  ASan/UBSan report (the test sizes every pointer it passes as `Device.h`
  requires; user-pointer vertices are heap arrays of exactly the bytes a
  draw reads); at every draw the `DrawRecord` against the device's
  `SoftwareDevice::bindings()`, render and stage states, and geometry 0
  exactly when the device refused the draw; both devices' answers call by
  call, their stats after every call, their images at the end; a coverage
  floor per seed. It found an overflow in batch 30's own `cos`. Batch 31
  extended it: random
  shader token arrays (terminated or not, 1 to 65,537 tokens, exact-size
  heap blocks, prefixes, null arrays, counts beyond the maximum) against an
  independent parse in the test and the recorder's line; exact geometry
  digests (after 30% of the draws the device took, one byte of the vertex
  memory flipped and the draw repeated: the digest must change exactly when
  the byte lies in a vertex the draw reads); every seed under a 4 MiB
  budget with buffer sizes and (every fourth seed, caps without limits)
  texture extents up to 2^32 - 1, locks nested past the limit, strips over
  whole large buffers, both devices holding the same memory after every
  call, and the test's `operator new` flagging any allocation above 16 MiB.
  Batch 32: `def` instructions with floats that look like an END, a
  comment or a def, and parameter tokens with the low word 0xFFFE; half the
  indexed draws through a base vertex of 1-3 (the byte flips then check
  digests through the base); every fifth seed a recorder copy budget below
  the target's (both sides recorders with the same limits, the draw
  records still checked against the device); on every fourth seed a third
  device with a budget of 2^64 - 1 given depth surfaces of more than 2^61
  pixels and volumes of more than 2^59 texels (refused, nothing allocated,
  no exception). The default run prints, and with `--doc` (as ctest runs
  it) finds verbatim in this document, these two lines:

  ```
  fuzz: seeds 1..50, 250000 calls: 35341 draws (11211 with geometry, 26074 refused as invalid), 12821 triangles rasterized, 85454 pixels written, 4573 buffer and 649 texture locks granted, 37235 refused, 254 target switches
  fuzz: 979 shaders created, 3912 refused (3912 token arrays invalid); 649 creations refused by the budget; digests exact: 1791 bytes read changed the digest, 844 bytes not read left it (186 indexed draws naming vertices outside minIndex/vertexCount, 134 through a base vertex); 6 draws of a whole large buffer; 507 textures beyond PTRDIFF_MAX refused; 10 seeds with a copy budget below the target's, 492 buffers the recorder destroyed again
  ```

  `Tests/Native/tools/render_backend_mutants.py` builds the library with
  each of 32 single changes (the batch 31 review's mutants, every batch 31
  and batch 32 fix reverted alone) and runs both tests: every one is
  killed by `native_render_backend` itself except one documented as
  equivalent, most by the fuzz test as well (`headless-milestone.md`,
  batch 32, has the table). The default run takes about 1 s at -O2, 2.5 s
  with GCC ASan+UBSan at -O1 (2.2 s Clang); the matrix trees' times are in
  `headless-milestone.md`, batch 32.
- `native_render_backend_no_libm` (`render_backend_no_libm.sh`): `nm -u`
  over the library; any C library math function outside the IEEE-exact
  allowlist fails it. `native_render_backend_no_libm_self_test` runs it over
  a library calling transcendentals and passes only if it fails.
- `native_render_backend_d3d8_values` (`render_backend_d3d8_values.sh`):
  compiles `render_backend_d3d8_values.cpp` with `i686-w64-mingw32-g++
  -fsyntax-only`: `static_assert`s that every enumerator in `Types.h` equals
  its `<d3d8.h>` counterpart (and the filter caps bits, `FVF_RESERVED0`),
  that `Matrix4`, `Color4`, `Vec3`, `Viewport`, `Material`, `Light`, `Rect`,
  `Box` have the sizes *and field offsets* of their D3D8 structs, that no
  FVF bit is bit 0 and shader codes never equal FVF codes, and that the
  formats equal `WW3DFormat`/`WW3DZFormat`; then compiles it again with one
  wrong value and once more with one wrong offset added, each of which must
  fail. Skipped (77) without the cross compiler.
- `native_retail_zh_render`, `native_retail_generals_render` (label
  `retail`; `retail_render.sh`, isolated by bwrap like the other retail
  tests, the install's listing compared after the run, 77 without the
  install or bwrap): `Art/W3D/PMFireHydrt.W3D` (Zero Hour) and
  `PMFireHydrt2.W3D` (Generals) read from the archives through the engine's
  file system (`headless::Startup`), their mesh chunks parsed (52 vertices,
  26 triangles), their textures found as the game's loader finds them
  (`pmfirehydrt.dds` before the `.tga` the model names: DXT5, 32x32, 6
  levels; a `.dds` claiming more levels than its size has is capped at the
  chain) and uploaded block for block; drawn with W3D's conventions
  (right-handed camera, `D3DXMatrixPerspectiveFovRH`, V flipped as
  `meshmdlio.cpp` does, `CULL_CW` as `ShaderClass` sets). Checked: one
  indexed lit textured draw with 26 triangles, the texture's format, size
  and levels, 10 of 26 triangles culled and the culled image equal to the
  unculled one (front faces survive `CULL_CW`: with `CULL_CCW` instead, 4599
  pixels differ and the test fails, tried by hand in batch 28), the model
  covering more than 5% of the frame, and the pinned image and stream
  digests. Writes the PPM and the stream to a new directory below
  `retail_<game>_render_out` (`retail_output_dir`; older ones removed).
- `native_retail_{zh,generals}_render_links` (`retail_render_links_test.sh`,
  label `retail`): a symbolic and a hard link to files outside OUT planted
  at the model's output names in OUT, ROOT and OUT with spaces in their
  names, `RTS_HEADLESS_ISOLATION=off` and under bwrap: the victims keep
  their contents, the outputs are new plain files in a new directory.
- `native_retail_render_dds_levels`: the retail test's `.dds` reader and
  upload over a synthetic file claiming 10 levels for 4x4 (no install).

Updating a pin after a deliberate change: run the test executable with
`--update` (`native_render_backend_test --golden FILE --out DIR --update`;
`sh Tests/Native/retail_render.sh zh EXE ROOT FILE OUT --update`, which binds
the golden file writable and refuses one that is a link), look at the new
PPM, commit the line, and say in the commit why each pin moved (batch 29:
the DXT rounding moved both retail image pins; batch 30: the state digest's
depth-stencil target and shaders moved the three stream pins, the images
did not move; batch 31: indexed geometry digests of the vertices the
indices name moved the three stream pins, the images did not move; see
`headless-milestone.md`).

## 8. The first wiring step and its risk

**Step 1: compile `z_ww3d2` natively against D3D8 compatibility headers.**
(Done in batch 33 with the shim's real headers instead of stubs: section 9.
What follows is batch 29-30's measurement that planned it.)
Batch 28 promised "109 failures to 0" from a native `d3d8.h`; that was not
measured, and each unit stops at its *first* missing header, so it said
nothing about what follows. Batch 29 measured it with
`Tests/Native/tools/d3d8_stub_probe.py BUILD_DIR WORK [--stage N]
[--no-pch]`: every one of `z_ww3d2`'s 109 source units, `-fsyntax-only`
with the native flags of a configured tree and a generated stub include
directory, first errors classified. The stubs are measurement devices, not
a port. (Batch 29 counted 110: the 110th was CMake's precompiled-header
unit, `CMakeFiles/z_ww3d2.dir/cmake_pch.hxx.cxx`, which only includes the
PCH header and so "compiled" in every no-PCH stage and in stage 4; batch
30's probe leaves it out. `compile_coverage.py` excludes none of
`z_ww3d2`'s units, so batch 29's "109 plus the one it excludes for Miles"
was wrong too.)

| Stage: stub include directory | With the target's PCH | Without it |
| --- | ---: | ---: |
| 0: none (today) | 0 of 109 | 42 of 109 |
| 1: empty `d3d8.h`, `d3dx8.h`, `d3dx8core.h`, `d3dx8math.h`, `ddraw.h` | 0 | 42 |
| 2: real D3D8 declarations (MinGW's `d3d8types.h`/`d3d8caps.h`/`d3d8.h` behind a prelude of Win32 base types and COM macros), the port's `d3dx8math_compat.h`, the 9 D3DX functions | 0 | 44 |
| 3: 2 plus empty `windows.h`, `mmsystem.h`, `vfw.h`, `comutil.h` | 0 | 44 |
| 4: 3 plus `To_D3DMATRIX`/`To_Matrix4x4` declared and an empty `osdep.h` | **85** | **85** |

Measured in batch 30 in a GCC release tree (`linux-amd64-release`), a
default-options GCC debug tree and a Clang release tree (no PCH: stages 0,
2 and 4): the same numbers. Trees with `RTS_BUILD_OPTION_DEBUG` (the ASan
presets, GCC or Clang) give 83 at stage 4: two assertion bodies fail
there, `sphereobj.cpp:1673` (a `WWASSERT` casting a pointer to `int`: a
truncation on 64-bit debug builds) and `streakRender.cpp:1342` (MSVC's
`_finite` in a `DEBUG_ASSERTCRASH`). So the number depends on the
configuration, not the compiler.

What the stages show:

- `z_ww3d2`'s precompiled header (GeneralsMD's WW3D2/CMakeLists.txt:248)
  lists `dx8wrapper.h` and `<windows.h>`, so with the PCH every unit stops
  at `d3d8.h` first and at `windows.h` once that exists. Without it, 42
  units compile today: they never include D3D8 at all. The 109 were never
  109 D3D8 problems.
- Real D3D8 declarations alone gain 2 units: the units that use them stop
  next at the port's own text, `WWMath/matrix4.h` and `matrix3d.h`, which
  declare their `To_D3DMATRIX` / `To_Matrix4x4` conversions only under
  `#ifdef _WIN32` (and `matrix4.cpp` defines them there). A native D3D8
  header needs those guards widened (`defined(_WIN32) ||` the shim's macro:
  the Windows preprocessed text stays the same), and 12 units include a
  nonexistent `osdep.h` under EA's own `#ifdef _UNIX`, which native builds
  define.
- With both answered, **85 of 109** compile, PCH or not. The other 24 stop
  at, first error each:
  - five at gaps of the stubs themselves, which real headers fill:
    `d3d8types.h` included directly (`dx8wrapper.cpp`, `ww3d.cpp`, through
    `rddesc.h`; the stub provides `d3d8.h` only), `d3dx8tex.h`
    (`textureloader.cpp`), `D3DX_PI` (`pointgr.cpp`) and `D3DXMATRIX`
    multiplication (`sortingrenderer.cpp`), which the port's
    `d3dx8math_compat.h` standing in for `d3dx8math.h` lacks;
  - nineteen at what headers do not buy: GDI (`HFONT` in
    `render2dsentence.cpp` and `assetmgr.cpp`; the 2D text renderer draws
    glyphs with 17 GDI calls of 14 functions: `CreateFont`,
    `CreateCompatibleDC`, `CreateDIBSection`, `SelectObject`, `ExtTextOutW`,
    `GetTextExtentPoint32W`, `GetTextMetrics`, ...), DirectDraw's DDS caps
    (`DDSCAPS2_CUBEMAP` in `ddsfile.cpp`, which includes `<ddraw.h>`), the
    embedded browser (`dx8webbrowser.cpp`: `comip.h`), video capture
    (`FramGrab.cpp`: `windowsx.h`), the Miles SDK (`animatedsoundmgr.cpp`,
    `soundrobj.cpp`), `HIWORD` (`dx8caps.cpp`), `ZeroMemory` (3), MSVC CRT
    names (`_strdup` 3, `strupr` 2, `lstrcpy`, `lstrcpyn`), `osdep/osdep.h`
    (`meshmdlio.cpp`).

  These are first errors: what lies behind each is not measured.
- Not visible to `-fsyntax-only` with an empty `windows.h` (the bodies that
  call Win32 functions are among the 24 or would fail at link): the window
  management in `dx8wrapper.cpp` above the seam (`SetWindowPos` twice,
  `GetWindowLong`, `AdjustWindowRect`, `GetClientRect`,
  `MonitorFromWindow`/`GetMonitorInfo`, `GetDesktopWindow`: resizing and
  positioning the game window on mode changes) needs a platform answer
  (SDL3Window) behind a seam of its own, not the render backend's; and
  `LoadLibrary("D3D8.DLL")` / `GetProcAddress("Direct3DCreate8")` /
  `FreeLibrary` (dx8wrapper.cpp:296-316) become the shim's
  `Direct3DCreate8` returning the adapter.

So the progress measure for step 1 is the probe's stage 4 number with the
real headers instead of stubs: 85 of 109 with the stubs (83 with
`RTS_BUILD_OPTION_DEBUG`); real `d3d8types.h`, `d3dx8tex.h` and a complete
D3DX math header move the first errors of five more units, and what stops
them next is not measured. The nineteen others need GDI text rendering,
DDS parsing without DirectDraw, the browser and frame capture left out
natively (as the device layer's browser is), the Miles-based units out (as
in `compile_coverage.py`'s device code), `HIWORD`/`ZeroMemory` and CRT
compat names; the debug configuration adds the two assertion bodies.

**Step 2: implement the D3D8 classes over `rb::Device`** (batch 33 did the
adapter, tested by itself; the rest of this step is open: section 9; the adapter:
COM-style reference counts, `HRESULT`s, `D3DX` mip filtering, surface
conversion, cube and volume texture creation and shader assembly on the
CPU, `SetVertexShader(DWORD)` split by `setVertexShaderCode` with handles
encoded by `vertexShaderCode`, `D3DFORMAT` translated through
`formconv.cpp`'s tables, locks that stay valid across frames and threads),
link `z_ww3d2` into a native test, and render a W3D model through WW3D's
real path (`WW3DAssetManager`, `MeshClass`, `DX8MeshRenderer`) on the
software backend. Oracle: the same model, camera and light as
`native_retail_zh_render`, whose image is pinned now; the recorder's
`DrawRecord`s show what `ShaderClass` and `VertexMaterialClass` set, so a
mismatch is attributable.

Then the W3D device (terrain, water, shadows) over the same adapter, then
the GL backend behind the same `rb::Device`, compared against the software
backend under llvmpipe.

**Risk.**

- *Windows:* none from the headers and the adapter themselves: a separate
  include directory used only by native builds with the option on. The two
  `matrix4.h`/`matrix3d.h` guards and the `osdep.h` include are shared text:
  widening a `#ifdef _WIN32` to `#if defined(_WIN32) || ...` leaves the
  Windows preprocessed text and line numbers the same, which the `-E -P`
  comparison of all Windows units checks.
- *Semantic:* the adapter must reproduce D3D8 where the engine relies on
  undocumented or driver behavior: default states after `Reset`, lost
  default-pool resources (the engine's `DX8_CleanupHook` re-creates them;
  the software device never loses anything, so that path goes untested
  until a GPU backend can lose its context), dynamic buffer lock patterns
  (`DynamicVBAccessClass` relies on `NOOVERWRITE` appends), lock pointers
  the texture loader's thread writes through across frames (section 3,
  decision 6), and the shader version the caps report deciding which
  terrain and water paths run. `W3DTreeBuffer`'s vertex shader and
  W3DWater's pixel shaders must be checked for fixed-function fallbacks
  before the device code is wired; if a path has none, the backend needs a
  vs.1.1/ps.1.x translator (16 small shaders plus 4 assembled ones), which
  is real but bounded work.
- *64-bit and handles:* `DX8Wrapper` stores the FVF or a shader handle in
  one `DWORD` (`Vertex_Shader`, dx8wrapper.h:716-724), which is why shader
  handles must be encoded disjointly from FVF codes (section 3); the
  encoded codes fit 32 bits. Any place that stores a pointer in a `DWORD`
  shows up as a compile error in step 1.
- *Scale:* 23 files call the device directly; the adapter makes them
  compile unchanged, so their migration to `rb::Device` calls (option (d)'s
  "finish the seam" in source form, upstreamable, no-cost on Windows when
  the DX8 backend is a cast) can follow at any pace, or never.

## 9. The D3D8 compatibility shim (phase 3b, stage 1; batch 33)

`Core/Libraries/Source/RenderBackend/D3D8Shim`: Direct3D 8, D3DX and the
Win32 surface the renderer touches, for native builds, implemented over
`rb::Device`. New files only; built with `RTS_BUILD_RENDER_BACKEND` on (its
CMake, `D3D8Shim.cmake`, returns on `WIN32`), so no Windows unit sees any of
it (the `-E -P` comparison, `headless-milestone.md` batch 33).

### Wiring

- `rts_d3d8_shim` (static library) over `rts_render_backend`.
- At the end of the top-level configure (`cmake_language(DEFER)`: the
  renderer targets are defined after `Tests/Native`), the shim's `Include/`
  goes first (`BEFORE`) on `z_ww3d2` and `g_ww3d2`, so `<windows.h>`,
  `<d3d8.h>`, `<d3dx8*.h>`, `<ddraw.h>` and the rest resolve to the shim's.
- Where precompiled headers are off (the Clang presets), the shim's
  `windows.h` is force-included into those two targets: their units are
  written against a precompiled header that includes `<windows.h>`, and ten
  of them use Win32 / MSVC C runtime names (`HFONT`, `lstrcpy`, `_strdup`,
  `strupr`, `HKEY` in `WWLib/registry.h`) without including it. With a
  precompiled header nothing is forced (an `-include` before it would keep
  GCC from using it).
- Three units are left out natively (`HEADER_FILE_ONLY`, listed in
  `RTS_D3D8_SHIM_RENDERER_EXCLUDED`): `animatedsoundmgr.cpp` and
  `soundrobj.cpp` (they play sounds through WWAudio, i.e. the Miles SDK;
  natively the OpenAL device's job: a native `AnimatedSoundMgrClass` /
  `SoundRenderObjClass` over it is the plan, or no-op sound in the render
  library until then), and `dx8webbrowser.cpp` (Internet Explorer embedded
  through COM: `comutil.h`, `comip.h`, the EABrowserEngine type library; the
  device layer's `W3DWebBrowser` is likewise absent natively; the plan is a
  native `DX8WebBrowser` with no browser: `Initialize` false, `Update` and
  `Render` empty). Since batch 35: `animatedsoundmgr.cpp` is compiled
  (against empty WWAudio stand-ins), `DX8WebBrowser` and three more native
  units come from `RenderBackend/WW3D2Native`, and debug builds leave out
  `sphereobj.cpp` (section "The link of the renderer"). Upstream has since
  removed the embedded browser from every build (`dx8webbrowser.cpp`,
  `bwrender.cpp`, `W3DWebBrowser`), and the native `DX8WebBrowser` went with it.

### Headers

- `d3d8types.h`, `d3d8caps.h`, `d3d8.h`: every D3D8 name and value of the
  SDK (shader token encodings included), every interface method in the SDK's
  order (94 device methods besides `IUnknown`'s, 13 of `IDirect3D8`, and the
  resources'). `D3DFORMAT` keeps the SDK's values, FourCCs included (decision
  2, section 3). Checked by `native_d3d8_shim_values` against MinGW's
  `<d3d8.h>` / `<ddraw.h>`: 1044 values, field offsets and struct sizes, 12
  interface GUIDs; the shim defines every D3D8 name MinGW does, and 11
  names MinGW (Wine) lacks are DirectX 8.1 SDK names, listed in the test
  (`D3DSGR_*`, `D3DCURSOR_IMMEDIATE_UPDATE`, the `D3DSP_REPLICATE*`
  swizzles, ...). Wine's `*_FORCE_DWORD` sentinels of five enumerations are
  `0xffffffff`; the SDK's (and the shim's) `0x7fffffff`. The comparison found
  `D3DVSD_TOKENTYPEMASK` overflowing `int` as first written.
  `IDirect3DDevice8::ValidateDevice` has a second, non-virtual overload
  taking `unsigned long *` (Windows' `DWORD`): `dx8wrapper.cpp`'s snapshot
  logging passes one, which natively (`DWORD` 32 bits, `unsigned long` 64) is
  another type.
- `d3dx8.h`, `d3dx8math.h`, `d3dx8core.h`, `d3dx8tex.h`, `d3dx8mesh.h`:
  `D3DXMATRIX` derived from `D3DMATRIX` (as the SDK, so it passes where a
  `D3DMATRIX` is taken) with the SDK's C++ operators, `D3DXVECTOR2/3/4`, the
  matrix and vector functions the renderer and the W3D device call
  (`D3DXVec4Transform` / `D3DXVec4Dot` in `Utility/d3dx8math_compat.h`'s
  evaluation order), `D3DX_PI`, and the nine D3DX functions plus
  `D3DXCheckTextureRequirements`.
- The Win32 surface (`windows.h` and `D3D8Shim/Win32.h`, `WinBase.h`,
  `WinUser.h`, `WinGdi.h`; `mmsystem.h`, `windowsx.h`, `vfw.h`, `io.h`,
  `ddraw.h`): base types identical to `WWLib/bittype.h`'s and the port's
  compat headers' (`DWORD`/`ULONG` 32 bits, `LONG`/`HRESULT` `int32_t`,
  `LARGE_INTEGER` from `Utility/time_compat.h`), COM (`IUnknown`, GUIDs,
  `IID_IUnknown`), handle types. **Implemented** (inline, Windows
  semantics): `ZeroMemory` and friends, `HIWORD`/`LOWORD`/`MAKEFOURCC`/`RGB`,
  `lstrcpy`/`lstrcpyn`/`lstrcat`/`lstrlen`/`lstrcmp(i)`, `MulDiv` (rounded
  half away from zero, -1 on overflow), `GetFileAttributes`,
  `GetCurrentDirectory`, `SetRect`, `_access`, the MSVC names `_strdup`,
  `_strupr`/`strupr`, `_finite`, `GlobalAllocPtr`/`GlobalFreePtr`; and in the
  library `LoadLibrary`/`GetProcAddress`/`FreeLibrary`: the name `D3D8.DLL`
  (any case, any directory) is the shim, whose `Direct3DCreate8` is the
  shim's (DX8Wrapper::Init's lookup); other names go to `dlopen`/`dlsym` as
  `Utility/dynlib_compat.h` does. **Declared only** in batch 33, **defined
  since batch 35** (below, "The link of the renderer"): the window calls of
  `dx8wrapper.cpp` (`SetWindowPos`, `GetWindowLong`, `AdjustWindowRect`,
  `GetClientRect`, `MonitorFromWindow`, `GetMonitorInfo`, `GetDesktopWindow`,
  `GetDC`, `ReleaseDC`), the GDI text calls of `render2dsentence.cpp` and
  `SetDeviceGammaRamp`, the AVIFile calls of `FramGrab.cpp`. Declared only
  since batch 35, for the W3D device layer (input, the cursor, a thread: the
  platform layer's): `GetAsyncKeyState`, `SetCursor`, `GetCursorPos`,
  `ScreenToClient`, `CreateThread`, `CloseHandle`. `DbgHelpGuard.h` is the same class, empty (no
  `dbghelp.dll` natively; `Dependencies/DbgHelp` is Windows-only). `osdep.h`
  and `osdep/osdep.h` (EA's Unix port header, included under `#ifdef _UNIX`,
  never shipped) are empty.
- `D3D8Shim/WWMathD3D.h`, included by `d3d8types.h`: WWMath's
  `To_D3DMATRIX` / `To_D3DXMATRIX` / `To_Matrix4x4` declarations exactly as
  `matrix4.h` / `matrix3d.h` have them, which declare them only under
  `#ifdef _WIN32` while `dx8wrapper.h` calls them in inline functions. This
  answers the probe's stage 4 without touching the shared headers; their
  definitions are still `_WIN32`-only (link, below).

### The adapter

`Source/`: `IDirect3D8` (`Direct3D8.cpp`), `IDirect3DDevice8`
(`Device8.cpp`), textures (2D, cube, volume), surfaces, volumes, vertex and
index buffers and additional swap chains (`Resources8.cpp`), formats
(`Formats.cpp`), D3DX (`D3DX8.cpp`, `D3DXAssemble.cpp`), the dynamic
library calls (`Win32.cpp`). `D3D8Shim/Shim.h` is its own interface:
`setConfig` (the `rb::Device` factory, by default software devices with a
budget of half the host's available memory within 1 GiB and 12 GiB, below;
the adapter's display modes; the adapter device's
size) and `backendOf(device)` for tests. Semantics (D3D8's documentation;
Wine 9.0's d3d8 and its tests, which its test bot runs on Windows, where the
documentation is silent or where batch 34 checked a review finding: the
source says which):

- **Return codes.** `D3DERR_INVALIDCALL` for invalid arguments, with no state
  changed and out pointers nulled; `D3DERR_NOTAVAILABLE` for what the
  backend cannot do (a REF device, multisampling, a format or usage
  `CheckDeviceFormat` refuses, depth textures); `D3DERR_OUTOFVIDEOMEMORY`
  whenever the backend refuses a creation (its budget or a failed
  allocation), a shader included (its tokens passed the backend's own
  parse first), and for a resource over `Config::maxResourceBytes` (below),
  in every pool: `DX8Wrapper::_Create_DX8_Texture` frees
  unused textures and retries on that code only (`E_OUTOFMEMORY` only when
  the shim's own allocation fails); `D3DERR_NOTFOUND` from
  `GetDepthStencilSurface` with none bound and from private data;
  `D3DERR_MOREDATA`; `D3DERR_DEVICELOST` from a `Reset` refused for live
  resources and `D3DERR_DEVICENOTRESET` from `TestCooperativeLevel` after
  any failed `Reset`. A resource of another device is `D3DERR_INVALIDCALL`
  everywhere one is passed (`SetTexture`, `UpdateTexture`,
  `SetStreamSource`, `SetIndices`, `SetRenderTarget`, `CopyRects`,
  `GetFrontBuffer`, `SetCursorProperties`), refused before any state
  changes: bound, it could outlive its device. **No exception leaves the
  API** (batch 34b): every D3DX function, and every D3D8 method that
  allocates (the creations, `Reset`, `SetTransform` / `MultiplyTransform`
  of `D3DTS_WORLDMATRIX(n)`, shader creation, the first `GetSurfaceLevel` /
  `GetCubeMapSurface` / `GetVolumeLevel`, `SetPrivateData`,
  `SetPaletteEntries`, `Clear` with rectangles, `GetFrontBuffer`), runs
  inside `guarded()` (`Objects.h`), which turns `std::bad_alloc` and
  `std::length_error` into `E_OUTOFMEMORY` (another `std::exception` into
  `D3DERR_INVALIDCALL`); what a failed call made is destroyed (a backend
  buffer, texture or shader whose object was not made; a half-constructed
  resource gives back its device reference and default-pool count in
  `~ResourceCore`; `Device8`'s constructor references its `IDirect3D8`
  last and holds the implicit surfaces in `unique_ptr`; `Reset` makes the
  automatic depth surface's object before it changes anything), so a
  failure leaves no reference, count, lock or backend resource behind.
  `native_d3d8_shim_inject` fails every allocation of 55 such paths in turn
  and checks exactly that (batch 33/34 said this of D3DX only, and it did
  not hold: Fable 5.2's review of batch 34 found the leaks). Batch 35's
  Win32 calls (below), written beside 34b, did not keep the rule; since the
  merge they do (a null handle or `AVIERR_MEMORY`, nothing left behind; the
  AVI writer allocates only before a call's first write), and seven more
  scenarios check them: 62 paths, 703 allocations.
- **Reference counts.** Objects start at one; `AddRef`/`Release` return the
  application's count, never including bindings (Wine's `test_refcount`:
  `SetTexture`, `SetStreamSource`, `SetIndices` leave it unchanged and the
  `Release` of a buffer only the device binds returns 0; a `Release` past 0
  returns 0); a resource holds its device while the application holds the
  resource, the device its `IDirect3D8`; a texture's surfaces and a volume
  texture's volumes are parts whose counts are the container's. The device
  keeps what it binds (textures, streams, indices, an explicit render target
  or depth surface) alive with an internal binding reference until unbound,
  so a bound resource the application released to 0 is destroyed at the
  unbind (`DX8Wrapper::Release_Device` unbinds "to release the reference
  count"); a `Get*` of it references it (and its device) again. Binding
  references do not keep the device alive: a device released with resources
  still bound goes and releases them. The implicit back buffer and depth
  surface belong to the device. `Get*` methods add a reference.
- **Private data.** `D3DSPD_IUNKNOWN` takes the interface pointer itself as
  the data, `sizeof(IUnknown *)` as the size (Wine's `test_private_data`),
  referenced before the tag's old data is released; a failed set keeps the
  old data; an unknown tag is `D3DERR_NOTFOUND` whatever the size pointer;
  a texture and each of its levels keep their own. An entry leaves the store
  before its object is released (`FreePrivateData`, a replacing
  `SetPrivateData`, the store's destruction), and nothing of the store is
  touched after the release: it may destroy the store (a level surface
  holding its own texture) or free another tag (batch 34b).
- **CreateDevice / Reset.** Exactly one vertex processing flag (hardware or
  mixed only with `D3DDEVCAPS_HWTRANSFORMANDLIGHT`); `BackBufferCount` 0-3
  (0 written back as 1), the swap effect, no multisampling, known flags;
  windowed: no refresh rate or presentation interval, the desktop's format or
  its alpha variant (`D3DFMT_UNKNOWN` written back as the desktop's), a size
  (natively there is no window whose client area a 0 size would mean);
  fullscreen: a configured mode, and a window. `Reset` (Wine's `test_reset`):
  invalid parameters are `D3DERR_INVALIDCALL`; it fails with
  `D3DERR_DEVICELOST` while the application holds an explicit
  `D3DPOOL_DEFAULT` resource (an additional swap chain included) or a
  reference to, or a lock of, the back buffer or the automatic depth surface;
  default-pool resources only bound do not block it. Either failure leaves
  the device needing a reset (`DEVICENOTRESET`, `Present` `DEVICELOST`).
  The shim refuses before it releases a binding or resets the backend, so
  nothing the application can still reach is freed (Windows drops the state
  even on a failed reset; nothing the engine does can tell). A successful one
  unbinds everything, restores D3D8's default states and the shim-kept
  state (lights, material, clip planes, shader constants, world matrices,
  clip status), closes an open scene, and takes the back buffer's
  lockability from the new flags. Display formats have no alpha: a
  backend's `A8R8G8B8` screen is an `X8R8G8B8` display mode.
- **Defaults.** After `CreateDevice` and `Reset`: the 77 render states and
  8 x 27 stage states of D3D8's defaults (checked by hand-worked tables in
  `native_d3d8_shim`), identity transforms, a zero material, no light set
  (`GetLight` refuses; `LightEnable` of an unset light sets D3D8's default
  white directional light along +z). `D3DRS_POSITIONORDER` (cubic) and
  `D3DRS_NORMALORDER` (linear) have no default in `rb::Device`, and
  `D3DRS_POINTSIZE_MAX`'s is the caps' `MaxPointSize` in D3D8 (wined3d's
  default: the device's limit) where the software device starts at 64: the
  shim answers these until they are set, issuing no backend call of its own
  (the backend clamps points with its 64 until then; it draws none).
  `D3DRS_POINTSIZE_MIN` is 0, the backend's: Wine's d3d8 sets 0 at creation
  and reset and its stateblock test expects 0.
- **Locks.** `D3DPOOL_DEFAULT` textures lock only when dynamic, render
  targets only when created lockable, the back buffer only with
  `D3DPRESENTFLAG_LOCKABLE_BACKBUFFER`; a level once at a time; buffer locks
  nest. Rectangles (Wine's `test_lockrect_invalid`): a 2D texture's level
  does not validate them (an empty, inverted or overhanging rectangle locks
  at its top left) and unlocking it unlocked is `D3D_OK`; image surfaces,
  render targets and cube faces refuse invalid ones and a failed lock zeroes
  `D3DLOCKED_RECT`; a buffer or surface unlock without a lock is
  `D3DERR_INVALIDCALL` (Wine answers `D3D_OK` for buffers; no Wine test pins
  it). The shim refuses, for memory safety, a 2D rectangle whose span would
  reach outside the level's memory (D3D8 hands out a pointer there). The
  pointer stays valid until the unlock (decision 6). `D3DUSAGE_DYNAMIC`
  excludes `D3DPOOL_MANAGED` for buffers as for textures.
- **Streams.** D3D8 has 16 (Wine bounds the index by its 16): a null buffer
  is accepted on each, with no backend call where the backend has no such
  stream (`DX8Wrapper::Apply_Render_State_Changes` unbinds stream 1 on every
  vertex buffer change; WWDEBUG's `DX8CALL` asserts on any failure); a buffer
  only on the backend's streams (`rb::MAX_STREAMS` 1). Unbinding keeps the
  stride `GetStreamSource` reports (Wine's `test_set_stream_source`).
- **Draws** are checked with `Source/Validation.h`'s rules (shared with the
  backend) before they are forwarded: an invalid one returns
  `D3DERR_INVALIDCALL` and is not issued; indexed draws' indices are not read
  (no read locks of possibly write-only buffers: the backend checks each
  indexed vertex itself). `DrawPrimitiveUP` unbinds stream 0 (and returns the
  binding's reference).
- **Shaders.** `SetVertexShader`'s DWORD is split with `vertexShaderCode`
  (handles have bit 0 set: never an FVF); token arrays are measured to their
  END tokens with `Validation.h`'s parse (D3D8's trust, at that one place) and
  passed with their lengths; copies are kept for the `Get*Function` /
  `Get*Declaration` calls; constants are kept for their getters.
- **Formats** translate through `formconv.cpp`'s tables (checked by
  `native_d3d8_shim_formconv` against `formconv.cpp` itself, compiled
  natively against the shim: 297 conversions); a `D3DFORMAT` without an
  `rb::Format` is not available (`CheckDeviceFormat`) and not creatable
  (`D3DERR_INVALIDCALL`), as decision 2 said.
- **Caps.** `D3DCAPS8` from `rb::Caps` field by field (`fillCaps`, which
  says where each comes from); no power-of-two restriction; `CursorCaps` 0
  (the cursor is the platform layer's).
- **D3DX.** Creation applies `D3DXCheckTextureRequirements` (default sizes,
  the caps' limits, the full chain for `D3DX_DEFAULT` and a larger count
  clamped to the chain, which `MIP_LEVELS_n` on small textures relies on, the closest supported
  format: alpha kept, bump formats among themselves); filtering and surface
  conversion decode through rb's codecs and encode every `rb::Format` but the
  palettized ones (DXT by bounding-box endpoints; DXT1's three-color mode for
  blocks with alpha below one half); `POINT` samples the nearest texel, the
  other filters average each footprint; color keys become transparent black;
  `D3DXCreateTextureFromFileExA` reads `.dds` (DXT1-5, the uncompressed
  formats by their masks, the levels a file holds) and `.tga` (8/16/24/32
  bits, uncompressed or run-length), backslashes as separators. A file's
  claims are checked before anything is allocated for them: level sizes in
  64 bits, saturating (`levelBytes`), against what the file holds; a `.tga`'s
  pixels against its bytes (run-length: 128 pixels per packet of 1 + bpp
  bytes at most); images larger than the caps' maximum texture size are
  refused (D3DX scales them down; refusing bounds the decode, and no engine
  texture is larger: the largest in the archives is 1024 x 1024); files over
  512 MiB are refused by their size before anything is read; a `.dds`
  FourCC is compared as an integer before it becomes a `D3DFORMAT` (values
  from 0x80000000 lie outside the enumeration). `D3DXAssembleShader`
  assembles ps.1.0-1.4 and
  vs.1.0-1.1 (the D3D8 opcode set, registers, write masks, `_sat` and shifts,
  source modifiers and swizzles, co-issue, comments, `c[n]`) and validates
  before encoding: register numbers (never narrowed) and ranges per version,
  destination classes, empty write masks, `def` (constants, no modifier),
  one shift and one `_sat`, the modifiers a version has, and each source's
  class per instruction, operand and version (batch 34b; the D3D8 pixel
  shader reference): ps.1.0-1.3 texture address instructions read a `t`
  register numbered below their destination (`texm3x3spec`'s eye-ray a
  constant), with no modifier but `_bx2`; ps.1.4's `texld` reads `t`, or `r`
  in phase 2, `texcrd` reads `t`, with the selectors `.xyz` / `.xyw` and
  `_dz` / `_dw`; ps.1.4 arithmetic reads `r` and `c`, `v` only in phase 2
  (all of a shader without `phase`), never `t`. Swizzles of two or three
  components replicate their last (`.xy` is x y y y, as the retail
  `wave.vso` encodes it; `.xyz` x y z z). The file's header lists what is
  not accepted (macros, relative addressing). Checked: the engine's four
  run-time shaders (one token by token), a table of 43 sources (refused and
  accepted, hand-worked tokens), a fuzz of their mutations (every answer
  `D3D_OK` or `D3DXERR_INVALIDDATA`, every assembled shader through the
  shim's token parse), and `native_retail_d3d8_shim_shaders`: all 18
  compiled `.pso` / `.vso` of both installs' archives pass the shim's token
  parse, and the 17 engine `.nvp` / `.nvv` sources with a compiled
  counterpart and no relative addressing assemble, preprocessed, to the
  retail tokens word for word (`Trees.nvv`'s `c[a0.x + 8]` is not
  compared). D3DX's own encoder and filters differ in the low bits; nothing
  pinned depends on them. D3DX's cube requirements take the smaller of the
  clamped sizes (within both of the caps' limits).
- **The memory budget** (batch 34b; `D3D8Shim/Budget.h`). A software
  device's budget is 50% of the memory the host has available when the
  device is created (`/proc/meminfo`'s `MemAvailable`), at least 1 GiB, at
  most the 12 GiB ceiling (`Config::softwareBudget`); the ceiling when the
  available memory is not known or `Config::budgetPercent` is 0; the
  environment's `RTS_D3D8_SHIM_BUDGET_MIB` overrides it. And no single
  resource is larger than `Config::maxResourceBytes`, 256 MiB (a buffer's
  bytes, a texture's or surface's level storage over every face and level),
  refused with `D3DERR_OUTOFVIDEOMEMORY` before the backend is asked: the
  engine's largest buffers hold 65535 vertices (WW3D2's counts are 16-bit)
  of at most the caps' 256-byte stride, 16 MiB; the largest texture the caps
  allow holds 85.3 MiB. Why: the budget bounds charges, not memory taken;
  level storage and whole buffers are allocated and zero-filled at creation,
  so with a fixed 12 GiB `CreateVertexBuffer(0xffffffff)` zero-filled 4 GiB,
  and a host with less free memory had the process killed rather than
  answered `D3DERR_OUTOFVIDEOMEMORY`, which the engine handles (it frees
  unused textures and retries). The trade: a host with less than twice the
  footprint available holds a subset of the textures at once. The
  software device charges every level's 16-byte-a-texel cache at creation
  (about 21 bytes a texel for a chain, whatever the format), so 1 GiB (batch
  33's default) held 38 managed 1024 x 1024 A8R8G8B8 chains. Measured
  (`native_retail_{zh,generals}_texture_footprint`, every texture of the
  retail archives, `Art/Textures` and `Art/Terrain`, created as the shim
  creates them: full chains, managed): Zero Hour with its Generals base
  archives 7153 textures, 8377 MiB; Generals 3982, 6278 MiB; the largest
  texture 1024 x 1024. A map loads a subset (its drawables and the templates
  marked `PRELOAD`); a per-map figure needs the engine's map load and was
  not measured. Every texture at once fits in the 12 GiB ceiling with 47% to
  spare; under the policy every texture at once needs 16.4 GiB available for
  Zero Hour and 12.3 GiB for Generals (the footprint tests check this with
  `softwareBudgetFor` itself; a host with 10.3 GiB available gets 5.2 GiB).
  Not counted by the footprint tests: power-of-two rounding of textures
  whose sides are not powers of two (+172 MiB for Zero Hour, the review's
  figure) and the textures outside `Art/Textures` and `Art/Terrain` (189
  localized and map textures, +586 MiB). A level's cache is built only when
  it is first sampled or read.
- **Linker names.** `LoadLibraryA`/`GetProcAddress`/`FreeLibrary` live in
  namespace `d3d8shim_win32` (using-declarations bring them in) and the D3DX
  math classes and functions in inline namespace `d3d8shim_math`: their
  linker names differ from `Utility/dynlib_compat.h`'s inline functions and
  `Utility/d3dx8math_compat.h`'s classes of the same source names (batch
  33's shared them: a link of the engine with the shim would have merged
  them silently), and a unit including both of a pair does not compile
  (`native_d3d8_shim_clash`).

**Coverage.** Of the 52 `IDirect3DDevice8` methods the engine calls, 52 are
implemented with the semantics above (the three cursor methods validate and
keep state; drawing the cursor is the platform's). Of all 94: 83 have
bodies, two of which always answer what D3D8 answers for a feature the
device lacks: `GetRasterStatus` always `D3DERR_INVALIDCALL` (no
`D3DCAPS_READ_SCANLINE`), `GetInfo` always `S_FALSE` (no information
queries); the other 11 return `D3DERR_INVALIDCALL` and are listed as not
provided (no caller in the engine): the six state block methods, the three
patch methods, `ProcessVertices` (only under `PRE_TRANSFORM_VERTEX`) and
`DrawIndexedPrimitiveUP` (`rb::Device` has no indexed user-pointer draw).
Of `IDirect3D8`'s 13 methods, all 13 (the 11 the engine calls with full
semantics; `RegisterSoftwareDevice` answers `D3DERR_NOTAVAILABLE`,
`GetAdapterMonitor` null). The resources' methods: all, `AddDirtyRect` /
`AddDirtyBox` / `PreLoad` accepted without effect. D3DX: the 9 functions
and `D3DXCheckTextureRequirements`.

**Tests** (all `native_`, with the option on; Tests/Native/d3d8_shim.cmake):
`native_d3d8_shim` (the unit checks, hand-worked: the entry points; the
adapter queries; `CreateDevice`'s parameter rules; the default render and
stage states, transforms, material, lights after creation and `Reset`; the
setters and getters of the fixed-function state; resource creation rules,
reference counts with and without bindings, private data (Wine's cases);
resources of another device; streams; budget refusals; locks and lock
rectangles (Wine's cases); `Reset` (Wine's `test_reset` cases), render
targets, copies, clears, the front buffer; shaders and draw validation;
swap chains; D3DX creation, filtering, conversion, file loading with hostile
headers and allocation failures; the assembler (its operand table and fuzz);
the budget policy and the per-resource cap; the Win32 helpers `MulDiv`
and `lstrcpyn`; and the checks the mutation runs asked for (batch 34's and
Fable 5.2's 70 mutants of batch 34). Not every
method's every return code: a method is covered where a check names it, and
`Tests/Native/tools/d3d8_shim_mutants.py` measures what the checks see),
`native_d3d8_shim_composite` (section 7's composite scene issued as D3D8
calls through the shim over a recorded software device: the pinned image,
and the pinned command stream once the one `setIndices #0` D3D8 requires
before releasing a bound index buffer is removed: for that scene, the shim
adds and drops no backend call), `native_d3d8_shim_wrapper` (DX8Wrapper's
call sequence, Init to Shutdown with a Reset between two frames and the
stream-1 unbinds `Apply_Render_State_Changes` issues, drawing a triangle
that covers exactly the 800 pixels the top-left rule gives),
`native_d3d8_shim_inject` (every creation path, and every other call that
allocates, 55 scenarios, with each allocation failing in turn through
`Tests/Native/alloc_inject.h`, a reusable harness replacing the test's
operator new: out-of-memory codes, no exception out of the API, nothing
left referenced, counted, allocated or held by the backend, `Reset` still
possible), `native_d3d8_shim_values`, `native_d3d8_shim_formconv`,
`native_d3d8_shim_clash` (above), `native_d3d8_shim_z_ww3d2` / `_g_ww3d2`
(below); with retail data, `native_retail_{zh,generals}_texture_footprint`
and `native_retail_d3d8_shim_shaders`.
No pin changed.

**Backend calls of the shim's own.** Beyond forwarding, the shim issues
backend calls in these places only: `LightEnable` of a light never set
(`setLight` with D3D8's default light first); `Reset` and the device's
destruction (unbinding textures, stream 0, indices, the render target and
depth surface: `setTexture`/`setStreamSource`/`setIndices` with null,
`setRenderTarget` back to the implicit buffers; destroying shaders);
`GetFrontBuffer` (`readPixels` of the back buffer and a lock and unlock of
the destination); D3DX (the creations, locks and unlocks its work takes,
through the public interfaces). It drops: draws `Validation.h` refuses (`D3DERR_INVALIDCALL`, not issued), a
null stream binding on a stream the backend lacks, and every call it
refuses for its arguments (another device's resources, invalid states,
`Reset` refusals). Its own answers without backend calls: the N-patch
orders' and `POINTSIZE_MAX`'s defaults, lights, the material, clip planes,
shader constants, world matrices 1-255, clip status, palettes, the gamma
ramp, the cursor.

### What compiles (measured)

`d3d8_stub_probe.py` at stage 0 in trees configured with the option (the
shim on the units' own command lines), `-fsyntax-only` per unit; and a real
build of both libraries:

| Configuration | `z_ww3d2` (Zero Hour) | `g_ww3d2` (Generals) |
| --- | --- | --- |
| Before (06e25d135): no `d3d8.h` | 0 of 109 (42 without the PCH) | 0 of 108 (43 without the PCH) |
| Batch 29's stubs, stage 4 | 85 (83 debug) | not measured |
| GCC release (`linux-amd64-release`), PCH | **106 of 109**, 3 excluded | **105 of 108**, 3 excluded |
| GCC debug ASan, PCH | 105 of 109, 3 excluded | 104 of 108, 3 excluded |
| Clang debug ASan, no PCH | 105 of 109, 3 excluded | 104 of 108, 3 excluded |

In the release configuration both static libraries build (`-c`: the
two `libww3d2.a`, 106 objects for Zero Hour and 105 for Generals, every unit
but the three excluded; batch 33 said 216 units, which was wrong). The one remaining failure, debug configurations
only, is engine text: `sphereobj.cpp:1673`,
`WWASSERT(((int)out) == ((int)(tri_poly + face_ct)))`, casts pointers to
`int`, an error on any 64-bit target (GCC: "loses precision"; Clang: "cast
from pointer to smaller type"). No header can answer it; the fix is a
source change (`WWASSERT(out == tri_poly + face_ct)`, the same condition
for every pointer the assertion can see), which changes Windows text and is
therefore an upstream change, not this stage's. Batch 29's stage 4 listed
`streakRender.cpp`'s `_finite` as the other debug failure: the shim's MSVC
names answer it. `native_d3d8_shim_z_ww3d2` / `_g_ww3d2` pin this outcome
unit by unit (`Tests/Native/Data/d3d8_shim_ww3d2_expected.txt`).

**What a link of the renderer lacked in batch 33** (measured on the
release tree's Zero Hour `libww3d2.a`: its undefined symbols minus what it,
the shim, the backend, WWLib, WWMath, WWDebug, the core libraries and the
C/C++ runtimes define): 47 symbols, in seven groups, each with its plan
(batch 35 closed them all: the next subsection):

| Group | Symbols | Plan |
| --- | --- | --- |
| Window management (`dx8wrapper.cpp` above the seam) | 9: `SetWindowPos`, `GetWindowLongA`, `AdjustWindowRect`, `GetClientRect`, `MonitorFromWindow`, `GetMonitorInfoA`, `GetDesktopWindow`, `GetDC`, `ReleaseDC` | the platform layer (SDL3Window) behind the shim's declarations, or a native resize seam |
| GDI text and gamma (`render2dsentence.cpp`, `dx8wrapper.cpp`) | 12: `CreateFontA`, `CreateCompatibleDC`, `CreateDIBSection`, `SelectObject`, `DeleteObject`, `DeleteDC`, `GetTextMetricsA`, `GetTextExtentPoint32W`, `ExtTextOutW`, `SetBkColor`, `SetTextColor`, `SetDeviceGammaRamp` | a glyph rasterizer behind the GDI calls (stb_truetype is fetched with stb for every build: `cmake/stb.cmake`; no font file is in the tree); the gamma ramp to the platform |
| Video for Windows (`FramGrab.cpp`, movie capture) | 8 `AVIFile*` / `AVIStream*` | a native `FrameGrabClass` writing raw frames, or the unit excluded |
| The excluded units' classes | `AnimatedSoundMgrClass` (4), `DX8WebBrowser::Update`/`Render` | native replacements (above) |
| `RegistryClass` (WWLib's `registry.cpp`, Windows-only natively) | 6 | the native registry the engine already has, or an INI-backed `RegistryClass` |
| The W3D memory pool | 3: `createW3DMemPool`, `allocateFromW3DMemPool`, `freeFromW3DMemPool` | defined by the game engine (`GameMemory.cpp`; WWStub's `wwallocstub.cpp` for tools): resolved when linked with it |
| WWMath's D3D conversions | `To_D3DMATRIX`, `To_Matrix4x4` | `matrix4.cpp` / `matrix3d.cpp` define them under `#ifdef _WIN32`: widen those guards (`defined(_WIN32) \|\| defined(RTS_D3D8_SHIM)`, the same Windows text; prove with `-E -P`) or a native unit with their bodies |

### The link of the renderer (batch 35)

All 47 symbols are closed; `native_ww3d2_link_{zh,generals}` link each
library whole (`$<LINK_LIBRARY:WHOLE_ARCHIVE>`) with the shim, WWLib,
WWMath, WWDebug, the core libraries and WWStub's W3D pool, and check the
native units through the renderer's own classes (`ww3d2_link.cpp`):

| Group | Closed by |
| --- | --- |
| WWMath's conversions (3) | `RenderBackend/WW3D2Native/WWMathD3D.cpp`: the `_WIN32`-only bodies of `matrix4.cpp` / `matrix3d.cpp`, compiled into the renderer natively (the shared sources unchanged) |
| The W3D memory pool (3) | the game engine (`GameMemory.cpp`) where the engine is linked; WWStub's `wwallocstub.cpp` otherwise |
| `RegistryClass` (6) | `WW3D2Native/Registry.cpp`: a process registry with `registry.cpp`'s rules (types, defaults, `Set_Read_Only`, buffer sizes, case, parent keys, the registry's size limits); persisted when `RTS_REGISTRY_FILE` names a file, in a versioned format of its own (escaped fields, hex binaries), rewritten by a new file renamed over the old one; without it, in memory (deterministic tests). `Save_Registry` / `Load_Registry` keep `registry.cpp`'s INI. Batch 35's INI backing (`RTS_REGISTRY_INI`) crashed on an INI with no section and lost or altered values: replaced in batch 35b |
| The excluded units (6) | `animatedsoundmgr.cpp` is no longer excluded: it compiles unchanged against empty `WWAudio/WWAudio.h` / `AudibleSound.h` stand-ins (`WW3D2Native/AudioStandIns`, `-iquote` for that unit only), since it plays sounds only through `SoundLibraryBridgeClass`; `WW3D2Native/DX8WebBrowser.cpp`: no browser (`Initialize` false). `soundrobj.cpp` and `dx8webbrowser.cpp` stay out |
| Video for Windows (8) | `D3D8Shim/Source/Vfw.cpp`: an uncompressed AVI writer (FrameGrabClass's failure path frees a pointer it never set, so the calls must succeed) |
| Window management (9) | `D3D8Shim/Source/WinUser.cpp` over windows `d3d8shim::createWindow` makes (`D3D8Shim/Window.h`): no non-client area, one monitor of the adapter's mode |
| GDI text and gamma (12) | `D3D8Shim/Source/WinGdi.cpp` and `BitmapFont.cpp`: memory DCs, fonts, 24/32-bit DIB sections, text by a built-in 5 x 9 bitmap font scaled by whole pixels with binary coverage (deterministic, no font file; not GDI's Arial: a TrueType rasterizer over a font file is the real client's step); the gamma ramp kept for the platform layer |

In debug builds (`RTS_BUILD_OPTION_DEBUG`) `sphereobj.cpp` is left out too
(its pointer-to-int `WWASSERT`), and `WW3D2Native/SphereLoaderDebug.cpp`
gives the asset manager a sphere loader that refuses sphere prototypes; the
unit count is the same in every configuration (113 / 112: the four
WW3D2Native units, the stand-in empty in release). The renderer libraries
are built with `-fno-strict-aliasing` natively, as the MinGW builds are:
`DX8Wrapper::Set_Light_Environment` stores a `Vector3` through a reference
into a `D3DLIGHT8`, which GCC -O2 dropped (since batch 35b every native
unit, `cmake/compilers.cmake`).

### The real renderer over the shim (batch 35)

`native_retail_{zh,generals}_ww3d2_render` (`Tests/Native/ww3d2_render.cpp`)
run the engine's own sequence: `WW3D::Init` on a shim window,
`Set_Render_Device(0, 128, 128, 32, windowed)` (the shim's factory gives a
recorded software device), `WW3DAssetManager::Create_Render_Obj` of the
retail fire hydrant through W3DFileSystem over the engine's archive file
system, a `SimpleSceneClass` with a directional light, a `CameraClass`
(the synthetic render's view, built with square roots only),
`Begin_Render` / `Render` / `End_Render` (Present), a read-back. The same
model is rendered the synthetic way (`retail_render.cpp`, built a second
time as a library) in the same process and compared: draws, render and
stage states, transforms, lights and material, the streams by command, the
images. `headless-milestone.md`, batch 35, has the tables; in short: the
same single draw (26 triangles, the same FVF), identical statistics and
silhouette, the view within 9.5e-7 and the projection identical; 6 render
and 7 stage states differ at the draw, of which only stage 0's `MIPFILTER`
(WW3D's default POINT against the synthetic LINEAR) changes pixels: 1109
pixels (Zero Hour; Generals 1119) by at most 30 (45) per channel, and a
second frame with WW3D's trilinear filter equals the synthetic image
exactly in both games. New pins `retail_{zh,generals}_ww3d2_*` hold the
default-filter frame; the tests check, independently of them, the draws,
the texture's format, the culling, the silhouette, the texture's colours,
the light, the clear colour and the trilinear equality. Since the merge
of batches 35/35b after 34b the test's device takes the budget the shim's
own factory gives (`softwareBudgetNow`: batch 34b's share of the available
memory; before, the 12 GiB ceiling regardless of the host), and
`native_retail_zh_ww3d2_render_floor` runs it at the policy's 1 GiB floor
(`RTS_D3D8_SHIM_BUDGET_MIB=1024`), so one run does not depend on the host.

What the first run exposed was not in the shim or the backend but in
64-bit engine code the headless engine never ran: `ddsfile.h`'s 124-byte
DDS header holding a `void *` (every `.dds` rejected), WWLib's
`ObjectPoolClass` placing objects over half of its 8-byte block link, the
strict-aliasing store above, `ThreadClass`'s native abort on the texture
loader's priority, WWLib's `Buffer` deleting a `void *`; and one shim
header gap (`d3dx8math.h`). Batch 35 made each fix native-only text that
preprocessed to the Windows tokens and line numbers (`#ifdef _WIN32` and a
`#line` after the `#endif`); batch 35b replaced those edits by native
shadows (below), the engine files upstream's again.

### The W3D device layer (batch 35, measured)

`d3d8_stub_probe.py --shim` measures `z_gameenginedevice` and
`g_gameenginedevice` (103 units each, not built natively) against the shim;
`native_d3d8_shim_{z,g}_gameenginedevice` pin it
(`Tests/Native/Data/w3d_device_expected.txt`). At first 86 of 103 compiled
(W3DDevice 82 of 93); now 96 of 103 in release, debug and no-PCH trees.
Done because cheap: `d3dx8math.h` includes `d3dx8.h` as the SDK's does; the
process heap, `GetLocalTime`, the interlocked pointer exchanges and
`CreateDirectory` inline; `IsIconic` and `GetModuleFileName` defined; a
types-only `dinput.h`; the input, cursor and thread names declared only
(above). Left, by class: W3DWebBrowser (COM/ATL: no browser natively),
MilesAudioManager (the OpenAL device's), and the five Win32Device units
(Win32GameEngine, Win32LocalFileSystem, Win32OSDisplay, Win32DIKeyboard,
Win32Mouse: the headless, SDL3 and Std devices' jobs). The link of the
device layer is not measured.

### Native shadows (batch 35b)

Engine files a Windows build compiles stay upstream's text; where natively
they need a 64-bit fix, the native build compiles a derived copy
(`Core/Libraries/Source/NativeShadow/NativeShadow.cmake`, included by the
top level when not WIN32). At configure time each patched file is written
to `BUILD/native_shadow/...` with its patch (`patches/NAME.old` replaced by
`NAME.new`, line for line, so native line numbers are the originals';
`NAME.append` at the end), with the closure of same-directory files that
include a shadowed file by bare name (a quoted include looks in the
includer's directory first, and every one of these files is `#pragma once`,
so a shadow directory first on the include path alone is not enough). A
deferred pass puts each shadow directory just before its original on every
target and swaps the shadow `.cpp` files into the targets' sources; a
compile definition carries a hash of the shadow set, so a change of the set
compiles everything again (Ninja's dependency log does not see a header
newly shadowed earlier on the include path).

| Original | Fix | Closure |
| --- | --- | --- |
| `WWLib/mempool.h` | `ObjectPoolClass`'s objects after the block's link pointer | `SLNODE.h`, `SLIST.h`, `multilist.h`, `slnode.cpp`, `multilist.cpp` |
| `WWLib/buff.cpp` | `Buffer` deletes the char array, not a `void *` | |
| `WWLib/TARGA.h` | the Targa 2.0 footer's and extension's 32-bit fields (`int`, sizes asserted 18 / 26 / 495) | `TARGA.cpp`, `tgatodxt.cpp` |
| `WWMath/wwmath.h` | `Is_Valid_Float` / `Is_Valid_Double` read the value's own bytes | 68 WWMath files |
| `WW3D2/FramGrab.cpp` | `ConvertFrame`: 32-bit pixels, rows 0 to height - 1 | |
| `<game>/WW3D2/ddsfile.h` | the DDS header's 32-bit `lpSurface` slot (124 bytes asserted) | `ddsfile.cpp` |
| `<game>/W3DDevice/GameClient/W3DGameClient.h` (batch 37) | the SDL3 keyboard and mouse instead of DirectInput's and W3DMouse (`TheWin32Mouse` declared only) | |
| `GameEngine/Source/Common/System/GameMemoryNull.cpp` (batch 37) | the nothrow forms of the replaced `operator new` / `delete` (appended) | |

Checks: configure fails when a patch's text does not occur as declared;
`native_shadow_sources` when a patched original's SHA-256 is not the one
recorded (`Tests/Native/Data/native_shadow.txt`: look at the patch, then
record) or any object depends on a shadowed original. The originals equal
`origin/main` (but `wwmath.h`, which carries the port's earlier changes).
A 64-bit Windows build would compile the originals; none is configured.

### Where the design was wrong or incomplete (with evidence)

- **Batch 35: "stb_truetype is not in the tree"** (corrected in batch 35b):
  it is, with stb (`cmake/stb.cmake` fetches the pinned stb repository for
  every build). What is missing is a font file (none in the tree) and, for
  the image tests, text that needs none: the GDI calls draw a built-in
  bitmap font. The real client: stb_truetype over a freely licensed
  Arial-metric font shipped as data (Liberation Sans, OFL).
- **Batch 35: "the excluded units' classes need native replacements".**
  `animatedsoundmgr.cpp` needs none: it uses nothing of WWAudio but its
  headers' names, so it compiles unchanged against empty stand-ins.
- **Batch 35: the renderer's 64-bit readiness.** Batch 33 measured that the
  units compile; running them found 64-bit layout bugs in engine text no
  compile check sees (`ddsfile.h`, `mempool.h`, `buff.cpp`) and an aliasing
  assumption only MSVC (and the MinGW builds' flag) honour.

- **Depth textures.** Section 1 lists "depth textures for shadow maps
  (`Set_Shadow_Map`)" and section 4 marks render targets with "separate
  depth-stencil surfaces and depth textures (shadow maps)" as done by the
  reference backend. It is not: the software device samples a depth surface
  as unbound (`SoftwareDevice.cpp`, `sampleStage`: `if (!t ||
  t->isDepth)`), and `createTexture` makes depth surfaces only. The shim
  answers `D3DERR_NOTAVAILABLE` for `D3DUSAGE_DEPTHSTENCIL` textures
  (`CheckDeviceFormat` and `CreateTexture`), which
  `DX8Wrapper::_Create_DX8_ZTexture` handles (a null `ZTextureClass`): the
  shadow-map path is off. A backend that samples depth (GL: depth textures
  with compare off) needs `rb::Device` to say so.
- **Copies of cube faces and volumes.** `rb::Device::copyTexture` has no
  face (and copies 2D levels): `CopyRects` from or to a cube face and
  `UpdateTexture` of cube or volume textures are refused by the shim. The
  engine's calls (`missingtexture.cpp`, `W3DSmudge.cpp`'s `CopyRects`,
  `_Update_Texture`) are 2D; a face argument is the fix if one is not.
- **Getters.** `rb::Device` has none for lights, the material, clip planes
  or shader constants (D3D8 has `Get*` for all): the shim keeps copies. Fine
  for one adapter; a recorder replaying a stream into another device does not
  see them.
- **Defaults.** `rb::Device` gives no default for `D3DRS_POSITIONORDER` /
  `D3DRS_NORMALORDER` (D3D8: cubic, linear) and starts `D3DRS_POINTSIZE_MAX`
  at 64 where D3D8 starts at the caps' `MaxPointSize`: the shim answers
  them. `D3DRS_POINTSIZE_MIN` (batch 33: open) is 0, the backend's, as
  Wine's d3d8 sets it at creation and reset. Changing the backend's defaults
  would move the stream pins; a GPU backend should start `POINTSIZE_MAX` at
  its caps' value.
- **Reference counts and Reset (batch 33).** Batch 33 counted bindings in
  the reference count and refused `Reset` for live default-pool resources
  with `D3DERR_INVALIDCALL` while letting it free a back buffer the
  application held (and had locked); Wine's tests, run on Windows, say
  otherwise (above).
- **The memory budget (batch 33).** "1 GiB, room for the game's textures"
  was not measured: the retail archives charge 8377 MiB (above).
- **One back buffer.** `BackBufferCount` 2-3 (DX8Wrapper asks for 2
  fullscreen) presents one buffer: `GetBackBuffer(1)` is the same surface.
  Nothing in the engine renders into a chain buffer other than the current.
- **Windows' `DWORD` is `unsigned long`.** Code passing an `unsigned long *`
  where D3D8 takes `DWORD *` compiles on Windows only; the shim adds an
  overload where the engine does it (`ValidateDevice`). The W3D device may
  have more (unmeasured).

### Risks

- **Windows:** none found: batch 33 and 34 changed no Windows-visible
  file; batch 35 changed four engine files with `#line` directives, which
  batch 35b took out again: `mempool.h`, `buff.cpp` and both `ddsfile.h` are
  upstream's text, the native build compiling derived copies ("Native
  shadows" below); `thread.cpp`'s change stays inside its native-only
  branch with that branch's line count. The `-E -P` comparison of all 2035
  units of both MinGW trees is the check either way.
- **Native shadows drift** (batch 35b): a shadow is the original's text
  with a patch, generated at every configure, so an upstream change to a
  patched file either still takes the patch (configure succeeds, and
  `native_shadow_sources` fails until its recorded hash is renewed after a
  look) or does not (configure fails). The copied closure files follow
  their originals automatically. A 64-bit *Windows* build would compile the
  originals with their bugs: none is configured (`cmake/mingw.cmake`
  refuses x86_64), and the shadows are keyed on not WIN32.
- **The declared-only Win32 functions** (batch 35: input, cursor, a thread)
  make W3D device units compile that cannot link yet; the device layer's
  link names them. Nothing calls them in a test.
- **Engine-text undefined behaviour left in place** (batch 35): WWLib's
  `List<T>` sentinel downcasts and `DX8MeshRendererClass`'s static
  destruction order, suppressed by type for the renderer tests
  (`Tests/Native/Data/ubsan_ww3d2.supp`): a new vptr finding of those types
  elsewhere in those tests would be suppressed too. Since batch 35b the
  entries are the three exact mangled names (`11GenericNode`,
  `21GenericMultiListClass`, `11VectorClassI7Vector3E`), each needed in the
  GCC ASan tree; this Clang's `-fsanitize=undefined` has no vptr check.
- **Type-based aliasing:** batch 35 gave `-fno-strict-aliasing` to the
  renderer only; the same type punning is in game logic and common code
  (ScriptActions' `Coord3D` as `Vector3`, `Common/Dict.h`, `Network.cpp`,
  `wwmath.h`). Since batch 35b every native unit has it
  (`cmake/compilers.cmake`; `native_strict_aliasing_flags`); the CRC pins
  did not move.
- **`windows.h` beside `Utility/dynlib_compat.h`, `d3dx8math.h` beside
  `Utility/d3dx8math_compat.h`:** batch 33's shim defined `GetProcAddress`
  and `FreeLibrary` with the mangled names of `dynlib_compat.h`'s inline
  ones (strong in `Win32.cpp`, so a link of `ScriptEngine.cpp`'s objects
  with the shim would have silently used the shim's), and `D3DXMATRIX` /
  `D3DXVECTOR4` / `D3DXVec4Transform` / `D3DXVec4Dot` with those of
  `d3dx8math_compat.h`'s different classes (`BezierSegment.h`); a unit
  including `windows.h` and `dynlib_compat.h` compiled in either order.
  Batch 34 gave the shim's names their own namespaces (above): the linker
  names differ and a unit including both of a pair fails to compile
  (`native_d3d8_shim_clash`). What remains: a W3D device unit that needs
  both (it cannot compile) must take one; `BezierSegment.h` and
  `ScriptEngine.cpp` are in the game engine, which does not get the shim.
- **Draw validation stricter than a retail runtime:** the shim checks every
  draw with `Validation.h`'s rules (vertex and index ranges against the
  buffers, strides, primitive counts) and drops a draw it refuses
  (`D3DERR_INVALIDCALL`), where a retail runtime with hardware vertex
  processing may draw it (the debug runtime refuses it); a draw the game
  issues slightly out of range would be missing from the image rather than
  drawn. The backend counts refused draws (`invalidDraws`): a run of the real
  renderer should report them.
- **Semantics checked against Wine, not Windows:** no D3D8 runtime was run.
  Batch 34 checked the reviews' findings against Wine 9.0's d3d8 sources
  and tests (read-only: `test_reset`, `test_refcount`, `test_private_data`,
  `test_set_stream_source`, `test_lockrect_invalid`, `test_resource_access`,
  wined3d's state defaults), which Wine's test bot runs on Windows; the rest
  is the documentation's. Strictness (locks of default-pool textures, draw
  validation) could refuse something the Windows runtime tolerates; a run of
  the real `DX8Wrapper` over the shim is the check.
- **The budget is a share of the host, not free:** half the available
  memory, at most 12 GiB of charges (batch 34b): a host short of memory
  holds a subset of the textures at once and relies on the engine's
  free-and-retry on `D3DERR_OUTOFVIDEOMEMORY`. Driven by hand through the
  real `DX8Wrapper` (the hydrant test with `RTS_D3D8_SHIM_BUDGET_MIB`, after
  the merge of batch 35): 4 MiB still renders the pinned frame; at 1 MiB
  `_Create_DX8_Texture` gets the code, frees unused textures, retries, gets
  it again and ends in `DX8_ErrorCode`'s assertion (a 64 x 64 texture): the
  engine's retry only helps when unused textures hold the memory, and a
  second refusal is fatal in debug builds, as on Windows. No test pins
  that path; a long game could build caches for every
  texture it samples (up to the archives' 8 GiB). A GPU backend holds textures on the GPU; for the software
  device, charging caches when built rather than at creation is the
  backend's design question (it charges up front so a draw cannot exceed the
  budget later).

### Next step (recommended)

Batch 33/34's next step is done (batch 35). Next: build the W3D device
units natively as a library over the shim and the linked renderer (the
browser out, a native `W3DGameClient` creating the SDL3 keyboard and mouse,
the declared-only input / cursor / thread calls answered by the platform
layer), measure its link as batch 35 measured WW3D2's, and draw a retail
map's terrain and objects through `W3DDisplay` against the software
device. Before the real client: a TrueType rasterizer behind the GDI
calls, the texture filter from GlobalData. In parallel: review batches 33
to 35b.

Batch 36, the first real backend (OpenGL 3.3 core, section 5), was written
on its own side branch (`t3/opengl-render-backend`) in parallel with
batches 35/35b and merged after them (batch 36b); it is section 11.

## 10. Verified and not verified

The merge of batches 36c and 37 (`headless-milestone.md`, "Batches 36c and
37 merged"): only documents conflicted; batch 37's paths checked against
36c's rules (nothing reaches GL on a lost device, draws and clears into a
locked target refused): the shim's GL window test requires the frame drawn
on a lost device to reach neither GL nor the window, the WW3D2 window test
and the map frame no draw lost or refused into a locked target; the matrix
and the Windows `-E -P` on the merged code (that record).

Batch 37 (section 12; `headless-milestone.md`, batch 37): the real
DX8Wrapper frame on GL against the software device through a mirror (the
software pins unchanged, the stream equal, the image within a measured
tolerance, llvmpipe pinned); the shim's SDL3 / GL window (present, resizes
both ways, reset, a lost context recovered by the engine's own path); the
W3D device layer natively and a retail map drawn by W3DDisplay, checked for
structure; ten hand mutants of the new code killed; the matrix and the
Windows `-E -P` (batch 37's record). Not verified: a display, input, the
map frame against the software device or Windows, a resized window's image
on a real display, a real driver reset.

Batch 36b (section 11, "Review fixes"; `headless-milestone.md`, batch 36b):
the merge of 35/35b into the GL branch built and tested before any change;
each review finding's fix by a check that fails before it (on the old
device code, or that code with only a test hook); `MAXMIPLEVEL`, `SetLOD`,
the cube clamp, power-0 specular and buffer-unlock deferral against Wine's
source; the GL device's generator and device by mutation (137 mutants, 128
killed, 9 documented equivalent); random scenes image against image (400
in the long run); the hardware drivers' failures classified (rounding
only); the TSan suppressions shown not to hide a planted race on texel
storage; every tree's matrix and the Windows `-E -P` (batch 36b's record).
Not verified: a display, Windows or Direct3D 8 (Wine read, not run), a
real driver reset, whole-buffer uploads of non-managed buffers (not done).

Batch 36 (section 11): the GL backend against the software device on
llvmpipe (every scene within its documented tolerance, the composite's
command stream equal, 2.2 million lockstep answers equal in the long run),
in the GCC ASan+UBSan tree as well; the hardware drivers here run the same
suite with more rounding differences. Not verified: a display, a Windows or
D3D8 run, performance.

The merge of batches 35 and 35b after batch 34b (`headless-milestone.md`,
"Batches 35 and 35b merged after 34b"): every tree's `--long` matrix, the
Windows `-E -P` of all 2035 units against 34b's tip, both mutation
scripts' patterns (`--check`), the real renderer under 34b's budget policy
(and at its floor), 34b's no-exception rule on 35's Win32 calls (seven
injection scenarios), the `win32`-mode shim mutants and the WW3D2Native
mutants end to end. Not rerun: the shim's other 155 mutants (their code
unchanged; their patterns checked).

Batch 35b (section 9, "Native shadows"; `headless-milestone.md`, batch
35b): each review finding's fix by a check that fails before it; the
registry across process lifetimes and hostile backing files; the shadows'
drift and dependency checks shown to fail; `-fno-strict-aliasing` on every
native unit with no CRC pin moved (every tree's `--long` matrix); the
Targa, `FrameGrabClass` and `Is_Valid_*` fixes, retail `.tga` textures
through WW3D's loader; Registry.cpp, WWMathD3D.cpp and the shim's Win32
additions by mutation (61 mutants, all killed); the Windows `-E -P` of all
units. Not verified: the device probe's real signal death (simulated), the
real client's text (stb_truetype: decided, not done), any GPU or Windows
capture.

Batch 35 (section 9): both renderer libraries linked whole natively (0
undefined symbols); the real `DX8Wrapper` sequence over the shim on the
retail fire hydrant in GCC -O2 and GCC debug ASan+UBSan trees (no
assertion), compared with the synthetic render draw by draw and pixel by
pixel (exactly equal with WW3D's trilinear filter); each engine fix by a
check that fails before it; the shim's Win32 additions by 26 mutants; the
W3D device layer's compile measured in release, debug and no-PCH trees; the
Windows `-E -P` of all units unchanged (tokens and line numbers). Not
verified: the W3D device layer's link, any map or more than one model, the
game's text rendering (a bitmap font stands in), the input / cursor /
thread calls (declared only), `Registry.cpp`'s and `WWMathD3D.cpp`'s
tests by mutation, any GPU or Windows capture.

Batch 34b (section 9): Fable 5.2's and Astra's review fixes for batch 34,
each with a check that fails before it: allocation failures in every
creation path (`native_d3d8_shim_inject`), private data's release order,
the `.dds` FourCC, the hostile files and the other mutants the review found
surviving, the assembler's operand rules against the 18 retail compiled
shaders and their sources, the budget policy and the per-resource cap; the
mutation run over 158 mutants (Fable's 70 included). Not checked: any D3D8
runtime; the budget policy on a host short of memory with the real engine;
the ps.1.4 selector encodings against Microsoft's assembler (chosen by the
rule the retail `wave.vso` shows for vertex shaders).

Batch 34 (section 9): the review fixes, each with a check that fails
before it; the shim's mutation run (`d3d8_shim_mutants.py`); the retail
texture footprint. Not checked: TSan on the shim (none of its tests is
labelled `thread`: the shim is single-threaded as D3D8's
`D3DCREATE_MULTITHREADED`-less devices are, apart from locks held across
frames, decision 6), and any D3D8 runtime.

Verified in batch 33 (section 9): the shim's tests in the matrix trees; its
header values, offsets and GUIDs against MinGW's; its format tables against
`formconv.cpp` compiled natively; the renderer's units compiled against it
(release: both libraries built with `-c`) in GCC release, GCC debug ASan and
Clang debug ASan trees; the composite scene through it equal to the pinned
image and (but for one D3D8-required unbind) the pinned stream; the Windows
`-E -P` of all units unchanged. Not verified for the shim: any D3D8 runtime
(no Windows run: return codes and defaults are the documentation's and
Wine's as remembered), a link of the renderer, the real `DX8Wrapper` (its
call sequence is replayed by hand), the W3D device's units against it.

Verified (batches 28-32): everything in section 7 passes in the matrix trees
(GCC ASan+UBSan, Clang ASan+UBSan, GCC -O2; the image and stream pins are
the same in all three; the counts are in `headless-milestone.md`); the D3D8
values, sizes and offsets against MinGW's `<d3d8.h>`; the retail tests over
the Steam installs, isolated, the installs unchanged; the library's C
library math by its symbols (the IEEE-exact allowlist); each batch 29,
30, 31 and 32 fix by a check that fails on the code before it (listed in
`headless-milestone.md`, batches 29-32), and since batch 32 the tests'
strength by the mutant script (section 7); `cos` against `cosl` over every
float with |x| <= 1.6e6. Section 1 is `d3d8_usage.py`'s output, section 8's
table `d3d8_stub_probe.py`'s; the texture loader's cross-thread locks were
read in the source, not run.

Not verified: anything on a GPU; any comparison of the software backend's
images with real Direct3D 8 output (no Windows run, no D3D8 reference
rasterizer here): the rules in section 4 come from the D3D8 documentation as
remembered, Wine's and DXVK's d3d8 as remembered, and from what the tests
pin, and a GPU backend compared with a Windows capture is the real check
(in particular: w- versus z-based table fog for pretransformed vertices,
where the documentation and Wine differ, the DXT palette rounding hardware
uses, the specular non-local view vector, the unbound-stage answer and
`ZBIAS`'s unit); arm64 and macOS images (no transcendental libm is involved any more, but
nothing was run there); performance; shaders; the adapter and everything of
section 8 beyond the probe.

## 11. The OpenGL 3.3 core backend (phase 3c; batch 36, review fixes batches 36b and 36c)

`Core/Libraries/Source/RenderBackend/GL` (`rts_render_backend_gl`) and
`Include/RenderBackend/GL.h`: `rb::createGLDevice(width, height, caps,
budget, options)` gives an `rb::GLDevice`, the whole `rb::Device` interface
on an OpenGL 3.3 core context created through SDL3. Behind the new option
`RTS_BUILD_RENDER_BACKEND_GL` (off by default; `GL/GL.cmake` refuses it
without `RTS_BUILD_RENDER_BACKEND` and on `WIN32`, and needs the SDL3 CMake
package). New files, `RenderBackend.cmake`'s include of `GL/GL.cmake`,
Tests/Native and docs only: no Windows unit sees any of it.

### Contexts on this machine (measured, 2026-11-18)

Nothing had to be installed. With SDL 3.4.18's **offscreen** video driver
(EGL pbuffers; `SDL_VIDEO_DRIVER=offscreen`) a GL 3.3 core context is
created on each of: NVIDIA's driver (RTX 3090, 615.78.08: GL 3.3.0 as
requested), Mesa 26.2.5's radeonsi (the Ryzen 9950X3D's integrated GPU, GL
4.6 core, with `__EGL_VENDOR_LIBRARY_FILENAMES` naming glvnd's Mesa vendor
file), **llvmpipe** (LLVM 23.1.3, GL 4.6 core: that file plus
`LIBGL_ALWAYS_SOFTWARE=1`) and softpipe (GL 3.3, `GALLIUM_DRIVER=softpipe`).
SDL's **dummy** driver has no GL ("OpenGL support is either not configured
in SDL or not available"). Mesa prints "Not allowed to force software
rendering when API explicitly selects a hardware device" when SDL's EGL
setup asks for a device first; the context is llvmpipe all the same
(`GL_RENDERER` says so, and the test prints it). The tests use llvmpipe
through the offscreen driver: they set those variables unless already set
(`--any-driver` keeps the environment's choice). No `glxinfo`/`eglinfo` is
installed (mesa-utils, not needed). On a machine without a GL context the
test exits 77 saying why; what to install there: SDL3 and Mesa's EGL and
llvmpipe with glvnd (Arch: `sdl3 mesa libglvnd`; Debian/Ubuntu:
`libsdl3-dev libegl1 libegl-mesa0 libgl1-mesa-dri`).

### How it works

- **What is decided on the CPU is the software device's decision**, code
  for code (`GLDevice.cpp` follows `SoftwareDevice.cpp` method by method):
  `Validation.h`'s draw and shader-token checks, creation rules, handle
  numbers (creation order, never reused), D3D8's default states (also
  `POINTSIZE_MAX` 64, so that recorded streams compare equal), lock rules,
  what a destroy unbinds, `reset`'s transactional buffers, and the memory
  budget's charges (`textureCharge` is the software device's: level storage
  plus 16 bytes a texel, which here hold GL's copy instead of a decoded
  cache): the same calls are refused, the same budget refusals happen.
- **Storage.** Every texture level and buffer keeps CPU storage in its rb
  format: what a lock hands out, valid until the unlock across frames and
  threads (section 3, decision 6). A level the CPU wrote is uploaded when GL
  next reads or writes it (not while locked: the texture loader's thread may
  still be writing); a render target GL drew into is read back when the CPU
  next reads it (a lock, a copy, `readPixels`), in the target's own bits.
  A buffer's closed locks accumulate a dirty range (`DISCARD` an orphaning:
  the whole CPU copy, D3D8 leaving the rest undefined, the CPU copy keeping
  it as the software device does), uploaded when the last outstanding lock
  closes (never while one is outstanding: its bytes may still be written,
  perhaps on another thread; Wine likewise "delays loading the buffer until
  everything is unmapped") or when a draw reads the buffer. A draw from a
  buffer with locks outstanding draws its bytes as they are, on both
  backends (D3D8: undefined; Wine draws the mapped buffer): GL uploads the
  locked ranges first, and with the index buffer locked both backends copy
  the draw's indices once and check and draw that copy, so a write through
  a lock (READONLY ones too) never makes either fetch outside the vertex
  buffer. A `DISCARD` lock of a region of a render target reads the target
  back (the rest is kept); of the whole level it does not. An upload or
  read-back GL refuses (an error after it) keeps the level or range dirty
  and fails what needed it: the draw is not issued, the lock, copy or
  `readPixels` fails, `present()` keeps the last frame
  (`stats().transferFailures`).
- **Texels.** Textures are uploaded as the software device decodes them
  (`Texels.cpp`: bit replication, so every value is n / 255) into RGBA8, the
  signed bump formats into RGBA32F; A8R8G8B8 and X8R8G8B8 as they are (BGRA,
  alpha swizzled to 1 for X8). DXT goes to GL compressed (S3TC) when the
  driver has it (`DxtUpload::Auto`, the default; the hardware's palette
  rounding then applies) or decoded (`DxtUpload::Decode`, the software
  device's palettes exactly). Render targets keep their format in GL (RGBA8,
  RGB565, RGB5_A1, RGBA4: blending and read-back see the bits D3D8 stores;
  probed at creation, RGBA8 through the codecs where a driver cannot render
  them); formats without alpha keep it at 1 (written as 1, masked from
  draws), as `DESTALPHA` reads it.
- **Conventions.** GL's window y equals D3D's screen y: row 0 of every target
  is D3D's top row, as in the CPU storage, so textures, read-back and
  render-to-texture need no flip. The GL viewport is the whole target; the
  generated vertex program maps D3D's viewport itself and the scissor is
  D3D's viewport within the target (`viewportRect`), so any 32-bit viewport
  maps as the software device maps it. Screen positions are **snapped to
  1/16 pixel** in the vertex program (the software device's `snap16`, D3D8-era
  hardware's precision) and moved half a pixel to GL's centres; with that,
  llvmpipe's top-left rule covers exactly the software device's pixels.
  `ARB_clip_control` is used for D3D's 0..1 depth only
  (`GL_LOWER_LEFT, GL_ZERO_TO_ONE`; without it the program maps z to -w..w):
  with `GL_UPPER_LEFT` Mesa's rasterizer gives the pixel centres on a top
  edge away (measured: the right triangle lost its 4 top-row pixels), so the
  y flip stays the program's. Culling by D3D's winding (`CULL_CCW` culls
  negative screen areas: GL's back faces with `glFrontFace(GL_CCW)`); flat
  shading from D3D's vertex (`GL_FIRST_VERTEX_CONVENTION`: a list's or
  strip's first, a fan's second).
- **The fixed-function pipeline in GLSL** (`GLShaderGen.cpp`), from a
  `ProgramKey` of everything that changes code (the FVF, pretransformed or
  not, lighting with the enabled lights' types, the four material sources as
  resolved by `COLORVERTEX` and the FVF's colours, local viewer, specular,
  `NORMALIZENORMALS`, fog table and vertex modes, range fog, an affine
  projection, the enabled clip planes, flat shading, the alpha test's
  function, `ZBIAS`, points, point scale and sprites, and per active stage
  the colour and alpha operations, the six arguments with their modifiers,
  `RESULTARG`, the bound texture's type, the coordinate source, `TTFF` count,
  `PROJECTED` and the filter bits: `FILTER_MAG_SPLIT`, magnified pixels
  through a second sampler, and `FILTER_ANISOTROPIC`, minified pixels
  through `textureGrad`); programs are cached by the key's bytes. Every section 4
  row: FVF fetch (D3DCOLOR as BGRA bytes, coordinate sets padded (u, 1, 0, 0)
  / (u, v, 1, 0) / (u, v, w, 1)); `v * World * View * Projection` and the
  normal matrix computed on the CPU as the software device computes them;
  D3D8 lighting per vertex (directional, point with range and attenuation,
  spot with theta / phi / falloff, `detmath::cos` of the cone angles on the
  CPU; specular with the half vector; lighting without a normal); `TCI`
  generation and texture matrices for untransformed vertices only; vertex fog
  on |z| or the range, the specular alpha otherwise; the 8-stage combiner
  with all 26 operations, `TEMP`, `DOTPRODUCT3` replicated into alpha,
  `BUMPENVMAP(LUMINANCE)` perturbing the next stage; for every texture type
  the software device's **analytic level of detail** (the coordinate is N /
  D with N and D linear in screen space, so `dFdx` of each is exact; `log2`
  of the larger axis in level-0 texels plus `MIPMAPLODBIAS`; a cube map's
  direction derivatives scaled by 0.5 / the major axis, a volume's with its
  depth), then **`MAXMIPLEVEL` and `SetLOD` as a clamp, per stage**: the
  stage's base `min(max(MAXMIPLEVEL, SetLOD), last)` (SetLOD's alone
  without a mip filter) is a uniform of the program, magnified pixels
  sample the base level, others level `max(lod, base)` through `textureLod`
  (Wine's semantics: below); a second sampler per stage (texture units
  8-15) where the magnification and minification kernels differ, and for
  every `ANISOTROPIC` stage (batch 36c: GL adds the minification sampler's
  LOD bias to an explicit `textureLod` level too, so a magnified pixel with a
  positive `MIPMAPLODBIAS` took a level too small);
  `textureGrad` with the analytic gradients for an `ANISOTROPIC` stage's
  minified pixels (the driver's footprint, `MIPMAPLODBIAS` the sampler's,
  the sampler's `MIN_LOD` at the base); a texture's
  `GL_TEXTURE_BASE_LEVEL` stays 0, never per-stage state; cube faces clamp
  whatever `ADDRESSU` / `ADDRESSV` say (Wine's D3D8 cube maps, no seamless
  filtering);
  `NORMALIZENORMALS` with lighting off too (generated coordinates read the
  normal); specular at a material power of 0 (`pow(x, 0)` = 1: Wine's D3D8
  lighting has no power-0 exception, ddraw's legacy lighting has);
  `PROJECTED` dividing as the software device divides; table fog on w (1 /
  `gl_FragCoord.w`) or on the depth for an affine projection; specular add;
  the alpha test on the rounded 8-bit alpha; `ZBIAS` as `gl_FragDepth` minus
  bias * 256 / (2^24 - 1). Blending (13 factors, `BOTH*` overriding the
  destination, 5 operations), depth, stencil (8 operations), colour write
  mask, clip planes (`gl_ClipDistance`, world space), pretransformed depth
  clamped, never clipped (`GL_DEPTH_CLAMP`).
- **Beyond the software device:** points with D3D8's size, scale
  (`POINTSCALE_A/B/C` on the eye distance and the viewport height), clamp to
  `POINTSIZE_MIN`, `POINTSIZE_MAX` and the caps' `maxPointSize`, and sprites
  (`gl_PointCoord`, (0, 0) at the top left); lines; `FILL_WIREFRAME` and
  `FILL_POINT`; anisotropic filtering where the driver has it. The default
  caps are the software device's (`maxPointSize` 1.0: give caps to draw
  larger points), with the texture sizes limited to the driver's.
- **Not emulated, counted** (`stats().unsupportedDraws` /
  `unsupportedStates`, as the software device counts them): vertex and pixel
  shaders (caps report version 0, so the engine keeps its fixed-function
  terrain, road and water paths), vertex blending, `WRAPn`, the cubic
  filters. `setGammaRamp` is kept, not applied (caps: no fullscreen gamma).
- **Present.** With `GLDeviceOptions::window` (an `SDL_WINDOW_OPENGL`
  window), `present()` blits the back buffer to the window, flipped, and
  swaps; without one the device makes a hidden window of its own and
  `present()` flushes.
- **Debug devices** (`GLDeviceOptions::debug`): `glGetError` after every GL
  call (the entry point table wraps each one, `GLApi.h`), `KHR_debug`
  messages counted by severity, every non-empty compile or link log kept;
  `messages()` returns them. Without it (the game's devices) errors are
  drained only around transfers and allocations.
- **Programs' GL names** belong to the creating scope until the cache holds
  the program (an allocation failing on the way deletes them); shaders are
  detached before deletion; a program that fails to compile or link is
  cached without a name and its draws counted (`failedProgramDraws`).
- **Context loss.** The context asks for reset notification
  (`SDL_GL_CONTEXT_RESET_LOSE_CONTEXT`; created without it where a driver
  refuses; `usesResetNotification()` is true only when it was granted and
  `glGetGraphicsResetStatus` is exported); `status()` asks
  `glGetGraphicsResetStatus` and answers `STATUS_NOT_RESET` after a driver
  reset (D3D8's `D3DERR_DEVICENOTRESET`). While lost no GL call is made:
  draws, clears and presents are dropped (D3D8 drops them too; draws
  counted in `lostDraws`), creations keep their CPU storage only, locks and
  read-backs see what the CPU last held. `reset()` checks its parameters
  first (a refused reset changes nothing: the device stays lost), then
  replaces the context and makes every texture's and buffer's GL object
  again, empty: their contents go up through the ordinary deferred paths
  (textures when next used, buffers once no lock is outstanding or a draw
  reads them), never from the recovery itself, so an outstanding lock's
  bytes are not read; render targets keep what the CPU last held; programs
  compile again on use. Any object GL refuses (the device's own vertex
  array, user-pointer buffer, framebuffers and samplers, a texture, a depth
  surface, a buffer) fails the reset, deletes what was made and leaves the
  device lost; the device is OK again only when the whole reset succeeded.
  Without reset notification a reset goes unreported.
- **A locked render target** (batch 36c; Device.h, both backends): a draw
  or clear while level 0 of the current target is locked is not done and is
  counted (`lockedTargetDraws`): GL would have drawn it and then lost it to
  the unlock's CPU pixels, the software device kept it. D3D8 leaves it
  undefined.
- **Points** move 1/32 pixel up-left after the 1/16 snap: an even-sized
  point at a snapped position has its edges on pixel centres, which radeonsi
  broke the other way from llvmpipe and NVIDIA.
- **Test-only hooks** (`GL.h`): `injectGLError` (a named GL call not made,
  `GL_OUT_OF_MEMORY` reported), `injectAllocationFailure` (program
  creation's allocation points), `loseContext`, `uploadLockedForTest` (the
  bug the lock rule prevents, for the TSan self-test),
  `hideEntryPointForTest` (an optional entry point treated as absent from
  the next context on), `betweenIndexReadsForTest` (a callback between the
  index check's read and GL's: the writer racing a locked index buffer at
  the worst moment).

### Tests

`native_render_backend_gl` (`render_backend_gl.cpp`; with the option on,
`Tests/Native/render_backend_gl.cmake`), 915 checks:

- **Differential scenes:** each runs on a software device and on GL devices
  with and without `ARB_clip_control` (both conventions of the generated
  programs; their images are identical to each other); the software test's
  hand-worked expectations are checked on each backend (the software side
  confirms the scene is the software test's) and every GL image is compared
  with the software image under the scene's documented tolerance: at most N
  pixels may differ, each by at most C per channel (per channel R, G, B, A
  for the 16-bit targets: one step of that channel's own precision), but
  for at most T **identified ties**: pixels where the software device's own
  image changes when the scene's texel-boundary coordinates are nudged by
  1/1024 either way (u and v independently) and GL's pixel is within C of
  such an alternative (only the composite has them; any other pixel beyond
  C fails). The software test's cases (fill rule, shading, sampling, DXT,
  combiner, blending, alpha test, depth, stencil, culling, clipping,
  lighting, fog, mipmaps, texture transforms) and more: all 26 operations
  with modifiers and `TEMP`, point and spot lights with specular and every
  material source, EXP / EXP2 vertex and table fog and range fog, cube maps
  from generated normals and reflection vectors with a texture matrix,
  volume textures, mipmapped cube and volume maps minified (trilinear), the
  five address modes with border colours, trilinear filtering with LOD bias,
  `MAXMIPLEVEL` and `SetLOD` (the ladder: a 64x64 texture on 64, 32, 16 and
  8 pixels in every mip mode with hand-computed levels, one texture on two
  stages with different `MAXMIPLEVEL`s, the review's red / green two-stage
  scene, the magnification and minification kernels apart, mipmapped cube
  and volume maps), `ANISOTROPIC` minification, render targets of all seven
  formats (cleared with rectangles, blended with `DESTALPHA`, a viewport
  with its own depth range, read back, locked, copied, sampled), bump
  mapping with all three bump formats, every stencil operation and compare
  function, the blend grid (5 operations x 11 factors), the 16 write masks,
  `ZBIAS`, index buffers of both sizes with base vertices, strips and fans,
  `DISCARD` / `NOOVERWRITE` appends, nested locks, every texture format;
  `NORMALIZENORMALS` lit and unlit under a world scale with camera-space
  normals, specular at material power 0; the state edges (a viewport's
  depth range deciding a depth test, `STENCILFAIL` / `STENCILZFAIL` /
  `PASS` apart under a `STENCILMASK` of 0x0f and a reference above 0x7f,
  `STENCILWRITEMASK` on a draw and not on a clear, a world-space clip plane
  under a turned view, an asymmetric border colour, the alpha test's
  rounding, `ZBIAS`'s magnitude, the viewport's scissor off the origin,
  pretransformed depth clamped, `GREATER` on equal depth, `DECR` wrapping,
  clear rectangles beyond the viewport, `XYZB2` vertices); stages where
  CURRENT's alpha is not the diffuse one; a turned view's normal matrix,
  camera-space position, perspective-correct pretransformed coordinates;
  locks (a `DISCARD` region of a target, draws with index and vertex buffers
  locked, through a `READONLY` lock, indices for a smaller vertex buffer,
  nested locks' union, a draw and a clear into a locked target refused on
  both backends, a copy into a texture GL holds, a target written
  through a lock then drawn into). Scenes keep pixel centres off texel
  boundaries and levels off k + 0.5 (checked by nudging coordinates and
  the bias on the software device).
- **The composite scene** through a `Recorder` over each backend: the same
  command stream (96 lines; the `readPixels` lines, which carry each
  device's image digest, aside) and the same memory charges. Its tie
  allowance is restricted to identified pixels: a permanent self-test
  moves the red channel by 128 on seven identical and on seven tie pixels of the
  GL image, and the comparison must reject both.
- **GL-only checks** by hand: points of size 1 and 4, the `POINTSIZE_MAX`
  clamp, `POINTSCALE`, `POINTSIZE_MIN`, `FVF_PSIZE`, a sprite's
  orientation, a line, wireframe and point fill; refused transfers (an
  injected `GL_OUT_OF_MEMORY` on `glTexSubImage2D`, `glReadPixels`,
  `glBufferSubData`: the dependent draw, lock or read abandoned, the retry
  done), buffer uploads deferred while a lock is outstanding, `DISCARD`
  read-backs, a user-pointer upload refused (the draw abandoned, not drawn
  with the previous vertices), the checked copy of a locked index buffer's
  indices refused, a rectangle clear whose target upload is refused, the
  locked indices rewritten between the check's read and GL's
  (`betweenIndexReadsForTest`: GL draws the checked copy); the programs' GL
  names (`glIsProgram` / `glIsShader`) around an allocation failing at each
  of program creation's five points and a program that fails to compile; a
  lost context recovered by `reset()`, a refused reset of a lost device
  (still lost), draws on a lost device (dropped, `lostDraws`), each of
  eleven recovery objects refused in turn (the vertex array, the
  user-pointer buffer, both framebuffers, both sampler sets, the packed
  formats' probe, a texture level, the depth surface, a buffer's name and
  storage: reset fails, the device stays lost, the next reset recovers), a
  render target drawn after its last read-back (what the CPU last held), a
  context without `glGetGraphicsResetStatus` (no reset notification
  claimed).
- **Lockstep:** 12 seeds x 1500 random and hostile calls (every creation,
  lock, copy, target, draw, clear, shader and reset kind; the random states
  include `NORMALIZENORMALS`, `MAXMIPLEVEL`, `MAGFILTER`, `MIPMAPLODBIAS`) on
  a software device and a GL device with the same 4 MiB budget; after every
  call the answers (handles, lock results and pitches, copy and read
  results, draw validity), the bindings, the charges and the budget refusals
  must be equal, and a texture the CPU wrote (not rendered, not locked) must
  read back the same. 65,351 answers per GL convention.
- **The image fuzz:** 24 random scenes (400 in the long test) drawn on both
  devices and compared image against image: mipmapped 2D, cube and volume
  textures, often one texture on both stages, per stage the filters
  (`ANISOTROPIC` minification on a third of the linear 2D and volume
  stages, with `MAXANISOTROPY` 1: an isotropic footprint, so the software
  device's `LINEAR` stays the reference while GL takes the anisotropic
  path; not on cube maps, whose `textureGrad` level is GL's own projection
  of the direction's derivatives, nor with a `POINT` mip filter, which
  turns the driver's own rounding of a level near k + 0.5 into another
  level's colour: NVIDIA and radeonsi differ there from llvmpipe), the mip
  filter, `MAXMIPLEVEL`, the bias and the coordinate source, `SetLOD`,
  lighting, `NORMALIZENORMALS`, a world scale; at most 3% of the pixels may
  differ by more than 8 (worst seen: 15 of 1024 in 400 scenes).
  `native_render_backend_gl_long` (label `long`) runs lockstep seeds 13-112
  of 3000 calls and image seeds 13-412.
- **Locks written from another thread** while frames are drawn and
  presented (Device.h's rule): two textures (A8R8G8B8, which the driver
  copies, and R5G6B5, which the backend decodes) bound while locked must
  move no upload counter; a buffer range written by another thread while a
  nested `DISCARD` lock of another range is written and closed must upload
  nothing until the outer unlock; drawn after the unlocks; a lost context
  recovered (`reset()`) while a buffer range and a DXT1 level (S3TC) are
  locked and written by another thread must move no upload counter and
  leave no GL buffer or compressed texture holding the marker written
  through the locks (searched with GL 4.5's named reads, which bind
  nothing; skipped with a note on older contexts). Alone as
  `native_render_backend_gl_threads` (label `thread`, for the TSan tree);
  in TSan trees also `native_render_backend_gl_tsan_planted`, which plants
  a race on texel storage (the test-only `uploadLockedForTest` decoding a
  level another thread writes) and passes only when TSan reports it under
  the suppressions.
- **`present()` into a window of the caller's:** the window's front buffer
  shows the back buffer, top row up.
- **Without the debug options:** `native_render_backend_gl_release` runs
  the scenes, the GL-only checks and 2 lockstep seeds on devices with
  `GLDeviceOptions::debug` off.
- **Under the D3D8 shim:** `native_d3d8_shim_composite_gl` issues the
  composite as D3D8 calls through the shim onto a recorded GL device (the
  shim's `Config::factory`): every call succeeds, the command stream equals
  the software run's (which equals its pin), line for line but for
  `readPixels`' digest, the image within the composite's tolerance with the
  same tie identification (the scene nudged through the shim on software
  devices: 40 identified ties, none unexplained), the four draws reach GL,
  no GL error.
- After every scene: no GL error, no `KHR_debug` message of medium or high
  severity, no shader log, no failed program.
- Sanitizers: the GL tests run in the GCC and Clang ASan+UBSan trees with
  leak detection (Mesa's, LLVM's, glvnd's and SDL's own allocations
  suppressed by library: Data/render_backend_gl.lsan.supp) and the `thread`
  tests in the TSan tree (Data/render_backend_gl.tsan.supp: interceptors
  called from inside libgallium and libLLVM ignored, LLVM's lock order;
  no report suppressed by library, so a race with a frame of the backend's
  or the test's code is printed: the planted race shows it. The driver's
  own copies of the backend's memory are invisible to TSan either way:
  the upload counters, and for the recovery the search of GL's objects,
  check that GL is never handed memory a lock may still be writing).
- **Mutation:** `Tests/Native/tools/gl_backend_mutants.py` (154 mutants of
  `GLDevice.cpp` and `GLShaderGen.cpp`: the kinds Fable 5.2's review found
  surviving, each batch 36b and 36c fix reverted, the six surviving mutants
  of the 36b review, the other decisions of the generator and the device;
  `--check` validates the patterns without a build): 146 killed, 8
  equivalent (documented in the script: each survives on llvmpipe for a
  stated reason). Against the batch 36b test (the same 154): 128 killed, 18
  survived (the review's six, the 'checked copy' mutant then listed as
  equivalent, the eleven 36c reverts). `render_backend_mutants.py` (the
  software device, 37): every one killed but its documented equivalent; the
  five added in 36c (three 36b reference decisions, the locked target)
  survived the software tests before.

Image differences on llvmpipe (both conventions alike; worst image of each
scene; "max" is the largest channel difference):

| Scene | Pixels differing (worst image) | Max | Tolerance: pixels, channel, ties | Why |
| --- | ---: | ---: | --- | --- |
| the software test's cases; EXP / EXP2 / range fog; cube and volume maps (unminified); bump mapping; every texture format; NORMALIZENORMALS and power 0; the MAXMIPLEVEL / SetLOD ladder (2D, cube, volume); the anisotropic ladder (bias, MAXMIPLEVEL, SetLOD, magnified, squashed); the state edges; CURRENT's alpha; locks | 0 | 0 | identical | flat state, snapped edges, hand-worked levels |
| DXT through S3TC | 4 of 16 | 1 | 4, 1, 0 | the driver's palette: 1/3 and 2/3 colours truncated (0x54 where the SDK rounds to 0x55) |
| every operation and modifier, TEMP | 2 of 2048 | 1 | 8, 1, 0 | single precision on the GPU |
| lights | 663 of 2304 | 1 | 800, 1, 0 | per-vertex lighting in GLSL (`pow`), Gouraud interpolation |
| mipmapped cube and volume maps minified, trilinear | 623 of 2304 | 2 | 700, 2, 0 | llvmpipe's fixed-point filter and level weights (the level of detail is the program's, as for 2D) |
| anisotropic minification | 938 of 2304 | 150 | 1000, 160, 0 | by design: GL samples the driver's anisotropic footprint through `textureGrad` with the analytic gradients, the software device filters `ANISOTROPIC` as `LINEAR` (counted unsupported); llvmpipe's measured |
| address modes | 41 of 1600 | 1 | 60, 1, 0 | llvmpipe's fixed-point bilinear weights |
| trilinear, LOD bias, MAXMIPLEVEL, SetLOD | 371 of 2304 | 2 | 450, 2, 0 | fixed-point filter and level weights |
| MAXMIPLEVEL / SetLOD, kernels apart | 320 of 8192 | 1 | 400, 1, 0 | llvmpipe's fixed-point bilinear weights |
| 32-bit render targets | 162 of 576 | 1 | 200, 1, 0 | llvmpipe blends in 8 bits, the software device in float |
| R5G6B5 targets | 88 of 576 | 9 | 100; R 9, G 5, B 9, A 0 | one step of each channel: llvmpipe truncates when packing 8-bit results, GL's rule and the software device round; sampled as n / 31 |
| X1R5G5B5, A1R5G5B5 targets | 88 of 576 | 9 | 100; 9, 9, 9, 0 | the same, 5-bit channels |
| A4R4G4B4, X4R4G4B4 targets | 13 of 576 | 17 | 40; 17 each | the same, 4-bit channels |
| stencil, compare functions, blend grid, write masks, ZBIAS | 144 of 1040 | 1 | 180, 1, 0 | 8-bit blending |
| a turned view; perspective-correct pretransformed coordinates | 77 of 256 | 1 | 120, 1, 0 | per-vertex lighting, bilinear weights |
| buffers | 32 of 1024 | 1 | 40, 1, 0 | Gouraud interpolation |
| composite | 648 of 9216: all but one by 1, one by 2, 40 identified ties up to 223 | 223 | 700, 2, 48 identified | Gouraud, blending and trilinear rounding; the alpha-tested ring point-sampled at u, v = k/8 exactly |

Before the 1/16-pixel snap and the analytic level of detail the composite
differed in 1151 pixels (edges of perspective geometry: llvmpipe snaps to
1/256; the far floor: finite-difference LOD); after, 648. The tolerances
are llvmpipe's: on the hardware drivers here (`--any-driver`, 915 checks,
batch 36c; 813 and the same failures in 36b) NVIDIA (615.78.08) fails 34
checks and radeonsi (Mesa 26.2.5) 16, each the same scene in both
conventions, all rounding: one 8-bit step
on more pixels than llvmpipe's tolerances (lights 2113 and 2117 pixels,
fog, bump mapping, address modes, buffers, every texture format, the
operations), NVIDIA's hand-worked fog and lighting values 0x7f where 0x80
is worked out, one 4-bit step on 111 pixels of the 4444 targets (NVIDIA),
two S3TC pixels by 5 and 2 (the hardware palettes); no GL error, no level
of detail, placement, lock, transfer or context-loss failure, and the
composite within its tolerance with no tie drawn the other way. The long
run's 400 image scenes on the hardware: NVIDIA fails seed 59 (36b's test
too), and both seeds 149 and 190 (anisotropic stages with LINEAR mips: the
driver's own level on the `textureGrad` path).

Runs: `native_render_backend_gl` takes about 5 s at -O2 (10 s in the
GCC ASan tree); the long one (lockstep seeds 13-112, 400 image scenes)
12 s at -O2, 47 s under ASan.

### Where the design was wrong or incomplete (found here)

- **SDL's EGL re-initialization:** SDL loads its GL library (EGL, offscreen)
  with the first GL window and unloads it with the last; through the
  offscreen driver each load enumerates and initializes an EGL device again,
  and after 188 such cycles in one process it fails ("Could not find a
  valid EGL device to initialize"; no file descriptor, thread or memory
  growth was seen). A program creating many devices in turn holds the
  library (`SDL_GL_LoadLibrary`), as the test does; one device per process
  (the game) is not affected.
- **Mesa validates the draw framebuffer in `glReadPixels`:** a framebuffer
  whose target was destroyed while attached has no attachments, and reading
  through another one still reported it (`KHR_debug`, medium); read-back
  binds its framebuffer for both.
- **`MAXMIPLEVEL` and `SetLOD`** (batch 36b, verified against Wine): D3D8
  calls `MAXMIPLEVEL` the largest level used, a clamp of the computed level.
  Wine (wined3d, read on gitlab.winehq.org at d66f0c918e:
  `sampler_desc_from_sampler_states` in `stateblock.c`,
  `texture_gl_apply_base_level` in `sampler.c`) sets the GL base level to
  `min(max(MAXMIPLEVEL, SetLOD), levels - 1)`, and to `SetLOD`'s alone when
  `MIPFILTER` is `NONE` (`MAXMIPLEVEL` then ignored); GL measures the level
  from that base, so a pixel is magnified at or below it and otherwise takes
  level `max(lod, base)`. Batch 36 added the base to the level in both
  backends (a 64x64 texture with `SetLOD(1)` minified 2x and 4x took levels
  2 and 3 instead of 1 and 2) and, in GL, kept it in the texture object,
  shared by every stage the texture is bound to. Both backends now follow
  Wine, GL per stage in the program; the engine calls `SetLOD` with the
  texture reduction on terrain and tree textures (TerrainTex.cpp,
  W3DTreeBuffer.cpp). Windows drivers themselves were not run.
- **Cube maps clamp** (batch 36b, found by the minified cube scene): Wine
  creates D3D8 cube textures with `WINED3DUSAGE_LEGACY_CUBEMAP`, whose
  address modes are "always set to clamp, regardless of the sampler state"
  (`get_texture_address_mode`), and a D3D8 device (`WINED3D_LEGACY`) has no
  seamless cube filtering. The software device had wrapped a face's bilinear
  footprint with `ADDRESSU` / `ADDRESSV`; both backends clamp now.
- **Specular at a material power of 0** (batch 36b): both backends skipped
  it; Wine's D3D8 lighting adds `pow(n.h, 0)` = 1 (its `shininess > 0` test
  is ddraw's legacy lighting only, `WINED3D_LEGACY_FFP_LIGHTING`, which
  d3d8 does not set).
- **Not done: whole-buffer uploads.** Wine notes that native D3D uploads a
  whole non-managed buffer on any write map ("applications depend on it":
  some write outside the range they lock) and only the locked range of a
  managed one; this device uploads the locked ranges (the whole buffer after
  `DISCARD`). A caller writing outside its locked range sees the software
  device draw those bytes and GL draw its older copy. The engine's dynamic
  buffers write inside their ranges; uploading every non-managed buffer
  whole at each unlock would cost a copy of the whole buffer per lock.
- **16-bit render targets sampled:** GL expands n-bit values as n / (2^n -
  1), D3D (and the software device) by bit replication; a 16-bit render
  target sampled later differs by at most one 8-bit step.

### Review fixes (batch 36b)

Fable 5.2 and Astra reviewed batch 36; batch 36b (headless-milestone.md)
fixed every finding with a check that fails before the fix: the
`MAXMIPLEVEL` / `SetLOD` clamp, per stage, in both backends (F1, Astra #2);
`NORMALIZENORMALS` without lighting (F2); the cross-thread lock test made
able to fail (upload counters), the TSan suppressions narrowed and a
planted race (F3); a `DISCARD` region of a target (F4); draws with locked
buffers (F5); points off pixel-centre ties (F6); specular at power 0 (F7);
program creation's GL names (F8, Astra #3); minified cube and volume maps,
anisotropy through `textureGrad`, context loss, a non-debug run, per-format
16-bit tolerances, scenes off ties (F9); buffer uploads deferred while a
lock is outstanding (Astra A1); refused transfers (A4); the composite's
ties identified (A5); scenes for Fable's 18 surviving mutant kinds and the
mutation script. Found on the way: Wine's cube-map clamp (above).

### Review fixes (batch 36c)

Fable 5.2 and Astra reviewed batch 36b; batch 36c (headless-milestone.md)
fixed every finding, each with a check that fails with the fix reverted
(`gl_backend_mutants.py` `c36-*`): a recovery that GL refuses any object of
fails and leaves the device lost (it reported success with buffer 0 as the
user-pointer buffer; Astra P1), a refused reset leaves a lost device lost
and nothing is issued while lost (Fable 3); a refused user-pointer upload
abandons its draw (Astra P2); the recovery hands GL no byte (made empty,
uploaded through the deferred paths: an outstanding lock's bytes were read;
Fable 2, Astra); anisotropic stages magnify through the magnification
sampler (a positive `MIPMAPLODBIAS` was added to the base level of magnified
pixels; Fable 1); draws and clears into a locked render target are refused
on both backends (Fable 4); the software device's 36b decisions checked
without GL (Fable 5); the review's seven surviving mutants killed, the
'checked copy' mutant made killable by a between-reads hook (Fable 6);
`usesResetNotification()` requires the entry point, and the documents'
counts (Fable 7).

### Not verified

No Windows or Direct3D 8 run (as before: the reference is the software
device; Wine's source decided `MAXMIPLEVEL`, the cube clamp, the power-0
specular and buffer deferral, never Wine itself run). The tolerances hold
for llvmpipe 26.2.5; hardware drivers pass the GL error checks but not
every hand-worked value (above). The window path ran under SDL's offscreen
driver only, never on a display. A real driver reset was not provoked
(`loseContext` simulates its report; NVIDIA, radeonsi and llvmpipe grant
reset notification here). Anisotropic filtering is the driver's (no
reference). Performance was not measured (every draw sets all GL state; no
state cache; non-debug devices also call `glGetError` around each
transfer). Programmable shaders are not translated (caps report none); the
engine's fixed-function fallbacks for W3DTreeBuffer and W3DWater (section
8's risk) are still to be checked.

### Next step (recommended)

Done in batch 37 (section 12). It was: wire an SDL3 window and this
backend under the real W3DDisplay: the
platform layer's `SDL3Window` creates an `SDL_WINDOW_OPENGL` window, the
D3D8 shim's factory (`D3D8Shim/Shim.h`, `setConfig`) returns
`createGLDevice(..., options.window = that window)` instead of a software
device, and `DX8Wrapper::Init` / `Set_Render_Device` run over it; after
section 9's link groups (window management, GDI text) are answered. Before
that, cheaply: run the shim's composite and wrapper tests over a GL device
(their images against the software pins within this section's tolerances),
and add a GL state cache once a real frame's call counts are known.

## 12. The engine's rendering path on GL, in an SDL3 window (batch 37)

Batch 37 took the GL backend from "passes its own tests" to "the real
engine draws a retail map through `W3DDisplay` on a GL device in an SDL3
window", in three steps, each with tests that fail before it. Everything is
native-only: new files, the D3D8 shim and the native shadow mechanism
(native builds only), `Tests/Native`, docs; no Windows unit changed
(`headless-milestone.md`, batch 37, "Windows text").

### Step 1: the real DX8Wrapper frame on GL

`native_retail_{zh,generals}_ww3d2_render_gl` run section 9's hydrant test
(`ww3d2_render.cpp --gl`: `WW3D::Init`, `Set_Render_Device`, the retail
model through `WW3DAssetManager`, `WW3D::Begin_Render` / `Render` /
`End_Render`) with the shim's device a **mirror** (`Tests/Native/
render_mirror.h`): one set of calls drives a GL device (the primary, whose
answers the shim gets) and software devices (secondaries, each answer
compared: since batch 37b every backend-independent getter's too). A lock hands out the primary's pointer; at the unlock the locked
rows (whole 4x4 blocks for DXT) or bytes are copied into each secondary's
lock (both backends keep the same CPU storage layout); render targets
written through a lock would make the images dependent and are counted
(none here). Secondary 0 is the software device under its own recorder: its
stream and image must still equal the software pins
(`retail_{zh,generals}_ww3d2_*`), so the mirror is shown to drive it exactly
as the software-only run does. Ten more software devices are **nudged**
(`NudgedDevice`: around each draw, every stage reading a 2-D set without a
texture transform gets a translation of -1/1024, 0 or +1/1024 in u and v,
and the level of detail a bias of +-1/1024): the tie images of section 11's
rule. Checked: GL's stream equals the software one but for `readPixels`'
digests; every draw reaches GL, none refused, no GL error, debug message,
shader log or failed transfer; the GL frame and the trilinear second frame
against the software frames: at most 2600 pixels differ, each by at most 2
per channel, 0 identified ties allowed, none outside the model (the clear is
exact), the silhouettes equal; a planted-pixel self-test (seven model
pixels' red moved by 128 must come out unexplained, in each of the two
frames since batch 37b, and a background pixel moved by 1 in either frame
must be seen outside the model); each tie image of each frame differs
from its software frame. Where `GL_RENDERER` is llvmpipe the GL frame is
pinned (`retail_{zh,generals}_ww3d2_gl_*`; elsewhere the tolerance alone
decides).

| Frame (llvmpipe, Mesa 26.2.5) | Pixels differing | Max | Beyond 2 | Why |
| --- | ---: | ---: | ---: | --- |
| Zero Hour, WW3D's default filter | 2244 of 16384 (model 4599) | 2 | 0 | per-vertex lighting in GLSL and Gouraud (1), llvmpipe's fixed-point filter weights (1), 11 pixels where the S3TC palette's truncation adds its step (2) |
| Zero Hour, trilinear | 2341 | 2 | 0 | as above |
| Zero Hour, texture decoded on the CPU (`DxtUpload::Decode`, measured once) | 1922 / 2035 | 1 / 2 | 0 | without the S3TC palette |
| Generals | 1686 / 1841 | 2 | 0 | as Zero Hour |

On the hardware drivers (`--gl --any-driver`, not in ctest): NVIDIA (RTX
3090, 615.78.08) 2646 pixels differ, at most 4, 44 beyond 2 (35 identified
ties, 9 not: rounding, as section 11's NVIDIA results); radeonsi (Mesa
26.2.5) with WW3D's default filter (`MIPFILTER POINT`) 1560 pixels, 6 beyond
2 up to 54, all six level-boundary pixels: identified with a level-of-detail
nudge of 1/256 (radeonsi's level of detail has 8 fractional bits), 3 of them
with 1/1024; trilinear 1508 pixels, at most 1. Both fail the llvmpipe
tolerance (as section 11's scenes do on those drivers); no GL error on
either.

### Step 2: the shim's SDL3 / OpenGL window

`D3D8Shim/GLWindow.h` (library `rts_d3d8_shim_gl`, with the GL option):
`GLWindow::create` makes an `SDL_WINDOW_OPENGL` window (GL 3.3 core
attributes set first: EGL and GLX choose the framebuffer configuration at
window creation) and an HWND the shim's Win32 window calls answer for;
`glDeviceFactory` (a `Config::factory`) gives `CreateDevice` for that HWND
(`hDeviceWindow`) a GL device presenting into the window (Present: the
back buffer blitted to the window's pixels, stretched as D3D8 stretches a
windowed back buffer, then `SDL_GL_SwapWindow`), and every other request
(Direct3DCreate8's adapter device) a device on a hidden window of its own.
Sizes follow both ways: `Window.h` gained `setWindowListener` (called after
`SetWindowPos` changed a window: `DX8Wrapper::Set_Render_Device` sizing the
window to the resolution resizes the SDL window) and `setClientSize` (the
SDL window's pixel-size events, through `GLWindow::handleEvent`, set the
HWND's client size); the back buffer keeps its size until the engine resets
the device. Context loss needs no new path: the GL device reports a driver
reset through `status()`, the shim's `TestCooperativeLevel` answers
`D3DERR_DEVICENOTRESET` and `Present` `D3DERR_DEVICELOST`, and the engine's
own recovery (`WW3D::Begin_Render` or `DX8Wrapper::End_Scene` ->
`Reset_Device` -> `Reset`) replaces the context and rebuilds every resource
from its CPU copy. Since the merge with batch 36c nothing reaches GL
meanwhile: a frame drawn on the lost device is dropped (its draws counted
in `lostDraws`) and not presented (the shim's `Present` answers before the
device; the device's `present()` and back buffer upload refuse too). `WinPlatform.cpp` answers the Win32 calls the shim had
declared only for the platform layer: `GetAsyncKeyState` (SDL's keyboard
state), `GetCursorPos` / `ScreenToClient` (SDL's global mouse position, the
window's position: SDL's at the call for a GL window's HWND since batch
37b), `CreateThread` / `CloseHandle` (POSIX threads, joinable since batch
37b: `d3d8shim::joinPlatformThreads`; only handles `CreateThread` made are
accepted); `SetCursor` stays declared only (its caller, W3DMouse, is not
built natively). Batch 37b also has the HWND start at the SDL window's
position and follow its moves without the listener, counts SDL quit and
close requests (`GLWindow::quitRequests`; the engine's factory turns a new
one into WM_CLOSE's exit request), and documents and checks that a GL device
presenting into a window is released before it (`rb::glDevicesOnWindow`;
the window's destructor aborts with a message otherwise).

Tests: `native_d3d8_shim_gl_window` (hidden window, SDL's offscreen
driver, llvmpipe): the adapter's device on its own window, its caps the GL
device's; `CreateDevice` for the HWND presents into the window (the
window's front buffer equals the back buffer); `SetWindowPos` resizes the
SDL window and the resize event leaves the HWND as set; an SDL resize sets
the HWND's client size; `Reset` to the new size; back to the first size
the way `Set_Render_Device` does it; a managed texture survives a lost
context (`TestCooperativeLevel`, `Present`, `Reset`, one recovery); a
64 x 48 back buffer stretched over a 128 x 96 window; the Win32 calls
above. `native_retail_zh_ww3d2_render_window` (`ww3d2_render.cpp
--window`): the hydrant by WW3D2 into the window, which shows the GL frame
exactly, and a lost context recovered by `WW3D::Begin_Render`'s own reset
(the frame skipped, the next one equal to the frame before the loss on GL
and on the software device). Ten hand mutants of the new code (the
listener, the client size, the factory's window, the mirror's texture and
buffer copies, the nudge, the SDL resize, `CloseHandle`'s check,
`ScreenToClient`, the thread's parameter) are all killed
(`headless-milestone.md`, batch 37).

Measured limit: SDL 3.4's offscreen driver keeps a window's EGL pbuffer at
its creation size when the window is resized (of an 80 x 60 window resized
from 64 x 48 only the 64 x 48 the pbuffer has show the frame;
`eglQuerySurface` nevertheless answers 80 x 60), so the presented image of
a window resized at run time is checked on other video drivers only; the
stretch is checked with a window made larger than its back buffer.

### Step 3: the W3D device layer natively and a retail map drawn

The device libraries (`z_gameenginedevice`, `g_gameenginedevice`) get the
shim attached natively as the renderer libraries do
(`D3D8Shim.cmake`, `rts_d3d8_shim_attach_device`), with eight units left
out (`RTS_D3D8_SHIM_DEVICE_EXCLUDED`): the seven that need Win32 messages,
DirectInput, COM/ATL or Miles (section 9) and W3DMouse, which compiles but
derives from `Win32Mouse`, the Windows device. 95 of 103 units build (the
probes `native_d3d8_shim_{z,g}_gameenginedevice` count the eight as
excluded). Linked with the engine (`z_gameengine`'s objects), the renderer
(`z_ww3d2`, one link group with the device library: they refer to each
other), the shim and the GL backend, 25 symbols were missing, in six groups:

| Group | Closed by |
| --- | --- |
| `W3DGameClient::createKeyboard` / `createMouse` (inline in `W3DGameClient.h`: `DirectInputKeyboard`, `W3DMouse` over `Win32Mouse`, `TheWin32Mouse`; 17 symbols) | a native shadow of `<game>/W3DDevice/GameClient/W3DGameClient.h` (three patches, line for line): the SDL3 keyboard and mouse of the platform layer, as the handoff decided; `TheWin32Mouse` declared only |
| `CreateGameEngine` (WinMain's factory) | `Core/GameEngineDevice/Source/W3DNativeDevice/W3DNativeGameEngine.cpp`: `Win32GameEngine`'s factories with the native devices (`StdLocalFileSystem`, `BIGFileSystem`, `AudioManagerDummy`, no web browser), `update` pumping the window's events |
| `ApplicationHWnd` (WinMain's global) | the same file: the shim GL window's HWND (`w3dnative::createAppWindow`, WinMain's `initializeAppWindows`) |
| `OSDisplaySetBusyState` (Win32OSDisplay) | the same file: SDL's screen saver off while busy |
| `GetAsyncKeyState`, `GetCursorPos`, `ScreenToClient` (W3DWaterTracks' debug editing) | `D3D8Shim/Source/WinPlatform.cpp` (above) |
| `CreateThread`, `CloseHandle` (W3DScreenshot's saving thread) | the same |

The client (`native_w3d_engine`) is the headless driver
(`Tests/Native/Headless/engine_main.cpp`) built a second time with
`RTS_NATIVE_W3D_CLIENT`: the same isolation (bwrap, the install's overlay,
user data in the run directory), the engine started with `-win -nologo`
instead of `-headless` (so `GameClient::init` creates `W3DDisplay`, the W3D
fonts, window manager and mouse), the application window created before
`CreateGameEngine` (`Headless/w3d_frame.cpp`: hidden, SDL's offscreen
driver, llvmpipe, a debug GL device). `native_retail_zh_w3d_frame` starts a
skirmish on Tournament Desert (America against the brutal AI, as the
headless skirmish) and runs 1500 `GameEngine::update` frames; the last
frame's back buffer is written as `w3d_frame.png` in the run directory and
(batch 37b, below) compared with a committed grid of per-cell means. As
batch 37 checked it (structure, not pixels: colours, darkness, detail per
cell, the control bar's band) the check passed red/blue swapped, inverted,
mirrored, noise and gradient frames; it failed only flat ones. At -O2 the run
takes 15 s: 3177 frames presented (the loading screen draws most of
them), 295,832 draws, all issued, 17 generated programs, 3553 texture
uploads, 328 MiB charged; the frame has 79,381 colours, 6.2 % near black,
48 of 48 cells with detail. It shows the terrain with its blend tiles and
roads, the American command center and its dozer, the shroud at the edges,
the control bar with the radar (map and shroud), the money counter, the
command buttons and the selected-object portrait, the debug frame counter
in the corners, the text in the shim's 5 x 9 bitmap font.

What the frame does not have, or what is not native yet (the first
failures of the whole path, in the order they would matter to a player):

1. Input reaches no subsystem: the window pumps only its size events. The
   SDL3 keyboard and mouse are created (the shadow), but no event loop
   feeds them (`SDL3Window` makes its own window; it has to adopt the GL
   window and hand its events to `GLWindow::handleEvent`).
2. No cursor is drawn: W3DMouse (polygon, model and animated texture
   cursors) is out with `Win32Mouse`; SDL3Mouse shows SDL system cursors
   only.
3. Text is the shim's bitmap font, not GDI's Arial (section 9: a TrueType
   rasterizer is the next step for text).
4. No sound: `AudioManagerDummy` (the OpenAL device exists in the platform
   layer but is not created by this engine yet).
5. The control bar slides in after a delay of real time
   (`ShowControlBar(FALSE)`: `AnimateWindowManager`, 500 ms, then per
   client frame), and the general's star button blinks per client frame:
   after 300 frames at -O2 the bar is still sliding. Since batch 37b the
   driver pauses logic after its frames and updates the client until the
   animation reports finished (below).
6. Caps report no shaders, so the engine takes its fixed-function terrain,
   water and tree paths (section 8's risk for W3DTreeBuffer and W3DWater:
   not looked at in this frame, which has neither water nor trees in
   view).
7. Not run: Generals (the client is Zero Hour's; `g_gameenginedevice`
   builds the same way), a debug build's assertions beyond the matrix's
   (`headless-milestone.md`, batch 37), the shell map and menus, a display.

### Where the design was wrong or incomplete (found here)

- **`W3DGameClient.h` decides the input devices inline**: a native
  `W3DGameClient` could not be a subclass (the inline definitions are
  emitted with the class's vtable in `W3DGameClient.cpp` and name the
  Windows devices); a native shadow of the header is the least text.
- **W3DMouse is a Win32Mouse**: the W3D-drawn cursors come with the
  Windows mouse device. Natively they need either a `Win32Mouse` fed by
  SDL events or a W3D cursor drawn over SDL3Mouse (not decided; the
  handoff's choice, SDL3Mouse, is what runs).
- **Offscreen windows do not resize their surfaces** (SDL 3.4's offscreen
  driver, above).
- **The engine replaces `operator new` without its nothrow forms**: with
  Mesa's LLVM in the process, an ASan build mixed ASan's nothrow `new` with
  the engine's `delete` (`GameMemoryNull.cpp`; fixed natively by a shadow
  append, `headless-milestone.md`, batch 37).
- **The adapter's device is a second GL context** (Direct3DCreate8 asks the
  factory for one); harmless, but it holds a hidden window and a context
  for the process's life. Since batch 37b it is 16 x 16 (the desktop's mode
  is the configuration's mode list; it was desktop-sized).

### Not verified

A display (everything ran hidden on SDL's offscreen driver), real input,
the window resized at run time with its presented image (offscreen driver),
a real driver reset (simulated with the device's hook), the map frame
against the software device (the mirror of step 1 could carry it, at the
cost of a second full set of textures; the frame is compared with its own
llvmpipe reference grid since batch 37b), performance (no GL state cache
yet), Windows. Hardware drivers for the map frame: run by hand in batch
37b (NVIDIA, radeonsi: within 0.3 per channel of the llvmpipe grid).

### The review fixes (batch 37b)

Fable 5.2's and Astra's reviews of batch 37 (`headless-milestone.md`, batch
37b, has each finding, its fix and the check that failed before it):

- **The map frame against a reference.** `Headless/w3d_frame.cpp` compares
  the frame with a committed grid of 16 x 12 per-cell means
  (`Tests/Native/Data/w3d_frame_reference_{1500,300}.txt`): every compared
  cell within 12 per channel on llvmpipe, 24 on any other driver (measured:
  NVIDIA 0.3, radeonsi 0.2, at most); masked: the debug counters and wall
  clock at the top left, the clock at the top right and the general's star
  button (it blinks per client frame). Run to run the masked frame is
  identical (0.0), at full speed and slowed (one llvmpipe thread on one
  core at nice 19). A permanent self-test rejects a gradient, R/B swapped,
  inverted, mirrored, upside down and noise frames, the control bar
  replaced by terrain rows, the UI missing and a real frame of the map's
  loading screen (kept by a window-service hook during the load).
- **UI readiness.** After its frames the driver pauses logic (the logic
  frame, and so the CRCs and units, stay those of the frames) and updates
  the client until the control bar's `AnimateWindowManager` reports the
  slide finished (at most 120 s and 20,000 frames), then draws one more
  frame. 300 frames pass at full speed (571 client frames, 4 s of waiting)
  and slowed; a hidden bar fails (`RTS_W3D_FRAME_HIDE_CONTROL_BAR`).
  `native_retail_zh_w3d_frame_300` runs 300 frames, the main test 1500.
- **Logic determinism.** Both drivers write a skirmish's "crc: frame N"
  lines to `RUN_DIR/crc.txt`; the frame tests require the headless
  skirmish (a CTest fixture) and fail on a CRC line that differs or is
  missing (`--crc-reference`): frames 0-1400 (1500 frames) and 0-200 (300)
  equal the headless engine's. A W3DDisplay::draw taking a logic random
  value fails them.
- **The device report** is asserted whole: every draw issued, none
  invalid, unsupported (draws or states), lost or refused into a locked
  target, no budget refusal or allocation failure, no GL error; one device
  for the window and Direct3DCreate8's adapter device 16 x 16; each counter
  with a fixture report the verdict must reject.
- **The mirror device** compares every backend-independent getter across
  its devices (render_mirror.h lists them and the exempt ones: identity,
  caps, modes, formats, memory, the primary's own context loss);
  `native_render_mirror` tests it with a lying secondary per getter.
- **The particle angle**: a native shadow of `W3DParticleSys.cpp` converts
  through `Int` (VC6's and x86's value; a negative float to `uint8`
  directly is undefined, GCC on arm64 gives 0); its UBSan suppression is
  gone; `native_shadow_particle_angle` compiles the expression with
  `-fsanitize=float-cast-overflow`. The other float-to-integer conversions
  of the device layer's units were looked at (headless-milestone.md).
- **Smaller**: the money counter's debug log's `%hs` is `%s` natively (a
  shadow; ASan's printf check is on again for the client), WW3D2's
  `asset_report.txt` of debug runs stays in the tests' scratch directories,
  a skip without GL exits 77 (it aborted), and with `RTS_W3D_ANY_DRIVER`
  the isolation binds the GPU's device nodes.

### Next step (recommended)

(Batch 38 did the first part: the event loop, the cursor decision, the
OpenAL manager by a runtime flag, the native entry point and a first run on
a display; section 13.)
`SDL3Window` adopting the GL window (events to the keyboard, mouse and
`GLWindow::handleEvent`), the OpenAL audio manager in the native engine,
then a native entry point (WinMain's role: `CreateGameEngine`, the window,
the main loop) and a first run on a display; the cursor decision above;
the TrueType text; the map frame through the mirror (GL against software)
at a small resolution; a GL state cache measured on this client's frames (295,832 draws in
3177 frames, the loading screen's included).

## 13. The interactive native client (batch 38)

Batch 38 took section 12's hidden-window frame to a client a player can
look at and click on: input, the game's cursors, Generals' client, a real
executable and the main menu (headless-milestone.md, batch 38, has each
step's tests and results). Everything is native-only: new files, native
shadows, native-only platform files, `Tests/Native`, docs.

### The event loop

The platform layer's `SDL3Window` (batch 26: WndProc's cases over SDL's
events) adopts the shim's GL window (`SDL3Window::adopt`: not owned, its
video subsystem reference held) and is the client's event loop
(`W3DNativeGameEngine::serviceWindowsOS`, WinMain's message pump); each
event is forwarded to `GLWindow::handleEvent` first (sizes, moves, the quit
count), and the engine's keyboard and mouse are bound at each pump. WM_CLOSE
is SDL3Window's. One correction to batch 26's text rule: SDL's text input
is on only while the attached gadget is shown (the engine leaves the IME
manager attached to the hidden chat entry).

### The cursor decision

Section 12 left open whether the W3D cursors come from a `Win32Mouse` fed
by SDL or from a W3D cursor over SDL3Mouse. Measured: the retail game
always runs W3DMouse in RM_WINDOWS (`m_winCursors` is TRUE by default and
nothing changes the redraw mode), so the retail look is the `.ANI` files of
`Data\Cursors` shown by the OS, chosen once per drawn frame by W3DMouse.
Decided: `W3DNativeMouse` (a new native class over SDL3Mouse, created by
W3DGameClient.h's shadow) decodes the files natively (`AniCursor`) and
follows W3DMouse's RM_WINDOWS rules (direction, the per-frame change, the
cursor text and tooltip), showing the image either as SDL animated colour
cursors (default on a display: drawn by the OS at the display's rate, as on
Windows; the game renders at 30 frames a second, so an engine-drawn cursor
would lag) or drawn into the frame by the engine (SDL's offscreen and dummy
drivers, where tests can see it, and `RTS_NATIVE_CURSOR=drawn`). The other
redraw modes (W3D model cursors, polygons, DX8 hardware cursors) are
unreachable in retail and not ported. Not chosen: a `Win32Mouse` fed by SDL
events (it is the Windows device: Win32 cursors, ClipCursor, WM_ messages;
compiling it natively would need more shim surface for no gain).

### The executable

`W3DNativeMain.cpp` is WinMain natively and calls the engine's own
`GameMain()`; `generalszh-native` / `generals-native` are built from the
same objects as the test driver. `Tests/Native/tools/native_client.sh` is
the launcher (the install read-only under bwrap, user data in scratch,
`-setCwd` the install). Run on this machine's Wayland display on NVIDIA:
both games reach the main menu over the shell map and quit cleanly on the
window's close request.

### Where the design was wrong or incomplete (found here)

- **The engine starts in its executable's directory** (as on Windows):
  a launcher must pass `-setCwd` (or `-useCwd`).
- **Native memory figures were 0** (`CPUDetectClass::Init_Memory`), which
  silently turned the shell map off and the detail level down
  (headless-milestone.md, batch 38, step 5); a native shadow fills them.
- **The adapter reports no known chipset**, so the recommended detail
  level is Low (not changed).
- **SDL3Mouse drew no cursor text or tooltip** (W3DMouse::draw does): the
  native mouse does.

### Corrections after the review (batch 38b)

Fable 5.2 and Astra reviewed batch 38; batch 38b fixed every finding
(headless-milestone.md, batch 38b, has each one's failing check and
result). What changed in the design:

- **The engine is told the window's focus when it is made**, as WinMain's
  CreateGameEngine does (`setIsActive(isWinMainActive)`): SDL3Window takes
  the window's focus when it adopts it, before the engine exists, and SDL
  sends no event for a focus the window already has. Without it a client
  whose window had the focus from the start stayed inactive (no in-match
  quit menu).
- **Motion is coalesced** in SDL3Mouse (a motion replaces a motion queued
  last), as Windows posts only the latest WM_MOUSEMOVE: a high-rate mouse
  cannot fill the 256-event queue and lose buttons.
- **Mouse positions are the back buffer's pixels.** The GL device presents
  the back buffer stretched over the window's pixels (D3D8's windowed
  rule); the event loop gives SDL3Window the presented size each pump and
  SDL3Mouse scales positions from window pixels to it (the text input area
  back the same way). Stretching, not letterboxing, on both sides: what is
  drawn where the mouse is, is what the engine hit-tests.
- **Minimised**: the shim's `IsIconic` answers the event loop's
  minimised state (`d3d8shim::setMinimized` from `SDL3Window::isMinimized`
  after each pump) and `W3DNativeGameEngine::update` ports
  `Win32GameEngine::update`'s wait: a single player game does not advance
  while minimised; LAN and Internet games go on.
- **Keys held when the focus goes are released** (a key-up message each;
  `Keyboard::resetKeys` released only the modifiers), as DirectInput's
  unacquired keyboard reads them up on Windows: LookAtTranslator keeps its
  own arrow state and latched the scroll otherwise.
- **The OS cursor falls back to the drawn one** for a cursor SDL cannot
  make or set (or whose animation's frames have different hot spots, which
  one SDL cursor cannot have), recorded once per cursor, not retried every
  frame; a one-step file shows the frame its step names. SDL 3.4 is
  required (`SDL_CreateAnimatedCursor`): `find_package(SDL3 3.4)` and a
  compile-time check; no static-frame fallback is kept for older SDL.
- **The .ANI reader is strict about RIFF layout**: the chunks tile the file
  exactly (pad bytes included); the RIFF length is the standard one or, as
  every retail cursor of both games has it, the whole file's size; cycle
  times are summed in 64 bits.
- **The launcher's sandbox is a read-only root**: `--ro-bind / /`, a new
  `/dev` and `/proc`, the GPU's nodes, the scratch directory the only
  writable place; sockets (compositor, X11, sound server) stay reachable
  read-only; output paths from the environment are refused; the scratch
  directory is resolved and checked before anything is made and its
  folders are made inside the sandbox; without bwrap only an install no
  file of which is writable runs.
- **The game's version** (WinMain's `setVersion`, the build's
  `BuildVersion.h`) in the client and the test driver; **screenshots** in
  the user data's `Screenshots` folder (a native shadow of the separator);
  **memory** within the process's cgroup limits (cpudetect's shadow).
- **The shell maps' two debug assertions are retail logic**, pinned to
  the traced state (the Patriot's assisted-targeting laser drawn at the
  other Patriot; an immobile attacker's state machine loop), no longer
  allowed by message alone; the two UBSan suppressions of batch 38 are
  replaced by native shadows (the slider's float-to-Int as VC6 converts,
  the ghost object's mapper as its base class).

### From the menus into a match (batch 39)

A player's report (Generals "could not get into a game": status 139,
nothing printed) led to a test that plays both games from the main menu
into a skirmish and the first USA mission and out again by pushed clicks at
the engine's own window and object positions (`checkMatch`,
headless-milestone.md, batch 39). What it found, and what changed in the
design:

- **Generals' QuotedPrintable.cpp was never ported** to the 4-byte
  `WideChar` (Zero Hour's was): its map names decoded into characters above
  U+FFFF and the skirmish setup crashed in the font. A native shadow
  carries Zero Hour's UTF-16 forms. The lesson for the remaining Generals
  copies: Zero Hour's ported files (`WideCharWire`, `LegacyUnicode`) were
  checked against their Generals counterparts (Recorder.cpp and DataChunk.cpp
  had theirs; QuotedPrintable.cpp was the only one without).
- **Characters above U+FFFF**: the font's Unicode table is 16-bit
  (Windows' `WCHAR`). Natively such a character is typed as a surrogate
  pair (SDL3Window, as WM_CHAR) and drawn as U+FFFD (a native shadow of
  render2dsentence.cpp).
- **The shim's GDI text has Arial's metrics** (cell, ascent, leading,
  every advance, the average width asked for), the bitmap glyphs
  area-sampled into Arial's advances with grey edges: layout as on Windows
  within rounding; the glyph shapes stay the bitmap's. TrueType
  (stb_truetype with the metric-compatible Liberation fonts) is the next
  step for the look, not for the layout.
- **A fatal signal is reported** (the signal, the address, a backtrace)
  before the client ends with it, and the launcher says which signal ended
  it.
- A stored resolution larger than the window (the back buffer stretched
  over it) gives clickable menus with batch 38b's mouse scaling, checked
  end to end at 2560 x 1440 in 800 x 600.

### Corrections after the review of batch 39 (batch 39b)

- **Text above U+FFFF has one native form.** Natively `WideChar` is 32-bit:
  a typed character above U+FFFF is one character (SDL3Window), the form
  a file's or the network's text decodes to (`LegacyUnicode::decode`);
  files and the wire carry Windows' UTF-16 pair. The font draws it as
  U+FFFD, the comparison unsigned (a negative `wchar_t` is above U+FFFF).
  Formats written for MSVC's wide printf are rewritten before the C
  library's `vswprintf` (`%s` is a wide string there; native shadows of
  UnicodeString.cpp and InGameUI.cpp), and the generic wide file I/O moves
  UTF-16 units.
- **The shim's GDI**: fixed-pitch faces (Courier, FixedSys) advance 600/1000
  of the em; extents are 64-bit and fail beyond a LONG. Arial's cell
  heights are not changed without Windows' numbers: a capture tool
  (`Tests/Native/tools/gdi_text_reference.cpp`) records them on Windows
  and a test compares the shim with them once the capture is committed.
- **The fatal-signal report ends with the original signal in every case**:
  SIGPIPE ignored, writes bounded by poll and a deadline, a watchdog alarm
  that re-raises the original signal; kernel faults return to the faulting
  instruction (the core keeps the fault's siginfo); every engine-created
  thread has an alternate stack (`Utility/native_thread_hooks.h`); raw
  return addresses before the symbol names (the loader's lock). The client
  exports its C++ names only (a version script: C names such as GameSpy's
  MD5Init preempted libmd's), and writes a marker the launcher needs before
  it calls a status 128 + N a signal.
- **The match test is deterministic and proves its actions**: the setup's
  factions, start positions and seed are chosen; each action is proved by
  the objects it created (IDs, builder, producer) or the unit's approach to
  the clicked point; in lockstep (clicks with logic paused) the logic CRCs
  do not depend on how the client draws (hidden or shown, window size,
  client frames per logic frame).

### Not verified

The minimised state and the focus only by pushed SDL window events (batch
38b), real input devices and input methods (only pushed SDL events), the OS
cursor's look on a display (its bookkeeping only), sound through a device
(OpenAL Soft's null backend only), movies (batch 42: played hidden only), full screen,
high-density back buffers (batch 43 did both, on SDL's offscreen driver only: headless-milestone.md), a screen capture of the display (the compositor
asks for permission), Windows.

### Next step (recommended)

Superseded by section 14 (batch 41: TrueType text and the detail level).

## 14. TrueType text and the detail level (batch 41)

A hands-on run of the client found the menu text squished and the options
menu's "Alternate Mouse Setup" running into "Double Click Guard" (the
report batch 39 answered with Arial's metrics over the bitmap glyphs).
Batch 41 puts real glyphs behind the shim's GDI calls.

### The font source (a decision, made and written down)

No font is shipped in the repository. The shim finds the files at run time
(`D3D8Shim/Source/TrueTypeFont.{h,cpp}`):

- **Per face, Windows' own file first**, then the metric-compatible
  Liberation file, then Chrome OS's Arimo / Tinos / Cousine (the same
  designs). Arial (`arial.ttf`, `arialbd.ttf`; macOS's `Arial.ttf`,
  `Arial Bold.ttf` in /System/Library/Fonts/Supplemental; Debian's
  `Arial_Bold.ttf`), Times New Roman and Courier New are
  on every Mac and wherever Microsoft's core fonts are installed; Liberation
  Sans, Serif and Mono (SIL OFL 1.1; Arial's, Times New Roman's and Courier
  New's advances and Windows metrics) are packaged by every Linux
  distribution (Arch `ttf-liberation`, Debian `fonts-liberation2`, Fedora
  `liberation-fonts`) and installed on this machine (2.1.5).
- **The directories**: `RTS_NATIVE_FONT_DIR` (a ':'-separated list) instead
  of the built-in list when set; built in: macOS's four font directories,
  then `$XDG_DATA_HOME/fonts` (or `~/.local/share/fonts`), `~/.fonts`, and
  the fonts directory of each `$XDG_DATA_DIRS` entry (default
  /usr/local/share and /usr/share), six levels deep, no fontconfig. A name
  found in an earlier directory wins; the files' names compare without
  case. `RTS_NATIVE_FONT=bitmap` keeps the bitmap font for all text.
- **Faces** (the retail data names Arial, Times New Roman, "Generals",
  Placard MT Condensed, Abadi MT Bold, Courier and Courier New in its
  windows and INI files; Language.ini adds Arial Unicode MS and FixedSys):
  Sans (Arial; "Generals", which FontCharsClass turns into Arial itself;
  Helvetica, Verdana, Placard MT Condensed, Abadi MT Bold, MS Sans Serif,
  Arial Unicode MS and any face not listed: GDI's substitute is Arial), Serif
  (Times New Roman, Times), Mono (Courier, Courier New, FixedSys, Lucida
  Console, Consolas, Terminal), Tahoma (its own file, else Sans's).
- **The fallback**: a family with no file found keeps batch 39's bitmap
  font with Arial's metrics; the client always starts.

Why not ship the fonts: the Liberation files are 300-415 KB each (six for
regular and bold of three families, 2.2 MB of binary in the repository),
the OFL forbids a subset under the reserved name "Liberation" (a subset
would need renaming), the files are a standard package on Linux and the
originals are on every Mac; the tests pin a directory found at configure
time (`RTS_NATIVE_TEST_FONT_DIR`). Shipping them (or a FetchContent of
the release tarball, the repository's convention for third-party code)
stays possible if a target system without them matters.

stb_truetype comes from the repository's existing stb dependency
(`cmake/stb.cmake`: a pinned commit of TheSuperHackers/stb, v1.26, public
domain / MIT, already used for the screenshots' PNG writer), compiled in one
unit with `STBTT_STATIC`.

### What GDI does that is emulated

- **CreateFont**: the scales from the file's own metrics as GDI takes them:
  a negative height is the em (`-MulDiv(points, 96, 72)` from
  FontCharsClass), a positive one usWinAscent + usWinDescent, 0 a 16-pixel
  em; a width asked for is the average character width (tmAveCharWidth:
  the "Generals" fonts ask for 0.4 em), the horizontal scale from it. For
  Arial's substitutes the average is Arial's xAvgCharWidth (904, bold 983),
  not theirs: Liberation Sans' OS/2 table (version 3) averages every glyph
  (1187), which would draw the "Generals" text a quarter narrower than
  Windows. Weight 600 and above takes the bold file; without one the
  regular glyphs are drawn twice a pixel apart and each advance is a pixel
  wider (GDI's simulated bold).
- **GetTextMetrics**: tmHeight = round((winAscent + winDescent) x scale),
  tmDescent = round(winDescent x scale), tmAscent the difference (Arial at
  12 points: 18, 15, 3, as GDI), internal leading the cell minus the em,
  tmExternalLeading GDI's formula (hhea's line gap beyond the Windows
  metrics: 1 at 16 pixels), tmMaxCharWidth hhea's advanceWidthMax, the
  pitch and family with TMPF_VECTOR | TMPF_TRUETYPE.
- **Advances**: each the file's hmtx advance times the scale, **rounded to
  the nearest whole pixel**, no kerning (GDI's ExtTextOut and
  GetTextExtentPoint32 do not kern; the files' kern pairs are ignored).
  Why the nearest pixel: GDI's advances are whole pixels from the hinted
  outlines (or the hdmx table); without hinting, rounding is the unbiased
  estimate of them (a truncation or ceiling would shift every string by
  half a pixel per character), and Liberation's widths equal Arial's
  design widths, so the result equals Windows' wherever hinting does not
  move an advance (at most a pixel per character where it does).
  Measured: "Alternate Mouse Setup" at the options menu's Arial 14 points
  (19 pixels) is 197 pixels and ends at x 381 (its checkbox's text starts
  at 184), left of the next checkbox at 387; "Double Click Guard" 168.
- **Glyphs**: stb_truetype's antialiased coverage, unhinted, 8 bits; the
  engine asks for ANTIALIASED_QUALITY into a 24-bit DIB, white on black,
  and keeps the blue byte as the glyph's coverage (A4R4G4B4's alpha). Each
  glyph is drawn from a whole-pixel pen at the baseline (the cell's top
  plus tmAscent), only the part inside the bitmap and the clip rectangle
  rasterized (a glyph of a 2048-pixel em into a 64 x 32 bitmap costs that
  much); FontCharsClass copies the advance plus `PixelOverlap` (em / 8)
  columns, and no ASCII glyph of Liberation Sans at 16 pixels inks past
  that. Not emulated: hinting (small text is softer than Windows':
  a one-pixel stem between two columns is two greys), and the gasp table's
  bilevel range (Windows draws Arial's 9-16 pixel ems without greys even
  when antialiasing is asked for).
- **Characters**: the unsigned value of the native `wchar_t` (the engine's
  UTF-16 code units up to U+FFFF; the render2dsentence shadow draws a
  character above it as U+FFFD); a character the file lacks, a lone
  surrogate or a value above U+10FFFF draws the font's .notdef glyph (a
  box) with its advance, as GDI. The alternate Unicode font ("Arial Unicode
  MS", for characters above 255 in Asian languages) maps to Sans: no CJK
  glyphs (a CJK face is a later step).
- **Files and threads**: each file mapped read-only once (64 MiB at most)
  and kept for the process; faces are immutable; the search has its own
  mutex, GDI calls the GDI mutex. stb_truetype checks no offsets: before it
  reads a file, the table directory, head / hhea / maxp / hmtx / loca /
  glyf and every glyph location are checked against the file (damaged
  files are refused and the next name taken); the character map is not
  checked further (installed fonts are trusted, as by every font engine).

### The detail level

`W3DShaderManager::getChipset` classes no chipset natively (the shim
reports vendor 0 and pixel shader version 0, which keeps the terrain, road
and water on their fixed-function paths: the backend does not execute
pixel shaders), and cpudetect classes no CPU since the Athlon 64 (AMD's
family 0xF and later: `XX`), which sends GameLOD to the benchmark upstream
fixed at 10 (a 1 GHz Athlon): every native install got Low. A native
shadow of `testMinimumRequirements` (W3DShaderManager.cpp; the
recommendation's only input) maps an unknown chipset on a GPU's GL device
(the shim's `hardwareRenderer`: the renderer string no software
rasterizer's) to DC_GENERIC_PIXEL_SHADER_2_0 and an unclassified CPU to the
presets' Pentium 4, its clock at least 3000 MHz for every CPU (batch 41b: the measured one failed the presets below 1410 MHz and on arm64's 0; batch 41c: also for CPUs cpudetect classes, which it does by the model's low nibble); `getChipset` itself is
unchanged. On this machine's RTX 3090: High (both halves are needed: with
the chipset alone, Low); on llvmpipe: Low; an Options.ini naming a level
keeps it (the engine's rule: the recommendation is written only when the
file names none).

### Where the design was wrong or incomplete (found here)

- **The batch 39 metrics were right; the look was the glyphs.** With
  Arial's advances the options menu no longer overlapped (checked now:
  no two sibling gadgets' text boxes overlap in either game's options
  menu, and the check fails with batch 38's 12-pixel pitch).
- **getGPUPerformanceIndex is never called**: the detail level comes from
  GameLOD.ini's presets, which need both a chipset and a CPU class.
- **The arrow-key scroll check measured distances**, which follow the
  frame time: the camera scrolls by the frame's time and settles its pivot
  by time after a scroll (batch 40's failure: 191 units held, 18.7 of
  settling). It now counts frames of the scroll state.

### Not verified

Windows' numbers for Arial at the engine's sizes (the capture tool of batch
39b still waits for a Windows machine; the advances are Arial's design
widths rounded, the cell heights from usWinAscent / usWinDescent), macOS
(its font directories and Arial.ttf by inspection only), a font other than
Liberation 2.1.5 (Liberation 1.x, Arimo, Microsoft's Arial: the code reads
their tables the same way; not run), CJK text, the look on a display by a
person (screenshots of the hidden client only).

### Next step (recommended)

A skirmish played by hand on the display (the scripted one runs, batch
39), the capture of Windows' GDI numbers (batch 39b's tool), a CJK face
for the alternate Unicode font, light hinting or stem snapping if the
small text is too soft, the FFmpeg video player with an OpenAL movie
stream, OpenAL as the client's default once heard, full screen and
high-density windows; the map frame through the mirror device and a GL
state cache remain from section 12.
