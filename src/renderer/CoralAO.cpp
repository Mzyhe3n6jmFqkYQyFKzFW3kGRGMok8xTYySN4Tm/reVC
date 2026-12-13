// Coral's ambient occlusion and contact darkening. See CoralAO.h for the pass
// order and the call sites.
//
// The D3D9 backend is the one this is written for. The GL3 build compiles the
// settings and the switches, Init logs one line and every pass is a no-op, so
// a GL3 frame is exactly the frame it was before this file existed.

#define WITHD3D
#include "common.h"
#include "crossplatform.h"
#include "FileMgr.h"

#include <chrono>

#include "CoralAO.h"

#include "toml.hpp"

#include "debugmenu.h"
#include "Entity.h"
#include "coral.h"
#include "main.h"
#include "Renderer.h"
#include "Timer.h"
#include "World.h"

#ifdef EXTENDED_PIPELINES

#ifdef LIBRW

// One value straight from the file, for the settings a system reads before the
// menu has loaded its table. The plain ReadSettingFromFile the engine offers
// only answers integers, and AOStrength and AORadius are written by the save
// as TOML floats, so the file is read here with the same parser the engine
// uses and a number of either kind is accepted.

// The in-memory settings table, for the values a save writes back.
void StoreIni(const char *cat, const char *key, int8 val);
void StoreIni(const char *cat, const char *key, int32 val);
void StoreIni(const char *cat, const char *key, float val);

namespace CoralAO {

int8_t AO;
float AOStrength = 0.55f;
float AORadius = 1.5f;
float AODistance = 55.0f;
float AOSkyRadius = 6.0f;
float AOSkyStrength = 0.6f;
int32_t AOSamples = 12;
int8_t AODebug;

// The kernel is fixed at the shader's own maximum; the setting decides how many
// of its first entries a frame uses, so changing it costs no rebuild.
static const int32 MAX_SAMPLES = 32;

static bool ms_settingsRead;
static bool ms_logCost = true; // one line per second, at debug level
static Constants ms_constants;

// A deterministic generator: the kernel is part of the look, so it must not
// change between two runs of the same build.
static uint32 ms_seed = 0x9e3779b9;
static float NextRandom(void) {
  ms_seed = ms_seed * 1664525u + 1013904223u;
  return (float)((ms_seed >> 8) & 0xFFFFFF) / 16777215.0f;
}

// A cosine-free hemisphere in tangent space, biased towards the centre the way
// every SSAO kernel is: a surface is occluded much more often by what is close
// to it than by what is at the edge of the radius.
static void BuildKernel(void) {
  ms_seed = 0x9e3779b9;
  for (int32 i = 0; i < MAX_SAMPLES; i++) {
    float x = NextRandom() * 2.0f - 1.0f;
    float y = NextRandom() * 2.0f - 1.0f;
    float z = NextRandom();
    float len = Sqrt(x * x + y * y + z * z);
    if (len < 1e-3f) {
      x = 0.0f;
      y = 0.0f;
      z = 1.0f;
      len = 1.0f;
    }
    float spread = 0.2f + 0.8f * ((float)i / (float)MAX_SAMPLES);
    float length = 0.4f + 0.6f * NextRandom();
    ms_constants.kernel[i][0] = x / len * spread * length;
    ms_constants.kernel[i][1] = y / len * spread * length;
    ms_constants.kernel[i][2] = z / len * spread * length;
    ms_constants.kernel[i][3] = 0.0f;
  }
}

static float ReadNumber(const char *key, float fallback) {
  char corrected[FILEMGR_PATH_SIZE];
  try {
    toml::table settings =
        toml::parse_file(CPReadPath("revc.toml", corrected, sizeof(corrected)));
    toml::node *section = settings.get("Coral");
    if (section == nil || !section->is_table())
      return fallback;
    toml::node *node = section->as_table()->get(key);
    if (node == nil)
      return fallback;
    if (auto number = node->value<double>())
      return (float)*number;
    if (auto number = node->value<int64_t>())
      return (float)*number;
    if (auto text = node->value<std::string>())
      return (float)atof(text->c_str());
    return fallback;
  } catch (const toml::parse_error &) {
    return fallback;
  }
}

void LoadSettings(void) {
  if (ms_settingsRead)
    return;
  ms_settingsRead = true;

  AO = ReadNumber("AO", 0.0f) != 0.0f ? 1 : 0;
  AOStrength = Clamp(ReadNumber("AOStrength", 0.55f), 0.0f, 1.0f);
  AORadius = Clamp(ReadNumber("AORadius", 1.5f), 0.25f, 6.0f);
  AODistance = Clamp(ReadNumber("AODistance", 55.0f), 10.0f, 200.0f);
  AOSkyRadius = Clamp(ReadNumber("AOSkyRadius", 6.0f), 1.0f, 40.0f);
  AOSkyStrength = Clamp(ReadNumber("AOSkyStrength", 0.6f), 0.0f, 1.0f);
  int32 samples = (int32)ReadNumber("AOSamples", 12.0f);
  AOSamples = Clamp(samples, 4, MAX_SAMPLES);
  AODebug = ReadNumber("AODebug", 0.0f) != 0.0f ? 1 : 0;

  BuildKernel();

  LOGD(LOGCAT_RENDERER,
       "coral ao: settings ao %d strength %.2f radius %.2f distance %.1f "
       "sky radius %.1f strength %.2f samples %d debug %d\n",
       AO ? 1 : 0, AOStrength, AORadius, AODistance, AOSkyRadius,
       AOSkyStrength, (int)AOSamples, AODebug ? 1 : 0);
}

void SaveSettings(void) {
  StoreIni("Coral", "AO", (int32)AO);
  StoreIni("Coral", "AOStrength", AOStrength);
  StoreIni("Coral", "AORadius", AORadius);
  StoreIni("Coral", "AODistance", AODistance);
  StoreIni("Coral", "AOSkyRadius", AOSkyRadius);
  StoreIni("Coral", "AOSkyStrength", AOSkyStrength);
  StoreIni("Coral", "AOSamples", (int32)AOSamples);
  StoreIni("Coral", "AODebug", (int32)AODebug);
}

} // namespace CoralAO

#ifdef RW_D3D9

extern RwTexture *gpWhiteTexture; // from vehicle model info

