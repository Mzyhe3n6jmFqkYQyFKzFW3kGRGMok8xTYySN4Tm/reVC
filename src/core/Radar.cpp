#ifdef __MWERKS__
#define WITHD3D
#endif
#include "common.h"
#include "config.h"

#include "Camera.h"
#include "CdStream.h"
#include "FileMgr.h"
#include "crossplatform.h"
#include "Font.h"
#include "Frontend.h"
#include "General.h"
#include "Hud.h"
#include "ModLoader.h"
#include "Pools.h"
#include "Radar.h"
#include "RwHelper.h"
#include "Script.h"
#include "SpecialFX.h"
#include "Streaming.h"
#include "Timer.h"
#include "TxdStore.h"
#include "Vehicle.h"
#include "World.h"
#include "rtpng.h"
#include "toml.hpp"

#include <algorithm>
#include <string>
#include <vector>

float CRadar::m_radarRange;
sRadarTrace CRadar::ms_RadarTrace[NUMRADARBLIPS];
CVector2D vec2DRadarOrigin;

CSprite2d CRadar::CentreSprite;
CSprite2d CRadar::MapHereSprite;
CSprite2d CRadar::NorthSprite;
CSprite2d CRadar::AverySprite;
CSprite2d CRadar::BikerSprite;
CSprite2d CRadar::CortezSprite;
CSprite2d CRadar::DiazSprite;
CSprite2d CRadar::KentSprite;
CSprite2d CRadar::LawyerSprite;
CSprite2d CRadar::PhilSprite;
CSprite2d CRadar::BikersSprite;
CSprite2d CRadar::BoatyardSprite;
CSprite2d CRadar::MalibuClubSprite;
CSprite2d CRadar::CubansSprite;
CSprite2d CRadar::FilmSprite;
CSprite2d CRadar::GunSprite;
CSprite2d CRadar::HaitiansSprite;
CSprite2d CRadar::HardwareSprite;
CSprite2d CRadar::SaveHouseSprite;
CSprite2d CRadar::StripSprite;
CSprite2d CRadar::IceSprite;
CSprite2d CRadar::KCabsSprite;
CSprite2d CRadar::LovefistSprite;
CSprite2d CRadar::PrintworksSprite;
CSprite2d CRadar::PropertySprite;
CSprite2d CRadar::SunYardSprite;
CSprite2d CRadar::SpraySprite;
CSprite2d CRadar::TShirtSprite;
CSprite2d CRadar::TommySprite;
CSprite2d CRadar::PhoneSprite;
CSprite2d CRadar::RadioWildstyleSprite;
CSprite2d CRadar::RadioFlashSprite;
CSprite2d CRadar::RadioKChatSprite;
CSprite2d CRadar::RadioFeverSprite;
CSprite2d CRadar::RadioVRockSprite;
CSprite2d CRadar::RadioVCPRSprite;
CSprite2d CRadar::RadioEspantosoSprite;
CSprite2d CRadar::RadioEmotionSprite;
CSprite2d CRadar::RadioWaveSprite;
#ifdef MAP_ENHANCEMENTS
CSprite2d CRadar::WaypointSprite;
#endif

CSprite2d *CRadar::RadarSprites[RADAR_SPRITE_COUNT] = {
    nil,
    &CentreSprite,
    &MapHereSprite,
    &NorthSprite,
    &AverySprite,
    &BikerSprite,
    &CortezSprite,
    &DiazSprite,
    &KentSprite,
    &LawyerSprite,
    &PhilSprite,
    &BikersSprite,
    &BoatyardSprite,
    &MalibuClubSprite,
    &CubansSprite,
    &FilmSprite,
    &GunSprite,
    &HaitiansSprite,
    &HardwareSprite,
    &SaveHouseSprite,
    &StripSprite,
    &IceSprite,
    &KCabsSprite,
    &LovefistSprite,
    &PrintworksSprite,
    &PropertySprite,
    &SunYardSprite,
    &SpraySprite,
    &TShirtSprite,
    &TommySprite,
    &PhoneSprite,
    &RadioWildstyleSprite,
    &RadioFlashSprite,
    &RadioKChatSprite,
    &RadioFeverSprite,
    &RadioVRockSprite,
    &RadioVCPRSprite,
    &RadioEspantosoSprite,
    &RadioEmotionSprite,
    &RadioWaveSprite,
#ifdef MAP_ENHANCEMENTS
    &WaypointSprite,
#endif
};

// ---------------------------------------------------------------------------
// The radar grid is data. data/radar.toml describes one or more regions: a
// rectangle of the world cut into tiles, each with its own picture (a texture
// in a TXD, or a PNG). Without the file the built-in region below is the Vice
// City map the game has always drawn, so a vanilla install is unchanged.
//
//   [sea]
//   colour = [147, 202, 255]     what shows where no region has land
//   # texture = "radar/sea.png" optional, tiled over the world
//   # scale = 500.0             world units per repeat of that texture
//
//   [[region]]
//   name = "vice"
//   min_x = -2000.0             world x of the west edge
//   min_y = -2000.0             world y of the south edge
//   tile_size = 500.0
//   tiles_x = 8
//   tiles_y = 8
//   priority = 0                higher wins where regions overlap
//   txd = "radar%02d"           the TXD of each tile; a name without % is one
//                               dictionary shared by every tile
//   texture = "radar%02d"       the texture inside it; defaults to the first
//   # sea = [147, 202, 255]     this region's own sea
//
// A single tile can name its own picture instead, in any file, including a
// mod's own:
//
//   [[tile]]
//   region = "vice"
//   x = 3
//   y = 4
//   png = "radar/beach.png"     relative to data/, or txd = ... texture = ...
//
// [[region.tile]] inside a region is the same, for that region. Tile (0, 0) is
// the north-west corner, x grows east and y grows south.
//
// Files are read in the mod loader's order: the game's own copy first, then
// every mod's data/radar.toml. A region with the same name replaces the earlier
// one, a [[tile]] entry replaces that one tile, and a mod that lists
// data/radar.toml in its override.toml replaces the game's file outright.
// Anything malformed drops the whole file set: the built-in region comes back
// and one line says what was wrong.
// ---------------------------------------------------------------------------

#define RADAR_MIN_RANGE (120.0f)
#define RADAR_MAX_RANGE (350.0f)
#define RADAR_MIN_SPEED (0.3f)
#define RADAR_MAX_SPEED (0.9f)

#define RADAR_DEFAULT_MIN (-2000.0f)
#define RADAR_DEFAULT_TILE_SIZE (500.0f)
#define RADAR_DEFAULT_TILES (8)
#define RADAR_DEFAULT_TXD "radar%02d"
#define RADAR_DEFAULT_TEXTURE "radar%02d"

#define RADAR_DEFAULT_SEA_R (147)
#define RADAR_DEFAULT_SEA_G (202)
#define RADAR_DEFAULT_SEA_B (255)
#define RADAR_DEFAULT_SEA_SCALE (500.0f)

// A tile a second, a 64x64 region is 32 MB of 512x512 art; past that the file
// is almost certainly a mistake.
#define RADAR_MAX_TILES_PER_SIDE (64)
// Pictures loaded per frame, so a zoomed out view fills in over a few frames
// instead of loading the whole map at once.
#define RADAR_PNG_LOADS_PER_PASS (16)
// What the PNG tiles may hold on their own, on top of what the streamer gives
// the TXD tiles.
#define RADAR_PNG_BUDGET_MB (64)

enum eRadarTileKind { RADAR_TILE_HOLE = 0, RADAR_TILE_TXD, RADAR_TILE_PNG };

// One cell of a region's grid.
struct sRadarTile {
  uint8 kind;
  int16 slot; // index into s_radarTxdSlots, when kind is RADAR_TILE_TXD
  int16 name; // index into s_radarTextureNames, -1 for "the first one"
  int32 png;  // index into s_radarPngs, when kind is RADAR_TILE_PNG
};

// A PNG tile's picture, shared by every tile that names the same file.
struct sRadarPng {
  std::string path; // resolved on disk at load
  RwTexture *texture;
  size_t bytes; // raster bytes while loaded
  uint32 wanted;
  uint32 used;
  bool missing; // the file is gone or undecodable; logged once
};

struct sRadarRegion {
  std::string name;
  float minX, minY, tileSize;
  int32 tilesX, tilesY;
  int32 priority;
  bool hasSea;
  CRGBA sea;
  std::vector<sRadarTile> tiles;

  float MaxX(void) const { return minX + tilesX * tileSize; }
  float MaxY(void) const { return minY + tilesY * tileSize; }
  // World rectangle of one cell; y counts south from the north row.
  void TileRect(int32 x, int32 y, float *out) const {
    out[0] = minX + x * tileSize;
    out[1] = minY + (tilesY - 1 - y) * tileSize;
    out[2] = out[0] + tileSize;
    out[3] = out[1] + tileSize;
  }
};

static std::vector<sRadarRegion> s_radarRegions;
static std::vector<int32> s_radarTxdSlots;    // the slot ids, deduplicated
static std::vector<uint32> s_radarTxdWanted;  // streaming stamp per slot
static std::vector<std::string> s_radarTileNames; // texture names, deduplicated
static std::vector<sRadarPng> s_radarPngs;
static size_t s_radarPngBytes;
static bool s_radarFromFile;
static uint32 s_radarStamp = 1;
static int32 s_radarLoadBudget;
static bool s_radarMenuMapWantsTxd;
// The frame the pause menu map last asked for tiles. The HUD's own pass runs
// in the same frame and would otherwise drop them again, which leaves the menu
// map asking for the same tiles every frame and never showing them.
static uint32 s_radarMenuMapFrame;
static bool s_radarMenuMapNeedsLoad;

static CRGBA RadarSeaColour(RADAR_DEFAULT_SEA_R, RADAR_DEFAULT_SEA_G,
                            RADAR_DEFAULT_SEA_B, 255);
static float RadarSeaScale = RADAR_DEFAULT_SEA_SCALE;
static std::string RadarSeaPngPath;
static RwTexture *RadarSeaTexture;
static bool RadarSeaTextureTried;

static std::string ExpandTileName(const std::string &pattern, int32 index) {
  size_t pos = pattern.find('%');
  if (pos == std::string::npos)
    return pattern;

  size_t at = pos + 1;
  bool zeroPad = false;
  int32 width = 0;

  if (at < pattern.size() && pattern[at] == '0') {
    zeroPad = true;
    at++;
  }
  while (at < pattern.size() && pattern[at] >= '0' && pattern[at] <= '9')
    width = width * 10 + (pattern[at++] - '0');

  // anything but a plain %d is not a tile number, and is left alone
  if (at >= pattern.size() || pattern[at] != 'd')
    return pattern;

  char number[32];
  if (zeroPad)
    snprintf(number, sizeof(number), "%0*d", width, index);
  else
    snprintf(number, sizeof(number), "%*d", width, index);

  return pattern.substr(0, pos) + number + pattern.substr(at + 1);
}

// ---------------------------------------------------------------------------
// data/radar.toml parsing
// ---------------------------------------------------------------------------

struct sRadarTileDesc {
  std::string region;
  int32 x, y;
  std::string png;
  std::string txd;
  std::string texture;
};

struct sRadarRegionDesc {
  std::string name;
  float minX, minY, tileSize;
  int32 tilesX, tilesY;
  int32 priority;
  bool hasSea;
  CRGBA sea;
  std::string txd;
  std::string texture;
  std::string png; // a PNG pattern for every tile, instead of the TXD
  std::vector<sRadarTileDesc> tiles;
};

struct sRadarConfig {
  CRGBA seaColour;
  float seaScale;
  std::string seaPng;
  std::vector<sRadarRegionDesc> regions;
  std::vector<sRadarTileDesc> tiles; // [[tile]], applied after every region
};

static void RadarConfigDefaults(sRadarConfig &config) {
  config.seaColour = CRGBA(RADAR_DEFAULT_SEA_R, RADAR_DEFAULT_SEA_G,
                           RADAR_DEFAULT_SEA_B, 255);
  config.seaScale = RADAR_DEFAULT_SEA_SCALE;
  config.seaPng.clear();
  config.regions.clear();
  config.tiles.clear();
}

static void ReadSeaColour(toml::table *table, const char *key, CRGBA *colour) {
  toml::array *array = (*table)[key].as_array();
  if (array == nil || array->size() < 3)
    return;

  int32 rgb[3];
  for (int i = 0; i < 3; i++) {
    if (!(*array)[i].is_number())
      return;
    rgb[i] = (int32)(*array)[i].value_or(0.0);
    rgb[i] = Clamp(rgb[i], 0, 255);
  }
  colour->r = (uint8)rgb[0];
  colour->g = (uint8)rgb[1];
  colour->b = (uint8)rgb[2];
  colour->a = 255;
}

static sRadarRegionDesc *FindRegionDesc(sRadarConfig &config,
                                        const std::string &name) {
  for (size_t i = 0; i < config.regions.size(); i++)
    if (config.regions[i].name == name)
      return &config.regions[i];
  return nil;
}

// One tile entry: from a region or from a top level [[tile]].
static bool ReadTileDesc(toml::table *table, const std::string &region,
                         sRadarTileDesc *out, std::string *error) {
  out->region = (*table)["region"].value_or(region);
  out->x = (int32)(*table)["x"].value_or(-1.0);
  out->y = (int32)(*table)["y"].value_or(-1.0);
  out->png = (*table)["png"].value_or(std::string());
  out->txd = (*table)["txd"].value_or(std::string());
  out->texture = (*table)["texture"].value_or(std::string());

  if (out->region.empty()) {
    *error = "a tile entry has no region";
    return false;
  }
  if (out->png.empty() && out->txd.empty()) {
    *error = "tile (" + std::to_string(out->x) + "," + std::to_string(out->y) +
             ") of region " + out->region + " has no png or txd";
    return false;
  }
  return true;
}

