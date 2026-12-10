# Generated LOD Chain: Phased Implementation Plan

## Overview & Parallelism Matrix

The migration from the single-file C++ implementation (`src/renderer/LodGen.cpp`) to the hybrid Rust + C++ pipeline is divided into six phases. Each phase is small, independently verifiable, and leaves the game buildable at every step.

| Phase | Title | Can Run in Parallel With | Offline Testable? | Needs Cargo in Game Build? |
| :--- | :--- | :--- | :--- | :--- |
| **Phase 0** | Rust Skeleton, FFI Contract & Offline Test Harness (Current Deliverable) | — (Foundation) | **Yes** (`cargo test`) | **No** (`LodGenRust.h` unreferenced) |
| **Phase 1** | Pure-Data Parity: Clustering, Chart Atlas & `.lod` Disk Cache in Rust | Phase 2 | **Yes** (`cargo test` + dumped `.lod` fixtures) | **No** |
| **Phase 2** | Boot-Time Collision Silhouette & Water Mask Capture in C++ | Phase 1 | Partial (unit test via dumped col table) | **No** (can log counts in C++ first) |
| **Phase 3** | Build Integration (`premake5.lua` & `CMakeLists.txt`) + A/B Verification Mode | — (Joins 1 & 2) | **Yes** + In-game A/B | **Yes** (opt-in or automatic staticlib link) |
| **Phase 4** | Coarsest-First Ladder Rollout (L4 Full-Map Guarantee -> L3 -> L2 -> L1) | Phase 5 (metrics/UI) | **Yes** + In-game `void on` test | **Yes** |
| **Phase 5** | Memory Eviction Polish, Teleport Soak & Default Mode Cutover | — | In-game bridge soak | **Yes** |

---

## Phase 0: Rust Skeleton, FFI Contract & Offline Test Harness (Completed in This Task)

### Scope
- Create `lodgen/` crate (`crate-type = ["staticlib"]`) with deterministic modules (`types`, `cluster`, `silhouette`, `atlas`, `merge`, `cache`, `worker`).
- Create matching C++ header `src/renderer/LodGenRust.h` (not included by any translation unit yet).
- Implement functional deterministic clustering, collision silhouette expansion, chart atlas planning/downsampling, coast-clipped floor generation, and worker pool in `lodgen/`, plus the offline test suite in `lodgen/tests/offline_harness.rs`.
- Add `lodgen/target/` to `.git/info/exclude`.

### Offline Acceptance Test
- `cargo test --manifest-path lodgen/Cargo.toml` passes all 6 offline test cases:
  1. Multiple buildings with distinct materials and alpha classes.
  2. District-size $678 \times 300\text{ m}$ model crossing $3 \times 2$ tiles (`clip = 1`) with no seam holes and no triangles stretched across tile boundaries.
  3. Empty chunks and coast-clipped water chunks.
  4. Zero-area / degenerate triangles safely dropped without NaN or panic.
  5. Every textured material reachable in the baked chart atlas (`UV in [0, 1]` inside its assigned chart cell, non-zero texels).
  6. Inset shrink (`inset = 0.99`) pulls every vertex strictly toward its own instance's world bounding-box centre (never the tile centre), and level $N$ covers every land sub-cell covered by level $N+1$.
- `cargo build --release --manifest-path lodgen/Cargo.toml` produces `lodgen/target/release/lodgen.lib`.
- Existing C++ builds (`win-amd64-librw_d3d9-oal` and `win-amd64-librw_gl3_glfw-oal`) exit `0` untouched.

---

## Phase 1: Pure-Data Parity & `.lod` Cache Compatibility

### Scope
- Verify byte-for-byte compatibility of `lodgen::cache` (`LOD2` magic `0x4C4F4432`, version `5`) against existing `cache/lod/*.lod` files produced by `LodGen.cpp`.
- Complete box-filtered mipmap pyramid generation in `lodgen::atlas::build_atlas_with_mips` so all mip levels ($512 \to 256 \to \dots \to 1$) are computed on Rust worker threads.
- Add an offline A/B fixture test that loads 10 real Vice City `.lod` cache files (or synthetic equivalents matching `ClusterModel`) and asserts identical vertex counts, triangle counts, and bounding boxes.

