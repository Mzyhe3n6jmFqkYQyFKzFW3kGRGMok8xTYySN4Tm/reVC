// The sea, shaded instead of painted.
//
// CWaterLevel decides which sectors are water and builds their quads; this
// module only decides what colour each pixel of them is. The geometry it is
// handed is the engine's own Im3D batch (world space, z up, one ARGB colour and
// one alpha per vertex), so the shoreline, the sector culling, the water levels
// and the engine's own distance fade all stay exactly where they were.
//
// What the shader adds:
//
//   * two scrolling normal maps, generated here at init, added together and
//     faded out with distance so the far sea does not boil;
//   * a Fresnel mix between the water colour and the sky colour, so the sea is
//     the water colour looking down and the sky looking along it;
//   * a sun highlight on the reflected view, scaled by how far the sun is above
//     the horizon;
//   * absorption by the distance to the nearest land, so shallow water is
//     lighter than deep water;
//   * a foam band on that same shoreline, torn up by the wave maps;
//   * fog, from the range librw already uploaded for the frame.
//
// Every colour that lights the surface comes from CTimeCycle for the current
// hour and weather - the water colour from the vertex (the engine's
// GetWater*), the sky from GetSky*, the sun from GetSunCore*, the ambient lift
// from GetAmbient*. There is no constant term of its own, so at night the sea
// is as dark as the sky it reflects.
//
// The shore distance is the water mask's: the distance to the nearest land cell
// of the same 32 unit grid the water quads are built on, measured along the
// four axes and capped at 256 units. It is not a collision raycast - a seabed
// probe per vertex would run CWorld::ProcessVerticalLine thousands of times a
// frame - and it is only computed within 320 units of the camera, which is
// where foam can be seen at all.
//
// Off costs nothing: with [Coral] Water off (the default) BeginFrame answers
// false before it looks at anything, no shader is created, no texture exists
// and the engine's water path runs untouched.

#define WITHD3D
#include "common.h"

#include "Timer.h"
#include "Timecycle.h"
#include "Weather.h"
#include "WaterLevel.h"

#include "CoralWater.h"

#if defined(RW_D3D9) && defined(_WIN32)
#define CORALWATER_HAVE_BACKEND
#include <d3dcompiler.h>
#endif

// The shader sources as C strings: the files of the same name in
// src/extras/shaders, turned into strings with the makeinc script that lives
// beside them. The D3D9 pair is compiled at init rather than ahead of time,
// because the game does not link d3dcompiler and a precompiled object would
// need the DirectX SDK on the build machine.
#ifdef CORALWATER_HAVE_BACKEND
#include "shaders/obj/coralwater_VS_hlsl.inc"
#include "shaders/obj/coralwater_PS_hlsl.inc"
#endif

// From re3.cpp, the settings file.
extern bool ReadIniIfExists(const char *cat, const char *key, int32 *out);
extern bool ReadIniIfExists(const char *cat, const char *key, float *out);
extern void StoreIni(const char *cat, const char *key, int32 val);
extern void StoreIni(const char *cat, const char *key, float val);

