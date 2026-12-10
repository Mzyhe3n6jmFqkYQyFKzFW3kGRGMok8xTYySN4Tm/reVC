# Generated LOD Chain: Rust Architecture (`lodgen`)

## 1. Executive Summary & Root Cause Diagnosis

The current C++ LOD generator (`src/renderer/LodGen.cpp`, ~4,900 lines) partitions the map into 250 m tiles across a $64 \times 64$ grid (`[-32, 32)` on X and Y, covering $16 \times 16\text{ km}$). It defines four detail bands (L1 at $500\text{ m}+$, L2 at $1200\text{ m}+$, L3 at $2000\text{ m}+$, L4 at $3000\text{ m}+$ covering the full map) plus a Stage-0 bounding-box cover and a per-tile ground apron quad.

In practice, from an air view at $z = 315\text{ m}$ with the `void on` debug fill (`CClouds::RenderHorizon` painting the below-horizon background `RGB(255, 0, 255)` magenta), the far field is mostly empty and 137 of 244 L4 chunks resolve to "apron only". Even after commit `e3ec9348` fixed six budget and state-machine starvation bugs, coverage remains broken for two structural reasons:

1. **DFF Streaming Starvation**: `ProxyFor(level, model)` only snapshots models that are currently resident (`CStreaming::HasModelLoaded(model)`), queueing up to 48 priority requests per tick against an in-flight cap of 160 (`MAX_CHAIN_REQUESTS`) and a $3\text{ s}$ request timeout (`CHAIN_REQUEST_WAIT_MS`). While the player is in one sector, the streamer is busy serving near-field sector scans and vehicle/ped dependencies. Far tiles wait $400\text{ ms}$ (L4) or $4000\text{ ms}$ (L1–L3), time out with `missing > 0`, and emit an empty merge containing only the fallback apron quad.
2. **Collision Volume Eviction**: `CFileLoader::LoadCollisionFileFirstTime` loads all `.col` files at boot and creates a `CColModel` for every model, populating `CColModel::boundingSphere` and `CColModel::boundingBox` permanently on `CBaseModelInfo`. However, during play, `CColStore::LoadCollision(pos)` calls `CStreaming::RemoveCol(slot)` for collision slots outside the player's current sector. `CColStore::RemoveCol` invokes `col->RemoveCollisionVolumes()`, which frees `spheres`, `boxes`, `vertices`, and `triangles`—leaving only `boundingBox` and `boundingSphere` on the `CColModel` header! Worse, Stage-0 `BuildCover` skips or clamps district-sized models ($> 250\text{ m}$ across, such as ground planes, beaches, and airport tarmac) to $125\text{ m}$ half-extents and has no coast/water awareness.

---

## 2. Data Acquisition Design: Option A vs. Option B vs. Option C

### Comparison of Approaches

| Criterion | A. Bulk Structure Requests (`RequestBigBuildings`-style) | B. Collision Silhouettes as Guaranteed Source | C. Hybrid (Recommended): Boot-Captured Collision Silhouettes + Banded Bulk/On-Demand DFF |
| :--- | :--- | :--- | :--- |
| **Mechanism** | Bulk-request all eligible DFF+TXD in a distance band; hold with `STREAMFLAGS_DONT_REMOVE` until merged, then release. | Build every level immediately from `CColModel` primitives (boxes, spheres, collision mesh triangles, surface types); refine with DFF when resident. | Capture compact collision silhouettes at level load while `LoadAllCollision` is resident; build L4/L3 from silhouettes immediately; stream DFFs in bounded waves for L4 big buildings and frustum-visible L1–L2 tiles. |
| **Memory & Streamer Cost** | **High risk.** Vice City + mods can have $1,200+$ unique eligible building models and $400+$ TXDs ($> 500\text{ MB}$ raw). Bulk-requesting a band blows past `MAX_CHAIN_REQUESTS` (160) or stalls `CStreaming::Update` and starves near-field road/building streaming, causing severe pop-in around the player. | **Zero streamer load.** Requires ~2–4 MB of persistent flat POD arrays for all eligible models' collision boxes and low-poly collision triangles. | **Bounded & predictable.** ~3 MB persistent silhouette table guarantees 100% map coverage at 0 ms streaming wait; DFF streaming uses a 32-slot sliding window only for visible/high-priority refinement. |
| **Visual Fidelity** | High once built (real UVs and baked chart atlases), but tiles remain empty/magenta for seconds or minutes while waiting for the bulk wave to cycle. | Coarser geometry ($12\text{ tris/box}$ or low-poly `.col` mesh) and surface-table colours (`eSurfaceType` palette) instead of textured facades until DFF arrives. | Immediate horizon-to-horizon silhouette + coast-clipped land floor on Frame 1; seamless upgrade to chart-textured DFF merges for big buildings and visible L1–L3 bands. |
| **Interaction with 160 Cap & 3s Timeout** | Directly fights the 160 cap. If >160 models are queued, requests drop; if queued in slices, disk thrashing causes 3s timeouts before TXD+DFF pairs co-reside. | Completely bypasses the 160 cap and 3s timeout for baseline geometry. | Never exceeds the 160 cap because silhouette builds need 0 requests, and DFF refinement only requests 1 tile's missing models at a time (sliding window of 32 in-flight requests). |
| **Engine API Additions** | Needs `CStreaming::RequestModelBatch`, priority bypasses, and custom TXD pinning rules. | Needs a boot-time hook right after `CColStore::LoadAllCollision()` before `CColStore::LoadCollision()` evicts distant `.col` volumes. | Needs the boot-time collision snapshot hook + a dedicated non-starving `LodStreamer` ring buffer for DFF/TXD refinement. |

