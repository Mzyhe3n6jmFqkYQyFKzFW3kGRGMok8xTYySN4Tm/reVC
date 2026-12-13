#include "common.h"
#include "crossplatform.h"
#include "main.h"
#include "FileMgr.h"
#include "FileLoader.h"
#include "ModLoader.h"
#include "TxdStore.h"
#include "Timer.h"
#include "Weather.h"
#include "Camera.h"
#include "Vehicle.h"
#include "PlayerPed.h"
#include "Boat.h"
#include "World.h"
#include "General.h"
#include "Timecycle.h"
#include "ZoneCull.h"
#include "Clock.h"
#include "Particle.h"
#include "ParticleMgr.h"
#include "RwHelper.h"
#include "Streaming.h"
#include "ColStore.h"
#include "CdStream.h"
#include "Pad.h"
#include "RenderBuffer.h"
#include "toml.hpp"
#include <string>
#include <vector>
#include <rwcore.h>
#include <rpworld.h>
#include <rpmatfx.h>
#include "Occlusion.h"
#include "Replay.h"
#include "WaterLevel.h"
#include "CoralWater.h"
#include "SurfaceTable.h"
#include "WaterCreatures.h"
#include <unordered_map>

#define RwIm3DVertexSet_RGBA(vert, rgba)                                       \
  RwIm3DVertexSetRGBA(vert, rgba.red, rgba.green, rgba.blue,                   \
                      rgba.alpha) // (RwRGBAAssign(&(_dst)->color, &_src))

float TEXTURE_ADDU;
float TEXTURE_ADDV;

float _TEXTURE_MASK_ADDU;
float _TEXTURE_MASK_ADDV;

float _TEXTURE_WAKE_ADDU;
float _TEXTURE_WAKE_ADDV;

int32 CWaterLevel::ms_nNoOfWaterLevels;
float CWaterLevel::ms_aWaterZs[48];
int8 *CWaterLevel::ms_pWaterMask;
int32 CWaterLevel::ms_nWaterMaskWidth;
int32 CWaterLevel::ms_nWaterMaskHeight;
int32 CWaterLevel::ms_nWaterMaskX0;
int32 CWaterLevel::ms_nWaterMaskY0;
int32 CWaterLevel::ms_nOpenSeaLevel;
bool CWaterLevel::WavesCalculatedThisFrame;

// Sparse exceptions on top of the page, keyed by absolute world cell.
static std::unordered_map<uint64, int8> *ms_pWaterFixes;

static inline int32 WaterCellX(float worldX) {
  return (int32)Floor((worldX + WATER_X_OFFSET - WATER_START_X) /
                      SMALL_SECTOR_SIZE);
}

static inline int32 WaterCellY(float worldY) {
  return (int32)Floor((worldY - WATER_START_Y) / SMALL_SECTOR_SIZE);
}

static inline int32 WaterHugeIndexX(float worldX) {
  return (int32)Floor((worldX + WATER_X_OFFSET - WATER_START_X) /
                      HUGE_SECTOR_SIZE);
}

static inline int32 WaterHugeIndexY(float worldY) {
  return (int32)Floor((worldY - WATER_START_Y) / HUGE_SECTOR_SIZE);
}

static inline float WaterCellWorldX(int32 x) {
  return WATER_START_X + x * SMALL_SECTOR_SIZE - WATER_X_OFFSET;
}

static inline float WaterCellWorldY(int32 y) {
  return WATER_START_Y + y * SMALL_SECTOR_SIZE;
}

static inline uint64 WaterCellKey(int32 x, int32 y) {
  return ((uint64)(uint32)x << 32) | (uint32)y;
}

static int32 WaterLevelIndex(float z) {
  int32 i;

  for (i = 0; i < CWaterLevel::ms_nNoOfWaterLevels; i++)
    if (Abs(CWaterLevel::ms_aWaterZs[i] - z) < 0.01f)
      return i;

  if (CWaterLevel::ms_nNoOfWaterLevels < ARRAY_SIZE(CWaterLevel::ms_aWaterZs)) {
    i = CWaterLevel::ms_nNoOfWaterLevels++;
    CWaterLevel::ms_aWaterZs[i] = z;
    return i;
  }

  return CWaterLevel::ms_nOpenSeaLevel;
}

static void AddWaterFixRect(int8 value, float x1, float y1, float x2,
                            float y2) {
  int32 cx1, cx2, cy1, cy2, cx, cy;

  if (!ms_pWaterFixes)
    return;

  if (x1 > x2) {
    float t = x1;
    x1 = x2;
    x2 = t;
  }
  if (y1 > y2) {
    float t = y1;
    y1 = y2;
    y2 = t;
  }

  cx1 = WaterCellX(x1);
  cx2 = WaterCellX(x2);
  cy1 = WaterCellY(y1);
  cy2 = WaterCellY(y2);

  // a typo in the file must not turn into a million entries
  if ((int64)(cx2 - cx1 + 1) * (cy2 - cy1 + 1) > 1 << 20) {
    printf("waterfix: rect (%.0f,%.0f)-(%.0f,%.0f) is too big, ignored\n", x1,
           y1, x2, y2);
    return;
  }

  for (cx = cx1; cx <= cx2; cx++)
    for (cy = cy1; cy <= cy2; cy++)
      (*ms_pWaterFixes)[WaterCellKey(cx, cy)] = value;
}

static void AppendWaterFixLine(int32 cellX, int32 cellY, int8 value) {
  char path[FILEMGR_PATH_SIZE];
  char buf[256];
  float x = WaterCellWorldX(cellX) + SMALL_SECTOR_SIZE * 0.5f;
  float y = WaterCellWorldY(cellY) + SMALL_SECTOR_SIZE * 0.5f;

  sprintf(path, "%sdata\\waterfix.toml", CFileMgr::GetRootDirName());

  FILE *file = fopen(path, "ab");
  if (file == nil)
    return;

  // a new table per fix; the leading newline keeps it valid even when the
  // file does not end with one
  sprintf(buf, "\n[[fix]]\ntype = \"%s\"\nx = %.1f\ny = %.1f\n",
          value == NO_WATER ? "hole" : "water", x, y);
  if (value != NO_WATER)
    sprintf(buf + strlen(buf), "z = %g\n", CWaterLevel::ms_aWaterZs[value]);

  fwrite(buf, 1, strlen(buf), file);
  fclose(file);
}

bool CWaterLevel::RequireWavySector;
bool CWaterLevel::MaskCalculatedThisFrame;
CVector CWaterLevel::PreCalculatedMaskPosn;
bool CWaterLevel::m_bRenderSeaBed;
int32 CWaterLevel::m_nRenderWaterLayers;

RpAtomic *CWaterLevel::ms_pWavyAtomic;
RpAtomic *CWaterLevel::ms_pMaskAtomic;
//"Custom" Don't Render Water Toggle
bool gbDontRenderWater;

RwTexture *gpWaterTex;
RwTexture *gpWaterEnvTex;
RwTexture *gpWaterEnvBaseTex;
RwTexture *gpWaterWakeTex;

RwRaster *gpWaterRaster;
RwRaster *gpWaterEnvRaster;
RwRaster *gpWaterEnvBaseRaster;
RwRaster *gpWaterWakeRaster;

bool _bSeaLife;
float _fWaterZOffset = WATER_Z_OFFSET;

#ifdef PC_WATER
float fEnvScale = 0.25f;
#else
float fEnvScale = 0.5f;
#endif
float fWave2InvLength = 0.03f;
float fWave2NormScale = 0.5f;
float fWave2Ampl = 0.1f;
uint8 nWaterAlpha = 192;
uint8 nWakeAlpha = 192;
float fUnder1 = 4.0;
float fUnder2 = 2.5;
float fUnder3 = 1.5;
int nMaskAlpha = 230;
float fAdd1 = 180.0f;
float fAdd2 = 80.0;
float fRedMult = 0.6f;
float fGreenMult = 1.0f;
float fBlueMult = 1.4f;
float fAlphaMult = 500.0f;
float fAlphaBase = 30.0f;
float fRandomMoveDiv = 8.0f;
float fRandomDamp = 0.99f;
float fNormMult = 2.0f;
float fNormMultB = 1.0f;
float fBumpScale = 1.5;
float fBumpTexRepeat = 2.0;
float fNormalDirectionScalar1 = 2.0f;
float fNormalDirectionScalar2 = 1.0f;
bool bTestDoNormals = true;
float fSeaBedZ = 25.0f;
float aAlphaFade[5] = {0.4f, 1.0f, 0.2f, 1.0f,
                       0.4f}; // CWaterLevel::RenderWakeSegment
float fFlatWaterBlendRange = 0.05f;
float fStartBlendDistanceAdd = 64.0f;
float fMinWaterAlphaMult = -30.0f;

// The mask is world coordinates, one cell per SMALL_SECTOR_SIZE, laid out x
// first like the classic page. -1 is land, anything else indexes ms_aWaterZs.
static inline int8 &MaskCell(int32 mx, int32 my) {
  return CWaterLevel::ms_pWaterMask[mx * CWaterLevel::ms_nWaterMaskHeight + my];
}

static bool AllocWaterMask(int32 width, int32 height) {
  if (width <= 0 || height <= 0)
    return false;

  CWaterLevel::ms_pWaterMask = (int8 *)malloc(width * height);
  if (CWaterLevel::ms_pWaterMask == nil)
    return false;

  // no picture yet: the nearest one answers for the gaps
  memset(CWaterLevel::ms_pWaterMask, MASK_GAP, width * height);
  CWaterLevel::ms_nWaterMaskWidth = width;
  CWaterLevel::ms_nWaterMaskHeight = height;
  return true;
}

static void FreeWaterMask(void) {
  free(CWaterLevel::ms_pWaterMask);
  CWaterLevel::ms_pWaterMask = nil;
  CWaterLevel::ms_nWaterMaskWidth = 0;
  CWaterLevel::ms_nWaterMaskHeight = 0;
}

// data/watermask.toml places pictures of the water mask:
//
//     levels = [6.0]                     shared by every picture
//
//     [[mask]]
//     image  = "water/defaultmask.png"  relative to data/
//     origin = [-2448.0, -2048.0]        world corner of the first cell
//     levels = [6.0, 0.0]                optional, this picture's own table
//     sea    = 6.0                       optional, water outside this picture
//
// A picture colour is an index into its own levels: white is 0,
// (255, 255-32i, 0) is i, black is land. `sea` is the height of the open water
// around that picture and defaults to levels[0], so a copy of the map keeps its
// own sea all the way out; where two pictures are near, the nearest one owns
// the water. A cell outside every picture is open sea. The same picture can be
// placed several times and several pictures can be used; each picture keeps its
// cells in a .bin next to it, rebuilt when the picture is newer.
struct WaterMaskPlacement {
  std::string image;
  float originX, originY;
  std::vector<float> levels; // empty means "use the shared table"
  float sea;                 // height outside this picture
  bool hasSea;
  int32 seaIndex; // index into ms_aWaterZs, filled at load
  int32 x0, y0;   // first cell in world cell coordinates
  int32 width, height;
  int8 *cells;
};

// Kept after loading for the open-sea fallback; the cells themselves are freed
// once the union raster is built.
static std::vector<WaterMaskPlacement> ms_aWaterMasks;

// Which sea a point outside the pictures belongs to: the nearest picture owns
// it, so an island keeps its own height all the way out. Ties go to the later
// placement, the same as overlapping pictures.
static int8 OpenSeaAt(int32 x, int32 y) {
  if (ms_aWaterMasks.empty())
    return CWaterLevel::ms_nOpenSeaLevel;

  int8 best = CWaterLevel::ms_nOpenSeaLevel;
  int64 bestDist = 0x7fffffffffffffffLL;

  for (size_t i = 0; i < ms_aWaterMasks.size(); i++) {
    const WaterMaskPlacement &mask = ms_aWaterMasks[i];

    int64 dx = 0, dy = 0;

    if (x < mask.x0)
      dx = mask.x0 - x;
    else if (x >= mask.x0 + mask.width)
      dx = x - (mask.x0 + mask.width) + 1;
    if (y < mask.y0)
      dy = mask.y0 - y;
    else if (y >= mask.y0 + mask.height)
      dy = y - (mask.y0 + mask.height) + 1;

    int64 dist = dx * dx + dy * dy;

    if (dist <= bestDist) {
      bestDist = dist;
      best = (int8)mask.seaIndex;
    }
  }

  return best;
}

// Black is land, white is level 0, (255, 255-32i, 0) is level i; a drawn
// picture with other colours goes by brightness.
static int8 WaterMaskColour(int r, int g, int b) {
  if (r == 0 && g == 0 && b == 0)
    return NO_WATER;
  if (r == 255 && g == 255 && b == 255)
    return 0;
  for (int level = 1; level < 8; level++)
    if (r == 255 && g == Max(0, 255 - 32 * level) && b == 0)
      return level;
  return (r + g + b) / 3 < 128 ? NO_WATER : 0;
}

// Image paths in the TOML are relative to data/, and a mod can provide them
// like any other file.
static void ResolveWaterPath(const char *name, char *out, int outSize) {
  char relative[FILEMGR_PATH_SIZE];
  char resolved[FILEMGR_PATH_SIZE];

  snprintf(relative, sizeof(relative), "data\\%s", name);

  if (CModLoader::Resolve(relative, resolved, sizeof(resolved)))
    snprintf(out, outSize, "%s", resolved);
  else
    snprintf(out, outSize, "%s%s", CFileMgr::GetRootDirName(), relative);
}

static bool WaterFileStamp(const char *path, uint64 *stamp) {
  CPFileInfo attributes;

  if (!CPGetFileInfo(path, &attributes))
    return false;

  *stamp = attributes.stamp;
  return true;
}

// The cells of one picture, cached next to it as "WMK1", width, height, cells.
static void MaskCachePath(const char *imagePath, char *out, int outSize) {
  snprintf(out, outSize, "%s", imagePath);
  char *dot = strrchr(out, '.');
  if (dot != nil)
    strcpy(dot, ".bin");
  else
    strcat(out, ".bin");
}

static bool ReadMaskCache(const char *path, int8 **cells, int32 *width,
                          int32 *height) {
  FILE *f = fcaseopen(path, "rb");
  if (f == nil)
    return false;

  char magic[4];
  int32 w, h;

  if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "WMK1", 4) != 0 ||
      fread(&w, 4, 1, f) != 1 || fread(&h, 4, 1, f) != 1 || w <= 0 || h <= 0) {
    fclose(f);
    return false;
  }

  int8 *buf = (int8 *)malloc((size_t)w * h);
  if (buf == nil || fread(buf, 1, (size_t)w * h, f) != (size_t)w * h) {
    free(buf);
    fclose(f);
    return false;
  }

  fclose(f);
  *cells = buf;
  *width = w;
  *height = h;
  return true;
}

static void WriteMaskCache(const char *path, const int8 *cells, int32 width,
                           int32 height) {
  FILE *f = fopen(path, "wb");
  if (f == nil)
    return;

  fwrite("WMK1", 1, 4, f);
  fwrite(&width, 4, 1, f);
  fwrite(&height, 4, 1, f);
  fwrite(cells, 1, (size_t)width * height, f);
  fclose(f);
}

// One picture's cells, from its cache when the picture did not change since,
// otherwise decoded from the PNG and written back.
static bool LoadMaskPicture(const char *imageName, int8 **cells, int32 *width,
                            int32 *height) {
  char imagePath[FILEMGR_PATH_SIZE];
  char cachePath[FILEMGR_PATH_SIZE];
  uint64 imageStamp, cacheStamp;

  ResolveWaterPath(imageName, imagePath, sizeof(imagePath));
  MaskCachePath(imagePath, cachePath, sizeof(cachePath));

  bool haveImage = WaterFileStamp(imagePath, &imageStamp);

  if (ReadMaskCache(cachePath, cells, width, height)) {
    if (!haveImage ||
        (WaterFileStamp(cachePath, &cacheStamp) && cacheStamp >= imageStamp))
      return true;

    // the picture is newer than the cells compiled from it
    free(*cells);
    *cells = nil;
  }

  if (!haveImage) {
    printf("watermask: %s is missing\n", imageName);
    return false;
  }

  RwImage *image = rw::readPNG(imagePath);
  if (image == nil) {
    printf("watermask: cannot decode %s\n", imageName);
    return false;
  }

  bool ok = false;

  if ((image->depth == 24 || image->depth == 32) && image->width > 0 &&
      image->height > 0) {
    int8 *buf = (int8 *)malloc((size_t)image->width * image->height);
    if (buf != nil) {
      int bytes = image->depth / 8;
      for (int x = 0; x < image->width; x++)
        for (int y = 0; y < image->height; y++) {
          uint8 *p = image->pixels + (y * image->width + x) * bytes;
          buf[x * image->height + y] = WaterMaskColour(p[0], p[1], p[2]);
        }
      *cells = buf;
      *width = image->width;
      *height = image->height;
      WriteMaskCache(cachePath, buf, *width, *height);
      ok = true;
    }
  } else
    printf("watermask: %s is %dx%d depth %d, need an RGB or RGBA PNG\n",
           imageName, image->width, image->height, image->depth);

  image->destroy();
  return ok;
}

static void ReadLevelArray(toml::array *array, std::vector<float> &levels) {
  if (array == nil)
    return;

  for (auto &z : *array) {
    if (levels.size() >= ARRAY_SIZE(CWaterLevel::ms_aWaterZs))
      break;

    levels.push_back((float)z.value_or(0.0));
  }
}

static bool LoadWaterMaskConfig(std::vector<WaterMaskPlacement> &placements) {
  toml::table config;
  std::string path =
      std::string(CFileMgr::GetRootDirName()) + "data\\watermask.toml";

  try {
    char corrected[FILEMGR_PATH_SIZE];
    config =
        toml::parse_file(CPReadPath(path.c_str(), corrected, sizeof(corrected)));
  } catch (const toml::parse_error &) {
    return false;
  }

  std::vector<float> sharedLevels;
  ReadLevelArray(config["levels"].as_array(), sharedLevels);

  toml::array *masks = config["mask"].as_array();
  if (masks == nil) {
    // levels without a picture still answer for the whole world
    for (size_t i = 0; i < sharedLevels.size(); i++)
      WaterLevelIndex(sharedLevels[i]);
    return false;
  }

  for (auto &entry : *masks) {
    toml::table *mask = entry.as_table();
    if (mask == nil)
      continue;

    std::string image = (*mask)["image"].value_or(std::string());
    toml::array *origin = (*mask)["origin"].as_array();

    if (image.empty() || origin == nil || origin->size() < 2) {
      printf("watermask: a [[mask]] entry needs image and origin\n");
      continue;
    }

    WaterMaskPlacement placement;
    placement.image = image;
    placement.originX = (float)(*origin)[0].value_or(0.0);
    placement.originY = (float)(*origin)[1].value_or(0.0);
    placement.hasSea = false;
    placement.sea = 0.0f;
    placement.seaIndex = 0;
    placement.x0 = 0;
    placement.y0 = 0;
    placement.width = 0;
    placement.height = 0;
    placement.cells = nil;

    ReadLevelArray((*mask)["levels"].as_array(), placement.levels);
    if (placement.levels.empty())
      placement.levels = sharedLevels;

    toml::node_view<toml::node> sea = (*mask)["sea"];
    if (sea.is_number()) {
      placement.sea = (float)sea.value_or(0.0);
      placement.hasSea = true;
    }

    placements.push_back(placement);
  }

  return !placements.empty();
}

