#ifndef __GTA_WATERLEVEL_H__
#define __GTA_WATERLEVEL_H__

#define WATER_X_OFFSET (400.0f)

#define WATER_Z_OFFSET (0.5f)

#define NO_WATER -128
// Inside the raster but not covered by any picture; the nearest picture's sea
// answers for it. Distinct from NO_WATER, which is a cell that says "land".
#define MASK_GAP (-2)

// The classic waterpro.dat page: 128x128 cells of 32 units. Only the converter
// uses it now; the game reads data/watermask.toml and the pictures it places.
#define WATER_PAGE_SIZE 128

#define MAX_SMALL_SECTORS 384
#define MAX_LARGE_SECTORS 192
#define MAX_HUGE_SECTORS 96
#define MAX_EXTRAHUGE_SECTORS 48

#define SMALL_SECTOR_SIZE 32
#define LARGE_SECTOR_SIZE 64
#define HUGE_SECTOR_SIZE 128
#define EXTRAHUGE_SECTOR_SIZE 256

#define WATER_START_X -2048.0f
#define WATER_END_X 10240.0f

#define WATER_START_Y -2048.0f
#define WATER_END_Y 10240.0f

#define WATER_WIDTH ((WATER_END_X - WATER_START_X))
#define WATER_HEIGHT ((WATER_END_Y - WATER_START_Y))

// WATER_UNSIGN used to be (x + WIDTH/2), which is only the same as
// (x - WATER_START) when the grid is centred on the origin. Anchor the
// conversion to the grid origin so any start/count combination works.
#define WATER_UNSIGN_X(x) ((x) - WATER_START_X)
#define WATER_UNSIGN_Y(y) ((y) - WATER_START_Y)
#define WATER_SIGN_X(x) ((x) + WATER_START_X)
#define WATER_SIGN_Y(y) ((y) + WATER_START_Y)

// 64x64 Large blocks 64x64 each
#define WATER_TO_BLOCK_X(x) (WATER_UNSIGN_X(x) / WATER_BLOCK_SECTORS)
#define WATER_TO_BLOCK_Y(x) (WATER_UNSIGN_Y(x) / WATER_BLOCK_SECTORS)

// 128x128 Small blocks 32x32 each
#define WATER_TO_FINEBLOCK_X(x) (WATER_UNSIGN_X(x) / WATER_FINEBLOCK_SECTORS)
#define WATER_TO_FINEBLOCK_Y(x) (WATER_UNSIGN_Y(x) / WATER_FINEBLOCK_SECTORS)

// 32
#define WATER_SMALL_X(x) (WATER_UNSIGN_X(x) / SMALL_SECTOR_SIZE)
#define WATER_SMALL_Y(y) (WATER_UNSIGN_Y(y) / SMALL_SECTOR_SIZE)
#define WATER_FROM_SMALL_SECTOR_X(x) (WATER_START_X + (x) * SMALL_SECTOR_SIZE)
#define WATER_FROM_SMALL_SECTOR_Y(y) (WATER_START_Y + (y) * SMALL_SECTOR_SIZE)
#define WATER_TO_SMALL_SECTOR_X(x) (WATER_UNSIGN_X(x) / SMALL_SECTOR_SIZE)
#define WATER_TO_SMALL_SECTOR_Y(y) (WATER_UNSIGN_Y(y) / SMALL_SECTOR_SIZE)

// 64
#define WATER_LARGE_X(x) (WATER_UNSIGN_X(x) / LARGE_SECTOR_SIZE)
#define WATER_LARGE_Y(y) (WATER_UNSIGN_Y(y) / LARGE_SECTOR_SIZE)
#define WATER_FROM_LARGE_SECTOR_X(x) (WATER_START_X + (x) * LARGE_SECTOR_SIZE)
#define WATER_FROM_LARGE_SECTOR_Y(y) (WATER_START_Y + (y) * LARGE_SECTOR_SIZE)
#define WATER_TO_LARGE_SECTOR_X(x) (WATER_UNSIGN_X(x) / LARGE_SECTOR_SIZE)
#define WATER_TO_LARGE_SECTOR_Y(y) (WATER_UNSIGN_Y(y) / LARGE_SECTOR_SIZE)

