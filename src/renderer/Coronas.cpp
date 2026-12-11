#include "common.h"

#include <algorithm>

#include "Bridge.h"
#include "Camera.h"
#include "Clock.h"
#include "Collision.h"
#include "Coronas.h"
#include "Entity.h"
#include "General.h"
#include "PointLights.h"
#include "RenderBuffer.h"
#include "Shadows.h"
#include "Sprite.h"
#include "Timecycle.h"
#include "Timer.h"
#include "TxdStore.h"
#include "Weather.h"
#include "World.h"
#include "main.h"

#ifdef EXTENDED_PIPELINES
#include "CoralLights.h"
#include "coral.h"
#endif

struct FlareDef {
  float position;
  float size;
  int16 red;
  int16 green;
  int16 blue;
  int16 alpha;
  int16 texture;
};

FlareDef SunFlareDef[] = {
    {-0.5f, 15.0f, 50, 50, 0, 200, 1}, {-1.0f, 10.0f, 50, 20, 0, 200, 2},
    {-1.5f, 15.0f, 50, 0, 0, 200, 3},  {-2.5f, 25.0f, 50, 0, 0, 200, 1},
    {0.5f, 12.5f, 40, 40, 25, 200, 1}, {0.05f, 20.0f, 30, 22, 9, 200, 2},
    {1.3f, 7.5f, 50, 30, 9, 200, 3},   {0.0f, 0.0f, 255, 255, 255, 255, 0}};

FlareDef HeadLightsFlareDef[] = {
    {-0.5f, 15.5, 70, 70, 70, 200, 1},  {-1.0f, 10.0, 70, 70, 70, 200, 2},
    {-1.5f, 5.5f, 50, 50, 50, 200, 3},  {0.5f, 12.0f, 50, 50, 50, 200, 1},
    {0.05f, 20.0f, 40, 40, 40, 200, 2}, {1.3f, 8.0f, 60, 60, 60, 200, 3},
    {-2.0f, 12.0f, 50, 50, 50, 200, 1}, {-2.3f, 15.0f, 40, 40, 40, 200, 2},
    {-3.0f, 16.0f, 40, 40, 40, 200, 3}, {0.0f, 0.0f, 255, 255, 255, 255, 0}};

RwTexture *gpCoronaTexture[9] = {nil, nil, nil, nil, nil, nil, nil, nil, nil};

bool gbBatchedCoronas = true;

float CCoronas::LightsMult = 1.0f;
float CCoronas::SunScreenX;
float CCoronas::SunScreenY;
int CCoronas::MoonSize;
bool CCoronas::SunBlockedByClouds;
int CCoronas::bChangeBrightnessImmediately;
int CCoronas::SpritesLastFrame;
int CCoronas::DrawsLastFrame;

CRegisteredCorona CCoronas::aCoronas[NUMCORONAS];

const char aCoronaSpriteNames[][32] = {"coronastar",
                                       "corona",
                                       "coronamoon",
                                       "coronareflect",
                                       "coronaheadlightline",
                                       "coronahex",
                                       "coronacircle",
                                       "coronaringa",
                                       "streek"};

void CCoronas::Init(void) {
  int i;

  CTxdStore::PushCurrentTxd();
  CTxdStore::SetCurrentTxd(CTxdStore::FindTxdSlot("particle"));

  for (i = 0; i < 9; i++)
    if (gpCoronaTexture[i] == nil)
      gpCoronaTexture[i] = RwTextureRead(aCoronaSpriteNames[i], nil);

  CTxdStore::PopCurrentTxd();

  for (i = 0; i < NUMCORONAS; i++)
    aCoronas[i].id = 0;
}

void CCoronas::Shutdown(void) {
  int i;
  for (i = 0; i < 9; i++)
    if (gpCoronaTexture[i]) {
      RwTextureDestroy(gpCoronaTexture[i]);
      gpCoronaTexture[i] = nil;
    }
}

void CCoronas::Update(void) {
  int i;
  static int LastCamLook = 0;

  LightsMult = Min(LightsMult + 0.03f * CTimer::GetTimeStep(), 1.0f);

  int CamLook = 0;
  if (TheCamera.Cams[TheCamera.ActiveCam].LookingLeft)
    CamLook |= 1;
  if (TheCamera.Cams[TheCamera.ActiveCam].LookingRight)
    CamLook |= 2;
  if (TheCamera.Cams[TheCamera.ActiveCam].LookingBehind)
    CamLook |= 4;
  // BUG?
  if (TheCamera.GetLookDirection() == LOOKING_BEHIND)
    CamLook |= 8;

  if (LastCamLook != CamLook)
    bChangeBrightnessImmediately = 3;
  else
    bChangeBrightnessImmediately = Max(bChangeBrightnessImmediately - 1, 0);
  LastCamLook = CamLook;

  for (i = 0; i < NUMCORONAS; i++)
    if (aCoronas[i].id != 0)
      aCoronas[i].Update();
}

void CCoronas::RegisterCorona(uint32 id, uint8 red, uint8 green, uint8 blue,
                              uint8 alpha, const CVector &coors, float size,
                              float drawDist, RwTexture *tex, int8 flareType,
                              uint8 reflection, uint8 LOScheck,
                              uint8 drawStreak, float someAngle,
                              bool useNearDist, float nearDist) {
  int i;

  if (sq(drawDist) < (TheCamera.GetPosition() - coors).MagnitudeSqr2D())
    return;

  if (useNearDist) {
    float dist = (TheCamera.GetPosition() - coors).Magnitude();
    if (dist < 35.0f)
      return;
    if (dist < 50.0f)
      alpha *= (dist - 35.0f) / (50.0f - 35.0f);
  }

  for (i = 0; i < NUMCORONAS; i++)
    if (aCoronas[i].id == id)
      break;

  if (i == NUMCORONAS) {
    // add a new one

    // find empty slot
    for (i = 0; i < NUMCORONAS; i++)
      if (aCoronas[i].id == 0)
        break;
    if (i == NUMCORONAS)
      return; // no space

    aCoronas[i].fadeAlpha = 0;
    aCoronas[i].offScreen = true;
    aCoronas[i].firstUpdate = true;
    aCoronas[i].renderReflection = false;
    aCoronas[i].lastLOScheck = 0;
    aCoronas[i].sightClear = false;
    aCoronas[i].hasValue[0] = false;
    aCoronas[i].hasValue[1] = false;
    aCoronas[i].hasValue[2] = false;
    aCoronas[i].hasValue[3] = false;
    aCoronas[i].hasValue[4] = false;
    aCoronas[i].hasValue[5] = false;

  } else {
    // use existing one

    if (aCoronas[i].fadeAlpha == 0 && alpha == 0) {
      // unregister
      aCoronas[i].id = 0;
      return;
    }
  }

  aCoronas[i].id = id;
  aCoronas[i].red = red;
  aCoronas[i].green = green;
  aCoronas[i].blue = blue;
  aCoronas[i].alpha = alpha;
  aCoronas[i].coors = coors;
  aCoronas[i].size = size;
  aCoronas[i].someAngle = someAngle;
  aCoronas[i].registeredThisFrame = true;
  aCoronas[i].drawDist = drawDist;
  aCoronas[i].texture = tex;
  aCoronas[i].flareType = flareType;
  aCoronas[i].reflection = reflection;
  aCoronas[i].LOScheck = LOScheck;
  aCoronas[i].drawStreak = drawStreak;
  aCoronas[i].useNearDist = useNearDist;
  aCoronas[i].nearDist = nearDist;
}