// One file, merged into the config that the earlier files built.
static bool MergeRadarFile(const char *path, sRadarConfig &config,
                           std::string *error) {
  toml::table root;
  try {
    char corrected[FILEMGR_PATH_SIZE];
    root = toml::parse_file(CPReadPath(path, corrected, sizeof(corrected)));
  } catch (const toml::parse_error &e) {
    *error = std::string("cannot parse ") + path + ": " + e.description().data();
    return false;
  }

  if (toml::table *sea = root["sea"].as_table()) {
    ReadSeaColour(sea, "colour", &config.seaColour);
    config.seaPng = (*sea)["texture"].value_or(std::string());
    double scale = (*sea)["scale"].value_or((double)RADAR_DEFAULT_SEA_SCALE);
    config.seaScale = scale > 0.0 ? (float)scale : RADAR_DEFAULT_SEA_SCALE;
  }

  if (toml::array *regions = root["region"].as_array()) {
    for (auto &entry : *regions) {
      toml::table *table = entry.as_table();
      if (table == nil)
        continue;

      sRadarRegionDesc desc;
      desc.name = (*table)["name"].value_or(std::string());
      desc.minX = 0.0f;
      desc.minY = 0.0f;
      desc.tileSize = 0.0f;
      desc.tilesX = 0;
      desc.tilesY = 0;
      desc.priority = 0;
      desc.hasSea = false;
      desc.sea = CRGBA(0, 0, 0, 255);

      if (desc.name.empty()) {
        *error = std::string(path) + ": a [[region]] has no name";
        return false;
      }
      if (!table->contains("min_x") || !table->contains("min_y") ||
          !table->contains("tile_size") || !table->contains("tiles_x") ||
          !table->contains("tiles_y")) {
        *error = std::string(path) + ": region " + desc.name +
                 " needs min_x, min_y, tile_size, tiles_x and tiles_y";
        return false;
      }

      desc.minX = (float)(*table)["min_x"].value_or(0.0);
      desc.minY = (float)(*table)["min_y"].value_or(0.0);
      desc.tileSize = (float)(*table)["tile_size"].value_or(0.0);
      desc.tilesX = (int32)(*table)["tiles_x"].value_or(0.0);
      desc.tilesY = (int32)(*table)["tiles_y"].value_or(0.0);
      desc.priority = (int32)(*table)["priority"].value_or(0.0);
      desc.txd = (*table)["txd"].value_or(std::string());
      desc.texture = (*table)["texture"].value_or(std::string());
      desc.png = (*table)["png"].value_or(std::string());

      if (desc.tilesX < 1 || desc.tilesY < 1 ||
          desc.tilesX > RADAR_MAX_TILES_PER_SIDE ||
          desc.tilesY > RADAR_MAX_TILES_PER_SIDE) {
        *error = std::string(path) + ": region " + desc.name + " has tiles_x " +
                 std::to_string(desc.tilesX) + " and tiles_y " +
                 std::to_string(desc.tilesY) + ", need 1.." +
                 std::to_string(RADAR_MAX_TILES_PER_SIDE);
        return false;
      }
      if (!(desc.tileSize > 0.0f)) {
        *error = std::string(path) + ": region " + desc.name +
                 " has tile_size " + std::to_string(desc.tileSize);
        return false;
      }

      if (toml::table *seaTable = (*table)["sea"].as_table()) {
        // [region.sea] colour = [...] is the same shape as the global one
        ReadSeaColour(seaTable, "colour", &desc.sea);
        desc.hasSea = true;
      } else {
        toml::array *seaArray = (*table)["sea"].as_array();
        if (seaArray != nil) {
          toml::table colourTable;
          colourTable.insert("colour", *seaArray);
          ReadSeaColour(&colourTable, "colour", &desc.sea);
          desc.hasSea = true;
        }
      }

      if (toml::array *tiles = (*table)["tile"].as_array()) {
        for (auto &tileEntry : *tiles) {
          toml::table *tileTable = tileEntry.as_table();
          if (tileTable == nil)
            continue;
          sRadarTileDesc tile;
          if (!ReadTileDesc(tileTable, desc.name, &tile, error))
            return false;
          if (tile.region != desc.name) {
            *error = std::string(path) + ": a tile inside region " + desc.name +
                     " names region " + tile.region;
            return false;
          }
          desc.tiles.push_back(tile);
        }
      }

      if (desc.txd.empty() && desc.png.empty() && desc.tiles.empty()) {
        *error = std::string(path) + ": region " + desc.name +
                 " has no txd, png or tile";
        return false;
      }

      // a later file's region of the same name replaces the earlier one
      if (sRadarRegionDesc *existing = FindRegionDesc(config, desc.name))
        *existing = desc;
      else
        config.regions.push_back(desc);
    }
  }

  if (toml::array *tiles = root["tile"].as_array()) {
    for (auto &entry : *tiles) {
      toml::table *table = entry.as_table();
      if (table == nil)
        continue;
      sRadarTileDesc tile;
      if (!ReadTileDesc(table, std::string(), &tile, error))
        return false;
      config.tiles.push_back(tile);
    }
  }

  return true;
}

static bool ReadRadarFiles(sRadarConfig &config, std::string *error,
                           bool *found) {
  RadarConfigDefaults(config);
  *found = false;

  std::string root = CFileMgr::GetRootDirName();
  std::string relative = "data\\radar.toml";
  std::string own = root + relative;

  // The game's own file, by absolute path, unless a mod lists it in its
  // override.toml; then that mod's file is the one that is read.
  const char *replaced = CModLoader::GetOverrideFile(relative.c_str());
  const char *first = replaced != nil ? replaced : own.c_str();

  FILE *probe = fcaseopen(first, "rb");
  if (probe != nil) {
    fclose(probe);
    *found = true;
    if (!MergeRadarFile(first, config, error))
      return false;
  }

  int modFiles = CModLoader::GetProvidedFileCount(relative.c_str());
  for (int i = 0; i < modFiles; i++) {
    const char *path = CModLoader::GetProvidedFile(relative.c_str(), i);
    if (path == nil)
      continue;
    *found = true;
    if (!MergeRadarFile(path, config, error))
      return false;
  }

  return true;
}

static std::string ResolveRadarPath(const std::string &name) {
  std::string relative = "data\\" + name;
  for (size_t c = 0; c < relative.size(); c++)
    if (relative[c] == '/')
      relative[c] = '\\';

  char resolved[FILEMGR_PATH_SIZE];
  if (CModLoader::Resolve(relative.c_str(), resolved, sizeof(resolved)))
    return resolved;
  return std::string(CFileMgr::GetRootDirName()) + relative;
}

static int32 AddRadarPng(const std::string &path) {
  for (size_t i = 0; i < s_radarPngs.size(); i++)
    if (s_radarPngs[i].path == path)
      return (int32)i;

  sRadarPng png;
  png.path = path;
  png.texture = nil;
  png.bytes = 0;
  png.wanted = 0;
  png.used = 0;
  png.missing = false;
  s_radarPngs.push_back(png);
  return (int32)s_radarPngs.size() - 1;
}

// The TXD a tile's texture lives in: a dictionary per tile when the pattern has
// a %d in it, one dictionary for the whole region when it does not.
static int32 AddRadarTxdSlot(int32 slot) {
  if (slot < 0)
    return -1;
  for (size_t i = 0; i < s_radarTxdSlots.size(); i++)
    if (s_radarTxdSlots[i] == slot)
      return (int32)i;
  s_radarTxdSlots.push_back(slot);
  s_radarTxdWanted.push_back(0);
  return (int32)s_radarTxdSlots.size() - 1;
}

static int32 AddRadarTileName(const std::string &name) {
  if (name.empty())
    return -1;
  for (size_t i = 0; i < s_radarTileNames.size(); i++)
    if (s_radarTileNames[i] == name)
      return (int32)i;
  s_radarTileNames.push_back(name);
  return (int32)s_radarTileNames.size() - 1;
}

static void FreeRadarPngs(void) {
  for (size_t i = 0; i < s_radarPngs.size(); i++)
    if (s_radarPngs[i].texture != nil) {
      RwTextureDestroy(s_radarPngs[i].texture);
      s_radarPngs[i].texture = nil;
    }
  s_radarPngs.clear();
  s_radarPngBytes = 0;
}

static void FreeRadarSeaTexture(void) {
  if (RadarSeaTexture != nil) {
    RwTextureDestroy(RadarSeaTexture);
    RadarSeaTexture = nil;
  }
}

// Drops every region, every request and every picture the radar owns.
static void UnloadRadarRegions(void) {
  for (size_t i = 0; i < s_radarTxdSlots.size(); i++) {
    if (s_radarTxdWanted[i] != 0)
      CStreaming::RemoveTxd(s_radarTxdSlots[i]);
  }
  s_radarTxdSlots.clear();
  s_radarTxdWanted.clear();
  s_radarTileNames.clear();
  s_radarRegions.clear();
  FreeRadarPngs();
  FreeRadarSeaTexture();
  RadarSeaTextureTried = false;
  s_radarFromFile = false;
}

// Turns the parsed description into the grid the radar draws from. Every tile
// gets its source here, so a draw only looks at the array.
static bool BuildRadarRegions(const sRadarConfig &config, std::string *error) {
  if (config.regions.empty()) {
    *error = "no [[region]]";
    return false;
  }

  RadarSeaColour = config.seaColour;
  RadarSeaScale = config.seaScale > 0.0f ? config.seaScale
                                        : RADAR_DEFAULT_SEA_SCALE;
  RadarSeaPngPath = config.seaPng.empty() ? std::string()
                                          : ResolveRadarPath(config.seaPng);

  s_radarRegions.clear();

  for (size_t r = 0; r < config.regions.size(); r++) {
    const sRadarRegionDesc &desc = config.regions[r];
    sRadarRegion region;
    region.name = desc.name;
    region.minX = desc.minX;
    region.minY = desc.minY;
    region.tileSize = desc.tileSize;
    region.tilesX = desc.tilesX;
    region.tilesY = desc.tilesY;
    region.priority = desc.priority;
    region.hasSea = desc.hasSea;
    region.sea = desc.sea;

    const int32 count = region.tilesX * region.tilesY;
    region.tiles.resize(count);

    for (int32 y = 0; y < region.tilesY; y++) {
      for (int32 x = 0; x < region.tilesX; x++) {
        sRadarTile &tile = region.tiles[x + region.tilesX * y];
        tile.kind = RADAR_TILE_HOLE;
        tile.slot = -1;
        tile.name = -1;
        tile.png = -1;

        const int32 index = x + region.tilesX * y;

        if (!desc.png.empty()) {
          tile.kind = RADAR_TILE_PNG;
          tile.png = AddRadarPng(
              ResolveRadarPath(ExpandTileName(desc.png, index)));
          continue;
        }

        if (desc.txd.empty())
          continue;

        std::string txdName = ExpandTileName(desc.txd, index);
        int32 slot = CTxdStore::FindTxdSlot(txdName.c_str());
        if (slot < 0)
          continue; // a hole, and the log below says so
        tile.kind = RADAR_TILE_TXD;
        tile.slot = AddRadarTxdSlot(slot);
        tile.name = AddRadarTileName(ExpandTileName(desc.texture, index));
      }
    }

    s_radarRegions.push_back(region);
  }

  // The per-tile overrides: a region's own tiles first, then every [[tile]]
  // from every file, later ones winning.
  auto applyTile = [&](const sRadarTileDesc &tile) -> bool {
    sRadarRegion *region = nil;
    for (size_t i = 0; i < s_radarRegions.size(); i++)
      if (s_radarRegions[i].name == tile.region)
        region = &s_radarRegions[i];
    if (region == nil) {
      *error = "a tile names unknown region " + tile.region;
      return false;
    }
    if (tile.x < 0 || tile.x >= region->tilesX || tile.y < 0 ||
        tile.y >= region->tilesY) {
      *error = "tile (" + std::to_string(tile.x) + "," + std::to_string(tile.y) +
               ") is outside region " + tile.region + " (" +
               std::to_string(region->tilesX) + "x" +
               std::to_string(region->tilesY) + ")";
      return false;
    }

    sRadarTile &cell = region->tiles[tile.x + region->tilesX * tile.y];

    if (!tile.png.empty()) {
      cell.kind = RADAR_TILE_PNG;
      cell.slot = -1;
      cell.name = -1;
      cell.png = AddRadarPng(ResolveRadarPath(tile.png));
      return true;
    }

    if (tile.txd.empty()) {
      *error = "tile (" + std::to_string(tile.x) + "," + std::to_string(tile.y) +
               ") of region " + tile.region + " has no txd";
      return false;
    }

    const int32 index = tile.x + region->tilesX * tile.y;
    std::string txdName = ExpandTileName(tile.txd, index);
    int32 slot = CTxdStore::FindTxdSlot(txdName.c_str());
    cell.png = -1;
    if (slot < 0) {
      cell.kind = RADAR_TILE_HOLE;
      cell.slot = -1;
      cell.name = -1;
      return true;
    }
    cell.kind = RADAR_TILE_TXD;
    cell.slot = AddRadarTxdSlot(slot);
    cell.name = AddRadarTileName(ExpandTileName(tile.texture, index));
    return true;
  };

  for (size_t r = 0; r < config.regions.size(); r++)
    for (size_t t = 0; t < config.regions[r].tiles.size(); t++)
      if (!applyTile(config.regions[r].tiles[t]))
        return false;

  for (size_t t = 0; t < config.tiles.size(); t++)
    if (!applyTile(config.tiles[t]))
      return false;

  return true;
}

// The built-in grid: the Vice City map, exactly what the game always drew.
static void BuildVanillaRegion(float minX, float minY, int32 tilesX,
                               int32 tilesY) {
  sRadarConfig config;
  RadarConfigDefaults(config);

  sRadarRegionDesc desc;
  desc.name = "vice";
  desc.minX = minX;
  desc.minY = minY;
  desc.tilesX = tilesX;
  desc.tilesY = tilesY;
  desc.tileSize = RADAR_DEFAULT_TILE_SIZE;
  desc.priority = 0;
  desc.hasSea = false;
  desc.sea = CRGBA(0, 0, 0, 255);
  desc.txd = RADAR_DEFAULT_TXD;
  desc.texture = RADAR_DEFAULT_TEXTURE;
  config.regions.push_back(desc);

  std::string error;
  if (!BuildRadarRegions(config, &error))
    s_radarRegions.clear();
}

static void LogRadarRegions(void) {
  int32 tiles = 0, pngs = 0, holes = 0;
  for (size_t r = 0; r < s_radarRegions.size(); r++) {
    const sRadarRegion &region = s_radarRegions[r];
    int32 regionPngs = 0, regionHoles = 0;
    for (size_t t = 0; t < region.tiles.size(); t++) {
      const sRadarTile &tile = region.tiles[t];
      if (tile.kind == RADAR_TILE_HOLE)
        regionHoles++;
      else if (tile.kind == RADAR_TILE_PNG)
        regionPngs++;
    }
    tiles += (int32)region.tiles.size();
    pngs += regionPngs;
    holes += regionHoles;
    debug("radar: region \"%s\" %.0fx%.0f tiles of %.0f at %.0f,%.0f, "
          "priority %d, %d png, %d without a texture\n",
          region.name.c_str(), (double)region.tilesX, (double)region.tilesY,
          (double)region.tileSize, (double)region.minX, (double)region.minY,
          region.priority, regionPngs, regionHoles);
  }
  debug("radar: %d regions, %d tiles, %d png, %d txd dictionaries\n",
        (int)s_radarRegions.size(), tiles, pngs, (int)s_radarTxdSlots.size());
}

// Reads data/radar.toml (and the mods' copies). On anything malformed the
// built-in region comes back, so a bad file can never take the radar away.
static void LoadRadarRegions(void) {
  UnloadRadarRegions();

  sRadarConfig config;
  std::string error;
  bool found = false;

  if (ReadRadarFiles(config, &error, &found) &&
      (!found || BuildRadarRegions(config, &error))) {
    s_radarFromFile = found;
    if (found)
      LogRadarRegions();
    else
      BuildVanillaRegion(RADAR_DEFAULT_MIN, RADAR_DEFAULT_MIN,
                         RADAR_DEFAULT_TILES, RADAR_DEFAULT_TILES);
    return;
  }

  // one line, then the map the game has always had
  debug("radar: data/radar.toml: %s; using the vanilla grid\n",
        error.c_str());
  UnloadRadarRegions();
  BuildVanillaRegion(RADAR_DEFAULT_MIN, RADAR_DEFAULT_MIN, RADAR_DEFAULT_TILES,
                     RADAR_DEFAULT_TILES);
}

