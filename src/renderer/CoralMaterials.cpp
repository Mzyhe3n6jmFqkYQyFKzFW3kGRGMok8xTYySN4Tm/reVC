#include "common.h"
#include "crossplatform.h"

#ifdef EXTENDED_PIPELINES

#include "CoralMaterials.h"
#include "toml.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>
#include <algorithm>
#include <chrono>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_FAILURE_USERMSG
#include "stb_image.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace CoralMaterials {

// Texture names are 32 bytes in RenderWare, files a good deal longer; both caps
// are generous on purpose so an install with long names still works.
enum { MAX_ENTRIES = 4096, MAX_TEXTURES = 1024, MAX_PNG_BYTES = 64 * 1024 * 1024 };

static Entry s_entries[MAX_ENTRIES];
static int s_numEntries;
static unsigned int s_generation = 1; // 1: nothing has resolved against 0 yet

struct LoadedTexture {
  char file[96];       // relative to CORAL_MATERIALS_DIR
  rw::Texture *tex;    // nil when the file was not there or did not decode
  bool tried;
};
static LoadedTexture s_textures[MAX_TEXTURES];
static int s_numTextures;
static int s_loadAttempts; // textures that reached the backend, for the caller
                           // that has to restore a binding the upload disturbed

/*
 * The albedo replacements, in two parallel arrays: the entries that name one,
 * and the texture each of them resolved to. They are kept apart from the full
 * entry list because Albedo() runs for every material of every draw, and a scan
 * of four thousand entries there would be the frame's cost; a table that
 * replaces nothing (the normal case) leaves both empty and costs a compare.
 */
static int s_albedoEntries[MAX_ENTRIES];
static int s_numAlbedo;
static rw::Texture *s_albedoTextures[MAX_ENTRIES];
static bool s_albedoTried[MAX_ENTRIES];

/*
 * The packed texture of each entry, resolved on the first draw that needs it
 * and dropped with the generation, like every other map. Indexed by the entry's
 * own position, so the lookup is one array read and no search.
 */
static rw::Texture *s_packed[MAX_ENTRIES];
static bool s_packedTried[MAX_ENTRIES];
static int s_packedCount;   // entries that name at least one of the four
static int s_emissiveCount; // entries that name an emissive map

static std::string HostPath(const std::string &path) {
  char host[1024];
  CPHostPath(path.c_str(), host, sizeof(host));
  return host;
}

static void CopyString(char *dst, size_t size, const char *src) {
  if (size == 0)
    return;
  strncpy(dst, src, size - 1);
  dst[size - 1] = '\0';
}

/*
 * A path inside the table is relative to the materials directory and nothing
 * else, with forward slashes: `textures/cobble.png`. Subdirectories are the
 * point - an install that replaces a handful of albedos does not want them next
 * to the TOMLs - but a mod's file is data, not an address, so an absolute path,
 * a drive letter, a backslash and any ".." step are refused with one line
 * instead of followed. Every segment has to be a name, which also refuses a
 * doubled or trailing slash and a bare "." step.
 */
static bool RelativePathOk(const char *path) {
  if (path == nil || path[0] == '\0')
    return false;
  if (path[0] == '/' || path[0] == '\\')
    return false;
  if (strchr(path, ':') != nil || strchr(path, '\\') != nil)
    return false;
  // The longest field it has to fit in, minus its terminator.
  if (strlen(path) >= sizeof(Entry::normal))
    return false;
  const char *segment = path;
  for (;;) {
    const char *slash = strchr(segment, '/');
    size_t length = slash != nil ? (size_t)(slash - segment) : strlen(segment);
    if (length == 0 || (length == 1 && segment[0] == '.') ||
        (length == 2 && segment[0] == '.' && segment[1] == '.'))
      return false;
    if (slash == nil)
      return true;
    segment = slash + 1;
  }
}

// The file a table names, as a path the host can open.
static std::string TablePath(const char *file) {
  return std::string(CORAL_MATERIALS_DIR) + "/" + file;
}

static bool TableFileExists(const char *file) {
  FILE *fp = fopen(HostPath(TablePath(file)).c_str(), "rb");
  if (fp == nil)
    return false;
  fclose(fp);
  return true;
}

/*
 * One line, at load, for a map a table names and the install does not have. The
 * key is cleared so the draw does not look for the file again and nothing else
 * is said about it: a missing map is a material that shades the way it did
 * before the table existed, not an error.
 */
