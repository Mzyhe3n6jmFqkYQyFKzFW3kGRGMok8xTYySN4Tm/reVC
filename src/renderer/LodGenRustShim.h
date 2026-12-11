#ifndef __LODGEN_RUST_SHIM_H__
#define __LODGEN_RUST_SHIM_H__

#include "LodGenRust.h"

// The Rust crate's LodContext, driven from the chain in LodGen.cpp.
//
// One context per level load. Everything that does not depend on the camera is
// registered once and referenced by id afterwards: the boot collision
// silhouettes, the water mask, the downsampled texture copies and the source
// geometry of every model that is resident. A tile job then crosses the FFI as
// an array of 56-byte instances, and the crate decides per instance whether it
// has the model's DFF proxy or has to fall back to the model's boot silhouette,
// so a chunk is never built from "the models that happened to be loaded".
//
// Nothing RenderWare-shaped is mentioned here on purpose: `key` in TextureId is
// only an identity, and the geometry arrives as the POD arrays of the FFI.
namespace LodGenRust {
// Creates the context for the level that is loaded, replacing any previous one.
// The silhouettes and the water mask are registered by RegisterLevelData after
// this, because the boot capture runs as part of the same level load.
void Reset(const char *cacheDirUtf8);
void Destroy(void);
bool Ready(void);

// The generation of tile jobs the crate is on: a result from an older one is a
// tile the chain no longer wants.
uint32_t Generation(void);
void Invalidate(void);

// Registers every captured silhouette and the water mask. Returns how many
// models were registered, or -1 when there is no context.
int RegisterLevelData(void);

// One model's stand-in, for a model the boot capture does not know: a mod model
// placed after the capture, or one that never had a col file. Only its outer box
// is registered, which is what the crate turns into a box.
bool RegisterSilhouette(uint32_t model, const LodVec3 &bmin, const LodVec3 &bmax);

// The id the crate knows one texture by, registering its <=64x64 RGBA copy the
// first time it is asked for. `key` identifies the texture the copy came from and
// is only ever compared, never dereferenced. 0 means the crate has no copy and
// the tile keeps the material's average colour instead.
uint32_t TextureId(const void *key, const char *name, int w, int h, bool hasAlpha,
                   float avgR, float avgG, float avgB, const uint8 *rgba);

// A model's source geometry. The crate keeps it and clusters it per level on
// its own workers, the first time a tile of that level asks for the model, so
// this call is a copy and not a clustering pass. `mesh` borrows the caller's
// arrays for the duration of the call.
bool SubmitModel(uint32_t model, const char *name, const LodMeshInput *mesh,
                 const float detailPerLevel[4]);

// One tile: every placed instance of it. Each is resolved by the crate to its
// DFF proxy, or to the model's boot silhouette when the proxy is not there.
LodStatus SubmitTile(const LodTileJobDesc *job);
LodStatus PollTile(LodTileOutputHandle **handle, LodTileOutputView *view);
void FreeTile(LodTileOutputHandle *handle);

void MemoryStats(LodMemoryStats *out);
} // namespace LodGenRust

#endif // __LODGEN_RUST_SHIM_H__