void CCoronas::RegisterCorona(uint32 id, uint8 red, uint8 green, uint8 blue,
                              uint8 alpha, const CVector &coors, float size,
                              float drawDist, uint8 type, int8 flareType,
                              uint8 reflection, uint8 LOScheck,
                              uint8 drawStreak, float someAngle,
                              bool useNearDist, float nearDist) {
  RegisterCorona(id, red, green, blue, alpha, coors, size, drawDist,
                 gpCoronaTexture[type], flareType, reflection, LOScheck,
                 drawStreak, someAngle, useNearDist, nearDist);
}

int CCoronas::GetActiveCoronas(CRegisteredCorona **out, int max) {
  int n = 0;
  for (int i = 0; i < NUMCORONAS && n < max; i++)
    if (aCoronas[i].registeredThisFrame)
      out[n++] = &aCoronas[i];
  return n;
}

void CCoronas::UpdateCoronaCoors(uint32 id, const CVector &coors,
                                 float drawDist, float someAngle) {
  int i;

  if (sq(drawDist) < (TheCamera.GetPosition() - coors).MagnitudeSqr2D())
    return;

  for (i = 0; i < NUMCORONAS; i++)
    if (aCoronas[i].id == id)
      break;

  if (i == NUMCORONAS)
    return;

  if (aCoronas[i].fadeAlpha == 0)
    aCoronas[i].id = 0; // faded out, remove
  else {
    aCoronas[i].coors = coors;
    aCoronas[i].someAngle = someAngle;
  }
}

static RwIm2DVertex vertexbufferX[2];

// One queued billboard of the batched pass: the six vertices it will be drawn
// with, the texture it needs and the depth test its entry asked for.
struct CoronaQuad {
  RwIm2DVertex verts[6];
  RwTexture *texture;
  float depth;
  uint8 depthTest;
};

// The 56 slots with their flares never produce more than a few hundred quads, so
// a frame does not fill this; a run that does flushes at a quad boundary. Both
// librw backends take 10000 vertices in one Im2D primitive, and a full batch
// here is 3072, well under that.
enum { CORONA_BATCH_QUADS = 512 };
static CoronaQuad coronaQuads[CORONA_BATCH_QUADS];
static uint16 coronaQuadOrder[CORONA_BATCH_QUADS];
static RwIm2DVertex coronaBatchVerts[CORONA_BATCH_QUADS * 6];
static int coronaQuadCount;
static int coronaSprites;
static int coronaBatches;

static void FlushCoronaBatch(void);

// The screen Z of a billboard at camera depth z. CSprite computes the same
// value for every sprite it draws; the pass needs it once per quad and cannot
// reach the static it lives in.
static float CoronaScreenZ(float z) {
  return CSprite::GetNearScreenZ() +
         (z - CDraw::GetNearClipZ()) *
             (CSprite::GetFarScreenZ() - CSprite::GetNearScreenZ()) *
             CDraw::GetFarClipZ() /
             ((CDraw::GetFarClipZ() - CDraw::GetNearClipZ()) * z);
}

// Reserve the next quad and hand its vertices back. Flushing here keeps the
// batch bounded without changing what is drawn: the flush splits the quads
// into more primitives, it never drops one.
static RwIm2DVertex *NextCoronaQuad(RwTexture *texture, int depthTest,
                                    float depth) {
  CoronaQuad *q;

  if (coronaQuadCount == CORONA_BATCH_QUADS)
    FlushCoronaBatch();

  q = &coronaQuads[coronaQuadCount++];
  q->texture = texture;
  q->depth = depth;
  q->depthTest = depthTest != 0;
  coronaSprites++;
  return q->verts;
}

static void CoronaQuadVertex(RwIm2DVertex *v, float x, float y, float z,
                             float screenz, float recipz, float u, float vv,
                             uint8 r, uint8 g, uint8 b, uint8 a) {
  RwIm2DVertexSetScreenX(v, x);
  RwIm2DVertexSetScreenY(v, y);
  RwIm2DVertexSetScreenZ(v, screenz);
  RwIm2DVertexSetCameraZ(v, z);
  RwIm2DVertexSetRecipCameraZ(v, recipz);
  RwIm2DVertexSetIntRGBA(v, r, g, b, a);
  RwIm2DVertexSetU(v, u, recipz);
  RwIm2DVertexSetV(v, vv, recipz);
}

// The quad CSprite::RenderOneXLUSprite draws: axis aligned, clipped to the
// screen by moving the texture coordinates instead of culling.
static void QueueCoronaQuadFlat(RwTexture *texture, float x, float y, float z,
                                float w, float h, uint8 r, uint8 g, uint8 b,
                                int16 intens, float recipz, uint8 a,
                                int depthTest) {
  float xs[4], ys[4], us[4], vs[4];
  float screenz;
  static const int indices[6] = {0, 1, 2, 0, 2, 3};
  RwIm2DVertex *v;
  int i;

  xs[0] = x - w;
  us[0] = 0.0f;
  xs[1] = x - w;
  us[1] = 0.0f;
  xs[2] = x + w;
  us[2] = 1.0f;
  xs[3] = x + w;
  us[3] = 1.0f;

  ys[0] = y - h;
  vs[0] = 0.0f;
  ys[1] = y + h;
  vs[1] = 1.0f;
  ys[2] = y + h;
  vs[2] = 1.0f;
  ys[3] = y - h;
  vs[3] = 0.0f;

  for (i = 0; i < 4; i++) {
    if (xs[i] < 0.0f) {
      us[i] = -xs[i] / (2.0f * w);
      xs[i] = 0.0f;
    }
    if (xs[i] > SCREEN_WIDTH) {
      us[i] = 1.0f - (xs[i] - SCREEN_WIDTH) / (2.0f * w);
      xs[i] = SCREEN_WIDTH;
    }
    if (ys[i] < 0.0f) {
      vs[i] = -ys[i] / (2.0f * h);
      ys[i] = 0.0f;
    }
    if (ys[i] > SCREEN_HEIGHT) {
      vs[i] = 1.0f - (ys[i] - SCREEN_HEIGHT) / (2.0f * h);
      ys[i] = SCREEN_HEIGHT;
    }
  }

  screenz = CoronaScreenZ(z);
  v = NextCoronaQuad(texture, depthTest, z);
  for (i = 0; i < 6; i++)
    CoronaQuadVertex(&v[i], xs[indices[i]], ys[indices[i]], z, screenz, recipz,
                     us[indices[i]], vs[indices[i]], r * intens >> 8,
                     g * intens >> 8, b * intens >> 8, a);
}

