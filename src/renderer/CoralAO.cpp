// Coral's ambient occlusion and contact darkening. See CoralAO.h for the pass
// order and the call sites.
//
// The D3D9 backend is the one this is written for. The GL3 build compiles the
// settings and the switches, Init logs one line and every pass is a no-op, so
// a GL3 frame is exactly the frame it was before this file existed.

#define WITHD3D
#include "common.h"

#include <chrono>

#include "CoralAO.h"

#include "toml.hpp"

#include "debugmenu.h"
#include "Entity.h"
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
float AOStrength = 0.7f;
float AORadius = 1.5f;
float AODistance = 55.0f;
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
  try {
    toml::table settings = toml::parse_file("revc.toml");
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
  AOStrength = Clamp(ReadNumber("AOStrength", 0.7f), 0.0f, 1.0f);
  AORadius = Clamp(ReadNumber("AORadius", 1.5f), 0.25f, 6.0f);
  AODistance = Clamp(ReadNumber("AODistance", 55.0f), 10.0f, 200.0f);
  int32 samples = (int32)ReadNumber("AOSamples", 12.0f);
  AOSamples = Clamp(samples, 4, MAX_SAMPLES);
  AODebug = ReadNumber("AODebug", 0.0f) != 0.0f ? 1 : 0;

  BuildKernel();

  LOGD(LOGCAT_RENDERER,
       "coral ao: settings ao %d strength %.2f radius %.2f distance %.1f "
       "samples %d debug %d\n",
       AO ? 1 : 0, AOStrength, AORadius, AODistance, (int)AOSamples,
       AODebug ? 1 : 0);
}

void SaveSettings(void) {
  StoreIni("Coral", "AO", (int32)AO);
  StoreIni("Coral", "AOStrength", AOStrength);
  StoreIni("Coral", "AORadius", AORadius);
  StoreIni("Coral", "AODistance", AODistance);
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
static RwCamera *s_camera;
static RwRaster *s_depth;
static rw::Raster *s_ao;
static rw::Raster *s_blur;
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

// One frame's worth of state.
static bool s_open;      // the scene camera is down and the AO camera is up
static bool s_rendered;  // this frame's AO buffer exists
static RwCamera *s_sceneCamera;
static float s_far;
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

#include "shaders/coralao_AO_PS.inc"
#include "shaders/coralao_Blur_PS.inc"
#include "shaders/coralao_Composite_PS.inc"
#include "shaders/coralao_Depth_PS.inc"
#include "shaders/coralao_DepthClip_PS.inc"

  s_aoPS = CreateShader(coralao_AO_PS_cso, "AO");
  s_blurPS = CreateShader(coralao_Blur_PS_cso, "blur");
  s_compositePS = CreateShader(coralao_Composite_PS_cso, "composite");
  s_depthPS = CreateShader(coralao_Depth_PS_cso, "depth");
  s_depthClipPS = CreateShader(coralao_DepthClip_PS_cso, "depth clip");

#include "shaders/coralao_Depth_VS.inc"
#include "shaders/coralao_DepthUV_VS.inc"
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

  if (aoCamera == nil || aoFrame == nil || z == nil || colour == nil ||
      ao == nil || blur == nil) {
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

// The AO and the depth-aware blur, at half resolution, before the scene camera
// comes back up. The quad is in the AO camera's own raster space, which is the
// size of every target here.
static void RunScreenPasses(void) {
  if (s_ao == nil || s_blur == nil || s_noise == nil)
    return;

  float tanX = s_camera->viewWindow.x;
  float tanY = s_camera->viewWindow.y;

  QuadsState();

  // The hemisphere. Point sampling on the depth buffer, because two packed
  // depths must never be averaged into a third that belongs to neither.
  BindTarget(s_ao);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, s_depth);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERNEAREST);
  rw::d3d::setRasterStage(1, s_noise->raster);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_POINT);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
  rw::d3d::d3ddevice->SetSamplerState(1, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);

  {
    float projection[4] = {tanX, tanY, s_far, 0.0f};
    float params[4] = {AORadius, AORadius * 0.02f + 0.01f, (float)AOSamples,
                       (float)s_halfWidth / 4.0f};
    float texel[4] = {1.0f / (float)s_halfWidth, 1.0f / (float)s_halfHeight,
                      (float)s_halfWidth, (float)s_halfHeight};
    rw::d3d::d3ddevice->SetPixelShaderConstantF(0, projection, 1);
    rw::d3d::d3ddevice->SetPixelShaderConstantF(1, params, 1);
    rw::d3d::d3ddevice->SetPixelShaderConstantF(2, texel, 1);
    rw::d3d::d3ddevice->SetPixelShaderConstantF(4, &ms_constants.kernel[0][0],
                                                MAX_SAMPLES);
  }
  DrawQuad(s_aoPS, s_halfWidth, s_halfHeight);

  // The blur, depth weighted so an edge of a car does not smear onto the road.
  BindTarget(s_blur);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, s_ao);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  rw::d3d::setRasterStage(1, nil);
  {
    float projection[4] = {tanX, tanY, s_far, 0.0f};
    // The depth weight drops to a third over fifteen centimetres, so a car's
    // contact does not bleed onto the road behind it.
    float params[4] = {0.0f, s_far / 0.15f, 0.0f, 0.0f};
    float texel[4] = {1.0f / (float)s_halfWidth, 1.0f / (float)s_halfHeight,
                      (float)s_halfWidth, (float)s_halfHeight};
    rw::d3d::d3ddevice->SetPixelShaderConstantF(0, projection, 1);
    rw::d3d::d3ddevice->SetPixelShaderConstantF(1, params, 1);
    rw::d3d::d3ddevice->SetPixelShaderConstantF(2, texel, 1);
  }
  DrawQuad(s_blurPS, s_halfWidth, s_halfHeight);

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

const Constants *ShaderConstants(void) { return &ms_constants; }

void BeginDepthPass(void) {
  s_rendered = false;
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
  s_far = camera->farPlane;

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

  RwCameraClear(s_camera, &clear, rwCAMERACLEARZ | rwCAMERACLEARIMAGE);
  if (RwCameraBeginUpdate(s_camera) != nil) {
    DepthPassState();
    auto started = std::chrono::steady_clock::now();
    DrawVisibleWorld(centre);
    s_prepassMicros =
        (int32)std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started)
            .count();
    RunScreenPasses();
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

  if (AODebug) {
    // The raw buffer, opaque: what the AO pass wrote before the blur.
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDZERO);
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, s_ao);
  } else {
    // dst * src: the frame is darkened by the factor, and nothing else about
    // it is touched, so no colour has to be read back first.
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDZERO);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDDESTCOLOR);
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, s_blur);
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
  DebugMenuAddVar("Coral|AO", "Samples", &AOSamples, nil, 1, 4, MAX_SAMPLES,
                  nil);
  DebugMenuAddVarBool8("Coral|AO", "Debug view", &AODebug, nil);
  DebugMenuAddCmd("Coral|AO", "Print this frame's cost",
                  []() { s_lastLog = 0; });
}

} // namespace CoralAO

#else // not RW_D3D9

// The GL3 build has no counter pass and no way to sample the depth it draws, so
// the module is the switches and nothing else. One line says so, once.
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
void AddDebugMenu(void) {}

} // namespace CoralAO

#endif // RW_D3D9

#endif // LIBRW

#endif // EXTENDED_PIPELINES