static void InitialiseWaterMask(void) {
  std::vector<WaterMaskPlacement> placements;
  if (!LoadWaterMaskConfig(placements)) {
    printf("watermask: data/watermask.toml is missing or has no [[mask]]\n");
    return;
  }

  int32 minX = 0x7fffffff, minY = 0x7fffffff;
  int32 maxX = -0x7fffffff, maxY = -0x7fffffff;

  ms_aWaterMasks.clear();

  for (size_t i = 0; i < placements.size(); i++) {
    WaterMaskPlacement &mask = placements[i];

    if (!LoadMaskPicture(mask.image.c_str(), &mask.cells, &mask.width,
                         &mask.height))
      continue;

    mask.x0 = WaterCellX(mask.originX);
    mask.y0 = WaterCellY(mask.originY);

    if (mask.levels.empty()) {
      printf("watermask: %s has no levels, using 6.0\n", mask.image.c_str());
      mask.levels.push_back(6.0f);
    }

    // the water around the picture keeps its own height
    mask.seaIndex = WaterLevelIndex(mask.hasSea ? mask.sea : mask.levels[0]);

    if (mask.x0 < minX)
      minX = mask.x0;
    if (mask.y0 < minY)
      minY = mask.y0;
    if (mask.x0 + mask.width > maxX)
      maxX = mask.x0 + mask.width;
    if (mask.y0 + mask.height > maxY)
      maxY = mask.y0 + mask.height;

    ms_aWaterMasks.push_back(mask);
  }

  if (ms_aWaterMasks.empty()) {
    printf("watermask: no picture could be loaded, everything is open sea\n");
    return;
  }

  if (!AllocWaterMask(maxX - minX, maxY - minY)) {
    for (size_t i = 0; i < ms_aWaterMasks.size(); i++)
      free(ms_aWaterMasks[i].cells);
    ms_aWaterMasks.clear();
    return;
  }

  CWaterLevel::ms_nWaterMaskX0 = minX;
  CWaterLevel::ms_nWaterMaskY0 = minY;

  // in file order, so a later placement wins where two of them overlap
  for (size_t i = 0; i < ms_aWaterMasks.size(); i++) {
    WaterMaskPlacement &mask = ms_aWaterMasks[i];
    int8 remap[8];
    int32 bad = 0;

    for (int32 level = 0; level < 8; level++)
      remap[level] = level < (int32)mask.levels.size()
                         ? (int8)WaterLevelIndex(mask.levels[level])
                         : NO_WATER;

    for (int32 x = 0; x < mask.width; x++)
      for (int32 y = 0; y < mask.height; y++) {
        int8 value = mask.cells[x * mask.height + y];

        if (value >= 8) {
          bad++;
          value = NO_WATER;
        } else if (value >= 0)
          value = remap[value];

        MaskCell(mask.x0 - minX + x, mask.y0 - minY + y) = value;
      }

    if (bad)
      printf("watermask: %s has %d cells above its %d levels, those are land\n",
             mask.image.c_str(), bad, (int32)mask.levels.size());

    free(mask.cells);
    mask.cells = nil;
  }

  printf("water mask: %dx%d at (%d,%d), %d placements, %d levels, %d KB%s\n",
         maxX - minX, maxY - minY, minX, minY, (int)ms_aWaterMasks.size(),
         CWaterLevel::ms_nNoOfWaterLevels, (maxX - minX) * (maxY - minY) / 1024,
         (maxX - minX) * (maxY - minY) >= 1024 * 1024 ? " (spread out)" : "");

  for (size_t i = 0; i < ms_aWaterMasks.size(); i++)
    printf("watermask: %s at (%d,%d) %dx%d, %d levels, sea %.1f\n",
           ms_aWaterMasks[i].image.c_str(), ms_aWaterMasks[i].x0,
           ms_aWaterMasks[i].y0, ms_aWaterMasks[i].width,
           ms_aWaterMasks[i].height, (int)ms_aWaterMasks[i].levels.size(),
           CWaterLevel::ms_aWaterZs[ms_aWaterMasks[i].seaIndex]);
}

void CWaterLevel::Initialise(void) {
  ms_nNoOfWaterLevels = 0;
  ms_nOpenSeaLevel = 0;
  ms_pWaterMask = nil;
  ms_nWaterMaskWidth = 0;
  ms_nWaterMaskHeight = 0;
  ms_nWaterMaskX0 = 0;
  ms_nWaterMaskY0 = 0;

  // One mask describes the land of the whole map in world coordinates; the
  // pictures are the source and the cells next to them are the cache, placed
  // by data/watermask.toml.
  InitialiseWaterMask();

  // nothing usable: the classic sea, so the horizon still matches
  if (ms_nNoOfWaterLevels == 0) {
    ms_nNoOfWaterLevels = 1;
    ms_aWaterZs[0] = 6.0f;
  }

  // the fixes file is part of the installation, so make sure it is there for
  // the debug menu and for hand editing
  {
    char path[FILEMGR_PATH_SIZE];
    sprintf(path, "%sdata\\waterfix.toml", CFileMgr::GetRootDirName());
    if (!CPFileExists(path)) {
      FILE *f = fopen(path, "wb");
      if (f != nil) {
        fprintf(f,
                "# Water fixes, appended by the debug menu (Ctrl-M, Water).\n");
        fprintf(f, "# [[fix]] type = \"hole\" removes water, type = \"water\" "
                   "adds it.\n");
        fclose(f);
      }
    }
  }

  LoadWaterFixes();

  CTxdStore::PushCurrentTxd();

  int32 slot = CTxdStore::FindTxdSlot("particle");
  CTxdStore::SetCurrentTxd(slot);

  if (gpWaterTex == nil)
    gpWaterTex = RwTextureRead("waterclear256", nil);
  gpWaterRaster = RwTextureGetRaster(gpWaterTex);

  if (gpWaterEnvTex == nil)
    gpWaterEnvTex = RwTextureRead("waterreflection2", nil);
  gpWaterEnvRaster = RwTextureGetRaster(gpWaterEnvTex);

#ifdef PC_WATER
  if (gpWaterEnvBaseTex == nil)
    gpWaterEnvBaseTex = RwTextureRead("sandywater", nil);
  gpWaterEnvBaseRaster = RwTextureGetRaster(gpWaterEnvBaseTex);
#endif

  if (gpWaterWakeTex == nil)
    gpWaterWakeTex = RwTextureRead("waterwake", nil);
  gpWaterWakeRaster = RwTextureGetRaster(gpWaterWakeTex);

  CTxdStore::PopCurrentTxd();

  CreateWavyAtomic();

  printf("Done Initing waterlevels\n");
}

void CWaterLevel::Shutdown() {
  DestroyWavyAtomic();

#define _DELETE_TEXTURE(t)                                                     \
  if (t) {                                                                     \
    RwTextureDestroy(t);                                                       \
    t = nil;                                                                   \
  }

  _DELETE_TEXTURE(gpWaterTex);
  _DELETE_TEXTURE(gpWaterEnvTex);
  _DELETE_TEXTURE(gpWaterWakeTex);
  _DELETE_TEXTURE(gpWaterEnvBaseTex);

#undef _DELETE_TEXTURE
}

void CWaterLevel::CreateWavyAtomic() {
  RpGeometry *wavyGeometry;
  RpGeometry *maskGeometry;
  RpMaterial *wavyMaterial;
  RpMaterial *maskMaterial;

  RpTriangle *wavytlist;
  RpTriangle *masktlist;

  RpMorphTarget *wavyMorphTarget;
  RpMorphTarget *maskMorphTarget;

  RwSphere boundingSphere;

  RwV3d *wavyVert;
  RwV3d *wavyNormal;

  RwV3d *maskVert;
  RwV3d *maskNormal;

  RwFrame *wavyFrame;
  RwFrame *maskFrame;

  {
    wavyGeometry = RpGeometryCreate(17 * 17, 512,
                                    rpGEOMETRYTRISTRIP | rpGEOMETRYTEXTURED |
                                        rpGEOMETRYPRELIT | rpGEOMETRYNORMALS |
                                        rpGEOMETRYMODULATEMATERIALCOLOR);
#ifdef PC_WATER
    RpGeometryAddMorphTarget(wavyGeometry);
#endif
  }

  {
    maskGeometry = RpGeometryCreate(33 * 33, 2048,
                                    rpGEOMETRYTRISTRIP | rpGEOMETRYTEXTURED |
                                        rpGEOMETRYPRELIT | rpGEOMETRYNORMALS |
                                        rpGEOMETRYMODULATEMATERIALCOLOR);
#ifdef PC_WATER
    RpGeometryAddMorphTarget(maskGeometry);
#endif
  }

  {
    wavyMaterial = RpMaterialCreate();
    RpMaterialSetTexture(wavyMaterial, gpWaterTex);
    RwRGBA watercolor = {255, 255, 255, 192};
    RpMaterialSetColor(wavyMaterial, &watercolor);
  }

  {
    maskMaterial = RpMaterialCreate();
#ifdef PC_WATER
    RpMaterialSetTexture(maskMaterial, gpWaterEnvBaseTex);
#else
    RpMaterialSetTexture(maskMaterial, gpWaterTex);
#endif
    RwRGBA watercolor = {255, 255, 255, 192};
    RpMaterialSetColor(maskMaterial, &watercolor);
  }

  {
    wavytlist = RpGeometryGetTriangles(wavyGeometry);

    for (int32 i = 0; i < 16; i++) {
      for (int32 j = 0; j < 16; j++) {
        const RwUInt16 base = (RwUInt16)((16 + 1) * i + j);

        RpGeometryTriangleSetVertexIndices(wavyGeometry, wavytlist,
                                           (RwInt16)base, (RwInt16)(base + 1),
                                           (RwInt16)(base + 16 + 2));

        RpGeometryTriangleSetVertexIndices(
            wavyGeometry, (wavytlist + 1), (RwInt16)base,
            (RwInt16)(base + 16 + 2), (RwInt16)(base + 16 + 1));

        RpGeometryTriangleSetMaterial(wavyGeometry, wavytlist, wavyMaterial);

        RpGeometryTriangleSetMaterial(wavyGeometry, (wavytlist + 1),
                                      wavyMaterial);

        wavytlist += 2;
      }
    }
  }

  {
    masktlist = RpGeometryGetTriangles(maskGeometry);

    for (int32 i = 0; i < 32; i++) {
      for (int32 j = 0; j < 32; j++) {
        const RwUInt16 base = (RwUInt16)((32 + 1) * i + j);

        RpGeometryTriangleSetVertexIndices(maskGeometry, masktlist,
                                           (RwInt16)base, (RwInt16)(base + 1),
                                           (RwInt16)(base + 32 + 2));

        RpGeometryTriangleSetVertexIndices(
            maskGeometry, (masktlist + 1), (RwInt16)base,
            (RwInt16)(base + 32 + 2), (RwInt16)(base + 32 + 1));

        RpGeometryTriangleSetMaterial(maskGeometry, masktlist, maskMaterial);

        RpGeometryTriangleSetMaterial(maskGeometry, (masktlist + 1),
                                      maskMaterial);

        masktlist += 2;
      }
    }
  }

  {
    wavyMorphTarget = RpGeometryGetMorphTarget(wavyGeometry, 0);
    wavyVert = RpMorphTargetGetVertices(wavyMorphTarget);
    wavyNormal = RpMorphTargetGetVertexNormals(wavyMorphTarget);

    for (int32 i = 0; i < 17; i++) {
      for (int32 j = 0; j < 17; j++) {
        (*wavyVert).x = (float)i * 2.0f;
        (*wavyVert).y = (float)j * 2.0f;
        (*wavyVert).z = 0.0f;

        (*wavyNormal).x = 0.0f;
        (*wavyNormal).y = 0.0f;
        (*wavyNormal).z = 1.0f;

        wavyVert++;
        wavyNormal++;
      }
    }

    RpMorphTargetCalcBoundingSphere(wavyMorphTarget, &boundingSphere);
    RpMorphTargetSetBoundingSphere(wavyMorphTarget, &boundingSphere);
    RpGeometryUnlock(wavyGeometry);
  }

  {
    maskMorphTarget = RpGeometryGetMorphTarget(maskGeometry, 0);
    maskVert = RpMorphTargetGetVertices(maskMorphTarget);
    maskNormal = RpMorphTargetGetVertexNormals(maskMorphTarget);

    for (int32 i = 0; i < 33; i++) {
      for (int32 j = 0; j < 33; j++) {
        (*maskVert).x = (float)i * 2.0f;
        (*maskVert).y = (float)j * 2.0f;
        (*maskVert).z = 0.0f;

        (*maskNormal).x = 0.0f;
        (*maskNormal).y = 0.0f;
        (*maskNormal).z = 1.0f;

        maskVert++;
        maskNormal++;
      }
    }

    RpMorphTargetCalcBoundingSphere(maskMorphTarget, &boundingSphere);
    RpMorphTargetSetBoundingSphere(maskMorphTarget, &boundingSphere);
    RpGeometryUnlock(maskGeometry);
  }

  {
    wavyFrame = RwFrameCreate();
    ms_pWavyAtomic = RpAtomicCreate();
    RpAtomicSetGeometry(ms_pWavyAtomic, wavyGeometry, 0);
    RpAtomicSetFrame(ms_pWavyAtomic, wavyFrame);
    RpMaterialDestroy(wavyMaterial);
    RpGeometryDestroy(wavyGeometry);
  }

  {
    maskFrame = RwFrameCreate();
    ms_pMaskAtomic = RpAtomicCreate();
    RpAtomicSetGeometry(ms_pMaskAtomic, maskGeometry, 0);
    RpAtomicSetFrame(ms_pMaskAtomic, maskFrame);
    RpMaterialDestroy(maskMaterial);
    RpGeometryDestroy(maskGeometry);
  }

  static RwFrame *wakeEnvFrame;

  if (wakeEnvFrame == nil) {
    wakeEnvFrame = RwFrameCreate();
    RwMatrixSetIdentity(RwFrameGetMatrix(wakeEnvFrame));
    RwFrameUpdateObjects(wakeEnvFrame);
  }

  RpMatFXMaterialSetEffects(maskMaterial, rpMATFXEFFECTENVMAP);
  RpMatFXMaterialSetupEnvMap(maskMaterial, gpWaterEnvTex, wakeEnvFrame, TRUE,
                             fEnvScale);
  RpMatFXAtomicEnableEffects(ms_pMaskAtomic);
}

void CWaterLevel::DestroyWavyAtomic() {
#define _DELETE_ATOMIC(a)                                                      \
  {                                                                            \
    RwFrame *frame;                                                            \
    frame = RpAtomicGetFrame(a);                                               \
    RpAtomicDestroy(a);                                                        \
    RwFrameDestroy(frame);                                                     \
  }

  _DELETE_ATOMIC(ms_pWavyAtomic);
  _DELETE_ATOMIC(ms_pMaskAtomic);

#undef _DELETE_ATOMIC
}

// The mask covers the land of the map in world coordinates. A cell outside it
// is open sea, which is what lets the water be everywhere without a bigger
// grid and without knowing anything about how the map was assembled.
int8 CWaterLevel::GetBlock(int x, int y) {
  if (ms_pWaterFixes && !ms_pWaterFixes->empty()) {
    auto it = ms_pWaterFixes->find(WaterCellKey(x, y));

    if (it != ms_pWaterFixes->end())
      return it->second;
  }

  int32 mx = x - ms_nWaterMaskX0;
  int32 my = y - ms_nWaterMaskY0;

  if (ms_pWaterMask != nil && (uint32)mx < (uint32)ms_nWaterMaskWidth &&
      (uint32)my < (uint32)ms_nWaterMaskHeight) {
    int8 value = MaskCell(mx, my);

    // a gap inside the raster still belongs to the nearest picture
    if (value != MASK_GAP)
      return value;
  }

  return OpenSeaAt(x, y);
}

int8 CWaterLevel::GetCoarseBlock(int x, int y) {
  int8 b;

  if ((b = GetBlock(2 * x + 0, 2 * y + 0)) >= 0)
    return b;
  if ((b = GetBlock(2 * x + 1, 2 * y + 0)) >= 0)
    return b;
  if ((b = GetBlock(2 * x + 0, 2 * y + 1)) >= 0)
    return b;
  if ((b = GetBlock(2 * x + 1, 2 * y + 1)) >= 0)
    return b;

  return NO_WATER;
}

// One waterfix file. Entries are keyed by cell, so a later file (a mod) simply
// wins over an earlier one for the same cell. The file is TOML:
//
//     [[fix]]
//     type = "hole"          or "water"
//     x = -201.0
//     y = -1502.0
//     # x2 = ..., y2 = ...  for a rectangle
//     # z = 6.0             for water
void CWaterLevel::LoadWaterFixFile(const char *path) {
  toml::table config;
  int fixes = 0;

  try {
    char corrected[FILEMGR_PATH_SIZE];
    config = toml::parse_file(CPReadPath(path, corrected, sizeof(corrected)));
  } catch (const toml::parse_error &) {
    debug("waterfix: cannot parse %s\n", path);
    return;
  }

  toml::array *list = config["fix"].as_array();
  if (list == nil) {
    debug("waterfix: %s has no [[fix]] entries\n", path);
    return;
  }

  for (auto &entry : *list) {
    toml::table *fix = entry.as_table();
    if (fix == nil)
      continue;

    std::string type = (*fix)["type"].value_or(std::string());
    float x = (float)(*fix)["x"].value_or(0.0);
    float y = (float)(*fix)["y"].value_or(0.0);
    float x2 = (float)(*fix)["x2"].value_or((double)x);
    float y2 = (float)(*fix)["y2"].value_or((double)y);

    if (type == "hole") {
      AddWaterFixRect(NO_WATER, x, y, x2, y2);
      fixes++;
    } else if (type == "water") {
      float z = (float)(*fix)["z"].value_or(
          (double)ms_aWaterZs[OpenSeaAt(WaterCellX(x), WaterCellY(y))]);
      AddWaterFixRect(WaterLevelIndex(z), x, y, x2, y2);
      fixes++;
    } else
      debug("waterfix: %s: unknown fix type\n", path);
  }

  debug("waterfix: %s, %d fixes\n", path, fixes);
}