static void RequireFile(const Entry *entry, const char *key, char *field,
                        bool *flag) {
  if (!*flag || TableFileExists(field))
    return;
  LOGD(LOGCAT_DEFAULT,
       "coral materials: %s: [%s] %s = \"%s\" is not there, ignored\n",
       entry->source, entry->name, key, TablePath(field).c_str());
  field[0] = '\0';
  *flag = false;
}

// toml++ answers a null node for a missing key, so every read goes through one
// of these or a table without that key walks into a null pointer.
template <typename T> static bool GetValue(toml::table *table, const char *key, T *out) {
  if (table == nil)
    return false;
  toml::node *node = table->get(key);
  if (node == nil)
    return false;
  auto value = node->value<T>();
  if (!value)
    return false;
  *out = *value;
  return true;
}

// The same value under either name a table may use, so "metal" from an older
// file keeps working next to "metalness".
static bool GetValueAny(toml::table *table, const char *a, const char *b,
                        std::string *out) {
  return GetValue(table, a, out) || GetValue(table, b, out);
}

static bool GetValueAny(toml::table *table, const char *a, const char *b,
                        double *out) {
  return GetValue(table, a, out) || GetValue(table, b, out);
}

static float ClampValue(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

/*
 * One key that is either a number or the path of a map: `roughness = 0.6` sets
 * the value every pixel uses, `roughness = "rough/x_r.png"` names a grayscale
 * map that replaces it. The node's type decides, not the key, so a table needs
 * no second spelling for the same thing.
 */
static void ReadScalarOrMap(toml::table *table, const char *key, const char *alias,
                            Entry *entry, char *path, bool *hasMap, float *scalar,
                            bool *hasScalar) {
  toml::node *node = table->get(key);
  if (node == nil && alias != nil)
    node = table->get(alias);
  if (node == nil)
    return;
  auto map = node->value<std::string>();
  if (map) {
    if (RelativePathOk(map->c_str())) {
      CopyString(path, sizeof(entry->normal), map->c_str());
      *hasMap = true;
    } else {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: %s: [%s] %s = \"%s\" is not relative to %s/, "
           "ignored\n",
           entry->source, entry->name, key, map->c_str(), CORAL_MATERIALS_DIR);
    }
    return;
  }
  auto number = node->value<double>();
  if (number) {
    *scalar = ClampValue((float)*number, 0.0f, 1.0f);
    *hasScalar = true;
    return;
  }
  LOGD(LOGCAT_DEFAULT,
       "coral materials: %s: [%s] %s is neither a number nor a path, ignored\n",
       entry->source, entry->name, key);
}