namespace CoralAO {

// The half resolution targets. s_depth is the prepass's colour buffer: it is a
// camera texture because the AO pass samples it, and the camera that rendered
// it holds the matching z buffer.
//
// Two buffers come out of the same depth. s_ao is the contact term - a hemisphere
// a metre or two wide, drawn onto the frame by the composite. s_sky is sky
// visibility - the same hemisphere opened up to the whole street, which is what
// a wall under an awning loses and a wall in the open keeps. The lighting reads
// s_sky and multiplies the ambient term by it; the composite reads s_ao and
// multiplies the whole frame by it.
static RwCamera *s_camera;
static RwRaster *s_depth;
static rw::Raster *s_ao;
static rw::Raster *s_blur;
static rw::Raster *s_sky;
static rw::Raster *s_skyBlur;
static RwTexture *s_noise;

static rw::ObjPipeline *s_pipe;

static void *s_depthVS;
static void *s_depthUVVS;
static void *s_depthPS;
static void *s_depthClipPS;
static void *s_aoPS;
static void *s_blurPS;
static void *s_compositePS;

static int32 s_width, s_height;   // the frame the targets were built for
static int32 s_halfWidth, s_halfHeight;
static bool s_failed;
static bool s_failedLogged;
static bool s_diagnose;  // log the prepass stage by stage, from the bridge

// One frame's worth of state.
static bool s_open;      // the scene camera is down and the AO camera is up
static bool s_rendered;  // this frame's AO buffer exists
static RwCamera *s_sceneCamera;
static float s_range;    // metres the prepass packs into 16 bits
static int32 s_atomics;
static int32 s_entities;

// What the last frame cost, in microseconds. Only the CPU side is measurable
// here: the draws are queued and the GPU's own time is not read back.
static int32 s_prepassMicros;
static int32 s_resolveMicros;
static uint32 s_lastLog;

static RwIm2DVertex s_quad[4];
static RwImVertexIndex s_quadIndices[6] = {0, 1, 2, 0, 2, 3};

//
// Resources
//

// A render target read back to system memory and summarised. A picture of one of
// these buffers cannot tell 0.999 from 1.0, and "no occlusion anywhere" and "an
// empty buffer" are exactly that difference - which is why this exists instead of
// a debug view that looks plausible either way.
static void LogBuffer(const char *name, rw::Raster *raster) {
  if (raster == nil) {
    LOGD(LOGCAT_RENDERER, "coral ao buffer %s: nil\n", name);
    return;
  }
  void *surface = rw::d3d::rasterGetSurface(raster);
  if (surface == nil) {
    LOGD(LOGCAT_RENDERER, "coral ao buffer %s: no surface\n", name);
    return;
  }
  IDirect3DSurface9 *src = (IDirect3DSurface9 *)surface;
  D3DSURFACE_DESC desc;
  src->GetDesc(&desc);
  IDirect3DSurface9 *sys = nil;
  HRESULT hr = rw::d3d::d3ddevice->CreateOffscreenPlainSurface(
      desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &sys, nil);
  if (FAILED(hr) || sys == nil) {
    LOGD(LOGCAT_RENDERER, "coral ao buffer %s: no system surface\n", name);
    src->Release();
    return;
  }
  hr = rw::d3d::d3ddevice->GetRenderTargetData(src, sys);
  src->Release();
  if (FAILED(hr)) {
    LOGD(LOGCAT_RENDERER, "coral ao buffer %s: read back failed\n", name);
    sys->Release();
    return;
  }

  D3DLOCKED_RECT locked;
  if (FAILED(sys->LockRect(&locked, nil, D3DLOCK_READONLY))) {
    LOGD(LOGCAT_RENDERER, "coral ao buffer %s: lock failed\n", name);
    sys->Release();
    return;
  }
  int32 lo[3] = {255, 255, 255};
  int32 hi[3] = {0, 0, 0};
  double sum[3] = {0.0, 0.0, 0.0};
  // Samples that the depth prepass wrote (it always writes blue 0 and the clear
  // is white), and of those, the ones at the far end - which is what "the buffer
  // is empty" looks like once the clear has covered it.
  int32 written = 0;
  int32 atFar = 0;
  // Every eighth pixel of every eighth row: the statistic the eye wants is
  // whether there is anything in the buffer, not a survey of every texel. The
  // bytes of A8R8G8B8 are B, G, R, A in memory, and the three numbers logged are
  // red, green, blue.
  int32 n = 0;
  for (uint32 y = 0; y < desc.Height; y += 8) {
    const uint8 *row = (const uint8 *)locked.pBits + y * locked.Pitch;
    for (uint32 x = 0; x < desc.Width; x += 8) {
      const uint8 *p = row + x * 4;
      for (int32 c = 0; c < 3; c++) {
        int32 v = p[2 - c];
        if (v < lo[c])
          lo[c] = v;
        if (v > hi[c])
          hi[c] = v;
        sum[c] += v;
      }
      if (p[0] < 128) { // blue: only EncodeDepth writes a zero here
        written++;
        if (p[2] == 255 && p[1] == 255)
          atFar++;
      }
      n++;
    }
  }
  sys->UnlockRect();
  sys->Release();
  if (n == 0) {
    LOGD(LOGCAT_RENDERER, "coral ao buffer %s: empty\n", name);
    return;
  }
  LOGD(LOGCAT_RENDERER,
       "coral ao buffer %s: %ux%u fmt %d, min %d %d %d mean %.1f %.1f %.1f "
       "max %d %d %d, prepass wrote %d%% of which %d%% at the far end\n",
       name, desc.Width, desc.Height, (int)desc.Format, lo[0], lo[1], lo[2],
       sum[0] / n, sum[1] / n, sum[2] / n, hi[0], hi[1], hi[2],
       written * 100 / n, written ? atFar * 100 / written : 0);
}

static void DestroyResources(void) {
  if (s_camera != nil) {
    RwRaster *z = RwCameraGetZRaster(s_camera);
    RwRaster *colour = RwCameraGetRaster(s_camera);
    RwFrame *frame = RwCameraGetFrame(s_camera);
    if (z != nil)
      RwCameraSetZRaster(s_camera, nil);
    if (colour != nil)
      RwCameraSetRaster(s_camera, nil);
    if (frame != nil) {
      RwCameraSetFrame(s_camera, nil);
      RwFrameDestroy(frame);
    }
    if (colour != nil)
      RwRasterDestroy(colour);
    if (z != nil)
      RwRasterDestroy(z);
    RwCameraDestroy(s_camera);
    s_camera = nil;
    s_depth = nil;
  }
  if (s_ao != nil) {
    RwRasterDestroy(s_ao);
    s_ao = nil;
  }
  if (s_blur != nil) {
    RwRasterDestroy(s_blur);
    s_blur = nil;
  }
  if (s_sky != nil) {
    RwRasterDestroy(s_sky);
    s_sky = nil;
  }
  if (s_skyBlur != nil) {
    RwRasterDestroy(s_skyBlur);
    s_skyBlur = nil;
  }
  s_rendered = false;
}

static void *CreateShader(const unsigned char *code, const char *what) {
  void *shader = rw::d3d::createPixelShader((void *)code);
  if (shader == nil)
    LOGW(LOGCAT_RENDERER, "coral ao: the device refused the %s shader\n", what);
  return shader;
}

static bool EnsureShaders(void) {
  if (s_aoPS != nil)
    return true;

  // The arrays are the ones make_incs.py writes, in obj/ beside the sources like
  // every other shader in the tree. For a while this module included a second
  // copy next to the sources, which nothing regenerated: the pass then ran a week
  // old bytecode - a depth scale read from librw's material colour - while the
  // source and the .inc in obj/ both said otherwise. One copy, one generator.
#include "shaders/obj/coralao_AO_PS.inc"
#include "shaders/obj/coralao_Blur_PS.inc"
#include "shaders/obj/coralao_Composite_PS.inc"
#include "shaders/obj/coralao_Depth_PS.inc"
#include "shaders/obj/coralao_DepthClip_PS.inc"

  s_aoPS = CreateShader(coralao_AO_PS_cso, "AO");
  s_blurPS = CreateShader(coralao_Blur_PS_cso, "blur");
  s_compositePS = CreateShader(coralao_Composite_PS_cso, "composite");
  s_depthPS = CreateShader(coralao_Depth_PS_cso, "depth");
  s_depthClipPS = CreateShader(coralao_DepthClip_PS_cso, "depth clip");

#include "shaders/obj/coralao_Depth_VS.inc"
#include "shaders/obj/coralao_DepthUV_VS.inc"
  s_depthVS = rw::d3d::createVertexShader(coralao_Depth_VS_cso);
  s_depthUVVS = rw::d3d::createVertexShader(coralao_DepthUV_VS_cso);

  if (s_aoPS == nil || s_blurPS == nil || s_compositePS == nil ||
      s_depthPS == nil || s_depthClipPS == nil || s_depthVS == nil ||
      s_depthUVVS == nil)
    return false;

  // The hemisphere is sampled from a four by four tile that repeats over the
  // frame: point sampling and wrap addressing are part of what the noise is.
  rw::d3d::d3ddevice->SetSamplerState(
      1, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MAXANISOTROPY, 1);

  // s4 is where the lit passes read the sky term from. Half resolution and
  // already blurred, so it wants a linear filter and a clamp; nothing else in
  // the frame puts a texture on that stage.
  rw::d3d::d3ddevice->SetSamplerState(4, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
  rw::d3d::d3ddevice->SetSamplerState(4, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
  rw::d3d::d3ddevice->SetSamplerState(4, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  rw::d3d::d3ddevice->SetSamplerState(4, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
  rw::d3d::d3ddevice->SetSamplerState(4, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
  return true;
}

// The render callback of the prepass pipeline: one draw per mesh, no material,
// no lighting, no texture stage beyond the alpha test.
static void DepthRenderCB(rw::Atomic *atomic,
                          rw::d3d9::InstanceDataHeader *header) {
  using namespace rw;
  using namespace rw::d3d;
  using namespace rw::d3d9;

  if (atomic == nil || header == nil || header->numMeshes == 0)
    return;

  setStreamSource(0, header->vertexStream[0].vertexBuffer, 0,
                  header->vertexStream[0].stride);
  setIndices(header->indexBuffer);
  setVertexDeclaration(header->vertexDeclaration);
  uploadMatrices(atomic->getFrame()->getLTM());

  bool textured = atomic->geometry != nil && atomic->geometry->numTexCoordSets > 0;
  setVertexShader(textured ? s_depthUVVS : s_depthVS);
  setPixelShader(textured ? s_depthClipPS : s_depthPS);

  InstanceData *inst = header->inst;
  for (rw::uint32 i = 0; i < header->numMeshes; i++) {
    if (textured) {
      rw::Texture *texture = inst->material ? inst->material->texture : nil;
      d3d::setTexture(0, texture ? texture : gpWhiteTexture);
    }
    drawInst_simple(header, inst);
    inst++;
  }
  d3d::setTexture(0, nil);
}

static void CreateNoise(void) {
  if (s_noise != nil)
    return;

  RwRaster *raster = RwRasterCreate(4, 4, 32, rwRASTERTYPETEXTURE |
                                                rwRASTERFORMAT8888);
  if (raster == nil)
    return;

  uint8 *pixels = RwRasterLock(raster, 0, rwRASTERLOCKWRITE);
  if (pixels != nil) {
    uint32 seed = 0x51ed2701;
    for (int32 i = 0; i < 16; i++) {
      seed = seed * 1664525u + 1013904223u;
      uint8 *p = pixels + i * 4;
      // Two random rotation components, a third for a little length variance;
      // the shader builds the tangent plane from the first two.
      p[0] = (uint8)(seed & 0xFF);          // R
      p[1] = (uint8)((seed >> 8) & 0xFF);   // G
      p[2] = (uint8)((seed >> 16) & 0xFF);  // B
      p[3] = 255;
    }
    RwRasterUnlock(raster);
  }

  s_noise = RwTextureCreate(raster);
  if (s_noise == nil) {
    RwRasterDestroy(raster);
    return;
  }
  RwTextureSetFilterMode(s_noise, rwFILTERNEAREST);
  RwTextureSetAddressingU(s_noise, rwTEXTUREADDRESSWRAP);
  RwTextureSetAddressingV(s_noise, rwTEXTUREADDRESSWRAP);
}

static void DestroyShaders(void) {
  if (s_aoPS)
    rw::d3d::destroyPixelShader(s_aoPS);
  s_aoPS = nil;
  if (s_blurPS)
    rw::d3d::destroyPixelShader(s_blurPS);
  s_blurPS = nil;
  if (s_compositePS)
    rw::d3d::destroyPixelShader(s_compositePS);
  s_compositePS = nil;
  if (s_depthPS)
    rw::d3d::destroyPixelShader(s_depthPS);
  s_depthPS = nil;
  if (s_depthClipPS)
    rw::d3d::destroyPixelShader(s_depthClipPS);
  s_depthClipPS = nil;
  if (s_depthVS)
    rw::d3d::destroyVertexShader(s_depthVS);
  s_depthVS = nil;
  if (s_depthUVVS)
    rw::d3d::destroyVertexShader(s_depthUVVS);
  s_depthUVVS = nil;

  if (s_noise != nil) {
    RwRaster *raster = RwTextureGetRaster(s_noise);
    RwTextureSetRaster(s_noise, nil);
    RwTextureDestroy(s_noise);
    if (raster != nil)
      RwRasterDestroy(raster);
    s_noise = nil;
  }
  if (s_pipe != nil) {
    ((rw::d3d9::ObjPipeline *)s_pipe)->destroy();
    s_pipe = nil;
  }
}

static bool EnsureResources(void) {
  LoadSettings();
  if (!AO)
    return false;
  if (s_failed)
    return false;

  RwCamera *cam = Scene.camera;
  if (cam == nil)
    return false;
  RwRaster *frame = RwCameraGetRaster(cam);
  if (frame == nil)
    return false;

  int32 width = RwRasterGetWidth(frame);
  int32 height = RwRasterGetHeight(frame);
  if (width <= 0 || height <= 0)
    return false;
  if (s_width != width || s_height != height)
    Resize(width, height);

  if (s_camera != nil)
    return true;

  s_halfWidth = Max(width / 2, 1);
  s_halfHeight = Max(height / 2, 1);

  RwCamera *aoCamera = RwCameraCreate();
  RwFrame *aoFrame = aoCamera != nil ? RwFrameCreate() : nil;
  RwRaster *z = RwRasterCreate(s_halfWidth, s_halfHeight, 0,
                               rwRASTERTYPEZBUFFER);
  RwRaster *colour = RwRasterCreate(s_halfWidth, s_halfHeight, 0,
                                    rwRASTERTYPECAMERATEXTURE |
                                        rwRASTERFORMAT8888);
  rw::Raster *ao = rw::d3d::rasterCreateRenderTarget(s_halfWidth, s_halfHeight,
                                                     D3DFMT_A8R8G8B8);
  rw::Raster *blur = rw::d3d::rasterCreateRenderTarget(s_halfWidth, s_halfHeight,
                                                       D3DFMT_A8R8G8B8);
  rw::Raster *sky = rw::d3d::rasterCreateRenderTarget(s_halfWidth, s_halfHeight,
                                                      D3DFMT_A8R8G8B8);
  rw::Raster *skyBlur = rw::d3d::rasterCreateRenderTarget(s_halfWidth,
                                                          s_halfHeight,
                                                          D3DFMT_A8R8G8B8);

  if (aoCamera == nil || aoFrame == nil || z == nil || colour == nil ||
      ao == nil || blur == nil || sky == nil || skyBlur == nil) {
    if (skyBlur != nil)
      RwRasterDestroy(skyBlur);
    if (sky != nil)
      RwRasterDestroy(sky);
    if (blur != nil)
      RwRasterDestroy(blur);
    if (ao != nil)
      RwRasterDestroy(ao);
    if (colour != nil)
      RwRasterDestroy(colour);
    if (z != nil)
      RwRasterDestroy(z);
    if (aoFrame != nil)
      RwFrameDestroy(aoFrame);
    if (aoCamera != nil)
      RwCameraDestroy(aoCamera);
    s_failed = true;
    LOGW(LOGCAT_RENDERER, "coral ao: the %dx%d targets were refused\n", width,
         height);
    return false;
  }

  RwCameraSetFrame(aoCamera, aoFrame);
  RwCameraSetRaster(aoCamera, colour);
  RwCameraSetZRaster(aoCamera, z);

  s_camera = aoCamera;
  s_depth = colour;
  s_ao = ao;
  s_blur = blur;
  s_sky = sky;
  s_skyBlur = skyBlur;

  EnsureShaders();
  if (s_pipe == nil) {
    rw::d3d9::ObjPipeline *pipe = rw::d3d9::ObjPipeline::create();
    pipe->instanceCB = rw::d3d9::defaultInstanceCB;
    pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
    pipe->renderCB = DepthRenderCB;
    s_pipe = pipe;
  }
  CreateNoise();

  s_width = width;
  s_height = height;
  s_rendered = false;
  LOGD(LOGCAT_RENDERER, "coral ao: targets %dx%d, AO buffer %dx%d\n", width,
       height, s_halfWidth, s_halfHeight);
  return s_pipe != nil && s_depthVS != nil && s_aoPS != nil;
}

//
// The passes
//

// What the prepass changes, and what it puts back: the world's own draw
// resumes right after it.
struct PassState {
  bool zTest;
  bool zWrite;
  bool vertexAlpha;
  bool fog;
  bool dither;
  RwBlendFunction srcBlend;
  RwBlendFunction destBlend;
  RwCullMode cullMode;
  RwTextureFilterMode filter;
  RwTextureAddressMode addressU;
  RwTextureAddressMode addressV;
  RwRaster *texture;
};

static void SaveState(PassState &state) {
  uint32 value = 0;
  RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &value);
  state.zTest = value != 0;
  RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &value);
  state.zWrite = value != 0;
  RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &value);
  state.vertexAlpha = value != 0;
  RwRenderStateGet(rwRENDERSTATEFOGENABLE, &value);
  state.fog = value != 0;
  RwRenderStateGet(rwRENDERSTATESRCBLEND, &value);
  state.srcBlend = (RwBlendFunction)value;
  RwRenderStateGet(rwRENDERSTATEDESTBLEND, &value);
  state.destBlend = (RwBlendFunction)value;
  RwRenderStateGet(rwRENDERSTATECULLMODE, &value);
  state.cullMode = (RwCullMode)value;
  RwRenderStateGet(rwRENDERSTATETEXTUREFILTER, &value);
  state.filter = (RwTextureFilterMode)value;
  RwRenderStateGet(rwRENDERSTATETEXTUREADDRESSU, &value);
  state.addressU = (RwTextureAddressMode)value;
  RwRenderStateGet(rwRENDERSTATETEXTUREADDRESSV, &value);
  state.addressV = (RwTextureAddressMode)value;

  void *texture = nil;
  RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &texture);
  state.texture = (RwRaster *)texture;

  state.dither = true;
  if (rw::d3d::d3ddevice != nil) {
    DWORD dither = 0;
    rw::d3d::d3ddevice->GetRenderState(D3DRS_DITHERENABLE, &dither);
    state.dither = dither != 0;
  }
}

static void RestoreState(const PassState &state) {
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)(uintptr)state.zTest);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)(uintptr)state.zWrite);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE,
                   (void *)(uintptr)state.vertexAlpha);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)(uintptr)state.fog);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)(uintptr)state.srcBlend);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)(uintptr)state.destBlend);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)(uintptr)state.cullMode);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)(uintptr)state.filter);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSU,
                   (void *)(uintptr)state.addressU);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSV,
                   (void *)(uintptr)state.addressV);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, state.texture);
  if (rw::d3d::d3ddevice != nil)
    rw::d3d::d3ddevice->SetRenderState(D3DRS_DITHERENABLE,
                                       state.dither ? TRUE : FALSE);
}