### Acceptance Test
- **Offline**: `cargo test` round-trips `LOD2` v5 cache blobs and verifies that corrupted/truncated/version-mismatched files are rejected cleanly (`LOD_STATUS_CACHE_MISS`).
- **Independent team assignment**: Can be completed entirely by a Rust developer without running the game.

---

## Phase 2: Boot-Time Collision Silhouette & Water Mask Capture (C++ Side)

### Scope
- In `src/core/FileLoader.cpp` (immediately after `CColStore::LoadAllCollision()` at line 223, before `CColStore::LoadCollision()` evicts distant `.col` slots), call `LodGen::CaptureBootSilhouettes()`.
- `CaptureBootSilhouettes()` walks `0..MODELINFOSIZE`, filters models with `boundingSphere.radius >= MIN_LOD_RADIUS` ($10\text{ m}$), and copies their `CColBox` array, `CColSphere` array, and `CColTriangle` + `CompressedVector` vertices into a persistent table.
- Hook `CWaterLevel::ms_pWaterMask` (`ms_nWaterMaskWidth`, `ms_nWaterMaskHeight`, `ms_nWaterMaskX0`, `ms_nWaterMaskY0`, `ms_aWaterZs`) so `LodGen::SeedAtLevelLoad()` passes the exact land/water raster to `lodgen_set_water_mask`.

### Acceptance Test
- **In-game diagnostic**: At level load, `lod` log prints:
  `lod: captured N collision silhouettes (B boxes, T col tris, M KB) before col eviction`
  with $N \ge 800$ on vanilla Vice City and $0$ models missing a silhouette when `CollectInstances()` runs.
- **Independent team assignment**: Can be completed by a C++ engine developer independently of Phase 1.

---

## Phase 3: Build System Integration & Live A/B Switch

### Scope
- **Premake (`premake5.lua`)**:
  - In `project "reVC"`, add a prebuild command calling `cargo build --release --manifest-path ../lodgen/Cargo.toml` (using relative paths `%{prj.location}/../lodgen/Cargo.toml`, never machine paths).
  - Link `lodgen` static library from `lodgen/target/release` (`lodgen.lib` on Windows alongside `ws2_32`, `userenv`, `ntdll`, `bcrypt`, `advapi32`; `liblodgen.a` on Linux/macOS).
- **CMake (`src/CMakeLists.txt`)**:
  - Add `add_custom_command` / `add_custom_target(lodgen_rust ...)` running `cargo build --release --manifest-path "${PROJECT_SOURCE_DIR}/lodgen/Cargo.toml"` producing the staticlib, and wire `target_link_libraries(reVC PRIVATE ...)` to link it.
- **C++ Shim (`src/renderer/LodGen.cpp`)**:
  - Include `LodGenRust.h`.
  - Forward `SeedAtLevelLoad`, `Update`, `Invalidate`, and `Shutdown` to `LodContext`.
  - Add bridge command `lod backend rust|cpp` to allow instant live A/B switching and comparison between the legacy C++ path and the Rust worker pipeline.

### Acceptance Test
- **Build**:
  1. `.\premake5.exe vs2022 --with-librw --glfwdir64=vendor/glfw-3.3.4.bin.WIN64`
  2. MSBuild `Debug /p:Platform=win-amd64-librw_d3d9-oal` -> exits `0`.
  3. MSBuild `Debug /p:Platform=win-amd64-librw_gl3_glfw-oal` -> exits `0`.
  4. `cmake -B build-cmake && cmake --build build-cmake --config Release` -> exits `0`.
  5. Verify no machine-specific paths exist in tracked files (`git grep` check).