void CWaterLevel::LoadWaterFixes(void) {
  if (!ms_pWaterFixes)
    ms_pWaterFixes = new std::unordered_map<uint64, int8>;
  else
    ms_pWaterFixes->clear();

  // the game's file first, by absolute path so the modloader cannot answer
  // with a mod's copy as if it were the original
  std::string root = CFileMgr::GetRootDirName();
  const char *replaced = CModLoader::GetOverrideFile("data\\waterfix.toml");
  LoadWaterFixFile(replaced ? replaced
                            : (root + "data\\waterfix.toml").c_str());

  const char *relative = "data\\waterfix.toml";
  int modFiles = CModLoader::GetProvidedFileCount(relative);
  for (int i = 0; i < modFiles; i++) {
    const char *path = CModLoader::GetProvidedFile(relative, i);
    if (path != nil)
      LoadWaterFixFile(path);
  }

  debug("waterfix: %d cells from %d mod files\n", (int)ms_pWaterFixes->size(),
        modFiles);
}

void CWaterLevel::ToggleWaterFixAtPlayer(void) {
  CEntity *player = FindPlayerEntity();

  if (!player)
    return;

  CVector pos = player->GetPosition();
  int32 cx = WaterCellX(pos.x);
  int32 cy = WaterCellY(pos.y);
  int8 value = GetBlock(cx, cy) >= 0 ? NO_WATER : OpenSeaAt(cx, cy);

  (*ms_pWaterFixes)[WaterCellKey(cx, cy)] = value;
  AppendWaterFixLine(cx, cy, value);

  printf("waterfix: cell (%d,%d) world (%.0f,%.0f) -> %s", cx, cy,
         WaterCellWorldX(cx) + SMALL_SECTOR_SIZE * 0.5f,
         WaterCellWorldY(cy) + SMALL_SECTOR_SIZE * 0.5f,
         value == NO_WATER ? "hole" : "water");
  if (value != NO_WATER)
    printf(" z=%.1f", ms_aWaterZs[value]);
  printf("\n");
}

void CWaterLevel::DumpWaterAtPlayer(void) {
  CEntity *player = FindPlayerEntity();

  if (!player)
    return;

  CVector pos = player->GetPosition();
  int32 cx = WaterCellX(pos.x);
  int32 cy = WaterCellY(pos.y);
  int8 v = GetBlock(cx, cy);
  bool edited =
      ms_pWaterFixes && ms_pWaterFixes->count(WaterCellKey(cx, cy)) != 0;

  printf("water dump: player (%.1f, %.1f, %.1f)\n", pos.x, pos.y, pos.z);
  printf("  mask: %s, open sea z %.1f\n",
         ms_pWaterMask != nil ? "watermask" : "none",
         ms_aWaterZs[OpenSeaAt(cx, cy)]);
  printf("  cell (%d,%d) centre (%.1f,%.1f) value %d%s", cx, cy,
         WaterCellWorldX(cx) + SMALL_SECTOR_SIZE * 0.5f,
         WaterCellWorldY(cy) + SMALL_SECTOR_SIZE * 0.5f, v,
         edited ? " (edited)" : "");
  if (v >= 0)
    printf(" z=%.1f", ms_aWaterZs[v]);
  printf("\n");

  if (ms_pWaterMask != nil) {
    int32 mx = cx - ms_nWaterMaskX0;
    int32 my = cy - ms_nWaterMaskY0;
    bool inside = mx >= 0 && mx < ms_nWaterMaskWidth && my >= 0 &&
                  my < ms_nWaterMaskHeight;

    printf("  mask %dx%d at (%d,%d): cell (%d,%d)", ms_nWaterMaskWidth,
           ms_nWaterMaskHeight, ms_nWaterMaskX0, ms_nWaterMaskY0, mx, my);
    if (inside)
      printf(" value %d", MaskCell(mx, my));
    else
      printf(" outside, open sea");
    printf("\n");
  }
}

bool CWaterLevel::GetWaterLevel(float fX, float fY, float fZ, float *pfOutLevel,
                                bool bDontCheckZ) {
  int32 x = WaterCellX(fX);
  int32 y = WaterCellY(fY);

  int8 nBlock = GetBlock(x, y);

  if (nBlock == NO_WATER)
    return false;

  ASSERT(pfOutLevel != nil);
  *pfOutLevel = ms_aWaterZs[nBlock];

  float fAngle = (CTimer::GetTimeInMilliseconds() & 4095) * (TWOPI / 4096.0f);

  float fWave =
      Sin((WATER_UNSIGN_Y(fY) - y * SMALL_SECTOR_SIZE +
           WATER_UNSIGN_X(fX + WATER_X_OFFSET) - x * SMALL_SECTOR_SIZE)

              * (TWOPI / SMALL_SECTOR_SIZE) +
          fAngle);

  float fWindFactor = CWeather::WindClipped * 0.4f + 0.2f;

  *pfOutLevel += fWave * fWindFactor;

  if (bDontCheckZ == false && (*pfOutLevel - fZ) > 3.0f) {
    *pfOutLevel = 0.0f;
    return false;
  }

  return true;
}

bool CWaterLevel::GetWaterLevelNoWaves(float fX, float fY, float fZ,
                                       float *pfOutLevel) {
  int32 x = WaterCellX(fX);
  int32 y = WaterCellY(fY);

  int8 nBlock = GetBlock(x, y);

  if (nBlock == NO_WATER)
    return false;

  ASSERT(pfOutLevel != nil);
  *pfOutLevel = ms_aWaterZs[nBlock];

  return true;
}

float CWaterLevel::GetWaterWavesOnly(short x, short y) {
  float fAngle = (CTimer::GetTimeInMilliseconds() & 4095) * (TWOPI / 4096.0f);

  float fWindFactor = CWeather::WindClipped * 0.7f + 0.3f;

  float fWave =
      Sin(float(float(4 * y + 4 * x) * (TWOPI / SMALL_SECTOR_SIZE)) + fAngle);

  return fWave * fWindFactor;
}

CVector CWaterLevel::GetWaterNormal(float fX, float fY) {
  // TODO: BUG ? no x offset

  int32 x = WATER_TO_SMALL_SECTOR_X(fX);
  int32 y = WATER_TO_SMALL_SECTOR_Y(fY);

  float fAngle = (CTimer::GetTimeInMilliseconds() & 4095) * (TWOPI / 4096.0f);
  float fWindFactor = CWeather::WindClipped * 0.4f + 0.2f;

  float _fWave = (WATER_UNSIGN_Y(fY) - y * SMALL_SECTOR_SIZE +
                  WATER_UNSIGN_X(fX) - x * SMALL_SECTOR_SIZE) *
                     (TWOPI / SMALL_SECTOR_SIZE) +
                 fAngle;

  CVector vA(1.0f, 0.0f,
             fWindFactor * (TWOPI / SMALL_SECTOR_SIZE) * Cos(_fWave));
  CVector vB(0.0f, 1.0f,
             fWindFactor * (TWOPI / SMALL_SECTOR_SIZE) * Cos(_fWave));

  CVector norm = CrossProduct(vA, vB);

  norm.Normalise();

  return norm;
}

inline float _GetWaterDrawDist() {
  if (TheCamera.GetPosition().z < 15.0f)
    return 2400.0f;
  if (TheCamera.GetPosition().z > 60.0f)
    return 4000.0f;
  return (TheCamera.GetPosition().z + -15.0f) * 1600.0f / 45.0f + 2400.0f;
}

inline float _GetWavyDrawDist() {
  if (FindPlayerVehicle() && FindPlayerVehicle()->IsBoat())
    return 120.0f;
  else
    return 70.0f;
}

inline void _GetCamBounds(bool *bUseCamStartY, bool *bUseCamEndY,
                          bool *bUseCamStartX, bool *bUseCamEndX) {
  if (TheCamera.GetForward().z > -0.8f) {
    if (Abs(TheCamera.GetForward().x) > Abs(TheCamera.GetForward().y)) {
      if (TheCamera.GetForward().x > 0.0f)
        *bUseCamStartX = true;
      else
        *bUseCamEndX = true;
    } else {
      if (TheCamera.GetForward().y > 0.0f)
        *bUseCamStartY = true;
      else
        *bUseCamEndY = true;
    }
  }
}

inline bool _IsColideWithBlock(int32 x, int32 y, int32 &block) {
  for (int32 i = 0; i < 3; i++) {
    for (int32 j = 0; j < 3; j++) {
      block = CWaterLevel::GetBlock(x + i, y + j);

      if (block >= 0)
        return true;
    }
  }

  return false;
}

inline float SectorRadius(float fSize) {
  return Sqrt(Pow(fSize, 2) + Pow(fSize, 2));
}

void CWaterLevel::RenderWater() {
//"Custom" Don't Render Water Toggle
#ifndef MASTER
  if (gbDontRenderWater)
    return;
#endif
  bool bUseCamEndX = false;
  bool bUseCamStartY = false;

  bool bUseCamStartX = false;
  bool bUseCamEndY = false;

  if (!CGame::CanSeeWaterFromCurrArea())
    return;

  _GetCamBounds(&bUseCamStartY, &bUseCamEndY, &bUseCamStartX, &bUseCamEndX);

  float fHugeSectorMaxRenderDist = _GetWaterDrawDist();
  float fHugeSectorMaxRenderDistSqr = SQR(fHugeSectorMaxRenderDist);

  float windAddUV = CWeather::WindClipped * 0.0005f + 0.0006f;
  // the scroll is per frame, so scale it by the real frame delta to keep the
  // same speed at any frame rate (1.0 at the 30 fps the game was tuned for)
  float frameScale = CTimer::GetFrameDelta() * 30.0f;
  windAddUV *= frameScale;

  float fAngle = (CTimer::GetTimeInMilliseconds() & 4095) * (TWOPI / 4096.0f);

  if (!CTimer::GetIsPaused()) {
    TEXTURE_ADDU += windAddUV;
    TEXTURE_ADDV += windAddUV;

    _TEXTURE_MASK_ADDU +=
        (Sin(fAngle) * 0.0005f + 1.1f * windAddUV) * frameScale;
    _TEXTURE_MASK_ADDV -=
        (Cos(fAngle * 1.3f) * 0.0005f + 1.2f * windAddUV) * frameScale;

    _TEXTURE_WAKE_ADDU -= (Sin(fAngle) * 0.0003f + windAddUV) * frameScale;
    _TEXTURE_WAKE_ADDV +=
        (Cos(fAngle * 0.7f) * 0.0003f + windAddUV) * frameScale;
  }

  if (_TEXTURE_MASK_ADDU >= 1.0f)
    _TEXTURE_MASK_ADDU = 0.0f;
  if (_TEXTURE_MASK_ADDV >= 1.0f)
    _TEXTURE_MASK_ADDV = 0.0f;

  if (_TEXTURE_WAKE_ADDU >= 1.0f)
    _TEXTURE_WAKE_ADDU = 0.0f;
  if (_TEXTURE_WAKE_ADDV >= 1.0f)
    _TEXTURE_WAKE_ADDV = 0.0f;

  if (TEXTURE_ADDU >= 1.0f)
    TEXTURE_ADDU = 0.0f;
  if (TEXTURE_ADDV >= 1.0f)
    TEXTURE_ADDV = 0.0f;

#ifdef PC_WATER
  _fWaterZOffset = CWeather::WindClipped * 0.5f + 0.25f;
#endif

  RwRGBA color = {0, 0, 0, 255};

  color.red = CTimeCycle::GetWaterRed();
  color.green = CTimeCycle::GetWaterGreen();
  color.blue = CTimeCycle::GetWaterBlue();

#ifndef PC_WATER
  RwRGBA colorUnderwater = {0, 0, 0, 255};
  colorUnderwater.red = (uint32)(0.8f * (float)colorUnderwater.red);
  colorUnderwater.green = (uint32)(0.8f * (float)colorUnderwater.green);
  colorUnderwater.blue = (uint32)(0.8f * (float)colorUnderwater.blue);
#endif

  TempBufferVerticesStored = 0;
  TempBufferIndicesStored = 0;

#ifndef PC_WATER
  WavesCalculatedThisFrame = false;
#endif

  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)gpWaterRaster);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDZERO);

  CVector2D camPos(TheCamera.GetPosition().x, TheCamera.GetPosition().y);

  int32 nStartX = WaterHugeIndexX(camPos.x - fHugeSectorMaxRenderDist);
  int32 nEndX = WaterHugeIndexX(camPos.x + fHugeSectorMaxRenderDist) + 1;
  int32 nStartY = WaterHugeIndexY(camPos.y - fHugeSectorMaxRenderDist);
  int32 nEndY = WaterHugeIndexY(camPos.y + fHugeSectorMaxRenderDist) + 1;

  if (bUseCamStartX)
    nStartX = WaterHugeIndexX(camPos.x);
  if (bUseCamEndX)
    nEndX = WaterHugeIndexX(camPos.x);
  if (bUseCamStartY)
    nStartY = WaterHugeIndexY(camPos.y);
  if (bUseCamEndY)
    nEndY = WaterHugeIndexY(camPos.y);

  // no clamp to a grid size: the page lookups answer for any coordinate

  // DIAGNOSTIC (temporary): what the near water decides, and specifically what
  // it decides at the shore the chain's floor ends on. A sector that is not
  // drawn, or one that is drawn with a level of -1, is the answer being looked
  // for; the counts say whether the water came back at all.
  int diagDrawn = 0, diagLand = 0, diagFar = 0, diagCulled = 0;
  {
    static uint32 lastWaterDiag;
    uint32 f = CTimer::GetRenderFrameCounter();
    if (f - lastWaterDiag > 90) {
      lastWaterDiag = f;
      int32 px = WaterHugeIndexX(-650.0f);
      int32 py = WaterHugeIndexY(1450.0f);
      LOGD(LOGCAT_RENDERER,
           "water: zone %d, draw dist %.0f, cam %.0f %.0f %.0f fwd %.2f, "
           "sectors x %d..%d y %d..%d, cam bounds %d%d%d%d; plate sector %d,%d "
           "coarse %d %d %d %d fine %d %d %d %d\n",
           CGame::CanSeeWaterFromCurrArea() ? 1 : 0,
           (double)_GetWaterDrawDist(), (double)camPos.x, (double)camPos.y,
           (double)TheCamera.GetPosition().z, (double)TheCamera.GetForward().z,
           nStartX, nEndX, nStartY, nEndY, bUseCamStartY, bUseCamEndY,
           bUseCamStartX, bUseCamEndX, px, py, GetCoarseBlock(2 * px, 2 * py),
           GetCoarseBlock(2 * px + 1, 2 * py), GetCoarseBlock(2 * px, 2 * py + 1),
           GetCoarseBlock(2 * px + 1, 2 * py + 1), GetBlock(4 * px, 4 * py),
           GetBlock(4 * px + 1, 4 * py), GetBlock(4 * px, 4 * py + 1),
           GetBlock(4 * px + 1, 4 * py + 1));
    }
  }

  for (int32 x = nStartX; x <= nEndX; x++) {
    for (int32 y = nStartY; y <= nEndY; y++) {
      int8 b00 = GetCoarseBlock(2 * x + 0, 2 * y + 0);
      int8 b10 = GetCoarseBlock(2 * x + 1, 2 * y + 0);
      int8 b01 = GetCoarseBlock(2 * x + 0, 2 * y + 1);
      int8 b11 = GetCoarseBlock(2 * x + 1, 2 * y + 1);

      if (b00 < 0 && b10 < 0 && b01 < 0 && b11 < 0)
        diagLand++;

      if (b00 >= 0 || b10 >= 0 || b01 >= 0 || b11 >= 0) {
        float fX = WATER_FROM_HUGE_SECTOR_X(x) - WATER_X_OFFSET;
        float fY = WATER_FROM_HUGE_SECTOR_Y(y);

        CVector2D vecHugeSectorCentre(fX + HUGE_SECTOR_SIZE / 2,
                                      fY + HUGE_SECTOR_SIZE / 2);

        float fHugeSectorDistToCamSqr =
            (camPos - vecHugeSectorCentre).MagnitudeSqr();

        if (fHugeSectorMaxRenderDistSqr > fHugeSectorDistToCamSqr) {
          if (!TheCamera.IsSphereVisible(
                  CVector(vecHugeSectorCentre.x, vecHugeSectorCentre.y, 0.0f),
                  SectorRadius(HUGE_SECTOR_SIZE)))
            diagCulled++;
          else {
#ifndef PC_WATER
            WavesCalculatedThisFrame = true;
#endif

            float fZ = 0.0f;

            if (b00 >= 0)
              fZ = ms_aWaterZs[b00];
            if (b10 >= 0)
              fZ = ms_aWaterZs[b10];
            if (b01 >= 0)
              fZ = ms_aWaterZs[b01];
            if (b11 >= 0)
              fZ = ms_aWaterZs[b11];

            diagDrawn++;
            if (fHugeSectorDistToCamSqr >= SQR(500.0f)) {
              // One quad per cell unless the whole sector is the
              // same level (the open sea). A single 128 unit quad
              // decided by any of its 16 cells painted up to 128
              // units of water over land: visible in a garage
              // whose floor is below the sea, where it hangs over
              // the floor and nothing in the game treats it as
              // water.
              int8 level = -1;
              bool allWater = true;

              for (int32 cx = 0; cx < 4 && allWater; cx++)
                for (int32 cy = 0; cy < 4; cy++) {
                  int8 v = GetBlock(4 * x + cx, 4 * y + cy);

                  if (v < 0) {
                    allWater = false;
                    break;
                  }
                  if (level < 0)
                    level = v;
                  else if (level != v) {
                    allWater = false;
                    break;
                  }
                }

              if (allWater)
                RenderOneFlatHugeWaterPoly(fX, fY, ms_aWaterZs[level], color);
              else
                for (int32 cx = 0; cx < 4; cx++)
                  for (int32 cy = 0; cy < 4; cy++) {
                    int8 v = GetBlock(4 * x + cx, 4 * y + cy);

                    if (v >= 0)
                      RenderOneFlatSmallWaterPoly(WaterCellWorldX(4 * x + cx),
                                                  WaterCellWorldY(4 * y + cy),
                                                  ms_aWaterZs[v], color);
                  }
            } else {
#ifndef PC_WATER
              if (m_bRenderSeaBed)
                RenderOneSlopedUnderWaterPoly(fX, fY, fZ, colorUnderwater);
#endif
              // see RenderTransparentWater()
              ;
            }
          }
        }
      }
    }
  }

  /*
   -----------      ----------------------       ----------------------
  |    [N]    |    |       [ EndY ]       |     |       [  top ]       |
  |           |    |                      |     |                      |
  |[W] [0] [E]|    |[StartX]  []  [ EndX ]|     |[ left ]  []  [ right]|
  |           |    |                      |     |                      |
  |    [S]    |    |       [StartY]       |     |       [bottom]       |
   -----------      ----------------------       ----------------------


  [S] [StartY]  [bottom]
  [N] [EndY]    [top]
  [W] [StartX]  [left]
  [E] [EndX]    [right]

  [S]    -> [N] && [W]  -> [E]
  bottom -> top && left -> right
  */

  // Far sea plate. The near water only reaches the draw distance, so a ring
  // of 256 unit quads follows the camera and fills the horizon instead of
  // sitting at fixed coordinates around the original map. It takes the sea
  // height of the nearest picture, and a sector that is all land is left dry
  // so a far away map is not covered by the horizon.
  {
    const float fRingStep = EXTRAHUGE_SECTOR_SIZE;
    const int32 nRingInner = 8;
    const int32 nRingOuter = 20;
    float fRingX = Floor(camPos.x / fRingStep) * fRingStep;
    float fRingY = Floor(camPos.y / fRingStep) * fRingStep;

    for (int32 x = -nRingOuter; x <= nRingOuter; x++) {
      for (int32 y = -nRingOuter; y <= nRingOuter; y++) {
        if (Abs(x) <= nRingInner && Abs(y) <= nRingInner)
          continue;

        float fX = fRingX + x * fRingStep;
        float fY = fRingY + y * fRingStep;

        CVector2D vecCentre(fX + fRingStep / 2, fY + fRingStep / 2);

        if ((vecCentre - camPos).MagnitudeSqr() > SQR(nRingOuter * fRingStep))
          continue;

        float fSeaZ = ms_aWaterZs[OpenSeaAt(WaterCellX(vecCentre.x),
                                            WaterCellY(vecCentre.y))];

        bool land = GetBlock(WaterCellX(fX), WaterCellY(fY)) < 0 &&
                    GetBlock(WaterCellX(fX + fRingStep), WaterCellY(fY)) < 0 &&
                    GetBlock(WaterCellX(fX), WaterCellY(fY + fRingStep)) < 0 &&
                    GetBlock(WaterCellX(fX + fRingStep),
                             WaterCellY(fY + fRingStep)) < 0;

        if (!land &&
            TheCamera.IsSphereVisible(CVector(vecCentre.x, vecCentre.y, fSeaZ),
                                      SectorRadius(fRingStep)))
          // half a unit under the near water: it only shows where the
          // near water has ended, and never fights it for depth
          RenderOneFlatExtraHugeWaterPoly(fX, fY, fSeaZ - 0.5f, color);
      }
    }
  }
  RenderAndEmptyRenderBuffer(true);

  {
    static uint32 lastCount;
    uint32 f = CTimer::GetRenderFrameCounter();
    if (f - lastCount > 90) {
      lastCount = f;
      LOGD(LOGCAT_RENDERER, "water: near loop drew %d sectors, %d were all land, "
            "far sphere-culled %d of them\n", diagDrawn, diagLand, diagCulled);
    }
  }

  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);

  if (WavesCalculatedThisFrame) {
    RenderSeaBirds();
    RenderShipsOnHorizon();
    CParticle::HandleShipsAtHorizonStuff();
    HandleBeachToysStuff();
  }

  if (_bSeaLife)
    HandleSeaLifeForms();

  DefinedState();
}