void CRadar::SetMapRect(float minX, float minY, float maxX, float maxY) {
  if (s_radarFromFile) {
    debug("radar: SetMapRect ignored, data/radar.toml describes the grid\n");
    return;
  }

  float tileSize = (maxX - minX) / RADAR_DEFAULT_TILES;
  if (!(tileSize > 0.0f) || !((maxY - minY) > 0.0f))
    return;

  UnloadRadarRegions();
  // the rectangle is what changes; the grid stays 8x8
  sRadarConfig config;
  RadarConfigDefaults(config);
  sRadarRegionDesc desc;
  desc.name = "vice";
  desc.minX = minX;
  desc.minY = minY;
  desc.tilesX = RADAR_DEFAULT_TILES;
  desc.tilesY = RADAR_DEFAULT_TILES;
  desc.tileSize = tileSize;
  desc.priority = 0;
  desc.hasSea = false;
  desc.sea = CRGBA(0, 0, 0, 255);
  desc.txd = RADAR_DEFAULT_TXD;
  desc.texture = RADAR_DEFAULT_TEXTURE;
  config.regions.push_back(desc);

  std::string error;
  if (!BuildRadarRegions(config, &error))
    BuildVanillaRegion(minX, minY, RADAR_DEFAULT_TILES, RADAR_DEFAULT_TILES);
}

void CRadar::ReloadRegions(void) { LoadRadarRegions(); }

// The pause menu map view: the world point in the middle of the screen and the
// screen pixels one world unit takes. The radar transforms read it, so a blip
// anywhere in the world lands where the map picture puts that place.
static CVector2D MenuMapCenter;
static float MenuMapPixelsPerUnit = 1.0f;

void CRadar::SetMenuMapView(CVector2D center, float pixelsPerUnit) {
  if (pixelsPerUnit <= 0.0f)
    pixelsPerUnit = 1.0f;

  MenuMapCenter = center;
  MenuMapPixelsPerUnit = pixelsPerUnit;

  vec2DRadarOrigin = center;
  // The unit box is the screen, so no blip that is on screen is clamped away.
  m_radarRange = (SCREEN_WIDTH > SCREEN_HEIGHT ? SCREEN_WIDTH : SCREEN_HEIGHT) /
                 (2.0f * pixelsPerUnit);
  cachedSin = 0.0f;
  cachedCos = 1.0f;
}

void CRadar::MenuMapWorldToScreen(CVector2D &out, const CVector2D &in) {
  out.x = SCREEN_WIDTH * 0.5f + (in.x - MenuMapCenter.x) * MenuMapPixelsPerUnit;
  out.y =
      SCREEN_HEIGHT * 0.5f - (in.y - MenuMapCenter.y) * MenuMapPixelsPerUnit;
}

void CRadar::MenuMapScreenToWorld(CVector2D &out, const CVector2D &in) {
  out.x = MenuMapCenter.x + (in.x - SCREEN_WIDTH * 0.5f) / MenuMapPixelsPerUnit;
  out.y =
      MenuMapCenter.y - (in.y - SCREEN_HEIGHT * 0.5f) / MenuMapPixelsPerUnit;
}

CRGBA CRadar::ArrowBlipColour1;
CRGBA CRadar::ArrowBlipColour2;
int16 CRadar::MapLegendCounter;
int16 CRadar::MapLegendList[NUM_MAP_LEGENDS];
#ifdef MAP_ENHANCEMENTS
int CRadar::TargetMarkerId = -1;
CVector CRadar::TargetMarkerPos;
#endif

float CRadar::cachedCos;
float CRadar::cachedSin;

// ---------------------------------------------------------------------------
// Regions, tiles and their pictures
// ---------------------------------------------------------------------------

static bool RegionContains(const sRadarRegion &region, float x, float y) {
  return x >= region.minX && x < region.MaxX() && y >= region.minY &&
         y < region.MaxY();
}

// The region that owns a world point: the highest priority of the ones that
// cover it, and the later definition when two have the same priority.
static int32 RegionIndexAt(float x, float y) {
  int32 best = -1;
  for (size_t i = 0; i < s_radarRegions.size(); i++) {
    if (!RegionContains(s_radarRegions[i], x, y))
      continue;
    if (best < 0 || s_radarRegions[i].priority >= s_radarRegions[best].priority)
      best = (int32)i;
  }
  return best;
}

static float RegionDistanceSq(const sRadarRegion &region, float x, float y) {
  float dx = 0.0f, dy = 0.0f;
  if (x < region.minX)
    dx = region.minX - x;
  else if (x > region.MaxX())
    dx = x - region.MaxX();
  if (y < region.minY)
    dy = region.minY - y;
  else if (y > region.MaxY())
    dy = y - region.MaxY();
  return dx * dx + dy * dy;
}

// What to show for a point that is outside every region: the nearest one, so
// the edge of the map still shows its last tiles.
static int32 NearestRegionIndex(float x, float y) {
  int32 best = -1;
  float bestDist = 0.0f;
  for (size_t i = 0; i < s_radarRegions.size(); i++) {
    float dist = RegionDistanceSq(s_radarRegions[i], x, y);
    if (best < 0 || dist <= bestDist) {
      best = (int32)i;
      bestDist = dist;
    }
  }
  return best;
}

static int32 RegionForPoint(float x, float y) {
  int32 index = RegionIndexAt(x, y);
  return index >= 0 ? index : NearestRegionIndex(x, y);
}

static bool TileInRegion(const sRadarRegion &region, int32 x, int32 y) {
  return x >= 0 && x < region.tilesX && y >= 0 && y < region.tilesY;
}

static int32 TileRowAt(const sRadarRegion &region, float worldY) {
  return (region.tilesY - 1) -
         (int32)Floor((worldY - region.minY) / region.tileSize);
}

static int32 TileColumnAt(const sRadarRegion &region, float worldX) {
  return (int32)Floor((worldX - region.minX) / region.tileSize);
}

// The picture of one tile, or nil while it is not there: a TXD that is not
// loaded yet, a PNG that has not been read, or no source at all.
static RwTexture *TileTexture(sRadarRegion &region, int32 x, int32 y) {
  if (!TileInRegion(region, x, y))
    return nil;

  sRadarTile &tile = region.tiles[x + region.tilesX * y];

  if (tile.kind == RADAR_TILE_PNG) {
    sRadarPng &png = s_radarPngs[tile.png];
    if (png.texture != nil) {
      png.used = s_radarStamp;
      return png.texture;
    }
    return nil;
  }

  if (tile.kind != RADAR_TILE_TXD)
    return nil;

  TxdDef *def = CTxdStore::GetSlot(s_radarTxdSlots[tile.slot]);
  if (def == nil || def->texDict == nil)
    return nil;

  // the region's or the tile's own texture pattern; without one the
  // dictionary's first texture answers, which is what a one-texture radar TXD
  // holds anyway
  if (tile.name >= 0) {
    RwTexture *found =
        def->texDict->find(s_radarTileNames[tile.name].c_str());
    if (found != nil)
      return found;
    if (def->texDict->count() != 1)
      return nil;
  }

  return GetFirstTexture(def->texDict);
}

// Loads one PNG tile. A file that is gone or does not decode is a hole and is
// only complained about once.
static bool LoadRadarPng(int32 index) {
  sRadarPng &png = s_radarPngs[index];
  if (png.texture != nil)
    return true;
  if (png.missing)
    return false;

  // readPNG asserts on a file that is not there, so ask first: a tile a mod
  // left out is a hole in the map, not a crash
  CPFileInfo info;
  if (!CPGetFileInfo(png.path.c_str(), &info)) {
    png.missing = true;
    debug("radar: %s is missing; that tile is sea\n", png.path.c_str());
    return false;
  }

  RwImage *image = RtPNGImageRead(png.path.c_str());
  if (image == nil) {
    png.missing = true;
    debug("radar: %s cannot be decoded; that tile is sea\n",
          png.path.c_str());
    return false;
  }

  RwRaster *raster =
      RwRasterCreate(image->width, image->height, 0,
                     rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
  if (raster == nil) {
    image->destroy();
    png.missing = true;
    debug("radar: no raster for %s\n", png.path.c_str());
    return false;
  }
  RwRasterSetFromImage(raster, image);
  png.texture = RwTextureCreate(raster);
  if (png.texture != nil) {
    RwTextureSetFilterMode(png.texture, rwFILTERLINEAR);
    RwTextureSetAddressing(png.texture, rwTEXTUREADDRESSCLAMP);
    RwTextureSetName(png.texture, "radar_tile");
    png.bytes = (size_t)image->width * image->height * 4;
    s_radarPngBytes += png.bytes;
  }
  image->destroy();

  if (png.texture == nil) {
    RwRasterDestroy(raster);
    png.missing = true;
    return false;
  }
  return true;
}

static void FreeRadarPng(int32 index) {
  sRadarPng &png = s_radarPngs[index];
  if (png.texture == nil)
    return;
  RwTextureDestroy(png.texture);
  png.texture = nil;
  s_radarPngBytes = s_radarPngBytes > png.bytes ? s_radarPngBytes - png.bytes : 0;
  png.bytes = 0;
}

// The PNG budget: before a new picture is read, the least recently wanted one
// that this pass does not need is dropped. A single picture larger than the
// budget is still kept, because half a tile is worse than the last one.
static void MakeRoomForPng(void) {
  const size_t budget = (size_t)RADAR_PNG_BUDGET_MB * 1024 * 1024;
  while (s_radarPngBytes >= budget) {
    int32 oldest = -1;
    for (size_t i = 0; i < s_radarPngs.size(); i++) {
      const sRadarPng &png = s_radarPngs[i];
      if (png.texture == nil || png.wanted == s_radarStamp)
        continue;
      if (oldest < 0 || png.used < s_radarPngs[oldest].used)
        oldest = (int32)i;
    }
    if (oldest < 0)
      return;
    FreeRadarPng(oldest);
  }
}

static void BeginRadarStreaming(void) {
  s_radarStamp++;
  if (s_radarStamp == 0)
    s_radarStamp = 1;
  s_radarLoadBudget = RADAR_PNG_LOADS_PER_PASS;
  s_radarMenuMapWantsTxd = false;
}

// Asks for one tile: its TXD from the streamer, or its PNG read now while this
// pass still has a load allowance.
static void WantRadarTile(sRadarRegion &region, int32 x, int32 y) {
  if (!TileInRegion(region, x, y))
    return;

  sRadarTile &tile = region.tiles[x + region.tilesX * y];

  if (tile.kind == RADAR_TILE_PNG) {
    sRadarPng &png = s_radarPngs[tile.png];
    png.wanted = s_radarStamp;
    png.used = s_radarStamp;
    if (png.texture == nil && !png.missing && s_radarLoadBudget > 0) {
      s_radarLoadBudget--;
      MakeRoomForPng();
      LoadRadarPng(tile.png);
    }
    return;
  }

  if (tile.kind == RADAR_TILE_TXD) {
    s_radarTxdWanted[tile.slot] = s_radarStamp;
    CStreaming::RequestTxd(s_radarTxdSlots[tile.slot],
                           STREAMFLAGS_DONT_REMOVE | STREAMFLAGS_DEPENDENCY);
    if (!CStreaming::HasModelLoaded(s_radarTxdSlots[tile.slot] +
                                    STREAM_OFFSET_TXD))
      s_radarMenuMapWantsTxd = true;
  }
}

// Everything this pass did not ask for goes: the TXDs back to the streamer,
// the PNGs out of memory.
static void EndRadarStreaming(void) {
  // The pause menu map asked for its tiles this frame and the HUD pass runs in
  // the same frame, in either order: while the menu is up nothing is dropped,
  // or the two passes would take each other's tiles away for ever.
  const bool keepAll = FrontEndMenuManager.m_bMenuActive ||
                       CTimer::GetFrameCounter() == s_radarMenuMapFrame;

  if (!keepAll) {
    for (size_t i = 0; i < s_radarTxdSlots.size(); i++) {
      if (s_radarTxdWanted[i] == s_radarStamp)
        continue;
      if (s_radarTxdWanted[i] != 0) {
        CStreaming::RemoveTxd(s_radarTxdSlots[i]);
        s_radarTxdWanted[i] = 0;
      }
    }

    for (size_t i = 0; i < s_radarPngs.size(); i++) {
      if (s_radarPngs[i].wanted == s_radarStamp)
        continue;
      FreeRadarPng((int32)i);
    }
  }
}

// ---------------------------------------------------------------------------
// Sea
// ---------------------------------------------------------------------------

static RwTexture *RadarSeaPicture(void) {
  if (RadarSeaTexture != nil)
    return RadarSeaTexture;
  if (RadarSeaTextureTried || RadarSeaPngPath.empty())
    return nil;

  RadarSeaTextureTried = true;
  CPFileInfo info;
  if (!CPGetFileInfo(RadarSeaPngPath.c_str(), &info)) {
    debug("radar: sea texture %s is missing; using the colour\n",
          RadarSeaPngPath.c_str());
    return nil;
  }

  RwImage *image = RtPNGImageRead(RadarSeaPngPath.c_str());
  if (image == nil) {
    debug("radar: sea texture %s cannot be decoded; using the colour\n",
          RadarSeaPngPath.c_str());
    return nil;
  }

  RwRaster *raster =
      RwRasterCreate(image->width, image->height, 0,
                     rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
  if (raster != nil) {
    RwRasterSetFromImage(raster, image);
    RadarSeaTexture = RwTextureCreate(raster);
    if (RadarSeaTexture != nil) {
      RwTextureSetFilterMode(RadarSeaTexture, rwFILTERLINEAR);
      RwTextureSetAddressing(RadarSeaTexture, rwTEXTUREADDRESSWRAP);
      RwTextureSetName(RadarSeaTexture, "radar_sea");
    } else
      RwRasterDestroy(raster);
  }
  image->destroy();
  return RadarSeaTexture;
}

// The colour and picture of the sea for a world point: the region that owns it
// may bring its own, otherwise the [sea] table does.
static CRGBA SeaColourAt(float x, float y) {
  int32 index = RegionIndexAt(x, y);
  if (index < 0)
    index = NearestRegionIndex(x, y);
  if (index >= 0 && s_radarRegions[index].hasSea)
    return s_radarRegions[index].sea;
  return RadarSeaColour;
}

// One flat-coloured or tiled quad in screen space. `positions` is a convex
// polygon the caller already clipped.
static void DrawSeaPoly(int32 count, const float *positions, const float *uvs,
                        const CRGBA &colour) {
  RwTexture *texture = RadarSeaPicture();
  if (texture != nil)
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(texture));
  else
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);

  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)(colour.a != 255));
  CSprite2d::SetVertices(count, (float *)positions, (float *)uvs, colour);
  RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, CSprite2d::GetVertices(), count);
}