// The quad CSprite::RenderOneXLUSprite_Rotate_Aspect draws: rolled, faded out
// close to the camera, culled when all four corners are off screen and never
// clipped.
static void QueueCoronaQuadRolled(RwTexture *texture, float x, float y, float z,
                                  float w, float h, uint8 r, uint8 g, uint8 b,
                                  int16 intens, float recipz, float roll,
                                  uint8 a, int depthTest) {
  float c, s;
  float xs[4], ys[4], us[4], vs[4];
  float screenz;
  static const int indices[6] = {0, 1, 2, 0, 2, 3};
  RwIm2DVertex *v;
  int i;

  c = Cos(roll);
  s = Sin(roll);

  // Fade out when too near, the same ramp the sprite function applies.
  if (z < 2.3f) {
    if (z < 1.3f)
      return;
    int f = (z - 1.3f) / (2.3f - 1.3f) * 255;
    r = f * r >> 8;
    g = f * g >> 8;
    b = f * b >> 8;
    intens = f * intens >> 8;
  }

  xs[0] = x + w * (-c - s);
  us[0] = 0.0f;
  xs[1] = x + w * (-c + s);
  us[1] = 0.0f;
  xs[2] = x + w * (+c + s);
  us[2] = 1.0f;
  xs[3] = x + w * (+c - s);
  us[3] = 1.0f;

  ys[0] = y + h * (-c + s);
  vs[0] = 0.0f;
  ys[1] = y + h * (+c + s);
  vs[1] = 1.0f;
  ys[2] = y + h * (+c - s);
  vs[2] = 1.0f;
  ys[3] = y + h * (-c - s);
  vs[3] = 0.0f;

  if (xs[0] < 0.0f && xs[1] < 0.0f && xs[2] < 0.0f && xs[3] < 0.0f)
    return;
  if (ys[0] < 0.0f && ys[1] < 0.0f && ys[2] < 0.0f && ys[3] < 0.0f)
    return;
  if (xs[0] > SCREEN_WIDTH && xs[1] > SCREEN_WIDTH && xs[2] > SCREEN_WIDTH &&
      xs[3] > SCREEN_WIDTH)
    return;
  if (ys[0] > SCREEN_HEIGHT && ys[1] > SCREEN_HEIGHT && ys[2] > SCREEN_HEIGHT &&
      ys[3] > SCREEN_HEIGHT)
    return;

  screenz = CoronaScreenZ(z);
  v = NextCoronaQuad(texture, depthTest, z);
  for (i = 0; i < 6; i++)
    CoronaQuadVertex(&v[i], xs[indices[i]], ys[indices[i]], z, screenz, recipz,
                     us[indices[i]], vs[indices[i]], r * intens >> 8,
                     g * intens >> 8, b * intens >> 8, a);
}

// Group the frame's quads and draw one primitive per group. The order is the
// depth test, then the texture, then camera depth far to near; the depth key is
// invisible under the additive blend and is the order a blended effect needs.
static void FlushCoronaBatch(void) {
  int i, out, n;

  n = coronaQuadCount;
  if (n == 0)
    return;

  for (i = 0; i < n; i++)
    coronaQuadOrder[i] = i;
  std::sort(coronaQuadOrder, coronaQuadOrder + n,
            [](uint16 a, uint16 b) {
              const CoronaQuad &qa = coronaQuads[a];
              const CoronaQuad &qb = coronaQuads[b];
              if (qa.depthTest != qb.depthTest)
                return qa.depthTest < qb.depthTest;
              if (qa.texture != qb.texture)
                return (uintptr)qa.texture < (uintptr)qb.texture;
              return qa.depth > qb.depth;
            });

  out = 0;
  i = 0;
  while (i < n) {
    RwTexture *texture = coronaQuads[coronaQuadOrder[i]].texture;
    uint8 depthTest = coronaQuads[coronaQuadOrder[i]].depthTest;
    int first = out;

    while (i < n && coronaQuads[coronaQuadOrder[i]].texture == texture &&
           coronaQuads[coronaQuadOrder[i]].depthTest == depthTest) {
      memcpy(&coronaBatchVerts[out], coronaQuads[coronaQuadOrder[i]].verts,
             sizeof(RwIm2DVertex) * 6);
      out += 6;
      i++;
    }

    RwRenderStateSet(rwRENDERSTATEZTESTENABLE,
                     depthTest ? (void *)TRUE : (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER,
                     RwTextureGetRaster(texture));
    RwIm2DRenderPrimitive(rwPRIMTYPETRILIST, &coronaBatchVerts[first],
                          out - first);
    coronaBatches++;
  }

  coronaQuadCount = 0;
}

// One billboard of the sprite pass, through the batch or straight to the
// device. The corona sprite itself is the rolled case; the streak texture and
// the flares are flat quads.
static void DrawCoronaSprite(RwTexture *texture, float x, float y, float z,
                             float w, float h, uint8 r, uint8 g, uint8 b,
                             int16 intens, float recipz, uint8 a, int depthTest) {
  if (gbBatchedCoronas) {
    QueueCoronaQuadRolled(texture, x, y, z, w, h, r, g, b, intens, recipz,
                          20.0f * recipz, a, depthTest);
    return;
  }

  coronaSprites++;
  coronaBatches++;
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(texture));
  CSprite::RenderOneXLUSprite_Rotate_Aspect(x, y, z, w, h, r, g, b, intens,
                                            recipz, 20.0f * recipz, a);
}

static void DrawCoronaSpriteFlat(RwTexture *texture, float x, float y, float z,
                                 float w, float h, uint8 r, uint8 g, uint8 b,
                                 int16 intens, float recipz, uint8 a,
                                 int depthTest) {
  if (gbBatchedCoronas) {
    QueueCoronaQuadFlat(texture, x, y, z, w, h, r, g, b, intens, recipz, a,
                        depthTest);
    return;
  }

  coronaSprites++;
  coronaBatches++;
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(texture));
  CSprite::RenderOneXLUSprite(x, y, z, w, h, r, g, b, intens, recipz, a);
}