void CWaterLevel::RenderTransparentWater(void) {
  bool bUseCamEndX = false;
  bool bUseCamStartY = false;

  bool bUseCamStartX = false;
  bool bUseCamEndY = false;

  _bSeaLife = false;

  if (!CGame::CanSeeWaterFromCurrArea())
    return;

  PUSH_RENDERGROUP("CWaterLevel::RenderTransparentWater");

  float fWaterDrawDist = _GetWavyDrawDist();
  float fWaterDrawDistLarge = fWaterDrawDist + 90.0f;
  float fWavySectorMaxRenderDistSqr = SQR(fWaterDrawDist);

  _GetCamBounds(&bUseCamStartY, &bUseCamEndY, &bUseCamStartX, &bUseCamEndX);

  float fHugeSectorMaxRenderDist = _GetWaterDrawDist();
  float fHugeSectorMaxRenderDistSqr = SQR(fHugeSectorMaxRenderDist);

  RenderBoatWakes();

  RwRGBA color;

  color.red = CTimeCycle::GetWaterRed();
  color.green = CTimeCycle::GetWaterGreen();
  color.blue = CTimeCycle::GetWaterBlue();
  color.alpha = 255;

  RwRGBA colorTrans;

  colorTrans.red = CTimeCycle::GetWaterRed();
  colorTrans.green = CTimeCycle::GetWaterGreen();
  colorTrans.blue = CTimeCycle::GetWaterBlue();
  colorTrans.alpha = CTimeCycle::GetWaterAlpha();

  TempBufferVerticesStored = 0;
  TempBufferIndicesStored = 0;

#ifndef PC_WATER
  WavesCalculatedThisFrame = false;
#endif

  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)gpWaterRaster);
#ifndef PC_WATER
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
#endif

  CVector2D camPos(TheCamera.GetPosition().x, TheCamera.GetPosition().y);

  int32 nStartX = WaterHugeIndexX(camPos.x - fHugeSectorMaxRenderDist);
  int32 nEndX = WaterHugeIndexX(camPos.x + fHugeSectorMaxRenderDist) + 1;
  int32 nStartY = WaterHugeIndexY(camPos.y - fHugeSectorMaxRenderDist);
  int32 nEndY = WaterHugeIndexY(camPos.y + fHugeSectorMaxRenderDist) + 1;

  if (bUseCamStartX)
    nStartX = WaterHugeIndexX(camPos.x);
  if (bUseCamEndX)
    nEndX = WaterHugeIndexX(camPos.x);
  if (bUseCamStartY)
    nStartY = WaterHugeIndexY(camPos.y);
  if (bUseCamEndY)
    nEndY = WaterHugeIndexY(camPos.y);

  // no clamp to a grid size: the page lookups answer for any coordinate

  for (int32 x = nStartX; x <= nEndX; x++) {
    for (int32 y = nStartY; y <= nEndY; y++) {
      int8 b00 = GetCoarseBlock(2 * x + 0, 2 * y + 0);
      int8 b10 = GetCoarseBlock(2 * x + 1, 2 * y + 0);
      int8 b01 = GetCoarseBlock(2 * x + 0, 2 * y + 1);
      int8 b11 = GetCoarseBlock(2 * x + 1, 2 * y + 1);

      if (b00 >= 0 || b10 >= 0 || b01 >= 0 || b11 >= 0) {
        float fX = WATER_FROM_HUGE_SECTOR_X(x) - WATER_X_OFFSET;
        float fY = WATER_FROM_HUGE_SECTOR_Y(y);

        CVector2D vecHugeSectorCentre(fX + HUGE_SECTOR_SIZE / 2,
                                      fY + HUGE_SECTOR_SIZE / 2);

        float fHugeSectorDistToCamSqr =
            (camPos - vecHugeSectorCentre).MagnitudeSqr();

        if (fHugeSectorMaxRenderDistSqr > fHugeSectorDistToCamSqr) {
          if (TheCamera.IsSphereVisible(
                  CVector(vecHugeSectorCentre.x, vecHugeSectorCentre.y, 0.0f),
                  SectorRadius(HUGE_SECTOR_SIZE))) {
            if (fHugeSectorDistToCamSqr >= SQR(500.0f)) {
              // see RenderWater()
              ;
            } else {
              for (int32 x2 = 2 * x; x2 <= 2 * x + 1; x2++) {
                for (int32 y2 = 2 * y; y2 <= 2 * y + 1; y2++) {
                  int8 nLargeBlock = GetCoarseBlock(x2, y2);

                  if (nLargeBlock >= 0) {
                    float fLargeX =
                        WATER_FROM_LARGE_SECTOR_X(x2) - WATER_X_OFFSET;
                    float fLargeY = WATER_FROM_LARGE_SECTOR_Y(y2);

                    CVector2D vecLargeSectorCentre(
                        fLargeX + LARGE_SECTOR_SIZE / 2,
                        fLargeY + LARGE_SECTOR_SIZE / 2);

                    float fLargeSectorDistToCamSqr =
                        (camPos - vecLargeSectorCentre).MagnitudeSqr();

                    if (fLargeSectorDistToCamSqr <
                        fHugeSectorMaxRenderDistSqr) {
                      if (TheCamera.IsSphereVisible(
                              CVector(vecLargeSectorCentre.x,
                                      vecLargeSectorCentre.y, 0.0f),
                              SectorRadius(LARGE_SECTOR_SIZE))) {
                        // Render four small(32x32) sectors, or one
                        // large(64x64).

                        //
                        //	       [N]
                        //	    ---------
                        //	    |0x1|1x1|
                        //	[W] --------- [E]
                        //	    |0x0|1x0|
                        //	    ---------
                        //	       [S]
                        //

                        float fLargeSectorDrawDistSqr =
                            SQR((fWaterDrawDistLarge + 16.0f));

                        if (fLargeSectorDistToCamSqr <
                            fLargeSectorDrawDistSqr) {
                          _bSeaLife = true;

                          float fZ;

                          // WS
                          int8 nWS = GetBlock(2 * x2 + 0, 2 * y2 + 0);

                          if (nWS >= 0) {
                            float fSmallX = fLargeX;
                            float fSmallY = fLargeY;

                            CVector2D vecSmallSectorCentre(
                                fSmallX + SMALL_SECTOR_SIZE / 2,
                                fSmallY + SMALL_SECTOR_SIZE / 2);

                            float fSmallSectorDistToCamSqr =
                                (camPos - vecSmallSectorCentre).MagnitudeSqr();
                            fZ = ms_aWaterZs[nWS];

                            if (fSmallSectorDistToCamSqr <
                                fWavySectorMaxRenderDistSqr)
                              RenderOneWavySector(fSmallX, fSmallY, fZ,
                                                  colorTrans);
                            else
                              RenderOneFlatSmallWaterPolyBlended(
                                  fSmallX, fSmallY, fZ, camPos.x, camPos.y,
                                  color, colorTrans, fWaterDrawDist);
                          }

                          // SE
                          int8 nSE = GetBlock(2 * x2 + 1, 2 * y2 + 0);

                          if (nSE >= 0) {
                            float fSmallX = fLargeX + (LARGE_SECTOR_SIZE / 2);
                            float fSmallY = fLargeY;

                            CVector2D vecSmallSectorCentre(
                                fSmallX + SMALL_SECTOR_SIZE / 2,
                                fSmallY + SMALL_SECTOR_SIZE / 2);

                            float fSmallSectorDistToCamSqr =
                                (camPos - vecSmallSectorCentre).MagnitudeSqr();
                            fZ = ms_aWaterZs[nSE];

                            if (fSmallSectorDistToCamSqr <
                                fWavySectorMaxRenderDistSqr)
                              RenderOneWavySector(fSmallX, fSmallY, fZ,
                                                  colorTrans);
                            else
                              RenderOneFlatSmallWaterPolyBlended(
                                  fSmallX, fSmallY, fZ, camPos.x, camPos.y,
                                  color, colorTrans, fWaterDrawDist);
                          }

                          // WN
                          int8 nWN = GetBlock(2 * x2 + 0, 2 * y2 + 1);

                          if (nWN >= 0) {
                            float fSmallX = fLargeX;
                            float fSmallY = fLargeY + (LARGE_SECTOR_SIZE / 2);

                            CVector2D vecSmallSectorCentre(
                                fSmallX + SMALL_SECTOR_SIZE / 2,
                                fSmallY + SMALL_SECTOR_SIZE / 2);

                            float fSmallSectorDistToCamSqr =
                                (camPos - vecSmallSectorCentre).MagnitudeSqr();
                            fZ = ms_aWaterZs[nWN];

                            if (fSmallSectorDistToCamSqr <
                                fWavySectorMaxRenderDistSqr)
                              RenderOneWavySector(fSmallX, fSmallY, fZ,
                                                  colorTrans);
                            else
                              RenderOneFlatSmallWaterPolyBlended(
                                  fSmallX, fSmallY, fZ, camPos.x, camPos.y,
                                  color, colorTrans, fWaterDrawDist);
                          }

                          // NE
                          int8 nNE = GetBlock(2 * x2 + 1, 2 * y2 + 1);

                          if (nNE >= 0) {
                            float fSmallX = fLargeX + (LARGE_SECTOR_SIZE / 2);
                            float fSmallY = fLargeY + (LARGE_SECTOR_SIZE / 2);

                            CVector2D vecSmallSectorCentre(
                                fSmallX + SMALL_SECTOR_SIZE / 2,
                                fSmallY + SMALL_SECTOR_SIZE / 2);

                            float fSmallSectorDistToCamSqr =
                                (camPos - vecSmallSectorCentre).MagnitudeSqr();
                            fZ = ms_aWaterZs[nNE];

                            if (fSmallSectorDistToCamSqr <
                                fWavySectorMaxRenderDistSqr)
                              RenderOneWavySector(fSmallX, fSmallY, fZ,
                                                  colorTrans);
                            else
                              RenderOneFlatSmallWaterPolyBlended(
                                  fSmallX, fSmallY, fZ, camPos.x, camPos.y,
                                  color, colorTrans, fWaterDrawDist);
                          }
                        } else {
                          float fZ;

                          fZ = ms_aWaterZs[nLargeBlock];

                          RenderOneFlatLargeWaterPoly(fLargeX, fLargeY, fZ,
                                                      color);
                        }
                      }
                    }
                  }
                }
              }
            }
          }
        }
      }
    }
  }

  RenderAndEmptyRenderBuffer(true);

#ifdef PC_WATER
  if (MaskCalculatedThisFrame &&
      (m_nRenderWaterLayers == 0 || m_nRenderWaterLayers == 2 ||
       m_nRenderWaterLayers == 3)) {
    RwV3d pos = {0.0f, 0.0f, 0.0f};

    pos.x = PreCalculatedMaskPosn.x;
    pos.y = PreCalculatedMaskPosn.y;
    pos.z = PreCalculatedMaskPosn.z;

    RpMatFXMaterialSetEnvMapFrame(
        RpGeometryGetMaterial(RpAtomicGetGeometry(ms_pMaskAtomic), 0),
        RwCameraGetFrame(RwCameraGetCurrentCamera()));

    RwFrameTranslate(RpAtomicGetFrame(ms_pMaskAtomic), &pos, rwCOMBINEREPLACE);

    RpAtomicRender(ms_pMaskAtomic);
  }
#else
  if (!CCullZones::WaterFudge()) {
    int32 signX = 0;
    int32 signY = 0;

    float fCamX = camPos.x - SMALL_SECTOR_SIZE;
    float fCamY = camPos.y - SMALL_SECTOR_SIZE;

    if (TheCamera.GetForward().x > 0.3f)
      signX = 1;
    else if (TheCamera.GetForward().x < -0.3f)
      signX = -1;

    fCamX += 0.3f * (float)signX * float(SMALL_SECTOR_SIZE * 2.0f); // 19.2f

    if (TheCamera.GetForward().y > 0.3f)
      signY = 1;
    else if (TheCamera.GetForward().y < -0.3f)
      signY = -1;

    fCamY += 0.3f * (float)signY * float(SMALL_SECTOR_SIZE * 2.0f); // 19.2f

    int32 nBlock;

    int32 BlockX = WaterCellX(fCamX) + 1;
    int32 BlockY = WaterCellY(fCamY) + 1;

    if (_IsColideWithBlock(BlockX, BlockY, nBlock)) {
      if (m_nRenderWaterLayers != 1 && m_nRenderWaterLayers != 6) {
        float fMaskX = Floor(fCamX / 2.0f) * 2.0f;
        float fMaskY = Floor(fCamY / 2.0f) * 2.0f;
        float fWaterZ = CWaterLevel::ms_aWaterZs[nBlock];
        float fSectorX = WATER_FROM_SMALL_SECTOR_X(BlockX) - WATER_X_OFFSET;
        float fSectorY = WATER_FROM_SMALL_SECTOR_Y(BlockY);

        RenderWavyMask(fMaskX, fMaskY, fWaterZ, fSectorX, fSectorY, signX,
                       signY, colorTrans);
      }
    }
  }

  DefinedState();
#endif

  POP_RENDERGROUP();
}

void CWaterLevel::RenderOneFlatSmallWaterPoly(float fX, float fY, float fZ,
                                              RwRGBA const &color) {
  if (TempBufferIndicesStored >= TEMPBUFFERINDEXSIZE - 6 ||
      TempBufferVerticesStored >= TEMPBUFFERVERTSIZE - 4)
    RenderAndEmptyRenderBuffer(true);

  int32 vidx = TempBufferVerticesStored;

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 0], fX, fY,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDV);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 0], color);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 1], fX,
                     fY + SMALL_SECTOR_SIZE, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDV + 1.0f);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 1], color);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 2],
                     fX + SMALL_SECTOR_SIZE, fY + SMALL_SECTOR_SIZE,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDU + 1.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDV + 1.0f);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 2], color);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 3],
                     fX + SMALL_SECTOR_SIZE, fY, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDU + 1.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDV);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 3], color);

  int32 iidx = TempBufferIndicesStored;

  TempBufferRenderIndexList[iidx + 0] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 1] = TempBufferVerticesStored + 2;
  TempBufferRenderIndexList[iidx + 2] = TempBufferVerticesStored + 1;
  TempBufferRenderIndexList[iidx + 3] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 4] = TempBufferVerticesStored + 3;
  TempBufferRenderIndexList[iidx + 5] = TempBufferVerticesStored + 2;

  TempBufferVerticesStored += 4;
  TempBufferIndicesStored += 6;
}

