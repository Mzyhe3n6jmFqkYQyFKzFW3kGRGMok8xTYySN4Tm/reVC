#ifndef __LODGEN_RUST_H__
#define __LODGEN_RUST_H__

// Pure-data FFI contract between reVC (src/renderer/LodGen.cpp) and the Rust
// staticlib crate in lodgen/.
//
// Rules of this boundary:
//   1. Every struct crossing extern "C" is #[repr(C)] POD using fixed-width
//      integers and IEEE-754 floats. No RenderWare type (RpAtomic, RpGeometry,
//      RwTexture, RwRaster), no CEntity, and no C++ STL container ever crosses.
//   2. Every entry point catches Rust panics with catch_unwind and returns a
//      LodStatus code.
//   3. Immutable model data (collision silhouettes, downsampled <=64x64 texture
//      pixels, and snapshotted DFF meshes) is registered once by ID and owned
//      by LodContext, avoiding per-frame geometry or texture copies across FFI.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opaque handles owned by the Rust crate.
typedef struct LodContext LodContext;
typedef struct LodMeshOutputHandle LodMeshOutputHandle;
typedef struct LodTileOutputHandle LodTileOutputHandle;
typedef struct LodChunkOutputHandle LodChunkOutputHandle;

typedef enum LodStatus {
  LOD_STATUS_OK = 0,
  LOD_STATUS_INVALID_ARG = -1,
  LOD_STATUS_OUT_OF_MEMORY = -2,
  LOD_STATUS_EMPTY_GEOMETRY = -3,
  LOD_STATUS_CACHE_MISS = -4,
  LOD_STATUS_QUEUE_EMPTY = -5,
  LOD_STATUS_PANIC = -99,
} LodStatus;

// Matches LodGen::ALPHA_* in LodGen.cpp.
typedef enum LodAlphaClass {
  LOD_ALPHA_OPAQUE = 0,
  LOD_ALPHA_CUTOUT = 1,
  LOD_ALPHA_BLEND = 2,
  LOD_ALPHA_ADD = 3,
  LOD_ALPHA_CLASSES = 4,
} LodAlphaClass;

// Matches LodGen::LIT_* in LodGen.cpp.
typedef enum LodLitClass {
  LOD_LIT_OFF = 0,
  LOD_LIT_ON = 1,
  LOD_LIT_CLASSES = 2,
} LodLitClass;

// Progression state of a built tile chunk.
typedef enum LodChunkStage {
  LOD_STAGE_EMPTY = 0,
  LOD_STAGE_APRON = 1,      // floor apron only (no placed instances)
  LOD_STAGE_SILHOUETTE = 2, // built from CColModel silhouettes (+/- partial DFF)
  LOD_STAGE_MERGED = 3,     // 100% of placed instances built from DFF meshes
} LodChunkStage;

// Alpha classes a chunk bake can emit. A chunk is opaque by contract: a blended
// surface (glass, water) is drawn opaque with its own texture, because in the far
// field a blended surface reads as a hole through the building; foliage keeps its
// alpha test as cutout; additive geometry is light, not a surface, and is dropped
// (counted in `dropped_triangles`) rather than drawn as a flat plate. There is no
// blended or additive slot at all. Matches LOD_CHUNK_ALPHA_* in
// lodgen/src/types.rs.
typedef enum LodChunkAlphaClass {
  LOD_CHUNK_ALPHA_OPAQUE = 0,
  LOD_CHUNK_ALPHA_CUTOUT = 1,
  LOD_CHUNK_ALPHA_CLASSES = 2,
} LodChunkAlphaClass;

typedef struct LodVec3 {
  float x;
  float y;
  float z;
} LodVec3;

typedef struct LodTri {
  uint16_t v[3];
  uint16_t mat;
} LodTri;

// One material of a model's source mesh.
typedef struct LodMaterialDesc {
  uint8_t alpha_class;    // LodAlphaClass
  uint8_t lit;            // LodLitClass
  uint8_t has_alpha;      // 0 or 1
  uint8_t pad0;
  uint8_t colour_rgba[4]; // RpMaterial color
  uint8_t avg_rgb[3];     // average texture RGB (for untextured levels)
  uint8_t pad1;
  uint32_t texture_id;    // 0 if untextured, else ID registered via lodgen_register_texture
  char tex_name[32];      // null-terminated ASCII name for .lod cache files
} LodMaterialDesc;