// A table's own values over the entry's defaults. Every key is optional; the
// whole point of the file is that a one-line material is a valid one.
static void ReadEntry(toml::table *table, Entry *entry) {
  std::string path;

  if (GetValueAny(table, "normal", "normalMap", &path)) {
    if (RelativePathOk(path.c_str())) {
      CopyString(entry->normal, sizeof(entry->normal), path.c_str());
      entry->hasNormal = true;
    } else {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: %s: [%s] normal = \"%s\" is not relative to %s/, "
           "ignored\n",
           entry->source, entry->name, path.c_str(), CORAL_MATERIALS_DIR);
    }
  }

  if (GetValue(table, "gloss", &path)) {
    if (RelativePathOk(path.c_str())) {
      CopyString(entry->gloss, sizeof(entry->gloss), path.c_str());
      entry->hasGloss = true;
    } else {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: %s: [%s] gloss = \"%s\" is not relative to %s/, "
           "ignored\n",
           entry->source, entry->name, path.c_str(), CORAL_MATERIALS_DIR);
    }
  }

  // The albedo replacement. "diffuse" is the same key under the name an older
  // table may have used, for the same reason normalMap and metal exist.
  if (GetValueAny(table, "albedo", "diffuse", &path)) {
    if (RelativePathOk(path.c_str())) {
      CopyString(entry->albedo, sizeof(entry->albedo), path.c_str());
      entry->hasAlbedo = true;
    } else {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: %s: [%s] albedo = \"%s\" is not relative to %s/, "
           "ignored\n",
           entry->source, entry->name, path.c_str(), CORAL_MATERIALS_DIR);
    }
  }

  double number;
  // Roughness and metalness are each either a scalar or the path of a grayscale
  // map, under the same key: the node's own type decides. Naming both is
  // allowed and is the useful case - the map is the pixel's value where it is
  // sampled and the scalar is what a material without the map, or a map that
  // has been minified past the point of detail, keeps.
  ReadScalarOrMap(table, "roughness", "rough", entry, entry->roughMap,
                  &entry->hasRoughMap, &entry->roughness, &entry->hasRoughness);
  ReadScalarOrMap(table, "metalness", "metal", entry, entry->metalMap,
                  &entry->hasMetalMap, &entry->metalness, &entry->hasMetalness);
  if (GetValue(table, "specular", &number)) {
    entry->specular = ClampValue((float)number, 0.0f, 1.0f);
    entry->hasSpecular = true;
  }
  if (GetValueAny(table, "strength", "normalStrength", &number))
    entry->normalStrength = ClampValue((float)number, 0.0f, 4.0f);

  // The occlusion and height maps. Both are grayscale; they end up in the red
  // and alpha channels of the one packed texture (see Packed below), which is
  // why a table names them as paths and never as four separate textures.
  if (GetValueAny(table, "ao", "occlusion", &path)) {
    if (RelativePathOk(path.c_str())) {
      CopyString(entry->ao, sizeof(entry->ao), path.c_str());
      entry->hasAO = true;
    } else {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: %s: [%s] ao = \"%s\" is not relative to %s/, "
           "ignored\n",
           entry->source, entry->name, path.c_str(), CORAL_MATERIALS_DIR);
    }
  }
  if (GetValueAny(table, "height", "displacement", &path)) {
    if (RelativePathOk(path.c_str())) {
      CopyString(entry->height, sizeof(entry->height), path.c_str());
      entry->hasHeight = true;
    } else {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: %s: [%s] height = \"%s\" is not relative to %s/, "
           "ignored\n",
           entry->source, entry->name, path.c_str(), CORAL_MATERIALS_DIR);
    }
  }
  if (GetValueAny(table, "heightScale", "displacementScale", &number)) {
    entry->heightScale = ClampValue((float)number, 0.0f, 1.0f);
    entry->hasHeightScale = true;
  }

  // emissive is written as 1/0 in the documented schema, but a bare true/false
  // is the same statement in TOML, so both are accepted. A path instead names
  // an emissive map, which replaces the scalar colour and says "this emits".
  if (toml::node *node = table->get("emissive")) {
    auto map = node->value<std::string>();
    if (map) {
      if (RelativePathOk(map->c_str())) {
        CopyString(entry->emissiveMap, sizeof(entry->emissiveMap),
                   map->c_str());
        entry->hasEmissiveMap = true;
        entry->emissive = true;
      } else {
        LOGD(LOGCAT_DEFAULT,
             "coral materials: %s: [%s] emissive = \"%s\" is not relative to "
             "%s/, ignored\n",
             entry->source, entry->name, map->c_str(), CORAL_MATERIALS_DIR);
      }
    } else if (auto flag = node->value<bool>())
      entry->emissive = *flag;
    else if (auto integer = node->value<long long>())
      entry->emissive = *integer != 0;
  }

  // emissiveColor is linear and defaults to white, which multiplies the albedo:
  // an unlit lamp head glows with its own texture colour.
  toml::node *colour = table->get("emissiveColor");
  if (colour == nil)
    colour = table->get("emissiveColour");
  if (colour != nil && colour->is_array()) {
    toml::array *array = colour->as_array();
    int i = 0;
    for (toml::node &component : *array) {
      if (i >= 3)
        break;
      auto value = component.value<double>();
      if (value)
        entry->emissiveColor[i++] = (float)*value;
    }
  }

  if (GetValueAny(table, "emissiveStrength", "emissivePower", &number))
    entry->emissiveStrength = ClampValue((float)number, 0.0f, 64.0f);

  // Tiling. One number repeats the map on both axes; a pair sets them apart,
  // which is what a surface whose uv is stretched along one axis needs. With
  // `projection = "world"` the map is tiled in metres instead, and the mesh's
  // own uv is not consulted at all.
  if (GetValueAny(table, "tiling", "uvScale", &number))
    entry->uvScale[0] = entry->uvScale[1] =
        ClampValue((float)number, 0.01f, 256.0f);
  std::string projection;
  if (GetValue(table, "projection", &projection)) {
    if (projection == "world" || projection == "planar")
      entry->worldProjection = true;
    else if (projection != "uv" && projection != "mesh")
      LOGD(LOGCAT_DEFAULT,
           "coral materials: %s: [%s] projection = \"%s\" is not uv or world, "
           "using the mesh's uv\n",
           entry->source, entry->name, projection.c_str());
  }
  toml::node *scale = table->get("uvScale");
  if (scale != nil && scale->is_array()) {
    toml::array *array = scale->as_array();
    int i = 0;
    for (toml::node &component : *array) {
      if (i >= 2)
        break;
      auto value = component.value<double>();
      if (value)
        entry->uvScale[i++] = ClampValue((float)*value, 0.01f, 256.0f);
    }
    if (i == 1)
      entry->uvScale[1] = entry->uvScale[0];
  }
}

