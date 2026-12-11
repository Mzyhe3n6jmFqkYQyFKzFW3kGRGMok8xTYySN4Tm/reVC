#ifndef __GTA_NEOPIPES_H__
#define __GTA_NEOPIPES_H__

// The Neo pipeline: the renderer that was here before Coral, with its own
// shaders, its own tweak tables (neo/*.dat) and its own look. One instance of
// everything, in this namespace, and nothing shared with Coral but the material
// plugin and the selector in pipes.h, which this header includes.
#include "pipes.h"

#ifdef LIBRW
#ifdef EXTENDED_PIPELINES

namespace NeoPipes {

// neo/neo.txd: the gloss maps and the car reflection mask.
extern rw::TexDictionary *neoTxd;

struct Color {
  float r, g, b, a;
  Color(void) {}
  Color(float r, float g, float b, float a) : r(r), g(g), b(b), a(a) {}
};

class InterpolatedValue {
public:
  virtual void Read(const char *s, int line, int field) = 0;
};

class InterpolatedFloat : public InterpolatedValue {
public:
  float data[24][NUMWEATHERS];
  float curInterpolator;
  float curVal;

  InterpolatedFloat(float init);
  void Read(const char *s, int line, int field);
  float Get(void);
};

class InterpolatedColor : public InterpolatedValue {
public:
  Color data[24][NUMWEATHERS];
  float curInterpolator;
  Color curVal;

  InterpolatedColor(const Color &init);
  void Read(const char *s, int line, int field);
  Color Get(void);
};

class InterpolatedLight : public InterpolatedColor {
public:
  InterpolatedLight(const Color &init) : InterpolatedColor(init) {}
  void Read(const char *s, int line, int field);
};

// fp is a cursor into the caller's buffer: it is walked forward and the
// position after the parsed table is returned
char *ReadTweakValueTable(char *fp, InterpolatedValue &interp);

// The environment map: the scene rendered from the player into a small texture,
// which the vehicle shader samples as the reflection.
extern bool bRenderingEnvMap;
extern int32 EnvMapSize;
extern rw::Camera *EnvMapCam;
extern rw::Texture *EnvMapTex;
extern rw::Texture *EnvMaskTex;
void EnvMapRender(void);

extern float VehicleShininess;
extern float VehicleSpecularity;
extern InterpolatedFloat Fresnel;
extern InterpolatedFloat Power;
extern InterpolatedLight DiffColor;
extern InterpolatedLight SpecColor;
extern rw::ObjPipeline *vehiclePipe;
void CreateVehiclePipe(void);
void DestroyVehiclePipe(void);
void AttachVehiclePipe(rw::Atomic *atomic);
void AttachVehiclePipe(rw::Clump *clump);

extern bool LightmapEnable;
extern float LightmapMult;
extern InterpolatedFloat WorldLightmapBlend;
extern rw::ObjPipeline *worldPipe;
void CreateWorldPipe(void);
void DestroyWorldPipe(void);
void AttachWorldPipe(rw::Atomic *atomic);
void AttachWorldPipe(rw::Clump *clump);

extern bool GlossEnable;
extern float GlossMult;
extern rw::ObjPipeline *glossPipe;
void CreateGlossPipe(void);
void DestroyGlossPipe(void);
void AttachGlossPipe(rw::Atomic *atomic);
void AttachGlossPipe(rw::Clump *clump);
rw::Texture *GetGlossTex(rw::Material *mat);

extern bool RimlightEnable;
extern float RimlightMult;
extern InterpolatedColor RampStart;
extern InterpolatedColor RampEnd;
extern InterpolatedFloat Offset;
extern InterpolatedFloat Scale;
extern InterpolatedFloat Scaling;
extern rw::ObjPipeline *rimPipe;
extern rw::ObjPipeline *rimSkinPipe;
void CreateRimLightPipes(void);
void DestroyRimLightPipes(void);
void AttachRimPipe(rw::Atomic *atomic);
void AttachRimPipe(rw::Clump *clump);

// The GL backend's uniform locations, registered once before a level loads.
void CustomPipeRegisterGL(void);

// Loads neoTxd, the env map and the four pipelines; the shared CustomPipeInit
// calls this. Destroyed in the same order by the matching shutdown.
void CustomPipeInit(void);
void CustomPipeShutdown(void);

} // namespace NeoPipes

#endif
#endif

#endif // __GTA_NEOPIPES_H__
