#ifndef __LODGEN_RUST_SHIM_H__
#define __LODGEN_RUST_SHIM_H__

#include <stdint.h>

#include "LodGenRust.h"

// The Rust crate's LodContext, driven from the chain in LodGen.cpp.
//
// The contract is `src/renderer/LodGenRust.h`: models and textures are
// registered once by id, and a chunk is one synchronous call per level that
// returns the merged geometry and one atlas page. This file is the only place
// that touches the crate, so a change to the header changes one file and not the
// bake.
namespace LodGenRust {
// Creates the context for the level that is loaded, replacing any previous one.
void Reset(const char *cacheDirUtf8);
void Destroy(void);
bool Ready(void);
// The generation the crate is on: a result from an older one belongs to a level
// that is no longer loaded.
uint32_t Generation(void);
void Invalidate(void);

// Registers a model's own DFF geometry, once, before any chunk is baked. `mesh`
// borrows the caller's arrays for the duration of the call; the crate copies
// what it keeps.
bool SubmitModel(uint32_t model, const char *name, const LodMeshInput &mesh,
                 const float detailPerLevel[4]);
// Registers a texture's <=64x64 RGBA copy. The id is derived from the texture's
// name, so the same albedo keeps its id across a level load.
uint32_t RegisterTexture(const char *name, int width, int height, bool hasAlpha,
                         const uint8 avg[3], const uint8 *rgba);

// Bakes one chunk at one level. The crate copies every mesh it is handed, so the
// job's arrays only have to live for the call. Returns false when the crate
// refused the job; `view` is only meaningful when it returns true.
bool BuildChunk(const LodChunkJobDesc &job, LodChunkOutputView &view,
                LodChunkOutputHandle **handle);
void FreeChunk(LodChunkOutputHandle *handle);

void MemoryStats(LodMemoryStats &out);
} // namespace LodGenRust

#endif // __LODGEN_RUST_SHIM_H__