static Entry *FindByName(const char *name) {
  for (int i = 0; i < s_numEntries; i++) {
    if (cpstricmp(s_entries[i].name, name) == 0)
      return &s_entries[i];
  }
  return nil;
}

static void ReadFile(const char *file) {
  std::string path = std::string(CORAL_MATERIALS_DIR) + "/" + file;
  toml::table config;
  try {
    config = toml::parse_file(HostPath(path));
  } catch (const toml::parse_error &error) {
    LOGD(LOGCAT_DEFAULT, "coral materials: %s does not parse: %s\n", path.c_str(),
         error.description().data());
    return;
  }

  for (auto &pair : config) {
    toml::table *table = pair.second.as_table();
    if (table == nil)
      continue;
    std::string name(pair.first.str());
    if (name.empty() || name.size() >= sizeof(Entry::name)) {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: %s: a table called \"%s\" is not a texture name, "
           "ignored\n",
           path.c_str(), name.c_str());
      continue;
    }

    // A name is unique across the install in practice. When it is not, the
    // first file alphabetically keeps it and the later one is reported once:
    // two answers to the same question would otherwise depend on scan order.
    if (Entry *existing = FindByName(name.c_str())) {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: [%s] is in %s and %s, keeping %s\n", name.c_str(),
           existing->source, path.c_str(), existing->source);
      continue;
    }
    if (s_numEntries >= MAX_ENTRIES) {
      LOGD(LOGCAT_DEFAULT,
           "coral materials: more than %d entries, the rest is ignored\n",
           MAX_ENTRIES);
      return;
    }

    Entry *entry = &s_entries[s_numEntries++];
    memset(entry, 0, sizeof(*entry));
    CopyString(entry->name, sizeof(entry->name), name.c_str());
    CopyString(entry->source, sizeof(entry->source), file);
    entry->metalness = 0.0f;
    entry->roughness = 1.0f;
    entry->specular = 0.0f;
    entry->normalStrength = 1.0f;
    entry->uvScale[0] = entry->uvScale[1] = 1.0f;
    entry->emissiveColor[0] = entry->emissiveColor[1] =
        entry->emissiveColor[2] = 1.0f;
    entry->emissiveStrength = 1.0f;
    ReadEntry(table, entry);
  }
}

/*
 * Drops every texture this module made. They are not in a TXD, so nothing else
 * destroys them; a reload rebuilds them from the files, and the next draw of a
 * material resolves it again because the generation has moved.
 */
static void DropTextures(void) {
  for (int i = 0; i < s_numTextures; i++) {
    if (s_textures[i].tex != nil) {
      s_textures[i].tex->destroy();
      s_textures[i].tex = nil;
    }
  }
  s_numTextures = 0;
  for (int i = 0; i < s_numAlbedo; i++) {
    if (s_albedoTextures[i] != nil) {
      s_albedoTextures[i]->destroy();
      s_albedoTextures[i] = nil;
    }
    s_albedoTried[i] = false;
  }
  s_numAlbedo = 0;
  // The packed maps go with the generation: they were built from the files the
  // tables named, and a reload is exactly the moment those files changed.
  for (int i = 0; i < s_numEntries; i++) {
    if (s_packed[i] != nil) {
      s_packed[i]->destroy();
      s_packed[i] = nil;
    }
    s_packedTried[i] = false;
  }
  s_loadAttempts = 0;
}

