#ifndef __GTA_CORALMATERIALS_H__
#define __GTA_CORALMATERIALS_H__

#ifdef EXTENDED_PIPELINES

/*
 * The material tables: what a texture means beyond its pixels.
 *
 * The game's material data carries ambient, diffuse and specular and nothing
 * else, so everything a shaded surface needs beyond that - a normal map, how
 * rough it is, whether it emits - has to come from somewhere else. It comes
 * from files, one per texture dictionary, in a directory next to the game:
 *
 *   <root>/materials/washbrk.toml
 *   <root>/materials/normals/washbrk_brick_n.png
 *   <root>/materials/textures/washbrk_brick_d.png
 *
 * The file name is organisation, not the key. Inside, each table is named after
 * the texture as it appears in the TXD, and that name is the lookup key, so a
 * texture is still found if a mod ships it from a different dictionary:
 *
 *   # materials/washbrk.toml - the material settings for washbrk.txd
 *
 *   [brickwall01]
 *   albedo   = "textures/washbrk_brick_d.png" # replaces the TXD's pixels
 *   normal   = "normals/washbrk_brick_n.png"  # relative to materials/, never absolute
 *   strength = 1.0                     # 0 = flat, 1 = as authored
 *   tiling   = 1.0                     # repeats per albedo tile, or [u, v]
 *   # projection = "world"             # tile in metres instead of the mesh uv
 *   roughness = 0.55                   # 0..1, overrides the class default
 *   metalness = 0.0                    # or a path, which replaces the scalar
 *   # ao       = "ao/washbrk_brick_ao.png"     # grayscale, scales the ambient
 *   # height   = "height/washbrk_brick_h.png"  # packed into A, not shaded yet
 *   # heightScale = 0.01                       # metres; reserved with `height`
 *   # specular = 0.3                   # overrides the material's own specular
 *   # gloss    = "washbrk_brick_g.png" # replaces the coral.txd <name>_gloss
 *   # emissive = "emissive/washbrk_lamp_e.png" # or 1, the scalar
 *   # emissiveColor = [1.0, 0.82, 0.55] # linear; default is the albedo
 *   # emissiveStrength = 4.0           # before exposure; > 1 feeds bloom
 *
 * The shading reads the values through CustomMatExt, which caches one
 * resolution per material until Generation() moves: that is what makes a
 * reload cheap - the next draw of a material re-resolves it, and every material
 * that is not on screen costs nothing.
 *
 * A texture with no table, a table with no such name, a path that is not there
 * or a value that does not parse all leave the material exactly as it was
 * without these files: the game does not care and the log says it once.
 */
