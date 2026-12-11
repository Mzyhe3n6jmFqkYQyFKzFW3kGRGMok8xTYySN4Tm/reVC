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
 * else. An absolute path, a drive letter or a ".." step is not a material: it
 * is either a mistake or an attempt to make the game read outside its own
 * install, and both are refused with one line instead of following them.
 */
static bool RelativePathOk(const char *path) {
  if (path == nil || path[0] == '\0')
    return false;
  if (path[0] == '/' || path[0] == '\\')
    return false;
  if (strchr(path, ':') != nil)
    return false;
  if (strstr(path, "..") != nil)
    return false;
  return true;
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

  double number;
  if (GetValueAny(table, "roughness", "rough", &number)) {
    entry->roughness = ClampValue((float)number, 0.0f, 1.0f);
    entry->hasRoughness = true;
  }
  if (GetValueAny(table, "metalness", "metal", &number)) {
    entry->metalness = ClampValue((float)number, 0.0f, 1.0f);
    entry->hasMetalness = true;
  }
  if (GetValue(table, "specular", &number)) {
    entry->specular = ClampValue((float)number, 0.0f, 1.0f);
    entry->hasSpecular = true;
  }
  if (GetValueAny(table, "strength", "normalStrength", &number))
    entry->normalStrength = ClampValue((float)number, 0.0f, 4.0f);

  // emissive is written as 1/0 in the documented schema, but a bare true/false
  // is the same statement in TOML, so both are accepted.
  bool flag;
  long long integer;
  if (GetValue(table, "emissive", &flag))
    entry->emissive = flag;
  else if (GetValue(table, "emissive", &integer))
    entry->emissive = integer != 0;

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
 */
static rw::Texture *LoadPng(const char *file) {
  std::string path = std::string(CORAL_MATERIALS_DIR) + "/" + file;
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

  int width, height, channels;
  uint8 *pixels = stbi_load_from_memory(data, (int)length, &width, &height,
                                       &channels, 3);
  free(data);
  if (pixels == nil) {
    LOGD(LOGCAT_DEFAULT, "coral materials: %s does not decode: %s\n",
         path.c_str(), stbi_failure_reason());
    return nil;
  }

  rw::Image *image = rw::Image::create(width, height, 24);
  if (image == nil) {
    stbi_image_free(pixels);
    return nil;
  }
  image->allocate();
  memcpy(image->pixels, pixels, (size_t)width * height * 3);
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

  // The name a debugger and the TXD listing show. The file's own base name is
  // the honest one: nothing in a TXD answers to it.
  const char *base = strrchr(file, '/');
  base = base != nil ? base + 1 : file;
  strncpy(tex->name, base, sizeof(tex->name) - 1);
  tex->name[sizeof(tex->name) - 1] = '\0';
  // Wrap is what a tiling world texture wants, and linear without mips is what
  // the rest of Coral's own textures use: a wrong mip chain would ghost the
  // relief at a distance instead of losing it.
  tex->setFilter(rw::Texture::LINEAR);
  tex->setAddressU(rw::Texture::WRAP);
  tex->setAddressV(rw::Texture::WRAP);

  s_loadAttempts++;
  LOGD(LOGCAT_DEFAULT, "coral materials: %s loaded, %dx%d\n", path.c_str(), width,
       height);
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
  slot->tex = LoadPng(file);
  return slot->tex;
}

int LoadAttempts(void) { return s_loadAttempts; }

static int Scan(void) {
  s_numEntries = 0;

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

  if (files.empty()) {
    LOGD(LOGCAT_DEFAULT,
         "coral materials: no %s/*.toml, every material keeps its defaults\n",
         CORAL_MATERIALS_DIR);
  } else {
    LOGD(LOGCAT_DEFAULT, "coral materials: %d files, %d textures\n",
         (int)files.size(), s_numEntries);
  }
  return s_numEntries;
}

int Init(void) {
  DropTextures();
  return Scan();
}

int Reload(void) {
  DropTextures();
  s_generation++;
  if (s_generation == 0)
    s_generation = 1; // 0 means "never resolved" on a material
  int entries = Scan();
  LOGD(LOGCAT_DEFAULT, "coral materials: reloaded, generation %u\n",
       s_generation);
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