/*
 * One PNG, decoded with stb_image and handed to librw as an ordinary texture.
 *
 * The rows go in as stb decodes them, top first. That is the order librw's own
 * PNG reader uses, and it is what the two backends make of a TXD: the D3D9
 * backend uploads rows in order, and the GL3 backend flips them on the way in
 * and the shader flips V, so the same image lands on the same pixels either
 * way. No second flip here.
 *
 * `name` is what the texture answers to; nil means the file's own base name,
 * which is the honest one for a map that no TXD has. An albedo replacement
 * passes the texture name it stands in for instead.
 *
 * `keepAlpha` decodes the alpha channel *only when the file has one*, and the
 * image is then 32 bits per pixel. That is deliberate on both sides: an opaque
 * PNG stays a 24-bit texture, so binding it changes nothing about the material
 * (librw turns the blend states on for a stage-0 texture with alpha and only
 * with one), and a PNG with alpha takes exactly the path a TXD texture with
 * alpha takes.
 */
static rw::Texture *LoadPng(const char *file, const char *name, bool keepAlpha) {
  std::string path = TablePath(file);
  FILE *fp = fopen(HostPath(path).c_str(), "rb");
  if (fp == nil) {
    LOGD(LOGCAT_DEFAULT, "coral materials: %s is not there, the material keeps "
                         "its plain shading\n",
         path.c_str());
    return nil;
  }

  fseek(fp, 0, SEEK_END);
  long length = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  if (length <= 0 || length > MAX_PNG_BYTES) {
    fclose(fp);
    LOGD(LOGCAT_DEFAULT, "coral materials: %s is %ld bytes, ignored\n",
         path.c_str(), length);
    return nil;
  }
  uint8 *data = (uint8 *)malloc((size_t)length);
  if (data == nil) {
    fclose(fp);
    return nil;
  }
  size_t read = fread(data, 1, (size_t)length, fp);
  fclose(fp);
  if (read != (size_t)length) {
    free(data);
    LOGD(LOGCAT_DEFAULT, "coral materials: %s could not be read\n", path.c_str());
    return nil;
  }

  int wanted = 3;
  int fileChannels, width, height, channels;
  if (keepAlpha && stbi_info_from_memory(data, (int)length, &width, &height,
                                         &fileChannels) &&
      fileChannels >= 2)
    wanted = 4;

  uint8 *pixels = stbi_load_from_memory(data, (int)length, &width, &height,
                                       &channels, wanted);
  free(data);
  if (pixels == nil) {
    LOGD(LOGCAT_DEFAULT, "coral materials: %s does not decode: %s\n",
         path.c_str(), stbi_failure_reason());
    return nil;
  }

  rw::Image *image = rw::Image::create(width, height, wanted * 8);
  if (image == nil) {
    stbi_image_free(pixels);
    return nil;
  }
  image->allocate();
  memcpy(image->pixels, pixels, (size_t)width * height * wanted);
  stbi_image_free(pixels);

  rw::Raster *raster = rw::Raster::createFromImage(image);
  if (raster == nil) {
    LOGD(LOGCAT_DEFAULT, "coral materials: %s could not be uploaded\n",
         path.c_str());
    image->destroy();
    return nil;
  }
  image->destroy();

  rw::Texture *tex = rw::Texture::create(raster);
  if (tex == nil)
    return nil;

  // The name a debugger and the TXD listing show.
  const char *base = strrchr(file, '/');
  base = base != nil ? base + 1 : file;
  strncpy(tex->name, name != nil ? name : base, sizeof(tex->name) - 1);
  tex->name[sizeof(tex->name) - 1] = '\0';
  // Wrap is what a tiling world texture wants, and linear without mips is what
  // the rest of Coral's own textures use: a wrong mip chain would ghost the
  // relief at a distance instead of losing it.
  tex->setFilter(rw::Texture::LINEAR);
  tex->setAddressU(rw::Texture::WRAP);
  tex->setAddressV(rw::Texture::WRAP);

  s_loadAttempts++;
  LOGD(LOGCAT_DEFAULT, "coral materials: %s loaded, %dx%d%s\n", path.c_str(),
       width, height, wanted == 4 ? ", with alpha" : "");
  return tex;
}