static void DepthPassState(void) {
  // The only thing that reaches the target is the packed distance, and the z
  // test decides which surface's distance that is.
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDZERO);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERNEAREST);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSU, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSV, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)nil);
  // The packed distance lives in the low byte of green; a dithered target would
  // turn a smooth surface into a stair of two depths.
  if (rw::d3d::d3ddevice != nil)
    rw::d3d::d3ddevice->SetRenderState(D3DRS_DITHERENABLE, FALSE);
}

// A quad over the whole of the camera's raster. The pixel shader is the only
// stage that differs between the passes, so it is the argument.
static void DrawQuad(void *pixelShader, int32 width, int32 height) {
  float z = RwIm2DGetNearScreenZ();
  static const float corner[4][2] = {{0.0f, 0.0f},
                                     {0.0f, 1.0f},
                                     {1.0f, 1.0f},
                                     {1.0f, 0.0f}};
  for (int32 i = 0; i < 4; i++) {
    RwIm2DVertexSetScreenX(&s_quad[i], corner[i][0] * (float)width);
    RwIm2DVertexSetScreenY(&s_quad[i], corner[i][1] * (float)height);
    RwIm2DVertexSetScreenZ(&s_quad[i], z);
    RwIm2DVertexSetCameraZ(&s_quad[i], 1.0f);
    RwIm2DVertexSetRecipCameraZ(&s_quad[i], 1.0f);
    RwIm2DVertexSetU(&s_quad[i], corner[i][0], 1.0f);
    RwIm2DVertexSetV(&s_quad[i], corner[i][1], 1.0f);
    RwIm2DVertexSetIntRGBA(&s_quad[i], 255, 255, 255, 255);
  }

  rw::d3d::im2dOverridePS = pixelShader;
  RwIm2DRenderIndexedPrimitive(rwPRIMTYPETRILIST, s_quad, 4, s_quadIndices, 6);
  rw::d3d::im2dOverridePS = nil;
}

