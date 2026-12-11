#ifndef __LODGEN_H__
#define __LODGEN_H__

class CSimpleModelInfo;

// The far field, drawn from the map's own geometry.
//
// The map is static, so it is baked once: at level load every model the map
// places is streamed in, snapshotted into the Rust crate and merged, chunk by
// chunk, into one mesh and one texture page per chunk per level. Nothing is
// built while the player is flying, and nothing is built from collision data.
//
// A chunk is a square of the map. The chunks are not a fixed grid: the placed
// instances decide. Their footprints are rasterised, the connected land areas
// are labelled (Vice City is one, a mod's detached area is another), and each
// area is split by a quadtree until a piece is small enough or sparse enough. A
// piece with nothing in it - open sea, the water between islands - is not a
// chunk at all: the engine's own water covers the sea and the chain never draws
// it.
//
// The four levels cover the same chunks, but each is drawn only in its own ring:
//
//   L1  everything within      [0, Distance)
//   L2  the ring               [Distance, FarDistance)
//   L3  the ring               [FarDistance, CoarseDistance)
//   L4  everything beyond      [CoarseDistance, the horizon)
//
// A chunk is drawn at exactly one level, chosen by the distance from the camera
// to the chunk's own rectangle, so no two levels ever cover the same ground and
// nothing z-fights. Coarsest is drawn first, finest last. The radii are snapped
// to the chunk grid, so a ring is always a whole number of chunks.

// How the world is drawn beyond the detailed range. One or the other, switched
// at runtime: a building is never drawn twice.
enum {
  LOD_MODE_GENERATED = 0, // the baked far field
  LOD_MODE_ORIGINAL = 1,  // the map's own authored LOD models
};

namespace LodGen {
enum {
  LEVEL_L1 = 0, // finest, nearest
  LEVEL_L2,
  LEVEL_L3,
  LEVEL_L4, // coarsest, no upper bound
  LEVELS
};

// How much of a model the crate keeps at each level: a clustering detail that
// divides the model into 32 * detail cells across its diagonal. 1.0 is nearly
// the source, 0.2 is a handful of boxes.
extern float Detail[LEVELS];

// The ring radii in metres: Distance ends L1, FarDistance ends L2,
// CoarseDistance ends L3 (L4 has no upper bound). Each is snapped up to a whole
// number of chunk-grid units by ClampDistances.
extern float Distance;
extern float FarDistance;
extern float CoarseDistance;
extern float Fade;

// The edge of the finest atlas page in texels. Coarser levels take a quarter of
// the page per step, so the page follows the detail the level keeps.
extern int32 AtlasSize;
// Worker threads for the bake. 0 picks a count from the machine.
extern int8 Threads;

// What the settings file says the next start uses, and what this frame draws.
extern int8 ModeIndex;
extern int8 ActiveMode;
extern bool Started;

extern bool Enabled;
// How many instances of the map's authored stand-in models are in the world and
// not drawn, because the generated far field covers them. Reported at bake time.
extern int SkippedStandIns;

// True when this frame draws the baked far field.
bool Generated(void);
// True when the far field should be baked and drawn at all.
bool Wanted(void);
// Switches the mode on the spot: what the other mode drew is dropped and this
// one takes over from the next frame. No restart.
void SwitchMode(int8 mode);

// The radii have to stay ordered and on the chunk grid. Nothing is clamped to
// the world draw distance - the far field is meant to reach across the map.
void ClampDistances(void);
// How far the world itself is drawn, and the end of its detail range. The engine
// sizes its culling and streaming to these; the far field starts where they end.
float WorldDrawDistance(void);
float SwitchDistance(void);
// Metres of fade band at the switch, which the engine's own stand-ins use.
extern float Fade;
// Whether a placed model is one the far field stands in for, so the engine may
// stop streaming it past the switch distance.
bool Eligible(CSimpleModelInfo *mi);
// The level a distance belongs to (LEVEL_L1..LEVEL_L4).
int LevelAt(float dist);
// The band of a level: [start, end). An end of 0 means "no upper bound".
void BandOf(int level, float *start, float *end);
// Bakes the whole far field. Called once the world and the player are ready,
// inside the level load, and blocks there: a slow load is acceptable, a missing
// chunk is not.
void SeedAtLevelLoad(void);
// Draws the chunks of the rings that are visible right now. Called from the
// scene render, after the horizon and before the world bodies.
void Render(void);

// What the chain is allowed to draw, one switch per level. The debug menu's LOD
// page and the bridge's "lod show" both drive these; the render path reads them
// every frame, so nothing is rebuilt when one changes.
extern int8 ShowLevel[LEVELS];

// What the last frame drew, so a switch that has nothing to switch says so
// instead of looking broken.
extern int LastFrameDraws[LEVELS];
extern int LastFrameTris[LEVELS];
extern int LastFrameChunks;
extern float LastFrameMs;

// What the bake produced, for the frame profile and the test bridge.
extern int ChunkCount;        // chunks with geometry, over the whole map
extern int ComponentCount;    // connected land areas the chunks were cut from
extern int ChunkLevelsBuilt;  // chunk-level models installed
extern int BuiltPerLevel[LEVELS]; // and how many per level
extern int ChunkDroppedTris; // additive triangles the bake refused (light, not surface)
extern int ChunkTris;         // triangles across every chunk and level
extern long long ChunkBytes;  // vertex and index bytes uploaded for the chunks
extern int AtlasPages;        // pages uploaded
extern long long AtlasBytes;  // and their bytes on the device, mips included
extern float BakeSeconds;     // how long the whole bake took
extern float ChunkUnit;       // the finest chunk edge: the radius grid

// Modes and doors.
void Invalidate(void);
void Shutdown(void);

// Reports. `lod levels` prints the bake: the components, the chunk sizes, the
// instances per chunk and the cost per level. `lod chunks` prints what the last
// frame drew and why a chunk was not drawn.
void DumpBake(void);
void DumpChunks(int maxLines);
} // namespace LodGen

#endif // __LODGEN_H__