rw::Texture *Texture(const char *file) {
  if (file == nil || file[0] == '\0')
    return nil;
  for (int i = 0; i < s_numTextures; i++) {
    if (strcmp(s_textures[i].file, file) == 0)
      return s_textures[i].tex;
  }
  if (s_numTextures >= MAX_TEXTURES)
    return nil;

  LoadedTexture *slot = &s_textures[s_numTextures++];
  CopyString(slot->file, sizeof(slot->file), file);
  slot->tried = true;
  slot->tex = LoadPng(file, nil, false);
  return slot->tex;
}

int LoadAttempts(void) { return s_loadAttempts; }

/*
 * A file's bytes, or nil. The same size cap as a texture: a map that large is a
 * mistake, and the map is only ever decoded here.
 */
static uint8 *ReadMapBytes(const char *file, long *length) {
  std::string path = TablePath(file);
  FILE *fp = fopen(HostPath(path).c_str(), "rb");
  if (fp == nil) {
    LOGD(LOGCAT_DEFAULT,
         "coral materials: %s is not there, the channel keeps its scalar\n",
         path.c_str());
    return nil;
  }
  fseek(fp, 0, SEEK_END);
  long size = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  if (size <= 0 || size > MAX_PNG_BYTES) {
    fclose(fp);
    LOGD(LOGCAT_DEFAULT, "coral materials: %s is %ld bytes, ignored\n",
         path.c_str(), size);
    return nil;
  }
  uint8 *data = (uint8 *)malloc((size_t)size);
  if (data == nil) {
    fclose(fp);
    return nil;
  }
  size_t read = fread(data, 1, (size_t)size, fp);
  fclose(fp);
  if (read != (size_t)size) {
    free(data);
    LOGD(LOGCAT_DEFAULT, "coral materials: %s could not be read\n", path.c_str());
    return nil;
  }
  *length = size;
  return data;
}

// One grayscale map, as stb decodes it. A colour PNG named as a grayscale map
// is read by its red channel, which is what a one-channel decode of it is.
static bool DecodeGrey(const char *file, std::vector<uint8> *out, int *width,
                       int *height) {
  long length;
  uint8 *data = ReadMapBytes(file, &length);
  if (data == nil)
    return false;
  int channels;
  uint8 *pixels =
      stbi_load_from_memory(data, (int)length, width, height, &channels, 1);
  free(data);
  if (pixels == nil) {
    LOGD(LOGCAT_DEFAULT, "coral materials: %s does not decode: %s\n",
         TablePath(file).c_str(), stbi_failure_reason());
    return false;
  }
  out->assign(pixels, pixels + (size_t)*width * *height);
  stbi_image_free(pixels);
  return true;
}

/*
 * Roughness, metalness, occlusion and height in one RGBA texture.
 *
 * Four grayscale files in, one texture out, because samplers are the scarce
 * resource: D3D9 shader model 3 has sixteen, the pipeline already binds eight,
 * and four more for the standard set would fit but would leave nothing for the
 * next feature. One extra sampler covers the whole set.
 *
 * The assignment is the glTF one plus height:
 *
 *   R occlusion    G roughness    B metalness    A height
 *
 * A channel the table does not name is written as 1 - "no occlusion", "as
 * rough as the scalar says" - and the entry's own flag tells the shader whether
 * to read it at all, so a material with only a roughness map keeps its scalar
 * metalness and its unoccluded ambient.
 */