static void QuadsState(void) {
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDZERO);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSU, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSV, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
  if (rw::d3d::d3ddevice != nil)
    rw::d3d::d3ddevice->SetRenderState(D3DRS_DITHERENABLE, FALSE);
}

static void BindTarget(rw::Raster *raster) {
  rw::d3d::setRenderTarget(raster);
  D3DVIEWPORT9 viewport;
  viewport.X = 0;
  viewport.Y = 0;
  viewport.Width = s_halfWidth;
  viewport.Height = s_halfHeight;
  viewport.MinZ = 0.0f;
  viewport.MaxZ = 1.0f;
  rw::d3d::d3ddevice->SetViewport(&viewport);
}

// One constant set for the hemisphere pass: the projection it reconstructs with,
// the radius it opens to, and how many of the kernel's entries it uses.
static void OcclusionConstants(float tanX, float tanY, float radius,
                               int32 samples) {
  float projection[4] = {tanX, tanY, s_range, 0.0f};
  float params[4] = {radius, radius * 0.02f + 0.01f, (float)samples,
                     (float)s_halfWidth / 4.0f};
  float texel[4] = {1.0f / (float)s_halfWidth, 1.0f / (float)s_halfHeight,
                    (float)s_halfWidth, (float)s_halfHeight};
  // c3 is free in the AO pass; it is uploaded as zero so that a value left in it
  // by an older build can never reach a shader that reads it.
  float debug[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  rw::d3d::d3ddevice->SetPixelShaderConstantF(0, projection, 1);
  rw::d3d::d3ddevice->SetPixelShaderConstantF(1, params, 1);
  rw::d3d::d3ddevice->SetPixelShaderConstantF(2, texel, 1);
  rw::d3d::d3ddevice->SetPixelShaderConstantF(3, debug, 1);
  rw::d3d::d3ddevice->SetPixelShaderConstantF(4, &ms_constants.kernel[0][0],
                                              MAX_SAMPLES);
}

// One constant set for the blur: the projection, and how far apart in metres two
// taps may be before the nearer surface stops contributing to the other.
static void BlurConstants(float tanX, float tanY, float metres) {
  float projection[4] = {tanX, tanY, s_range, 0.0f};
  float params[4] = {1.0f, 1.0f / metres, 0.0f, 0.0f};
  float texel[4] = {1.0f / (float)s_halfWidth, 1.0f / (float)s_halfHeight,
                    (float)s_halfWidth, (float)s_halfHeight};
  rw::d3d::d3ddevice->SetPixelShaderConstantF(0, projection, 1);
  rw::d3d::d3ddevice->SetPixelShaderConstantF(1, params, 1);
  rw::d3d::d3ddevice->SetPixelShaderConstantF(2, texel, 1);
}

// A hemisphere pass over the depth buffer into target, with the noise tile at
// s1. Point sampling on both, because two packed depths must never be averaged
// into a third that belongs to neither, and because the tile is what makes the
// kernel's banding into noise.
static void HemispherePass(rw::Raster *target, float tanX, float tanY,
                           float radius, int32 samples) {
  BindTarget(target);
  // Bind through nil. librw caches the raster per stage and skips the call when
  // it believes the stage already holds it - but D3D9 *unbinds* a texture from
  // every sampler the moment that texture becomes a render target, and the cache
  // does not know. The depth buffer is the render target for most of this frame,
  // so without this an AO pass can sample an empty stage: D3D9 answers white,
  // the whole buffer reads as background, and the effect silently vanishes.
  rw::d3d::setRasterStage(0, nil);
  rw::d3d::setRasterStage(1, nil);
  rw::d3d::setRasterStage(0, s_depth);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERNEAREST);
  rw::d3d::setRasterStage(1, s_noise->raster);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_POINT);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
  OcclusionConstants(tanX, tanY, radius, samples);
  DrawQuad(s_aoPS, s_halfWidth, s_halfHeight);
}

