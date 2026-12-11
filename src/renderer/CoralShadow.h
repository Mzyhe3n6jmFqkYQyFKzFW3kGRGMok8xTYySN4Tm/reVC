#ifndef __GTA_CORALSHADOW_H__
#define __GTA_CORALSHADOW_H__

// Coral sun shadow map: one depth raster of a square area around the camera,
// rendered from the sun the engine already reports, plus the matrix and
// uniforms a lit Coral shader needs to sample it.
//
// The raster holds light-space depth, not colour. RenderWare has no depth
// raster a shader can read on both backends, so the depth pass writes depth
// into the red and green channels of an 8888 camera texture: 65536 steps over
// depthRange.y metres. coralShadow.inc decodes that, applies the slope-scaled
// bias and does the rotated 12-tap ring; CoralShadow::SelfTest checks the same
// maths without a device.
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
  // metres of light-axis depth a stored depth of 1 covers
  float depthRange[4];
  float bias[4]; // x: constant metres, y: slope-scaled metres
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

// The map as a texture, for a pipeline that binds its own sampler.
RwTexture *DepthTexture(void);

// True when this frame's map was rendered and can be sampled.
bool Ready(void);

// On/off at runtime, for the test bridge: one run can then capture the same
// frame with the sun map off and on, which is the only A/B that compares the
// same world.
void SetEnabled(bool on);
void SetProbe(bool on);

// True when [Debug] ShadowProbe is on: cheap diagnostics elsewhere ask before
// they log.
bool ProbeEnabled(void);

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

// Writes [Coral] Shadow / ShadowDistance / ShadowResolution and [Debug]
// ShadowProbe back to the settings file. This module reads those keys straight
// from the file, so without this the save drops them and the next run comes up
// with the defaults.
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

// Projects a world point through the light matrix and back, and checks the
// shadow factor over a flat surface with the sun overhead and under a blocker
// box it builds itself. Runs no render pass and needs no device: [Debug]
// ShadowTest = 1 runs it at startup and logs the verdict, and the "Coral" page
// has a row that runs it on demand. This is what verifies the maths before a
// shader samples it.
bool SelfTest(void);

/*
 * The factor a receiver at pos with normal `normal` gets from this frame's
 * map, decoded and compared exactly as the shader does: the same step along the
 * normal, the same bias and the same rotated 12-tap ring. For the test bridge, so
 * a shadowed spot can be found by arithmetic instead of by guessing coordinates.
 * Answers false when no map was rendered for the frame; stored and own are metres
 * along the light axis, for the message.
 */
bool FactorAt(const CVector &pos, const CVector &normal, float *factor,
              float *stored, float *own);

} // namespace CoralShadow

#endif // __GTA_CORALSHADOW_H__
