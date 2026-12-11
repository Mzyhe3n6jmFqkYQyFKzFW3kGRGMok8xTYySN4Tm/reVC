#include "common.h"

#include <string.h>
#include <string>
#include <unordered_map>

#include "LodGenRustShim.h"

namespace LodGenRust {
static LodContext *s_ctx;
// The crate starts at generation 1 and bumps its own on invalidate, so the
// driver's counter is incremented with it and a job tagged with this number is
// never mistaken for one from before a rebuild.
static uint32_t s_generation = 1;

// The id one texture is registered under, keyed by its name. A texture that is
// freed and re-created on a level load lands on a new RwTexture pointer, and the
// same albedo has to keep the same id on the other side.
static std::unordered_map<std::string, uint32_t> s_texIds;

static uint32_t IdFromName(const char *name) {
  uint32_t h = 2166136261u;
  for (const char *p = name; p != nil && *p != '\0'; p++) {
    h ^= (uint8_t)*p;
    h *= 16777619u;
  }
  return h != 0 ? h : 1u; // 0 is "no texture" on the other side
}

bool Ready(void) { return s_ctx != nil; }

uint32_t Generation(void) { return s_generation; }

void Destroy(void) {
  if (s_ctx != nil) {
    lodgen_context_destroy(s_ctx);
    s_ctx = nil;
  }
  s_texIds.clear();
}

void Reset(const char *cacheDirUtf8) {
  Destroy();
  s_generation = 1;
  LodContext *ctx = nil;
  if (lodgen_context_create(0, cacheDirUtf8, &ctx) != LOD_STATUS_OK || ctx == nil) {
    LOGD(LOGCAT_LOD, "lod: the crate could not create its context; the far field "
                     "stays the map's own stand-ins\n");
    return;
  }
  s_ctx = ctx;
}

void Invalidate(void) {
  if (s_ctx == nil)
    return;
  lodgen_invalidate(s_ctx);
  s_texIds.clear();
  s_generation++;
}

bool SubmitModel(uint32_t model, const char *name, const LodMeshInput &mesh,
                 const float detailPerLevel[4]) {
  if (s_ctx == nil)
    return false;
  return lodgen_submit_model_snapshot(s_ctx, model, name, &mesh, detailPerLevel) ==
         LOD_STATUS_OK;
}

uint32_t RegisterTexture(const char *name, int width, int height, bool hasAlpha,
                         const uint8 avg[3], const uint8 *rgba) {
  if (s_ctx == nil || name == nil || name[0] == '\0')
    return 0;
  std::unordered_map<std::string, uint32_t>::iterator found = s_texIds.find(name);
  if (found != s_texIds.end())
    return found->second;

  uint32_t id = IdFromName(name);
  LodTextureDesc desc;
  memset(&desc, 0, sizeof(desc));
  desc.width = (uint32_t)width;
  desc.height = (uint32_t)height;
  desc.has_alpha = hasAlpha ? 1 : 0;
  desc.avg_rgb[0] = avg[0];
  desc.avg_rgb[1] = avg[1];
  desc.avg_rgb[2] = avg[2];
  desc.rgba_pixels = rgba;
  strncpy(desc.name, name, 31);
  if (lodgen_register_texture(s_ctx, id, &desc) != LOD_STATUS_OK)
    return 0;
  s_texIds[name] = id;
  return id;
}

bool BuildChunk(const LodChunkJobDesc &job, LodChunkOutputView &view,
                LodChunkOutputHandle **handle) {
  if (s_ctx == nil || handle == nil)
    return false;
  *handle = nil;
  if (lodgen_build_chunk_sync(s_ctx, &job, handle, &view) != LOD_STATUS_OK)
    return false;
  return *handle != nil;
}

void FreeChunk(LodChunkOutputHandle *handle) {
  if (handle != nil)
    lodgen_free_chunk_output(handle);
}

void MemoryStats(LodMemoryStats &out) {
  memset(&out, 0, sizeof(out));
  if (s_ctx != nil)
    lodgen_get_memory_stats(s_ctx, &out);
}
} // namespace LodGenRust
