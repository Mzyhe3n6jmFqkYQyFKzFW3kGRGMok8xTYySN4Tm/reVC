# D3D12 and Vulkan Backends for librw

A survey of librw's platform interface, the contract a third backend has to satisfy,
and a phased plan for adding D3D12 and Vulkan as **tier 2** backends behind a startup
setting, without disturbing the **tier 1** D3D9 and GL3 paths.

---

## 1. What exists today

reVC renders through librw. Between the game and the GPU there are four layers:

| Layer | Where | What it decides |
| :--- | :--- | :--- |
| Game | `src/` | what to draw: atomics, materials, render states, im2d/im3d, custom pipelines |
| Rw* wrapper | `src/fakerw/fake.cpp` | maps the classic RenderWare API onto librw; also where a native `.txd` texture is converted to the running platform (`RwStreamRead` → `Raster::convertTexToCurrentPlatform`, fake.cpp:522) |
| librw core | `vendor/librw/src/*.cpp` | platform-independent objects (Geometry, Material, Atomic, Camera, Raster, Texture), and dispatch through `engine->device` and `engine->driver[]` |
| librw platform | `vendor/librw/src/d3d`, `src/gl` | the actual API calls: device creation, rasters, shaders, draw calls |

Two facts about that last layer matter for everything that follows.

**The platform is chosen at compile time.** `base.cpp:28-38` sets
`rw::platform` from `RW_D3D9` / `RW_GL3` / `RW_PS2`, and `engine.cpp:311-319` picks
`engine->device` from the same macros. `premake5.lua:293` and `:299` turn a platform
name into exactly one of `RW_D3D9` or `RW_GL3`. So "the backend" is a property of the
binary today, not of the run.

**But almost nothing below that point is compile-time.** `rw::platform` is a mutable
`int32` global (`rwbase.h:552`, `base.cpp:28`). `engine->driver` is an array indexed by
platform (`rwengine.h:182`). `Engine::open` fills **every** slot with a null driver
(`engine.cpp:324-339`) and `Engine::start` constructs the driver plugins, so each
platform overrides only its own slot (`engine.cpp:358-359`, `d3d9.cpp:32-49`).
`Raster::create(..., platform)` takes a platform argument and defaults to
`rw::platform` (`raster.cpp:67`), and every raster operation dispatches through
`engine->driver[this->platform]` (`raster.cpp:80-184`). `Atomic::getPipeline` reads
`engine->driver[platform]->defaultPipeline` (`clump.cpp:597`), and `InstanceDataHeader`
carries the platform it was built for (`rwobjects.h:487`).

That is the whole reason a runtime tier switch is possible at all: the dispatch
machinery is already per-object and per-call. What is compile-time today is the
*device selection* and the `EngineOpenParams` type, not the rendering model.

---

## 2. The platform contract

Everything a backend has to provide, with the D3D9 counterpart named for each item.
A backend is complete when every row has an implementation; the tier-2 backends will
land that table in the order given in section 7.

### 2.1 Identity, registration, lifetime

| # | Item | D3D9 counterpart | Notes |
| :-- | :--- | :--- | :--- |
| 1 | Platform enum value | `PLATFORM_D3D9 = 9` (`rwbase.h:563`) | add `PLATFORM_D3D12`, `PLATFORM_VULKAN` before `NUM_PLATFORMS`; the low byte becomes the plugin id, so both fit |
| 2 | Initial value of `rw::platform` | `base.cpp:34` | compile-time default, overridable at runtime by the selector |
| 3 | Raster plugin id | `ID_RASTERD3D9` (`rwbase.h:640`) | one per platform, used for the native-raster offset |
| 4 | Native-data plugin | `ID_NATIVEDATA`, `registerNativeDataPlugin` (`d3d9.cpp:333`) | serialises platform geometry into `.dff` |
| 5 | `registerPlatformPlugins()` | `d3d9.cpp:60` | called unconditionally from `engine.cpp:280`; must exist even when the backend is disabled |
| 6 | Driver plugin registration | `d3d9.cpp:63` (`Driver::registerPlugin(PLATFORM_D3D9, 0, ...)`) | open/close callbacks wire the driver table |
| 7 | `EngineOpenParams` | `rwd3d.h:12` (`HWND window`) | **one definition only** — see the obstacle in section 5 |
| 8 | Device instance | `d3d::renderdevice` (`rwd3d.h:32`) | copied into `engine->device` at open |
| 9 | Device selection | `engine.cpp:315` | `#ifdef` today; becomes a table lookup for tier 2 |

### 2.2 The `Device` struct — 2 floats and 16 function pointers

