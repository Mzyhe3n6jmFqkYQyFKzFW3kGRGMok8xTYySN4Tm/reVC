#ifndef __GTA_CORALHDR_H__
#define __GTA_CORALHDR_H__

#include <stdint.h>

// The camera is a typedef of rw::Camera in rwcore.h. Only the name is needed
// here, and the tone curve test that builds this header without the engine has
// no rwcore.h, so it is declared for that case alone.
#ifndef RWCORE_H
struct RwCamera;
#endif

// Coral's HDR half: the scene is drawn into a floating point target and that
// target is resolved onto the backbuffer with an exposure, a tone curve and an
// optional bloom, as soon as the world is finished and *before* the display
// space 2D - so the radar, the fonts, the frontend and the fade are drawn onto
// the backbuffer and never through the curve.
//
// Everything is off until [Coral] Hdr is on: with Hdr = 0 there is no target,
// no shader and no pass, and the frame is the frame the game always drew.
//
// Where the two calls go in a frame:
//
//     DoRWStuffStartOfFrame_Horizon(...)     // clear + RsCameraBeginUpdate
//     CoralHDR::BeginScene(Scene.camera);    // the game's clear has already
//     ... world, effects, blur ...           // gone to the backbuffer, so the
//     CoralHDR::EndScene();                  // target starts black and the
//     ... HUD, radar, menus, fade ...        // sky/background paints it
//     DoRWStuffEndOfFrame();
//
// BeginScene must come after the camera update (that is what binds the
// backbuffer) and EndScene before RwCameraEndUpdate, or the resolve lands after
// the frame was presented.
//
// Both calls are made every frame and the module decides: with Hdr = 0 they
// return before touching a device, which is what keeps the frame identical and
// what frees the target when Hdr is turned off mid-session. Enabled() is there
// for a caller that would rather ask first; it does not gate EndScene.
namespace CoralHDR {

// The tone curves the resolve can apply. ToneMap names one of these.
enum { TONEMAP_NONE = 0, TONEMAP_ACES, TONEMAP_REINHARD };

// [Coral] in revc.toml. The debug menu binds to these, so a change there is
// live for the session; the file is what the next start reads. Hdr is the only
// one that changes the frame on its own, the rest only shape the resolve.
extern int8_t Hdr;        // 0: leave the frame exactly as it is
extern int8_t Adapt;      // eye adaptation, a few frames behind the scene
extern int32_t ToneMap;   // TONEMAP_*, overbright input needs one to come back
extern float Exposure;    // manual exposure, and the bias when Adapt is on
extern float Bloom;       // strength, 0 turns the bloom passes off

// Reads [Coral] and, if the frame is wanted, builds the target for this size.
// Returns whether the resolve is running.
bool Init(int w, int h);
void Shutdown();

// The frame size changed: the target is rebuilt on the next BeginScene.
void Resize(int w, int h);

// Runtime switch, the same one the menu and Init write.
void SetEnabled(bool on);
bool Enabled();

void BeginScene(RwCamera *cam);
void EndScene();

/*
 * Put the scene's target back.
 *
 * A pass that re-enters the camera - the sun shadow map's does, because it draws
 * from a light camera and then begins the scene camera again - leaves the camera's
 * own raster bound, which is the backbuffer, not the HDR target. Anything drawn
 * after that goes to the backbuffer and the resolve then blits an empty target
 * over the frame, which is a black picture with the HUD wiped out of it. Calling
 * this after such a pass re-asserts the target; it is a no-op when HDR is off.
 */
void RebindScene(void);

/*
 * The probe: once a second, the peak of the resolve's own source and the value at
 * one chosen pixel, logged with the exposure, the tone map and the bloom amount.
 * A picture cannot answer "is anything in this frame above 1.0", and that is the
 * question the tone curve and the bloom both turn on. Off by default; the test
 * bridge turns it on.
 */
void SetProbe(bool on);
bool ProbeOn(void);
void SetProbePixel(int32 x, int32 y);

// The curve the resolve shader applies to one channel, in the same expression,
// so the maths can be checked without a device.
namespace ToneCurve {
// ACES filmic: Narkowicz's approximation of the ACES RRT+ODT.
inline float Aces(float x) {
  if (x <= 0.0f)
    return 0.0f;
  float v = (x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f);
  return v < 1.0f ? v : 1.0f;
}

// Extended Reinhard, white is where the output reaches one.
inline float Reinhard(float x, float white) {
  if (x <= 0.0f)
    return 0.0f;
  float v = (x * (1.0f + x / (white * white))) / (1.0f + x);
  return v < 1.0f ? v : 1.0f;
}

// The resolve divides each curve by its value at the *white point*, not at one:
// white is the light that should read as white, and the frame is scene referred,
// so the sun at noon sits well above a white surface. The HUD and the text are
// drawn after the resolve, so nothing here is pinned to 255 any more.
inline float AcesWhite(float white) { return Aces(white); }
inline float ReinhardWhite(float white) { return Reinhard(white, white); }
} // namespace ToneCurve

} // namespace CoralHDR

#endif // __GTA_CORALHDR_H__