// 128
#define WATER_HUGE_X(x) (WATER_UNSIGN_X(x) / HUGE_SECTOR_SIZE)
#define WATER_HUGE_Y(y) (WATER_UNSIGN_Y(y) / HUGE_SECTOR_SIZE)
#define WATER_FROM_HUGE_SECTOR_X(x) (WATER_START_X + (x) * HUGE_SECTOR_SIZE)
#define WATER_FROM_HUGE_SECTOR_Y(y) (WATER_START_Y + (y) * HUGE_SECTOR_SIZE)
#define WATER_TO_HUGE_SECTOR_X(x) (WATER_UNSIGN_X(x) / HUGE_SECTOR_SIZE)
#define WATER_TO_HUGE_SECTOR_Y(y) (WATER_UNSIGN_Y(y) / HUGE_SECTOR_SIZE)

// 256
#define WATER_EXTRAHUGE_X(x) (WATER_UNSIGN_X(x) / EXTRAHUGE_SECTOR_SIZE)
#define WATER_EXTRAHUGE_Y(y) (WATER_UNSIGN_Y(y) / EXTRAHUGE_SECTOR_SIZE)
#define WATER_FROM_EXTRAHUGE_SECTOR_X(x)                                       \
  (WATER_START_X + (x) * EXTRAHUGE_SECTOR_SIZE)
#define WATER_FROM_EXTRAHUGE_SECTOR_Y(y)                                       \
  (WATER_START_Y + (y) * EXTRAHUGE_SECTOR_SIZE)
#define WATER_TO_EXTRAHUGE_SECTOR_X(x)                                         \
  (WATER_UNSIGN_X(x) / EXTRAHUGE_SECTOR_SIZE)
#define WATER_TO_EXTRAHUGE_SECTOR_Y(y)                                         \
  (WATER_UNSIGN_Y(y) / EXTRAHUGE_SECTOR_SIZE)

struct ColData {
  uint8 SurfaceType;
  uint8 PieceType;
};

enum eBeachToy {
  BEACHTOY_0 = 0,
  BEACHTOY_BALL,
  BEACHTOY_LOUNGE_WOOD_UP,
  BEACHTOY_LOUNGE_TOWEL_UP,
  BEACHTOY_LOUNGE_WOOD_ON,
  BEACHTOY_ANY_LOUNGE,
  BEACHTOY_LOTION,
  BEACHTOY_TOWEL1,
  BEACHTOY_TOWEL2,
  BEACHTOY_TOWEL3,
  BEACHTOY_TOWEL4,
  BEACHTOY_ANY_TOWEL,
};

extern RwRaster *gpWaterRaster;
extern bool gbDontRenderWater;

class CEntity;

class CWaterLevel {
public:
  static int32 ms_nNoOfWaterLevels;
  static float ms_aWaterZs[48];
  // World-space land/water raster: NO_WATER is land, anything else is an index
  // into ms_aWaterZs. Everything outside it is open sea. data/watermask.dat
  // says where it sits and data/watermask.bin carries the cells.
  static int8 *ms_pWaterMask;
  static int32 ms_nWaterMaskWidth;
  static int32 ms_nWaterMaskHeight;
  static int32 ms_nWaterMaskX0; // cell index of the first column
  static int32 ms_nWaterMaskY0;
  static int32
      ms_nOpenSeaLevel; // index into ms_aWaterZs for water outside the mask
  static bool WavesCalculatedThisFrame;

  static bool RequireWavySector;
  static bool MaskCalculatedThisFrame;
  static CVector PreCalculatedMaskPosn;
  static bool m_bRenderSeaBed;
  static int32 m_nRenderWaterLayers;

  static RpAtomic *ms_pWavyAtomic;
  static RpAtomic *ms_pMaskAtomic;

  static void Initialise(void);
  static void Shutdown();

  static void CreateWavyAtomic();
  static void DestroyWavyAtomic();

  // Water page lookups. GetBlock is the 32 unit cell grid used by every
  // query, GetCoarseBlock the 64 unit one used when drawing huge sectors.
  static int8 GetBlock(int x, int y);
  static int8 GetCoarseBlock(int x, int y);

