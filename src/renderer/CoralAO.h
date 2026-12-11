#ifndef __GTA_CORALAO_H__
#define __GTA_CORALAO_H__

#include <stdint.h>

// Coral's ambient occlusion and contact darkening.
//
// The frame has no depth cue where two surfaces meet: a car sits on the road
// and the road under it is as bright as the road beside it, a wall meets a
// pavement in a line the eye cannot place. This module puts that cue back, from
// a depth buffer the engine can afford.
//
// The engine reads no depth texture on either backend, so the depth buffer is
// made rather than borrowed: the visible entities are drawn once more, at half
// resolution, into an A8R8G8B8 target whose red and green channels carry the
// camera distance as a 16 bit value. That prepass is depth only, and normals
// are rebuilt from the derivatives of the reconstructed view position in the
// AO pass, so the world's prelit, normal-less geometry needs no second
// declaration and no second vertex shader. Half resolution is enough because
// the hemisphere is a metre or two wide; the AO target is then blurred with a
// depth weight and upsampled by the composite.
//
// That one depth buffer answers two questions, because they are the same
// question at two sizes:
//
//   contact   a hemisphere AORadius wide (a metre or two), multiplied onto the
//             whole frame by the composite: the dark line under a wheel;
//   sky       the same hemisphere at AOSkyRadius (ten metres), multiplied onto
//             the ambient term by the lighting: what a wall under an awning
//             loses and the same wall in the open keeps.
//
// The passes, in frame order:
//
//     BeginDepthPass();                    // before CoralHDR::BeginScene
//     EndDepthPass();                      //   ... this pair draws the
//                                          //   prepass and resolves the AO
//                                          //   buffer, and must be adjacent
//     ... world, effects ...
//     CoralAO::Resolve();                  // after the scene, before the HUD
//     ... font, sprites, HUD ...
//
// Resolve is a single fullscreen multiply, so the HUD and the text drawn after
// it are untouched. With [Coral] AO = 0 nothing is allocated, no pass runs and
// the frame is exactly the frame the game always drew.
//
// The pair has to run before CoralHDR::BeginScene binds the scene target: the
// prepass gives the device back the render target the frame was using, which is
// the camera's own raster at that point. Calling it later is not fatal with HDR
// off, but with HDR on it would hand the world pass the backbuffer instead of
// the floating point target.
//
// The GL3 build compiles the module to the switches: Init logs one line and
// nothing else exists. The D3D9 backend is the one this is written for.

namespace CoralAO {

// [Coral] in revc.toml. The debug menu binds these, so a change there is live
// for the session; the file is what the next start reads.
extern int8_t AO;         // 0: nothing allocated, nothing drawn
extern float AOStrength;  // how much of the occlusion reaches the frame
extern float AORadius;    // metres of hemisphere, the size of the contact
extern float AODistance;  // metres of world the prepass covers
extern float AOSkyRadius; // metres of hemisphere, the size of the sky term
extern float AOSkyStrength; // how much of the sky term the lighting uses
extern int32_t AOSamples; // hemisphere taps per pixel
extern int8_t AODebug;    // show the raw AO buffer instead of the frame

// The constants the passes bind, in the layout coralao_PS.hlsl reads. Exposed
// because Resolve is what binds them and a caller that wants to fold the
// multiplier into its own composite can read the same numbers.
struct Constants {
  // AO: xy = tan(half field of view), z = the prepass range in metres
  // Composite: x = strength, y = 1 for the raw buffer
  float projection[4];
  // AO: x = radius, y = bias, z = samples, w = noise tiles
  // Blur: y = 1 / metres a tap may differ and still average
  float params[4];
  // xy = one texel of the half resolution buffer, zw = its size
  float texel[4];
  // The hemisphere kernel, tangent space, radius included
  float kernel[32][4];
};

// Reads [Coral] once. Safe to call before the device exists: no resource is
// created until the first frame with AO = 1.
void Init(void);
void Shutdown(void);

// The frame size changed: the targets are rebuilt on the next pass.
void Resize(int width, int height);

// Runtime switch, the same one the menu and the file write. Off frees the
// targets, not just the draws.
void SetEnabled(bool on);
bool Enabled(void);

// The prepass and the AO buffer. Call the pair back to back, once a frame,
// before CoralHDR::BeginScene. Both must be called even when AO is off; each
// returns immediately in that case.
void BeginDepthPass(void);
void EndDepthPass(void);

// The composite, after the scene and before the HUD. It multiplies the target
// that is bound, so it must run before the HDR resolve if that is on. No-op
// when AO is off or the frame had no prepass.
void Resolve(void);

// The numbers the passes bind, valid after EndDepthPass.
const Constants *ShaderConstants(void);

// True when this frame's AO buffer was built and can be sampled.
bool Ready(void);

// The test hook: the numbers in this frame's buffers, logged. See ProbeBuffers
// in the source for why a picture is not enough.
void ProbeBuffers(void);
// Log the depth buffer stage by stage through the prepass, which is the only way
// to tell "the clear does not reach it" from "the draws do not".
void DiagnosePass(bool on);

// The sky visibility the lighting multiplies its ambient term by: an occlusion
// factor per half resolution pixel, 1 for open sky, lower under anything wide.
// Nil when this frame has none - the lighting then leaves the ambient alone -
// and OcclusionStrength() is 0 for the same reason, so a caller can fold the
// answer into a shader constant without asking twice.
RwRaster *SkyOcclusion(void);
float OcclusionStrength(void);

// The "Coral|AO" rows of the debug menu. Called from re3.cpp with the other
// pages; a caller that never calls it loses only the rows.
void AddDebugMenu(void);

// [Coral] AO, AOStrength, AORadius, AODistance, AOSkyRadius, AOSkyStrength,
// AOSamples, AODebug.
void LoadSettings(void);
void SaveSettings(void);

} // namespace CoralAO

#endif // __GTA_CORALAO_H__
