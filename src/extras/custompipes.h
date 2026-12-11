#ifndef __GTA_CUSTOMPIPES_H__
#define __GTA_CUSTOMPIPES_H__

#ifdef LIBRW
#ifdef EXTENDED_PIPELINES

namespace CustomPipes {

extern rw::TexDictionary *neoTxd;

struct CustomMatExt {
  // The gloss map: a reflection the material carries instead of computing one.
  // Resolved either from the material table's `gloss` key or, when the table
  // does not name one, from coral.txd's "<name>_gloss".
  rw::Texture *glossTex;
  bool haveGloss;
  // The normal map and how far it bends the shading. `normalTex` is borrowed
  // from the material table's texture cache and dies with the generation it was
  // resolved in; `haveNormal` says the lookup happened, not that it found
  // something.
  rw::Texture *normalTex;
  float normalStrength;
  bool haveNormal;
  // Repeats per albedo tile, from the table's `tiling` / `uvScale`. With
  // `worldProjection` they are repeats per metre instead, over the surface's
  // dominant plane, and the mesh's uv is not used for the map at all.
  float uvScale[2];
  bool worldProjection;
  // Emission: a surface that is its own light. The values are the material
  // table's, copied here so a draw costs no lookup.
  bool emissive;
  float emissiveColor[3]; // linear
  float emissiveStrength; // multiplier before exposure
  // The table generation everything above was resolved against. A material
  // whose generation is not the current one re-resolves on its next draw, which
  // is what makes a reload reach a material without walking the world.
  rw::uint32 generation;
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

// The pipeline selector: MatFX, Neo or Coral, one of them and never two. The
// variable lives here because this is where the family of pipelines started;
// Coral reads it too, and every Attach* function below dispatches on it.
enum { VEHICLEPIPE_MATFX, VEHICLEPIPE_NEO, VEHICLEPIPE_CORAL };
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
// Depth: a far-field chunk stands where the real world also stands, and both are
// drawn. The chunk is pushed a little further away, so wherever the real surface
// exists it wins the depth test and wherever it does not the chunk is what fills
// the frame. That is what a depth push is for here: not to hide a stand-in, but
// to lose every contest with real geometry by the smallest possible margin.
enum {
  WORLD_TILE_SOLID = 0, // depth write, alpha test off
  WORLD_TILE_CUTOUT,    // depth write, alpha tested
  WORLD_TILE_BLEND,     // no depth write, src alpha / inv src alpha
  WORLD_TILE_ADD,       // no depth write, additive
  WORLD_TILE_COVER,     // solid, and pushed much further: a stage-0 box slab
  WORLD_TILE_FLAT,      // solid, pushed: a stand-in coplanar with the ground
  WORLD_TILE_LOD,       // solid, pushed: one baked chunk of the far field
};
// Draws one installed far-field part. `classes` is a bit per material class of
// the old chain; a baked chunk carries one material, so the caller passes all
// bits set.
void DrawTileAtomic(RpAtomic *atomic, int mode, int classes);

// DIAGNOSTIC (temporary): the floor parts of a tile drawn flat pink with the
// depth test off, so their screen footprint can be compared with a hole.
#define WORLD_TILE_FLOOR 99

} // namespace WorldRender

#endif

#endif // __GTA_CUSTOMPIPES_H__