void CRadar::DrawRadarSea(uint8 alpha) {
  if (s_radarRegions.empty())
    return;

  const CRGBA colour = SeaColourAt(vec2DRadarOrigin.x, vec2DRadarOrigin.y);
  CRGBA shaded(colour.r, colour.g, colour.b, alpha);

  // the disc's own square in radar space, so the mask cuts it to the disc
  static const float radarCorners[8] = {-1.0f, -1.0f, 1.0f, -1.0f,
                                        1.0f,  1.0f,  -1.0f, 1.0f};
  float positions[8];
  float uvs[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

  for (int i = 0; i < 4; i++) {
    CVector2D in(radarCorners[i * 2 + 0], radarCorners[i * 2 + 1]);
    CVector2D screen;
    TransformRadarPointToScreenSpace(screen, in);
    positions[i * 2 + 0] = screen.x;
    positions[i * 2 + 1] = screen.y;

    if (RadarSeaTexture != nil) {
      CVector2D world;
      TransformRadarPointToRealWorldSpace(world, in);
      uvs[i * 2 + 0] = world.x / RadarSeaScale;
      uvs[i * 2 + 1] = -world.y / RadarSeaScale;
    }
  }

  // the texture is tiled in the world, so it needs wrapping to reach past 1
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSWRAP);
  DrawSeaPoly(4, positions, uvs, shaded);
}

void CRadar::MenuMapDrawSea(uint8 alpha) {
  const CRGBA colour = SeaColourAt(MenuMapCenter.x, MenuMapCenter.y);
  CRGBA shaded(colour.r, colour.g, colour.b, alpha);

  // the map is 2D over everything else: no depth test, no depth write
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);

  const float screen[8] = {0.0f, 0.0f, SCREEN_WIDTH, 0.0f,
                           SCREEN_WIDTH, SCREEN_HEIGHT, 0.0f, SCREEN_HEIGHT};
  float uvs[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

  if (RadarSeaPicture() != nil)
    for (int i = 0; i < 4; i++) {
      CVector2D world;
      MenuMapScreenToWorld(world,
                           CVector2D(screen[i * 2 + 0], screen[i * 2 + 1]));
      uvs[i * 2 + 0] = world.x / RadarSeaScale;
      uvs[i * 2 + 1] = -world.y / RadarSeaScale;
    }

  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSWRAP);
  DrawSeaPoly(4, screen, uvs, shaded);
}

uint8 CRadar::CalculateBlipAlpha(float dist) {
  if (FrontEndMenuManager.m_bMenuMapActive)
    return 255;

  if (dist <= 1.0f)
    return 255;

  if (dist <= 10.0f)
    return (128.0f * ((dist - 1.0f) / 9.0f)) +
           ((1.0f - (dist - 1.0f) / 9.0f) * 255.0f);

  return 128;
}

void CRadar::ChangeBlipBrightness(int32 i, int32 bright) {
  int index = GetActualBlipArrayIndex(i);
  if (index != -1)
    ms_RadarTrace[index].m_bDim = bright != 1;
}

void CRadar::ChangeBlipColour(int32 i, int32 color) {
  int index = GetActualBlipArrayIndex(i);
  if (index != -1)
    ms_RadarTrace[index].m_nColor = color;
}

void CRadar::ChangeBlipDisplay(int32 i, eBlipDisplay display) {
  int index = GetActualBlipArrayIndex(i);
  if (index != -1)
    ms_RadarTrace[index].m_eBlipDisplay = display;
}

void CRadar::ChangeBlipScale(int32 i, int32 scale) {
  int index = GetActualBlipArrayIndex(i);
  if (index != -1)
    ms_RadarTrace[index].m_wScale = scale;
}

void CRadar::ClearBlip(int32 i) {
  int index = GetActualBlipArrayIndex(i);
  if (index != -1) {
    SetRadarMarkerState(index, false);
    ms_RadarTrace[index].m_bInUse = false;
    ms_RadarTrace[index].m_eBlipType = BLIP_NONE;
    ms_RadarTrace[index].m_eBlipDisplay = BLIP_DISPLAY_NEITHER;
    ms_RadarTrace[index].m_eRadarSprite = RADAR_SPRITE_NONE;
  }
}

void CRadar::ClearBlipForEntity(eBlipType type, int32 id) {
  for (int i = 0; i < NUMRADARBLIPS; i++) {
    if (type == ms_RadarTrace[i].m_eBlipType &&
        id == ms_RadarTrace[i].m_nEntityHandle) {
      SetRadarMarkerState(i, false);
      ms_RadarTrace[i].m_bInUse = false;
      ms_RadarTrace[i].m_eBlipType = BLIP_NONE;
      ms_RadarTrace[i].m_eBlipDisplay = BLIP_DISPLAY_NEITHER;
      ms_RadarTrace[i].m_eRadarSprite = RADAR_SPRITE_NONE;
    }
  };
}

int ClipPolyPlane(const CVector2D *in, int nin, CVector2D *out,
                  CVector *plane) {
  int j;
  int nout;
  int x1, x2;
  float d1, d2, t;

  nout = 0;
  for (j = 0; j < nin; j++) {
    x1 = j;
    x2 = (j + 1) % nin;

    d1 = plane->x * in[x1].x + plane->y * in[x1].y + plane->z;
    d2 = plane->x * in[x2].x + plane->y * in[x2].y + plane->z;
    if (d1 * d2 < 0.0f) {
      t = d1 / (d1 - d2);
      out[nout++] = in[x1] * (1.0f - t) + in[x2] * t;
    }
    if (d2 >= 0.0f)
      out[nout++] = in[x2];
  }
  return nout;
}

int CRadar::ClipRadarPoly(CVector2D *poly, const CVector2D *rect) {
  CVector planes[4] = {CVector(-1.0f, 0.0f, 1.0f), CVector(1.0f, 0.0f, 1.0f),
                       CVector(0.0f, -1.0f, 1.0f), CVector(0.0f, 1.0f, 1.0f)};
  CVector2D tmp[8];
  int n;
  if (n = ClipPolyPlane(rect, 4, tmp, &planes[0]), n == 0)
    return 0;
  if (n = ClipPolyPlane(tmp, n, poly, &planes[1]), n == 0)
    return 0;
  if (n = ClipPolyPlane(poly, n, tmp, &planes[2]), n == 0)
    return 0;
  if (n = ClipPolyPlane(tmp, n, poly, &planes[3]), n == 0)
    return 0;
  return n;
}

bool CRadar::DisplayThisBlip(int32 counter) {
  switch (ms_RadarTrace[counter].m_eRadarSprite) {
  case RADAR_SPRITE_SPRAY:
  case RADAR_SPRITE_GUN:
    return true;
  default:
    return false;
  }
}

void CRadar::Draw3dMarkers() {
  for (int i = 0; i < NUMRADARBLIPS; i++) {
    if (ms_RadarTrace[i].m_bInUse) {
      switch (ms_RadarTrace[i].m_eBlipType) {
      case BLIP_CAR: {
        CEntity *entity =
            CPools::GetVehiclePool()->GetAt(ms_RadarTrace[i].m_nEntityHandle);
        if (ms_RadarTrace[i].m_eBlipDisplay == BLIP_DISPLAY_BOTH ||
            ms_RadarTrace[i].m_eBlipDisplay == BLIP_DISPLAY_MARKER_ONLY) {
          CVector pos = entity->GetPosition();
          pos.z += 1.2f * CModelInfo::GetColModel(entity->GetModelIndex())
                              ->boundingBox.max.z +
                   2.5f;
          C3dMarkers::PlaceMarker(
              i | (ms_RadarTrace[i].m_BlipIndex << 16), MARKERTYPE_ARROW, pos,
              2.5f, CARBLIP_MARKER_COLOR_R, CARBLIP_MARKER_COLOR_G,
              CARBLIP_MARKER_COLOR_B, CARBLIP_MARKER_COLOR_A, 1024, 0.2f, 5);
        }
        break;
      }
      case BLIP_CHAR: {
        CEntity *entity =
            CPools::GetPedPool()->GetAt(ms_RadarTrace[i].m_nEntityHandle);
        if (entity != nil) {
          if (((CPed *)entity)->InVehicle())
            entity = ((CPed *)entity)->m_pMyVehicle;
        }
        if (ms_RadarTrace[i].m_eBlipDisplay == BLIP_DISPLAY_BOTH ||
            ms_RadarTrace[i].m_eBlipDisplay == BLIP_DISPLAY_MARKER_ONLY) {
          CVector pos = entity->GetPosition();
          pos.z += 3.0f;
          C3dMarkers::PlaceMarker(
              i | (ms_RadarTrace[i].m_BlipIndex << 16), MARKERTYPE_ARROW, pos,
              1.5f, CHARBLIP_MARKER_COLOR_R, CHARBLIP_MARKER_COLOR_G,
              CHARBLIP_MARKER_COLOR_B, CHARBLIP_MARKER_COLOR_A, 1024, 0.2f, 5);
        }
        break;
      }
      case BLIP_OBJECT: {
        CEntity *entity =
            CPools::GetObjectPool()->GetAt(ms_RadarTrace[i].m_nEntityHandle);
        if (ms_RadarTrace[i].m_eBlipDisplay == BLIP_DISPLAY_BOTH ||
            ms_RadarTrace[i].m_eBlipDisplay == BLIP_DISPLAY_MARKER_ONLY) {
          CVector pos = entity->GetPosition();
          pos.z += CModelInfo::GetColModel(entity->GetModelIndex())
                       ->boundingBox.max.z +
                   1.0f + 1.0f;
          C3dMarkers::PlaceMarker(
              i | (ms_RadarTrace[i].m_BlipIndex << 16), MARKERTYPE_ARROW, pos,
              1.0f, OBJECTBLIP_MARKER_COLOR_R, OBJECTBLIP_MARKER_COLOR_G,
              OBJECTBLIP_MARKER_COLOR_B, OBJECTBLIP_MARKER_COLOR_A, 1024, 0.2f,
              5);
        }
        break;
      }
      case BLIP_COORD:
        break;
      case BLIP_CONTACT_POINT:
        if (!CTheScripts::IsPlayerOnAMission()) {
          if (ms_RadarTrace[i].m_eBlipDisplay == BLIP_DISPLAY_BOTH ||
              ms_RadarTrace[i].m_eBlipDisplay == BLIP_DISPLAY_MARKER_ONLY)
            C3dMarkers::PlaceMarkerSet(
                i | (ms_RadarTrace[i].m_BlipIndex << 16), MARKERTYPE_CYLINDER,
                ms_RadarTrace[i].m_vecPos, 2.0f, COORDBLIP_MARKER_COLOR_R,
                COORDBLIP_MARKER_COLOR_G, COORDBLIP_MARKER_COLOR_B,
                COORDBLIP_MARKER_COLOR_A, 2048, 0.2f, 0);
        }
        break;
      }
    }
  }
}

void CRadar::DrawBlips() {
  if (!TheCamera.m_WideScreenOn && CHud::m_Wants_To_Draw_Hud) {
#ifdef SECUROM
    extern uint8 roadBlocksPirateCheck;
    if (roadBlocksPirateCheck == 2)
      return;
#endif
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);

    CVector2D out;
    CVector2D in = CVector2D(0.0f, 0.0f);
    TransformRadarPointToScreenSpace(out, in);

    if (!FrontEndMenuManager.m_bMenuMapActive) {
      float angle;
      if (TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_TOPDOWN)
        angle = PI + FindPlayerHeading();
#ifdef FIX_BUGS
      else if (TheCamera.GetLookDirection() != LOOKING_FORWARD)
        angle =
            FindPlayerHeading() -
            (PI + (TheCamera.Cams[TheCamera.ActiveCam]
                       .CamTargetEntity->GetPosition() -
                   TheCamera.Cams[TheCamera.ActiveCam].SourceBeforeLookBehind)
                      .Heading());
#endif
      else
        angle = FindPlayerHeading() - (PI + TheCamera.GetForward().Heading());

      DrawRotatingRadarSprite(&CentreSprite, out.x, out.y, angle, 255);

      CVector2D vec2d;
      vec2d.x = vec2DRadarOrigin.x;
      vec2d.y = M_SQRT2 * m_radarRange + vec2DRadarOrigin.y;
      TransformRealWorldPointToRadarSpace(in, vec2d);
      LimitRadarPoint(in);
      TransformRadarPointToScreenSpace(out, in);
      DrawRadarSprite(RADAR_SPRITE_NORTH, out.x, out.y, 255);
    }

    for (int blipId = 0; blipId < NUMRADARBLIPS; blipId++) {
      if (!ms_RadarTrace[blipId].m_bInUse)
        continue;

      switch (ms_RadarTrace[blipId].m_eBlipType) {
      case BLIP_CAR:
      case BLIP_CHAR:
      case BLIP_OBJECT:
        if (ms_RadarTrace[blipId].m_eRadarSprite == RADAR_SPRITE_PROPERTY &&
            (!CTheScripts::bPlayerIsInTheStatium ||
             !FrontEndMenuManager.m_bMenuMapActive))
          DrawEntityBlip(blipId);

        break;
      case BLIP_COORD:
      case BLIP_CONTACT_POINT:
        if (ms_RadarTrace[blipId].m_eRadarSprite == RADAR_SPRITE_PHONE &&
            (!CTheScripts::bPlayerIsInTheStatium ||
             !FrontEndMenuManager.m_bMenuMapActive))
          DrawCoordBlip(blipId);

        break;
      default:
        break;
      }
    }

    // New in VC: Always draw Hardware/gun/pay'n spray/save blips
    for (int blipId = 0; blipId < NUMRADARBLIPS; blipId++) {
      if (!ms_RadarTrace[blipId].m_bInUse)
        continue;

      if (ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_SAVE &&
          ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_HARDWARE &&
          ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_SPRAY &&
          ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_GUN)
        continue;

      switch (ms_RadarTrace[blipId].m_eBlipType) {
      case BLIP_CAR:
      case BLIP_CHAR:
      case BLIP_OBJECT:
        if (!CTheScripts::bPlayerIsInTheStatium ||
            !FrontEndMenuManager.m_bMenuMapActive)
          DrawEntityBlip(blipId);

        break;
      case BLIP_COORD:
      case BLIP_CONTACT_POINT:
        if (!CTheScripts::bPlayerIsInTheStatium ||
            !FrontEndMenuManager.m_bMenuMapActive)
          DrawCoordBlip(blipId);

        break;
      default:
        break;
      }
    }

    for (int blipId = 0; blipId < NUMRADARBLIPS; blipId++) {
      if (!ms_RadarTrace[blipId].m_bInUse)
        continue;

      switch (ms_RadarTrace[blipId].m_eBlipType) {
      case BLIP_CAR:
      case BLIP_CHAR:
      case BLIP_OBJECT:
        if (ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_SAVE &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_HARDWARE &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_SPRAY &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_PROPERTY &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_GUN &&
            (!CTheScripts::bPlayerIsInTheStatium ||
             !FrontEndMenuManager.m_bMenuMapActive))

          DrawEntityBlip(blipId);
        break;
      default:
        break;
      }
    }
    for (int blipId = 0; blipId < NUMRADARBLIPS; blipId++) {
      if (!ms_RadarTrace[blipId].m_bInUse)
        continue;

      switch (ms_RadarTrace[blipId].m_eBlipType) {
      case BLIP_COORD:
      case BLIP_CONTACT_POINT:
        if (ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_SAVE &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_HARDWARE &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_SPRAY &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_PROPERTY &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_GUN &&
            ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_PHONE &&
            (!CTheScripts::bPlayerIsInTheStatium ||
             !FrontEndMenuManager.m_bMenuMapActive))

          DrawCoordBlip(blipId);
        break;
      default:
        break;
      }
    }
    if (FrontEndMenuManager.m_bMenuMapActive) {
      CVector2D in, out;
      if (!CTheScripts::bPlayerIsInTheStatium)
        TransformRealWorldPointToRadarSpace(
            in, FindPlayerCentreOfWorld_NoSniperShift());
      else
        TransformRealWorldPointToRadarSpace(in, CVector2D(-1302.5f, 1332.8f));

      LimitRadarPoint(in);
      TransformRadarPointToScreenSpace(out, in);
      DrawYouAreHereSprite(out.x, out.y);
    }
  }
}