void CCoronas::Render(void) {
  int i, j;
  int screenw, screenh;

  PUSH_RENDERGROUP("CCoronas::Render");

  screenw = RwRasterGetWidth(RwCameraGetRaster(Scene.camera));
  screenh = RwRasterGetHeight(RwCameraGetRaster(Scene.camera));

  if (gbBatchedCoronas) {
    // The sprite maths is written in terms of the camera's near and far screen
    // Z, and the pass used to borrow whatever the last effect left behind.
    CSprite::InitSpriteBuffer();
    coronaQuadCount = 0;
  }
  coronaSprites = 0;
  coronaBatches = 0;

  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);

  for (i = 0; i < NUMCORONAS; i++) {
    for (j = 5; j > 0; j--) {
      aCoronas[i].prevX[j] = aCoronas[i].prevX[j - 1];
      aCoronas[i].prevY[j] = aCoronas[i].prevY[j - 1];
      aCoronas[i].prevRed[j] = aCoronas[i].prevRed[j - 1];
      aCoronas[i].prevGreen[j] = aCoronas[i].prevGreen[j - 1];
      aCoronas[i].prevBlue[j] = aCoronas[i].prevBlue[j - 1];
      aCoronas[i].hasValue[j] = aCoronas[i].hasValue[j - 1];
    }
    aCoronas[i].hasValue[0] = false;

    if (aCoronas[i].id == 0 ||
        aCoronas[i].fadeAlpha == 0 && aCoronas[i].alpha == 0)
      continue;

    // A lamp that Coral's light list is lighting this frame does not also need
    // its glow sprite: the light is in the frame, on the wall and on the road,
    // and the sprite is the stand-in that said so before there was one. The
    // record is read from this same corona, so the light stays; only the sprite
    // goes.
#ifdef EXTENDED_PIPELINES
    if (Coral::WantsWorld() &&
        CoralLights::Covers(aCoronas[i].coors.x, aCoronas[i].coors.y,
                            aCoronas[i].coors.z, 1.0f))
      continue;
#endif

    CVector spriteCoors;
    float spritew, spriteh;
    if (!CSprite::CalcScreenCoors(aCoronas[i].coors, &spriteCoors, &spritew,
                                  &spriteh, true)) {
      aCoronas[i].offScreen = true;
      aCoronas[i].sightClear = false;
    } else {
      aCoronas[i].offScreen = false;

      if (spriteCoors.x < 0.0f || spriteCoors.y < 0.0f ||
          spriteCoors.x > screenw || spriteCoors.y > screenh) {
        aCoronas[i].offScreen = true;
        aCoronas[i].sightClear = false;
      } else {
        if (CTimer::GetTimeInMilliseconds() > aCoronas[i].lastLOScheck + 2000) {
          aCoronas[i].lastLOScheck = CTimer::GetTimeInMilliseconds();
          aCoronas[i].sightClear = CWorld::GetIsLineOfSightClear(
              aCoronas[i].coors, TheCamera.Cams[TheCamera.ActiveCam].Source,
              true, true, false, false, false, true, false);
        }

        // add new streak point
        if (aCoronas[i].sightClear) {
          aCoronas[i].prevX[0] = spriteCoors.x;
          aCoronas[i].prevY[0] = spriteCoors.y;
          aCoronas[i].prevRed[0] = aCoronas[i].red;
          aCoronas[i].prevGreen[0] = aCoronas[i].green;
          aCoronas[i].prevBlue[0] = aCoronas[i].blue;
          aCoronas[i].hasValue[0] = true;
        }

        // if distance too big, break streak
        if (aCoronas[i].hasValue[1]) {
          if (Abs(aCoronas[i].prevX[0] - aCoronas[i].prevX[1]) > 50.0f ||
              Abs(aCoronas[i].prevY[0] - aCoronas[i].prevY[1]) > 50.0f)
            aCoronas[i].hasValue[0] = false;
        }
      }

      if (aCoronas[i].fadeAlpha && spriteCoors.z < aCoronas[i].drawDist) {
        float recipz = 1.0f / spriteCoors.z;
        float fadeDistance = aCoronas[i].drawDist / 2.0f;
        float distanceFade =
            spriteCoors.z < fadeDistance
                ? 1.0f
                : 1.0f - (spriteCoors.z - fadeDistance) / fadeDistance;
        int totalFade = aCoronas[i].fadeAlpha * distanceFade;
        int depthTest = aCoronas[i].LOScheck == LOSCHECK_OFF;

        if (!gbBatchedCoronas)
          RwRenderStateSet(rwRENDERSTATEZTESTENABLE,
                           depthTest ? (void *)TRUE : (void *)FALSE);

        // render corona itself
        if (aCoronas[i].texture) {
          float fogscale =
              CWeather::Foggyness * Min(spriteCoors.z, 40.0f) / 40.0f + 1.0f;
          if (CCoronas::aCoronas[i].id == SUN_CORE)
            spriteCoors.z = 0.95f * RwCameraGetFarClipPlane(Scene.camera);
          spriteCoors.z -= aCoronas[i].nearDist;

          if (aCoronas[i].texture == gpCoronaTexture[8]) {
            // what's this?
            float f = 1.0f - aCoronas[i].someAngle * 2.0f / PI;
            float wscale = 6.0f * sq(sq(sq(f))) + 0.5f;
            float hscale = 0.35f - (wscale - 0.5f) * 0.06f;
            hscale = Max(hscale, 0.15f);

            DrawCoronaSpriteFlat(
                aCoronas[i].texture, spriteCoors.x, spriteCoors.y,
                spriteCoors.z, spritew * aCoronas[i].size * wscale,
                spriteh * aCoronas[i].size * fogscale * hscale,
                CCoronas::aCoronas[i].red / fogscale,
                CCoronas::aCoronas[i].green / fogscale,
                CCoronas::aCoronas[i].blue / fogscale, totalFade, recipz, 255,
                depthTest);
          } else {
            DrawCoronaSprite(
                aCoronas[i].texture, spriteCoors.x, spriteCoors.y,
                spriteCoors.z, spritew * aCoronas[i].size * fogscale,
                spriteh * aCoronas[i].size * fogscale,
                CCoronas::aCoronas[i].red / fogscale,
                CCoronas::aCoronas[i].green / fogscale,
                CCoronas::aCoronas[i].blue / fogscale, totalFade, recipz, 255,
                depthTest);
          }
        }

        // render flares
        if (aCoronas[i].flareType != FLARE_NONE) {
          FlareDef *flare;

          switch (aCoronas[i].flareType) {
          case FLARE_SUN:
            flare = SunFlareDef;
            break;
          case FLARE_HEADLIGHTS:
            flare = HeadLightsFlareDef;
            break;
          default:
            assert(0);
          }

          for (; flare->texture; flare++) {
            DrawCoronaSpriteFlat(
                gpCoronaTexture[flare->texture + 4],
                (spriteCoors.x - (screenw / 2)) * flare->position +
                    (screenw / 2),
                (spriteCoors.y - (screenh / 2)) * flare->position +
                    (screenh / 2),
                spriteCoors.z, 4.0f * flare->size * spritew / spriteh,
                4.0f * flare->size, (flare->red * aCoronas[i].red) >> 8,
                (flare->green * aCoronas[i].green) >> 8,
                (flare->blue * aCoronas[i].blue) >> 8,
                (totalFade * flare->alpha) >> 8, recipz, 255, depthTest);
          }
        }
      }
    }
  }

  if (gbBatchedCoronas)
    FlushCoronaBatch();

  SpritesLastFrame = coronaSprites;
  DrawsLastFrame = coronaBatches;

#ifndef MASTER
  // One line every couple of seconds: what the sprite pass wanted and what it
  // cost. With batching the draws are the texture groups, without it every
  // sprite is its own primitive.
  {
    static uint32 lastReport;
    if (CTimer::GetTimeInMilliseconds() > lastReport + 2000) {
      lastReport = CTimer::GetTimeInMilliseconds();
      debug("coronas: %d sprites in %d draws (%s)\n", coronaSprites,
            coronaBatches, gbBatchedCoronas ? "batched" : "per sprite");
    }
  }