// A depth weighted five by five blur of source into target. The depth it weighs
// by comes in at s1: the weights are about which tap is the same surface, and
// the buffer being averaged has none of that information in it.
static void BlurPass(rw::Raster *target, rw::Raster *source, float tanX,
                     float tanY, float metres) {
  BindTarget(target);
  // nil first, for the reason in HemispherePass: the cache can be wrong about
  // what a stage holds after the texture was used as a render target.
  rw::d3d::setRasterStage(0, nil);
  rw::d3d::setRasterStage(1, nil);
  rw::d3d::setRasterStage(0, source);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  rw::d3d::setRasterStage(1, s_depth);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_POINT);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
  BlurConstants(tanX, tanY, metres);
  DrawQuad(s_blurPS, s_halfWidth, s_halfHeight);
}

// The contact term and the sky term, at half resolution, before the scene camera
// comes back up. The quad is in the AO camera's own raster space, which is the
// size of every target here.
//
// The contact term is a hemisphere one or two metres wide: the dark line where a
// wheel meets the road. The sky term is the same hemisphere opened to the whole
// street, so a wall under an awning and the same wall in the open stop resolving
// to the same ambient - it is what the lighting multiplies its ambient by, and
// the point of the wide radius is that an awning two metres overhead has to be
// inside it.
static void RunScreenPasses(void) {
  if (s_ao == nil || s_blur == nil || s_sky == nil || s_skyBlur == nil ||
      s_noise == nil)
    return;

  float tanX = s_camera->viewWindow.x;
  float tanY = s_camera->viewWindow.y;

  QuadsState();

  HemispherePass(s_ao, tanX, tanY, AORadius, AOSamples);
  // A car's contact must not bleed onto the road behind it: the weight is gone
  // after about fifteen centimetres of depth difference.
  BlurPass(s_blur, s_ao, tanX, tanY, 0.15f);

  if (AOSkyStrength > 0.0f) {
    HemispherePass(s_sky, tanX, tanY, AOSkyRadius, AOSamples);
    // Sky visibility is smooth by nature - it changes over metres, not
    // centimetres - so its blur is allowed to average taps two metres apart.
    BlurPass(s_skyBlur, s_sky, tanX, tanY, 2.0f);
  }

  rw::d3d::setRasterStage(1, nil);
  // Hand the sampler back the way the rest of the frame expects it.
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
}