  // Editable exceptions on top of the page, stored in data/waterfix.dat.
  static void LoadWaterFixes(void);
  static void LoadWaterFixFile(const char *path);
  static void ToggleWaterFixAtPlayer(void);
  static void DumpWaterAtPlayer(void);

  static bool GetWaterLevel(float fX, float fY, float fZ, float *pfOutLevel,
                            bool bDontCheckZ);
  static bool GetWaterLevel(CVector coors, float *pfOutLevel,
                            bool bDontCheckZ) {
    return GetWaterLevel(coors.x, coors.y, coors.z, pfOutLevel, bDontCheckZ);
  }
  static bool GetWaterLevelNoWaves(float fX, float fY, float fZ,
                                   float *pfOutLevel);
  static float GetWaterWavesOnly(short x, short y); // unused
  static CVector GetWaterNormal(float fX, float fY);

  static void RenderWater();
  static void RenderTransparentWater(void);
  // unused
  static void RenderOneFlatSmallWaterPoly(float fX, float fY, float fZ,
                                          RwRGBA const &color);
  // inlined
  static void RenderOneFlatLargeWaterPoly(float fX, float fY, float fZ,
                                          RwRGBA const &color);
  static void RenderOneFlatHugeWaterPoly(float fX, float fY, float fZ,
                                         RwRGBA const &color);
  static void RenderOneFlatExtraHugeWaterPoly(float fX, float fY, float fZ,
                                              RwRGBA const &color);
  // inlined
  static void RenderOneWavySector(float fX, float fY, float fZ,
                                  RwRGBA const &color,
                                  bool bDontRender = false);
  // unused
#ifdef PC_WATER
  static void RenderWavyMask(float fX, float fY, float fZ, float fSectorX,
                             float fSectorY, float fCamPosX, float fCamPosY,
                             float fCamDirX, float fCamDirY,
                             RwRGBA const &color);
#else
  static void RenderWavyMask(float fX, float fY, float fZ, float fSectorX,
                             float fSectorY, int32 nCamDirX, int32 nCamDirY,
                             RwRGBA const &color);
#endif

#ifdef PC_WATER
  static void PreCalcWaterGeometry(void);
  static bool PreCalcWavySector(RwRGBA const &color); // fucked up
  static bool PreCalcWavyMask(float fX, float fY, float fZ, float fSectorX,
                              float fSectorY, float fCamPosX, float fCamPosY,
                              float fCamDirX, float fCamDirY,
                              RwRGBA const &color);
#endif

  static void RenderBoatWakes(void);
  static void RenderWakeSegment(CVector2D &vecA, CVector2D &vecB,
                                CVector2D &vecC, CVector2D &vecD, float &fSizeA,
                                float &fSizeB, float &fAlphaA, float &fAlphaB,
                                float &fWakeZ);

  // unused
  static void RenderOneSlopedUnderWaterPoly(float fX, float fY, float fZ,
                                            RwRGBA const &color); // UNUSED
  static void RenderOneFlatSmallWaterPolyBlended(float fX, float fY, float fZ,
                                                 float fCamX, float fCamY,
                                                 RwRGBA const &color,
                                                 RwRGBA const &colorTrans,
                                                 float fDrawDist);
  static float CalcDistanceToWater(float fX, float fY);
  // sea: these quads are the sea surface, not a boat wake or the seabed, so a
  // pipeline that shades the sea may take them.
  static void RenderAndEmptyRenderBuffer(bool sea = false);

  static bool GetGroundLevel(CVector const &vecPosn, float *pfOutLevel,
                             ColData *pData, float fDistance);

  // unused
  static bool IsLocationOutOfWorldBounds_WS(CVector const &vecPosn,
                                            int nOffset);
  // unused
  static bool GetGroundLevel_WS(CVector const &vecPosn, float *pfOutLevel,
                                ColData *pData, float fDistance);
  static bool GetWaterDepth(CVector const &vecPosn, float *pfDepth,
                            float *pfLevelNoWaves, float *pfGroundLevel);

  static void RenderSeaBirds();
  static void RenderShipsOnHorizon();

  static void HandleSeaLifeForms();

  static void HandleBeachToysStuff(void);
  static CEntity *CreateBeachToy(CVector const &vec, eBeachToy beachtoy);
};

#endif // __GTA_WATERLEVEL_H__