// Input snapshot of a model's RenderWare RpGeometry atomics.
typedef struct LodMeshInput {
  LodVec3 bmin;
  LodVec3 bmax;
  LodVec3 avg_prelit;               // 0..1 average prelight colour
  const LodVec3 *positions;         // length = num_vertices
  const LodVec3 *normals;           // length = num_vertices, or NULL if no normals
  const uint8_t *colours_rgba;      // length = num_vertices * 4, or NULL
  const float *uvs;                 // length = num_vertices * 2, or NULL
  const LodTri *triangles;          // length = num_triangles
  const LodMaterialDesc *materials; // length = num_materials
  uint32_t num_vertices;
  uint32_t num_triangles;
  uint32_t num_materials;
} LodMeshInput;

// One collision box from CColModel::boxes.
typedef struct LodColBox {
  LodVec3 bmin;
  LodVec3 bmax;
  uint8_t surface; // eSurfaceType
  uint8_t piece;
  uint8_t pad[2];
} LodColBox;

// One collision triangle from CColModel::triangles.
typedef struct LodColTri {
  uint16_t v[3];
  uint8_t surface; // eSurfaceType
  uint8_t pad;
} LodColTri;

// One collision sphere from CColModel::spheres.
typedef struct LodColSphere {
  LodVec3 center;
  float radius;
  uint8_t surface; // eSurfaceType
  uint8_t pad[3];
} LodColSphere;

// Boot-captured collision silhouette of an eligible model, taken right after
// CColStore::LoadAllCollision() before distant .col volumes are evicted.
// The array layouts are the ones in LodGen.h (ColSilBox, ColSilSphere,
// ColSilVertex, ColSilTri) on purpose, so the table can be passed by pointer
// instead of being copied a second time.
typedef struct LodColSilhouetteDesc {
  LodVec3 bmin;
  LodVec3 bmax;
  const LodColBox *boxes;         // length = num_boxes (NULL if 0)
  uint32_t num_boxes;
  const LodColSphere *spheres;    // length = num_spheres (NULL if 0)
  uint32_t num_spheres;
  const LodVec3 *col_vertices;    // length = num_col_vertices (NULL if 0)
  uint32_t num_col_vertices;
  const LodColTri *col_triangles; // length = num_col_triangles (NULL if 0)
  uint32_t num_col_triangles;
} LodColSilhouetteDesc;

// Downsampled (<= 64x64) RGBA texture copy from RwRaster::toImage().
typedef struct LodTextureDesc {
  uint32_t width;
  uint32_t height;
  uint8_t has_alpha;
  uint8_t avg_rgb[3];
  const uint8_t *rgba_pixels; // length = width * height * 4, or NULL for average-only
  char name[32];
} LodTextureDesc;

// World-space land/water raster from CWaterLevel::ms_pWaterMask.
// cell == -128 (NO_WATER) is land; >= 0 indexes water_zs.
typedef struct LodWaterMaskDesc {
  const int8_t *cells; // length = width * height, laid out x-first (mx * height + my)
  int32_t width;
  int32_t height;
  int32_t x0;          // cell index of first column
  int32_t y0;          // cell index of first row
  float cell_size;     // SMALL_SECTOR_SIZE (32.0f)
  float x_offset;      // WATER_X_OFFSET (400.0f)
  float start_x;       // WATER_START_X (-2048.0f)
  float start_y;       // WATER_START_Y (-2048.0f)
  float default_sea_z; // open sea height (6.0f)
} LodWaterMaskDesc;

// One placed entity inside a 250 m tile job (56 bytes).
// The worker looks up `model_id` inside LodContext (using its clustered DFF
// proxy if ready, or its registered LodColSilhouette if not).
typedef struct LodTileInstance {
  uint32_t model_id;
  LodVec3 right;
  LodVec3 forward;
  LodVec3 up;
  LodVec3 pos;
  uint8_t clip;  // 1 if model spans > 250 m and must be clipped to tile bounds
  uint8_t water; // 1 if the model is sea, a seabed or a water surface: it does
                 // not set the land floor's height or colour
  uint8_t pad[2];
} LodTileInstance;