namespace CoralMaterials {

// The directory, relative to the game root.
#define CORAL_MATERIALS_DIR "materials"

// One texture's entry, as one table in one TOML. Strings are relative to
// CORAL_MATERIALS_DIR and are copied, so an entry outlives its file.
struct Entry {
  char name[32];   // the texture name, as the TXD has it
  char normal[96]; // "" when the table has no normal map
  char gloss[96];  // "" when the table has no gloss map
  // The albedo the table substitutes for the texture's own pixels, relative to
  // CORAL_MATERIALS_DIR; "" when the table replaces nothing. The substitute is
  // bound in place of the material's texture at draw time and carries the same
  // texture name, so the TXD itself is never touched and a `normal` entry, the
  // `gloss` lookup and anything else that resolves by name still match.
  char albedo[96];
  /*
   * The standard set's other four channels, which are not sampled as four
   * textures: the loader packs them into one RGBA raster (see Packed below), so
   * a material with a full PBR set costs one sampler, not four. R is ambient
   * occlusion, G roughness, B metalness, A height - the glTF convention for the
   * first three, and height takes the alpha because glTF has no height and this
   * pipeline does.
   *
   * A map replaces the scalar of the same name (`roughness`, `metalness`) only
   * where it is present, so a table can mix a roughness map with a scalar
   * metalness and nothing that works today changes.
   */
  char ao[96];        // "" when the table has no occlusion map
  char roughMap[96];
  char metalMap[96];
  char height[96];
  // The emissive map, sampled on its own stage: it replaces the scalar colour,
  // and a table that names one is emissive whether or not it says so.
  char emissiveMap[96];
  bool hasAO;
  bool hasRoughMap;
  bool hasMetalMap;
  bool hasHeight;
  bool hasEmissiveMap;
  // How tall the height map's full range is, in metres of relief. Part of the
  // schema and stored; no shading reads it yet (see the README on `height`).
  float heightScale;
  bool hasHeightScale;
  bool hasNormal;
  bool hasGloss;
  bool hasAlbedo;
  bool hasMetalness;
  bool hasRoughness;
  bool hasSpecular;
  float metalness;
  float roughness;
  float specular;
  // Emission. The field names are the contract the shading side shares:
  // emissive, emissiveColor, emissiveStrength.
  bool emissive;
  float emissiveColor[3]; // linear, default white (the albedo tints it)
  float emissiveStrength; // multiplier before exposure
  float normalStrength;   // 0..1 by convention, 1 = as authored
  // How many times the map repeats per unit of the game's own uv. The albedo's
  // uv is what the map has to live on, and Vice City's large ground quads map a
  // whole street onto one tile, so a normal map drawn at 1:1 is stretched
  // metres per texel. `tiling = 8` puts eight repeats where the albedo has one;
  // a pair (`uvScale = [8, 16]`) lets each axis be brought up separately.
  float uvScale[2];       // 1,1 = the game's own uv, untouched
  // The map can ride the mesh's uv or be projected from world space. Half of
  // Vice City's big quads map a whole street onto one tile with one axis barely
  // varying, and no scale can rescue a mapping like that: a world projection
  // ignores the mesh's uv entirely and tiles the map in metres across the
  // surface's dominant plane. `tiling` then means repeats per metre.
  bool worldProjection;
  char source[64];        // the file it came from, for the log
};

// Reads every materials/*.toml and returns the number of texture entries.
// Silent when the directory is not there: that is the normal case.
int Init(void);
// Re-reads the directory and drops the loaded textures, so a value edited in a
// file is in the frame that follows. Returns the number of entries.
int Reload(void);
void Shutdown(void);

// Moves on every reload. A material caches the generation it was resolved
// against, so one comparison says whether its values are still the file's.
unsigned int Generation(void);

// The entry for a material's texture, or nil. The lookup is by name only.
const Entry *Find(const struct rw::Material *mat);
const Entry *Find(const char *textureName);

// The texture an entry names, relative to CORAL_MATERIALS_DIR. Loaded once per
// generation and shared by every material that names the same file: a PNG is
// decoded and uploaded on the first draw that needs it, never per frame. Nil
// when the file is not there, which is logged once and then remembered.
struct rw::Texture *Texture(const char *file);

/*
 * The albedo a material's table substitutes for the texture's own pixels, or
 * nil when the table names none.
 *
 * This is a draw-time override, not a change to the loaded TXD: the material
 * keeps pointing at the game's texture, which stays loaded and untouched, and
 * the backend binds what this returns instead of it. Dropping the `albedo` line
 * and reloading therefore puts the game's own art back with no restart.
 *
 * The substitute carries the material's own texture name, so a table keyed by
 * name, the `gloss` lookup and every name-based resolution see the same
 * material they did before. A PNG with an alpha channel keeps it and an opaque
 * one is uploaded without one, so the engine's own texture-alpha handling
 * decides what the alpha does - nothing here adds a blend state of its own.
 */
struct rw::Texture *Albedo(const struct rw::Material *mat);

/*
 * The four grayscale maps a table names - occlusion, roughness, metalness and
 * height - as one RGBA texture, or nil when it names none of them.
 *
 * The channels are packed here, at load, rather than sampled as four textures,
 * because samplers are the scarce thing: D3D9 shader model 3 has sixteen and
 * the pipeline already spends eight. One texture, one sampler, for all four.
 *
 *   R  ambient occlusion   1 in the open, lower in a crevice
 *   G  roughness
 *   B  metalness
 *   A  height              the map's range, 1 = the tallest point
 *
 * That is the glTF convention for the first three (occlusion, roughness,
 * metalness, in that order) with height in alpha, since glTF has no height
 * channel and this pipeline carries one anyway. `height` is reserved: it is
 * decoded and packed, and nothing displaces or offsets a surface with it yet.
 *
 * A channel whose map the table does not name is written as 1 and its flag in
 * the entry is false, so the shader keeps the scalar for it. The four files do
 * not have to be the same size: the first one found sets the size and the rest
 * are resampled by nearest neighbour, which is exact when they match, and the
 * log says so when they do not.
 */
struct rw::Texture *Packed(const struct Entry *entry);

// How many entries and how many textures this generation holds, for the log.
int EntryCount(void);
int TextureCount(void);
// How many of the entries replace their texture's pixels.
int AlbedoCount(void);
// How many entries carry a packed map, and how many name an emissive map.
int PackedCount(void);
int EmissiveMapCount(void);
// How many textures have reached the backend this generation. A backend whose
// upload disturbs a binding it had already set for the draw compares this
// against the value it saw last and restores that binding when it moved.
int LoadAttempts(void);

} // namespace CoralMaterials

#endif

#endif // __GTA_CORALMATERIALS_H__
