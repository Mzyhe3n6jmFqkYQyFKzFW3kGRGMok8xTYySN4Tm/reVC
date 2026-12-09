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
// The stand-ins are not one atomic per model: every level is merged per block
// of the map, so the far scenery costs a handful of draw calls per visible
// block instead of one per building. Nothing in the draw path looks at a model
// or at every placed building; the blocks are indexed once, when the level
// loads.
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

// Takes the placed map apart into blocks and builds the coarsest level, so the
// whole map is covered from the first frame. Called once the world and the
// player are ready.
void SeedAtLevelLoad(void);
// Builds the blocks the last frame asked for. Called from the game tick, never
// while drawing.
void Update(void);
// Draws the stand-ins of the levels that are visible right now. Called from the
// scene render, after the world bodies.
void Render(void);
// What the last drawn frame cost: batches drawn and milliseconds spent
// submitting them, for the renderer's frame profile.
extern float LastFrameMs;
extern int LastFrameDraws;
// Drops every stand-in, so the next request builds them again (a changed
// detail, or a map reload).
void Invalidate(void);
void Shutdown(void);
} // namespace LodGen

#endif // __LODGEN_H__