void CRadar::DrawMap() {
  if (!TheCamera.m_WideScreenOn && CHud::m_Wants_To_Draw_Hud) {
    CalculateCachedSinCos();
    if (FindPlayerVehicle()) {
      float speed = FindPlayerSpeed().Magnitude();
      if (speed < RADAR_MIN_SPEED)
        m_radarRange = RADAR_MIN_RANGE;
      else if (speed < RADAR_MAX_SPEED)
        m_radarRange = (speed - RADAR_MIN_SPEED) /
                           (RADAR_MAX_SPEED - RADAR_MIN_SPEED) *
                           (RADAR_MAX_RANGE - RADAR_MIN_RANGE) +
                       RADAR_MIN_RANGE;
      else
        m_radarRange = RADAR_MAX_RANGE;
    } else
      m_radarRange = RADAR_MIN_RANGE;

    vec2DRadarOrigin = CVector2D(FindPlayerCentreOfWorld_NoSniperShift());
    if (FrontEndMenuManager.m_PrefsRadarMode != 1)
      DrawRadarMap();
  }
}

void CRadar::DrawRadarMap() {
  DrawRadarMask();

  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEFLAT);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATETEXTUREPERSPECTIVE, (void *)FALSE);

  // the sea first, so a tile that is not there is water and not a hole
  DrawRadarSea(255);

  // the sea anchors its picture in the world and wraps it; the tiles want
  // their own edge clamped
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);

  BeginRadarStreaming();

  const int32 regionIndex = RegionForPoint(vec2DRadarOrigin.x, vec2DRadarOrigin.y);
  if (regionIndex >= 0) {
    sRadarRegion &region = s_radarRegions[regionIndex];

    // The square the radar draws is m_radarRange units from the middle to its
    // corner, so one tile each way is the least that covers it. The count grows
    // with the range and shrinks with the tile size; with Vice City's numbers
    // it is the 3x3 the game always streamed.
    const int32 margin =
        Max(1, (int32)Ceil(m_radarRange * M_SQRT2 / region.tileSize));
    const int32 centreX = TileColumnAt(region, vec2DRadarOrigin.x);
    const int32 centreY = TileRowAt(region, vec2DRadarOrigin.y);

    for (int32 y = centreY - margin; y <= centreY + margin; y++)
      for (int32 x = centreX - margin; x <= centreX + margin; x++) {
        if (!TileInRegion(region, x, y))
          continue;
        WantRadarTile(region, x, y);
        DrawRadarSection(regionIndex, x, y);
      }
  }

  EndRadarStreaming();
}

void CRadar::DrawRadarMask() {
  CVector2D corners[4] = {CVector2D(1.0f, -1.0f), CVector2D(1.0f, 1.0f),
                          CVector2D(-1.0f, 1.0f), CVector2D(-1.0, -1.0f)};

  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)nil);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEFLAT);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDZERO);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);

  CVector2D out[8];
  CVector2D in;

  // Draw the shape we want to mask out from the radar in four segments
  for (int i = 0; i < 4; i++) {
    // First point is always the corner itself
    in.x = corners[i].x;
    in.y = corners[i].y;
    TransformRadarPointToScreenSpace(out[0], in);

    // Then generate a quarter of the circle
    for (int j = 0; j < 7; j++) {
      in.x = corners[i].x * Cos(j * (PI / 2.0f / 6.0f));
      in.y = corners[i].y * Sin(j * (PI / 2.0f / 6.0f));
      TransformRadarPointToScreenSpace(out[j + 1], in);
    };

    CSprite2d::SetMaskVertices(8, (float *)out);
    RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, CSprite2d::GetVertices(), 8);
  }
}

void CRadar::DrawRadarSection(int32 regionIndex, int32 x, int32 y) {
  if (regionIndex < 0 || regionIndex >= (int32)s_radarRegions.size())
    return;

  sRadarRegion &region = s_radarRegions[regionIndex];
  if (!TileInRegion(region, x, y))
    return;

  RwTexture *texture = TileTexture(region, x, y);
  if (texture == nil && !CTheScripts::bPlayerIsInTheStatium)
    return;

  float rect[4];
  region.TileRect(x, y, rect);

  CVector2D worldPoly[8];
  CVector2D radarCorners[4];
  CVector2D radarPoly[8];
  CVector2D texCoords[8];
  CVector2D screenPoly[8];

  // bottom left, bottom right, top right, top left
  worldPoly[0] = CVector2D(rect[0], rect[1]);
  worldPoly[1] = CVector2D(rect[2], rect[1]);
  worldPoly[2] = CVector2D(rect[2], rect[3]);
  worldPoly[3] = CVector2D(rect[0], rect[3]);

  for (int i = 0; i < 4; i++)
    TransformRealWorldPointToRadarSpace(radarCorners[i], worldPoly[i]);

  int numVertices = ClipRadarPoly(radarPoly, radarCorners);
  if (numVertices < 3)
    return;

  for (int i = 0; i < numVertices; i++) {
    TransformRadarPointToRealWorldSpace(worldPoly[i], radarPoly[i]);
    // the tile's own picture, 0..1 from its north-west corner
    texCoords[i].x = (worldPoly[i].x - rect[0]) / region.tileSize;
    texCoords[i].y = (rect[3] - worldPoly[i].y) / region.tileSize;
    TransformRadarPointToScreenSpace(screenPoly[i], radarPoly[i]);
  }

  if (CTheScripts::bPlayerIsInTheStatium) {
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
    CSprite2d::SetVertices(numVertices, (float *)screenPoly, (float *)texCoords,
                           CRGBA(204, 204, 204, 255));
  } else {
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(texture));
    CSprite2d::SetVertices(numVertices, (float *)screenPoly, (float *)texCoords,
                           CRGBA(255, 255, 255, 255));
  }

  RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, CSprite2d::GetVertices(),
                        numVertices);
}

// Signed distance to one edge of the screen; positive is inside.
static float ScreenEdgeDistance(const CVector2D &point, int32 edge) {
  switch (edge) {
  case 0:
    return point.x;
  case 1:
    return SCREEN_WIDTH - point.x;
  case 2:
    return point.y;
  default:
    return SCREEN_HEIGHT - point.y;
  }
}

// Sutherland-Hodgman against the screen rectangle, carrying the texture
// coordinate with every vertex.
static int32 ClipPolyToScreen(CVector2D *poly, CVector2D *uv, int32 count) {
  CVector2D work[12];
  CVector2D workUV[12];

  for (int32 edge = 0; edge < 4; edge++) {
    const int32 in = count;
    int32 out = 0;

    for (int32 i = 0; i < in; i++) {
      work[i] = poly[i];
      workUV[i] = uv[i];
    }

    for (int32 i = 0; i < in; i++) {
      const int32 next = (i + 1) % in;
      const float d1 = ScreenEdgeDistance(work[i], edge);
      const float d2 = ScreenEdgeDistance(work[next], edge);

      if (d1 >= 0.0f && d2 >= 0.0f) {
        poly[out] = work[next];
        uv[out] = workUV[next];
        out++;
        continue;
      }
      if (d1 < 0.0f && d2 < 0.0f)
        continue;

      // one end inside: the crossing belongs to the clipped polygon
      const float t = d1 / (d1 - d2);
      poly[out] = work[i] * (1.0f - t) + work[next] * t;
      uv[out] = workUV[i] * (1.0f - t) + workUV[next] * t;
      out++;

      if (d2 >= 0.0f) {
        poly[out] = work[next];
        uv[out] = workUV[next];
        out++;
      }
      if (out >= 11)
        break;
    }

    count = out;
    if (count < 3)
      return count;
  }
  return count;
}

// One tile of the pause menu map: at the picture's offset, cut to the screen.
static void DrawMenuMapTile(sRadarRegion &region, int32 x, int32 y,
                            float offsetX, float offsetY, uint8 alpha) {
  RwTexture *texture = TileTexture(region, x, y);
  if (texture == nil)
    return;

  float rect[4];
  region.TileRect(x, y, rect);

  CVector2D screen[12];
  CVector2D uv[12];

  const CVector2D corners[4] = {
      CVector2D(rect[0] + offsetX, rect[1] + offsetY),
      CVector2D(rect[2] + offsetX, rect[1] + offsetY),
      CVector2D(rect[2] + offsetX, rect[3] + offsetY),
      CVector2D(rect[0] + offsetX, rect[3] + offsetY),
  };

  for (int i = 0; i < 4; i++) {
    CRadar::MenuMapWorldToScreen(screen[i], corners[i]);
    // the picture is the tile's own, wherever this copy of it sits
    uv[i].x = (corners[i].x - offsetX - rect[0]) / region.tileSize;
    uv[i].y = (rect[3] - (corners[i].y - offsetY)) / region.tileSize;
  }

  const int32 count = ClipPolyToScreen(screen, uv, 4);
  if (count < 3)
    return;

  float positions[24];
  float texCoords[24];
  for (int32 i = 0; i < count; i++) {
    positions[i * 2 + 0] = screen[i].x;
    positions[i * 2 + 1] = screen[i].y;
    texCoords[i * 2 + 0] = uv[i].x;
    texCoords[i * 2 + 1] = uv[i].y;
  }

  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(texture));
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)(alpha != 255));
  CSprite2d::SetVertices(count, positions, texCoords,
                         CRGBA(255, 255, 255, alpha));
  RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, CSprite2d::GetVertices(), count);
}

void CRadar::MenuMapStreamBegin(void) { BeginRadarStreaming(); }

void CRadar::MenuMapStreamEnd(void) {
  EndRadarStreaming();
  s_radarMenuMapFrame = CTimer::GetFrameCounter();

  // The streamer does nothing while the game is paused, and the pause menu map
  // is exactly when it is paused: a tile that is not already in memory would
  // never arrive, so a large region would stay half empty. The load itself is
  // asked for here and done in the logic tick (MenuMapServiceLoading), not
  // inside the frame being drawn.
  s_radarMenuMapNeedsLoad = s_radarMenuMapWantsTxd;
}

// Called once per logic tick, after the mod loader: the pause menu map cannot
// rely on the streamer while the game is paused, so the tiles it asked for are
// loaded here, a few times a second at most so a tile that cannot load at all
// does not stall every frame. The frame counter is used rather than the clock,
// which is what pausing stops.
void CRadar::MenuMapServiceLoading(void) {
  if (!s_radarMenuMapNeedsLoad)
    return;

  static uint32 lastLoadFrame;
  s_radarMenuMapNeedsLoad = false;
  if (CTimer::GetFrameCounter() - lastLoadFrame < 6)
    return;

  lastLoadFrame = CTimer::GetFrameCounter();
  CStreaming::LoadAllRequestedModels(false);
}

void CRadar::MenuMapDrawTiles(float offsetX, float offsetY, uint8 alpha) {
  if (MenuMapPixelsPerUnit <= 0.0f)
    return;

  // the world the screen shows, so only the tiles that can be seen are
  // requested from streaming
  const float halfX = SCREEN_WIDTH * 0.5f / MenuMapPixelsPerUnit;
  const float halfY = SCREEN_HEIGHT * 0.5f / MenuMapPixelsPerUnit;
  const float viewMinX = MenuMapCenter.x - halfX - offsetX;
  const float viewMaxX = MenuMapCenter.x + halfX - offsetX;
  const float viewMinY = MenuMapCenter.y - halfY - offsetY;
  const float viewMaxY = MenuMapCenter.y + halfY - offsetY;

  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEFLAT);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATETEXTUREPERSPECTIVE, (void *)FALSE);

  // Every region the view touches, the highest priority drawn last so it is
  // the one on top where two of them overlap.
  std::vector<int32> order;
  for (size_t i = 0; i < s_radarRegions.size(); i++) {
    const sRadarRegion &region = s_radarRegions[i];
    if (viewMaxX <= region.minX || viewMinX >= region.MaxX() ||
        viewMaxY <= region.minY || viewMinY >= region.MaxY())
      continue;
    order.push_back((int32)i);
  }
  std::stable_sort(order.begin(), order.end(),
                   [](int32 a, int32 b) {
                     return s_radarRegions[a].priority <
                            s_radarRegions[b].priority;
                   });

  for (size_t o = 0; o < order.size(); o++) {
    sRadarRegion &region = s_radarRegions[order[o]];

    int32 x0 = TileColumnAt(region, viewMinX);
    int32 x1 = TileColumnAt(region, viewMaxX);
    int32 y0 = TileRowAt(region, viewMaxY);
    int32 y1 = TileRowAt(region, viewMinY);

    x0 = Max(x0, 0);
    y0 = Max(y0, 0);
    x1 = Min(x1, region.tilesX - 1);
    y1 = Min(y1, region.tilesY - 1);

    for (int32 y = y0; y <= y1; y++)
      for (int32 x = x0; x <= x1; x++) {
        WantRadarTile(region, x, y);
        DrawMenuMapTile(region, x, y, offsetX, offsetY, alpha);
      }
  }
}

void CRadar::DrawRadarSprite(uint16 sprite, float x, float y, uint8 alpha) {
#ifdef MAP_ENHANCEMENTS
  if (sprite == RADAR_SPRITE_WAYPOINT)
    alpha = 255;
#endif
  RadarSprites[sprite]->Draw(
      CRect(x - SCREEN_SCALE_X(8.0f), y - SCREEN_SCALE_Y(8.0f),
            x + SCREEN_SCALE_X(8.0f), y + SCREEN_SCALE_Y(8.0f)),
      CRGBA(255, 255, 255, alpha));

  if (FrontEndMenuManager.m_bMenuMapActive) {
    bool alreadyThere = false;
    for (int i = 0; i < NUM_MAP_LEGENDS; i++) {
      if (MapLegendList[i] == sprite)
        alreadyThere = true;
    }
    if (!alreadyThere) {
      MapLegendList[MapLegendCounter] = sprite;
      MapLegendCounter++;
    }
  }
}

