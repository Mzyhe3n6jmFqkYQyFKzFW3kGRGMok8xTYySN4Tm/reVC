#include "common.h"

#include <string.h>
#include <unordered_map>

#include "LodGen.h"
#include "LodGenRust.h"
#include "LodGenRustShim.h"

// The arrays the boot capture holds and the arrays the FFI contract expects are
// the same records, on purpose: the table is passed by pointer, so a level's
// whole collision silhouette crosses the boundary once, in place.
static_assert(sizeof(LodGen::ColSilBox) == sizeof(LodColBox),
              "a boot collision box and an FFI collision box must be one record");
static_assert(sizeof(LodGen::ColSilSphere) == sizeof(LodColSphere),
              "a boot collision sphere and an FFI collision sphere must be one "
              "record");
static_assert(sizeof(LodGen::ColSilVertex) == sizeof(LodVec3),
              "a boot collision vertex and an FFI vertex must be one record");
static_assert(sizeof(LodGen::ColSilTri) == sizeof(LodColTri),
              "a boot collision triangle and an FFI collision triangle must be "
              "one record");

namespace LodGenRust {
static LodContext *s_ctx;
// The crate starts a fresh context at generation 1 and bumps it on every
// invalidate, exactly as the chain's own counter does, so a job tagged with this
// number is never mistaken for one from before a rebuild.
static uint32_t s_generation = 1;

// The id one texture is registered under, keyed by the texture it was copied
// from. The id itself is derived from the texture's name so it survives a new
// context: the same name is the same albedo to the crate, whichever level load
// it was copied in.
struct TexEntry {
  char name[32];
  uint32_t id;
};
static std::unordered_map<const void *, TexEntry> s_textures;

static uint32_t IdFromName(const char *name) {
  uint32_t h = 2166136261u;
  for (const char *p = name; p && *p; p++) {
    h ^= (uint8_t)*p;
    h *= 16777619u;
  }
  return h ? h : 1u; // 0 is "no texture" on the other side
}

bool Ready(void) { return s_ctx != nil; }

uint32_t Generation(void) { return s_generation; }

void Destroy(void) {
  if (s_ctx != nil) {
    lodgen_context_destroy(s_ctx);
    s_ctx = nil;
  }
  s_textures.clear();
}

void Reset(const char *cacheDirUtf8) {
  Destroy();
  s_generation = 1;
  LodContext *ctx = nil;
  LodStatus status =
      lodgen_context_create((uint32_t)(LodGen::Threads < 0 ? 0 : LodGen::Threads),
                            cacheDirUtf8, &ctx);
  if (status != LOD_STATUS_OK || ctx == nil) {
    LOGD(LOGCAT_LOD,
         "lod: the Rust crate could not create its context (status %d), so the "
         "C++ merge builds the tiles\n",
         (int)status);
    return;
  }
  s_ctx = ctx;
}

void Invalidate(void) {
  if (s_ctx == nil)
    return;
  lodgen_invalidate(s_ctx);
  s_textures.clear();
  s_generation++;
}

int RegisterLevelData(void) {
  if (s_ctx == nil)
    return -1;

  int registered = 0;
  for (int32 model = 0; model < MODELINFOSIZE; model++) {
    LodGen::ColSilhouette sil;
    if (!LodGen::SilhouetteOf(model, &sil))
      continue;
    LodColSilhouetteDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.bmin.x = sil.bmin[0];
    desc.bmin.y = sil.bmin[1];
    desc.bmin.z = sil.bmin[2];
    desc.bmax.x = sil.bmax[0];
    desc.bmax.y = sil.bmax[1];
    desc.bmax.z = sil.bmax[2];
    desc.boxes = (const LodColBox *)sil.boxes;
    desc.num_boxes = sil.numBoxes;
    desc.spheres = (const LodColSphere *)sil.spheres;
    desc.num_spheres = sil.numSpheres;
    desc.col_vertices = (const LodVec3 *)sil.vertices;
    desc.num_col_vertices = sil.numVertices;
    desc.col_triangles = (const LodColTri *)sil.triangles;
    desc.num_col_triangles = sil.numTriangles;
    if (lodgen_register_silhouette(s_ctx, (uint32_t)model, &desc) == LOD_STATUS_OK)
      registered++;
  }

  LodGen::ColWaterMask water;
  if (LodGen::WaterMaskOf(&water)) {
    LodWaterMaskDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.cells = water.cells;
    desc.width = water.width;
    desc.height = water.height;
    desc.x0 = water.x0;
    desc.y0 = water.y0;
    desc.cell_size = water.cellSize;
    // The crate indexes the raster from the world corner of its first cell; the
    // offset the water code applies to X is already folded into that corner, so
    // only the difference between the two survives here.
    desc.x_offset = 0.0f;
    desc.start_x = water.worldX0 - (float)water.x0 * water.cellSize;
    desc.start_y = water.worldY0 - (float)water.y0 * water.cellSize;
    desc.default_sea_z = water.openSeaZ;
    if (lodgen_set_water_mask(s_ctx, &desc) != LOD_STATUS_OK)
      LOGD(LOGCAT_LOD,
           "lod: the water mask did not register, the coast cannot be clipped\n");
  }

  LodMemoryStats stats;
  if (lodgen_get_memory_stats(s_ctx, &stats) == LOD_STATUS_OK) {
    LOGD(LOGCAT_LOD,
         "lod: the Rust crate holds %d silhouettes (%.1f MB), %d textures (%.1f "
         "MB)\n",
         (int)stats.registered_silhouettes,
         (double)stats.silhouette_bytes / (1024.0 * 1024.0),
         (int)stats.registered_textures,
         (double)stats.texture_pixel_bytes / (1024.0 * 1024.0));
  }
  return registered;
}

bool RegisterSilhouette(uint32_t model, const LodVec3 &bmin, const LodVec3 &bmax) {
  if (s_ctx == nil)
    return false;
  LodColSilhouetteDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.bmin = bmin;
  desc.bmax = bmax;
  return lodgen_register_silhouette(s_ctx, model, &desc) == LOD_STATUS_OK;
}

uint32_t TextureId(const void *key, const char *name, int w, int h, bool hasAlpha,
                   float avgR, float avgG, float avgB, const uint8 *rgba) {
  if (s_ctx == nil || key == nil || name == nil || w <= 0 || h <= 0 || rgba == nil)
    return 0;

  std::unordered_map<const void *, TexEntry>::iterator found =
      s_textures.find(key);
  if (found != s_textures.end() && strncmp(found->second.name, name, 32) == 0)
    return found->second.id;

  LodTextureDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.width = (uint32_t)w;
  desc.height = (uint32_t)h;
  desc.has_alpha = hasAlpha ? 1 : 0;
  desc.avg_rgb[0] = (uint8)(avgR * 255.0f + 0.5f);
  desc.avg_rgb[1] = (uint8)(avgG * 255.0f + 0.5f);
  desc.avg_rgb[2] = (uint8)(avgB * 255.0f + 0.5f);
  desc.rgba_pixels = rgba;
  strncpy(desc.name, name, sizeof(desc.name) - 1);

  uint32_t id = IdFromName(name);
  if (lodgen_register_texture(s_ctx, id, &desc) != LOD_STATUS_OK)
    return 0;

  TexEntry entry;
  memset(&entry, 0, sizeof(entry));
  strncpy(entry.name, name, sizeof(entry.name) - 1);
  entry.id = id;
  s_textures[key] = entry;
  return id;
}

bool SubmitModel(uint32_t model, const char *name, const LodMeshInput *mesh,
                 const float detailPerLevel[4]) {
  if (s_ctx == nil || mesh == nil)
    return false;
  return lodgen_submit_model_snapshot(s_ctx, model, name, mesh, detailPerLevel) ==
         LOD_STATUS_OK;
}

LodStatus SubmitTile(const LodTileJobDesc *job) {
  if (s_ctx == nil || job == nil)
    return LOD_STATUS_INVALID_ARG;
  LodTileJobDesc desc = *job;
  desc.generation = s_generation;
  return lodgen_submit_tile_job(s_ctx, &desc);
}

LodStatus PollTile(LodTileOutputHandle **handle, LodTileOutputView *view) {
  if (s_ctx == nil)
    return LOD_STATUS_INVALID_ARG;
  return lodgen_poll_tile_result(s_ctx, handle, view);
}

void FreeTile(LodTileOutputHandle *handle) {
  if (handle != nil)
    lodgen_free_tile_output(handle);
}

void MemoryStats(LodMemoryStats *out) {
  if (out == nil)
    return;
  memset(out, 0, sizeof(*out));
  if (s_ctx != nil)
    lodgen_get_memory_stats(s_ctx, out);
}
} // namespace LodGenRust