#endif

  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);

  // streaks
  for (i = 0; i < NUMCORONAS; i++) {
    if (aCoronas[i].id == 0 || !aCoronas[i].drawStreak)
      continue;

    for (j = 0; j < 5; j++) {
      if (!aCoronas[i].hasValue[j] || !aCoronas[i].hasValue[j + 1])
        continue;

      int alpha1 = (float)(6 - j) / 6 * 128;
      int alpha2 = (float)(6 - (j + 1)) / 6 * 128;

      RwIm2DVertexSetScreenX(&vertexbufferX[0], aCoronas[i].prevX[j]);
      RwIm2DVertexSetScreenY(&vertexbufferX[0], aCoronas[i].prevY[j]);
      RwIm2DVertexSetIntRGBA(&vertexbufferX[0],
                             aCoronas[i].prevRed[j] * alpha1 / 256,
                             aCoronas[i].prevGreen[j] * alpha1 / 256,
                             aCoronas[i].prevBlue[j] * alpha1 / 256, 255);
      RwIm2DVertexSetScreenX(&vertexbufferX[1], aCoronas[i].prevX[j + 1]);
      RwIm2DVertexSetScreenY(&vertexbufferX[1], aCoronas[i].prevY[j + 1]);
      RwIm2DVertexSetIntRGBA(&vertexbufferX[1],
                             aCoronas[i].prevRed[j + 1] * alpha2 / 256,
                             aCoronas[i].prevGreen[j + 1] * alpha2 / 256,
                             aCoronas[i].prevBlue[j + 1] * alpha2 / 256, 255);

#ifdef FIX_BUGS
      RwIm2DVertexSetScreenZ(&vertexbufferX[0], RwIm2DGetNearScreenZ());
      RwIm2DVertexSetCameraZ(&vertexbufferX[0],
                             RwCameraGetNearClipPlane(Scene.camera));
      RwIm2DVertexSetRecipCameraZ(
          &vertexbufferX[0], 1.0f / RwCameraGetNearClipPlane(Scene.camera));
      RwIm2DVertexSetScreenZ(&vertexbufferX[1], RwIm2DGetNearScreenZ());
      RwIm2DVertexSetCameraZ(&vertexbufferX[1],
                             RwCameraGetNearClipPlane(Scene.camera));
      RwIm2DVertexSetRecipCameraZ(
          &vertexbufferX[1], 1.0f / RwCameraGetNearClipPlane(Scene.camera));
#endif

      RwIm2DRenderLine(vertexbufferX, 2, 0, 1);
    }
  }

  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);

  POP_RENDERGROUP();
}

void CCoronas::RenderReflections(void) {
  int i;
  CColPoint point;
  CEntity *entity;

  if (CWeather::WetRoads > 0.0f) {
    PUSH_RENDERGROUP("CCoronas::RenderReflections");

    CSprite::InitSpriteBuffer();

    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER,
                     RwTextureGetRaster(gpCoronaTexture[3]));

    for (i = 0; i < NUMCORONAS; i++) {
      if (aCoronas[i].id == 0 ||
          aCoronas[i].fadeAlpha == 0 && aCoronas[i].alpha == 0 ||
          aCoronas[i].reflection == 0)
        continue;

      // check if we want a reflection on this corona
      if (aCoronas[i].renderReflection) {
        if (((CTimer::GetRenderFrameCounter() + i) & 0xF) == 0 &&
            CWorld::ProcessVerticalLine(aCoronas[i].coors, -1000.0f, point,
                                        entity, true, false, false, false, true,
                                        false, nil))
          aCoronas[i].heightAboveRoad = aCoronas[i].coors.z - point.point.z;
      } else {
        if (CWorld::ProcessVerticalLine(aCoronas[i].coors, -1000.0f, point,
                                        entity, true, false, false, false, true,
                                        false, nil)) {
          aCoronas[i].heightAboveRoad = aCoronas[i].coors.z - point.point.z;
          aCoronas[i].renderReflection = true;
        }
      }

      // Don't draw if reflection is too high
      if (aCoronas[i].renderReflection && aCoronas[i].heightAboveRoad < 20.0f) {
        // don't draw if camera is below road
        if (CCoronas::aCoronas[i].coors.z - aCoronas[i].heightAboveRoad >
            TheCamera.GetPosition().z)
          continue;

        CVector coors = aCoronas[i].coors;
        coors.z -= 2.0f * aCoronas[i].heightAboveRoad;

        CVector spriteCoors;
        float spritew, spriteh;
        if (CSprite::CalcScreenCoors(coors, &spriteCoors, &spritew, &spriteh,
                                     true)) {
          float drawDist = 0.75f * aCoronas[i].drawDist;
          drawDist = Min(drawDist, 55.0f);
          if (spriteCoors.z < drawDist) {
            float fadeDistance = drawDist / 2.0f;
            float distanceFade =
                spriteCoors.z < fadeDistance
                    ? 1.0f
                    : 1.0f - (spriteCoors.z - fadeDistance) / fadeDistance;
            distanceFade = Clamp(distanceFade, 0.0f, 1.0f);
            float recipz = 1.0f / RwCameraGetNearClipPlane(Scene.camera);
            float heightFade = (20.0f - aCoronas[i].heightAboveRoad) / 20.0f;
            int intensity =
                distanceFade * heightFade * 230.0 * CWeather::WetRoads;

            CSprite::RenderBufferedOneXLUSprite(
#ifdef FIX_BUGS
                spriteCoors.x, spriteCoors.y, spriteCoors.z,
#else
                spriteCoors.x, spriteCoors.y, RwIm2DGetNearScreenZ(),
#endif
                spritew * aCoronas[i].size * 0.75f,
                spriteh * aCoronas[i].size * 2.0f,
                (intensity * CCoronas::aCoronas[i].red) >> 8,
                (intensity * CCoronas::aCoronas[i].green) >> 8,
                (intensity * CCoronas::aCoronas[i].blue) >> 8, 255, recipz,
                255);
          }
        }
      }
    }
    CSprite::FlushSpriteBuffer();

    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);

    POP_RENDERGROUP();
  } else {
    for (i = 0; i < NUMCORONAS; i++)
      aCoronas[i].renderReflection = false;
  }
}