### Recommendation: Option C (Hybrid with Boot-Captured Collision Silhouettes)

We recommend **Option C**. Here is why neither A nor B alone is sufficient, and how C solves the exact failure measured in Vice City:

1. **Why Pure Option A fails**: In generated mode, *every* map building with radius $\ge 10\text{ m}$ (not just `bIsBIGBuilding`) is part of the tile merge. Across a multi-island map, that is over a thousand models and hundreds of TXDs. Even if we batch-request them, RenderWare cannot sample a model's material colours without its TXD *also* being loaded at the exact same tick (`HasTxdForModel(id)`). Under normal streamer pressure, DFF and TXD often do not co-reside within the $3\text{ s}$ window (`CHAIN_REQUEST_WAIT_MS`), or pinning them with `STREAMFLAGS_PRIORITY` starves the player's current sector.
2. **Why Pure Option B is tricky without a boot hook**: As noted in Section 1, `CColModel::boxes` and `CColModel::triangles` are **evicted** by `CColStore::LoadCollision` as soon as the first game tick runs! If `LodGen` waits until a tile is built to inspect `mi->GetColModel()`, distant models have `numBoxes == 0` and `numTriangles == 0`, leaving only the single outer `col->boundingBox`. A single outer AABB turns an L-shaped hotel or a curved road deck into a giant solid brick.
3. **How Option C works**:
   - **Boot-Time Collision Silhouette Snapshot (`CaptureCollisionSilhouettes`)**: In `CFileLoader::LoadLevel` (right after `CColStore::LoadAllCollision()`, when *every* `.col` slot is still resident in memory), C++ extracts a compact `LodColSilhouette` for every model with `boundingSphere.radius >= MIN_LOD_RADIUS` ($10\text{ m}$) and registers it with the Rust crate.
     - Each `LodColSilhouette` records:
       - The outer `bmin`, `bmax`.
       - All `CColBox` primitives (`min`, `max`, `surface`, `piece`).
       - All `CColSphere` primitives (converted to inscibed/bounding octagonal prisms or boxes).
       - All `CColTriangle` + `CompressedVector` vertices and their `eSurfaceType` (`SURFACE_TARMAC`, `SURFACE_GRASS`, `SURFACE_SAND_BEACH`, `SURFACE_CONCRETE_BEACH`, `SURFACE_PAVEMENT`, `SURFACE_DEFAULT`, etc.).
     - Total memory for all eligible models across Vice City is $< 3\text{ MB}$ of flat POD vectors, owned by the Rust `LodContext`.
   - **Per-Level Data Sources & Fallback Rules**:
     - **L4 (Coarsest, $3000\text{ m}+$, whole map, $32\text{ m}$ cell, $64 \times 64$ atlas)**:
       - **Primary guaranteed source**: The Rust crate builds *all* non-empty L4 tiles immediately on worker threads from the registered `LodColSilhouette` table + the `CWaterLevel` land/water raster (`ms_pWaterMask`). No DFF or TXD is waited for.
       - **Refinement source**: Models marked `bIsBIGBuilding` (which `CStreaming::RequestBigBuildings` already pins in memory) and any model that already has a `.lod` disk cache file (`cache/lod/<model>-l4-<hash>.lod`) immediately substitute their clustered `LodMeshData` in place of their `LodColSilhouette`.
     - **L3 ($2000\text{–}3000\text{ m}$, $8\text{ m}$ cell, $128 \times 128$ atlas)**:
       - Built first from `LodColSilhouette` + disk cache (`cache/lod/*-l3-*.lod`) so L3 never shows holes or waits on streaming.
       - Background DFF refinement requests missing models through a capped 32-slot `LodStreamer` window when the camera is stationary or moving slowly.
     - **L2 ($1200\text{–}2000\text{ m}$, $4\text{ m}$ cell, $256 \times 256$ atlas) & L1 ($500\text{–}1200\text{ m}$, $1.5\text{ m}$ cell, $512 \times 512$ atlas)**:
       - **Floor while waiting**: If L1 or L2 is not yet built, the renderer draws L3 or L4 (which is guaranteed to be in `SILHOUETTE` or `MERGED` state—never empty).
       - **Refinement**: Only frustum-visible tiles (`inView`) queue DFF+TXD requests. If a tile's models do not all arrive within `MAX_MODEL_WAIT_MS` ($4000\text{ ms}$), instead of dropping the missing models and emitting a hole or apron-only slab, Rust merges the **resident models' `LodMeshData` together with the missing models' `LodColSilhouette`**! Not a single placed instance is ever omitted from a tile merge.