void CWaterLevel::RenderOneFlatLargeWaterPoly(float fX, float fY, float fZ,
                                              RwRGBA const &color) {
  if (TempBufferIndicesStored >= TEMPBUFFERINDEXSIZE - 6 ||
      TempBufferVerticesStored >= TEMPBUFFERVERTSIZE - 4)
    RenderAndEmptyRenderBuffer(true);

  int32 vidx = TempBufferVerticesStored;

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 0], fX, fY,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDV);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 0], color);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 1], fX,
                     fY + LARGE_SECTOR_SIZE, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDV + 2.0f);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 1], color);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 2],
                     fX + LARGE_SECTOR_SIZE, fY + LARGE_SECTOR_SIZE,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDU + 2.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDV + 2.0f);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 2], color);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 3],
                     fX + LARGE_SECTOR_SIZE, fY, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDU + 2.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDV);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 3], color);

  int32 iidx = TempBufferIndicesStored;

  TempBufferRenderIndexList[iidx + 0] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 1] = TempBufferVerticesStored + 2;
  TempBufferRenderIndexList[iidx + 2] = TempBufferVerticesStored + 1;
  TempBufferRenderIndexList[iidx + 3] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 4] = TempBufferVerticesStored + 3;
  TempBufferRenderIndexList[iidx + 5] = TempBufferVerticesStored + 2;

  TempBufferVerticesStored += 4;
  TempBufferIndicesStored += 6;
}

void CWaterLevel::RenderOneFlatHugeWaterPoly(float fX, float fY, float fZ,
                                             RwRGBA const &color) {
  if (TempBufferIndicesStored >= TEMPBUFFERINDEXSIZE - 6 ||
      TempBufferVerticesStored >= TEMPBUFFERVERTSIZE - 4)
    RenderAndEmptyRenderBuffer(true);

  int32 vidx = TempBufferVerticesStored;

  RwRGBA c;

  c.red = color.red;
  c.green = color.green;
  c.blue = color.blue;
  c.alpha = 255;

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 0], fX, fY,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDV);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 0], c);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 1], fX,
                     fY + HUGE_SECTOR_SIZE, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDV + 4.0f);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 1], c);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 2], fX + HUGE_SECTOR_SIZE,
                     fY + HUGE_SECTOR_SIZE, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDU + 4.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDV + 4.0f);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 2], c);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 3], fX + HUGE_SECTOR_SIZE,
                     fY, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDU + 4.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDV);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 3], c);

  int32 iidx = TempBufferIndicesStored;

  TempBufferRenderIndexList[iidx + 0] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 1] = TempBufferVerticesStored + 2;
  TempBufferRenderIndexList[iidx + 2] = TempBufferVerticesStored + 1;
  TempBufferRenderIndexList[iidx + 3] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 4] = TempBufferVerticesStored + 3;
  TempBufferRenderIndexList[iidx + 5] = TempBufferVerticesStored + 2;

  TempBufferVerticesStored += 4;
  TempBufferIndicesStored += 6;
}

void CWaterLevel::RenderOneFlatExtraHugeWaterPoly(float fX, float fY, float fZ,
                                                  RwRGBA const &color) {
  if (TempBufferIndicesStored >= TEMPBUFFERINDEXSIZE - 6 ||
      TempBufferVerticesStored >= TEMPBUFFERVERTSIZE - 4)
    RenderAndEmptyRenderBuffer(true);

  int32 vidx = TempBufferVerticesStored;

  RwRGBA c;

  c.red = color.red;
  c.green = color.green;
  c.blue = color.blue;
  c.alpha = 255;

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 0], fX, fY,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDV);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 0], c);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 1], fX,
                     fY + EXTRAHUGE_SECTOR_SIZE, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDV + 8.0f);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 1], c);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 2],
                     fX + EXTRAHUGE_SECTOR_SIZE, fY + EXTRAHUGE_SECTOR_SIZE,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDU + 8.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDV + 8.0f);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 2], c);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 3],
                     fX + EXTRAHUGE_SECTOR_SIZE, fY, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDU + 8.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDV);
  RwIm3DVertexSet_RGBA(&TempBufferRenderVertices[vidx + 3], c);

  int32 iidx = TempBufferIndicesStored;

  TempBufferRenderIndexList[iidx + 0] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 1] = TempBufferVerticesStored + 2;
  TempBufferRenderIndexList[iidx + 2] = TempBufferVerticesStored + 1;
  TempBufferRenderIndexList[iidx + 3] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 4] = TempBufferVerticesStored + 3;
  TempBufferRenderIndexList[iidx + 5] = TempBufferVerticesStored + 2;

  TempBufferVerticesStored += 4;
  TempBufferIndicesStored += 6;
}

void CWaterLevel::RenderOneWavySector(float fX, float fY, float fZ,
                                      RwRGBA const &color, bool bDontRender) {
  CVector vecSectorPos(fX + (SMALL_SECTOR_SIZE / 2),
                       fY + (SMALL_SECTOR_SIZE / 2), fZ + 2.0f);

  if (COcclusion::IsAABoxOccluded(vecSectorPos, SMALL_SECTOR_SIZE,
                                  SMALL_SECTOR_SIZE, 4.0f))
    return;

#ifdef PC_WATER
  RequireWavySector = true;
#else
  if (!WavesCalculatedThisFrame) {
    WavesCalculatedThisFrame = true;

    float fAngle = (CTimer::GetTimeInMilliseconds() & 4095) * (TWOPI / 4096.0f);

    RpGeometry *wavyGeometry = RpAtomicGetGeometry(ms_pWavyAtomic);
    RwTexCoords *wavyTexCoords =
        RpGeometryGetVertexTexCoords(wavyGeometry, rwTEXTURECOORDINATEINDEX0);
    RpMorphTarget *wavyMorph = RpGeometryGetMorphTarget(wavyGeometry, 0);
    RwRGBA *wavyPreLight = RpGeometryGetPreLightColors(wavyGeometry);
    RwV3d *wavyMorphVerts = RpMorphTargetGetVertices(wavyMorph);
    RwV3d *wavyMorphNormals = RpMorphTargetGetVertexNormals(wavyMorph);

    RpGeometryLock(wavyGeometry,
                   rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                       rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKTEXCOORDS);

    RwMatrix *camMat = RwFrameGetLTM(
        RwCameraGetFrame(RwCameraGetCurrentCamera())); // or curWorld

    float randomDampInv2 = (1.0f - fRandomDamp) * 2.0f;

    float move = 1.0f / 16.0f;
    float randomMove = 1.0f / (16.0f * fRandomMoveDiv);

    float vertMul = 0.5f;

    float wind = CWeather::WindClipped * 0.4f + 0.2f;
    float waveWind = CWeather::WindClipped * fWave2Ampl + 0.05f;

    float waveA = (TWOPI / 16.0f) *
                  ((fNormalDirectionScalar1 * Abs(camMat->at.x + camMat->at.y) +
                    fNormMult) *
                   (CWeather::WindClipped * 0.4f + 0.2f));

    float waveB = TWOPI / (16.0f * fWave2NormScale) *
                  ((fNormalDirectionScalar2 * Abs(camMat->at.y - camMat->at.x) +
                    fNormMultB) *
                   (CWeather::WindClipped * 0.2f + 0.1f));

    CVector vA(1.0f, 0.0f, 0.0f);
    CVector vB(0.0f, 1.0f, 0.0f);

    for (int32 i = 0; i < 17; i++) {
      for (int32 j = 0; j < 17; j++) {
        wavyTexCoords->u = float(i) * move + TEXTURE_ADDV;
        wavyTexCoords->v = float(j) * move + TEXTURE_ADDU;

        RwRGBAAssign(wavyPreLight, &color);

        if (i > 0 && i < 16 && j > 0 && j < 16) {
          wavyMorphVerts->x +=
              CGeneral::GetRandomNumberInRange(-1.0f, 1.0f) * randomMove;
          wavyMorphVerts->x *= fRandomDamp;
          wavyMorphVerts->x += float(i) * randomDampInv2;

          wavyMorphVerts->y +=
              CGeneral::GetRandomNumberInRange(-1.0f, 1.0f) * randomMove;
          wavyMorphVerts->y *= fRandomDamp;
          wavyMorphVerts->y += float(j) * randomDampInv2;
        }

        float morphVertXHalf = (i == 16) ? 0.0f : vertMul * wavyMorphVerts->x;
        float morphVertYHalf = (j == 16) ? 0.0f : vertMul * wavyMorphVerts->y;

        float waveMulA =
            (morphVertYHalf + morphVertXHalf) * (TWOPI / 16.0f) + fAngle;
        float waveMulB = (morphVertYHalf - morphVertXHalf) *
                             (TWOPI / (16.0f * fWave2InvLength)) +
                         fAngle;

        wavyMorphVerts->z = wind * Sin(waveMulA) + waveWind * Sin(waveMulB);

        vA.z = (waveA * Cos(waveMulA)) - (waveB * Cos(waveMulB));
        vB.z = (waveA * Cos(waveMulA)) + (waveB * Cos(waveMulB));

        CVector norm = CrossProduct(vA, vB);
        norm.Normalise();

        wavyMorphNormals->x = norm.x;
        wavyMorphNormals->y = norm.y;
        wavyMorphNormals->z = norm.z;

        ++wavyPreLight;
        ++wavyTexCoords;

        ++wavyMorphVerts;
        ++wavyMorphNormals;
      }
    }

    RpGeometryUnlock(wavyGeometry);
  }

  float fCentreX = fX + (SMALL_SECTOR_SIZE / 2);
  float fCentreY = fY + (SMALL_SECTOR_SIZE / 2);
#endif

#ifdef PC_WATER
  if (WavesCalculatedThisFrame)
#endif
  {
    if (bDontRender == false && m_nRenderWaterLayers != 2 &&
        m_nRenderWaterLayers != 4 && m_nRenderWaterLayers != 6) {
      RwV3d pos = {0.0f, 0.0f, 0.0f};

      pos.x = fX;
      pos.y = fY;
      // the same small drop the flat polys use, so a wave never rises
      // above the water level and covers a floor that sits at it
      pos.z = fZ - _fWaterZOffset;

      RwFrameTranslate(RpAtomicGetFrame(ms_pWavyAtomic), &pos,
                       rwCOMBINEREPLACE);

      RpAtomicRender(ms_pWavyAtomic);
    }
  }
}

int16 _RoundValue(int32 v) {
  int16 result = v;

  while (result < 0)
    result += 16;
  while (result > 16)
    result -= 16;

  return result;
}

void CWaterLevel::RenderWavyMask(float fX, float fY, float fZ, float fSectorX,
                                 float fSectorY,
#ifdef PC_WATER
                                 float fCamPosX, float fCamPosY, float fCamDirX,
                                 float fCamDirY, RwRGBA const &color)
#else
                                 int32 nCamDirX, int32 nCamDirY,
                                 RwRGBA const &color)
#endif
{
#ifndef PC_WATER
  bool bRender = true;
  if (m_nRenderWaterLayers != 0 && m_nRenderWaterLayers != 2 &&
      m_nRenderWaterLayers != 3)
    bRender = false;
#endif
  CVector vecSectorPos(fX + (LARGE_SECTOR_SIZE / 2),
                       fY + (LARGE_SECTOR_SIZE / 2), fZ + 2.0f);

  if (COcclusion::IsAABoxOccluded(vecSectorPos, LARGE_SECTOR_SIZE,
                                  LARGE_SECTOR_SIZE, 4.0f))
    return;

#ifndef PC_WATER
  float fUOffset =
      fX - (MAX_LARGE_SECTORS * (int32)Floor(fX / MAX_LARGE_SECTORS));
  float fVOffset =
      fY - (MAX_LARGE_SECTORS * (int32)Floor(fY / MAX_LARGE_SECTORS));

  int32 nSecsX = (int32)((fX - fSectorX) / 2.0f);
  int32 nSecsY = (int32)((fY - fSectorY) / 2.0f);
#endif

  RpGeometry *wavyGeometry = RpAtomicGetGeometry(ms_pWavyAtomic);
  RpMorphTarget *wavyMorph = RpGeometryGetMorphTarget(wavyGeometry, 0);
  RwV3d *wavyMorphVerts = RpMorphTargetGetVertices(wavyMorph);
  RwV3d *wavyMorphNormals = RpMorphTargetGetVertexNormals(wavyMorph);

  RpGeometry *maskGeometry = RpAtomicGetGeometry(ms_pMaskAtomic);
  RwTexCoords *maskTexCoords =
      RpGeometryGetVertexTexCoords(maskGeometry, rwTEXTURECOORDINATEINDEX0);
  RwRGBA *maskPreLight = RpGeometryGetPreLightColors(maskGeometry);
  RpMorphTarget *maskMorph = RpGeometryGetMorphTarget(maskGeometry, 0);
  RwV3d *maskMorphVerts = RpMorphTargetGetVertices(maskMorph);
  RwV3d *maskMorphNormals = RpMorphTargetGetVertexNormals(maskMorph);

  RpGeometryLock(maskGeometry, rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                                   rpGEOMETRYLOCKPRELIGHT |
                                   rpGEOMETRYLOCKTEXCOORDS);

#ifndef PC_WATER
  RpMaterial *maskMat = RpGeometryGetMaterial(maskGeometry, 0);
  RpMatFXMaterialSetEnvMapFrame(maskMat,
                                RwCameraGetFrame(RwCameraGetCurrentCamera()));
  RpMatFXMaterialSetEnvMapCoefficient(maskMat, fEnvScale);
  RpMatFXMaterialSetEnvMapFrameBufferAlpha(maskMat, TRUE);
#endif

#ifndef PC_WATER
  float fMinSparkZ = (CWeather::WindClipped * fWave2Ampl + 0.05f +
                      CWeather::WindClipped * 0.4f + 0.2) *
                     (1.0f - 0.04f * CWeather::SunGlare);

  int32 randval = CGeneral::GetRandomNumber();

  float fUVStep = 0.125f;
  float f27 = 2.0f;

  float fMinU = (fUOffset / 16.0f) + _TEXTURE_MASK_ADDU;
  float fMinV = (fVOffset / 16.0f) + _TEXTURE_MASK_ADDV;

  float fAlphaMul = ((float)color.alpha * 0.4f) / 16.0f;

  float fXOffset = 16.0f;
  if (nCamDirX > 0)
    fXOffset = 6.4f;
  else if (nCamDirX < 0)
    fXOffset = 25.6f;

  float fYOffset = 16.0f;
  if (nCamDirY > 0)
    fYOffset = 6.4f;
  else if (nCamDirY < 0)
    fYOffset = 25.6f;

  int16 nX = _RoundValue(nSecsX - 1);
  int16 nY = _RoundValue(nSecsY - 1);
#else
  float fMinSparkZ = (fWave2Ampl * CWeather::WindClipped + 0.05f +
                      0.4f * CWeather::WindClipped + 0.2) *
                     (1.0f - 0.02f * CWeather::SunGlare);

  int32 randval = CGeneral::GetRandomNumber() & 255;

  int16 nX = _RoundValue((int32)((fX - fSectorX) * 0.5f) - 1);
  int16 nY = _RoundValue((int32)((fY - fSectorY) * 0.5f) - 1);
#endif
  int16 idxX = nX;

  for (int32 i = 0; i < 17; i++) {
    int16 idxY = nY;

    if (++idxX > 16)
      idxX -= 16;

    for (int32 j = 0; j < 17; j++) {
      if (++idxY > 16)
        idxY -= 16;

      const int32 a = (0 * 16);
      const int32 b = (1 * 16);
      const int32 c = (33 * 16);
      const int32 d = (34 * 16);

      int32 base = (i * 33 + j);

#ifndef PC_WATER
      maskTexCoords[base + a].u = fMinU + ((float)i * fUVStep);
      maskTexCoords[base + a].v = fMinV + ((float)j * fUVStep);

      maskTexCoords[base + b].u = maskTexCoords[base + a].u;
      maskTexCoords[base + b].v = maskTexCoords[base + a].v + (16.0f * fUVStep);

      maskTexCoords[base + c].u = maskTexCoords[base + a].u + (16.0f * fUVStep);
      maskTexCoords[base + c].v = maskTexCoords[base + a].v;

      maskTexCoords[base + d].u = maskTexCoords[base + a].u + (16.0f * fUVStep);
      maskTexCoords[base + d].v = maskTexCoords[base + a].v + (16.0f * fUVStep);
#else
      maskTexCoords[base + a].v =
          float(j) / SMALL_SECTOR_SIZE + ((fCamPosY - fY) / 64);
      maskTexCoords[base + c].v = maskTexCoords[base + a].v;
      maskTexCoords[base + d].v = maskTexCoords[base + a].v + 0.5f;
      maskTexCoords[base + b].v = maskTexCoords[base + d].v;

      maskTexCoords[base + a].u =
          float(i) / SMALL_SECTOR_SIZE + ((fCamPosX - fX) / 64);
      maskTexCoords[base + b].u = maskTexCoords[base + a].u;
      maskTexCoords[base + d].u = maskTexCoords[base + a].u + 0.5f;
      maskTexCoords[base + c].u = maskTexCoords[base + d].u;
#endif

      maskMorphVerts[base + a].x =
          (wavyMorphVerts[idxY + (17 * idxX)].x - (float)idxX * 2.0f) +
          (float(i) * 2.0f);
      maskMorphVerts[base + b].x = maskMorphVerts[base + a].x;
      maskMorphVerts[base + c].x =
          maskMorphVerts[base + a].x + SMALL_SECTOR_SIZE;
      maskMorphVerts[base + d].x = maskMorphVerts[base + c].x;

      maskMorphVerts[base + a].y =
          (wavyMorphVerts[idxY + (17 * idxX)].y - (float)idxY * 2.0f) +
          (float(j) * 2.0f);
      maskMorphVerts[base + c].y = maskMorphVerts[base + a].y;
      maskMorphVerts[base + b].y =
          maskMorphVerts[base + a].y + SMALL_SECTOR_SIZE;
      maskMorphVerts[base + d].y = maskMorphVerts[base + b].y;

      maskMorphVerts[base + a].z = wavyMorphVerts[idxY + (17 * idxX)].z;
      maskMorphVerts[base + d].z = maskMorphVerts[base + a].z;
      maskMorphVerts[base + c].z = maskMorphVerts[base + d].z;
      maskMorphVerts[base + b].z = maskMorphVerts[base + c].z;

#ifndef PC_WATER
      if (maskMorphVerts[base].z >= fMinSparkZ)
#else
      if (maskMorphVerts[base].z > fMinSparkZ)
#endif
      {
        switch ((i + j + randval) & 3) {
        case 0: {
          CVector vecPos(fX + maskMorphVerts[base + a].x,
                         fY + maskMorphVerts[base + a].y,
                         fZ + maskMorphVerts[base + a].z + 0.12f);

          vecPos -= 0.05f * TheCamera.GetForward();

          CParticle::AddParticle(
              PARTICLE_WATER_SPARK, vecPos, CVector(0.0f, 0.0f, 0.0f), nil,
              0.0f, 15, CGeneral::GetRandomNumberInRange(-90, 90), 0, 0);
        } break;

        case 1: {
          CVector vecPos(fX + maskMorphVerts[base + c].x,
                         fY + maskMorphVerts[base + c].y,
                         fZ + maskMorphVerts[base + c].z + 0.12f);

          vecPos -= 0.05f * TheCamera.GetForward();

          CParticle::AddParticle(
              PARTICLE_WATER_SPARK, vecPos, CVector(0.0f, 0.0f, 0.0f), nil,
              0.0f, 15, CGeneral::GetRandomNumberInRange(-90, 90), 0, 0);
        } break;

        case 2: {
          CVector vecPos(fX + maskMorphVerts[base + b].x,
                         fY + maskMorphVerts[base + b].y,
                         fZ + maskMorphVerts[base + b].z + 0.12f);

          vecPos -= 0.05f * TheCamera.GetForward();

          CParticle::AddParticle(
              PARTICLE_WATER_SPARK, vecPos, CVector(0.0f, 0.0f, 0.0f), nil,
              0.0f, 15, CGeneral::GetRandomNumberInRange(-90, 90), 0, 0);
        } break;

        case 3: {
          CVector vecPos(fX + maskMorphVerts[base + d].x,
                         fY + maskMorphVerts[base + d].y,
                         fZ + maskMorphVerts[base + d].z + 0.12f);

          vecPos -= 0.05f * TheCamera.GetForward();

          CParticle::AddParticle(
              PARTICLE_WATER_SPARK, vecPos, CVector(0.0f, 0.0f, 0.0f), nil,
              0.0f, 15, CGeneral::GetRandomNumberInRange(-90, 90), 0, 0);
        } break;
        }
      }

      maskMorphNormals[base + a].x = wavyMorphNormals[idxY + (17 * idxX)].x;
      maskMorphNormals[base + a].y = wavyMorphNormals[idxY + (17 * idxX)].y;
      maskMorphNormals[base + a].z = wavyMorphNormals[idxY + (17 * idxX)].z;

      maskMorphNormals[base + d].x = maskMorphNormals[base + a].x;
      maskMorphNormals[base + d].y = maskMorphNormals[base + a].y;
      maskMorphNormals[base + d].z = maskMorphNormals[base + a].z;

      maskMorphNormals[base + c].x = maskMorphNormals[base + d].x;
      maskMorphNormals[base + c].y = maskMorphNormals[base + d].y;
      maskMorphNormals[base + c].z = maskMorphNormals[base + d].z;

      maskMorphNormals[base + b].x = maskMorphNormals[base + c].x;
      maskMorphNormals[base + b].y = maskMorphNormals[base + c].y;
      maskMorphNormals[base + b].z = maskMorphNormals[base + c].z;

      maskPreLight[base + a].red = color.red;
      maskPreLight[base + a].green = color.green;
      maskPreLight[base + a].blue = color.blue;
      maskPreLight[base + a].alpha = color.alpha;

      maskPreLight[base + d].red = maskPreLight[base + a].red;
      maskPreLight[base + d].green = maskPreLight[base + a].green;
      maskPreLight[base + d].blue = maskPreLight[base + a].blue;
      maskPreLight[base + d].alpha = maskPreLight[base + a].alpha;

      maskPreLight[base + c].red = maskPreLight[base + d].red;
      maskPreLight[base + c].green = maskPreLight[base + d].green;
      maskPreLight[base + c].blue = maskPreLight[base + d].blue;
      maskPreLight[base + c].alpha = maskPreLight[base + d].alpha;

      maskPreLight[base + b].red = maskPreLight[base + c].red;
      maskPreLight[base + b].green = maskPreLight[base + c].green;
      maskPreLight[base + b].blue = maskPreLight[base + c].blue;
      maskPreLight[base + b].alpha = maskPreLight[base + c].alpha;

#ifndef PC_WATER
      maskPreLight[base + a].alpha =
          Max(0, (int32)((float)color.alpha -
                         (fAlphaMul * (Abs((float)i - fXOffset) +
                                       Abs((float)j - fYOffset)))));
      maskPreLight[base + b].alpha =
          Max(0, (int32)((float)color.alpha -
                         (fAlphaMul * (Abs((float)i - fXOffset) +
                                       Abs(16.0f + (float)j - fYOffset)))));
      maskPreLight[base + c].alpha =
          Max(0, (int32)((float)color.alpha -
                         (fAlphaMul * (Abs(16.0f + (float)i - fXOffset) +
                                       Abs((float)j - fYOffset)))));
      maskPreLight[base + d].alpha =
          Max(0, (int32)((float)color.alpha -
                         (fAlphaMul * (Abs(16.0f + (float)i - fXOffset) +
                                       Abs(16.0f + (float)j - fYOffset)))));
#endif
    }
  }

  RpGeometryUnlock(maskGeometry);

#ifndef PC_WATER
  {
    RwV3d pos = {0.0f, 0.0f, 0.0f};

    pos.x = fX;
    pos.y = fY;
    pos.z = fZ + 0.05f;

    RwFrameTranslate(RpAtomicGetFrame(ms_pMaskAtomic), &pos, rwCOMBINEREPLACE);

    if (bRender) {
#ifdef PS2
      RpSkyTexCacheFlush();
#endif
      RpAtomicRender(ms_pMaskAtomic);
    }
  }
#endif
}