- **In-game A/B**: Toggling `lod backend rust` and `lod backend cpp` at a stationary camera where all nearby models are cached produces the same tile count, draw count within $\pm 5\%$, and matching visual output.

---

## Phase 4: Coarsest-First Ladder Rollout & In-Game `void on` Acceptance

### Scope
- Enable the full hybrid ladder in `LodGen.cpp` backed by `lodgen`:
  - **Step 4a (L4 Whole-Map Base)**: Seed all non-empty tiles (~244 tiles in vanilla VC) into `lodgen_submit_tile_job` at priority `0` using `LodColSilhouette` + any existing `.lod` cache + resident big buildings, plus the coast-clipped land floor.
  - **Step 4b (L3 $2000\text{–}3000\text{ m}$ Band)**: Enable L3 silhouette + cache jobs and background DFF refinement.
  - **Step 4c (L2 $1200\text{–}2000\text{ m}$ & L1 $500\text{–}1200\text{ m}$ Bands)**: Enable frustum-prioritized DFF+TXD streaming through the 32-slot sliding window; any model not resident when a tile dispatches uses its `LodColSilhouette` so no building is ever omitted, and upgrade the tile from `SILHOUETTE` to `MERGED` when the remaining DFFs arrive.

### Acceptance Tests (Offline + In-Game Mandatory Gate)
- **Offline**: `cargo test` verifies that for every tile in a multi-tile fixture, transitioning from `SILHOUETTE` to `MERGED` increases triangle detail while keeping 100% of the 2D ground land mask covered.
- **In-Game Mandatory Acceptance Test (`void on` at $315\text{ m}$ in 4 cardinal directions)**:
  1. Launch game with `[Lod] Mode = "generated"`.
  2. Enable debug background fill via testbridge command: `void on` (sets `gbShowVoidColour = true` in `CClouds::RenderHorizon`, painting the below-horizon background `RGB(255, 0, 255)` magenta).
  3. Teleport player/camera to altitude $z = 315\text{ m}$ above the map centre (e.g. Starfish Island / downtown air view) and inspect all **four cardinal directions (North, East, South, West)**:
     - **Zero magenta pixels (`RGB(255, 0, 255)`) visible anywhere inside the map or coastline.**
     - `lod levels` reports **0 apron-only tiles** (`0 of them apron only` across L1, L2, L3, and L4, compared to `137 of 244 apron only` before).
     - `TimeToCoverMs` $\le 50\text{ ms}$, `TimeToCoarseMs` (all visible L4/L3 tiles drawable with building silhouettes) $\le 500\text{ ms}$.
     - Coastlines align with `CWaterLevel` without rectangular brown slabs sticking out into the sea.

---

## Phase 5: Memory Eviction Polish, Teleport Soak & Default Mode Cutover

### Scope
- Wire `lodgen_trim_caches` into `LodGen::Update` every 120 frames to hold Rust texture pixel cache $\le 24\text{ MB}$ and idle model proxies $\le 32\text{ MB}$.
- Verify `EvictGeometry()` ($96\text{ MB}$ cap) and `FreeFarthestAtlas()` ($160\text{ MB}$ cap) under rapid camera teleports across the map.
- Flip the default `LodGen::ModeIndex` / `ActiveMode` from `LOD_MODE_ORIGINAL` to `LOD_MODE_GENERATED` once all acceptance gates pass.

### Acceptance Test
- **In-game 20-teleport soak test**:
  - Script 20 rapid camera teleports between Beach, Mainland, Airport, Docks, and $z = 315\text{ m}$ air views.
  - `WorstBuildMs` stays $\le 3.5\text{ ms}$ on the main thread.
  - `AtlasBytes` stays $\le \text{AtlasQuota}()$, `GeometryBytes` stays $\le \text{GeomMB} \times 1024^2$, `TexturePixelBytes` stays $\le 24\text{ MB}$.
  - At every teleport destination, `void on` shows **zero magenta** in all 4 directions.
