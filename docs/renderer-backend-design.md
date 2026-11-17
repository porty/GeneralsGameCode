# Renderer backend design (phase 3a)

Status: batch 28, 2026-11-18. The interface (`rb::Device`) and an offscreen
software reference backend exist as a library behind the default-off CMake
option `RTS_BUILD_RENDER_BACKEND`; nothing in the game or the Windows builds
uses them yet. This document records how the engine reaches the renderer
today (measured on this tree), where the backend seam is and why, the
interface, what of Direct3D 8's fixed-function pipeline a backend has to
emulate, the recommended first real backend, the software backend and its
tests, and the first wiring step with its risks. What was verified and what
was not is listed at the end.

The decision recorded in [renderer-strategy.md](renderer-strategy.md) and the
handoff is option (d), a new backend interface. This study keeps that
decision but moves the seam: the evidence below shows that the
`DX8Wrapper` API is neither narrow nor complete, and that the layer below
which only GPU calls remain is the set of Direct3D 8 device calls the engine
makes, about 80 of them.

## 1. How the engine reaches the renderer

Measured with grep over the renderer library (`Core/Libraries/Source/WWVegas/WW3D2`
and Zero Hour's `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2`, 34 more
units: meshes, shaders, materials, scene, camera, particles, 2D) and the W3D
device (`Core/GameEngineDevice`, `GeneralsMD/Code/GameEngineDevice`), with
`//` and `/* */` comments removed first (a small stripper, string literals
kept). Counts are source occurrences, not runtime calls. The state lists also
exclude `dx8wrapper.cpp`'s debug name tables (its lines 3800-4445, which name
every D3D8 enumerator). `renderer-strategy.md`'s 76 render states, 31 stage
states and 26 combiner operations counted those tables and comments, and its
220 raw device uses did not include Zero Hour's WW3D2 directory; counted with
comments, this tree has 2,522 `DX8Wrapper::` sites and 230 device accesses.
The measurement is `python3 -I Tests/Native/tools/d3d8_usage.py . D3D8_H`
(the SDK's or MinGW's `d3d8.h` for the interfaces' method names; methods are
matched by name, so a name two interfaces share, such as `GetDeviceCaps`,
counts for both).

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
            DX8Wrapper (state cache, transforms, lights, buffers, draws)   2,471 call sites, 193 methods
              DX8CALL(...) -> IDirect3DDevice8                            the device calls
    ...and directly, around DX8Wrapper:                            220 _Get_D3D_Device8 sites in 24 files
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
| `DX8Wrapper::` call sites / distinct methods | 2,471 / 193 |
| Most used (with comments) | `Set_DX8_Texture_Stage_State` 701, `Set_DX8_Render_State` 223, `_Get_D3D_Device8` 230, `Set_Texture` 117, `Set_Shader` 76, `Set_Material` 61, `Apply_Render_State_Changes` 61, `Draw_Triangles` 53, `Set_Transform` 52 |
| Where the stage states are set | W3DShaderManager 433, TerrainTex 197, W3DWater 38, dx8wrapper 33, W3DSmudge 12, ... |
| Files using the device directly (`_Get_D3D_Device8`, `IDirect3DDevice8`) | 24 (14 W3D device files, 10 in WW3D2: the wrapper, caps, buffers, the web browser, `ww3d.cpp`) |
| `IDirect3DDevice8` methods called (of 94 besides `QueryInterface`/`AddRef`/`Release`) | **54**: `SetRenderState` 89, `SetTextureStageState` 85, `SetTexture` 72, `SetVertexShader` 24, `SetPixelShader` 22, `Reset` 22, `SetStreamSource` 15, `DeletePixelShader` 15, `DrawPrimitiveUP` 13, `SetVertexShaderConstant` 12, `SetIndices` 12, `SetTransform` 11, `DrawIndexedPrimitive` 11, `Clear` 11, `SetPixelShaderConstant` 10, `TestCooperativeLevel` 8, `SetRenderTarget` 7, `UpdateTexture` 5, `CreatePixelShader` 5, `ShowCursor` 4, `GetRenderTarget` 4, `GetRenderState` 4, `GetDepthStencilSurface` 4, `CreateImageSurface` 4, `GetDeviceCaps` 3, `CopyRects` 3, `SetCursorProperties` 2, `ResourceManagerDiscardBytes` 2, `ProcessVertices` 2, `Present` 2, `LightEnable` 2, `GetTransform` 2, `GetDisplayMode` 2, `GetBackBuffer` 2, `DeleteVertexShader` 2, `CreateVertexBuffer` 2, `CreateTexture` 2, `CreateIndexBuffer` 2, and once each `ValidateDevice`, `SetViewport`, `SetMaterial`, `SetLight`, `SetGammaRamp`, `SetCursorPosition`, `SetClipPlane`, `GetViewport`, `GetIndices`, `GetFrontBuffer`, `GetAvailableTextureMem`, `EndScene`, `DrawPrimitive`, `CreateVertexShader`, `CreateAdditionalSwapChain`, `BeginScene` |
| `IDirect3D8` methods called (of 13) | 11: adapter count, identifier, mode count/enumeration, display mode, device type/format/depth-stencil/multisample checks, caps, `CreateDevice` |
| Resource methods called | textures/surfaces: `LockRect`/`UnlockRect` (20/22), `GetSurfaceLevel` 19, `GetLevelCount` 15, `GetLevelDesc` 7, `GetDesc`, `SetLOD` 4, `Get/SetPriority`, `UnlockBox`; buffers: `Lock`/`Unlock` (58/49), `GetDesc`; swap chain: `Present`, `GetBackBuffer` |
| D3DX (not a GPU API) | `D3DXFilterTexture` 6, `D3DXCreateTexture` 4, `D3DXAssembleShader` 4, `D3DXLoadSurfaceFromSurface` 3, `D3DXGetFVFVertexSize` 3, `D3DXGetErrorStringA` 2, `D3DXCreateTextureFromFileExA` 1; the math is `Utility/d3dx8math_compat.h` natively already |
| Render states set | 53: alpha blend/test (`ALPHABLENDENABLE`, `ALPHAFUNC`, `ALPHAREF`, `ALPHATESTENABLE`, `SRCBLEND`, `DESTBLEND`, `BLENDOP`), depth (`ZENABLE`, `ZFUNC`, `ZWRITEENABLE`, `ZBIAS`: 8 in `dx8renderer.cpp`), stencil (all 8), fog (`FOGENABLE`, `FOGCOLOR`, `FOGSTART`, `FOGEND`, `FOGTABLEMODE`, `FOGVERTEXMODE`, `RANGEFOGENABLE`), lighting (`LIGHTING`, `AMBIENT`, 4 material sources, `COLORVERTEX`, `NORMALIZENORMALS`, `SPECULARENABLE`), `CULLMODE`, `FILLMODE`, `SHADEMODE`, `DITHERENABLE`, `CLIPPING`, `COLORWRITEENABLE`, `TEXTUREFACTOR`, `WRAP0` (W3DWater), `SOFTWAREVERTEXPROCESSING`, `PATCHSEGMENTS`, point sprites (`POINTSIZE*`, `POINTSCALE*`, `POINTSPRITEENABLE`; W3DSnow). Only in commented-out code: `LOCALVIEWER`, `VERTEXBLEND`, `WRAP1-7`, `CLIPPLANEENABLE` (W3DWater's clip plane) |
| Texture stage states set | 27 (all but `MIPMAPLODBIAS`, `MAXMIPLEVEL`, `ALPHAARG0`, `RESULTARG`), with `TCI_PASSTHRU`, `TCI_CAMERASPACEPOSITION`, `TCI_CAMERASPACENORMAL`, `TCI_CAMERASPACEREFLECTIONVECTOR` and `TTFF_COUNT2/COUNT3/PROJECTED` |
| Combiner operations | 17 of 26: `DISABLE`, `SELECTARG1/2`, `MODULATE`, `MODULATE2X`, `ADD`, `ADDSIGNED`, `ADDSIGNED2X`, `SUBTRACT`, `ADDSMOOTH`, `BLENDTEXTUREALPHA`, `BLENDCURRENTALPHA`, `MODULATEALPHA_ADDCOLOR`, `BUMPENVMAP`, `BUMPENVMAPLUMINANCE`, `DOTPRODUCT3`, `MULTIPLYADD`; arguments `DIFFUSE`, `CURRENT`, `TEXTURE`, `TFACTOR` with `COMPLEMENT` and `ALPHAREPLICATE` |
| Blend factors / compare / stencil ops | 9 / 7 / 5 |
| Formats named | 38 (`formconv.cpp` maps all of them; the textures the game ships are DXT1/3/5 `.dds`, 16/32-bit `.tga`) |
| Vertex formats | FVF bits `XYZ`, `XYZRHW`, `XYZB4` with `LASTBETA_UBYTE4`, `NORMAL`, `DIFFUSE`, `SPECULAR`, `TEX1-8`, `TEXCOORDSIZE1-4`; primitive types: triangle lists, strips, fans; point lists (W3DSnow only) |
| Programmable | 16 shader sources (`.nvp`/`.nvv`: terrain, road and noise variants, trees, water waves, motion blur, monochrome) loaded at run time as compiled `.pso`/`.vso` from the shader archives; 4 pixel shaders assembled at run time (`D3DXAssembleShader`: three in W3DWater, one in the frame capture) |
| Render to texture | `Create_Render_Target`/`Set_Render_Target`: W3DProjectedShadow (shadow decals), W3DWater (reflection), texproject (projectors), the frame capture; depth textures for shadow maps (`Set_Shadow_Map`) |
| Other | `WRAP0` only in W3DWater; user clip planes only in the wrapper (W3DWater's use is commented out); `ProcessVertices` in HeightMap; the 3 `D3DUSAGE_DYNAMIC` buffer users (shadows, snow, water) plus the dynamic VB/IB pools |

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
- 220 call sites (230 with comments) in 24 files bypass it: the terrain, water, shadow, shroud,
  smudge, snow, tree and shader manager code holds the device and calls it
  directly (`DX8Wrapper::_Get_D3D_Device8()->SetTextureStageState(...)`).
  Routing them through the wrapper is a rewrite of the W3D device, touching
  Windows text in every one of those files;
- about half of its methods are not GPU work: statistics, registry,
  enumeration of name strings, the state cache.

**(C) The device calls (chosen).** Every path, through the wrapper or around
it, ends in the same 54 `IDirect3DDevice8` methods, 11 `IDirect3D8` methods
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

The 80-odd methods are not a D3D8 emulation in the sense of option (c) of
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
  layout. `Caps` holds the `D3DCAPS8` fields DX8Caps and `getChipset` read;
  `AdapterIdentity` the identifier fields. Resources are handles
  (`TextureHandle`, `BufferHandle`, `ShaderHandle`): small integers in
  creation order.
- `Device.h`: `rb::Device`, an abstract class. Groups: adapter and caps;
  lifetime and presentation (`reset` = `CreateDevice`/`Reset`, `status` =
  `TestCooperativeLevel`, begin/end scene, present, gamma ramp); resources
  (`createTexture` covers 2D/cube/volume textures, render targets,
  depth-stencil and image surfaces; `lockTexture`/`unlockTexture`,
  `copyTexture` = `CopyRects`/`UpdateTexture`, `setTextureLod`;
  `createBuffer`/`lockBuffer`/`unlockBuffer`; `createVertexShader`/
  `createPixelShader` from D3D8 shader tokens); render targets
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

1. **D3D8 numeric values.** `DX8Wrapper` indexes `RenderStates[256]` and
   `TextureStageStates[stage][32]` by D3D8 value and the 24 bypassing files
   pass D3D8 enumerators; equal values mean wiring is a type change, not a
   translation table, and a DX8 backend (Windows) is a cast. Checked against
   the SDK headers by `native_render_backend_d3d8_values` (section 7).
2. **WW3DFormat values for formats.** The engine's texture code already
   chooses formats in `WW3DFormat` (`formconv.cpp` maps them to D3D8).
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
   `D3DX` (a CPU library: mip filtering, surface conversion, shader
   assembly; it goes into the adapter, natively), the registry and device
   name strings, `ValidateDevice` (answered from caps), `ProcessVertices`
   (one use in HeightMap; the adapter runs it on the CPU through the
   backend's vertex transform or HeightMap's fallback).
6. **Single-threaded**, as the engine creates the D3D8 device (no
   `D3DCREATE_MULTITHREADED`); the texture loader's thread only prepares
   system-memory surfaces.

## 4. What a backend must emulate of D3D8's fixed-function pipeline

Every item is used by the engine (section 1). "Reference" says what the
software backend does with it.

| Area | D3D8 semantics to reproduce | Reference |
| --- | --- | --- |
| Vertex formats | FVF decoding: position (`XYZ`, pretransformed `XYZRHW`, `XYZB1-5` blend weights with `LASTBETA_UBYTE4` indices), normal, point size, diffuse and specular `D3DCOLOR` (BGRA bytes), up to 8 texture coordinate sets of 1-4 floats; strides; `DrawPrimitiveUP` resets stream 0 | yes, except blend weights (counted) |
| Transform | row vectors, `v * World * View * Projection`; normals by the inverse transpose of world-view; `NORMALIZENORMALS` | yes |
| Clipping | homogeneous near (`z >= 0`) and far (`z <= w`) planes, guard band; user clip planes in world space (`CLIPPLANEENABLE`: the wrapper supports them, no live caller); pretransformed vertices are only scissored | yes |
| Lighting | per vertex in camera space: `emissive + ambient * RS_AMBIENT + sum(atten * spot * (ambient * La + diffuse * Ld * max(N.L, 0)))`, alpha from the diffuse source; directional, point (range, `1/(a0 + a1 d + a2 d^2)`), spot (theta/phi/falloff); material sources (`COLOR1`/`COLOR2`/`MATERIAL`) gated by `COLORVERTEX` and the vertex having the color; specular (the game never sets `LOCALVIEWER`, so D3D8's default, a local viewer, applies); without lighting the vertex colors pass (white / black when absent) | yes; the non-local view vector, (0,0,-1), is unverified and unused |
| Texture coordinates | `TEXCOORDINDEX` set selection and generation (`TCI_*` camera-space position, normal, reflection); coordinates padded with 1 then 0; texture matrices per stage (`TTFF_COUNTn`, `PROJECTED`): a 2D coordinate is `(u, v, 1, 0)`, so a 2D transform's translation lives in the third row | yes (the third-row rule is a test) |
| Stage combiner | 8 stages, all 26 operations (17 used), arguments `DIFFUSE`/`CURRENT`/`TEXTURE`/`TFACTOR`/`SPECULAR`/`TEMP` with `COMPLEMENT`/`ALPHAREPLICATE`, `ARG0` for the triadic ops, `RESULTARG`; color and alpha separately; `DOTPRODUCT3` replicates into alpha; each stage saturates; stage 0's `CURRENT` is the diffuse color; a disabled color op ends the cascade; `BUMPENVMAP(LUMINANCE)` perturbs the next stage's coordinates by the 2x2 matrix (and scales its color) | yes; what an unbound stage's `TEXTURE` argument returns is not specified by D3D8 and W3D never relies on it (untextured shaders select `DIFFUSE`); the reference answers opaque white |
| Sampling | point/linear magnification and minification, mipmaps (`MIPFILTER` none/point/linear, `MIPMAPLODBIAS`, `MAXMIPLEVEL`, `SetLOD`), anisotropic (used by the texture filter settings), wrap/clamp/border(`BORDERCOLOR`) per axis (mirror modes exist in D3D8, unused), cube maps (face selection as D3D), volume maps; texel centers at half-texel offsets; `WRAP0` cylindrical coordinate wrapping (W3DWater) | yes; anisotropic and cubic sample as linear, `WRAPn` not emulated (both counted) |
| Formats | the 25 `WW3DFormat`s as textures: 8/16/24/32-bit RGB(A), L8/A8L8/A4L4, A8, DXT1-5 (DXT1's 1-bit alpha mode), signed bump formats; `P8` has no palette support anywhere in the game's paths | yes (P8 reads as luminance) |
| Per pixel | specular add (`SPECULARENABLE`), fog (vertex or table mode; linear/exp/exp2; range fog; for pretransformed vertices or without vertex fog the specular alpha is the fog factor), alpha test on the 8-bit alpha, stencil (func, ref, mask, write mask, 8 ops incl. wrapping/saturating), depth (`ZFUNC`, `ZWRITEENABLE`, `ZBIAS` 0-16), blending (13 factors incl. `BOTHSRCALPHA`/`BOTHINVSRCALPHA`/`SRCALPHASAT`, 5 ops), `COLORWRITEENABLE`; dithering may be ignored | yes; `ZBIAS` is implementation-defined in D3D8: one unit is 256/2^24 of the depth range |
| Rasterization | D3D8/9 pixel centers on integer coordinates (GL and Vulkan sample at +0.5: a GPU backend shifts by half a pixel), top-left fill rule, culling by screen-space winding with y down (`CULL_CCW` default, W3D culls `CW`), flat shading from the first vertex (second for fans), `FILLMODE` wireframe/point | yes, except non-solid fill (counted) |
| Primitives | triangle lists/strips/fans; point lists with point sprites and scale (W3DSnow); lines are not used | points not rasterized (counted) |
| Render targets | render-to-texture (shadows, water reflection, projectors), separate depth-stencil surfaces and depth textures (shadow maps), `CopyRects`/`UpdateTexture`, front buffer read-back | yes |
| Resources | lock semantics (`DISCARD`/`NOOVERWRITE` on dynamic buffers, read-only locks, sub-rectangle and volume box locks, compressed formats lock whole blocks), managed vs default pool (default-pool resources are lost on `Reset`), `SetLOD` | locks yes; nothing is ever lost in memory |
| Shaders | vs.1.1 and ps.1.1-1.4 token streams from the shader archives and `D3DXAssembleShader`; constants | not executed: caps report version 0, which makes `W3DShaderManager::getChipset` choose the fixed-function terrain, road and water paths (`DC_GENERIC_PIXEL_SHADER_1_1` and above select the shader paths); W3DTreeBuffer's vertex shader and the water's pixel shaders need checking for fallbacks |
| Gamma | `SetGammaRamp` | accepted, ignored |

## 5. The first real backend: OpenGL 3.3 core, then SDL3 GPU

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
  `std::sqrt` is exact; `std::pow`, `std::exp`, `std::cos`, `std::log2`
  (specular, exp fog, spot cones, mip LOD) come from the C library, so
  images that use them are pinned per platform (the pinned scenes avoid
  specular and spot lights).
- **What it does not do is counted**, never guessed: `stats()` has
  `unsupportedDraws` (points, lines, vertex or pixel shaders bound,
  non-solid fill) and `unsupportedStates` (vertex blending, `WRAPn`, point
  sprites, anisotropic/cubic filters). The tests assert both are zero for
  their scenes.
- **Caps** report no shaders, 4 simultaneous textures, 8 blend stages, cube
  and volume maps, bump mapping and `DOTPRODUCT3`, all 26 operations; the
  adapter identity has vendor id 0, so `getChipset` classifies by caps.

`rb::Recorder` wraps any `rb::Device` and records every call as a line of
text: handles as creation-ordered integers, floats as bit patterns, the
bytes written into a locked resource as an FNV-1a 64 digest at unlock, the
bytes each draw consumes as a digest, and for each draw a `DrawRecord` (type,
counts, FVF, bound textures, the 256 render states and 8x32 stage states,
and a digest of the whole fixed-function state: transforms, material, enabled
lights, viewport, target). `hash()` digests the stream; `write()` saves it.

## 7. Tests

All `native_`-prefixed, registered with `RTS_BUILD_RENDER_BACKEND=ON`
(`Tests/Native/render_backend.cmake`); pins in
`Tests/Native/Data/render_backend_golden.txt` (`NAME IMAGE-HASH STREAM-HASH`).

- `native_render_backend` (`Tests/Native/render_backend.cpp`): 56 checks
  with values worked out by hand: the top-left rule (a right triangle covers
  exactly the 10 pixels with x + y < 4; a quad split along either diagonal,
  drawn additively, covers the same pixels once each, with 12 pixel centers
  on the shared edge; a closed 12-triangle fan), Gouraud and flat shading,
  point and bilinear sampling (D3D9 texel mapping), DXT1 four- and
  three-color blocks, the combiner (`ADD`, `MODULATE2X`, `COMPLEMENT`,
  `DOTPRODUCT3` alpha replication, `BLENDTEXTUREALPHA`), blending, alpha
  test, depth order and write mask, stencil `INCR`/`EQUAL`, color write mask,
  culling, near-plane and behind-camera clipping, a user clip plane,
  directional lighting head-on and at 45 degrees, linear vertex fog,
  specular-alpha fog for pretransformed vertices, mip level selection on
  8x8/4x4/2x2 pixels, the 2D texture transform's third-row translation; then
  a composite scene (perspective, two lights, a mipmapped bilinear R5G6B5
  checker from vertex and index buffers, fog, a stencil mask, a blended
  triangle through it, an alpha-tested cutout) rendered twice through the
  recorder (same image, same stream), its 4 draw records checked field by
  field, and its image and stream digests compared with the pins. Writes
  `composite.ppm` and `composite.stream.txt` to the build tree.
- `native_render_backend_d3d8_values` (`render_backend_d3d8_values.sh`):
  compiles `render_backend_d3d8_values.cpp` with `i686-w64-mingw32-g++
  -fsyntax-only`: `static_assert`s that every enumerator in `Types.h` equals
  its `<d3d8.h>` counterpart, that `Matrix4`, `Viewport`, `Material`,
  `Light`, `Rect`, `Box` have the sizes of their D3D8 structs, and that the
  formats equal `WW3DFormat`/`WW3DZFormat`; then compiles it again with one
  wrong pair added, which must fail. Skipped (77) without the cross compiler.
- `native_retail_zh_render`, `native_retail_generals_render` (label
  `retail`; `retail_render.sh`, isolated by bwrap like the other retail
  tests, the install's listing compared after the run, 77 without the
  install or bwrap): `Art/W3D/PMFireHydrt.W3D` (Zero Hour) and
  `PMFireHydrt2.W3D` (Generals) read from the archives through the engine's
  file system (`headless::Startup`), their mesh chunks parsed (52 vertices,
  26 triangles), their textures found as the game's loader finds them
  (`pmfirehydrt.dds` before the `.tga` the model names: DXT5, 32x32, 6
  levels) and uploaded block for block; drawn with W3D's conventions
  (right-handed camera, `D3DXMatrixPerspectiveFovRH`, V flipped as
  `meshmdlio.cpp` does, `CULL_CW` as `ShaderClass` sets). Checked: one
  indexed lit textured draw with 26 triangles, the texture's format, size
  and levels, 10 of 26 triangles culled and the culled image equal to the
  unculled one (front faces survive `CULL_CW`: with `CULL_CCW` instead, 4599
  pixels differ and the test fails, tried by hand), the model covering more
  than 5% of the frame, and the pinned image and stream digests. Writes the
  PPM and the stream to the build tree.

Updating a pin after a deliberate change: run the test executable with
`--update` (`native_render_backend_test --golden FILE --out DIR --update`;
`sh Tests/Native/retail_render.sh zh EXE ROOT FILE OUT --update`, which binds
the golden file writable), look at the new PPM, commit the line.

## 8. The first wiring step and its risk

**Step 1: compile `z_ww3d2` natively against a D3D8 compatibility header
backed by `rb` types.** Today 109 of `z_ww3d2`'s 110 units stop at
`<d3d8.h>` ([native-compile-coverage.md](native-compile-coverage.md)). Add,
for native builds only (a new include directory selected by
`RTS_BUILD_RENDER_BACKEND`, nothing in the Windows include path), a
`d3d8.h`/`d3d8types.h`/`d3d8caps.h` that define the D3D8 enumerators as
the `rb` values, the structs as the `rb` structs, and `IDirect3D8`,
`IDirect3DDevice8`, `IDirect3DTexture8`/`CubeTexture8`/`VolumeTexture8`/
`Surface8`/`VertexBuffer8`/`IndexBuffer8`/`SwapChain8` as C++ classes with
exactly the methods of section 1, plus a `d3dx8.h` with the 7 D3DX functions.
Progress measure: the compile coverage count (109 failures to 0), as it was
for the engine; nothing links or runs yet.

**Step 2: implement those classes over `rb::Device`** (the adapter: COM-style
reference counts, `HRESULT`s, `D3DX` mip filtering and surface conversion
on the CPU, `SetVertexShader(DWORD)` split into `setFvf`/`setVertexShader`),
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

- *Windows:* none from steps 1-2. The headers are a separate include
  directory used only by native builds with the option on; WW3D2's and the
  W3D device's source text does not change. The `-E -P` comparison of all
  Windows units stays the check.
- *Semantic:* the adapter must reproduce D3D8 where the engine relies on
  undocumented or driver behavior: default states after `Reset`, lost
  default-pool resources (the engine's `DX8_CleanupHook` re-creates them;
  the software device never loses anything, so that path goes untested
  until a GPU backend can lose its context), dynamic buffer lock patterns
  (`DynamicVBAccessClass` relies on `NOOVERWRITE` appends), and the shader
  version the caps report deciding which terrain and water paths run.
  `W3DTreeBuffer`'s vertex shader and W3DWater's pixel shaders must be
  checked for fixed-function fallbacks before the device code is wired; if a
  path has none, the backend needs a vs.1.1/ps.1.x translator (16 small
  shaders plus 4 assembled ones), which is real but bounded work.
- *64-bit:* `DX8Wrapper` stores the FVF or a shader handle in one `DWORD`
  (`Vertex_Shader`); the adapter's shader handles are small integers, so
  that holds; any place that stores a pointer in a `DWORD` shows up as a
  compile error in step 1.
- *Scale:* 24 files call the device directly; the adapter makes them compile
  unchanged, so their migration to `rb::Device` calls (option (d)'s
  "finish the seam" in source form, upstreamable, no-cost on Windows when
  the DX8 backend is a cast) can follow at any pace, or never.

## 9. Verified and not verified

Verified (batch 28): everything in section 7 passes in the matrix trees
(GCC ASan+UBSan, Clang ASan+UBSan, GCC -O2; the image and stream pins are
the same in all three); the D3D8 values against MinGW's `<d3d8.h>`; the
retail tests over the Steam installs, isolated, the installs unchanged.
The measurements of section 1 are greps (commands in `headless-milestone.md`,
batch 28).

Not verified: anything on a GPU; any comparison of the software backend's
images with real Direct3D 8 output (no Windows run, no D3D8 reference
rasterizer here): the rules in section 4 come from the D3D8 documentation as
remembered and from what the tests pin, and a GPU backend compared with a
Windows capture is the real check; the specular non-local view vector, the
unbound-stage answer and `ZBIAS`'s unit; arm64 and macOS images (the pins
are x86-64's; `-ffp-contract=off` is there for arm64 but the libm functions
may differ); performance; shaders; the adapter and everything of section 8.
