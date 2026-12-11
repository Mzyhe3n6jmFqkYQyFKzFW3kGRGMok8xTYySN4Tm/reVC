#ifndef __GTA_CUSTOMPIPES_H__
#define __GTA_CUSTOMPIPES_H__

#ifdef LIBRW
#ifdef EXTENDED_PIPELINES

namespace CustomPipes {

extern rw::TexDictionary *neoTxd;

struct CustomMatExt {
  rw::Texture *glossTex;
  bool haveGloss;
};
extern rw::int32 CustomMatOffset;
inline CustomMatExt *GetCustomMatExt(rw::Material *mat) {
  return PLUGINOFFSET(CustomMatExt, mat, CustomMatOffset);
}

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

void CustomPipeRegister(void);
void CustomPipeRegisterGL(void);
void CustomPipeInit(void);
void CustomPipeShutdown(void);
void SetTxdFindCallback(void);

extern bool bRenderingEnvMap;
extern int32 EnvMapSize;
extern rw::Camera *EnvMapCam;
extern rw::Texture *EnvMapTex;
extern rw::Texture *EnvMaskTex;
void EnvMapRender(void);

enum { VEHICLEPIPE_MATFX, VEHICLEPIPE_NEO };
extern int32 VehiclePipeSwitch;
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

} // namespace CustomPipes

#endif

namespace WorldRender {
extern int numBlendInsts[3];
void AtomicFirstPass(RpAtomic *atomic, int pass);
void AtomicFullyTransparent(RpAtomic *atomic, int pass, int fadeAlpha);
void RenderBlendPass(int pass);

// A world-space atomic drawn with the building path: the frame's ambient when
// the geometry has Geometry::LIGHT, black otherwise, no directional light, and
// the prelit vertex colour - the same maths AtomicFirstPass uses, which is why
// a generated tile and the building it stands for shade alike at noon and at
// midnight.
//
// Depth: a stand-in is built a little smaller than the model it stands for (see
// [Lod] Inset), which is what keeps it behind the real surface, so the ordinary
// tile is drawn with no depth push at all. The two that still get one are the
// surfaces that are coplanar with something real whatever the shrink - a road
// or a ground plane - and the crude stage-0 box, which is an axis-aligned slab
// around a building and cuts through its roof by construction.
enum {
  WORLD_TILE_SOLID = 0, // depth write, alpha test off
  WORLD_TILE_CUTOUT,    // depth write, alpha tested
  WORLD_TILE_BLEND,     // no depth write, src alpha / inv src alpha
  WORLD_TILE_ADD,       // no depth write, additive
  WORLD_TILE_COVER,     // solid, and pushed much further: a stage-0 box slab
  WORLD_TILE_FLAT,      // solid, pushed: a stand-in coplanar with the ground
};
// Draws one installed tile part. `classes` is a bit per material class
// (LOD_CLASS_BUILDINGS/LOD_CLASS_FLOOR/LOD_CLASS_SEA): a class that is not
// asked for is skipped, which is what the debug menu's layer switches do.
void DrawTileAtomic(RpAtomic *atomic, int mode, int classes);

// DIAGNOSTIC (temporary): the floor parts of a tile drawn flat pink with the
// depth test off, so their screen footprint can be compared with a hole.
#define WORLD_TILE_FLOOR 99

} // namespace WorldRender

#endif

#endif // __GTA_CUSTOMPIPES_H__