void CRadar::DrawRotatingRadarSprite(CSprite2d *sprite, float x, float y,
                                     float angle, int32 alpha) {
  CVector curPosn[4];
  const float sizeX = SCREEN_SCALE_X(8.0f);
  const float correctedAngle = angle - PI / 4.f;
  const float sizeY = SCREEN_SCALE_Y(8.0f);

  for (uint32 i = 0; i < 4; i++) {
    const float cornerAngle = i * HALFPI + correctedAngle;
    curPosn[i].x =
        x + (0.0f * Cos(cornerAngle) + 1.0f * Sin(cornerAngle)) * sizeX;
    curPosn[i].y =
        y - (0.0f * Sin(cornerAngle) - 1.0f * Cos(cornerAngle)) * sizeY;
  }

  sprite->Draw(curPosn[3].x, curPosn[3].y, curPosn[2].x, curPosn[2].y,
               curPosn[0].x, curPosn[0].y, curPosn[1].x, curPosn[1].y,
               CRGBA(255, 255, 255, alpha));
}

int32 CRadar::GetActualBlipArrayIndex(int32 i) {
  if (i == -1)
    return -1;
  else if ((i & 0xFFFF0000) >> 16 != ms_RadarTrace[(uint16)i].m_BlipIndex)
    return -1;
  else
    return (uint16)i;
}

int32 CRadar::GetNewUniqueBlipIndex(int32 i) {
  if (ms_RadarTrace[i].m_BlipIndex >= UINT16_MAX - 1)
    ms_RadarTrace[i].m_BlipIndex = 1;
  else
    ms_RadarTrace[i].m_BlipIndex++;
  return i | (ms_RadarTrace[i].m_BlipIndex << 16);
}

uint32 CRadar::GetRadarTraceColour(uint32 color, bool bright) {
  uint32 c;
  switch (color) {
  case RADAR_TRACE_RED:
    if (bright)
      c = 0x712B49FF;
    else
      c = 0x7F0000FF;
    break;
  case RADAR_TRACE_GREEN:
    if (bright)
      c = 0x5FA06AFF;
    else
      c = 0x007F00FF;
    break;
  case RADAR_TRACE_LIGHT_BLUE:
    if (bright)
      c = 0x80A7F3FF;
    else
      c = 0x00007FFF;
    break;
  case RADAR_TRACE_GRAY:
    if (bright)
      c = 0xE1E1E1FF;
    else
      c = 0x7F7F7FFF;
    break;
  case RADAR_TRACE_YELLOW:
    if (bright)
      c = 0xFFFF00FF;
    else
      c = 0x7F7F00FF;
    break;
  case RADAR_TRACE_MAGENTA:
    if (bright)
      c = 0xFF00FFFF;
    else
      c = 0x7F007FFF;
    break;
  case RADAR_TRACE_CYAN:
    if (bright)
      c = 0x00FFFFFF;
    else
      c = 0x007F7FFF;
    break;
  default:
    c = color;
    break;
  };
  return c;
}

void CRadar::Initialise() {
#ifdef MAP_ENHANCEMENTS
  TargetMarkerId = -1;
#endif
  for (int i = 0; i < NUMRADARBLIPS; i++) {
    ms_RadarTrace[i].m_BlipIndex = 1;
    SetRadarMarkerState(i, false);
    ms_RadarTrace[i].m_bInUse = false;
    ms_RadarTrace[i].m_bShortRange = false;
    ms_RadarTrace[i].m_eBlipType = BLIP_NONE;
    ms_RadarTrace[i].m_eBlipDisplay = BLIP_DISPLAY_NEITHER;
    ms_RadarTrace[i].m_eRadarSprite = RADAR_SPRITE_NONE;
  }

  m_radarRange = 350.0f;
  // the grid and its pictures come from data/radar.toml, or from the built-in
  // Vice City region when there is no file
  LoadRadarRegions();
}

float CRadar::LimitRadarPoint(CVector2D &point) {
  float dist, invdist;

  dist = point.Magnitude();

  if (FrontEndMenuManager.m_bMenuMapActive)
    return dist;

  if (dist > 1.0f) {
    invdist = 1.0f / dist;
    point.x *= invdist;
    point.y *= invdist;
  }
  return dist;
}

void CRadar::LoadTextures() {
  CTxdStore::PushCurrentTxd();
  CTxdStore::SetCurrentTxd(CTxdStore::FindTxdSlot("hud"));
  CentreSprite.SetTexture("radar_centre");
  MapHereSprite.SetTexture("arrow");
  NorthSprite.SetTexture("radar_north");
  AverySprite.SetTexture("radar_avery");
  BikerSprite.SetTexture("radar_biker");
  CortezSprite.SetTexture("radar_cortez");
  DiazSprite.SetTexture("radar_diaz");
  KentSprite.SetTexture("radar_kent");
  LawyerSprite.SetTexture("radar_lawyer");
  PhilSprite.SetTexture("radar_phil");
  BikersSprite.SetTexture("bikers");
  BoatyardSprite.SetTexture("boatyard");
  MalibuClubSprite.SetTexture("club");
  CubansSprite.SetTexture("cubans");
  FilmSprite.SetTexture("filmstudio");
  GunSprite.SetTexture("gun");
  HaitiansSprite.SetTexture("haitians");
  HardwareSprite.SetTexture("hardware");
  SaveHouseSprite.SetTexture("radar_save");
  StripSprite.SetTexture("radar_strip");
  IceSprite.SetTexture("icecream");
  KCabsSprite.SetTexture("kcabs");
  LovefistSprite.SetTexture("lovefist");
  PrintworksSprite.SetTexture("printworks");
  PropertySprite.SetTexture("property");
  SunYardSprite.SetTexture("SunYard");
  SpraySprite.SetTexture("spray");
  TShirtSprite.SetTexture("tshirt");
  TommySprite.SetTexture("tommy");
  PhoneSprite.SetTexture("phone");
  RadioWildstyleSprite.SetTexture("RWildstyle");
  RadioFlashSprite.SetTexture("RFlash");
  RadioKChatSprite.SetTexture("RKchat");
  RadioFeverSprite.SetTexture("RFever");
  RadioVRockSprite.SetTexture("RVRock");
  RadioVCPRSprite.SetTexture("RVCPR");
  RadioEspantosoSprite.SetTexture("REspantoso");
  RadioEmotionSprite.SetTexture("REmotion");
  RadioWaveSprite.SetTexture("RWave");
#ifdef MAP_ENHANCEMENTS
  WaypointSprite.SetTexture("radar_waypoint");
  if (!WaypointSprite.m_pTexture) {
    // create the texture if it's missing in TXD
#define WAYPOINT_R (255)
#define WAYPOINT_G (72)
#define WAYPOINT_B (77)

    RwRaster *raster =
        RwRasterCreate(16, 16, 0, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);

    RwUInt32 *pixels = (RwUInt32 *)RwRasterLock(raster, 0, rwRASTERLOCKWRITE);
    for (int x = 0; x < 16; x++)
      for (int y = 0; y < 16; y++) {
        int x2 = x < 8 ? x : 7 - (x & 7);
        int y2 = y < 8 ? y : 7 - (y & 7);
        if ((y2 >= 4 && x2 >= 4)   // square in the center is transparent
            || (x2 < 2 && y2 == 0) // two pixels on each side of first/last line
                                   // are transparent
            || (x2 < 1 && y2 == 1)) // one pixel on each side of second to
                                    // first/last line is transparent
          pixels[x + y * 16] = 0;
        else if ((x2 == 2 && y2 >= 2) ||
                 (y2 == 2 && x2 >= 2)) // colored square inside
#ifdef RW_GL3
          pixels[x + y * 16] =
              WAYPOINT_R | (WAYPOINT_G << 8) | (WAYPOINT_B << 16) | (255 << 24);
#else
          pixels[x + y * 16] =
              WAYPOINT_B | (WAYPOINT_G << 8) | (WAYPOINT_R << 16) | (255 << 24);
#endif
        else
          pixels[x + y * 16] = 0xFF000000; // black
      }
    RwRasterUnlock(raster);
    WaypointSprite.m_pTexture = RwTextureCreate(raster);
    RwTextureSetFilterMode(WaypointSprite.m_pTexture, rwFILTERLINEAR);
#undef WAYPOINT_R
#undef WAYPOINT_G
#undef WAYPOINT_B
  }
#endif
  CTxdStore::PopCurrentTxd();
}

void CRadar::RemoveRadarSections() {
  // the grid stays; every TXD request and every PNG picture goes
  for (size_t i = 0; i < s_radarTxdSlots.size(); i++) {
    if (s_radarTxdWanted[i] != 0) {
      CStreaming::RemoveTxd(s_radarTxdSlots[i]);
      s_radarTxdWanted[i] = 0;
    }
  }
  FreeRadarPngs();
}

void CRadar::SetBlipSprite(int32 i, int32 icon) {
  int index = CRadar::GetActualBlipArrayIndex(i);
  if (index != -1) {
    ms_RadarTrace[index].m_eRadarSprite = icon;
  }
}

int CRadar::SetCoordBlip(eBlipType type, CVector pos, uint32 color,
                         eBlipDisplay display) {
  int nextBlip;
  for (nextBlip = 0; nextBlip < NUMRADARBLIPS; nextBlip++) {
    if (!ms_RadarTrace[nextBlip].m_bInUse)
      break;
  }
#ifdef FIX_BUGS
  if (nextBlip == NUMRADARBLIPS)
    return -1;
#endif
  ms_RadarTrace[nextBlip].m_eBlipType = type;
  ms_RadarTrace[nextBlip].m_nColor = RADAR_TRACE_MAGENTA;
  ms_RadarTrace[nextBlip].m_bDim = true;
  ms_RadarTrace[nextBlip].m_bInUse = true;
  ms_RadarTrace[nextBlip].m_bShortRange = false;
  ms_RadarTrace[nextBlip].m_Radius = 1.0f;
  ms_RadarTrace[nextBlip].m_vec2DPos = pos;
  ms_RadarTrace[nextBlip].m_vecPos = pos;
  ms_RadarTrace[nextBlip].m_nEntityHandle = 0;
  ms_RadarTrace[nextBlip].m_wScale = 1;
  ms_RadarTrace[nextBlip].m_eBlipDisplay = display;
  ms_RadarTrace[nextBlip].m_eRadarSprite = RADAR_SPRITE_NONE;
  return CRadar::GetNewUniqueBlipIndex(nextBlip);
}

int CRadar::SetShortRangeCoordBlip(eBlipType type, CVector pos, uint32 color,
                                   eBlipDisplay display) {
  int index = SetCoordBlip(type, pos, color, display);
  if (index == -1)
    return -1;
  ms_RadarTrace[GetActualBlipArrayIndex(index)].m_bShortRange = true;
  return index;
}

int CRadar::SetEntityBlip(eBlipType type, int32 handle, uint32 color,
                          eBlipDisplay display) {
  int nextBlip;
  for (nextBlip = 0; nextBlip < NUMRADARBLIPS; nextBlip++) {
    if (!ms_RadarTrace[nextBlip].m_bInUse)
      break;
  }
#ifdef FIX_BUGS
  if (nextBlip == NUMRADARBLIPS)
    return -1;
#endif
  ms_RadarTrace[nextBlip].m_eBlipType = type;
  ms_RadarTrace[nextBlip].m_nColor = RADAR_TRACE_YELLOW;
  ms_RadarTrace[nextBlip].m_bDim = true;
  ms_RadarTrace[nextBlip].m_bInUse = true;
  ms_RadarTrace[nextBlip].m_bShortRange = false;
  ms_RadarTrace[nextBlip].m_Radius = 1.0f;
  ms_RadarTrace[nextBlip].m_nEntityHandle = handle;
  ms_RadarTrace[nextBlip].m_wScale = 1;
  ms_RadarTrace[nextBlip].m_eBlipDisplay = display;
  ms_RadarTrace[nextBlip].m_eRadarSprite = RADAR_SPRITE_NONE;
  return GetNewUniqueBlipIndex(nextBlip);
}

void CRadar::SetRadarMarkerState(int32 counter, bool flag) {
  CEntity *e;
  switch (ms_RadarTrace[counter].m_eBlipType) {
  case BLIP_CAR:
    e = CPools::GetVehiclePool()->GetAt(ms_RadarTrace[counter].m_nEntityHandle);
    break;
  case BLIP_CHAR:
    e = CPools::GetPedPool()->GetAt(ms_RadarTrace[counter].m_nEntityHandle);
    break;
  case BLIP_OBJECT:
    e = CPools::GetObjectPool()->GetAt(ms_RadarTrace[counter].m_nEntityHandle);
    break;
  default:
    return;
  }

  if (e)
    e->bHasBlip = flag;
}

void CRadar::ShowRadarMarker(CVector pos, uint32 color, float radius) {
  float f1 = radius * 1.4f;
  float f2 = radius * 0.5f;
  CVector p1, p2;

  p1 = pos + TheCamera.GetUp() * f1;
  p2 = pos + TheCamera.GetUp() * f2;
  CTheScripts::ScriptDebugLine3D(p1.x, p1.y, p1.z, p2.x, p2.y, p2.z, color,
                                 color);

  p1 = pos - TheCamera.GetUp() * f1;
  p2 = pos - TheCamera.GetUp() * f2;
  CTheScripts::ScriptDebugLine3D(p1.x, p1.y, p1.z, p2.x, p2.y, p2.z, color,
                                 color);

  p1 = pos + TheCamera.GetRight() * f1;
  p2 = pos + TheCamera.GetRight() * f2;
  CTheScripts::ScriptDebugLine3D(p1.x, p1.y, p1.z, p2.x, p2.y, p2.z, color,
                                 color);

  p1 = pos - TheCamera.GetRight() * f1;
  p2 = pos - TheCamera.GetRight() * f2;
  CTheScripts::ScriptDebugLine3D(p1.x, p1.y, p1.z, p2.x, p2.y, p2.z, color,
                                 color);
}

void CRadar::ShowRadarTrace(float x, float y, uint32 size, uint8 red,
                            uint8 green, uint8 blue, uint8 alpha) {
  if (!CHud::m_Wants_To_Draw_Hud || TheCamera.m_WideScreenOn)
    return;

  CSprite2d::DrawRect(
      CRect(x - SCREEN_SCALE_X(size + 1.0f), y - SCREEN_SCALE_Y(size + 1.0f),
            SCREEN_SCALE_X(size + 1.0f) + x, SCREEN_SCALE_Y(size + 1.0f) + y),
      CRGBA(0, 0, 0, alpha));
  CSprite2d::DrawRect(CRect(x - SCREEN_SCALE_X(size), y - SCREEN_SCALE_Y(size),
                            SCREEN_SCALE_X(size) + x, SCREEN_SCALE_Y(size) + y),
                      CRGBA(red, green, blue, alpha));
}