| # | Entry | D3D9 implementation | What it must do |
| :-- | :--- | :--- | :--- |
| 10 | `zNear`, `zFar` | `d3ddevice.cpp` device literal | depth range for im2d |
| 11 | `beginUpdate(Camera*)` | `d3ddevice.cpp:1262` | build view/projection into `cam->devView`/`devProj`, handle resize, begin the frame |
| 12 | `endUpdate(Camera*)` | `:1360` | end the frame |
| 13 | `clearCamera(Camera*, RGBA*, mode)` | `:1366` | honour `CLEARIMAGE`/`CLEARZ`/`CLEARSTENCIL` |
| 14 | `showRaster(Raster*, flags)` | `:1384` | present, honour `FLIPWAITVSYNCH`, survive a lost device |
| 15 | `rasterRenderFast(Raster*, x, y)` | `:1410` | blit one raster into the current context |
| 16 | `setRenderState(state, value)` | `:652` `setRwRenderState` | the 25 portable states of `rwrender.h` |
| 17 | `getRenderState(state)` | `:792` `getRwRenderState` | state cache read-back |
| 18 | `im2DRenderLine` | `d3dimmed.cpp:86` | |
| 19 | `im2DRenderTriangle` | `:95` | |
| 20 | `im2DRenderPrimitive` | `:119` | 7 primitive types, stream the vertices, bind im2d shaders |
| 21 | `im2DRenderIndexedPrimitive` | `d3dimmed.cpp` | same with an index buffer |
| 22 | `im3DTransform` | `d3dimmed.cpp` | CPU-transform into the im3d vertex buffer |
| 23 | `im3DRenderPrimitive` | `d3dimmed.cpp` | |
| 24 | `im3DRenderIndexedPrimitive` | `d3dimmed.cpp` | |
| 25 | `im3DEnd` | `d3dimmed.cpp` | release the im3d buffer |
| 26 | `system(DeviceReq, arg, n)` | `d3ddevice.cpp:1953` | 16 requests (below) |

`DeviceReq` (`rwengine.h:4-37`), all 16 to answer:

```
DEVICEINIT, DEVICETERM, DEVICEOPEN, DEVICECLOSE, DEVICEFINALIZE,
DEVICEGETNUMSUBSYSTEMS, DEVICEGETCURRENTSUBSYSTEM, DEVICESETSUBSYSTEM,
DEVICEGETSUBSSYSTEMINFO, DEVICEGETNUMVIDEOMODES, DEVICEGETCURRENTVIDEOMODE,
DEVICESETVIDEOMODE, DEVICEGETVIDEOMODEINFO,
DEVICEGETMAXMULTISAMPLINGLEVELS, DEVICEGETMULTISAMPLINGLEVELS,
DEVICESETMULTISAMPLINGLEVELS
```

On D3D12 the "video mode" list is the adapter's display modes the swap chain can
present, and multisampling is the sample count the swap chain and depth buffer accept.
On Vulkan both come from the surface capabilities. Both may be single-entry lists in
phase 1.

### 2.3 The `Driver` struct — raster and native texture