// Parameters for building one 250 m tile at one level.
typedef struct LodTileJobDesc {
  uint32_t generation;
  int32_t level;       // 0 = L1, 1 = L2, 2 = L3, 3 = L4
  int32_t bx;          // tile X index in [-32, 32)
  int32_t by;          // tile Y index in [-32, 32)
  uint8_t priority;    // 0 = coarse L4, 1 = proxy, 2 = fine L1..L3
  uint8_t textured;    // 1 if level carries a baked chart atlas
  uint8_t emit_floor;  // 1 to emit coast-clipped land floor quads
  uint8_t pad0;
  int32_t atlas_size;  // base edge in texels (512, 256, 128, 64, or 0)
  float block_size;    // 250.0f
  float cell_size;     // 1.5f, 4.0f, 8.0f, or 32.0f
  float peel_radius;   // detail radius around camera to peel away
  float inset;         // per-object shrink factor about object centre (e.g. 0.99f)
  LodVec3 camera;
  LodVec3 ambient;     // 0..1 frame ambient RGB for untextured colour compensation
  const LodTileInstance *instances;
  uint32_t num_instances;
} LodTileJobDesc;

// Borrowed zero-copy view of one (AlphaClass, LitClass) batch output.
typedef struct LodPartView {
  LodVec3 bmin;
  LodVec3 bmax;
  const LodVec3 *positions;    // length = num_vertices
  const LodVec3 *normals;      // length = num_vertices
  const uint8_t *colours_rgba; // length = num_vertices * 4
  const float *uvs;            // length = num_vertices * 2
  const LodTri *triangles;     // length = num_triangles
  uint32_t num_vertices;
  uint32_t num_triangles;
} LodPartView;

// Borrowed zero-copy view of a completed tile build, including its mipmapped
// chart atlas and all 8 (AlphaClass x LitClass) parts.
typedef struct LodTileOutputView {
  uint32_t generation;
  int32_t level;
  int32_t bx;
  int32_t by;
  LodVec3 camera;
  uint32_t total_vertices;
  uint32_t total_triangles;
  uint32_t used_mesh_count;       // instances built from DFF proxies
  uint32_t used_silhouette_count; // instances built from CColModel silhouettes
  uint8_t stage;                  // LodChunkStage (APRON, SILHOUETTE, or MERGED)
  uint8_t floor_only;             // 1 only if tile had 0 placed geometry & only floor
  uint8_t pad[2];
  // Mipmapped RGBA8888 chart atlas: mip 0 is base_size x base_size, followed
  // contiguously by mip 1 (base_size/2), ..., down to 1x1.
  uint32_t atlas_base_size;
  uint32_t atlas_mip_count;
  const uint8_t *atlas_rgba_mips;
  size_t atlas_total_bytes;
  // Indexed as parts[alpha_class][lit_class].
  LodPartView parts[LOD_ALPHA_CLASSES][LOD_LIT_CLASSES];
} LodTileOutputView;

// One placed model inside a chunk bake. `mesh` is the model's own source
// geometry when the driver hands it over with the instance, or NULL to use the
// snapshot the context already holds for `model_id`, clustered at this job's
// level. An empty mesh is treated like a NULL one. A model with no geometry
// contributes nothing: a collision box is not a LOD.
typedef struct LodChunkInstance {
  uint32_t model_id;
  LodVec3 right;
  LodVec3 forward;
  LodVec3 up;
  LodVec3 pos;
  uint8_t clip;  // 1 to clip this model's triangles to the chunk square, for a
                 // district model placed in several chunks
  uint8_t pad[3];
  const LodMeshInput *mesh; // NULL: use the model's snapshot in the context
} LodChunkInstance;

// Parameters for baking one chunk of one level: a square region of the map (not
// a 250 m tile), merged at this level's cell size, with this level's atlas page.
// There is no camera and no peel radius: the bake happens once at level load and
// its result must not depend on where the player was standing.
typedef struct LodChunkJobDesc {
  uint32_t generation;
  int32_t level;       // 0 = L1, 1 = L2, 2 = L3, 3 = L4
  int32_t atlas_size;  // atlas page edge in texels (512, 256, 128, 64, or 0)
  uint8_t textured;    // 1 if this level carries a baked chart atlas
  uint8_t pad0[3];
  LodVec3 origin;      // chunk minimum corner in world space
  float size;          // chunk edge in metres (1000 and up, not 250)
  float cell_size;     // this level's merge cell in metres
  float inset;         // per-object shrink about object centre (e.g. 0.99f)
  const LodChunkInstance *instances;
  uint32_t num_instances;
} LodChunkJobDesc;

