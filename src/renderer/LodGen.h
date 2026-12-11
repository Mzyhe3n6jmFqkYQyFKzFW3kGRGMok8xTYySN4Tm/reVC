#ifndef __LODGEN_H__
#define __LODGEN_H__

class CSimpleModelInfo;

// How the world is drawn beyond the detailed range. One or the other, switched
// at runtime: a building is never drawn twice and a level of the chain never
// mixes with the map's own stand-ins.
enum {
  LOD_MODE_GENERATED = 0, // generated stand-ins for the far scenery
  LOD_MODE_ORIGINAL = 1,  // the map's own authored LOD models
};

// The chain:
//   L0  the real model, within [Lod] Distance
//   L1..L4  generated stand-ins, each with a distance band, descending detail
// The coarsest level has no upper bound and covers the whole map, so a level
// that exists is drawn wherever it is, however far the camera is.
//
// The stand-ins are not one atomic per model: every level is merged per 250 m
// tile of the map, so the far scenery costs a handful of draw calls per visible
// tile instead of one per building. A tile is split into batches by the alpha
// class of the surface (opaque, alpha tested, blended, additive) and by whether
// its source asks for lighting, because those two things have to reach the
// device as different state. Nothing in the draw path looks at a model or at
// every placed building; the tiles are indexed once, when the level loads.
namespace LodGen {
enum {
  LEVEL_L1 = 0, // fine
  LEVEL_L2,
  LEVEL_L3,
  LEVEL_L4, // coarsest, no upper bound
  LEVELS
};

// Level detail: a clustering cell of `1.0 / detail` times a base cell, so a
// bigger number keeps more of the model. L1 is nearly the source.
extern float Detail[LEVELS];
// The bands, in metres. L1 starts at Distance, L2 at FarDistance, L3 at
// CoarseDistance, L4 at the world draw distance (and has no upper bound).
extern float Distance;
extern float FarDistance;
extern float CoarseDistance;
// Metres of fade band at the L0/L1 switch.
extern float Fade;
// How much smaller than the model it stands for a generated stand-in is drawn,
// about the object's own centre, so its surfaces sit inside the real volume and
// a real wall wins the depth test instead of flickering against the stand-in.
// 1.0 is off; at 0.99 a ten-metre object is pulled in five centimetres on each
// side, which is a couple of depth units at the switch distance.
extern float Inset;

// How many levels of the chain carry a baked texture. Each textured tile is one
// extra texture (512x512 for L1 by default, half that for every level after),
// so the near levels get one and the coarse ones keep their vertex colour.
extern int8 TextureLevels;
// The edge of the finest atlas, in texels. A 250 m tile at 512 is 0.49 m per
// texel; the levels after L1 halve it.
extern int32 AtlasSize;
// The ceiling for every atlas together, in MB. It is also held below a share of
// [Budgets] TotalMB, and a tile that does not fit keeps its flat colour.
extern int32 AtlasMB;
// Worker threads for the CPU side of a tile build. 0 picks a count from the
// machine.
extern int8 Threads;
// The main-thread budget of one frame for LOD work, in milliseconds.
extern float BuildMs;
// Whether a tile that is wholly behind an occluder is skipped.
extern bool Occlusion;

// What the settings file says the next start uses, and what this frame draws.
extern int8 ModeIndex;
extern int8 ActiveMode;
extern bool Started;

// Which side merges a tile: the C++ merge in this file, or the Rust crate in
// lodgen/. Both take the same instances and the same level parameters, so they
// can be compared in one session with `lod backend cpp|rust`; the C++ merge is
// the reference. The difference is what a tile does about a model whose DFF is
// not resident: C++ waits for it and then builds without it, Rust fills the
// instance from the model's boot collision silhouette so the chunk is never
// empty.
enum {
  LOD_BACKEND_CPP = 0,
  LOD_BACKEND_RUST = 1,
};
extern int8 Backend;
// Switches the backend on the spot: what the other one built is dropped and the
// chain rebuilds from its cache. No restart.
void SetBackend(int8 backend);

extern bool Enabled;
// How many instances of the map's authored stand-in models are in the world and
// not drawn, because generated mode covers them. Reported once at level load.
extern int SkippedStandIns;

// True when this frame draws generated stand-ins.
bool Generated(void);
// True when stand-ins should be built and drawn at all.
bool Wanted(void);

// The switch distance in metres, clamped to a sane range.
float SwitchDistance(void);
float FarDistanceClamped(void);
float CoarseDistanceClamped(void);
// The chosen distances have to stay ordered; nothing is clamped to the world
// draw distance, only to the hard maxima below.
void ClampDistances(void);
// How far the world is drawn at all, in metres ([Display] DrawDistance scales
// it). The coarsest LOD band starts here.
float WorldDrawDistance(void);

// The band of a level: [start, end). An end of 0 means "no upper bound".
void BandOf(int level, float *start, float *end);
// The level a distance belongs to (LEVEL_L1..LEVEL_L4).
int LevelAt(float dist);

// Whether this model is worth a stand-in: a map building big enough to be seen
// at the switch distance. Small props keep their own draw distance.
bool Eligible(CSimpleModelInfo *mi);

// The boot snapshot of the map's collision.
//
// A stand-in is built from the collision volumes of the model it stands for,
// and the engine does not keep those: CColStore::LoadCollision frees every
// .col slot outside the player's sector as soon as play begins, which leaves a
// CColModel with nothing but its outer box. A tile built afterwards would have
// no silhouette to draw, which is what an apron-only far field looks like.
//
// So the chain takes its own copy once, while every .col file is still in
// memory, and never asks CColModel again. The table owns every byte of it; no
// pointer into CColStore survives the capture. The layouts below are the ones
// in LodGenRust.h (LodColBox, LodColTri, LodVec3) on purpose, so the Rust side
// can borrow these arrays instead of copying them a second time.
struct ColSilBox {
  float min[3];
  float max[3];
  uint8 surface; // eSurfaceType
  uint8 piece;
  uint8 pad[2];
};
struct ColSilSphere {
  float center[3];
  float radius;
  uint8 surface; // eSurfaceType
  uint8 pad[3];
};
struct ColSilTri {
  uint16 v[3]; // indexes into the silhouette's own vertices
  uint8 surface;
  uint8 pad;
};
struct ColSilVertex {
  float x, y, z; // decompressed once, at the capture
};
// One model's silhouette, borrowed from the table. Valid until Shutdown().
struct ColSilhouette {
  const ColSilBox *boxes; // nil when numBoxes is 0
  uint32 numBoxes;
  const ColSilSphere *spheres;
  uint32 numSpheres;
  const ColSilVertex *vertices;
  uint32 numVertices;
  const ColSilTri *triangles;
  uint32 numTriangles;
  float bmin[3];
  float bmax[3];
  float radius;
  // The surface most of the model is made of, for shading a silhouette that
  // has no texture: a beach reads as sand and a road as tarmac.
  uint8 dominantSurface;
  // 0 when the model had no collision volumes at all, so only its box is
  // captured. A model like that still gets an entry: the box is what it is.
  uint8 hasVolumes;
  int32 colSlot; // the col store slot the volumes came from, -1 if none
};
// The map's land/water raster, copied the same way. A cell is NO_WATER for
// land and otherwise an index into `levels`, so the coast can be clipped
// without asking the water code anything per tile.
struct ColWaterMask {
  const int8 *cells; // width * height, x first (mx * height + my)
  int32 width, height;
  int32 x0, y0;       // world cell index of the first column and row
  const float *levels; // the height of each water level in metres
  int32 numLevels;
  float openSeaZ; // the height of the water outside the raster
  float cellSize; // metres per cell
  float worldX0, worldY0; // world corner of cell x0, y0
};

// Called once the .col files are loaded and before anything can evict a slot.
void CaptureBootSilhouettes(void);
// Called once the water raster exists. It is built later than the collision,
// so this is a second hook and not part of the first one.
void CaptureBootWaterMask(void);
// How many models the boot capture holds, 0 when it did not run.
int CapturedSilhouettes(void);
// The capture of one model, or false when it is not in the table. The view
// borrows the table's arrays, which outlive every CColModel.
bool SilhouetteOf(int32 model, ColSilhouette *out);
bool WaterMaskOf(ColWaterMask *out);
// Prints what the water raster says about one world position and the sub-cells
// around it, so a chunk with a hole in its floor says why.
void DumpWater(float x, float y);
// One tile's instances and what the chain holds for each of them.
void DumpTileInfo(float x, float y);
// Where a screen pixel lands on the ground plane.
void ScreenToGround(float px, float py);
// The whole raster as a coarse land/water picture.
void DumpWaterMap(void);
// Logs what was captured for one model next to what the engine has left of it,
// so a copy that survived the eviction can be seen without a debugger.
void DumpSilhouette(int32 model);

// Switches the mode on the spot: frees what the other mode drew and lets this
// one take over from the next frame. No restart.
void SwitchMode(int8 mode);

// Takes the placed map apart into tiles and builds the coarsest level, so the
// whole map is covered from the first frame. Called once the world and the
// player are ready.
void SeedAtLevelLoad(void);
// Drives the build: streaming requests, snapshots, worker results and uploads,
// all inside the frame's budget. Called from the game tick, never while drawing.
void Update(void);
// Draws the stand-ins of the levels that are visible right now. Called from the
// scene render, after the horizon and before the world bodies.
void Render(void);
// What the chain is allowed to draw, one switch per thing it draws. The debug
// menu's LOD page and the bridge's "lod show" both drive these; the render path
// reads them every frame, so nothing is rebuilt when one changes.
extern int8 ShowCover;      // the stage-0 cover boxes
extern int8 ShowLevel[4];   // one per level, coarsest last
extern int8 ShowFloor;      // the land floor quads
extern int8 ShowSea;        // the sea quads (none are emitted today)
extern int8 ShowBuildings;  // the merged instance geometry
extern int8 OnlyChain;      // hide the rest of the world

// What the last frame's draw list actually held, per layer, so a switch that
// has nothing to switch says so instead of looking broken. A stage-0 cover is
// transient by design and a settled chain has none.
extern int LastFrameCoverBatches;
extern int LastFrameLevelParts[4];
extern int LastFrameClassParts[3];   // buildings, floor, sea

// The material classes an installed part can carry. A part is drawn as up to
// three meshes, one per class, because the class is a material and a material
// is what a switch can skip.
enum {
  LOD_CLASS_BUILDINGS = 0,
  LOD_CLASS_FLOOR = 1,
  LOD_CLASS_SEA = 2,
  LOD_CLASSES = 3,
};

// The material index the crate uses for its synthetic grid geometry.
#define LOD_FLOOR_MAT 0xFFFDu
#define LOD_SEA_MAT 0xFFFEu

// Logs one line per tile near the camera: what level it wants, what each level
// has built, whether its sphere passes the frustum test, and what the cover
// says. This is the diagnostic that separates "never built" from "built but not
// drawn" from "built and drawn but empty", which are three different bugs.
void DumpTiles(int maxTiles);
// One line per level: the merge cell, the atlas edge, tiles, draws, triangles
// and the atlas memory, for the report and for `lod levels`.
void DumpLevels(void);
// Changes the shrink factor and rebuilds the chain from it, so the parameter can
// be judged live instead of at the next start.
void SetInset(float inset);
// What the last drawn frame cost: batches drawn, tiles skipped as hidden, and
// milliseconds spent submitting them, for the renderer's frame profile.
extern float LastFrameMs;
extern int LastFrameDraws;
extern int LastFrameOccluded;
// The worst main-thread LOD cost of one frame since ResetStats(), and the worst
// whole frame time in the same window: the two numbers a teleport is judged by.
extern float WorstBuildMs;
extern float WorstFrameMs;
// What is on screen and what it costs, for the frame profile and the test
// bridge: tiles drawn from the chain, tiles that carry a baked atlas, the atlas
// memory that is committed, and tiles still waiting to be built.
extern int BuiltTiles;
extern int AtlasTiles;
extern size_t AtlasBytes;
extern int PendingTiles;
// Tiles built per level, so the chain can be seen refining in `state.lod`.
extern int BuiltPerLevel[LEVELS];
// What the last drawn frame owed and did not have: tiles inside the frustum with
// nothing on screen at all, and tiles drawn coarser than their distance asks
// for. These are the two that matter - a count over the whole map is mostly
// tiles nobody is looking at.
extern int MissingInView;
extern int CoarserInView;
// Tiles the draw skipped because they are inside SwitchDistance while the camera
// is low: the rule that assumes the real world covers that ground. Printing it
// with the camera height says whether the rule is being applied from the air.
extern int SkippedNear;
extern float CameraHeight;
// How complete the built chunks are, counted over every level: a chunk built
// from boot silhouettes has every placed instance represented but no baked DFF
// surface yet, and one built from floor alone has neither. A merged chunk is
// built from DFF proxies only, which is what "done" looks like.
extern int MergedChunks;
extern int SilhouetteChunks;
extern int ApronChunks;
// Triangles drawn per alpha class over every level, so a stand-in that ended up
// blended is visible in the numbers. Indexed by ALPHA_*.
extern int ClassTris[4];
// Tiles currently standing on a stage-0 box (no models needed), and how long
// after a level load or a camera jump the chain took to reach each stage. The
// times are -1 until that stage has been reached since the last jump.
extern int CoverTiles;
// The chain's own memory, each part its own number: vertex and index buffers
// of the merged tiles (held under `GeomMB`), and the CPU-side pixel cache of the
// textures a chart atlas samples (held under 24 MB).
extern long long GeometryBytes;
extern long long TexturePixelBytes;
// Bytes held by the boot collision silhouette table. It is written once, at
// level load, and never grows afterwards.
extern long long SilhouetteBytes;
extern int GeomMB;
extern float TimeToCoverMs;
extern float TimeToCoarseMs;
extern float TimeToFineMs;
void ResetStats(void);
// Recounts the three numbers above; they are not kept up to date per draw
// because nothing but a report reads them.
void RefreshCounts(void);

// Drops every stand-in, so the next request builds them again (a changed
// detail, or a map reload).
void Invalidate(void);
void Shutdown(void);
} // namespace LodGen

#endif // __LODGEN_H__