void CRadar::ShowRadarTraceWithHeight(float x, float y, uint32 size, uint8 red,
                                      uint8 green, uint8 blue, uint8 alpha,
                                      uint8 mode) {
  if (!CHud::m_Wants_To_Draw_Hud || TheCamera.m_WideScreenOn)
    return;

  switch (mode) {
  case BLIP_MODE_TRIANGULAR_UP:
    size++;
    CSprite2d::Draw2DPolygon(
        x + SCREEN_SCALE_X(size + 3.0f), y + SCREEN_SCALE_Y(size + 2.0f),
        x - (SCREEN_SCALE_X(size + 3.0f)), y + SCREEN_SCALE_Y(size + 2.0f), x,
        y - (SCREEN_SCALE_Y(size + 3.0f)), x, y - (SCREEN_SCALE_Y(size + 3.0f)),
        CRGBA(0, 0, 0, alpha));
    CSprite2d::Draw2DPolygon(
        x + SCREEN_SCALE_X(size + 1.0f), y + SCREEN_SCALE_Y(size + 1.0f),
        x - (SCREEN_SCALE_X(size + 1.0f)), y + SCREEN_SCALE_Y(size + 1.0f), x,
        y - (SCREEN_SCALE_Y(size + 1.0f)), x, y - (SCREEN_SCALE_Y(size + 1.0f)),
        CRGBA(red, green, blue, alpha));
    break;
  case BLIP_MODE_TRIANGULAR_DOWN:
    size++;
    CSprite2d::Draw2DPolygon(
        x, y + SCREEN_SCALE_Y(size + 2.0f), x, y + SCREEN_SCALE_Y(size + 3.0f),
        x + SCREEN_SCALE_X(size + 3.0f), y - (SCREEN_SCALE_Y(size + 2.0f)),
        x - (SCREEN_SCALE_X(size + 3.0f)), y - (SCREEN_SCALE_Y(size + 2.0f)),
        CRGBA(0, 0, 0, alpha));
    CSprite2d::Draw2DPolygon(
        x, y + SCREEN_SCALE_Y(size + 1.0f), x, y + SCREEN_SCALE_Y(size + 1.0f),
        x + SCREEN_SCALE_X(size + 1.0f), y - (SCREEN_SCALE_Y(size + 1.0f)),
        x - (SCREEN_SCALE_X(size + 1.0f)), y - (SCREEN_SCALE_Y(size + 1.0f)),
        CRGBA(red, green, blue, alpha));
    break;
  case BLIP_MODE_SQUARE:
    CSprite2d::DrawRect(
        CRect(x - SCREEN_SCALE_X(size + 1.0f), y - SCREEN_SCALE_Y(size + 1.0f),
              SCREEN_SCALE_X(size + 1.0f) + x, SCREEN_SCALE_Y(size + 1.0f) + y),
        CRGBA(0, 0, 0, alpha));
    CSprite2d::DrawRect(
        CRect(x - SCREEN_SCALE_X(size), y - SCREEN_SCALE_Y(size),
              SCREEN_SCALE_X(size) + x, SCREEN_SCALE_Y(size) + y),
        CRGBA(red, green, blue, alpha));
    break;
  }
}

void CRadar::Shutdown() {
  CentreSprite.Delete();
  MapHereSprite.Delete();
  NorthSprite.Delete();
  AverySprite.Delete();
  BikerSprite.Delete();
  CortezSprite.Delete();
  DiazSprite.Delete();
  KentSprite.Delete();
  LawyerSprite.Delete();
  PhilSprite.Delete();
  BikersSprite.Delete();
  BoatyardSprite.Delete();
  MalibuClubSprite.Delete();
  CubansSprite.Delete();
  FilmSprite.Delete();
  GunSprite.Delete();
  HaitiansSprite.Delete();
  HardwareSprite.Delete();
  SaveHouseSprite.Delete();
  StripSprite.Delete();
  IceSprite.Delete();
  KCabsSprite.Delete();
  LovefistSprite.Delete();
  PrintworksSprite.Delete();
  PropertySprite.Delete();
  SunYardSprite.Delete();
  SpraySprite.Delete();
  TShirtSprite.Delete();
  TommySprite.Delete();
  PhoneSprite.Delete();
  RadioWildstyleSprite.Delete();
  RadioFlashSprite.Delete();
  RadioKChatSprite.Delete();
  RadioFeverSprite.Delete();
  RadioVRockSprite.Delete();
  RadioVCPRSprite.Delete();
  RadioEspantosoSprite.Delete();
  RadioEmotionSprite.Delete();
  RadioWaveSprite.Delete();
#ifdef MAP_ENHANCEMENTS
  WaypointSprite.Delete();
#endif
  UnloadRadarRegions();
}

// Called by the streamer when the level loads, for the place the player is
// about to appear in. The draw path asks for its own tiles every frame; this
// only makes sure the first frame has them.
void CRadar::StreamRadarSections(const CVector &posn) {
  if (CStreaming::ms_disableStreaming || s_radarRegions.empty())
    return;

  BeginRadarStreaming();

  const int32 regionIndex = RegionForPoint(posn.x, posn.y);
  if (regionIndex >= 0) {
    const sRadarRegion &region = s_radarRegions[regionIndex];
    const int32 centreX = TileColumnAt(region, posn.x);
    const int32 centreY = TileRowAt(region, posn.y);

    for (int32 y = centreY - 1; y <= centreY + 1; y++)
      for (int32 x = centreX - 1; x <= centreX + 1; x++)
        WantRadarTile(s_radarRegions[regionIndex], x, y);
  }

  EndRadarStreaming();
}


void CRadar::TransformRadarPointToRealWorldSpace(CVector2D &out,
                                                 const CVector2D &in) {
  float s, c;
  s = -cachedSin;
  c = cachedCos;

  out.x = s * in.y + c * in.x;
  out.y = c * in.y - s * in.x;

  out = out * m_radarRange + vec2DRadarOrigin;
}

// Radar space goes from -1.0 to 1.0 in x and y, top right is (1.0, 1.0)
void CRadar::TransformRadarPointToScreenSpace(CVector2D &out,
                                              const CVector2D &in) {
  if (FrontEndMenuManager.m_bMenuMapActive) {
    // The menu map is a window on the world and its scale is set by
    // SetMenuMapView; the range makes the screen fit in the unit box.
    const float half =
        (SCREEN_WIDTH > SCREEN_HEIGHT ? SCREEN_WIDTH : SCREEN_HEIGHT) * 0.5f;
    out.x = SCREEN_WIDTH * 0.5f + in.x * half;
    out.y = SCREEN_HEIGHT * 0.5f - in.y * half;
  } else {
#ifdef FIX_BUGS
    out.x = (in.x + 1.0f) * 0.5f * SCREEN_SCALE_X(RADAR_WIDTH) +
            SCREEN_SCALE_X(RADAR_LEFT);
#else
    out.x = (in.x + 1.0f) * 0.5f * SCREEN_SCALE_X(RADAR_WIDTH) + RADAR_LEFT;
#endif
    out.y = (1.0f - in.y) * 0.5f * SCREEN_SCALE_Y(RADAR_HEIGHT) +
            SCREEN_SCALE_FROM_BOTTOM(RADAR_BOTTOM + RADAR_HEIGHT);
  }
}

void CRadar::TransformRealWorldPointToRadarSpace(CVector2D &out,
                                                 const CVector2D &in) {
  float s, c;
  s = cachedSin;
  c = cachedCos;

  float x = (in.x - vec2DRadarOrigin.x) * (1.0f / m_radarRange);
  float y = (in.y - vec2DRadarOrigin.y) * (1.0f / m_radarRange);

  out.x = s * y + c * x;
  out.y = c * y - s * x;
}

void CRadar::GetRadarDiscScreenSpace(float &x, float &y, float &radiusX,
                                     float &radiusY) {
  CVector2D centre, right, up;
  TransformRadarPointToScreenSpace(centre, CVector2D(0.0f, 0.0f));
  TransformRadarPointToScreenSpace(right, CVector2D(1.0f, 0.0f));
  TransformRadarPointToScreenSpace(up, CVector2D(0.0f, 1.0f));

  x = centre.x;
  y = centre.y;
  radiusX = fabsf(right.x - centre.x);
  radiusY = fabsf(up.y - centre.y);
}

int32 CRadar::GetRegionCount(void) { return (int32)s_radarRegions.size(); }

// Tiles that have a picture right now, and how many the grid has in total.
int32 CRadar::GetLoadedTileCount(void) {
  int32 count = 0;
  for (size_t r = 0; r < s_radarRegions.size(); r++) {
    sRadarRegion &region = s_radarRegions[r];
    for (int32 y = 0; y < region.tilesY; y++)
      for (int32 x = 0; x < region.tilesX; x++)
        if (TileTexture(region, x, y) != nil)
          count++;
  }
  return count;
}

int32 CRadar::GetLoadedTileTotal(void) {
  int32 count = 0;
  for (size_t r = 0; r < s_radarRegions.size(); r++)
    count += (int32)s_radarRegions[r].tiles.size();
  return count;
}

int32 CRadar::GetLoadedPngCount(void) {
  int32 count = 0;
  for (size_t i = 0; i < s_radarPngs.size(); i++)
    if (s_radarPngs[i].texture != nil)
      count++;
  return count;
}

// The pictures the radar read itself, plus the TXDs it asked the streamer for.
size_t CRadar::GetTextureMemory(void) {
  size_t bytes = s_radarPngBytes;
  for (size_t i = 0; i < s_radarTxdSlots.size(); i++) {
    int32 model = s_radarTxdSlots[i] + STREAM_OFFSET_TXD;
    if (!CStreaming::HasModelLoaded(model))
      continue;
    bytes += (size_t)CStreaming::ms_aInfoForModel[model].GetCdSize() *
             CDSTREAM_SECTOR_SIZE;
  }
  if (RadarSeaTexture != nil)
    bytes += (size_t)RadarSeaTexture->raster->width *
             RadarSeaTexture->raster->height * 4;
  return bytes;
}

void CRadar::CalculateCachedSinCos() {
  if (/*TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_TOPDOWN ||
         TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_TOP_DOWN_PED ||
       */
      FrontEndMenuManager.m_bMenuMapActive) {
    cachedSin = 0.0f;
    cachedCos = 1.0f;
  } else if (TheCamera.GetLookDirection() == LOOKING_FORWARD) {
    cachedSin = Sin(TheCamera.GetForward().Heading());
    cachedCos = Cos(TheCamera.GetForward().Heading());
  } else {
    CVector forward;

    if (TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_1STPERSON) {
      forward =
          TheCamera.Cams[TheCamera.ActiveCam].CamTargetEntity->GetForward();
      forward.Normalise(); // a bit useless...
    } else
      forward =
          TheCamera.Cams[TheCamera.ActiveCam].CamTargetEntity->GetPosition() -
          TheCamera.Cams[TheCamera.ActiveCam].SourceBeforeLookBehind;

    cachedSin = Sin(forward.Heading());
    cachedCos = Cos(forward.Heading());
  }
}

void CRadar::InitFrontEndMap() {
  CalculateCachedSinCos();
  vec2DRadarOrigin.x = 0.0f;
  vec2DRadarOrigin.y = 0.0f;
  m_radarRange = MENU_MAP_LENGTH_UNIT; // just affects the multiplier in
                                       // TransformRadarPointToScreenSpace
  for (int i = 0; i < NUM_MAP_LEGENDS; i++) {
    MapLegendList[i] = RADAR_SPRITE_NONE;
  }
  MapLegendCounter = 0;
  ArrowBlipColour1 = CRGBA(0, 0, 0, 0);
  ArrowBlipColour2 = CRGBA(0, 0, 0, 0);
}

void CRadar::DrawYouAreHereSprite(float x, float y) {
  static uint32 lastChange = 0;
  static bool show = true;

  if (show) {
    if (CTimer::GetTimeInMillisecondsPauseMode() - lastChange > 500) {
      lastChange = CTimer::GetTimeInMillisecondsPauseMode();
      show = !show;
    }
  } else {
    if (CTimer::GetTimeInMillisecondsPauseMode() - lastChange > 200) {
      lastChange = CTimer::GetTimeInMillisecondsPauseMode();
      show = !show;
    }
  }

  if (show) {
    const float left = x - SCREEN_SCALE_X(8.0f);
    const float top = y - SCREEN_SCALE_Y(40.0f);
    const float right = x + SCREEN_SCALE_X(40.0);
    const float bottom = y + SCREEN_SCALE_Y(8.0f);
    MapHereSprite.Draw(
        CRect(left + SCREEN_SCALE_X(2.f), top + SCREEN_SCALE_Y(2.f),
              right + SCREEN_SCALE_X(2.f), bottom + SCREEN_SCALE_Y(2.f)),
        CRGBA(0, 0, 0, 255));

    MapHereSprite.Draw(CRect(left, top, right, bottom),
                       CRGBA(255, 255, 255, 255));

    CFont::SetWrapx(right + SCREEN_SCALE_X(28.0f));
    CFont::SetRightJustifyWrap(right);
    CFont::SetBackGroundOnlyTextOff();
    CFont::SetColor(CRGBA(255, 150, 225, 255));
    CFont::SetDropShadowPosition(2);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetCentreOff();
    CFont::SetRightJustifyOff();
    CFont::SetFontStyle(FONT_LOCALE(FONT_HEADING));
    CFont::SetScale(SCREEN_SCALE_X(0.65f), SCREEN_SCALE_Y(0.95f));
    CFont::PrintString(right, top, TheText.Get("MAP_YAH"));
    CFont::SetDropShadowPosition(0);
    CFont::DrawFonts();
  }
  MapLegendList[MapLegendCounter++] = RADAR_SPRITE_MAP_HERE;
}

#ifdef MAP_ENHANCEMENTS
void CRadar::ToggleTargetMarker(float x, float y) {
  if (TargetMarkerId == -1) {
    int nextBlip;
    for (nextBlip = NUMRADARBLIPS - 1; nextBlip >= 0; nextBlip--) {
      if (!ms_RadarTrace[nextBlip].m_bInUse)
        break;
    }

    if (nextBlip == 0)
      return;

    ms_RadarTrace[nextBlip].m_eBlipType = BLIP_COORD;
    ms_RadarTrace[nextBlip].m_nColor = RADAR_TRACE_GRAY;
    ms_RadarTrace[nextBlip].m_bDim = 0;
    ms_RadarTrace[nextBlip].m_bInUse = 1;
    ms_RadarTrace[nextBlip].m_Radius = 1.0f;
    CVector pos(x, y, 0.0f);
    TargetMarkerPos = pos;
    ms_RadarTrace[nextBlip].m_vec2DPos = pos;
    ms_RadarTrace[nextBlip].m_vecPos = pos;
    ms_RadarTrace[nextBlip].m_nEntityHandle = 0;
    ms_RadarTrace[nextBlip].m_wScale = 5;
    ms_RadarTrace[nextBlip].m_eBlipDisplay = BLIP_DISPLAY_BLIP_ONLY;
    ms_RadarTrace[nextBlip].m_eRadarSprite = RADAR_SPRITE_WAYPOINT;
    TargetMarkerId = CRadar::GetNewUniqueBlipIndex(nextBlip);
  } else {
    ClearBlip(TargetMarkerId);
    TargetMarkerId = -1;
  }
}
#endif