// One atomic of the visible world, drawn through the prepass pipeline. Skinned
// geometry is left out: its vertices are in the bind pose on the CPU and a
// pedestrian's contact shadow is not worth a CPU skinning pass here.
static void DrawAtomic(RpAtomic *atomic) {
  if (atomic == nil || atomic->geometry == nil)
    return;
  if (rw::Skin::get(atomic->geometry) != nil)
    return;
  rw::ObjPipeline *saved = atomic->pipeline;
  atomic->pipeline = s_pipe;
  atomic->render();
  atomic->pipeline = saved;
  s_atomics++;
}

static void DrawEntity(CEntity *entity, const CVector &eye) {
  if (entity == nil || entity->m_rwObject == nil)
    return;

  // A model's own size is the margin that decides whether it can reach into
  // the covered ball; the sector walk below is already a square around the
  // camera, so this only trims the corners.
  float radius = 0.0f;
  CBaseModelInfo *info = CModelInfo::GetModelInfo(entity->GetModelIndex());
  if (info != nil) {
    CColModel *col = info->GetColModel();
    if (col != nil)
      radius = col->boundingSphere.radius;
  }
  CVector position = entity->GetPosition();
  float dx = position.x - eye.x;
  float dy = position.y - eye.y;
  float limit = AODistance + radius;
  if (dx * dx + dy * dy > limit * limit)
    return;

  s_entities++;
  if (RwObjectGetType(entity->m_rwObject) == rpCLUMP) {
    RpClump *clump = entity->GetClump();
    if (clump == nil)
      return;
    FORLIST(lnk, clump->atomics) DrawAtomic(rw::Atomic::fromClump(lnk));
  } else if (RwObjectGetType(entity->m_rwObject) == rpATOMIC) {
    DrawAtomic(entity->GetAtomic());
  }
}

// The world's bodies, from the sector lists the renderer scans and from the big
// buildings, which live in their own lists: the same gather CoralShadow uses,
// without its vertex work, because this pass lets the device transform.
static void DrawVisibleWorld(const CVector &eye) {
  s_atomics = 0;
  s_entities = 0;

  int32 x0 = CWorld::GetSectorIndexX(eye.x - AODistance);
  int32 x1 = CWorld::GetSectorIndexX(eye.x + AODistance);
  int32 y0 = CWorld::GetSectorIndexY(eye.y - AODistance);
  int32 y1 = CWorld::GetSectorIndexY(eye.y + AODistance);

  for (int32 y = y0; y <= y1; y++) {
    for (int32 x = x0; x <= x1; x++) {
      CSector *sector = CWorld::FindSector(x, y);
      if (sector == nil)
        continue;
      // Every second list is the overlap list of the one before it; walking
      // the plain lists visits every entity once.
      for (int32 list = 0; list < NUMSECTORENTITYLISTS; list += 2) {
        for (CPtrNode *node = sector->m_lists[list].first; node != nil;
             node = node->next)
          DrawEntity((CEntity *)node->item, eye);
      }
    }
  }

  for (int32 level = 0; level < NUM_LEVELS; level++) {
    for (CPtrNode *node = CWorld::GetBigBuildingList((eLevelName)level).first;
         node != nil; node = node->next)
      DrawEntity((CEntity *)node->item, eye);
  }
}

//
// The public interface
//

void Init(void) { LoadSettings(); }

void Shutdown(void) {
  DestroyResources();
  DestroyShaders();
  s_open = false;
  s_rendered = false;
  s_failed = false;
  s_width = 0;
  s_height = 0;
}

void Resize(int width, int height) {
  if (width <= 0 || height <= 0)
    return;
  if (width == s_width && height == s_height)
    return;
  DestroyResources();
  s_width = width;
  s_height = height;
  s_failed = false;
}

void SetEnabled(bool on) {
  LoadSettings();
  if ((AO != 0) == on)
    return;
  AO = on ? 1 : 0;
  if (!on)
    DestroyResources();
}

bool Enabled(void) {
  LoadSettings();
  return AO != 0 && !s_failed;
}

bool Ready(void) { return s_rendered && s_ao != nil && s_blur != nil; }

RwRaster *SkyOcclusion(void) {
  if (!s_rendered || AOSkyStrength <= 0.0f)
    return nil;
  return s_skyBlur;
}

float OcclusionStrength(void) {
  if (!s_rendered || AOSkyStrength <= 0.0f)
    return 0.0f;
  return AOSkyStrength;
}

// The test hook: what is actually in the four buffers this frame, as numbers.
void ProbeBuffers(void) {
  LOGD(LOGCAT_RENDERER,
       "coral ao probe: debug %d ready %d range %.1f radius %.2f sky %.2f\n",
       (int32)AODebug, s_rendered ? 1 : 0, s_range, AORadius, AOSkyRadius);
  LogBuffer("depth", s_depth);
  LogBuffer("contact", s_ao);
  LogBuffer("contact blurred", s_blur);
  LogBuffer("sky", s_sky);
  LogBuffer("sky blurred", s_skyBlur);
  RwCamera *camera = Scene.camera;
  LogBuffer("scene", camera != nil ? RwCameraGetRaster(camera) : nil);
  // What the device says it is drawing into, against the surface the camera
  // should be pointing at: "the prepass draws somewhere" and "it draws into this
  // buffer" are different claims, and only the second one makes an AO pass.
  IDirect3DSurface9 *rt = nil;
  if (rw::d3d::d3ddevice != nil &&
      SUCCEEDED(rw::d3d::d3ddevice->GetRenderTarget(0, &rt)) &&
      rt != nil) {
    void *depthSurface = rw::d3d::rasterGetSurface(s_depth);
    LOGD(LOGCAT_RENDERER, "coral ao probe: render target %p, depth raster %p\n",
         (void *)rt, depthSurface);
    rt->Release();
    if (depthSurface != nil)
      ((IDirect3DSurface9 *)depthSurface)->Release();
  }
}

