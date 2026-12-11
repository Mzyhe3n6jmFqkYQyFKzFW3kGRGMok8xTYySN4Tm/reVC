#ifndef __GTA_PIPES_H__
#define __GTA_PIPES_H__

#ifdef LIBRW
#ifdef EXTENDED_PIPELINES

// The pipeline family: MatFX (the game's own), Neo (neopipes.h) and Coral
// (coral.h). What lives here is what all of them share and nothing that belongs
// to one of them:
//
//  - the per-material plugin the material table and every pipeline read,
//  - the selector that says which pipeline is selected,
//  - the Attach* entry points the model and world code call, which dispatch on
//    the selector, and
//  - the start-up and shut-down order, which is a fan-out into whichever
//    pipeline needs a turn.
namespace CustomPipes {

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
  /*
   * The standard set's four scalar maps as one RGBA texture - R occlusion, G
   * roughness, B metalness, A height - and which of those channels the table
   * actually named. A channel the table did not name keeps the scalar above, so
   * a material with one map behaves the way it did before the map existed.
   * `mapTex` is borrowed from CoralMaterials' cache like `normalTex` is.
   */
  rw::Texture *mapTex;
  bool hasMapAO;
  bool hasMapRough;
  bool hasMapMetal;
  // The map's own material occlusion dial, already folded with Coral::MaterialAO
  // so the backend uploads one number: 0 forces the channel away, 1 as authored.
  float mapAOStrength;
  // The emissive map: its own texture, because it is a colour and not one of the
  // four scalar channels above. Nil when the table names none.
  rw::Texture *emissiveTex;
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

void CustomPipeRegister(void);
void CustomPipeInit(void);
void CustomPipeShutdown(void);
void SetTxdFindCallback(void);

// The pipeline selector: MatFX, Neo or Coral, one of them and never two. The
// variable lives here because this is where the family of pipelines started;
// Neo and Coral read it too, and every Attach* function below dispatches on it.
enum { VEHICLEPIPE_MATFX, VEHICLEPIPE_NEO, VEHICLEPIPE_CORAL };
extern int32 VehiclePipeSwitch;

// The model and world code call these and gets whichever pipeline is selected.
// Each one hands the atomic to Coral or to Neo, or leaves it alone under MatFX.
void AttachVehiclePipe(rw::Atomic *atomic);
void AttachVehiclePipe(rw::Clump *clump);
void AttachWorldPipe(rw::Atomic *atomic);
void AttachWorldPipe(rw::Clump *clump);
void AttachGlossPipe(rw::Atomic *atomic);
void AttachGlossPipe(rw::Clump *clump);
void AttachRimPipe(rw::Atomic *atomic);
void AttachRimPipe(rw::Clump *clump);

} // namespace CustomPipes

#endif

// The building path, which is not one of the family's pipelines. Its
// declarations are here because this is the header the renderer and the LOD
// generator already reach for them through, not because it belongs to the
// pipelines.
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

#endif // __GTA_PIPES_H__
