#ifndef __GTA_CORALSHADOW_H__
#define __GTA_CORALSHADOW_H__

// Coral sun shadow maps: one depth raster of a wide area around the camera,
// rendered from the sun the engine already reports, plus a second, smaller one
// over the casters that move, and the matrix and uniforms a lit Coral shader
// needs to sample both.
//
// The rasters hold light-space depth, not colour. RenderWare has no depth
// raster a shader can read on both backends, so the depth pass writes depth
// into the red and green channels of an 8888 camera texture: 65536 steps over
// depthRange.y metres. coralShadow.inc decodes that, applies the slope-scaled
// bias and does the rotated 12-tap ring; CoralShadow::SelfTest checks the same
// maths without a device.
//
// The far map holds the world that stands still and is only rebuilt when the
// light or the camera's texel changes; the near map holds vehicles over 40 m and
// would be cleared and drawn every frame, because what it holds moves. A receiver
// takes the darker of the two answers.
//
// The near map is built, wired and correct - its own matrix measures against its
// own raster at half a metre, and with it on a car's shadow is under the car -
// but it is OFF by default: the pass costs about a millisecond of caster gather
// per frame, and whether that is worth it is a setting, not a bug. See the state
// declaration in CoralShadow.cpp.
//
// While the switch is off nothing is allocated, nothing is drawn and no render
// state is read or written, so a build that never turns it on behaves exactly
// like one without this pair of files.

namespace CoralShadow {

// What BindForShading() publishes, and the layout coralShadow.inc reads.
//
// Rows 0..2 of worldToShadow map a world position to the shadow texture
// coordinate and to the linear depth in [0,1], already in the raster's own
// orientation, so the shader needs no flip of its own. A shader takes the dot
// product of each row with (x, y, z, 1): with no matrix type involved, no
// column-major upload can transpose it by accident.
struct Constants {
  float worldToShadow[16];
  // xyz: the direction the sun travels, w: the shadow strength for this hour
  float lightDirection[4];
  // rgb: the directional light colour for this frame, so a shader can leave a
  // shadow out when the sun itself is dark
  float sunColour[4];
  // x, y: 1 / resolution; z: resolution; w: 1 when the map below is this
  // frame's, 0 when the pass did not run (no sun, or switched off), so a shader
  // whose texture is still bound from an older frame can tell.
  float texelSize[4];
  // x: the depth that reads 0 (the light camera's eye, so 0), y: how many
  // metres of light-axis depth a stored depth of 1 covers, z: the width of the
  // map in metres, which the shader needs for its normal offset
  float depthRange[4];
  float bias[4]; // x: constant metres, y: slope-scaled metres