void CCoronas::RenderSunReflection(void) {
  float sunZDir = CTimeCycle::GetSunDirection().z;
  if (sunZDir > -0.05f) {
    float intensity = (0.3f - Abs(sunZDir - 0.25f)) / 0.3f *
                      (1.0f - CWeather::CloudCoverage) *
                      (1.0f - CWeather::Foggyness) * (1.0f - CWeather::Wind);
    if (intensity > 0.0f) {
      int r = (CTimeCycle::GetSunCoreRed() + CTimeCycle::GetSunCoronaRed()) *
              intensity * 0.25f;
      int g =
          (CTimeCycle::GetSunCoreGreen() + CTimeCycle::GetSunCoronaGreen()) *
          intensity * 0.25f;
      int b = (CTimeCycle::GetSunCoreBlue() + CTimeCycle::GetSunCoronaBlue()) *
              intensity * 0.25f;

      CVector sunPos =
          40.0f * CTimeCycle::GetSunDirection() + TheCamera.GetPosition();
      sunPos.z = 0.5f * CWeather::Wind + 6.1f;
      CVector sunDir = CTimeCycle::GetSunDirection();
      sunDir.z = 0.0;
      sunDir.Normalise();

      TempBufferIndicesStored = 6;
      TempBufferRenderIndexList[0] = 2;
      TempBufferRenderIndexList[1] = 1;
      TempBufferRenderIndexList[2] = 0;
      TempBufferRenderIndexList[3] = 2;
      TempBufferRenderIndexList[4] = 3;
      TempBufferRenderIndexList[5] = 1;

      // 60 unit square in sun direction
      TempBufferVerticesStored = 4;
      RwIm3DVertexSetRGBA(&TempBufferRenderVertices[0], r, g, b, 255);
      RwIm3DVertexSetPos(&TempBufferRenderVertices[0],
                         sunPos.x + 30.0f * sunDir.y,
                         sunPos.y - 30.0f * sunDir.x, sunPos.z);
      RwIm3DVertexSetRGBA(&TempBufferRenderVertices[1], r, g, b, 255);
      RwIm3DVertexSetPos(&TempBufferRenderVertices[1],
                         sunPos.x - 30.0f * sunDir.y,
                         sunPos.y + 30.0f * sunDir.x, sunPos.z);
      RwIm3DVertexSetRGBA(&TempBufferRenderVertices[2], r, g, b, 255);
      RwIm3DVertexSetPos(&TempBufferRenderVertices[2],
                         sunPos.x + 60.0f * sunDir.x + 30.0f * sunDir.y,
                         sunPos.y + 60.0f * sunDir.y - 30.0f * sunDir.x,
                         sunPos.z);
      RwIm3DVertexSetRGBA(&TempBufferRenderVertices[3], r, g, b, 255);
      RwIm3DVertexSetPos(&TempBufferRenderVertices[3],
                         sunPos.x + 60.0f * sunDir.x - 30.0f * sunDir.y,
                         sunPos.y + 60.0f * sunDir.y + 30.0f * sunDir.x,
                         sunPos.z);

      RwIm3DVertexSetU(&TempBufferRenderVertices[0], 0.0f);
      RwIm3DVertexSetV(&TempBufferRenderVertices[0], 1.0f);
      RwIm3DVertexSetU(&TempBufferRenderVertices[1], 1.0f);
      RwIm3DVertexSetV(&TempBufferRenderVertices[1], 1.0f);
      RwIm3DVertexSetU(&TempBufferRenderVertices[2], 0.0f);
      RwIm3DVertexSetV(&TempBufferRenderVertices[2], 0.5f);
      RwIm3DVertexSetU(&TempBufferRenderVertices[3], 1.0f);
      RwIm3DVertexSetV(&TempBufferRenderVertices[3], 0.5f);

      int timeInc = 0;
      int sideInc = 0;
      int fwdInc = 0;
      for (int i = 0; i < 20; i++) {
        TempBufferRenderIndexList[TempBufferIndicesStored + 0] =
            TempBufferVerticesStored;
        TempBufferRenderIndexList[TempBufferIndicesStored + 1] =
            TempBufferVerticesStored - 1;
        TempBufferRenderIndexList[TempBufferIndicesStored + 2] =
            TempBufferVerticesStored - 2;
        TempBufferRenderIndexList[TempBufferIndicesStored + 3] =
            TempBufferVerticesStored;
        TempBufferRenderIndexList[TempBufferIndicesStored + 4] =
            TempBufferVerticesStored + 1;
        TempBufferRenderIndexList[TempBufferIndicesStored + 5] =
            TempBufferVerticesStored - 1;
        TempBufferIndicesStored += 6;

        // What a weird way to do it...
        float fwdLen = fwdInc / 20 + 60;
        float sideLen = sideInc / 20 + 30;
        sideLen +=
            10.0f *
            Sin((float)(CTimer::GetTimeInMilliseconds() + timeInc & 0x7FF) /
                0x800 * TWOPI);
        timeInc += 900;
        sideInc += 970;
        fwdInc += 1440;

        RwIm3DVertexSetRGBA(
            &TempBufferRenderVertices[TempBufferVerticesStored + 0], r, g, b,
            255);
        RwIm3DVertexSetPos(
            &TempBufferRenderVertices[TempBufferVerticesStored + 0],
            sunPos.x + fwdLen * sunDir.x + sideLen * sunDir.y,
            sunPos.y + fwdLen * sunDir.y - sideLen * sunDir.x, sunPos.z);

        RwIm3DVertexSetRGBA(
            &TempBufferRenderVertices[TempBufferVerticesStored + 1], r, g, b,
            255);
        RwIm3DVertexSetPos(
            &TempBufferRenderVertices[TempBufferVerticesStored + 1],
            sunPos.x + fwdLen * sunDir.x - sideLen * sunDir.y,
            sunPos.y + fwdLen * sunDir.y + sideLen * sunDir.x, sunPos.z);

        RwIm3DVertexSetU(
            &TempBufferRenderVertices[TempBufferVerticesStored + 0], 0.0f);
        RwIm3DVertexSetV(
            &TempBufferRenderVertices[TempBufferVerticesStored + 0], 0.5f);
        RwIm3DVertexSetU(
            &TempBufferRenderVertices[TempBufferVerticesStored + 1], 1.0f);
        RwIm3DVertexSetV(
            &TempBufferRenderVertices[TempBufferVerticesStored + 1], 0.5f);
        TempBufferVerticesStored += 2;
      }

      RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
      RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
      RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
      RwRenderStateSet(rwRENDERSTATEFOGTYPE, (void *)rwFOGTYPELINEAR);
      RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
      RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
      RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
      RwRenderStateSet(rwRENDERSTATETEXTURERASTER,
                       RwTextureGetRaster(gpCoronaTexture[4]));
      if (RwIm3DTransform(TempBufferRenderVertices, TempBufferVerticesStored,
                          nil, rwIM3D_VERTEXUV)) {
        RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST,
                                     TempBufferRenderIndexList,
                                     TempBufferIndicesStored);
        RwIm3DEnd();
      }
      RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
      RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
      RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
      RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
      RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
      RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
      TempBufferVerticesStored = 0;
      TempBufferIndicesStored = 0;
    }
  }
}