namespace CoralWater {

bool WaterEnabled;
float WaterWaves = 1.0f;
float WaterReflection = 1.0f;
float WaterFoam = 1.0f;

static bool s_inited;  // Init has been called
static bool s_usable;  // ... and it worked
static bool s_inFrame; // between BeginFrame and EndFrame

#ifdef CORALWATER_HAVE_BACKEND

/*
 * D3D9 backend
 */

static float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// Where the per-frame pixel shader constants start, clear of librw's fog colour
// at c0 and of the two the colour filter keeps at c10 and c11.
enum {
  kConstBase = 20,
  kVSConstBase = rw::d3d::VSLOC_afterLights, // 41, after librw's light block
};

// The wave maps repeat over this many world units: the long swell first, the
// chop on top of it second.
static const float kWaveScale[2] = {1.0f / 72.0f, 1.0f / 26.0f};

// The wave slope is gone by this distance from the camera, so a sea drawn to
// 2400 units does not flicker at the horizon.
static const float kWaveFade = 260.0f;

// Foam reaches this far out from land. The water is as light as it ever gets at
// the waterline and as dark as it gets once it is this far from one, both in
// world units on the 32 unit mask cells.
static const float kFoamRadius = 70.0f;
static const float kDepthScale = 45.0f;

// The shore is only scanned this far from the camera, and this many cells out:
// the same 256 unit ceiling the mask distance saturates at.
static const float kShoreScanRadius = 320.0f;
static const int32 kShoreMaxCells = 8;
static const float kShoreDeep = (float)kShoreMaxCells * SMALL_SECTOR_SIZE;

static const float kSpecularPower = 90.0f;

// Where the two wave maps are scrolled to this frame, xy for one and zw for
// the other.
static float s_scroll[4];

struct WaterVertex {
  float x, y, z;
  uint32 color; // ARGB, the engine's own packing
  float shore;
};

// A batch never holds more than the engine's temp buffer, but nothing here
// depends on that staying true: the buffers grow when a batch needs more.
static const uint32 kMinVerts = 1024;
static const uint32 kMinIndices = 2048;

static void *s_vs;
static void *s_ps;
static void *s_decl;
static void *s_vb;
static void *s_ib;
static uint32 s_vbVerts;
static uint32 s_ibIndices;
static rw::Texture *s_waveTex[2];

// One frame of pixel shader constants, laid out as the shader declares them.
struct FrameConstants {
  float eye[4];
  float skyTop[4];
  float skyHor[4];
  float sun[4];
  float sunCol[4];
  float scroll[4];
  float wave[4];
  float surface[4];
  float foamCol[4];
  float shallow[4];
};
static FrameConstants s_frame;

// The render frame the waves were last moved on: two passes begin a frame, and
// only the first of them may scroll.
static uint32 s_frameCounter;

/*
 * Shore distance
 */

struct ShoreCell {
  int32 cx, cy;
  float dist;
  bool valid;
};

// 512 entries hold the cells inside the scan radius with room to spare; the
// table is cleared every frame, so a mask edit is picked up on the next one.
static ShoreCell s_shore[512];

static int32 CellX(float x) {
  return (int32)Floor((x + WATER_X_OFFSET - WATER_START_X) / SMALL_SECTOR_SIZE);
}

static int32 CellY(float y) {
  return (int32)Floor((y - WATER_START_Y) / SMALL_SECTOR_SIZE);
}

// Distance from a water cell to the nearest land cell, in world units. Four
// axis rays are enough: a shoreline is a wide thing, and the diagonal
// underestimate only widens the foam a little at a corner.
static float ShoreDistanceAt(int32 cx, int32 cy) {
  uint32 slot = ((uint32)(cx * 73856093) ^ (uint32)(cy * 19349663)) & 511;
  ShoreCell &cell = s_shore[slot];
  if (cell.valid && cell.cx == cx && cell.cy == cy)
    return cell.dist;

  float dist = kShoreDeep;
  for (int32 r = 1; r <= kShoreMaxCells; r++) {
    if (CWaterLevel::GetBlock(cx + r, cy) < 0 ||
        CWaterLevel::GetBlock(cx - r, cy) < 0 ||
        CWaterLevel::GetBlock(cx, cy + r) < 0 ||
        CWaterLevel::GetBlock(cx, cy - r) < 0) {
      dist = (float)(r - 1) * SMALL_SECTOR_SIZE;
      break;
    }
  }

  cell.cx = cx;
  cell.cy = cy;
  cell.dist = dist;
  cell.valid = true;
  return dist;
}

static float ShoreDistance(float x, float y, float eyeX, float eyeY) {
  float dx = x - eyeX;
  float dy = y - eyeY;
  if (dx * dx + dy * dy > kShoreScanRadius * kShoreScanRadius)
    return kShoreDeep;
  return ShoreDistanceAt(CellX(x), CellY(y));
}

/*
 * The shaders
 */

static void *CompileShader(const char *src, const char *entry,
                           const char *profile) {
  // d3dcompiler is not part of what the game links, so it is loaded once by
  // name and its absence is a fallback, not an error. 47 ships with Windows,
  // 43 with the DirectX redistributable.
  typedef HRESULT(WINAPI * CompileFn)(LPCVOID, SIZE_T, LPCSTR,
                                      const D3D_SHADER_MACRO *, ID3DInclude *,
                                      LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **,
                                      ID3DBlob **);
  static CompileFn compile;
  static bool looked;

  if (!looked) {
    looked = true;
    static const char *dlls[] = {"d3dcompiler_47.dll", "d3dcompiler_43.dll"};
    for (int i = 0; i < 2 && compile == nil; i++) {
      HMODULE module = LoadLibraryA(dlls[i]);
      if (module)
        compile = (CompileFn)GetProcAddress(module, "D3DCompile");
    }
    if (compile == nil)
      LOGW(LOGCAT_RENDERER,
           "water: no d3dcompiler; the Coral water shader cannot be built\n");
  }
  if (compile == nil)
    return nil;

  ID3DBlob *code = nil;
  ID3DBlob *errors = nil;
  HRESULT hr = compile(src, strlen(src), "coralwater", nil, nil, entry,
                       profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code,
                       &errors);
  if (FAILED(hr) || code == nil) {
    LOGW(LOGCAT_RENDERER, "water: %s did not compile: %s\n", profile,
         errors ? (const char *)errors->GetBufferPointer() : "no message");
    if (errors)
      errors->Release();
    if (code)
      code->Release();
    return nil;
  }

  void *shader;
  if (profile[0] == 'v')
    shader = rw::d3d::createVertexShader(code->GetBufferPointer());
  else
    shader = rw::d3d::createPixelShader(code->GetBufferPointer());
  code->Release();
  return shader;
}

/*
 * The wave maps
 */

static uint32 NoiseHash(uint32 x, uint32 y, uint32 seed) {
  uint32 h = x * 374761393u + y * 668265263u + seed * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}

// Value noise on an L by L lattice that wraps at L, so the finished map tiles
// and the UV scroll has no seam.
static float LatticeValue(int32 x, int32 y, int32 L, uint32 seed) {
  int32 wx = ((x % L) + L) % L;
  int32 wy = ((y % L) + L) % L;
  return (float)(NoiseHash((uint32)wx, (uint32)wy, seed) >> 8) / 16777215.0f;
}

static float WaveHeight(float u, float v, int32 L, uint32 seed) {
  float fx = u * L;
  float fy = v * L;
  int32 x0 = (int32)Floor(fx);
  int32 y0 = (int32)Floor(fy);
  float tx = fx - x0;
  float ty = fy - y0;
  tx = tx * tx * (3.0f - 2.0f * tx);
  ty = ty * ty * (3.0f - 2.0f * ty);

  float a = LatticeValue(x0, y0, L, seed);
  float b = LatticeValue(x0 + 1, y0, L, seed);
  float c = LatticeValue(x0, y0 + 1, L, seed);
  float d = LatticeValue(x0 + 1, y0 + 1, L, seed);
  float top = a + (b - a) * tx;
  float bottom = c + (d - c) * tx;
  return top + (bottom - top) * ty;
}

// One wave map as a tangent-space normal map: xy the slope, z the up-ness, all
// three stored the usual 0..1 way. A normal map and not a height field because
// the pixel stage has no derivatives to take in shader model 2.
static rw::Texture *MakeWaveTexture(uint32 seed) {
  const int32 size = 64;
  float height[64][64];

  for (int32 y = 0; y < size; y++) {
    for (int32 x = 0; x < size; x++) {
      float u = (float)x / size;
      float v = (float)y / size;
      height[y][x] = 0.65f * WaveHeight(u, v, 4, seed) +
                     0.35f * WaveHeight(u, v, 8, seed + 7);
    }
  }

  RwRaster *raster =
      RwRasterCreate(size, size, 0, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
  if (raster == nil)
    return nil;

  RwUInt32 *pixels = (RwUInt32 *)RwRasterLock(raster, 0, rwRASTERLOCKWRITE);
  if (pixels == nil) {
    RwRasterDestroy(raster);
    return nil;
  }

  // A slope steep enough that the stored normals are visibly tilted, but not so
  // steep that the sun highlight breaks up into a checkerboard.
  const float slope = 9.0f;
  for (int32 y = 0; y < size; y++) {
    for (int32 x = 0; x < size; x++) {
      float left = height[y][(x + size - 1) % size];
      float right = height[y][(x + 1) % size];
      float up = height[(y + size - 1) % size][x];
      float down = height[(y + 1) % size][x];

      float nx = -(right - left) * 0.5f * slope;
      float ny = -(down - up) * 0.5f * slope;
      float nz = 1.0f;
      float len = Sqrt(nx * nx + ny * ny + nz * nz);

      uint32 r = (uint32)((nx / len * 0.5f + 0.5f) * 255.0f);
      uint32 g = (uint32)((ny / len * 0.5f + 0.5f) * 255.0f);
      uint32 b = (uint32)((nz / len * 0.5f + 0.5f) * 255.0f);
#ifdef RW_D3D9
      pixels[y * size + x] = b | (g << 8) | (r << 16) | (255u << 24);
#else
      pixels[y * size + x] = r | (g << 8) | (b << 16) | (255u << 24);
#endif
    }
  }
  RwRasterUnlock(raster);

  rw::Texture *texture = rw::Texture::create(raster);
  if (texture == nil) {
    RwRasterDestroy(raster);
    return nil;
  }
  // The texture owns the raster from here: destroying it destroys both.
  texture->setFilter(rw::Texture::LINEAR);
  texture->setAddressU(rw::Texture::WRAP);
  texture->setAddressV(rw::Texture::WRAP);
  return texture;
}

/*
 * Buffers
 */

static void DestroyBuffers() {
  if (s_vb) {
    rw::d3d::destroyVertexBuffer(s_vb);
    s_vb = nil;
    s_vbVerts = 0;
  }
  if (s_ib) {
    rw::d3d::destroyIndexBuffer(s_ib);
    s_ib = nil;
    s_ibIndices = 0;
  }
}

// Managed buffers, not dynamic ones: a lost device takes a default-pool buffer
// with it, while D3D re-uploads a managed one by itself.
static bool Reserve(uint32 numVerts, uint32 numIndices) {
  if (s_vb && numVerts <= s_vbVerts && s_ib && numIndices <= s_ibIndices)
    return true;

  uint32 verts = numVerts > kMinVerts ? numVerts : kMinVerts;
  uint32 indices = numIndices > kMinIndices ? numIndices : kMinIndices;

  DestroyBuffers();
  s_vb = rw::d3d::createVertexBuffer(verts * sizeof(WaterVertex), 0, false);
  s_ib = rw::d3d::createIndexBuffer(indices * sizeof(RwImVertexIndex), false);
  if (s_vb == nil || s_ib == nil) {
    DestroyBuffers();
    return false;
  }
  s_vbVerts = verts;
  s_ibIndices = indices;
  return true;
}

static bool CreateDecl() {
  D3DVERTEXELEMENT9 elements[] = {
      {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION,
       0},
      {0, 12, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR,
       0},
      {0, 16, D3DDECLTYPE_FLOAT1, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD,
       0},
      D3DDECL_END()};
  s_decl =
      rw::d3d9::createVertexDeclaration((rw::d3d9::VertexElement *)elements);
  return s_decl != nil;
}

static void DestroyAll() {
  for (int i = 0; i < 2; i++) {
    if (s_waveTex[i]) {
      s_waveTex[i]->destroy();
      s_waveTex[i] = nil;
    }
  }
  if (s_vs) {
    rw::d3d::destroyVertexShader(s_vs);
    s_vs = nil;
  }
  if (s_ps) {
    rw::d3d::destroyPixelShader(s_ps);
    s_ps = nil;
  }
  if (s_decl) {
    rw::d3d9::destroyVertexDeclaration(s_decl);
    s_decl = nil;
  }
  DestroyBuffers();
  s_usable = false;
  s_inFrame = false;
}

bool Init() {
  if (s_inited)
    return s_usable;
  s_inited = true;
  s_usable = false;

  s_vs = CompileShader(coralwater_VS_hlsl_src, "main", "vs_2_0");
  s_ps = CompileShader(coralwater_PS_hlsl_src, "main", "ps_2_0");
  s_waveTex[0] = MakeWaveTexture(1);
  s_waveTex[1] = MakeWaveTexture(2);

  if (s_vs && s_ps && s_waveTex[0] && s_waveTex[1] && CreateDecl()) {
    s_usable = true;
    LOGI(LOGCAT_RENDERER, "water: the Coral water shader is ready\n");
    return true;
  }

  LOGE(LOGCAT_RENDERER,
       "water: the Coral water shader could not be created; the engine draws "
       "the sea\n");
  DestroyAll();
  return false;
}

void Shutdown() {
  DestroyAll();
  s_inited = false;
}

bool BeginFrame() {
  s_inFrame = false;
  if (!Enabled() || !Init())
    return false;

  // The camera RenderWare is drawing for, not TheCamera: the water pass can be
  // run for a reflection camera, and the Fresnel term has to agree with the
  // matrices uploadMatrices() is about to upload.
  CVector eye = rw::engine->currentCamera->getFrame()->getLTM()->pos;
  CVector sunDir = CTimeCycle::GetSunDirection();
  float sunUp = Clamp01(sunDir.z * 4.0f);

  // Two passes call this in one frame - the far sea and the near water - and
  // only the first one of a frame moves the waves along, so the sea does not
  // scroll at twice the speed of the frame it is in.
  uint32 frame = CTimer::GetRenderFrameCounter();
  if (frame != s_frameCounter) {
    s_frameCounter = frame;

    // The two maps drift at different speeds and angles, which is what makes
    // the pair read as water and not as one texture sliding along.
    float frameScale = CTimer::GetFrameDelta() * 30.0f;
    float wind = 0.5f + CWeather::WindClipped;
    s_scroll[0] += 0.0030f * wind * frameScale;
    s_scroll[1] += 0.0026f * wind * frameScale;
    s_scroll[2] -= 0.0041f * wind * frameScale;
    s_scroll[3] += 0.0060f * wind * frameScale;
    for (int i = 0; i < 4; i++) {
      if (s_scroll[i] > 1.0f)
        s_scroll[i] -= 1.0f;
      else if (s_scroll[i] < 0.0f)
        s_scroll[i] += 1.0f;
    }

    memset(s_shore, 0, sizeof(s_shore));
  }

  // Everything that lights the water is the frame's own light.
  float ambient = (CTimeCycle::GetAmbientRed() + CTimeCycle::GetAmbientGreen() +
                   CTimeCycle::GetAmbientBlue()) /
                  (3.0f * 255.0f);
  float sunR = CTimeCycle::GetSunCoreRed() / 255.0f;
  float sunG = CTimeCycle::GetSunCoreGreen() / 255.0f;
  float sunB = CTimeCycle::GetSunCoreBlue() / 255.0f;

  s_frame.eye[0] = eye.x;
  s_frame.eye[1] = eye.y;
  s_frame.eye[2] = eye.z;
  s_frame.eye[3] = 0.0f;

  s_frame.skyTop[0] = CTimeCycle::GetSkyTopRed() / 255.0f;
  s_frame.skyTop[1] = CTimeCycle::GetSkyTopGreen() / 255.0f;
  s_frame.skyTop[2] = CTimeCycle::GetSkyTopBlue() / 255.0f;
  s_frame.skyTop[3] = 0.0f;

  s_frame.skyHor[0] = CTimeCycle::GetSkyBottomRed() / 255.0f;
  s_frame.skyHor[1] = CTimeCycle::GetSkyBottomGreen() / 255.0f;
  s_frame.skyHor[2] = CTimeCycle::GetSkyBottomBlue() / 255.0f;
  s_frame.skyHor[3] = 0.0f;

  s_frame.sun[0] = sunDir.x;
  s_frame.sun[1] = sunDir.y;
  s_frame.sun[2] = sunDir.z;
  s_frame.sun[3] = sunUp;

  s_frame.sunCol[0] = sunR;
  s_frame.sunCol[1] = sunG;
  s_frame.sunCol[2] = sunB;
  s_frame.sunCol[3] = 1.0f;

  s_frame.scroll[0] = s_scroll[0];
  s_frame.scroll[1] = s_scroll[1];
  s_frame.scroll[2] = s_scroll[2];
  s_frame.scroll[3] = s_scroll[3];

  s_frame.wave[0] = 0.30f * WaterWaves;
  s_frame.wave[1] = WaterFoam;
  s_frame.wave[2] = kSpecularPower;
  s_frame.wave[3] = kDepthScale;

  s_frame.surface[0] = kFoamRadius;
  s_frame.surface[1] = WaterReflection;
  s_frame.surface[2] = kWaveFade;
  s_frame.surface[3] = 0.0f;

  // Foam and the light off a shallow bottom are lit by the frame, not by a
  // constant: at midnight both are as dark as everything else is.
  float lit = ambient * 1.10f + sunUp * 0.55f;
  s_frame.foamCol[0] = 0.86f * lit;
  s_frame.foamCol[1] = 0.90f * lit;
  s_frame.foamCol[2] = 0.88f * lit;
  s_frame.foamCol[3] = 0.0f;

  float sand = ambient * 1.00f + sunUp * 0.45f;
  s_frame.shallow[0] = 0.16f * sand;
  s_frame.shallow[1] = 0.19f * sand;
  s_frame.shallow[2] = 0.15f * sand;
  s_frame.shallow[3] = 0.0f;

  s_inFrame = true;
  return true;
}

void EndFrame() {
  if (!s_inFrame)
    return;
  s_inFrame = false;
  // Stage 1 holds the second wave map and nothing else in the frame reads it;
  // stage 0 is set by the engine before its own water draws.
  if (s_waveTex[1])
    rw::d3d::setTexture(1, nil);
}

bool DrawSurface(const RwIm3DVertex *vertices, int32 numVertices,
                 const RwImVertexIndex *indices, int32 numIndices) {
  if (!s_inFrame || numVertices <= 0 || numIndices <= 0)
    return false;
  if (!Reserve((uint32)numVertices, (uint32)numIndices))
    return false;

  WaterVertex *out = (WaterVertex *)rw::d3d::lockVertices(
      s_vb, 0, numVertices * sizeof(WaterVertex), 0);
  if (out == nil)
    return false;

  const float eyeX = s_frame.eye[0];
  const float eyeY = s_frame.eye[1];
  for (int32 i = 0; i < numVertices; i++) {
    const RwIm3DVertex &in = vertices[i];
    out[i].x = in.position.x;
    out[i].y = in.position.y;
    out[i].z = in.position.z;
    out[i].color = in.color;
    out[i].shore = ShoreDistance(in.position.x, in.position.y, eyeX, eyeY);
  }
  rw::d3d::unlockVertices(s_vb);

  RwImVertexIndex *outIndices = (RwImVertexIndex *)rw::d3d::lockIndices(
      s_ib, 0, numIndices * sizeof(RwImVertexIndex), 0);
  if (outIndices == nil)
    return false;
  memcpy(outIndices, indices, numIndices * sizeof(RwImVertexIndex));
  rw::d3d::unlockIndices(s_ib);

  rw::d3d::uploadMatrices();
  rw::d3d::setStreamSource(0, s_vb, 0, sizeof(WaterVertex));
  rw::d3d::setIndices(s_ib);
  rw::d3d::setVertexDeclaration(s_decl);
  rw::d3d::setVertexShader(s_vs);
  rw::d3d::setPixelShader(s_ps);

  const float uvScale[4] = {kWaveScale[0], kWaveScale[1], 0.0f, 0.0f};
  rw::d3d::d3ddevice->SetVertexShaderConstantF(kVSConstBase, uvScale, 1);
  rw::d3d::d3ddevice->SetPixelShaderConstantF(
      kConstBase, (const float *)&s_frame,
      sizeof(s_frame) / (4 * sizeof(float)));

  rw::d3d::setTexture(0, s_waveTex[0]);
  rw::d3d::setTexture(1, s_waveTex[1]);
  rw::d3d::flushCache();

  rw::d3d::d3ddevice->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0,
                                           numVertices, 0, numIndices / 3);
  return true;
}

#else // CORALWATER_HAVE_BACKEND

/*
 * Every other backend: the engine keeps its water
 */

bool Init() {
  if (s_inited)
    return s_usable;
  s_inited = true;
  s_usable = false;
  // Once per run, not once per level load: this is a note about the backend,
  // not about the water.
  static bool announced;
  if (!announced) {
    announced = true;
    LOGW(LOGCAT_RENDERER,
         "water: the Coral water shader needs the D3D9 target; the engine "
         "draws the sea\n");
  }
  return false;
}

void Shutdown() {
  s_usable = false;
  s_inited = false;
}

bool BeginFrame() {
  s_inFrame = false;
  return false;
}

void EndFrame() { s_inFrame = false; }

bool DrawSurface(const RwIm3DVertex *, int32, const RwImVertexIndex *, int32) {
  return false;
}

#endif // CORALWATER_HAVE_BACKEND

void SetEnabled(bool on) {
  if (WaterEnabled == on)
    return;
  WaterEnabled = on;
  LOGI(LOGCAT_RENDERER, "water: the Coral water shader is %s\n",
       on ? "on" : "off");
  if (!on)
    EndFrame();
}

bool Enabled() { return WaterEnabled; }

/*
 * Settings
 */

void LoadSettings() {
  int32 water = 0;
  if (ReadIniIfExists("Coral", "Water", &water))
    WaterEnabled = water != 0;
  ReadIniIfExists("Coral", "WaterWaves", &WaterWaves);
  ReadIniIfExists("Coral", "WaterReflection", &WaterReflection);
  ReadIniIfExists("Coral", "WaterFoam", &WaterFoam);
}

void SaveSettings() {
  StoreIni("Coral", "Water", (int32)WaterEnabled);
  StoreIni("Coral", "WaterWaves", WaterWaves);
  StoreIni("Coral", "WaterReflection", WaterReflection);
  StoreIni("Coral", "WaterFoam", WaterFoam);
}

} // namespace CoralWater