void CRadar::DrawEntityBlip(int32 blipId) {
  CVector2D out;
  CVector2D in;
  CEntity *blipEntity;
  switch (ms_RadarTrace[blipId].m_eBlipType) {
  case BLIP_CAR:
    blipEntity =
        CPools::GetVehiclePool()->GetAt(ms_RadarTrace[blipId].m_nEntityHandle);
    break;
  case BLIP_CHAR:
    blipEntity =
        CPools::GetPedPool()->GetAt(ms_RadarTrace[blipId].m_nEntityHandle);
    if (blipEntity != nil) {
      if (((CPed *)blipEntity)->InVehicle())
        blipEntity = ((CPed *)blipEntity)->m_pMyVehicle;
    }
    break;
  case BLIP_OBJECT:
    blipEntity =
        CPools::GetObjectPool()->GetAt(ms_RadarTrace[blipId].m_nEntityHandle);
    break;
  default:
    break;
  }
  if (blipEntity) {
    uint32 color = GetRadarTraceColour(ms_RadarTrace[blipId].m_nColor,
                                       ms_RadarTrace[blipId].m_bDim);
    if (ms_RadarTrace[blipId].m_eBlipDisplay == BLIP_DISPLAY_BOTH ||
        ms_RadarTrace[blipId].m_eBlipDisplay == BLIP_DISPLAY_MARKER_ONLY) {
      if (CTheScripts::IsDebugOn()) {
        ShowRadarMarker(blipEntity->GetPosition(), color,
                        ms_RadarTrace[blipId].m_Radius);
        ms_RadarTrace[blipId].m_Radius = ms_RadarTrace[blipId].m_Radius - 0.1f;
        if (ms_RadarTrace[blipId].m_Radius < 1.0f)
          ms_RadarTrace[blipId].m_Radius = 5.0f;
      }
    }
    if (ms_RadarTrace[blipId].m_eBlipDisplay == BLIP_DISPLAY_BOTH ||
        ms_RadarTrace[blipId].m_eBlipDisplay == BLIP_DISPLAY_BLIP_ONLY) {
      TransformRealWorldPointToRadarSpace(in, blipEntity->GetPosition());
      float dist = LimitRadarPoint(in);
      TransformRadarPointToScreenSpace(out, in);
      if (!ms_RadarTrace[blipId].m_bShortRange || dist <= 1.0f ||
          FrontEndMenuManager.m_bMenuMapActive) {
        if (ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_NONE) {
          DrawRadarSprite(ms_RadarTrace[blipId].m_eRadarSprite, out.x, out.y,
                          CalculateBlipAlpha(dist));
        } else {
          const CVector &pos = FindPlayerCentreOfWorld_NoSniperShift();
          const CVector &blipPos = blipEntity->GetPosition();
          uint8 mode = BLIP_MODE_TRIANGULAR_UP;
          if (blipPos.z - pos.z <= 2.0f) {
            if (blipPos.z - pos.z < -4.0f)
              mode = BLIP_MODE_TRIANGULAR_DOWN;
            else
              mode = BLIP_MODE_SQUARE;
          }
          ShowRadarTraceWithHeight(out.x, out.y, ms_RadarTrace[blipId].m_wScale,
                                   (uint8)(color >> 24), (uint8)(color >> 16),
                                   (uint8)(color >> 8), 255, mode);

          if (FrontEndMenuManager.m_bMenuMapActive) {
            bool alreadyThere = false;
            for (int i = 0; i < NUM_MAP_LEGENDS; i++) {
              if (MapLegendList[i] == -2)
                alreadyThere = true;
            }
            if (!alreadyThere) {
              MapLegendList[MapLegendCounter] = -2;
              MapLegendCounter++;
              ArrowBlipColour2 =
                  CRGBA((uint8)(color >> 24), (uint8)(color >> 16),
                        (uint8)(color >> 8), 255);
            }
          }
        }
      }
    }
  }
}

void CRadar::DrawCoordBlip(int32 blipId) {
  CVector2D out;
  CVector2D in;
  if (ms_RadarTrace[blipId].m_eBlipType != BLIP_CONTACT_POINT ||
      !CTheScripts::IsPlayerOnAMission()) {

    uint32 color = GetRadarTraceColour(ms_RadarTrace[blipId].m_nColor,
                                       ms_RadarTrace[blipId].m_bDim);
    if (ms_RadarTrace[blipId].m_eBlipDisplay == BLIP_DISPLAY_BOTH ||
        ms_RadarTrace[blipId].m_eBlipDisplay == BLIP_DISPLAY_MARKER_ONLY) {
      if (CTheScripts::IsDebugOn()) {
        ShowRadarMarker(ms_RadarTrace[blipId].m_vecPos, color,
                        ms_RadarTrace[blipId].m_Radius);
        ms_RadarTrace[blipId].m_Radius = ms_RadarTrace[blipId].m_Radius - 0.1f;
        if (ms_RadarTrace[blipId].m_Radius < 1.0f)
          ms_RadarTrace[blipId].m_Radius = 5.0f;
      }
    }
    if (ms_RadarTrace[blipId].m_eBlipDisplay == BLIP_DISPLAY_BOTH ||
        ms_RadarTrace[blipId].m_eBlipDisplay == BLIP_DISPLAY_BLIP_ONLY) {
      TransformRealWorldPointToRadarSpace(in, ms_RadarTrace[blipId].m_vec2DPos);
      float dist = LimitRadarPoint(in);
      TransformRadarPointToScreenSpace(out, in);
      if (!ms_RadarTrace[blipId].m_bShortRange || dist <= 1.0f ||
          FrontEndMenuManager.m_bMenuMapActive) {
        if (ms_RadarTrace[blipId].m_eRadarSprite != RADAR_SPRITE_NONE) {
          DrawRadarSprite(ms_RadarTrace[blipId].m_eRadarSprite, out.x, out.y,
                          CalculateBlipAlpha(dist));
        } else {
          const CVector &pos = FindPlayerCentreOfWorld_NoSniperShift();
          const CVector &blipPos = ms_RadarTrace[blipId].m_vecPos;
          uint8 mode = BLIP_MODE_TRIANGULAR_UP;
          if (blipPos.z - pos.z <= 2.0f) {
            if (blipPos.z - pos.z < -4.0f)
              mode = BLIP_MODE_TRIANGULAR_DOWN;
            else
              mode = BLIP_MODE_SQUARE;
          }
          ShowRadarTraceWithHeight(out.x, out.y, ms_RadarTrace[blipId].m_wScale,
                                   (uint8)(color >> 24), (uint8)(color >> 16),
                                   (uint8)(color >> 8), 255, mode);

          if (FrontEndMenuManager.m_bMenuMapActive) {
            bool alreadyThere = false;
            for (int i = 0; i < NUM_MAP_LEGENDS; i++) {
              if (MapLegendList[i] == -1)
                alreadyThere = true;
            }
            if (!alreadyThere) {
              MapLegendList[MapLegendCounter] = -1;
              MapLegendCounter++;
              ArrowBlipColour1 =
                  CRGBA((uint8)(color >> 24), (uint8)(color >> 16),
                        (uint8)(color >> 8), 255);
            }
          }
        }
      }
    }
  }
}

void CRadar::DrawLegend(int32 x, int32 y, int32 sprite) {
  if (sprite < 0) {
    static uint32 lastChange = 0;
    static int8 blipMode = 0;

    CRGBA color;
    if (sprite == -1) {
      color = ArrowBlipColour1;
    } else {
      color = ArrowBlipColour2;
    }

    if (CTimer::GetTimeInMillisecondsPauseMode() - lastChange > 600) {
      lastChange = CTimer::GetTimeInMillisecondsPauseMode();
      if (blipMode == 2)
        blipMode = 0;
      else
        ++blipMode;
    }

    switch (blipMode) {
    case BLIP_MODE_TRIANGULAR_UP:
      CSprite2d::Draw2DPolygon(
          x + SCREEN_SCALE_X(14.0f), y + SCREEN_SCALE_Y(13.0f),
          x + SCREEN_SCALE_X(2.0f), y + SCREEN_SCALE_Y(13.0f),
          x + SCREEN_SCALE_X(8.f), y + SCREEN_SCALE_Y(2.0f),
          x + SCREEN_SCALE_X(8.f), y + SCREEN_SCALE_Y(2.0f),
          CRGBA(0, 0, 0, 255));
      CSprite2d::Draw2DPolygon(
          x + SCREEN_SCALE_X(12.0f), y + SCREEN_SCALE_Y(12.0f),
          x + SCREEN_SCALE_X(4.0f), y + SCREEN_SCALE_Y(12.0f),
          x + SCREEN_SCALE_X(8.f), y + SCREEN_SCALE_Y(4.0f),
          x + SCREEN_SCALE_X(8.f), y + SCREEN_SCALE_Y(4.0f), color);
      break;
    case BLIP_MODE_TRIANGULAR_DOWN:
      CSprite2d::Draw2DPolygon(
          x + SCREEN_SCALE_X(8.0f), y + SCREEN_SCALE_Y(14.0f),
          x + SCREEN_SCALE_X(8.0f), y + SCREEN_SCALE_Y(14.0f),
          x + SCREEN_SCALE_X(2.f), y + SCREEN_SCALE_Y(3.0f),
          x + SCREEN_SCALE_X(2.f), y + SCREEN_SCALE_Y(3.0f),
          CRGBA(0, 0, 0, 255));
      CSprite2d::Draw2DPolygon(
          x + SCREEN_SCALE_X(8.0f), y + SCREEN_SCALE_Y(12.0f),
          x + SCREEN_SCALE_X(8.0f), y + SCREEN_SCALE_Y(12.0f),
          x + SCREEN_SCALE_X(12.f), y + SCREEN_SCALE_Y(4.0f),
          x + SCREEN_SCALE_X(4.f), y + SCREEN_SCALE_Y(4.0f), color);
      break;
    case BLIP_MODE_SQUARE:
      CSprite2d::DrawRect(
          CRect(x + SCREEN_SCALE_X(4.0f), y + SCREEN_SCALE_Y(3.0f),
                SCREEN_SCALE_X(12.0f) + x, SCREEN_SCALE_Y(12.0f) + y),
          CRGBA(0, 0, 0, 255));
      CSprite2d::DrawRect(
          CRect(x + SCREEN_SCALE_X(5.0f), y + SCREEN_SCALE_Y(4.0f),
                SCREEN_SCALE_X(11.0f) + x, SCREEN_SCALE_Y(11.0f) + y),
          color);
      break;
    }

  } else {
    RadarSprites[sprite]->Draw(
        CRect(x, y, x + SCREEN_SCALE_X(16.f), y + SCREEN_SCALE_X(16.f)),
        CRGBA(255, 255, 255, 255));
  }

  wchar *text;
  switch (sprite) {
  case RADAR_SPRITE_ENTITY_BLIP:
    text = TheText.Get("LG_38");
    break;
  case RADAR_SPRITE_COORD_BLIP:
    text = TheText.Get("LG_35");
    break;
  case RADAR_SPRITE_MAP_HERE:
    text = TheText.Get("LG_01");
    break;
  case RADAR_SPRITE_AVERY:
    text = TheText.Get("LG_02");
    break;
  case RADAR_SPRITE_BIKER:
    text = TheText.Get("LG_03");
    break;
  case RADAR_SPRITE_CORTEZ:
    text = TheText.Get("LG_04");
    break;
  case RADAR_SPRITE_DIAZ:
    text = TheText.Get("LG_05");
    break;
  case RADAR_SPRITE_KENT:
    text = TheText.Get("LG_06");
    break;
  case RADAR_SPRITE_LAWYER:
    text = TheText.Get("LG_07");
    break;
  case RADAR_SPRITE_PHIL:
    text = TheText.Get("LG_08");
    break;
  case RADAR_SPRITE_BIKERS:
    text = TheText.Get("LG_03");
    break;
  case RADAR_SPRITE_BOATYARD:
    text = TheText.Get("LG_09");
    break;
  case RADAR_SPRITE_MALIBU_CLUB:
    text = TheText.Get("LG_10");
    break;
  case RADAR_SPRITE_CUBANS:
    text = TheText.Get("LG_11");
    break;
  case RADAR_SPRITE_FILM:
    text = TheText.Get("LG_12");
    break;
  case RADAR_SPRITE_GUN:
    text = TheText.Get("LG_13");
    break;
  case RADAR_SPRITE_HAITIANS:
    text = TheText.Get("LG_14");
    break;
  case RADAR_SPRITE_HARDWARE:
    text = TheText.Get("LG_15");
    break;
  case RADAR_SPRITE_SAVE:
    text = TheText.Get("LG_16");
    break;
  case RADAR_SPRITE_STRIP:
    text = TheText.Get("LG_37");
    break;
  case RADAR_SPRITE_ICE:
    text = TheText.Get("LG_17");
    break;
  case RADAR_SPRITE_KCABS:
    text = TheText.Get("LG_18");
    break;
  case RADAR_SPRITE_LOVEFIST:
    text = TheText.Get("LG_19");
    break;
  case RADAR_SPRITE_PRINTWORKS:
    text = TheText.Get("LG_20");
    break;
  case RADAR_SPRITE_PROPERTY:
    text = TheText.Get("LG_21");
    break;
  case RADAR_SPRITE_SUNYARD:
    text = TheText.Get("LG_36");
    break;
  case RADAR_SPRITE_SPRAY:
    text = TheText.Get("LG_22");
    break;
  case RADAR_SPRITE_TSHIRT:
    text = TheText.Get("LG_23");
    break;
  case RADAR_SPRITE_TOMMY:
    text = TheText.Get("LG_24");
    break;
  case RADAR_SPRITE_PHONE:
    text = TheText.Get("LG_25");
    break;
  case RADAR_SPRITE_RADIO_WILDSTYLE:
    text = TheText.Get("LG_26");
    break;
  case RADAR_SPRITE_RADIO_FLASH:
    text = TheText.Get("LG_27");
    break;
  case RADAR_SPRITE_RADIO_KCHAT:
    text = TheText.Get("LG_28");
    break;
  case RADAR_SPRITE_RADIO_FEVER:
    text = TheText.Get("LG_29");
    break;
  case RADAR_SPRITE_RADIO_VROCK:
    text = TheText.Get("LG_30");
    break;
  case RADAR_SPRITE_RADIO_VCPR:
    text = TheText.Get("LG_31");
    break;
  case RADAR_SPRITE_RADIO_ESPANTOSO:
    text = TheText.Get("LG_32");
    break;
  case RADAR_SPRITE_RADIO_EMOTION:
    text = TheText.Get("LG_33");
    break;
  case RADAR_SPRITE_RADIO_WAVE:
    text = TheText.Get("LG_34");
    break;
#ifdef MAP_ENHANCEMENTS
  case RADAR_SPRITE_WAYPOINT:
    text = TheText.Get("LG_38");
    break;
#endif
  default:
    break;
  }
  CFont::PrintString(SCREEN_SCALE_X(20.f) + x, SCREEN_SCALE_Y(3.0f) + y, text);
}