void CCoronas::DoSunAndMoon(void) {
  // yeah, moon is done somewhere else....

  CVector sunCoors = CTimeCycle::GetSunDirection();
  sunCoors *= 150.0f;
  sunCoors += TheCamera.GetPosition();

  if (CTimeCycle::GetSunDirection().z > -0.2f) {
    float size = ((CGeneral::GetRandomNumber() & 0xFF) * 0.005f + 10.0f) *
                 CTimeCycle::GetSunSize();
    RegisterCorona(SUN_CORE, CTimeCycle::GetSunCoreRed(),
                   CTimeCycle::GetSunCoreGreen(), CTimeCycle::GetSunCoreBlue(),
                   255, sunCoors, size, 999999.88f, TYPE_STAR, FLARE_NONE,
                   REFLECTION_OFF, LOSCHECK_OFF, STREAK_OFF, 0.0f);

    if (CTimeCycle::GetSunDirection().z > 0.0f && !CGame::IsInInterior())
      RegisterCorona(SUN_CORONA, CTimeCycle::GetSunCoronaRed(),
                     CTimeCycle::GetSunCoronaGreen(),
                     CTimeCycle::GetSunCoronaBlue(), 255, sunCoors,
                     25.0f * CTimeCycle::GetSunSize(), 999999.88f, TYPE_STAR,
                     FLARE_SUN, REFLECTION_OFF, LOSCHECK_ON, STREAK_OFF, 0.0f);
  }

  CVector spriteCoors;
  float spritew, spriteh;
  if (CSprite::CalcScreenCoors(sunCoors, &spriteCoors, &spritew, &spriteh,
                               true)) {
    SunScreenX = spriteCoors.x;
    SunScreenY = spriteCoors.y;
  } else {
    SunScreenX = 1000000.0f;
    SunScreenY = 1000000.0f;
  }
}

void CRegisteredCorona::Update(void) {
  if (!registeredThisFrame)
    alpha = 0;

  if (LOScheck &&
      (CCoronas::SunBlockedByClouds && id == CCoronas::SUN_CORONA ||
       !CWorld::GetIsLineOfSightClear(coors, TheCamera.GetPosition(), true,
                                      false, false, false, false, false))) {
    // Corona is blocked, fade out
    fadeAlpha = Max(fadeAlpha - 15.0f * CTimer::GetTimeStep(), 0.0f);
  } else if (offScreen) {
    // Same when off screen
    fadeAlpha = Max(fadeAlpha - 15.0f * CTimer::GetTimeStep(), 0.0f);
  } else {
    // Visible
    if (alpha > fadeAlpha) {
      // fade in
      fadeAlpha = Min(fadeAlpha + 15.0f * CTimer::GetTimeStep(), alpha);
      if (CCoronas::bChangeBrightnessImmediately)
        fadeAlpha = alpha;
    } else if (alpha < fadeAlpha) {
      // too visible, decrease alpha but not below alpha
      fadeAlpha = Max(fadeAlpha - 15.0f * CTimer::GetTimeStep(), alpha);
    }

    // darken scene when the sun is visible
    if (id == CCoronas::SUN_CORONA)
      CCoronas::LightsMult =
          Max(CCoronas::LightsMult - CTimer::GetTimeStep() * 0.06f, 0.6f);
  }

  // remove if invisible
  if (fadeAlpha == 0 && !firstUpdate)
    id = 0;
  firstUpdate = false;
  registeredThisFrame = false;
}