  // The near map's copies of the same five records. It has its own rows because
  // it covers a different box, and its own bias because a texel of it is
  // smaller. The direction and the sun's colour are shared.
  float nearWorldToShadow[16];
  float nearTexelSize[4];
  float nearDepthRange[4];
  float nearBias[4];
};

// Reads [Coral] Shadow, ShadowResolution and ShadowDistance once. Everything
// below also works when this was never called: the settings are read on first
// use, so a caller that only ever flips the switch needs nothing else.
void Init(void);
void Shutdown(void);

void SetEnabled(bool on);
bool Enabled(void);

// Once a frame, before the scene: picks up this frame's sun and forgets the
// previous frame's map.
void BeginFrame(void);

// The depth pass. `cam` is the camera the frame is drawn for; the map is
// centred on it. Call it from inside that camera's update, after the engine has
// built its render lists and before the lit passes - in this tree, at the top
// of CGame::RenderScene / RenderScene_new, in front of the CRenderer::Render*
// calls. It ends the scene camera for the length of the pass and begins it
// again, which is what the engine already does for its environment map. When
// disabled this returns without touching anything.
// Pass nil to use the frame's scene camera.
void RenderDepth(RwCamera *cam = nil);

// Publishes the matrix, the uniforms and the texture of the frame's map for the
// lit passes that follow RenderDepth(). A pipeline binds DepthTexture() to its
// own sampler slot and copies ShaderConstants() into its constant buffer; it
// calls this whenever it starts a lit pass, not once per material.
void BindForShading(void);

// Called when a lit pass is done with the map; nothing to do today because the
// pass saves and restores its own state, but the pipeline calls it so the
// contract can grow without touching every call site.
void ReleaseAfterShading(void);

// The struct above, valid between BindForShading() and the next BeginFrame().
void *ShaderConstants(void);

// The map as a texture, for a pipeline that binds its own sampler. The far map
// first; NearDepthTexture() is the one that holds the moving casters.
RwTexture *DepthTexture(void);
RwTexture *NearDepthTexture(void);

// The map as an image file, 16-bit greyscale PGM, so the depth pass can be
// looked at instead of only measured: is there geometry in it, is it a
// silhouette, which way up is it, and what is the caster that covers a whole
// street. Writes the far map unless `near` asks for the other one. False when
// there is no map for this frame or the file cannot be written.
bool WriteMapImage(const char *path, bool near);

// Four texels of the map's depth attachment, read back from the GPU after this
// frame: the resource the shader samples, not the colour image the probes read.
// A backend that cannot read it logs that instead.
void RequestDepthReadback(void);

// The whole depth attachment as a 16-bit PGM, the image the shader samples. The
// probes read the colour copy, and "the map says lit but the frame is dark" is a
// question about which of the two is the map; this is the other one as a picture.
bool RequestDepthImage(const char *path);

// True when this frame's map was rendered and can be sampled.
bool Ready(void);

// On/off at runtime, for the test bridge: one run can then capture the same
// frame with the sun map off and on, which is the only A/B that compares the
// same world.
void SetEnabled(bool on);
void SetProbe(bool on);

// The [Debug] ShadowSkip list, at runtime: two shots in one launch are the only
// way to compare an exclusion, because the scene differs between launches.
void SetSkipList(const char *list);

// The near map's own switch: on when a session is measuring it, off by default
// because it is not delivering a car's shadow yet (see the state declaration for
// the measured reason). Turning it on is the frame's own A/B.
void SetNearEnabled(bool on);
// One model left out of the shadow map by name, for naming a culprit without a
// rebuild. Empty string clears it. False clears the cached map with it.
void SetSkipName(const char *name);
int32 SkippedCount(void);
bool NearEnabled(void);

// True when [Debug] ShadowProbe is on: cheap diagnostics elsewhere ask before
// they log.
bool ProbeEnabled(void);

// One vehicle the engine asked for a blob shadow, from
// CShadows::StoreShadowForVehicle. Counted, never logged: a line per vehicle
// per frame is a frame spent in fprintf, and the answer - how many were asked
// for, how many were stored, which are nearest - is one line a second. A no-op
// unless ProbeEnabled().
void NoteVehicleShadowStore(int32 modelIndex, float dist, int32 strength,
                            bool stored);

// How many models the name-and-flatness test has hidden, and how many only
// looked like a shadow. The shipped map is 76 and 0; anything else is a mod.
int32 HiddenQuadModels(void);
int32 RejectedShadowModels(void);

// Classifies every model info once, so the counts are the whole map and not
// just what one camera happened to draw. Called by the audit line's first tick.
void ClassifyAll(void);

// The "Coral" page of the debug menu: the switch, and the two numbers that
// decide the size of the map. Called from re3.cpp with the other pages.
void AddDebugMenu(void);

// Writes [Coral] Shadow / ShadowDistance / ShadowResolution back to the
// settings file. This module reads those three straight from the file, so
// without this the save drops them and the next run comes up with the defaults.
// [Debug] ShadowProbe is not written: it is the run's own debug switch, set by
// hand in the file, and a save that echoed the runtime value back would
// overwrite the next run's setting with this one's.
void SaveSettings(void);

/*
 * True when this model exists in the map data only to be a fake shadow: a flat
 * dark quad laid under a tree or a wall, named "<something>shad<digit>". The
 * shipped map has 76 of them and they are ordinary map objects, so the world
 * renderer is what draws them; CRenderer::RenderOneBuilding and
 * RenderOneNonRoad ask here and skip the model while the sun map is on. The
 * answer is cached per model index.
 */
bool HidesModel(int32 modelIndex);

// The same test with the model's atomic, so the geometry can be measured.
// Renderer.cpp passes the atomic it is about to draw.
bool HidesAtomic(RpAtomic *atomic, int32 modelIndex);

void QuadModelCounts(int32 *hidden, int32 *pending, int32 *rejected);

// The caster set of the last pass: batches and vertices. Two shots whose caster
// signature differs were drawn from different scenes, and a delta between them is
// a delta of two worlds - the same reason the shadow map needed a settle.
void CasterStats(int32 *batches, int32 *vertices);

/*
 * The identity of the caster set the cached far map was built from: how many
 * atomics cast into it and a checksum of their model names.
 *
 * The count alone cannot tell a rebuild that added a caster from one that did
 * not, and a shadow that grows on a static scene is exactly that: the streamer
 * handing the gather more of the world while the camera stands still. Two shots
 * of one pose may compare this pair, and they must match.
 */
void CasterSignature(int32 *count, uint32 *sum);

// Projects a world point through the light matrix and back, and checks the
// shadow factor over a flat surface with the sun overhead and under a blocker
// box it builds itself. Runs no render pass and needs no device: [Debug]
// ShadowTest = 1 runs it at startup and logs the verdict, and the "Coral" page
// has a row that runs it on demand. This is what verifies the maths before a
// shader samples it.
bool SelfTest(void);

/*
 * The factor a receiver at pos with normal `normal` gets from this frame's
 * maps, decoded and compared exactly as the shader does: the same step along the
 * normal, the same bias and the same rotated 12-tap ring, on both maps, with the
 * darker answer kept. For the test bridge, so a shadowed spot can be found by
 * arithmetic instead of by guessing coordinates. Answers false when no map was
 * rendered for the frame; stored and own are metres along the light axis of the
 * far map, for the message.
 */
bool FactorAt(const CVector &pos, const CVector &normal, float *factor,
              float *stored, float *own);

/*
 * Factors along a straight line, sampled exactly as FactorAt samples one point,
 * with both maps read once. For the test bridge's edge profile: where a shadow's
 * edge is, how wide its transition is and whether open ground stays lit are all
 * numbers along a line, not something a screenshot can be asked.
 */
bool LineFactors(const CVector &from, const CVector &to, int32 count,
                 float *out);

/*
 * Factors on many points at once, sampled exactly as FactorAt samples one, with
 * the two rasters read once: a grid of ground is hundreds of points, and a lock
 * per point would copy the whole surface hundreds of times. This is what the
 * test bridge's shadow grid asks, so a field of shadow can be read as one
 * picture instead of a crawl of single samples.
 */
bool FactorsAt(const CVector *points, int32 count, float *out);

/*
 * The near map's own answer at a point, and the depth it stored there in metres:
 * the two halves of FactorAt, separable, so "the car's shadow is missing" can be
 * told apart from "the far map's answer is hiding it".
 */
bool NearFactorAt(const CVector &pos, const CVector &normal, float *factor,
                  float *stored);

/*
 * The two-map cross, as four numbers: for one world point, the texture
 * coordinate and depth each map's matrix gives it, and the depth stored in each
 * image at both of those coordinates. Two matrices and two images, read against
 * each other - the only shape that distinguishes "each map's matrix and its own
 * image describe one box" from "a near matrix was crossed with a far texture".
 * The mirrors of the far coordinate are printed beside the published one, and so
 * is the point's distance to the far box's edge, because a point outside the box
 * clamps to an edge texel and an edge reads as a constant, not as a shadow.
 *
 * On a backend whose shaded pass samples the depth attachment rather than the
 * packed colour, the same coordinates are also sent to the device for a readback
 * of the image the shader actually samples: the probe lines that follow say what
 * that image holds at them.
 */
bool CrossAt(const CVector &pos, const CVector &normal);

} // namespace CoralShadow

#endif // __GTA_CORALSHADOW_H__