// The prepass diagnosed stage by stage, which is the only way to tell "the
// clear does not reach the buffer" from "the draws do not".
void DiagnosePass(bool on) { s_diagnose = on; }

const Constants *ShaderConstants(void) { return &ms_constants; }

void BeginDepthPass(void) {
  s_rendered = false;
  // AO is Coral's term, so it only exists while Coral is shading the world. It
  // used to key off `[Coral] AO` alone, which meant a Coral-off frame was still
  // multiplied by the occlusion pass: 8.44 levels away from the engine's own
  // renderer, and vertical banding on every wall - the occlusion of the balcony
  // edges, at a low resolution, on a surface that was supposed to be untouched.
  if (!Coral::WantsWorld())
    return;
  if (!Enabled())
    return;

  RwCamera *camera = Scene.camera;
  if (camera == nil)
    return;
  RwFrame *cameraFrame = RwCameraGetFrame(camera);
  if (cameraFrame == nil)
    return;
  if (!EnsureResources())
    return;
  if (rw::d3d::d3ddevice == nil)
    return;

  // The AO camera is the scene camera with a smaller raster: the same view
  // window, the same clip planes and the same frame, so a pixel of the AO
  // buffer covers exactly the same ray as the frame's.
  RwV2d window = camera->viewWindow;
  RwV2d offset = camera->viewOffset;
  RwCameraSetViewWindow(s_camera, &window);
  RwCameraSetViewOffset(s_camera, &offset);
  RwCameraSetNearClipPlane(s_camera, camera->nearPlane);
  RwCameraSetFarClipPlane(s_camera, camera->farPlane);
  RwCameraSetProjection(s_camera, (RwCameraProjection)camera->projection);
  // The packed value covers the distance the gather below actually draws, not
  // the camera's far plane: sixteen bits over fifty five metres is under a
  // millimetre, over the far plane it is centimetres, and the AO pass only ever
  // reads a surface that close. The vertex shader reads the scale from c48.
  s_range = AODistance;
  if (rw::d3d::d3ddevice != nil) {
    float depthScale[4] = {1.0f / s_range, 0.0f, 0.0f, 0.0f};
    rw::d3d::d3ddevice->SetVertexShaderConstantF(48, depthScale, 1);
  }
  RwFrame *aoFrame = RwCameraGetFrame(s_camera);
  RwMatrix *aoMatrix = RwFrameGetMatrix(aoFrame);
  *aoMatrix = *RwFrameGetLTM(cameraFrame);
  RwMatrixUpdate(aoMatrix);
  RwFrameUpdateObjects(aoFrame);

  const RwV3d &eye = RwFrameGetLTM(cameraFrame)->pos;
  CVector centre(eye.x, eye.y, eye.z);

  PassState state;
  SaveState(state);
  s_sceneCamera = camera;
  RwCameraEndUpdate(camera);

  // Encoded 1 is the far plane, so a pixel with no geometry contributes no
  // occlusion without a second branch in the shader.
  RwRGBA clear;
  clear.red = clear.green = clear.blue = clear.alpha = 255;

  if (s_diagnose) {
    float readback[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    rw::d3d::d3ddevice->GetVertexShaderConstantF(48, readback, 1);
    LOGD(LOGCAT_RENDERER,
         "coral ao: c48 after upload %.6f %.6f %.6f %.6f (asked for %.6f)\n",
         readback[0], readback[1], readback[2], readback[3],
         1.0f / s_range);
  }
  RwCameraClear(s_camera, &clear, rwCAMERACLEARZ | rwCAMERACLEARIMAGE);
  if (s_diagnose)
    LogBuffer("depth after clear", s_depth);
  if (RwCameraBeginUpdate(s_camera) != nil) {
    DepthPassState();
    auto started = std::chrono::steady_clock::now();
    DrawVisibleWorld(centre);
    s_prepassMicros =
        (int32)std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started)
            .count();
    if (s_diagnose)
      LogBuffer("depth after draws", s_depth);
    RunScreenPasses();
    if (s_diagnose)
      LogBuffer("depth after screen", s_depth);
    RwCameraEndUpdate(s_camera);
    s_rendered = true;
  }

  s_open = true;
  RestoreState(state);
}

void EndDepthPass(void) {
  if (!s_open)
    return;
  s_open = false;
  if (s_sceneCamera != nil) {
    RwCameraBeginUpdate(s_sceneCamera);
    s_sceneCamera = nil;
  }

  if (s_rendered && ms_logCost && rw::d3d::d3ddevice != nil) {
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - s_lastLog >= 1000) {
      s_lastLog = now;
      LOGD(LOGCAT_RENDERER,
           "coral ao: prepass %d us, %d entities, %d atomics at %dx%d, "
           "resolve %d us\n",
           s_prepassMicros, s_entities, s_atomics, s_halfWidth, s_halfHeight,
           s_resolveMicros);
    }
  }
}

