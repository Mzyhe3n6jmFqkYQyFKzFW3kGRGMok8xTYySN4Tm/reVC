#ifndef __GTA_CLOUDS_H__
#define __GTA_CLOUDS_H__

// Testing aid, off by default: everything below the horizon where no geometry
// was drawn is filled with a startling magenta instead of the usual
// ambient-tinted ground tone. An empty region then reads as an empty region at
// a glance instead of looking like a pale, coarse LOD. [Debug] VoidColour, or
// "void on" through the test bridge.
extern bool gbShowVoidColour;

class CClouds {
public:
  static float CloudRotation;
  static uint32 IndividualRotation;

  static float ms_cameraRoll;
  static float ms_horizonZ;
  static float ms_HorizonTilt;
  static CRGBA ms_colourTop;
  static CRGBA ms_colourBottom;
  static CRGBA ms_colourBkGrd;

  static void Init(void);
  static void Shutdown(void);
  static void Update(void);
  static void Render(void);
  static void RenderBackground(int16 topred, int16 topgreen, int16 topblue,
                               int16 botred, int16 botgreen, int16 botblue,
                               int16 alpha);
  static void RenderHorizon(void);
};

#endif // __GTA_CLOUDS_H__