static rw::Texture *BuildPacked(const Entry *entry) {
  struct Source {
    const char *file;
    int channel; // 0 R, 1 G, 2 B, 3 A
    const char *key;
  };
  const Source sources[4] = {
      {entry->hasAO ? entry->ao : nil, 0, "ao"},
      {entry->hasRoughMap ? entry->roughMap : nil, 1, "roughness"},
      {entry->hasMetalMap ? entry->metalMap : nil, 2, "metalness"},
      {entry->hasHeight ? entry->height : nil, 3, "height"},
  };

  // The first map that is there sets the size. The rest are resampled onto it:
  // a set is authored at one resolution, and a channel that is not is better
  // stretched than dropped.
  int width = 0, height = 0;
  std::vector<uint8> grey[4];
  int size[4][2] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
  for (int i = 0; i < 4; i++) {
    if (sources[i].file == nil)
      continue;
    int w, h;
    if (!DecodeGrey(sources[i].file, &grey[i], &w, &h))
      continue;
    size[i][0] = w;
    size[i][1] = h;
    if (width == 0) {
      width = w;
      height = h;
    } else if (w != width || h != height)
      LOGD(LOGCAT_DEFAULT,
           "coral materials: [%s] %s is %dx%d against %dx%d, resampled\n",
           entry->name, sources[i].key, w, h, width, height);
  }
  if (width == 0 || height == 0)
    return nil;

  rw::Image *image = rw::Image::create(width, height, 32);
  if (image == nil)
    return nil;
  image->allocate();
  uint8 *out = image->pixels;
  for (int y = 0; y < height; y++) {
    int sy[4];
    for (int i = 0; i < 4; i++)
      sy[i] = size[i][1] > 0 ? y * size[i][1] / height : 0;
    for (int x = 0; x < width; x++) {
      uint8 *pixel = out + (size_t)y * image->stride + (size_t)x * 4;
      pixel[0] = pixel[1] = pixel[2] = pixel[3] = 255;
      for (int i = 0; i < 4; i++) {
        if (size[i][0] == 0)
          continue;
        int sx = x * size[i][0] / width;
        pixel[sources[i].channel] =
            grey[i][(size_t)sy[i] * size[i][0] + sx];
      }
    }
  }

  // 32 bits is asked for explicitly rather than left to the image, which would
  // drop a channel whose alpha happens to be all 255 - a flat height map - and
  // turn the texture into a 24-bit one behind the shader's back.
  rw::Raster *raster = rw::Raster::create(width, height, 32,
                                          rw::Raster::C8888 | rw::Raster::TEXTURE);
  if (raster == nil || !raster->setFromImage(image)) {
    if (raster != nil)
      raster->destroy();
    image->destroy();
    LOGD(LOGCAT_DEFAULT, "coral materials: [%s] the packed map could not be "
                         "uploaded\n",
         entry->name);
    return nil;
  }
  image->destroy();

  rw::Texture *tex = rw::Texture::create(raster);
  if (tex == nil)
    return nil;
  strncpy(tex->name, entry->name, sizeof(tex->name) - 1);
  tex->name[sizeof(tex->name) - 1] = '\0';
  tex->setFilter(rw::Texture::LINEAR);
  tex->setAddressU(rw::Texture::WRAP);
  tex->setAddressV(rw::Texture::WRAP);

  s_loadAttempts++;
  int channels = 0;
  for (int i = 0; i < 4; i++)
    channels += size[i][0] > 0 ? 1 : 0;
  LOGD(LOGCAT_DEFAULT,
       "coral materials: [%s] packed %d maps into one %dx%d RGBA (R ao, G rough, "
       "B metal, A height)\n",
       entry->name, channels, width, height);
  return tex;
}

rw::Texture *Packed(const Entry *entry) {
  if (entry == nil)
    return nil;
  int index = (int)(entry - s_entries);
  if (index < 0 || index >= s_numEntries)
    return nil;
  if (s_packedTried[index])
    return s_packed[index];
  s_packedTried[index] = true;
  s_packed[index] = BuildPacked(entry);
  return s_packed[index];
}

int PackedCount(void) { return s_packedCount; }
int EmissiveMapCount(void) { return s_emissiveCount; }

/*
 * The replacement pixels for a material's texture, decoded the first time that
 * surface is drawn in this generation and then shared, because the entry is
 * keyed by texture name and every material using that texture wants the same
 * picture.
 */
rw::Texture *Albedo(const rw::Material *mat) {
  if (mat == nil || mat->texture == nil)
    return nil;
  for (int i = 0; i < s_numAlbedo; i++) {
    const Entry *entry = &s_entries[s_albedoEntries[i]];
    if (cpstricmp(entry->name, mat->texture->name) != 0)
      continue;
    if (!s_albedoTried[i]) {
      s_albedoTried[i] = true;
      s_albedoTextures[i] = LoadPng(entry->albedo, entry->name, true);
    }
    return s_albedoTextures[i];
  }
  return nil;
}

int AlbedoCount(void) { return s_numAlbedo; }