### Chunk State Machine: `EMPTY -> APRON -> SILHOUETTE -> MERGED`

Every `(level, bx, by)` tile slot transitions monotonically upward in visual completeness:

```
  [EMPTY]
     │ (Tile has instances; camera enters range or level load seeds L4)
     ▼
  [APRON]       (Stage-0 synchronous fallback: water-mask-clipped land floor
     │           + AABB boxes; built in < 0.05 ms if worker hasn't finished yet)
     │
     │ (Rust worker completes silhouette + cached-proxy merge; 0 streaming wait)
     ▼
  [SILHOUETTE]  (Every instance in the tile is represented by either its cached
     │           DFF proxy or its full CColModel boxes + collision mesh triangles,
     │           clustered at the level's cell size, with coast-clipped floor)
     │
     │ (All eligible instances in the tile have DFF+TXD snapshots / disk cache)
     ▼
  [MERGED]      (100% of instances merged from clustered DFF surfaces + baked
                 chart atlas; rebuilds on camera peel movement never drop back
                 below SILHOUETTE/MERGED because old RpAtomics stay live until swap)
```

- **Crucial invariant**: A chunk is **never** built with "only the models that happened to be loaded, omitting the rest". Every instance in `s_tileInstances[slot]` *always* contributes geometry to the worker job:
  - If `ProxyFor(level, model)` is `PROXY_READY`, the job receives `LodSourceKind::Mesh` (clustered DFF surfaces + textures).
  - Otherwise, the job receives `LodSourceKind::Silhouette` (the model's `LodColSilhouette` boxes and collision triangles, shaded by `eSurfaceType` albedo + ambient compensation).
- Consequently, `floorOnly` (apron-only chunks where buildings exist) becomes **impossible by construction**.

---

## 3. Rust Crate Architecture & FFI Boundary

### What Lives Where (and Why)

The boundary is drawn strictly between **pure data transformation** (Rust `lodgen/` staticlib) and **engine/RenderWare state** (C++ `src/renderer/LodGen.cpp`).

| Responsibility | Side | Justification |
| :--- | :--- | :--- |
| **Engine entity walk (`CPools`), `CSimpleModelInfo`, `CColModel` extraction** | **C++** | Walks GTA pools, `CMatrix`, and `CColStore` once at level load (`SeedAtLevelLoad`), packs POD structs, and hands them to Rust. |
| **Streaming (`CStreaming`) & Texture Raster Locks (`RwRaster::toImage`)** | **C++** | Must run on the main thread inside `BuildMs`. `RwRaster::lock` interacts with D3D9/GL3 driver state. C++ downsamples locked textures to $\le 64 \times 64$ RGBA once and registers the immutable pixels with Rust by `texture_id`. |
| **Collision Silhouette Generation & Surface-Type Colouring** | **Rust** | Pure geometry: expanding `CColBox` (24 verts/12 tris with per-face shading) and `CColTriangle` meshes, applying `eSurfaceType` palette and ambient pre-subtraction. |
| **Per-Model Vertex Clustering (`cluster_model`) & `.lod` Disk Cache I/O** | **Rust** | CPU-intensive spatial hashing (`ClusterKey(cx, cy, cz, mat)`) and binary file serialization (`LOD2` format). Running cache reads/writes and clustering inside Rust worker threads removes all disk and CPU stalls from the C++ main thread. |
| **Per-Tile Surface Merge (`merge_tile`), Fringe Peel, District Clipping, Inset Shrink** | **Rust** | Transforms instances into world space, shrinks each object about its own world-space bounding-box centre by `inset`, clips cross-tile district models (`clip == true`) against the $250\text{ m}$ tile bounds, drops triangles inside the camera `peel` radius, and clusters into 8 `(AlphaClass, Lit)` buckets with automatic cell-size doubling if total vertices $> 32,768$. |
| **Chart Atlas Planning, Box-Filtered Downsampling & Mip Chain Generation** | **Rust** | Packs distinct tile textures into a $\text{grid} \times \text{grid}$ chart layout (`size` $512 / 256 / 128 / 64$), remaps vertex UVs with a $0.5\text{ texel}$ bilinear safety margin, and box-filters **both** the base atlas image and all mipmap levels in Rust on worker threads so C++ `UploadAtlas` only performs a `memcpy` (or BGRA byte-swap on D3D9) into `ras->lock(level)`. |
| **Coast-Clipped Ground Apron Generation** | **Rust** | Uses the registered `CWaterLevel` mask cells ($32\text{ m}$ grid) to emit floor quads **only over land sub-cells** (`NO_WATER`) at the tile's ground elevation, preventing flat land slabs from protruding over beaches, rivers, or open sea and eliminating below-horizon magenta holes. |
| **`RpGeometry` / `RpAtomic` / `RwTexture` Creation, Eviction & `DrawTileAtomic`** | **C++** | RenderWare objects (`RpAtomicCreate`, `CustomPipes::AttachWorldPipe`, `instance`) and render-state submission (`RwRenderStateSet`) must happen on the main thread. |

### Where the Boundary Cuts Hurt — and How We Avoid a Copy Per Frame

A naive FFI design that passes every model's vertices, triangles, and $64 \times 64$ RGBA texture pixels across `extern "C"` on *every tile build* would copy megabytes of memory per frame on the main thread.

We eliminate per-frame FFI copies by making the Rust `LodContext` **stateful for immutable model assets**:

1. **Register Once, Reference by ID**:
   - At level load, C++ registers all `LodColSilhouette` records (`lodgen_register_silhouette`) and the water mask (`lodgen_set_water_mask`) **once**.
   - Whenever C++ snapshots a newly resident `RwTexture` ($64 \times 64$ RGBA, 16 KB), it calls `lodgen_register_texture(ctx, tex_id, &tex_desc)` **once**. Rust stores it in an `Arc<TextureEntry>`.
   - Whenever C++ snapshots a newly resident `CSimpleModelInfo` (`SnapshotModel`), it passes the `LodMeshInput` to `lodgen_submit_model_snapshot(ctx, model_id, &mesh_input)` **once**. Rust clusters it for the needed levels on worker threads, writes the `.lod` cache file, and stores the clustered `Arc<ModelProxy>` inside `LodContext`.
2. **Zero-Geometry Tile Job Submission**:
   - When C++ wants to build tile `(level, bx, by)`, it does **not** pass vertices, triangles, or texture pixels across FFI!
   - It passes only a compact array of `LodTileInstance` (`model_id: u32`, `right: [f32; 3]`, `forward: [f32; 3]`, `up: [f32; 3]`, `pos: [f32; 3]`, `clip: u8` — **56 bytes per instance**). A tile with 80 buildings crosses the FFI boundary in $4.4\text{ KB}$ ($< 1\ \mu\text{s}$).
3. **Zero-Copy Result Drain**:
   - When a Rust worker finishes a tile, it stores the contiguous vertex, normal, colour, UV, index, and mipmapped atlas buffers inside a heap-allocated `LodTileOutput` owned by Rust.
   - C++ calls `lodgen_poll_tile_result(ctx, &out_view)`, receives raw pointers (`*const f32`, `*const u8`, `*const u16`) into the Rust buffers, copies them directly into the locked `RpGeometry` and `RwRaster` pointers (`verts`, `normals`, `colours`, `uv0`, `trisOut`, `ras->lock(mip)`), and then calls `lodgen_free_tile_result(ctx, handle)` so Rust frees its buffer.

---

## 4. Determinism Rules (for C++ vs. Rust A/B Verification)

Because the Rust output will be A/B compared against the C++ implementation, identical inputs **must** produce bit-identical (or within $1\text{ ULP}$) output regardless of thread scheduling or OS:

1. **No `HashMap` Iteration Order Dependence**:
   - Standard `std::collections::HashMap` uses random per-process SipHash seeds.
   - Cluster IDs (`0..clusters.len()`) are assigned strictly in **first-seen triangle vertex order** (`for tri in tris { for corner in 0..3 { ... } }`), exactly matching C++ `part.clusters.push_back(cluster)`.
   - The lookup table maps `u64` `ClusterKey` to `u32` cluster index using a deterministic FNV-1a / FxHash open-addressed table (or `BTreeMap<u64, u32>`), and we **never iterate over the map**—we only iterate over the sequential `Vec<Cluster>` vector!
2. **Deterministic Atlas Chart Assignment**:
   - In C++, `PlanAtlas` iterates over `items` in instance order and `mesh->matTex` in material order, inserting `const TextureData*` pointers into a map. Pointer addresses are non-deterministic!
   - In Rust, textures are identified by deterministic `texture_id: u32` (or 32-byte ASCII name + TXD slot), and chart indices `0..plan.tex.len()` are assigned in exact first-seen `(instance_index, material_index)` order.
3. **Deterministic Instance Ordering**:
   - `s_tileInstances[slot]` is sorted by `(model_id, bitcast(pos.x), bitcast(pos.y), bitcast(pos.z))` during `CollectInstances()`.
4. **Deterministic Floating-Point Accumulation**:
   - Vertex position and normal sums (`posSum`, `nrmSum`) and integer colour sums (`r, g, b, a: u32`) are accumulated in exact sequential order `(instance_index, triangle_index, corner_index)` using standard IEEE-754 `f32` operations (no fast-math reassociation, no parallel reduction across threads within a single tile).
   - `floorf(x)` (`f32::floor`) and `ClampByte(v) = (v + 0.5f32) as i32` match the C++ arithmetic line-for-line.

---

## 5. Threading Model & Frame-Budgeted Job API

- **Rust owns the worker pool**: Created by `lodgen_context_create(num_threads)` using `std::thread` and a priority work queue protected by a `Mutex` + `Condvar` (zero external runtime dependencies like Tokio or Rayon).
- **Three Priority Lanes in the Worker Queue**:
  1. `Prio 0 (Coarse Silhouette / L4)`: Guarantees the whole map's L4 coverage completes in the first few hundred milliseconds.
  2. `Prio 1 (Model Proxy Clustering & Cache I/O)`: Prepares per-model clustered meshes and reads/writes `cache/lod/*.lod`.
  3. `Prio 2 (Tile Merge L3 -> L2 -> L1)`: Ordered by level (coarsest first) and then by camera distance `dist` (nearest first).
- **Generation Counter (`generation: AtomicU32`)**:
  - Calling `lodgen_invalidate(ctx)` increments the atomic generation counter and flushes queued jobs. Any in-flight worker whose job generation does not match `ctx.generation` discards its output before pushing to the completion queue.
- **Non-blocking C++ Frame Loop (`LodGen::Update`)**:
  - C++ never blocks on a worker. Each tick, C++ spends at most `BuildMs` ($2.0\text{ ms}$ default):
    1. Polls completed tile builds via `lodgen_poll_tile_result(ctx, &view)` (up to `MAX_FRAME_UPLOADS = 2` per frame, bounded by a $1.5\text{ ms}$ upload deadline), creates `RpAtomic` + `RwTexture`, and calls `lodgen_free_tile_result(ctx, view.handle)`.
    2. Snapshots up to `MAX_FRAME_SNAPSHOTS = 6` newly resident models and `1` fresh texture, passing them to `lodgen_register_texture` / `lodgen_submit_model_snapshot`.
    3. Submits ready tile build jobs via `lodgen_submit_tile_job(ctx, &job_desc)`.

---

## 6. The Level Ladder (Coarsest First)

Every level operates on the same $250\text{ m} \times 250\text{ m}$ world tile grid (`bx, by in [-32, 32)`). A tile is drawn at **at most one** level per frame: `Render()` queries `want = LevelAt(dist)` and picks the finest level in `want..=LEVEL_L4` that is currently drawable (`BatchDrawable(batch)`), falling back to Stage-0 `Cover` only during the brief milliseconds before L4 finishes.

### Ladder Table

| Level | Band (`[start, end)`) | Detail Factor | Tile Merge Cell (`s_cellSize`) | Model Cluster Cell | Atlas Size (Base + Mips) | Atlas Memory / Tile | Max Draws / Tile | Primary Data Source & Fallback | Floor / Apron Rule |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Stage 0 (`Cover`)** | $500\text{ m}\text{–}\infty$ (until L4 ready) | N/A | Unclustered ($8\text{ verts/box}$) | N/A | None (untextured prelit) | $0\text{ KB}$ | $1$ (`WORLD_TILE_COVER`) | Sync main-thread build from `CColModel::boundingBox` + coast-clipped land quads. | Coast-clipped land floor at $z = \text{ground} - 0.05\text{ m}$. |
| **L4 (Coarsest)** | $\text{WorldDrawDist}$ ($3000\text{ m}+$) to $\infty$ | `0.20` | $32.0\text{ m}$ | $\text{diag} / 6.4$ | $64 \times 64$ ($+6\text{ mips}$) | $21.3\text{ KB}$ | $1\text{–}4$ (typically $1\text{–}2$) | **Built for all map tiles first.** Uses `LodColSilhouette` immediately + cached/resident big-building DFFs. | **Mandatory coast-clipped floor** over land cells (`NO_WATER`) at $\text{clamp}(z_{\min}, -2\text{ m}, 30\text{ m}) - 0.05\text{ m}$. |
| **L3 (Coarse)** | `CoarseDistance` ($2000\text{–}3000\text{ m}$) | `0.35` | $8.0\text{ m}$ | $\text{diag} / 11.2$ | $128 \times 128$ ($+7\text{ mips}$) | $85.3\text{ KB}$ | $1\text{–}6$ | `LodColSilhouette` + disk cache immediately; background DFF refinement. | Inherits L4 coverage until built; emits coast-clipped land floor so replacing L4 never exposes background. |
| **L2 (Far)** | `FarDistance` ($1200\text{–}2000\text{ m}$) | `0.60` | $4.0\text{ m}$ | $\text{diag} / 19.2$ | $256 \times 256$ ($+8\text{ mips}$) | $341.3\text{ KB}$ | $1\text{–}8$ | Frustum-requested DFF+TXD (`LodMeshInput`), with `LodColSilhouette` filling any model that times out. | Coast-clipped land floor at tile ground height so gaps between clustered road/ground triangles never show magenta. |
| **L1 (Fine)** | `Distance` ($500\text{–}1200\text{ m}$) | `1.00` | $1.5\text{ m}$ | $\text{diag} / 32.0$ | $512 \times 512$ ($+9\text{ mips}$) | $1,365.3\text{ KB}$ | $1\text{–}8$ ($4\text{ alpha} \times 2\text{ lit}$) | Frustum-requested DFF+TXD (`LodMeshInput`) + fringe peel at $\text{SwitchDist} \times 0.5$; silhouette fallback if a model fails to load. | No artificial slab inside the peel radius (real L0 roads cover $< 500\text{ m}$); outside the peel radius, land sub-cells carry a $-0.08\text{ m}$ recessed ground skirt. |
| **L0 (Real Models)** | $0\text{–}500\text{ m}$ (`SwitchDistance`) | Full | Unmerged (`CEntity`) | Source DFF | Source TXD | Pool budget | 1 per entity | Standard `CRenderer::ScanWorld` + `CStreaming`. | Real road and terrain models + `CWaterLevel::RenderWater()`. |

### Floor, Background & Coast/Water Clipping Rule

**Hard invariant**: *Nothing inside the map footprint may ever show the below-horizon engine background (`CClouds::RenderHorizon` / magenta void fill).*

Why the current L4 apron quad fails near coastlines and still leaves magenta or ugly rectangular plates:
- Current `MergeTile` (lines 2507–2585) emits a single $250\text{ m} \times 250\text{ m}$ quad `origin..(origin + 250.0)` for every L4 chunk. On a coastal tile (half beach/city, half ocean), a full $250\text{ m}$ quad at $z = -0.05\text{ m}$ or $z = 2.0\text{ m}$ either pokes through the water (`ms_aWaterZs[0] = 6.0f`) or puts an opaque brown rectangle under transparent water. Conversely, on L1–L3, *no* floor quad is emitted at all (`textured_level_is_coarse(level)` is only true for `LEVEL_L4`), so when an L1, L2, or L3 batch replaces the L4 batch in its distance band ($500\text{–}3000\text{ m}$), any gap between clustered ground vertices or unstreamed ground models **re-opens a hole straight to the magenta background**!

**The Fix in `lodgen`**:
1. **Every level (L1–L4) and Stage-0 Cover gets a coast-clipped land floor** outside the camera peel radius. Because L1/L2/L3 *replace* L4 for that $250\text{ m}$ tile when drawn (`Render()` picks one `chosen` batch per tile), L1–L3 **must** cover every pixel of land that L4 covered!
2. **Sub-tile Water Mask Clipping ($32\text{ m}$ grid)**:
   - Each $250\text{ m}$ tile is subdivided into an $8 \times 8$ grid of $31.25\text{ m}$ sub-cells (aligned with `SMALL_SECTOR_SIZE = 32.0f` in `CWaterLevel`).
   - Rust queries the registered water mask (`lodgen_set_water_mask`) at each sub-cell.
   - Sub-cells that are pure open water (`cell != NO_WATER`) and have no low-lying land geometry get **no land apron** (the engine's `CWaterLevel::RenderWater()` draws the sea at $z = 6.0\text{ m}$ out to $4000\text{ m}$).
   - Sub-cells that are land (`cell == NO_WATER`) or coastal boundary cells emit a recessed floor quad at $z = \text{clamp}(z_{\text{ground}}, -2.0\text{ m}, 30.0\text{ m}) - 0.05\text{ m}$ (outside the camera `peel` radius), merged dynamically into narrow strips (greedy 2D meshing over the $8 \times 8$ grid so a full-land tile still emits only 2 triangles, while a diagonal coastline emits 6–14 triangles clipped to the coast).

### Memory Accounting & Explicit Destruction Rules

| Pool / Resource | Cap (`[Lod]` setting) | Accounting Variable | Eviction & Destruction Policy |
| :--- | :--- | :--- | :--- |
| **Tile Geometry (`RpGeometry` + VBO/IBO)** | `GeomMB` (default $96\text{ MB}$) | `s_geomBytes` / `LodGen::GeometryBytes` | Charged $32\text{ B/vertex} + 8\text{ B/triangle}$. When `s_geomBytes > GeomMB`, `EvictGeometry()` destroys the least-recently-drawn (`drawnFrame`) L1–L3 tile batch (L4 batches are pinned unless `GeomMB` is critically exceeded, because L4 whole-map geometry is $< 4\text{ MB}$ total). Explicit `RpAtomicDestroy` + `RpGeometryDestroy` (releasing the creator reference immediately after `RpAtomicSetGeometry`) + `RwFrameDestroy`. |
| **Tile Chart Atlases (`RwTexture` + Mips)** | `AtlasMB` (default $160\text{ MB}$, capped at `PoolBudgetTotal() / 16`) | `s_atlasBytes` / `LodGen::AtlasBytes` | Charged `size * size * 4 * 4 / 3` bytes. When `s_atlasBytes + needed > AtlasQuota()`, `FreeFarthestAtlas()` evicts at most 1 non-visible tile beyond $1.5 \times \text{SwitchDistance}$ per frame, rebuilding it untextured (with albedo baked into vertex colours). |
| **CPU Texture Pixel Cache ($64 \times 64$ RGBA)** | `TEXTURE_CACHE_MB` ($24\text{ MB}$) | `s_textureBytes` / `LodGen::TexturePixelBytes` + `lodgen_memory_stats` | Held inside Rust `LodContext`. When pixel bytes exceed $24\text{ MB}$, `lodgen_trim_texture_cache(ctx, 24 * 1024 * 1024)` drops the $64 \times 64$ RGBA texels of least-recently-used textures not referenced by an active worker job, keeping their 3-byte `average_rgb` and `has_alpha` flag permanently ($< 64\text{ KB}$ for the whole game). |
| **Per-Model Clustered Proxies (`LodMeshData`)** | $32\text{ MB}$ working set | `lodgen_memory_stats::proxy_bytes` | After 600 idle frames (`s_idleFrames > 600`), `lodgen_trim_proxies(ctx, 256)` drops in-memory L1–L3 model proxies in slices of 256 (they remain on disk in `cache/lod/*.lod`). |
| **Boot Collision Silhouettes (`LodColSilhouette`)** | $4\text{ MB}$ static | `lodgen_memory_stats::silhouette_bytes` | Allocated once at level load, kept for the session so any tile can be rebuilt at any level with zero streaming latency, and freed on `lodgen_context_destroy` or map reload. |

---

## 7. FFI Contract (`src/renderer/LodGenRust.h` & `lodgen/src/lib.rs`)

All types crossing the boundary are `#[repr(C)]` POD structures with fixed-width integer and IEEE-754 `f32` fields. No `std::vector`, `std::string`, `bool` (we use `uint8_t` for ABI certainty), or RenderWare pointers cross the boundary. Every `extern "C"` function wraps its body in `std::panic::catch_unwind`, returning a `LodStatus` error code on panic or invalid arguments so a Rust panic can never unwind into C++26 frames.

### C Header Signature Summary (`src/renderer/LodGenRust.h`)

```c
// Status codes returned by all FFI entry points
typedef enum LodStatus : int32_t {
    LOD_STATUS_OK              = 0,
    LOD_STATUS_INVALID_ARG     = -1,
    LOD_STATUS_OUT_OF_MEMORY   = -2,
    LOD_STATUS_EMPTY_GEOMETRY  = -3,
    LOD_STATUS_CACHE_MISS      = -4,
    LOD_STATUS_PANIC           = -99,
} LodStatus;

// Alpha classes (matches LodGen::ALPHA_*)
typedef enum LodAlphaClass : uint8_t {
    LOD_ALPHA_OPAQUE  = 0,
    LOD_ALPHA_CUTOUT  = 1,
    LOD_ALPHA_BLEND   = 2,
    LOD_ALPHA_ADD     = 3,
    LOD_ALPHA_CLASSES = 4,
} LodAlphaClass;

// Lighting classes (matches LodGen::LIT_*)
typedef enum LodLitClass : uint8_t {
    LOD_LIT_OFF = 0,
    LOD_LIT_ON  = 1,
} LodLitClass;
```

See `src/renderer/LodGenRust.h` for the full struct layouts (`LodVec3`, `LodTri`, `LodMaterialDesc`, `LodMeshInput`, `LodColBox`, `LodColTri`, `LodColSilhouetteDesc`, `LodTextureDesc`, `LodWaterMaskDesc`, `LodTileInstance`, `LodTileJobDesc`, `LodPartView`, `LodTileOutputView`, `LodMemoryStats`) and entry points:

- Lifecycle & Configuration:
  - `lodgen_context_create(uint32_t num_threads, const char *cache_dir_utf8, LodContext **out_ctx)`
  - `lodgen_context_destroy(LodContext *ctx)`
  - `lodgen_invalidate(LodContext *ctx)`
  - `lodgen_set_water_mask(LodContext *ctx, const LodWaterMaskDesc *mask)`
- Asset Registration (called once per model/texture when loaded):
  - `lodgen_register_silhouette(LodContext *ctx, uint32_t model_id, const LodColSilhouetteDesc *desc)`
  - `lodgen_register_texture(LodContext *ctx, uint32_t texture_id, const LodTextureDesc *desc)`
  - `lodgen_submit_model_snapshot(LodContext *ctx, uint32_t model_id, const char *model_name_utf8, const LodMeshInput *mesh, const float detail_per_level[4])`
- Synchronous Pure-Data Entry Points (used by offline tests and A/B harness):
  - `lodgen_cluster_model_sync(const LodMeshInput *src, float detail, LodMeshOutputHandle **out_handle, LodPartView *out_view)`
  - `lodgen_free_mesh_output(LodMeshOutputHandle *handle)`
  - `lodgen_build_tile_sync(LodContext *ctx, const LodTileJobDesc *job, LodTileOutputHandle **out_handle, LodTileOutputView *out_view)`
  - `lodgen_free_tile_output(LodTileOutputHandle *handle)`
- Asynchronous Frame-Budgeted Worker Queue Entry Points:
  - `lodgen_submit_tile_job(LodContext *ctx, const LodTileJobDesc *job)`
  - `lodgen_poll_tile_result(LodContext *ctx, LodTileOutputHandle **out_handle, LodTileOutputView *out_view)`
  - `lodgen_trim_caches(LodContext *ctx, size_t max_texture_bytes, uint32_t max_proxy_slice)`
  - `lodgen_get_memory_stats(const LodContext *ctx, LodMemoryStats *out_stats)`

---

## 8. Rust Module Layout (`lodgen/src/`)

```
lodgen/
├── Cargo.toml
├── src/
│   ├── lib.rs          # #[no_mangle] extern "C" FFI entry points + catch_unwind
│   ├── types.rs        # #[repr(C)] POD types shared with LodGenRust.h + internal math
│   ├── cluster.rs      # Deterministic FNV-1a spatial clustering (ClusterModel & PartBuild)
│   ├── silhouette.rs   # CColModel box/triangle silhouette builder + eSurfaceType palette
│   ├── atlas.rs        # Chart planner, UV remapper, box-filtered rasteriser & mip generator
│   ├── merge.rs        # Per-tile world transform, inset shrink, district clip, coast floor
│   ├── cache.rs        # "LOD2" binary cache reader/writer + source FNV-1a hashing
│   └── worker.rs       # Priority worker pool, generation counter, memory accounting
└── tests/
    └── offline_harness.rs  # Fake-data test suite (district crossing tiles, atlas reachability,
                            # inset shrink, level ladder coverage, empty/degenerate geometry)
```