#ifdef PC_WATER
void CWaterLevel::PreCalcWaterGeometry(void) {
  if (!RequireWavySector) {
    WavesCalculatedThisFrame = false;
    MaskCalculatedThisFrame = false;
    return;
  }

  RequireWavySector = false;
  WavesCalculatedThisFrame = true;

  RwRGBA color;

  color.red = CTimeCycle::GetWaterRed();
  color.green = CTimeCycle::GetWaterGreen();
  color.blue = CTimeCycle::GetWaterBlue();
  color.alpha = CTimeCycle::GetWaterAlpha();

  PreCalcWavySector(color);

  if (CCullZones::WaterFudge()) {
    MaskCalculatedThisFrame = false;
    return;
  }

  CVector CamFwdDir = TheCamera.GetForward();
  CamFwdDir.z = 0.0f;
  CamFwdDir.Normalise();

  float fCamX = TheCamera.GetPosition().x - SMALL_SECTOR_SIZE;
  float fCamY = TheCamera.GetPosition().y - SMALL_SECTOR_SIZE;

  // 1.4144272f; 1.4144f;
  float signX = CamFwdDir.x * 1.4144272f;
  float signY = CamFwdDir.y * 1.4144272f;

  signX = Clamp(signX, -1.0f, 1.0f);
  fCamX += 0.4f * signX * float(SMALL_SECTOR_SIZE * 2.0f);

  signY = Clamp(signY, -1.0f, 1.0f);
  fCamY += 0.4f * signY * float(SMALL_SECTOR_SIZE * 2.0f);

  int32 nBlock;

  int32 BlockX = WaterCellX(fCamX) + 1;
  int32 BlockY = WaterCellY(fCamY) + 1;

  if (_IsColideWithBlock(BlockX, BlockY, nBlock)) {
    float fMaskX = Floor(fCamX / 2.0f) * 2.0f;
    float fMaskY = Floor(fCamY / 2.0f) * 2.0f;

    float fSectorX = WATER_FROM_SMALL_SECTOR_X(BlockX) - WATER_X_OFFSET;
    float fSectorY = WATER_FROM_SMALL_SECTOR_Y(BlockY);

    if (PreCalcWavyMask(fMaskX, fMaskY, ms_aWaterZs[nBlock], fSectorX, fSectorY,
                        fCamX, fCamY, CamFwdDir.x, CamFwdDir.y, color)) {
      PreCalculatedMaskPosn.x = fMaskX;
      PreCalculatedMaskPosn.y = fMaskY;
      PreCalculatedMaskPosn.z = ms_aWaterZs[nBlock] + 0.05f;

      MaskCalculatedThisFrame = true;
    } else
      MaskCalculatedThisFrame = false;
  } else
    MaskCalculatedThisFrame = false;
}

bool CWaterLevel::PreCalcWavySector(RwRGBA const &color) {
  float fAngle = (CTimer::GetTimeInMilliseconds() & 4095) * (TWOPI / 4096.0f);

  RpGeometry *wavyGeometry = RpAtomicGetGeometry(ms_pWavyAtomic);

  RwTexCoords *wavyTexCoords =
      RpGeometryGetVertexTexCoords(wavyGeometry, rwTEXTURECOORDINATEINDEX0);
  RpMorphTarget *wavyMorph = RpGeometryGetMorphTarget(wavyGeometry, 0);

  RwRGBA *wavyPreLight = RpGeometryGetPreLightColors(wavyGeometry);
  RwV3d *wavyMorphVerts = RpMorphTargetGetVertices(wavyMorph);
  RwV3d *wavyMorphNormals = RpMorphTargetGetVertexNormals(wavyMorph);

  if (!m_bRenderSeaBed)
    RpGeometryLock(wavyGeometry,
                   rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                       rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKTEXCOORDS);

  CVector camPosUp = TheCamera.GetForward();

  float randomDampInv2 = (1.0f - fRandomDamp) * 2.0f;

  float randomMove = 1.0f / (16.0f * fRandomMoveDiv);

  float wind = CWeather::WindClipped * 0.4f + 0.2f;
  float waveWind = CWeather::WindClipped * fWave2Ampl + 0.05f;

  float waveA =
      (TWOPI / 16.0f) *
      ((CWeather::WindClipped * 0.4f + 0.2f) *
       (fNormalDirectionScalar1 * Abs(camPosUp.x + camPosUp.y) + fNormMult));

  float waveB =
      TWOPI / (16.0f * fWave2NormScale) *
      ((CWeather::WindClipped * 0.2f + 0.1f) *
       (fNormalDirectionScalar2 * Abs(camPosUp.y - camPosUp.x) + fNormMultB));

  CVector vA(1.0f, 0.0f, 0.0f);
  CVector vB(0.0f, 1.0f, 0.0f);

  for (int32 i = 0; i < 17; i++) {
    for (int32 j = 0; j < 17; j++) {
      wavyTexCoords->u = (float(i) / 16.0f) + TEXTURE_ADDV;
      wavyTexCoords->v = (float(j) / 16.0f) + TEXTURE_ADDU;

      RwRGBAAssign(wavyPreLight, &color);

      if (i > 0 && i < 16 && j > 0 && j < 16) {
        wavyMorphVerts->x +=
            CGeneral::GetRandomNumberInRange(-1.0f, 1.0f) * randomMove;
        wavyMorphVerts->x *= fRandomDamp;
        wavyMorphVerts->x += float(i) * randomDampInv2;

        wavyMorphVerts->y +=
            CGeneral::GetRandomNumberInRange(-1.0f, 1.0f) * randomMove;
        wavyMorphVerts->y *= fRandomDamp;
        wavyMorphVerts->y += float(j) * randomDampInv2;
      }

      float morphVertXHalf = (i == 16) ? 0.0f : 0.5f * wavyMorphVerts->x;
      float morphVertYHalf = (j == 16) ? 0.0f : 0.5f * wavyMorphVerts->y;

      float waveMulA =
          (morphVertYHalf + morphVertXHalf) * (TWOPI / 16.0f) + fAngle;
      float waveMulB = (morphVertYHalf - morphVertXHalf) *
                           (TWOPI / (16.0f * fWave2InvLength)) +
                       fAngle;

      wavyMorphVerts->z = wind * Sin(waveMulA) + waveWind * Sin(waveMulB);

      vA.z = (waveA * Cos(waveMulA)) - (waveB * Cos(waveMulB));
      vB.z = (waveA * Cos(waveMulA)) + (waveB * Cos(waveMulB));

      CVector norm = CrossProduct(vA, vB);
      norm.Normalise();

      wavyMorphNormals->x = norm.x;
      wavyMorphNormals->y = norm.y;
      wavyMorphNormals->z = norm.z;

      ++wavyPreLight;
      ++wavyTexCoords;

      ++wavyMorphVerts;
      ++wavyMorphNormals;
    }
  }

  RpGeometryUnlock(wavyGeometry);

  return true;
}

bool CWaterLevel::PreCalcWavyMask(float fX, float fY, float fZ, float fSectorX,
                                  float fSectorY, float fCamPosX,
                                  float fCamPosY, float fCamDirX,
                                  float fCamDirY, RwRGBA const &color) {
  CVector vecSectorPos(fX + (MAX_LARGE_SECTORS / 2),
                       fY + (MAX_LARGE_SECTORS / 2), fZ + 2.0f);

  if (COcclusion::IsAABoxOccluded(vecSectorPos, MAX_LARGE_SECTORS,
                                  MAX_LARGE_SECTORS, 4.0f))
    return false;

  Floor(fX / MAX_LARGE_SECTORS);
  Floor(fY / MAX_LARGE_SECTORS);

  RpGeometry *wavyGeometry = RpAtomicGetGeometry(ms_pWavyAtomic);
  RpMorphTarget *wavyMorph = RpGeometryGetMorphTarget(wavyGeometry, 0);
  RwV3d *wavyMorphVerts = RpMorphTargetGetVertices(wavyMorph);
  RwV3d *wavyMorphNormals = RpMorphTargetGetVertexNormals(wavyMorph);

  RpGeometry *maskGeometry = RpAtomicGetGeometry(ms_pMaskAtomic);
  RwTexCoords *maskTexCoords =
      RpGeometryGetVertexTexCoords(maskGeometry, rwTEXTURECOORDINATEINDEX0);
  RwRGBA *maskPreLight = RpGeometryGetPreLightColors(maskGeometry);
  RpMorphTarget *maskMorph = RpGeometryGetMorphTarget(maskGeometry, 0);
  RwV3d *maskMorphVerts = RpMorphTargetGetVertices(maskMorph);
  RwV3d *maskMorphNormals = RpMorphTargetGetVertexNormals(maskMorph);

  if (!m_bRenderSeaBed)
    RpGeometryLock(maskGeometry,
                   rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                       rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKTEXCOORDS);

  float fMinSparkZ = (fWave2Ampl * CWeather::WindClipped + 0.05f +
                      0.4f * CWeather::WindClipped + 0.2) *
                     (1.0f - 0.02f * CWeather::SunGlare);

  int32 randval = CGeneral::GetRandomNumber() & 255;

  int16 nX = _RoundValue((int32)((fX - fSectorX) * 0.5f) - 1);
  int16 nY = _RoundValue((int32)((fY - fSectorY) * 0.5f) - 1);

  int16 idxX = nX;

  for (int32 i = 0; i < 17; i++) {
    int16 idxY = nY;

    if (++idxX > 16)
      idxX -= 16;

    for (int32 j = 0; j < 17; j++) {
      if (++idxY > 16)
        idxY -= 16;

      const int32 a = (0 * 16);
      const int32 b = (1 * 16);
      const int32 c = (33 * 16);
      const int32 d = (34 * 16);

      int32 base = (i * 33 + j);

      maskTexCoords[base + a].v = float(j) / 32 + ((fCamPosY - fY) / 64);
      maskTexCoords[base + c].v = maskTexCoords[base + a].v;
      maskTexCoords[base + d].v = maskTexCoords[base + a].v + 0.5f;
      maskTexCoords[base + b].v = maskTexCoords[base + d].v;

      maskTexCoords[base + a].u = float(i) / 32 + ((fCamPosX - fX) / 64);
      maskTexCoords[base + b].u = maskTexCoords[base + a].u;
      maskTexCoords[base + d].u = maskTexCoords[base + a].u + 0.5f;
      maskTexCoords[base + c].u = maskTexCoords[base + d].u;

      maskMorphVerts[base + a].x =
          (wavyMorphVerts[idxY + (17 * idxX)].x - (float)idxX * 2.0f) +
          (float(i) * 2.0f);
      maskMorphVerts[base + b].x = maskMorphVerts[base + a].x;
      maskMorphVerts[base + c].x =
          maskMorphVerts[base + a].x + SMALL_SECTOR_SIZE;
      maskMorphVerts[base + d].x = maskMorphVerts[base + c].x;

      maskMorphVerts[base + a].y =
          (wavyMorphVerts[idxY + (17 * idxX)].y - (float)idxY * 2.0f) +
          (float(j) * 2.0f);
      maskMorphVerts[base + c].y = maskMorphVerts[base + a].y;
      maskMorphVerts[base + b].y =
          maskMorphVerts[base + a].y + SMALL_SECTOR_SIZE;
      maskMorphVerts[base + d].y = maskMorphVerts[base + b].y;

      maskMorphVerts[base + a].z = wavyMorphVerts[idxY + (17 * idxX)].z;
      maskMorphVerts[base + d].z = maskMorphVerts[base + a].z;
      maskMorphVerts[base + c].z = maskMorphVerts[base + d].z;
      maskMorphVerts[base + b].z = maskMorphVerts[base + c].z;

      if (maskMorphVerts[base].z > fMinSparkZ) {
        switch ((i + j + randval) & 3) {
        case 0: {
          CVector vecPos(fX + maskMorphVerts[base + a].x,
                         fY + maskMorphVerts[base + a].y,
                         fZ + maskMorphVerts[base + a].z + 0.12f);

          vecPos -= 0.05f * TheCamera.GetForward();

          CParticle::AddParticle(
              PARTICLE_WATER_SPARK, vecPos, CVector(0.0f, 0.0f, 0.0f), nil,
              0.0f, 15, CGeneral::GetRandomNumberInRange(-90, 90), 0, 0);
        } break;

        case 1: {
          CVector vecPos(fX + maskMorphVerts[base + c].x,
                         fY + maskMorphVerts[base + c].y,
                         fZ + maskMorphVerts[base + c].z + 0.12f);

          vecPos -= 0.05f * TheCamera.GetForward();

          CParticle::AddParticle(
              PARTICLE_WATER_SPARK, vecPos, CVector(0.0f, 0.0f, 0.0f), nil,
              0.0f, 15, CGeneral::GetRandomNumberInRange(-90, 90), 0, 0);
        } break;

        case 2: {
          CVector vecPos(fX + maskMorphVerts[base + b].x,
                         fY + maskMorphVerts[base + b].y,
                         fZ + maskMorphVerts[base + b].z + 0.12f);

          vecPos -= 0.05f * TheCamera.GetForward();

          CParticle::AddParticle(
              PARTICLE_WATER_SPARK, vecPos, CVector(0.0f, 0.0f, 0.0f), nil,
              0.0f, 15, CGeneral::GetRandomNumberInRange(-90, 90), 0, 0);
        } break;

        case 3: {
          CVector vecPos(fX + maskMorphVerts[base + d].x,
                         fY + maskMorphVerts[base + d].y,
                         fZ + maskMorphVerts[base + d].z + 0.12f);

          vecPos -= 0.05f * TheCamera.GetForward();

          CParticle::AddParticle(
              PARTICLE_WATER_SPARK, vecPos, CVector(0.0f, 0.0f, 0.0f), nil,
              0.0f, 15, CGeneral::GetRandomNumberInRange(-90, 90), 0, 0);
        } break;
        }
      }

      maskMorphNormals[base + a].x = wavyMorphNormals[idxY + (17 * idxX)].x;
      maskMorphNormals[base + a].y = wavyMorphNormals[idxY + (17 * idxX)].y;
      maskMorphNormals[base + a].z = wavyMorphNormals[idxY + (17 * idxX)].z;

      maskMorphNormals[base + d].x = maskMorphNormals[base + a].x;
      maskMorphNormals[base + d].y = maskMorphNormals[base + a].y;
      maskMorphNormals[base + d].z = maskMorphNormals[base + a].z;

      maskMorphNormals[base + c].x = maskMorphNormals[base + d].x;
      maskMorphNormals[base + c].y = maskMorphNormals[base + d].y;
      maskMorphNormals[base + c].z = maskMorphNormals[base + d].z;

      maskMorphNormals[base + b].x = maskMorphNormals[base + c].x;
      maskMorphNormals[base + b].y = maskMorphNormals[base + c].y;
      maskMorphNormals[base + b].z = maskMorphNormals[base + c].z;

      maskPreLight[base + a].red = color.red;
      maskPreLight[base + a].green = color.green;
      maskPreLight[base + a].blue = color.blue;
      maskPreLight[base + a].alpha = color.alpha;

      maskPreLight[base + d].red = maskPreLight[base + a].red;
      maskPreLight[base + d].green = maskPreLight[base + a].green;
      maskPreLight[base + d].blue = maskPreLight[base + a].blue;
      maskPreLight[base + d].alpha = maskPreLight[base + a].alpha;

      maskPreLight[base + c].red = maskPreLight[base + d].red;
      maskPreLight[base + c].green = maskPreLight[base + d].green;
      maskPreLight[base + c].blue = maskPreLight[base + d].blue;
      maskPreLight[base + c].alpha = maskPreLight[base + d].alpha;

      maskPreLight[base + b].red = maskPreLight[base + c].red;
      maskPreLight[base + b].green = maskPreLight[base + c].green;
      maskPreLight[base + b].blue = maskPreLight[base + c].blue;
      maskPreLight[base + b].alpha = maskPreLight[base + c].alpha;
    }
  }

  RpGeometryUnlock(maskGeometry);
  return true;
}
#endif