| # | Item | D3D9 counterpart | Notes |
| :-- | :--- | :--- | :--- |
| 27 | `rasterNativeOffset` | `d3d9.cpp:40` | offset of the native extension in every `Raster` |
| 28 | `rasterCreate` | `d3d.cpp:576` (`rasterCreateTexture` :464, `CameraTexture` :493, `Camera` :527, `Zbuffer` :541) | 5 raster types: `NORMAL`, `ZBUFFER`, `CAMERA`, `TEXTURE`, `CAMERATEXTURE` |
| 29 | `rasterLock` | `d3d.cpp:622` | per level, `LOCKREAD`/`LOCKWRITE`/`LOCKNOFETCH`; upload/download path |
| 30 | `rasterUnlock` | `d3d.cpp:692` | |
| 31 | `rasterLockPalette` / `rasterUnlockPalette` | `d3d` palette emulation | unused by the new backends if P8 rasters are expanded on load (see #36) |
| 32 | `rasterNumLevels` | `d3d.cpp:710` | |
| 33 | `imageFindRasterFormat` | `d3d.cpp:724` | map `Raster::Format` (C1555, C565, C4444, LUM8, C8888, PAL8, PAL4, D16/D24/D32, MIPMAP, AUTOMIPMAP) onto DXGI / Vk formats |
| 34 | `rasterFromImage` | `d3d.cpp:779` | pixels → GPU texture, mip chain |
| 35 | `rasterToImage` | `d3d.cpp:892` | read-back; needed by `convertTexToCurrentPlatform` and screenshots |
| 36 | native raster plugin | `registerNativeRaster` `d3d.cpp:1132` | ctor/dtor/copy for the per-raster extension |
| 37 | `readNativeTexture` | `d3d9.cpp:703` | parses the D3D9 `.txd` block: `format`, `d3dformat`, w/h/depth, levels, flags, palette, per-level sizes |
| 38 | `writeNativeTexture` | `d3d9.cpp:789` | same block out; only needed if the game ever writes textures |
| 39 | `getSizeNativeTexture` | `d3d9.cpp:838` | |
| 40 | native data read/write/size | `d3d9.cpp:149-331` | platform geometry in `.dff`; the new backends read the D3D9 form and rebuild, they do not need their own yet |

`Raster::convertTexToCurrentPlatform` (`raster.cpp:499`) already has a generic fallback:
`ras->toImage()` → `Raster::create` on the current platform → `setFromImage`. That means
D3D9-native `.txd` data keeps working on a new backend on day one, decoded through the
D3D9 raster reader. A format-preserving fast path (DXT block → BCn) is an optimisation,
not a prerequisite.

### 2.4 Pipelines

librw draws geometry through `ObjPipeline` (`rwpipeline.h:19`): three base callbacks
(`instance`, `uninstance`, `render`) plus, per backend, three more with the native
`InstanceDataHeader`.

| # | Item | D3D9 counterpart | Notes |
| :-- | :--- | :--- | :--- |
| 41 | `ObjPipeline::init` | `d3d9.cpp:467` | sets `pipeline->platform` and the three base callbacks |
| 42 | `ObjPipeline::create` | `d3d9.cpp:479` | |
| 43 | `instance` / `uninstance` / `render` | `d3d9.cpp:392`, `:414`, `:455` | build/free the native mesh data, then call the pipe callbacks |
| 44 | `defaultInstanceCB` | `d3d9.cpp:487` | builds the interleaved vertex stream: position f3, colour (prelit), texcoords f2 × n, normal f3 |
| 45 | `defaultUninstanceCB` | `d3d9.cpp` | back to portable triangles |
| 46 | `defaultRenderCB_Fix` / `defaultRenderCB_Shader` | `d3d9render.cpp` | per-mesh draw, state and shader selection, `drawInst_simple` / `drawInst_GSemu` |
| 47 | `makeDefaultPipeline` | `d3d9.cpp` | becomes `driver->defaultPipeline` |
| 48 | skin pipeline | `d3d9skin.cpp:makeSkinPipeline` | 64 bone matrices, 4 weights/indices, `skinInstanceCB`, `skinRenderCB` |
| 49 | matfx pipeline | `d3d9matfx.cpp:makeMatFXPipeline` | env-map and dual-texture paths |
| 50 | pipeline identity on the atomic and material | `clump.cpp:631` (atomic rights plugin), `geometry.cpp:1027` | pipes are serialised by `pluginID`/`pluginData`; a new backend needs its own pipe ids but the same stream shape |

### 2.5 Types a backend owns

D3D9 (`rwd3d.h`, `rwd3d9.h`): `Im2DVertex`, `Im3DVertex`, `D3dRaster`, `D3dShaderState`,
`VertexElement`, `VertexStream`, `InstanceData`, `InstanceDataHeader`, `ObjPipeline`,
`D3d9Globals`.

GL3 (`rwgl3.h`): `Im2DVertex`, `Im3DVertex`, `Gl3Raster`, `AttribDesc`,
`InstanceData`, `InstanceDataHeader`, `ObjPipeline`, `Shader`, `UniformRegistry`,
`Gl3Caps`.

That list is the per-backend data contract. The two are not identical — GL3 has no
vertex declaration, D3D9 has no shader object — which is exactly the freedom the new
backends need, and the reason a shared "backend interface" should describe behaviour
(create a mesh, draw a mesh) rather than structures.

### 2.6 Render states

`rwrender.h:5-41` defines 25 portable states. D3D9 maps them in
`setRwRenderState` (`d3ddevice.cpp:652`) and keeps a cache (`rwStateCache`) so a state
that has not changed costs nothing. GL3 does the same in `setGlRenderState` /
`flushGlRenderState` (`gl3device.cpp`).

The states the game actually sets, from a scan of `src/`:

```
TEXTURERASTER, TEXTUREFILTER, TEXTUREADDRESS, TEXTUREADDRESSU, TEXTUREADDRESSV,
VERTEXALPHA, SRCBLEND, DESTBLEND, ZTESTENABLE, ZWRITEENABLE,
ALPHATESTFUNC, ALPHATESTREF, CULLMODE, FOGENABLE, FOGCOLOR,
STENCILENABLE, STENCILFUNCTION, STENCILFUNCTIONREF, STENCILFUNCTIONMASK,
STENCILFAIL, STENCILZFAIL, STENCILPASS, GSALPHATEST
```

That is 23 of the 25 (`STENCILFUNCTIONWRITEMASK` and `GSALPHATESTREF` are set in
librw-internal paths). Both new backends must implement all 25; the 23 above are the
acceptance surface.

---

## 3. Shared, and backend-specific

**Shared, and therefore not written again:**

- scene graph, frames, clumps, atomics, geometry, materials, matfx, skin data
  (`clump.cpp`, `frame.cpp`, `geometry.cpp`, `matfx.cpp`, `skin.cpp`)
- camera maths and the `devView`/`devProj` matrices (`camera.cpp`, `d3ddevice.cpp:1266-1321`)
- raster flags and format vocabulary (`rwobjects.h:277-307`)
- the streaming formats (`.dff`, `.txd`, `.anm`) and their plugin chunks
- the interleaved vertex layout produced by `defaultInstanceCB`
- the pipeline/state model: `ObjPipeline`, the three callbacks, ordered state changes
- `.txd` decoding through the D3D9 native texture reader (see #37 and section 5)

**Backend-specific, and therefore new:**

| Concern | D3D9 | D3D12 | Vulkan |
| :--- | :--- | :--- | :--- |
| device | `IDirect3DDevice9` | `ID3D12Device`, 2–3 queues (direct, copy) | `VkDevice`, queue families, one graphics queue |
| swap chain | `IDirect3DSwapChain9` via `Present` | `IDXGISwapChain3`, flip model, 2–3 back buffers | `VkSwapchainKHR`, FIFO/MAILBOX |
| frame pacing | implicit | fence per frame, per-frame allocator | `VkSemaphore` image-available / render-finished, `VkFence` |
| command recording | implicit | `ID3D12GraphicsCommandList`, one per frame in flight | `VkCommandBuffer`, one per frame in flight |
| resource binding | device state | root signature + descriptor heaps (CBV/SRV/UAV, samplers) | descriptor set layout, descriptor pool, sets per frame |
| constant data | `SetVertexShaderConstantF` | upload-heap CB, or root constants | UBO ring in host-visible memory, or push constants |
| pipeline objects | shaders + device state | PSO per (shaders, input layout, blend, depth, stencil, RT formats) | `VkPipeline` + `VkPipelineLayout`, dynamic state for viewport/scissor |
| resource transitions | implicit | explicit `ResourceBarrier` (PRESENT↔RENDERTARGET, texture states) | `VkImageMemoryBarrier`, `vkCmdPipelineBarrier`, layout per image |
| vertex/index buffers | `CreateVertexBuffer`, managed pool | committed or suballocated `DEFAULT` heap + upload ring | `VkBuffer` + `VkDeviceMemory` (or a small suballocator) |
| textures | `IDirect3DTexture9` | `ID3D12Resource` + SRV descriptor | `VkImage` + `VkImageView` + sampler |
| palettes | emulated (`D3dRaster.palette`, `isP8supported`) | not supported: expand P8/PAL4 to RGBA on load | not supported: expand on load |
| shader binary | DXSO (`vs_2_0`/`ps_2_0`) from fxc | DXIL (SM 6.x) from dxc | SPIR-V from glslang/dxc |
| shader objects | `IDirect3DVertexShader9` | bytecode blob, bound through a PSO | `VkShaderModule` |
| presentation | `Present` | `Present`, `DXGI_STATUS_OCCLUDED`, device-removed handling | `vkQueuePresentKHR`, `VK_ERROR_OUT_OF_DATE_KHR` |

Two consequences worth stating plainly:

1. **A D3D12 or Vulkan backend cannot be a translation of `d3ddevice.cpp`.** D3D9's
   implicit state and driver-side validation are the thing that disappears. The GL3
   backend is the better model to follow for structure (explicit shader objects,
   explicit attribute setup, own resource handles), and the D3D12 one is the better
   model for *cost* (the PSO is the state object, so the state cache has to feed a PSO
   cache rather than a device).
2. **The state model has to become a key.** On D3D9 a state change is one call; on
   D3D12 a group of state changes selects a PSO, and a wrong key is either a missing
   PSO (visible, easy) or a wrong one (invisible, expensive to debug). The plan gives
   the state→PSO key its own phase (7, below) rather than letting it grow inside the
   draw call.

---

## 4. Shader compilation and variants

### What the two backends do today

**D3D9** compiles ahead of time with the DirectX SDK's `fxc`, one `.cmd` per family
(`shaders/make_default.cmd`, `make_skin.cmd`, `make_matfx.cmd`), producing C headers
that hold the DXSO byte array, e.g. `default_amb_VS.h`. The header is committed;
`createVertexShader((void*)default_amb_VS)` hands the blob to
`IDirect3DDevice9::CreateVertexShader` (`d3ddevice.cpp:935`). Variants are `fxc`
defines: `DIRECTIONALS`, `POINTLIGHTS`, `SPOTLIGHTS`, `TEX`.

**GL3** keeps GLSL as text: `header.vert`, `header.frag`, `default.vert`,
`simple.frag`, `im2d.vert`, `im3d.vert`, `skin.vert`, `matfx_env.vert/frag`, turned
into C string literals by a `Makefile` (sed) into `*_gl.inc`, committed, and compiled at
runtime by `Shader::create` (`gl3shader.cpp:253`). Variants are `#define` chunks spliced
in front of the source at the call site (`gl3device.cpp:2063-2076`). Uniforms live in a
global registry (`UniformRegistry`, `gl3shader.h`) with a serial number per slot, so a
uniform is uploaded only when it changed (`flushUniforms`).

**The variant matrix is small and the same in both:**

| Family | Variants | D3D9 | GL3 |
| :--- | :--- | :--- | :--- |
| default | ambient only / +4 directional / +point+spot | 3 VS | 2 VS |
| default PS | plain / textured | 2 | 1 (`simple.frag`, texture sampled when bound) |
| default, alpha test | on / off | in the PS | 2 |
| im2d | one VS, plain + textured PS | 1 + 2 | 1 |
| im3d | one VS | shares default | 1 |
| skin | 3 light variants, alpha test on/off | 3 | 4 |
| matfx env | 3 VS, plain + textured PS | 3 + 2 | 4 |
| **total** | | **16 shaders** | **14 programs** |

### What each new backend needs

**D3D12.** HLSL at SM 6.x, compiled to DXIL by `dxc` at build time, embedded or shipped
as `.cso`, committed like the D3D9 headers. Runtime compilation is a debugging option
only: a shipping build must not need `dxcompiler.dll`. Three things have to be decided
per program, and they are the real work:

1. **Constant buffer layout.** D3D9 uploads loose float4 registers by slot
   (`VSLOC_combined`, `VSLOC_world`, … `rwd3d.h:366-382`). DXIL wants a `cbuffer` with
   16-byte-aligned members. The slots map one-to-one onto a single `b0` buffer, so the
   layout is mechanical — but it has to be written down once, in a header both the HLSL
   and the C++ side include, or the two drift.
2. **Binding model.** Root signature: one CBV (`b0`), a small SRV table (`t0..t1`) and a
   static sampler, with the descriptor heap versioned per frame. The GL3 uniform
   registry is the model: named slots, dirty serial numbers, upload on change.
3. **PSO key.** The state cache plus the shader pair plus the input layout plus the
   render-target formats. Enumerated, hashed into a map, created on miss, cached to disk
   in the shipping build.

**Vulkan.** GLSL 450 (or the same HLSL through `dxc -spirv`), compiled to SPIR-V at
build time by `glslangValidator`, embedded as `uint32_t[]`. Descriptor set 0 holds one
UBO and the textures; per-draw data small enough to matter (the im2d screen transform,
the bone matrix index base) goes into push constants. Pipeline layout, pipeline cache
and the same PSO-key idea, with dynamic viewport/scissor so a resize does not rebuild
every pipeline.

**Recommendation, and the reason it is in the plan as one phase:** keep a *single*
shader source tree for the three new paths rather than a second copy per backend. The
existing split (HLSL for D3D9 with `fxc` defines, GLSL for GL3 with `#define` chunks) is
already two copies of the same maths and they have drifted — `lighting.h` in the D3D
tree and `header.vert` in the GL tree compute the same lighting. A third and fourth copy
would make that worse. Concretely: one `.hlsl` per family with a shared
`lighting.hlsl`/`cbuffer.hlsl`, compiled by `dxc` to DXIL, and the same source compiled
by `dxc -spirv` (or a GLSL mirror generated from it) for Vulkan, with the variant
`#define`s in one table. The GL3 path is left exactly as it is.

---

## 5. Tier 1 / tier 2, and how the setting reaches a backend

**Tier 1** is what exists: the `win-amd64-librw_d3d9-oal` and
`win-amd64-librw_gl3_glfw-oal` builds, selected by the platform name at build time.
Nothing in this plan changes their behaviour, their code, or their default.

**Tier 2** is the new backends, reachable only when they are built in and only when the
setting selects them. Four obstacles stand between "a backend exists" and "the setting
picks it". Each has a named answer; none of them is hidden work.

1. **`EngineOpenParams` is one type with two shapes.** `rwd3d.h:12` defines it as
   `{ HWND window; }`, `rwgl3.h:19` as `{ GLFWwindow **window; int width, height;
   const char *windowtitle; }`. Including both platform headers in one translation unit
   is a redefinition error. Answer: the platform headers guard their `EngineOpenParams`
   (D3D9 already guards on `RW_D3D9`), and the selector introduces one neutral
   `EngineOpenParams` holding a native window handle plus size, with the backend
   translating. That is a header change in `rwengine.h`, not a shim: one struct, one
   owner.
2. **`Engine::open` picks the device with `#ifdef`.** Answer: replace the ladder with a
   table `{ PLATFORM_x → &x::renderdevice }` filtered by which platforms were compiled
   in, and choose from the setting. When the setting names a backend that was not
   compiled in, fall back to the compiled-in tier 1 backend and say so once, in the log.
3. **The window and event loop live in `src/skel`.** `src/skel/win/win.cpp` is the D3D9
   host, `src/skel/glfw/glfw.cpp` the GL3 host; both are compiled per platform and both
   own the window. D3D12 can present into an HWND and reuse `win.cpp`'s window (it is a
   plain Win32 window, D3D9 just happens to create it); Vulkan needs
   `VK_KHR_win32_surface` on the same HWND. Answer: the tier-2 platforms get their own
   `src/skel` host file that creates the window and calls the shared event handler, and
   `win.cpp` is *not* touched. This is the one place where `src/` must change, and it is
   a platform selector plus a host file, nothing else.
4. **The Rw* wrapper converts native textures to `rw::platform`.** `fake.cpp:526` calls
   `convertTexToCurrentPlatform`; with `rw::platform` set to the tier-2 backend, the
   generic `toImage()` fallback decodes D3D9 blocks. Answer: leave the fallback alone;
   add the format-preserving paths later, behind the same function.

With those, the setting can be as small as `rw::platform` plus a device choice, read
before `Engine::open` and after the settings file is parsed (`src/core/re3.cpp` already
reads `CustomPipesValues` and similar). The default stays tier 1 in every build.

**Naming for the plan:** the setting is a backend name, not a tier number. `d3d9`,
`gl3`, `d3d12`, `vulkan`, with `auto` meaning "the tier 1 backend this build was made
for". A tier number is a property of the shippability of the backend, not of the
configuration language.

---

## 6. Where the engine's custom pipelines plug in

### CustomPipes (the extended pipelines, what the brief calls Coral)

There is no `Coral` identifier in the tree. The concrete artifacts are
`src/extras/pipes.{h,cpp}` (the shared selector and material plugin) and `src/extras/neopipes.{h,cpp}` plus the two backends
`neopipes_d3d9.cpp` and `neopipes_gl.cpp`, guarded by `EXTENDED_PIPELINES`.
They provide four pipe families:

| Pipe | What it adds | D3D9 | GL3 |
| :--- | :--- | :--- | :--- |
| vehicle | env map, fresnel, specular, neo or matfx mode | `neopipes_d3d9.cpp:46-180` | `neopipes_gl.cpp:42-180` |
| world | lightmap blended by time of day | `:185-300` | `:185-300` |
| gloss | specular highlight with a gloss texture | `:305-380` | `:305-380` |
| rim | rim light, plus a skin variant | `:385-525` | `:385-540` |

Each file is a complete re-implementation: it creates a backend pipeline
(`rw::d3d9::ObjPipeline::create()` / `rw::gl3::ObjPipeline::create()`), assigns
`instanceCB`/`renderCB`, owns its shaders, and uploads constants through the backend's
own API (`SetVertexShaderConstantF` vs `glUniform`). Roughly 550 lines per backend, and
the two differ in the maths they upload as well as in the calls.

This is the place where "the new backends are not written twice" has to be decided,
because a third copy per backend is what a naive port produces. The plan's answer:

- Extract the *decision* layer — which pipe, which material, which constants, which
  blend state for this atomic — into backend-neutral code that fills a small struct
  (`PipeDraw { shader id, uniform block, texture slots, state overrides }`).
- Keep only the *submission* per backend: turn that struct into
  `SetVertexShaderConstantF` + draw, or `PushConstants`/UBO + `vkCmdDraw`, or a PSO +
  root constants.
- Then D3D12 and Vulkan implement `draw(PipeDraw)`, not four pipe families each.

The same struct is the natural boundary for the `uniform` part of the shader phase, and
it is why the shader phase comes before the pipe phase in section 7.

### The LOD chain

`src/renderer/LodGen.cpp` does not add a new draw path: it attaches the world pipe
(`LodGen.cpp:1453` `CustomPipes::AttachWorldPipe`) and draws through
`WorldRender::DrawTileAtomic` (`pipes.h`), which selects one of seven tile
modes (`WORLD_TILE_SOLID`, `CUTOUT`, `BLEND`, `ADD`, `COVER`, `FLAT`, `LOD`) and sets the
matching blend/depth/alpha-test states before calling the atomic render. So the far
field exercises: the world pipe, alpha test, three blend modes, depth write off in two
of them, and a depth push. All of that is portable state — it needs no backend-specific
work beyond the 23 states in section 2.6 and the world pipe itself.

### What this means for ordering

The custom pipes cannot be ported before the default pipeline, the state cache and the
shader submission interface exist, because they are built on all three. They can be
ported *once* (shared decision layer) instead of twice, if the phase that introduces
them comes after both backends have a working default path.

---

## 7. Phased plan

Estimates are phase sizes, not hours. **S** ≈ a day of focused work for one person who
knows the backend, **M** ≈ several, **L** ≈ weeks, **XL** ≈ a season. They assume one
person; the parallelism column says what can run beside what.

The acceptance test for every phase includes the standing gate: both tier 1 builds
(`win-amd64-librw_d3d9-oal`, `win-amd64-librw_gl3_glfw-oal`) still compile, and the game
still runs on tier 1.

| Phase | Title | Size | Parallel with | Depends on |
| :--- | :--- | :--- | :--- | :--- |
| 0 | Contract freeze and build scaffolding | S | — | — |
| 1 | D3D12 device: window, swap chain, clear, present, one triangle | M | 8 | 0 |
| 2 | D3D12 rasters, textures, native `.txd`, im2d | L | 3 | 1 |
| 3 | D3D12 geometry: vertex streams, PSO cache, default pipeline | L | 2, 5 | 1 |
| 4 | D3D12 state: blend/depth/stencil, skin, matfx | L | 6 | 3 |
| 5 | Vulkan device and one triangle (reuses 1's interface) | M | 2, 3 | 1 |
| 6 | Vulkan rasters, geometry, state (reuses 2–4's structure) | XL | 4 | 5 |
| 7 | Shader unification: one source tree, DXIL and SPIR-V | M | 2–6 | 3 |
| 8 | Shared pipe decision layer; port CustomPipes once | L | 0–6 | 4, 7 |
| 9 | Engine integration: setting, device table, tier 2 host | M | — | 1, 5 |
| 10 | Parity and acceptance: game on tier 2, both backends | L | — | 2–9 |
| 11 | Default decision (owner's call, not a task) | S | — | 10 |

### Phase 0 — Contract freeze and build scaffolding

New `vendor/librw/src/d3d12` and `vendor/librw/src/vk` directories with the platform
identity, `registerPlatformPlugins`, a device whose every entry is a counted no-op, and
a raster plugin that asserts. Wired into `premake5.lua` (`files`, `defines`, platform
filters) and `src/CMakeLists.txt`, both opt-in: a `RW_D3D12` / `RW_VULKAN` build that is
not selected by any existing platform name.

**Acceptance:** both tier 1 builds pass unchanged; a binary built with the new defines
starts, registers the drivers, and fails at the first real raster with the assertion
naming the missing entry (proving the wiring, not the rendering); no new symbol is
exported by accident; `git grep` for machine paths is clean.

### Phase 1 — D3D12 device, swap chain, clear, present, one triangle

Device creation with the debug layer in debug builds, a direct queue, 2–3 back buffers
in flip model, a fence per frame, a command list per frame, the depth buffer, and a
single im2d-style draw of one triangle through `rw::im2d::RenderPrimitive`. No librw
geometry yet: the triangle is the contract test for the vertex buffer, the root
signature, the CB, and the submit/present loop.

**Acceptance:** a host window shows the triangle at a stable frame rate; resize does not
leak or crash; device removal is detected and reported; `d3d9` and `gl3` builds
untouched; the D3D12 build without a window selector still exits cleanly.

### Phase 2 — D3D12 rasters, textures, native `.txd`, im2d

`Raster` extension, the five raster types, upload/download, mips, DXGI format mapping,
the native raster plugin, and `readNativeTexture` for the D3D9 block. P8/PAL4 are
expanded to RGBA on load (there is no palette in D3D12), DXT1/3/5 map straight to BC1/2/3.
Then all of im2d: lines, triangles, primitives, indexed, the screen transform, textured
and untextured paths, and `rasterRenderFast` for the radar/water blits.

**Acceptance:** the game's font, HUD sprites, radar and water reflect render; a `.txd`
round-trip (`rasterToImage` → `rasterFromImage`) is pixel-identical for C8888 and loses
only the palette for P8; a leaked-resource report is empty after a level load.

### Phase 3 — D3D12 geometry

The `InstanceDataHeader` for D3D12, `defaultInstanceCB` (same interleaved layout),
static vertex/index buffers in the default heap uploaded through a copy queue, dynamic
rings for im3d, the PSO cache keyed by (shader pair, input layout, blend, depth, stencil,
RT formats), and the default pipeline's `renderCB`. Lighting constants come from the same
`uploadLights`/`uploadMatrices` decisions, filled into `b0`.

**Acceptance:** one world DFF draws with correct lighting, fog, alpha test and culling;
a frame with N meshes does not create a PSO per mesh (cache hit count proves it); the
same geometry on D3D9 and D3D12 with a fixed camera differs only by rounding.

### Phase 4 — D3D12 state, skin, matfx

All 25 render states, the state cache feeding the PSO key, stencil for the mirrors and
the GS alpha-test emulation, the skin pipeline (bone matrices, weights/indices, the skin
VS), and matfx (env map, dual texture).

**Acceptance:** peds and vehicles animate without matrix garbage; a mirror reflects; a
matfx car shows the environment map; the GS-alpha-test case matches the D3D9 reference
frame for the same camera; no state leaks between draws (checked with a debug-layer
warning-free frame and a deterministic draw-order replay).

### Phase 5 — Vulkan device and one triangle

Only after phase 1, because it reuses its interface: the same "device that can present a
triangle through im2d" boundary, now on `VkInstance`/`VkDevice`/swap chain/render pass/
command buffers/semaphores. If phase 1's interface turns out to be D3D12-shaped in a way
that does not survive (for example if it leaks descriptor-heap assumptions into the
im2d call), that is fixed here, and phases 2–4 are adjusted before they are ported.

**Acceptance:** the same triangle, same window size, same frame rate floor; validation
layers clean; resize and minimise/restore clean; instance and device destruction leak
free.

### Phase 6 — Vulkan rasters, geometry, state

The port of phases 2–4 onto the structure phase 5 proved, with the backend-specific
pieces from section 3 (image layouts, barriers, descriptor sets, pipeline layout).
Largest phase in the plan; it is where "the interface was right" pays off or does not.

**Acceptance:** the phase 2–4 acceptance tests, run against Vulkan, on the same scenes,
with the same reference frames; a parity report (see phase 10) shows no unexplained
difference on any of them.

### Phase 7 — Shader unification

One source tree, one variant table, `dxc` → DXIL and `dxc -spirv` (or glslang) → SPIR-V,
build-time, committed artefacts like the D3D9 headers. The GL3 path keeps its own GLSL.

**Acceptance:** every program in the section 4 matrix builds from the single source; the
16-variant D3D9 set and the 14-program GL3 set still build from their current sources
(unchanged); a define typo fails the build, not the run.

### Phase 8 — Shared pipe decision layer

Extract the decision layer from `neopipes_d3d9.cpp` / `neopipes_gl.cpp` into
backend-neutral code; both existing files become submission-only and keep their current
behaviour; D3D12 and Vulkan implement `draw(PipeDraw)` once for all four families.

**Acceptance:** tier 1 renders identically before and after the extraction (reference
frames for vehicle, world, gloss and rim, day and night); tier 2 renders the same four
families from the shared layer; the two tier 1 files each lose their duplicated maths.

### Phase 9 — Engine integration and the setting

The `EngineOpenParams` neutral struct, the device table in `Engine::open`, the host
window for tier 2 in `src/skel`, the setting read at startup with `auto` = tier 1, and
the fallback with one log line when the chosen backend is not compiled in.

**Acceptance:** a tier 1 build never opens a tier 2 backend; a tier 2 build with the
setting on `auto` behaves exactly like tier 1; the setting naming a backend that was not
compiled in falls back and says so; no default changes in any committed file.

### Phase 10 — Parity and acceptance

The game on tier 2: a fixed-camera reference scene (a street with vehicles, peds, a
mirror, water, a matfx car, the far field), captured on all four backends, compared for
geometry, lighting, fog, blend order and stencil. Plus a play session per backend, and
the standing tier 1 gate.

**Acceptance:** documented, explained differences only (precision, DXT decode path,
palette expansion); no crash in a normal session; frame time within an agreed factor of
tier 1 on the same GPU; both tier 1 builds and the game untouched.

### Phase 11 — Default decision

Not a task: the owner decides when tier 2 is the default. Until then the default is
tier 1 and the setting is opt-in.

---

## 8. Risks, in the order they are likely to bite

1. **`EngineOpenParams` and the two window hosts.** It is the only real compile-time
   coupling left, and it sits in `src/`, which the brief asks not to touch beyond a
   selector. The neutral struct (section 5, item 1) is a header change in librw and a
   selector in `src/`; anything more is scope creep.
2. **PSO explosion on D3D12.** The game sets states per mesh; a naive key creates
   thousands of pipelines and a multi-second hitch on first sight of a district. The
   state cache has to canonicalise before the key is formed — that is why phase 3 has a
   cache-hit acceptance test rather than a picture.
3. **Palette textures.** P8 is not exotic here: the game ships them. Expanding on load is
   correct but changes memory and load time, and must be measured, not assumed.
4. **Shader drift.** Section 4's single source tree is the mitigation; the risk is that
   it is attempted after the two new backends already have private shaders, which is why
   it is a phase of its own and not an afterthought.
5. **Vulkan's validation surface.** Barriers and layouts are where a port silently
   renders the wrong thing on one vendor. The acceptance tests have to run with
   validation on in debug builds, from phase 5 on.
6. **Custom pipes written twice again.** The extraction in phase 8 is the only defence;
   if the D3D12 path ships before it, the duplication is already there and the
   extraction becomes a rewrite.