void CEntity::ProcessLightsForEntity(void) {
  int i, n;
  C2dEffect *effect;
  CVector pos;
  bool lightOn, lightFlickering;
  uint32 flashTimer1, flashTimer2, flashTimer3;

  if (bRenderDamaged || !bIsVisible || GetUp().z < 0.96f)
    return;

  flashTimer1 = 0;
  flashTimer2 = 0;
  flashTimer3 = 0;

  n = CModelInfo::GetModelInfo(GetModelIndex())->GetNum2dEffects();
  for (i = 0; i < n;
       i++, flashTimer1 += 0x80, flashTimer2 += 0x100, flashTimer3 += 0x200) {
    effect = CModelInfo::GetModelInfo(GetModelIndex())->Get2dEffect(i);

    switch (effect->type) {
    case EFFECT_LIGHT:
      pos = GetMatrix() * effect->pos;

      lightOn = false;
      lightFlickering = false;
      switch (effect->light.lightType) {
      case LIGHT_ON:
        lightOn = true;
        break;
      case LIGHT_ON_NIGHT:
        if (CClock::GetHours() > 18 || CClock::GetHours() < 7)
          lightOn = true;
        break;
      case LIGHT_FLICKER:
        if ((CTimer::GetTimeInMilliseconds() ^ m_randomSeed) & 0x60)
          lightOn = true;
        else
          lightFlickering = true;
        if ((CTimer::GetTimeInMilliseconds() >> 11 ^ m_randomSeed) & 3)
          lightOn = true;
        break;
      case LIGHT_FLICKER_NIGHT:
        if (CClock::GetHours() > 18 || CClock::GetHours() < 7 ||
            CWeather::WetRoads > 0.5f) {
          if ((CTimer::GetTimeInMilliseconds() ^ m_randomSeed) & 0x60)
            lightOn = true;
          else
            lightFlickering = true;
          if ((CTimer::GetTimeInMilliseconds() >> 11 ^ m_randomSeed) & 3)
            lightOn = true;
        }
        break;
      case LIGHT_FLASH1:
        if ((CTimer::GetTimeInMilliseconds() + flashTimer1) & 0x200)
          lightOn = true;
        break;
      case LIGHT_FLASH1_NIGHT:
        if (CClock::GetHours() > 18 || CClock::GetHours() < 7)
          if ((CTimer::GetTimeInMilliseconds() + flashTimer1) & 0x200)
            lightOn = true;
        break;
      case LIGHT_FLASH2:
        if ((CTimer::GetTimeInMilliseconds() + flashTimer2) & 0x400)
          lightOn = true;
        break;
      case LIGHT_FLASH2_NIGHT:
        if (CClock::GetHours() > 18 || CClock::GetHours() < 7)
          if ((CTimer::GetTimeInMilliseconds() + flashTimer2) & 0x400)
            lightOn = true;
        break;
      case LIGHT_FLASH3:
        if ((CTimer::GetTimeInMilliseconds() + flashTimer3) & 0x800)
          lightOn = true;
        break;
      case LIGHT_FLASH3_NIGHT:
        if (CClock::GetHours() > 18 || CClock::GetHours() < 7)
          if ((CTimer::GetTimeInMilliseconds() + flashTimer3) & 0x800)
            lightOn = true;
        break;
      case LIGHT_RANDOM_FLICKER:
        if (m_randomSeed > 16)
          lightOn = true;
        else {
          if ((CTimer::GetTimeInMilliseconds() ^ m_randomSeed * 8) & 0x60)
            lightOn = true;
          else
            lightFlickering = true;
          if ((CTimer::GetTimeInMilliseconds() >> 11 ^ m_randomSeed * 8) & 3)
            lightOn = true;
        }
        break;
      case LIGHT_RANDOM_FLICKER_NIGHT:
        if (CClock::GetHours() > 18 || CClock::GetHours() < 7) {
          if (m_randomSeed > 16)
            lightOn = true;
          else {
            if ((CTimer::GetTimeInMilliseconds() ^ m_randomSeed * 8) & 0x60)
              lightOn = true;
            else
              lightFlickering = true;
            if ((CTimer::GetTimeInMilliseconds() >> 11 ^ m_randomSeed * 8) & 3)
              lightOn = true;
          }
        }
        break;
      case LIGHT_BRIDGE_FLASH1:
        if (CBridge::ShouldLightsBeFlashing() &&
            CTimer::GetTimeInMilliseconds() & 0x200)
          lightOn = true;
        break;
      case LIGHT_BRIDGE_FLASH2:
        if (CBridge::ShouldLightsBeFlashing() &&
            (CTimer::GetTimeInMilliseconds() & 0x1FF) < 60)
          lightOn = true;
        break;
      }

      if (effect->light.flags & LIGHTFLAG_HIDE_OBJECT) {
        if (lightOn)
          bDoNotRender = false;
        else
          bDoNotRender = true;
        return;
      }

      // Coral's record, from the authored effect: this is where the light's
      // *radius* lives, and it is what lights the pavement now that the sprite
      // and the pool are gone. Registered whether or not the corona is drawn, so
      // a lamp Coral lights and a lamp that is only a sprite stay the same lamp.
      {
        float p[3] = {pos.x, pos.y, pos.z};
        float c[3] = {effect->col.r / 255.0f, effect->col.g / 255.0f,
                      effect->col.b / 255.0f};
        float range = effect->light.range;
        // The sprite brightness is the timecycle's own "how bright is a light
        // tonight" dial, and it is already a *scale* (the interpolated byte over
        // ten: 1.0 is a normal night, not 255). Dividing it by 255 made every
        // record 0.004 and the whole list lit nothing.
        float brightness = CTimeCycle::GetSpriteBrightness();
        if (brightness > 4.0f)
          brightness = 4.0f;
        if (brightness < 0.0f)
          brightness = 0.0f;
        float intensity = lightOn ? brightness : 0.0f;
        CoralLights::AddEffectLight(p, c, range, intensity);
      }

      // Corona
      if (lightOn)
        CCoronas::RegisterCorona(
            (uintptr)this + i, effect->col.r, effect->col.g, effect->col.b, 255,
            pos, effect->light.size, effect->light.dist, effect->light.corona,
            effect->light.flareType, effect->light.roadReflection,
            effect->light.flags & LIGHTFLAG_LOSCHECK, CCoronas::STREAK_OFF,
            0.0f, !!(effect->light.flags & LIGHTFLAG_LONG_DIST));
      else if (lightFlickering)
        CCoronas::RegisterCorona(
            (uintptr)this + i, 0, 0, 0, 255, pos, effect->light.size,
            effect->light.dist, effect->light.corona, effect->light.flareType,
            effect->light.roadReflection,
            effect->light.flags & LIGHTFLAG_LOSCHECK, CCoronas::STREAK_OFF,
            0.0f, !!(effect->light.flags & LIGHTFLAG_LONG_DIST));

      // Pointlight
      bool alreadyProcessedFog;
      alreadyProcessedFog = false;
      if (effect->light.range != 0.0f && lightOn) {
        if (effect->col.r == 0 && effect->col.g == 0 && effect->col.b == 0) {
          CPointLights::AddLight(CPointLights::LIGHT_POINT, pos,
                                 CVector(0.0f, 0.0f, 0.0f), effect->light.range,
                                 0.0f, 0.0f, 0.0f, CPointLights::FOG_NONE,
                                 true);
        } else {
          CPointLights::AddLight(
              CPointLights::LIGHT_POINT, pos, CVector(0.0f, 0.0f, 0.0f),
              effect->light.range,
              effect->col.r * CTimeCycle::GetSpriteBrightness() / 255.0f,
              effect->col.g * CTimeCycle::GetSpriteBrightness() / 255.0f,
              effect->col.b * CTimeCycle::GetSpriteBrightness() / 255.0f,
              (effect->light.flags & LIGHTFLAG_FOG) >> 1, true);
          alreadyProcessedFog = true;
        }
      }

      if (!alreadyProcessedFog) {
        if (effect->light.flags & LIGHTFLAG_FOG_ALWAYS) {
          CPointLights::AddLight(CPointLights::LIGHT_FOGONLY_ALWAYS, pos,
                                 CVector(0.0f, 0.0f, 0.0f), 0.0f,
                                 effect->col.r / 255.0f, effect->col.g / 255.0f,
                                 effect->col.b / 255.0f,
                                 CPointLights::FOG_ALWAYS, true);
        } else if (effect->light.flags & LIGHTFLAG_FOG_NORMAL && lightOn &&
                   effect->light.range == 0.0f) {
          CPointLights::AddLight(
              CPointLights::LIGHT_FOGONLY, pos, CVector(0.0f, 0.0f, 0.0f), 0.0f,
              effect->col.r / 255.0f, effect->col.g / 255.0f,
              effect->col.b / 255.0f, CPointLights::FOG_NORMAL, true);
        }
      }

      // Light shadow
      if (effect->light.shadowSize != 0.0f) {
        if (lightOn) {
          CShadows::StoreStaticShadow(
              (uintptr)this + i, SHADOWTYPE_ADDITIVE, effect->light.shadow,
              &pos, effect->light.shadowSize, 0.0f, 0.0f,
              -effect->light.shadowSize, 128,
              effect->col.r * CTimeCycle::GetSpriteBrightness() *
                  effect->light.shadowIntensity / 255.0f,
              effect->col.g * CTimeCycle::GetSpriteBrightness() *
                  effect->light.shadowIntensity / 255.0f,
              effect->col.b * CTimeCycle::GetSpriteBrightness() *
                  effect->light.shadowIntensity / 255.0f,
              15.0f, 1.0f, 40.0f, false, 0.0f);
        } else if (lightFlickering) {
          CShadows::StoreStaticShadow((uintptr)this + i, SHADOWTYPE_ADDITIVE,
                                      effect->light.shadow, &pos,
                                      effect->light.shadowSize, 0.0f, 0.0f,
                                      -effect->light.shadowSize, 0, 0.0f, 0.0f,
                                      0.0f, 15.0f, 1.0f, 40.0f, false, 0.0f);
        }
      }
      break;

    case EFFECT_SUNGLARE:
      if (CWeather::SunGlare >= 0.0f) {
        CVector pos = GetMatrix() * effect->pos;
        CVector glareDir = pos - GetPosition();
        glareDir.Normalise();
        CVector camDir = TheCamera.GetPosition() - pos;
        float dist = camDir.Magnitude();
        camDir *= 2.0f / dist;
        glareDir += camDir;
        glareDir.Normalise();
        float camAngle = -DotProduct(glareDir, CTimeCycle::GetSunDirection());
        if (camAngle > 0.0f) {
          float intens = Sqrt(camAngle) * CWeather::SunGlare;
          pos += camDir;
          CCoronas::RegisterCorona(
              (uintptr)this + 33 + i,
              intens * (CTimeCycle::GetSunCoreRed() + 2 * 255) / 3.0f,
              intens * (CTimeCycle::GetSunCoreGreen() + 2 * 255) / 3.0f,
              intens * (CTimeCycle::GetSunCoreBlue() + 2 * 255) / 3.0f, 255,
              pos, 0.5f * CWeather::SunGlare * Sqrt(dist), 120.0f,
              CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
              CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF,
              CCoronas::STREAK_OFF, 0.0f);
        }
      }
      break;
    }
  }
}