void CWaterLevel::RenderBoatWakes(void) {
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)gpWaterWakeRaster);
#ifndef PC_WATER
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
#endif

#ifdef _XBOX
  // TODO save and restore rwRENDERSTATESRCBLEND rwRENDERSTATEDESTBLEND
#endif

  CBoat::FillBoatList();

  float fWakeZ = 5.97f;
  float fWakeLifeTimeMult = 0.01f / CBoat::WAKE_LIFETIME;

  for (int32 idx = 0; idx < ARRAY_SIZE(CBoat::apFrameWakeGeneratingBoats);
       idx++) {
    CBoat *pBoat = CBoat::apFrameWakeGeneratingBoats[idx];

    if (pBoat == nil)
      break;

    CVector2D vecDistA(pBoat->GetForward().x, pBoat->GetForward().y);

    float fSize = pBoat->GetColModel()->boundingBox.max.z * 0.65f;

    if (pBoat->GetModelIndex() == MI_SKIMMER)
      fSize *= 0.4f;

    float fAplhaA = 255.0f;
    float fSizeA = fSize;
    float fAplhaB;
    float fSizeB;

    for (int32 wake = 1; wake < pBoat->m_nNumWakePoints; wake++) {
      bool bRender = true;

      float fTimeleft =
          CBoat::WAKE_LIFETIME - pBoat->m_afWakePointLifeTime[wake];

      float fWakeSizeB = ((float)wake * 0.19f) + fSize -
                         fWakeLifeTimeMult * Max(fTimeleft, 0.0f);

      fSizeB = fWakeSizeB / CBoat::MIN_WAKE_INTERVAL;
      if (fSizeB < 0.0f)
        fSizeB = 1.0f;

      if (wake == pBoat->m_nNumWakePoints - 1) {
        // set alpha to 0 if it's last point
        fAplhaB = 0.0f;
      } else {
        // clip (-100, 500), less lifetime - less val
        float val = 500.0f - (CBoat::WAKE_LIFETIME -
                              pBoat->m_afWakePointLifeTime[wake]) *
                                 600.0f / CBoat::WAKE_LIFETIME;

        fAplhaB = Clamp(val, 0.0f, 255.0f);
      }

      CVector2D vecDistB =
          pBoat->m_avec2dWakePoints[wake - 1] - pBoat->m_avec2dWakePoints[wake];

      float fScal = vecDistB.MagnitudeSqr();

      // normalize if distance between points is greater than 3

      if (fScal > SQR(3.0f)) {
        float fNorm = 1.0f / sqrt(fScal);

        vecDistB.x *= fNorm;
        vecDistB.y *= fNorm;

        // disable render if distance between points too big

        if (sqrt(fScal) > 13.0f)
          bRender = false;
      }

      CVector2D vecAA(
          pBoat->m_avec2dWakePoints[wake - 1].x - (fSizeA * vecDistA.y),
          pBoat->m_avec2dWakePoints[wake - 1].y + (fSizeA * vecDistA.x));
      CVector2D vecAB(
          pBoat->m_avec2dWakePoints[wake - 1].x + (fSizeA * vecDistA.y),
          pBoat->m_avec2dWakePoints[wake - 1].y - (fSizeA * vecDistA.x));
      CVector2D vecBA(pBoat->m_avec2dWakePoints[wake].x + (fSizeB * vecDistB.y),
                      pBoat->m_avec2dWakePoints[wake].y -
                          (fSizeB * vecDistB.x));
      CVector2D vecBB(pBoat->m_avec2dWakePoints[wake].x - (fSizeB * vecDistB.y),
                      pBoat->m_avec2dWakePoints[wake].y +
                          (fSizeB * vecDistB.x));

      if (bRender)
        RenderWakeSegment(vecAA, vecAB, vecBA, vecBB, fSizeA, fSizeB, fAplhaA,
                          fAplhaB, fWakeZ);

      vecDistA = vecDistB;
      fSizeA = fSizeB;

      fAplhaB = fAplhaA;
    }
  }

  RenderAndEmptyRenderBuffer();
}

inline float _GetWindedWave(float fX, float fY) {
  float fAngle = (CTimer::GetTimeInMilliseconds() & 4095) * (TWOPI / 4096.0f);
  float x = WATER_HUGE_X(fX + WATER_X_OFFSET);
  float y = WATER_HUGE_Y(fY);

  float fWindFactor(CWeather::WindClipped * 0.4f + 0.2f);
  float fWave = Sin(((x - Floor(x)) + (y - Floor(y))) * TWOPI + fAngle);

  return fWindFactor * fWave;
}

void CWaterLevel::RenderWakeSegment(CVector2D &vecA, CVector2D &vecB,
                                    CVector2D &vecC, CVector2D &vecD,
                                    float &fSizeA, float &fSizeB,
                                    float &fAlphaA, float &fAlphaB,
                                    float &fWakeZ) {
  for (int32 i = 0; i < 4; i++) {
    if (TempBufferIndicesStored >= TEMPBUFFERINDEXSIZE - 6 ||
        TempBufferVerticesStored >= TEMPBUFFERVERTSIZE - 4)
      RenderAndEmptyRenderBuffer();

    float fCurStep = (float)i / 4;
    float fNxtStep = (float)(i + 1) / 4;

    float fLeftCurStep = 1.0f - fCurStep;
    float fLeftNxtStep = 1.0f - fNxtStep;

    uint8 AlphaA = (uint32)(fAlphaA * aAlphaFade[i]);
    uint8 AlphaB = (uint32)(fAlphaA * aAlphaFade[i + 1]);
    uint8 AlphaC = (uint32)(fAlphaB * aAlphaFade[i + 1]);
    uint8 AlphaD = (uint32)(fAlphaB * aAlphaFade[i]);

    CVector2D PosA = vecB * fCurStep + vecA * fLeftCurStep;
    CVector2D PosB = vecB * fNxtStep + vecA * fLeftNxtStep;
    CVector2D PosC = vecC * fNxtStep + vecD * fLeftNxtStep;
    CVector2D PosD = vecC * fCurStep + vecD * fLeftCurStep;

    float fUA = (PosA.x / 4) + _TEXTURE_WAKE_ADDU;
    float fVA = (PosA.y / 4) + _TEXTURE_WAKE_ADDV;

    float fUB = (PosB.x / 4) + _TEXTURE_WAKE_ADDU;
    float fVB = (PosB.y / 4) + _TEXTURE_WAKE_ADDV;

    float fUC = (PosC.x / 4) + _TEXTURE_WAKE_ADDU;
    float fVC = (PosC.y / 4) + _TEXTURE_WAKE_ADDV;

    float fUD = (PosD.x / 4) + _TEXTURE_WAKE_ADDU;
    float fVD = (PosD.y / 4) + _TEXTURE_WAKE_ADDV;

#define MIN4(a, b, c, d) (Min((a), Min((b), Min((c), (d)))))
    float fMinU = Floor(MIN4(fUA, fUB, fUC, fUD));
    float fMinV = Floor(MIN4(fVA, fVB, fVC, fVD));
#undef MIN4

    float fZA = _GetWindedWave(PosA.x, PosA.y) + fWakeZ;
    float fZB = _GetWindedWave(PosB.x, PosB.y) + fWakeZ;
    float fZC = _GetWindedWave(PosC.x, PosC.y) + fWakeZ;
    float fZD = _GetWindedWave(PosD.x, PosD.y) + fWakeZ;

    int32 vidx = TempBufferVerticesStored;

    RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 0], PosA.x, PosA.y,
                       fZA);
    RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 0], fUA - fMinU);
    RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 0], fVA - fMinV);
    RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 0], 255, 255, 255,
                        AlphaA);

    RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 1], PosB.x, PosB.y,
                       fZB);
    RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 1], fUB - fMinU);
    RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 1], fVB - fMinV);
    RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 1], 255, 255, 255,
                        AlphaB);

    RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 2], PosC.x, PosC.y,
                       fZC);
    RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 2], fUC - fMinU);
    RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 2], fVC - fMinV);
    RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 2], 255, 255, 255,
                        AlphaC);

    RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 3], PosD.x, PosD.y,
                       fZD);
    RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 3], fUD - fMinU);
    RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 3], fVD - fMinV);
    RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 3], 255, 255, 255,
                        AlphaD);

    int32 iidx = TempBufferIndicesStored;

    TempBufferRenderIndexList[iidx + 0] = TempBufferVerticesStored + 0;
    TempBufferRenderIndexList[iidx + 1] = TempBufferVerticesStored + 2;
    TempBufferRenderIndexList[iidx + 2] = TempBufferVerticesStored + 1;
    TempBufferRenderIndexList[iidx + 3] = TempBufferVerticesStored + 0;
    TempBufferRenderIndexList[iidx + 4] = TempBufferVerticesStored + 3;
    TempBufferRenderIndexList[iidx + 5] = TempBufferVerticesStored + 2;

    TempBufferVerticesStored += 4;

    TempBufferIndicesStored += 6;
  }
}

void CWaterLevel::RenderOneSlopedUnderWaterPoly(float fX, float fY, float fZ,
                                                RwRGBA const &color) {
  CVector2D camPos(TheCamera.GetPosition().x, TheCamera.GetPosition().y);

  float fDistA = (CVector2D(fX, fY) - camPos).Magnitude() + -140.0f;
  float fDistB =
      (CVector2D(fX, fY + HUGE_SECTOR_SIZE) - camPos).Magnitude() + -140.0f;
  float fDistC =
      (CVector2D(fX + HUGE_SECTOR_SIZE, fY + HUGE_SECTOR_SIZE) - camPos)
          .Magnitude() +
      -140.0f;
  float fDistD =
      (CVector2D(fX + HUGE_SECTOR_SIZE, fY) - camPos).Magnitude() + -140.0f;

#ifndef PC_WATER
#define CALCSEABED(v, d)                                                       \
  {                                                                            \
    if (d < 0.0f)                                                              \
      v = 0.1f + fSeaBedZ;                                                     \
    else if (d > 240.0f)                                                       \
      v = 0.1f;                                                                \
    else                                                                       \
      v = 0.1f + ((fSeaBedZ * (240.0f - d)) / 240.0f);                         \
  }
#else
#define CALCSEABED(v, d)                                                       \
  {                                                                            \
    v = 0.1f;                                                                  \
    if (d < 0.0f)                                                              \
      v += fSeaBedZ;                                                           \
    else if (d <= 240.0f)                                                      \
      v += (fSeaBedZ / 240.0f) * (240.0f - d);                                 \
  }
#endif
  float fSeaBedA, fSeaBedB, fSeaBedC, fSeaBedD;

  CALCSEABED(fSeaBedA, fDistA);
  CALCSEABED(fSeaBedB, fDistB);
  CALCSEABED(fSeaBedC, fDistC);
  CALCSEABED(fSeaBedD, fDistD);

#undef CALCSEABED

  if (TempBufferIndicesStored >= TEMPBUFFERINDEXSIZE - 6 ||
      TempBufferVerticesStored >= TEMPBUFFERVERTSIZE - 4)
    RenderAndEmptyRenderBuffer();

  int32 vidx = TempBufferVerticesStored;

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 0], fX, fY,
                     fZ - _fWaterZOffset - fSeaBedA);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 0], 0.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 0], 0.0f);
  RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 0], color.red,
                      color.green, color.blue, 255);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 1], fX,
                     fY + HUGE_SECTOR_SIZE, fZ - _fWaterZOffset - fSeaBedB);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 1], 0.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 1], 4.0f);
  RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 1], color.red,
                      color.green, color.blue, 255);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 2], fX + HUGE_SECTOR_SIZE,
                     fY + HUGE_SECTOR_SIZE, fZ - _fWaterZOffset - fSeaBedC);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 2], 4.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 2], 4.0f);
  RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 2], color.red,
                      color.green, color.blue, 255);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 3], fX + HUGE_SECTOR_SIZE,
                     fY, fZ - _fWaterZOffset - fSeaBedD);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 3], 4.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 3], 0.0f);
  RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 3], color.red,
                      color.green, color.blue, 255);

  int32 iidx = TempBufferIndicesStored;

  TempBufferRenderIndexList[iidx + 0] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 1] = TempBufferVerticesStored + 2;
  TempBufferRenderIndexList[iidx + 2] = TempBufferVerticesStored + 1;
  TempBufferRenderIndexList[iidx + 3] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 4] = TempBufferVerticesStored + 3;
  TempBufferRenderIndexList[iidx + 5] = TempBufferVerticesStored + 2;

  TempBufferVerticesStored += 4;

  TempBufferIndicesStored += 6;
}

void CWaterLevel::RenderOneFlatSmallWaterPolyBlended(
    float fX, float fY, float fZ, float fCamX, float fCamY, RwRGBA const &color,
    RwRGBA const &colorTrans, float fDrawDist) {
  if (TempBufferIndicesStored >= TEMPBUFFERINDEXSIZE - 6 ||
      TempBufferVerticesStored >= TEMPBUFFERVERTSIZE - 4)
    RenderAndEmptyRenderBuffer(true);

  int32 vidx = TempBufferVerticesStored;

  float fBlendDrawDist = fDrawDist + fStartBlendDistanceAdd;

  float fDistStartX = SQR(fX - fCamX);
  float fDistStartY = SQR(fY - fCamY);
  float fDistEndX = SQR((fX + SMALL_SECTOR_SIZE) - fCamX);
  float fDistEndY = SQR((fY + SMALL_SECTOR_SIZE) - fCamY);

  float fAlphaBlendMulA =
      Min(fFlatWaterBlendRange *
              Max(sqrt(fDistStartX + fDistStartY) - fBlendDrawDist,
                  fMinWaterAlphaMult),
          1.0f);
  float fAlphaBlendMulB = Min(
      fFlatWaterBlendRange * Max(sqrt(fDistStartX + fDistEndY) - fBlendDrawDist,
                                 fMinWaterAlphaMult),
      1.0f);
  float fAlphaBlendMulC = Min(
      fFlatWaterBlendRange *
          Max(sqrt(fDistEndX + fDistEndY) - fBlendDrawDist, fMinWaterAlphaMult),
      1.0f);
  float fAlphaBlendMulD = Min(
      fFlatWaterBlendRange * Max(sqrt(fDistEndX + fDistStartY) - fBlendDrawDist,
                                 fMinWaterAlphaMult),
      1.0f);

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 0], fX, fY,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 0], TEXTURE_ADDV);
  RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 0], color.red,
                      color.green, color.blue,
                      (colorTrans.alpha + (color.alpha - colorTrans.alpha) *
                                              (uint8)(int32)fAlphaBlendMulA));

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 1], fX,
                     fY + SMALL_SECTOR_SIZE, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDU);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 1], TEXTURE_ADDV + 1.0f);
  RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 1], color.red,
                      color.green, color.blue,
                      (colorTrans.alpha + (color.alpha - colorTrans.alpha) *
                                              (uint8)(int32)fAlphaBlendMulB));

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 2],
                     fX + SMALL_SECTOR_SIZE, fY + SMALL_SECTOR_SIZE,
                     fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDU + 1.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 2], TEXTURE_ADDV + 1.0f);
  RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 2], color.red,
                      color.green, color.blue,
                      (colorTrans.alpha + (color.alpha - colorTrans.alpha) *
                                              (uint8)(int32)fAlphaBlendMulC));

  RwIm3DVertexSetPos(&TempBufferRenderVertices[vidx + 3],
                     fX + SMALL_SECTOR_SIZE, fY, fZ - _fWaterZOffset);
  RwIm3DVertexSetU(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDU + 1.0f);
  RwIm3DVertexSetV(&TempBufferRenderVertices[vidx + 3], TEXTURE_ADDV);
  RwIm3DVertexSetRGBA(&TempBufferRenderVertices[vidx + 3], color.red,
                      color.green, color.blue,
                      (colorTrans.alpha + (color.alpha - colorTrans.alpha) *
                                              (uint8)(int32)fAlphaBlendMulD));

  int32 iidx = TempBufferIndicesStored;

  TempBufferRenderIndexList[iidx + 0] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 1] = TempBufferVerticesStored + 2;
  TempBufferRenderIndexList[iidx + 2] = TempBufferVerticesStored + 1;
  TempBufferRenderIndexList[iidx + 3] = TempBufferVerticesStored + 0;
  TempBufferRenderIndexList[iidx + 4] = TempBufferVerticesStored + 3;
  TempBufferRenderIndexList[iidx + 5] = TempBufferVerticesStored + 2;

  TempBufferVerticesStored += 4;

  TempBufferIndicesStored += 6;
}

