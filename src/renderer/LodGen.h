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
// Tiles currently standing on a stage-0 box (no models needed), and how long
// after a level load or a camera jump the chain took to reach each stage. The
// times are -1 until that stage has been reached since the last jump.
extern int CoverTiles;
// The chain's own memory, each part its own number: vertex and index buffers
// of the merged tiles (held under `GeomMB`), and the CPU-side pixel cache of the
// textures a chart atlas samples (held under 24 MB).
extern long long GeometryBytes;
extern long long TexturePixelBytes;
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