int Scan(void) {
  s_numEntries = 0;
  s_numAlbedo = 0;
  s_packedCount = 0;
  s_emissiveCount = 0;

  // Alphabetical order is what makes a collision in two dictionaries
  // deterministic rather than a matter of how the directory happens to list.
  std::vector<std::string> files;
  for (CPDirectoryIterator it(CORAL_MATERIALS_DIR, "*.toml"); it.Next();) {
    if (it.Entry().directory)
      continue;
    files.push_back(it.Entry().name);
  }
  std::sort(files.begin(), files.end());
  for (size_t i = 0; i < files.size(); i++)
    ReadFile(files[i].c_str());

  // Every map a table names is checked now, once, so a path that is not there
  // says so at load instead of the first time the surface happens to be on
  // screen - and so a bad path changes nothing at all rather than half a draw.
  for (int i = 0; i < s_numEntries; i++) {
    Entry *entry = &s_entries[i];
    RequireFile(entry, "albedo", entry->albedo, &entry->hasAlbedo);
    RequireFile(entry, "normal", entry->normal, &entry->hasNormal);
    RequireFile(entry, "gloss", entry->gloss, &entry->hasGloss);
    RequireFile(entry, "ao", entry->ao, &entry->hasAO);
    RequireFile(entry, "roughness", entry->roughMap, &entry->hasRoughMap);
    RequireFile(entry, "metalness", entry->metalMap, &entry->hasMetalMap);
    RequireFile(entry, "height", entry->height, &entry->hasHeight);
    RequireFile(entry, "emissive", entry->emissiveMap, &entry->hasEmissiveMap);
    if (entry->hasAO || entry->hasRoughMap || entry->hasMetalMap ||
        entry->hasHeight)
      s_packedCount++;
    if (entry->hasEmissiveMap)
      s_emissiveCount++;
    if (entry->hasAlbedo) {
      s_albedoEntries[s_numAlbedo] = i;
      s_albedoTextures[s_numAlbedo] = nil;
      s_albedoTried[s_numAlbedo] = false;
      s_numAlbedo++;
    }
  }

  if (files.empty()) {
    LOGD(LOGCAT_DEFAULT,
         "coral materials: no %s/*.toml, every material keeps its defaults\n",
         CORAL_MATERIALS_DIR);
  } else {
    int maps = 0;
    for (int i = 0; i < s_numEntries; i++)
      maps += (s_entries[i].hasAlbedo ? 1 : 0) +
              (s_entries[i].hasNormal ? 1 : 0) +
              (s_entries[i].hasGloss ? 1 : 0) + (s_entries[i].hasAO ? 1 : 0) +
              (s_entries[i].hasRoughMap ? 1 : 0) +
              (s_entries[i].hasMetalMap ? 1 : 0) +
              (s_entries[i].hasHeight ? 1 : 0) +
              (s_entries[i].hasEmissiveMap ? 1 : 0);
    LOGD(LOGCAT_DEFAULT,
         "coral materials: files %d, textures %d, maps %d, albedo %d, packed %d, "
         "emissive %d\n",
         (int)files.size(), s_numEntries, maps, s_numAlbedo, s_packedCount,
         s_emissiveCount);
  }
  return s_numEntries;
}

int Init(void) {
  DropTextures();
  return Scan();
}

int Reload(void) {
  auto started = std::chrono::steady_clock::now();
  DropTextures();
  s_generation++;
  if (s_generation == 0)
    s_generation = 1; // 0 means "never resolved" on a material
  int entries = Scan();
  // Wall time, in microseconds, because that is the number the tuning loop is
  // about: a table edit lands in the next frame and the reload itself is what
  // the frame waits for. The PNGs a table names are decoded on the draw that
  // first needs them, so they are not part of this.
  int32 micros = (int32)std::chrono::duration_cast<std::chrono::microseconds>(
                     std::chrono::steady_clock::now() - started)
                     .count();
  LOGD(LOGCAT_DEFAULT,
       "coral materials: reloaded, generation %u in %d us (%.2f ms)\n",
       s_generation, micros, micros / 1000.0f);
  return entries;
}

void Shutdown(void) {
  DropTextures();
  s_numEntries = 0;
}

unsigned int Generation(void) { return s_generation; }

const Entry *Find(const char *textureName) {
  if (textureName == nil || textureName[0] == '\0')
    return nil;
  return FindByName(textureName);
}

const Entry *Find(const rw::Material *mat) {
  if (mat == nil || mat->texture == nil)
    return nil;
  return Find(mat->texture->name);
}

int EntryCount(void) { return s_numEntries; }

int TextureCount(void) { return s_numTextures; }

} // namespace CoralMaterials

#endif