float CWaterLevel::CalcDistanceToWater(float fX, float fY) {
  const float fSectorMaxRenderDist = 250.0f;

  int32 nStartX = WaterCellX(fX - fSectorMaxRenderDist) - 1;
  int32 nEndX = WaterCellX(fX + fSectorMaxRenderDist) + 1;
  int32 nStartY = WaterCellY(fY - fSectorMaxRenderDist) - 1;
  int32 nEndY = WaterCellY(fY + fSectorMaxRenderDist) + 1;

  float fDistSqr = 1.0e10f;

  for (int32 x = nStartX; x <= nEndX; x++) {
    for (int32 y = nStartY; y <= nEndY; y++) {
      if (GetBlock(x, y) >= 0) {
        float fSectorX = WATER_FROM_SMALL_SECTOR_X(x) - WATER_X_OFFSET;
        float fSectorY = WATER_FROM_SMALL_SECTOR_Y(y);

        CVector2D vecDist(fSectorX + SMALL_SECTOR_SIZE - fX,
                          fSectorY + SMALL_SECTOR_SIZE - fY);

        fDistSqr = Min(vecDist.MagnitudeSqr(), fDistSqr);
      }
    }
  }

  return Clamp(Sqrt(fDistSqr) - 23.0f, 0.0f, fSectorMaxRenderDist);
}

void CWaterLevel::RenderAndEmptyRenderBuffer(bool sea) {
  if (TempBufferVerticesStored) {
    LittleTest();

    // Coral shades the sea's own quads if it is on; the boat wakes and the
    // seabed pass are not water pixels and always take the engine's path.
    if (!sea || !CoralWater::DrawSurface(TempBufferRenderVertices,
                                         TempBufferVerticesStored,
                                         TempBufferRenderIndexList,
                                         TempBufferIndicesStored)) {
      if (RwIm3DTransform(TempBufferRenderVertices, TempBufferVerticesStored,
                          nil, rwIM3D_VERTEXUV)) {
        RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST,
                                     TempBufferRenderIndexList,
                                     TempBufferIndicesStored);
        RwIm3DEnd();
      }
    }
  }

  TempBufferIndicesStored = 0;
  TempBufferVerticesStored = 0;
}

bool CWaterLevel::GetGroundLevel(CVector const &vecPosn, float *pfOutLevel,
                                 ColData *pData, float fDistance) {
  CColPoint point;
  CEntity *entity;

  if (!CWorld::ProcessVerticalLine(vecPosn + CVector(0.0f, 0.0f, fDistance),
                                   -fDistance, point, entity, true, false,
                                   false, false, true, false, nil))
    return false;

  *pfOutLevel = point.point.z;

  if (pData != nil) {
    pData->SurfaceType = point.surfaceB;
    pData->PieceType = point.pieceB;
  }

  return true;
}

bool CWaterLevel::IsLocationOutOfWorldBounds_WS(CVector const &vecPosn,
                                                int nOffset) {
  int32 x = int32((vecPosn.x / 50.0f) + 48.0f);
  int32 y = int32((vecPosn.y / 50.0f) + 40.0f);

  return x < nOffset || x >= 80 - nOffset || y < nOffset || y >= 80 - nOffset;
}

bool CWaterLevel::GetGroundLevel_WS(CVector const &vecPosn, float *pfOutLevel,
                                    ColData *pData, float fDistance) {
  if (IsLocationOutOfWorldBounds_WS(vecPosn, 0))
    return false;
  else
    return GetGroundLevel(vecPosn, pfOutLevel, pData, fDistance);
}

bool CWaterLevel::GetWaterDepth(CVector const &vecPosn, float *pfDepth,
                                float *pfLevelNoWaves, float *pfGroundLevel) {
  float fLevelNoWaves;
  float fGroundLevel;

  if (!GetWaterLevelNoWaves(vecPosn.x, vecPosn.y, vecPosn.z, &fLevelNoWaves))
    return false;

  if (!GetGroundLevel(vecPosn, &fGroundLevel, nil, 30.0f))
    fGroundLevel = -100.0;

  if (pfDepth != nil)
    *pfDepth = fLevelNoWaves - fGroundLevel;

  if (pfLevelNoWaves != nil)
    *pfLevelNoWaves = fLevelNoWaves;

  if (pfGroundLevel != nil)
    *pfGroundLevel = fGroundLevel;

  return true;
}

void CWaterLevel::RenderSeaBirds() {
  CVector cur_pos = TheCamera.GetPosition();

  if (!CCullZones::CamNoRain() && !CCullZones::PlayerNoRain() &&
      (CWeather::NewWeatherType == WEATHER_SUNNY ||
       CWeather::NewWeatherType == WEATHER_EXTRA_SUNNY) &&
      CClock::ms_nGameClockHours > 6 && CClock::ms_nGameClockHours < 20) {
    static CVector prev_pos(0.0f, 0.0f, 0.0f);
    static CVector prev_front(0.0f, 0.0f, 0.0f);
    static int32 timecounter;

    if (Abs(prev_pos.x - cur_pos.x) + Abs(prev_pos.y - cur_pos.y) +
            Abs(prev_pos.z - cur_pos.z) >
        1.5f) {
      prev_pos = cur_pos;
      timecounter = CTimer::GetTimeInMilliseconds();
    } else if ((CTimer::GetTimeInMilliseconds() - timecounter) > 5000) {
      static int32 birdgenTime = 0;

      if ((CTimer::GetTimeInMilliseconds() - birdgenTime) > 1000) {
        birdgenTime = CTimer::GetTimeInMilliseconds();

        CVector vecPos = cur_pos;

        float fAngle = CGeneral::GetRandomNumberInRange(90.0f, 150.0f);

        uint16 nSinCosIdx =
            CGeneral::GetRandomNumber() % (CParticle::SIN_COS_TABLE_SIZE - 1);

        float fCos = CParticle::Cos(nSinCosIdx);
        float fSin = CParticle::Sin(nSinCosIdx);

        vecPos.x += (fCos - fSin) * fAngle;
        vecPos.y += (fSin + fCos) * fAngle;
        vecPos.z += CGeneral::GetRandomNumberInRange(10.0f, 30.0f);

        CVector vecDir(CGeneral::GetRandomNumberInRange(-1.0f, 1.0f),
                       CGeneral::GetRandomNumberInRange(-1.0f, 1.0f), 0.0f);

        CParticle::AddParticle(PARTICLE_BIRD_FRONT, vecPos, vecDir, nil, 0.0f,
                               0, 0, 0, 0);
      }
    }
  }
}

void CWaterLevel::RenderShipsOnHorizon() {
#ifdef FIX_BUGS
  CVector cur_pos = FindPlayerCoors();
#else
  CVector cur_pos = FindPlayerPed()->GetPosition();
#endif

  static CVector prev_pos(0.0f, 0.0f, 0.0f);
  static CVector prev_front(0.0f, 0.0f, 0.0f);
  static int32 timecounter;

  if (Abs(prev_pos.x - cur_pos.x) + Abs(prev_pos.y - cur_pos.y) +
          Abs(prev_pos.z - cur_pos.z) >
      1.5f) {
    prev_pos = cur_pos;
    timecounter = CTimer::GetTimeInMilliseconds();
  } else if ((CTimer::GetTimeInMilliseconds() - timecounter) > 5000) {
    static int32 shipgenTime = 0;

    if ((CTimer::GetTimeInMilliseconds() - shipgenTime) > 4000) {
      shipgenTime = CTimer::GetTimeInMilliseconds();

      CVector vecPos = cur_pos;

      float fAngle = CGeneral::GetRandomNumberInRange(450.0f, 750.0f);

      uint16 nSinCosIdx =
          CGeneral::GetRandomNumber() % (CParticle::SIN_COS_TABLE_SIZE - 1);

      float fCos = CParticle::Cos(nSinCosIdx);
      float fSin = CParticle::Sin(nSinCosIdx);

      vecPos.x += (fCos - fSin) * fAngle;
      vecPos.y += (fSin + fCos) * fAngle;

      float fLevelNoWaves;

      if (GetWaterLevelNoWaves(vecPos.x, vecPos.y, vecPos.z, &fLevelNoWaves)) {
        if (IsLocationOutOfWorldBounds_WS(vecPos, 1)) {
          vecPos.z = fLevelNoWaves + 9.5f;

          CVector vecDir(CGeneral::GetRandomNumberInRange(-0.1f, 0.1f), 0.0f,
                         0.0f);

          CParticle::AddParticle(PARTICLE_SHIP_SIDE, vecPos, vecDir, nil, 0.0f,
                                 0, 0, CGeneral::GetRandomNumber() & 7, 0);
        }
      }
    }
  }
}

void CWaterLevel::HandleSeaLifeForms() {
  if (CReplay::IsPlayingBack())
    return;

  CVector cur_pos = FindPlayerPed()->GetPosition();

  static CVector prev_pos(0.0f, 0.0f, 0.0f);
  static int32 timecounter;

  if (Abs(prev_pos.x - cur_pos.x) + Abs(prev_pos.y - cur_pos.y) +
          Abs(prev_pos.z - cur_pos.z) >
      1.5f) {
    prev_pos = cur_pos;
    timecounter = CTimer::GetTimeInMilliseconds();
  } else if ((CTimer::GetTimeInMilliseconds() - timecounter) > 5000) {
    if (CWaterCreatures::IsSpaceForMoreWaterCreatures()) {
      for (int32 i = 0; i < 3; i++) {
        CVector vecPos = cur_pos;

        float fAngle = CGeneral::GetRandomNumberInRange(15.0f, 30.0f);

        uint16 nSinCosIdx =
            CGeneral::GetRandomNumber() % (CParticle::SIN_COS_TABLE_SIZE - 1);

        float fCos = CParticle::Cos(nSinCosIdx);
        float fSin = CParticle::Sin(nSinCosIdx);

        vecPos.x += (fCos - fSin) * fAngle;
        vecPos.y += (fSin + fCos) * fAngle;

        CWaterCreatures::CreateOne(vecPos, -1);
      }
    }
  }

  CWaterCreatures::UpdateAll();
}

void CWaterLevel::HandleBeachToysStuff(void) {
#ifdef FIX_BUGS
  CVector cur_pos = FindPlayerCoors();
#else
  CVector cur_pos = FindPlayerPed()->GetPosition();
#endif

  static bool bBeachBallInit = true;
  static CVector FirstBeachBallPos = cur_pos;
  static bool bLoungeInit = true;
  static CVector FirstLoungePos = cur_pos;
  static CVector prev_pos(0.0f, 0.0f, 0.0f);
  static int32 timecounter;

  if (Abs(prev_pos.x - cur_pos.x) + Abs(prev_pos.y - cur_pos.y) +
          Abs(prev_pos.z - cur_pos.z) >
      1.5f) {
    prev_pos = cur_pos;
    timecounter = CTimer::GetTimeInMilliseconds();
  } else if ((CTimer::GetTimeInMilliseconds() - timecounter) > 5000) {
    static int32 toygenTime = CTimer::GetTimeInMilliseconds();

    if ((CTimer::GetTimeInMilliseconds() - toygenTime) > 20000) {
      toygenTime = CTimer::GetTimeInMilliseconds();

      if (bBeachBallInit ||
          (cur_pos - FirstBeachBallPos).MagnitudeSqr() > 6400.0f) {
        for (int32 i = 0; i < 3; i++) {
          CVector vecPos = cur_pos;

          float fAngle = CGeneral::GetRandomNumberInRange(20.0f, 35.0f);

          uint16 nSinCosIdx =
              CGeneral::GetRandomNumber() % (CParticle::SIN_COS_TABLE_SIZE - 1);

          float fCos = CParticle::Cos(nSinCosIdx);
          float fSin = CParticle::Sin(nSinCosIdx);

          vecPos.x += (fCos - fSin) * fAngle;
          vecPos.y += (fSin + fCos) * fAngle;

          if (TheCamera.IsSphereVisible(vecPos, 1.0f)) {
            float fWaterLevel;

            if (!GetWaterLevel(vecPos.x, vecPos.y, vecPos.z, &fWaterLevel,
                               false)) {
              float fGroundLevel;
              ColData coldata;

              if (GetGroundLevel(vecPos, &fGroundLevel, &coldata, 30.0f)) {
                if (coldata.SurfaceType == SURFACE_SAND) {
                  CEntity *toy = CreateBeachToy(vecPos, BEACHTOY_BALL);

                  if (toy) {
                    FirstBeachBallPos = cur_pos;
                    bBeachBallInit = false;
                    i = 10;
                  }
                }
              }
            }
          }
        }
      }

      if (bLoungeInit || (cur_pos - FirstLoungePos).MagnitudeSqr() > 6400.0f) {
        for (int32 i = 0; i < 5; i++) {
          CVector vecPos = cur_pos;

          float fAngle = CGeneral::GetRandomNumberInRange(20.0f, 35.0f);

          uint16 nSinCosIdx =
              CGeneral::GetRandomNumber() % (CParticle::SIN_COS_TABLE_SIZE - 1);

          float fCos = CParticle::Cos(nSinCosIdx);
          float fSin = CParticle::Sin(nSinCosIdx);

          vecPos.x += (fCos - fSin) * fAngle;
          vecPos.y += (fSin + fCos) * fAngle;

          if (TheCamera.IsSphereVisible(vecPos, 2.0f)) {
            float fWaterLevel;

            if (!GetWaterLevel(vecPos.x, vecPos.y, vecPos.z, &fWaterLevel,
                               false)) {
              float fGroundLevel;
              ColData coldata;

              if (GetGroundLevel(vecPos, &fGroundLevel, &coldata, 30.0f)) {
                if (coldata.SurfaceType == SURFACE_SAND) {
                  CEntity *toy = CreateBeachToy(vecPos, BEACHTOY_ANY_LOUNGE);
                  if (toy) {
                    toy->SetHeading(DEGTORAD(
                        CGeneral::GetRandomNumberInRange(0.0f, 359.0f)));
                    FirstLoungePos = cur_pos;
                    bLoungeInit = false;
                  }
                }
              }
            }
          }
        }
      }
    }
  }
}

CEntity *CWaterLevel::CreateBeachToy(CVector const &vec, eBeachToy beachtoy) {
  if (CObject::nNoTempObjects >= NUMTEMPOBJECTS)
    return nil;

  int finalToy = beachtoy;
  bool isStatic = false;
  int model = MI_BEACHBALL;
  switch (beachtoy) {
  case BEACHTOY_ANY_LOUNGE:
    switch (CGeneral::GetRandomNumber() & 7) {
    case 1:
    case 7:
      finalToy = BEACHTOY_LOUNGE_WOOD_UP;
      break;
    case 3:
    case 5:
      finalToy = BEACHTOY_LOUNGE_TOWEL_UP;
      break;
    default:
      finalToy = BEACHTOY_LOUNGE_WOOD_ON;
      break;
    }
    break;
  case BEACHTOY_ANY_TOWEL:
    switch (CGeneral::GetRandomNumber() & 7) {
    case 1:
    case 7:
      finalToy = BEACHTOY_TOWEL2;
      break;
    case 2:
    case 6:
      finalToy = BEACHTOY_TOWEL3;
      break;
    case 3:
    case 5:
      finalToy = BEACHTOY_TOWEL4;
      break;
    default:
      finalToy = BEACHTOY_TOWEL1;
      break;
    }
    if (CObject::nNoTempObjects >= 35) {
      return nil;
    }
  default:
    break;
  }
  switch (finalToy) {
  case BEACHTOY_BALL:
    isStatic = false;
    model = MI_BEACHBALL;
    break;
  case BEACHTOY_LOUNGE_WOOD_UP:
    isStatic = false;
    model = MI_LOUNGE_WOOD_UP;
    break;
  case BEACHTOY_LOUNGE_TOWEL_UP:
    isStatic = false;
    model = MI_LOUNGE_TOWEL_UP;
    break;
  case BEACHTOY_LOUNGE_WOOD_ON:
    isStatic = false;
    model = MI_LOUNGE_WOOD_DN;
    break;
  case BEACHTOY_LOTION:
    model = MI_LOTION;
    isStatic = true;
    break;
  case BEACHTOY_TOWEL1:
    model = MI_BEACHTOWEL01;
    isStatic = true;
    break;
  case BEACHTOY_TOWEL2:
    model = MI_BEACHTOWEL02;
    isStatic = true;
    break;
  case BEACHTOY_TOWEL3:
    model = MI_BEACHTOWEL03;
    isStatic = true;
    break;
  case BEACHTOY_TOWEL4:
    model = MI_BEACHTOWEL04;
    isStatic = true;
    break;
  default:
    break;
  }
  CObject *toy = new CObject(model, true);
  if (toy) {
    toy->SetPosition(vec);
    toy->GetMatrix().UpdateRW();
    toy->m_vecMoveSpeed = CVector(0.f, 0.f, 0.f);
    toy->m_vecTurnSpeed = CVector(0.f, 0.f, 0.f);
    toy->ObjectCreatedBy = TEMP_OBJECT;
    toy->bIsStatic = isStatic;
    CObject::nNoTempObjects++;
    toy->m_nEndOfLifeTime = CTimer::GetTimeInMilliseconds() + 43200000;
    CWorld::Add(toy);
    return toy;
  } else
    return nil;
}