// Borrowed zero-copy view of a completed chunk bake. Only the opaque and cutout
// alpha classes exist here: a chunk has no blended or additive output at all.
typedef struct LodChunkOutputView {
  uint32_t generation;
  int32_t level;
  LodVec3 origin;
  float size;
  uint32_t total_vertices;
  uint32_t total_triangles;
  uint32_t used_mesh_count;   // instances that contributed geometry
  uint32_t dropped_triangles; // additive triangles the bake refused (light, not
                              // surface); blended surfaces are drawn opaque
  uint8_t stage;              // LodChunkStage (EMPTY or MERGED)
  uint8_t pad[3];
  // Mipmapped RGBA8888 page: mip 0 is atlas_base_size x atlas_base_size,
  // followed contiguously by mip 1 (base_size/2), ..., down to 1x1.
  uint32_t atlas_base_size;
  uint32_t atlas_mip_count;
  const uint8_t *atlas_rgba_mips;
  size_t atlas_bytes;  // size of the whole mip pyramid
  size_t vertex_bytes; // geometry of every emitted part
  // Indexed as parts[chunk_alpha_class][lit_class].
  LodPartView parts[LOD_CHUNK_ALPHA_CLASSES][LOD_LIT_CLASSES];
} LodChunkOutputView;

typedef struct LodMemoryStats {
  size_t silhouette_bytes;
  size_t texture_pixel_bytes;
  size_t proxy_mesh_bytes;
  uint32_t registered_silhouettes;
  uint32_t registered_textures;
  uint32_t ready_proxies[4];
  uint32_t pending_jobs;
  uint32_t completed_jobs;
  // Models whose stand-in turned out to be a billboard and that are therefore
  // drawn from their boot silhouette. Reported so the crossed-card rule can be
  // seen working instead of only looked at.
  uint32_t card_models;
} LodMemoryStats;

// Lifecycle & configuration
LodStatus lodgen_context_create(uint32_t num_threads,
                                const char *cache_dir_utf8,
                                LodContext **out_ctx);
void lodgen_context_destroy(LodContext *ctx);
LodStatus lodgen_invalidate(LodContext *ctx);
LodStatus lodgen_set_water_mask(LodContext *ctx, const LodWaterMaskDesc *mask);

// Asset registration (called once per model/texture when loaded)
LodStatus lodgen_register_silhouette(LodContext *ctx, uint32_t model_id,
                                     const LodColSilhouetteDesc *desc);
LodStatus lodgen_register_texture(LodContext *ctx, uint32_t texture_id,
                                  const LodTextureDesc *desc);
LodStatus lodgen_submit_model_snapshot(LodContext *ctx, uint32_t model_id,
                                       const char *model_name_utf8,
                                       const LodMeshInput *mesh,
                                       const float detail_per_level[4]);

// Synchronous pure-data API (for offline tests & deterministic A/B comparison)
LodStatus lodgen_cluster_model_sync(const LodMeshInput *src, float detail,
                                    LodMeshOutputHandle **out_handle,
                                    LodPartView *out_view);
void lodgen_free_mesh_output(LodMeshOutputHandle *handle);

LodStatus lodgen_build_tile_sync(LodContext *ctx, const LodTileJobDesc *job,
                                 LodTileOutputHandle **out_handle,
                                 LodTileOutputView *out_view);
void lodgen_free_tile_output(LodTileOutputHandle *handle);

// Level-load chunk bake: a whole region of the map at one level, built from the
// models' own geometry only (no floor, no apron, no sea), opaque + foliage
// cutout only, one atlas page with its mip pyramid. The job copies every mesh it
// is handed, so the driver's arrays only have to live for the call, and the
// output does not depend on instance order. It is synchronous because the bake is
// a level-load sweep whose result never changes afterwards; call it off the main
// thread if the load screen is not up.
LodStatus lodgen_build_chunk_sync(LodContext *ctx, const LodChunkJobDesc *job,
                                  LodChunkOutputHandle **out_handle,
                                  LodChunkOutputView *out_view);
void lodgen_free_chunk_output(LodChunkOutputHandle *handle);

// Asynchronous worker-queue API (driven from C++ inside BuildMs frame budget)
LodStatus lodgen_submit_tile_job(LodContext *ctx, const LodTileJobDesc *job);
LodStatus lodgen_poll_tile_result(LodContext *ctx,
                                  LodTileOutputHandle **out_handle,
                                  LodTileOutputView *out_view);

// Memory trimming & diagnostics
LodStatus lodgen_trim_caches(LodContext *ctx, size_t max_texture_bytes,
                             uint32_t max_proxy_slice);
LodStatus lodgen_get_memory_stats(const LodContext *ctx,
                                  LodMemoryStats *out_stats);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // __LODGEN_RUST_H__