void Resolve(void) {
  if (!Coral::WantsWorld())
    return;
  if (!Ready())
    return;
  if (rw::d3d::d3ddevice == nil)
    return;

  RwCamera *camera = Scene.camera;
  RwRaster *frame = camera != nil ? RwCameraGetRaster(camera) : nil;
  if (frame == nil)
    return;

  int32 width = RwRasterGetWidth(frame);
  int32 height = RwRasterGetHeight(frame);

  auto started = std::chrono::steady_clock::now();

  // The frame's own state is put back below; the HUD that follows expects the
  // plain 2D setup, and one quad must not decide it.
  uint32 zTest = 0;
  uint32 zWrite = 0;
  uint32 vertexAlpha = 0;
  uint32 fog = 0;
  uint32 cull = 0;
  uint32 srcBlend = 0;
  uint32 destBlend = 0;
  uint32 filter = 0;
  uint32 addressU = 0;
  uint32 addressV = 0;
  void *texture = nil;
  RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &zTest);
  RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &zWrite);
  RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &vertexAlpha);
  RwRenderStateGet(rwRENDERSTATEFOGENABLE, &fog);
  RwRenderStateGet(rwRENDERSTATECULLMODE, &cull);
  RwRenderStateGet(rwRENDERSTATESRCBLEND, &srcBlend);
  RwRenderStateGet(rwRENDERSTATEDESTBLEND, &destBlend);
  RwRenderStateGet(rwRENDERSTATETEXTUREFILTER, &filter);
  RwRenderStateGet(rwRENDERSTATETEXTUREADDRESSU, &addressU);
  RwRenderStateGet(rwRENDERSTATETEXTUREADDRESSV, &addressV);
  RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &texture);

  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSU, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSV, (void *)rwTEXTUREADDRESSCLAMP);

  // nil first: the composite samples a texture that was a render target earlier
  // in this frame, and librw's per-stage cache can believe the stage already
  // holds it when D3D9 has unbound it. A skipped bind samples white.
  rw::d3d::setRasterStage(0, nil);
  if (AODebug) {
    // The raw buffers, opaque, one per value: 1 the contact term before the
    // blur, 2 it after, 3 the sky term, 4 the depth prepass, 5 the AO pass's own
    // numbers. Buffers that a frame multiplies in look the same on screen when
    // something is wrong, and telling them apart by reading the source is how a
    // wrong one survives.
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDZERO);
    rw::d3d::setRasterStage(0, AODebug == 1
                                   ? s_ao
                                   : (AODebug == 2
                                          ? s_blur
                                          : (AODebug == 3 ? s_skyBlur : s_depth)));
  } else {
    // dst * src: the frame is darkened by the factor, and nothing else about
    // it is touched, so no colour has to be read back first. The factor comes
    // from the source colour and the sum is the destination's own value, so the
    // blend is zero * src + dst * src - writing DESTCOLOR as the destination
    // factor instead would square the frame, which is a whole-frame fade with
    // no occlusion in it.
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDZERO);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDSRCCOLOR);
    rw::d3d::setRasterStage(0, s_blur);
  }
  {
    float projection[4] = {AOStrength, AODebug ? 1.0f : 0.0f, 0.0f, 0.0f};
    rw::d3d::d3ddevice->SetPixelShaderConstantF(0, projection, 1);
  }
  DrawQuad(s_compositePS, width, height);

  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)(uintptr)zTest);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)(uintptr)zWrite);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE,
                   (void *)(uintptr)vertexAlpha);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)(uintptr)fog);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)(uintptr)cull);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)(uintptr)srcBlend);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)(uintptr)destBlend);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)(uintptr)filter);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSU, (void *)(uintptr)addressU);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSV, (void *)(uintptr)addressV);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, texture);

  s_resolveMicros = (int32)std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - started)
                        .count();
  s_rendered = false; // the buffer is this frame's and has been used
}

//
// The debug menu
//

void AddDebugMenu(void) {
  LoadSettings();

  DebugMenuAddVarBool8("Coral|AO", "AO", &AO, [](void) {
    if (!AO)
      DestroyResources();
  });
  DebugMenuAddVar("Coral|AO", "Strength", &AOStrength, nil, 0.05f, 0.0f, 1.0f);
  DebugMenuAddVar("Coral|AO", "Radius", &AORadius, nil, 0.1f, 0.25f, 6.0f);
  DebugMenuAddVar("Coral|AO", "Distance", &AODistance, nil, 5.0f, 10.0f,
                  200.0f);
  DebugMenuAddVar("Coral|AO", "Sky radius", &AOSkyRadius, nil, 1.0f, 1.0f,
                  40.0f);
  DebugMenuAddVar("Coral|AO", "Sky strength", &AOSkyStrength, nil, 0.05f, 0.0f,
                  1.0f);
  DebugMenuAddVar("Coral|AO", "Samples", &AOSamples, nil, 1, 4, MAX_SAMPLES,
                  nil);
  // 0 off, 1 the raw contact term, 2 it after the blur, 3 the sky term, 4 the
  // depth prepass itself.
  DebugMenuAddVar("Coral|AO", "Debug view", &AODebug, nil, 1, 0, 4, nil);
  DebugMenuAddCmd("Coral|AO", "Print this frame's cost",
                  []() { s_lastLog = 0; });
}

} // namespace CoralAO

#else // not RW_D3D9

#ifdef RW_D3D12

// The Direct3D 12 half: the hemispheres and the blurs run in the backend, on
// the frame's own depth, at half resolution and with CoralAO's own kernel; this
// module owns the settings and answers the lighting. The passes are issued at
// the end of the frame (after the scene, before the HDR resolve), which is where
// the depth is complete.
namespace CoralAO {

void Init(void) {
  LoadSettings();
}
void Shutdown(void) {}
void Resize(int, int) {}
void SetEnabled(bool on) { AO = on ? 1 : 0; }
bool Enabled(void) { return AO != 0; }
void BeginDepthPass(void) {}
void EndDepthPass(void) {}
void Resolve(void) {}
const Constants *ShaderConstants(void) { return &ms_constants; }
// The sky term the shaded pass reads is the previous frame's buffer: this frame
// draws with it and this frame's pass replaces it, exactly the one-frame shape
// CoralAO has on Direct3D 9.
bool Ready(void) { return AO != 0 && rw::d3d12::aoHasSky() != 0; }
RwRaster *SkyOcclusion(void) { return nil; }
float OcclusionStrength(void) {
  return AO != 0 && rw::d3d12::aoHasSky() != 0 ? AOSkyStrength : 0.0f;
}
void ProbeBuffers(void) {}
void DiagnosePass(bool) {}
void AddDebugMenu(void) {}

} // namespace CoralAO

#else // neither backend

// The other builds have no counter pass and no way to sample the depth they
// draw, so the module is the switches and nothing else. One line says so, once.
namespace CoralAO {

static bool ms_logged;

void Init(void) {
  if (ms_logged)
    return;
  ms_logged = true;
  LOGW(LOGCAT_RENDERER,
       "coral ao: no depth prepass on this backend, the effect stays off\n");
}

void Shutdown(void) {}
void Resize(int, int) {}
void SetEnabled(bool on) { AO = on ? 1 : 0; }
bool Enabled(void) { return false; }
void BeginDepthPass(void) {}
void EndDepthPass(void) {}
void Resolve(void) {}
const Constants *ShaderConstants(void) { return &ms_constants; }
bool Ready(void) { return false; }
RwRaster *SkyOcclusion(void) { return nil; }
float OcclusionStrength(void) { return 0.0f; }
void ProbeBuffers(void) {}
void DiagnosePass(bool) {}
void AddDebugMenu(void) {}

} // namespace CoralAO

#endif // RW_D3D12

#endif // RW_D3D9

#endif // LIBRW

#endif // EXTENDED_PIPELINES
