// Coral's HDR half: draw the frame into a floating point target, then resolve
// that target onto the backbuffer with an exposure, a tone curve and an
// optional bloom. See CoralHDR.h for where the two calls belong in a frame.
//
// The D3D9 backend is the one this is written for; the GL3 build compiles the
// module to the switches and nothing else, and logs that it has no resolve.

#define WITHD3D
#include "common.h"

#include "CoralHDR.h"
#include "coral.h"
#include "Timer.h"

// [Coral] is read straight from the file, like the other settings a system
// needs before the menu has loaded revc.toml.
bool ReadSettingStringFromFile(const char *file, const char *cat,
                               const char *key, char *out, int size);

namespace CoralHDR {

// HDR is the shipped default: the LDR path is the fallback for a device or a
// mod that cannot afford the target, and [Coral] Hdr = 0 selects it.
int8_t Hdr = 1;
int8_t Adapt = 0;
int32_t ToneMap = TONEMAP_ACES;
float Exposure = 1.0f;
float Bloom = 0.0f;

static bool SameWord(const char *a, const char *b) {
  while (*a != 0 && *b != 0) {
    char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
    char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
    if (ca != cb)
      return false;
    a++;
    b++;
  }
  return *a == 0 && *b == 0;
}

static float ReadNumber(const char *key, float fallback) {
  char text[64];
  if (!ReadSettingStringFromFile("revc.toml", "Coral", key, text, sizeof(text)))
    return fallback;
  if (SameWord(text, "true"))
    return 1.0f;
  if (SameWord(text, "false"))
    return 0.0f;
  return (float)atof(text);
}

static int32 ReadToneMap(void) {
  char text[64];
  if (!ReadSettingStringFromFile("revc.toml", "Coral", "ToneMap", text,
                                 sizeof(text)))
    return TONEMAP_ACES;
  if (SameWord(text, "none") || SameWord(text, "off"))
    return TONEMAP_NONE;
  if (SameWord(text, "aces"))
    return TONEMAP_ACES;
  if (SameWord(text, "reinhard"))
    return TONEMAP_REINHARD;
  int32 value = atoi(text);
  if (value < TONEMAP_NONE)
    return TONEMAP_NONE;
  return value > TONEMAP_REINHARD ? TONEMAP_REINHARD : value;
}

static void ReadSettings(void) {
  // A key that cannot be read leaves the compiled default alone: the shipped
  // frame is HDR, and the file only turns it off when it says so.
  Hdr = ReadNumber("Hdr", Hdr ? 1.0f : 0.0f) != 0.0f ? 1 : 0;
  Adapt = ReadNumber("Adapt", 0.0f) != 0.0f ? 1 : 0;
  ToneMap = ReadToneMap();
  Exposure = Min(Max(ReadNumber("Exposure", 1.0f), 0.05f), 8.0f);
  Bloom = Min(Max(ReadNumber("Bloom", 0.0f), 0.0f), 1.0f);
}

} // namespace CoralHDR

#ifdef RW_D3D9

namespace CoralHDR {

// The luminance the eye adaptation aims for, and how much of the way to it one
// frame covers: a tenth is a handful of frames behind the scene, which is what
// keeps a step from being visible.
static const float ADAPT_KEY = 0.18f;
static const float ADAPT_RATE = 0.1f;
static const float ADAPT_MIN = 0.1f;
static const float ADAPT_MAX = 8.0f;

// Bloom runs on a quarter sized copy and starts at four fifths of white: the
// game's scene is display referred, so only the brightest surfaces cross it.
static const float BLOOM_THRESHOLD = 0.8f;
static const float BLOOM_KNEE = 0.2f;

static const int32 LUM_SIZE = 16;
// The white point of the tone curve: the light value that renders as white. It
// is above one because the frame is scene referred - at noon the sun measures
// 3.3 times the light of a white surface, and normalising the curve at 1.0
// discarded everything from a bright wall to the sun into the last two codes of
// the backbuffer. 2.0 keeps the sun's disc on the shoulder, where it still has
// shape, and leaves the surfaces around it below the top code.
static const float TONE_WHITE = 2.0f;

static rw::Raster *s_scene;
static rw::Raster *s_bloom[2];
static rw::Raster *s_lum;
static IDirect3DSurface9 *s_lumCopy;
static int32 s_bloomWidth, s_bloomHeight;

static int32 s_width, s_height;
static uint32 s_format;
static const char *s_formatName;
static bool s_failed;

static void *s_brightShader;
static void *s_blurShader;
static void *s_averageShader;
static void *s_toneShader;

static rw::Raster *s_frame;
static D3DVIEWPORT9 s_savedViewport;
static bool s_inScene;
static float s_adapted = 1.0f;

// The probe: off unless the test bridge turns it on. It reads the resolve's own
// source back once a second, which answers the one question a picture cannot -
// whether anything in the frame is actually above 1.0 before the tone curve.
static bool s_probe;
static int32 s_probeX = -1, s_probeY = -1;

void SetProbe(bool on) {
  s_probe = on;
  LOGD(LOGCAT_RENDERER, "coral hdr: probe %d\n", on ? 1 : 0);
}
bool ProbeOn(void) { return s_probe; }
void SetProbePixel(int32 x, int32 y) {
  s_probeX = x;
  s_probeY = y;
}

// A half float, for reading the A16B16G16R16F target back. Subnormals and
// infinities are not interesting here; what matters is that a value above one
// comes back above one.
static float HalfToFloat(uint16 h) {
  uint32 sign = (h >> 15) & 1;
  uint32 exp = (h >> 10) & 0x1F;
  uint32 man = h & 0x3FF;
  float v;
  if (exp == 0)
    v = man * (1.0f / 16777216.0f);
  else if (exp == 31)
    v = man ? 0.0f : 65504.0f;
  else
    v = ldexpf(1.0f + man / 1024.0f, (int)exp - 15);
  return sign ? -v : v;
}

// The brightest value in the target and the value at a chosen pixel. Every eighth
// texel of every eighth row: this runs on a live frame, and the question is
// "what is the peak", not "what is every texel". False when it could not read the
// target back at all, which is a different answer from "the peak is 0".
static bool ProbeTarget(float exposure, bool bloom, float *outMax,
                        float *outPixel, int32 *outX, int32 *outY,
                        float *outRgb) {
  *outMax = 0.0f;
  *outPixel = 0.0f;
  outRgb[0] = outRgb[1] = outRgb[2] = 0.0f;
  if (s_scene == nil || rw::d3d::d3ddevice == nil)
    return false;
  void *surface = rw::d3d::rasterGetSurface(s_scene);
  if (surface == nil)
    return false;
  IDirect3DSurface9 *src = (IDirect3DSurface9 *)surface;
  D3DSURFACE_DESC desc;
  src->GetDesc(&desc);
  IDirect3DSurface9 *sys = nil;
  if (FAILED(rw::d3d::d3ddevice->CreateOffscreenPlainSurface(
          desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &sys, nil)) ||
      sys == nil) {
    src->Release();
    return false;
  }
  HRESULT hr = rw::d3d::d3ddevice->GetRenderTargetData(src, sys);
  src->Release();
  if (FAILED(hr)) {
    sys->Release();
    return false;
  }
  D3DLOCKED_RECT locked;
  if (FAILED(sys->LockRect(&locked, nil, D3DLOCK_READONLY))) {
    sys->Release();
    return false;
  }
  const bool isFloat = desc.Format == D3DFMT_A16B16G16R16F ||
                       desc.Format == D3DFMT_A32B32G32R32F;
  for (uint32 y = 0; y < desc.Height; y += 8) {
    const uint8 *row = (const uint8 *)locked.pBits + y * locked.Pitch;
    for (uint32 x = 0; x < desc.Width; x += 8) {
      float r = 0.0f, g = 0.0f, b = 0.0f;
      if (isFloat && desc.Format == D3DFMT_A16B16G16R16F) {
        // Three half floats per texel, red first.
        const uint16 *p = (const uint16 *)(row + x * 8);
        r = HalfToFloat(p[0]);
        g = HalfToFloat(p[1]);
        b = HalfToFloat(p[2]);
      } else if (isFloat) {
        const float *p = (const float *)(row + x * 16);
        r = p[0];
        g = p[1];
        b = p[2];
      } else {
        const uint8 *p = row + x * 4;
        r = p[2] / 255.0f;
        g = p[1] / 255.0f;
        b = p[0] / 255.0f;
      }
      float v = Max(r, Max(g, b));
      if (v > *outMax) {
        *outMax = v;
        *outX = (int32)x;
        *outY = (int32)y;
      }
      if ((int32)x == s_probeX && (int32)y == s_probeY) {
        *outPixel = v;
        outRgb[0] = r;
        outRgb[1] = g;
        outRgb[2] = b;
      }
    }
  }
  sys->UnlockRect();
  sys->Release();
  (void)exposure;
  (void)bloom;
  return true;
}

static RwIm2DVertex s_quad[4];
static RwImVertexIndex s_quadIndices[6] = {0, 1, 2, 0, 2, 3};

// ---------------------------------------------------------------------------
// Targets

static uint32 PickFormat(const char **name) {
  IDirect3DDevice9 *device = rw::d3d::d3ddevice;
  if (device == nil)
    return 0;

  static const struct {
    uint32 format;
    const char *name;
  } candidates[] = {
      {D3DFMT_A16B16G16R16F, "A16B16G16R16F, 16 bit float"},
      {D3DFMT_A32B32G32R32F, "A32B32G32R32F, 32 bit float"},
      {D3DFMT_A2R10G10B10, "A2R10G10B10, 10 bit"},
      {D3DFMT_A8R8G8B8, "A8R8G8B8, 8 bit"},
  };

  /*
   * Ask by *making one*, not by asking the driver.
   *
   * This used to be CheckDeviceFormat(D3DUSAGE_RENDERTARGET / QUERY_FILTER) and
   * on this machine every candidate came back D3DERR_NOTAVAILABLE - including
   * A8R8G8B8, which the frame itself renders into - so `found` stayed 0, HDR
   * marked itself failed, and every frame took the backbuffer path while the
   * setting said Hdr = 1. A 16x16 target answers the same question and cannot be
   * wrong about what the device will actually accept, which is the only thing
   * this function has to know.
   */
  for (int32 i = 0; i < (int32)(sizeof(candidates) / sizeof(candidates[0]));
       i++) {
    rw::Raster *probe =
        rw::d3d::rasterCreateRenderTarget(16, 16, candidates[i].format);
    if (probe != nil) {
      RwRasterDestroy(probe);
      *name = candidates[i].name;
      return candidates[i].format;
    }
    LOGD(LOGCAT_RENDERER, "coral: %s refused by the device\n",
         candidates[i].name);
  }
  return 0;
}

// A target of a format librw's own raster formats do not have, made through
// librw so it is counted and rebuilt with the rest on a device reset.
static rw::Raster *CreateTarget(int32 width, int32 height, uint32 format,
                                const char *what) {
  rw::Raster *raster = rw::d3d::rasterCreateRenderTarget(width, height, format);
  if (raster == nil)
    LOGW(LOGCAT_RENDERER, "coral: the %s target of %dx%d was refused\n", what,
         (int)width, (int)height);
  return raster;
}

static void ReleaseTargets(void) {
  if (s_bloom[0]) {
    RwRasterDestroy(s_bloom[0]);
    s_bloom[0] = nil;
  }
  if (s_bloom[1]) {
    RwRasterDestroy(s_bloom[1]);
    s_bloom[1] = nil;
  }
  if (s_lum) {
    RwRasterDestroy(s_lum);
    s_lum = nil;
  }
  if (s_lumCopy) {
    s_lumCopy->Release();
    s_lumCopy = nil;
  }
  if (s_scene) {
    RwRasterDestroy(s_scene);
    s_scene = nil;
  }
}

static bool CreateTargets(int32 width, int32 height) {
  s_scene = CreateTarget(width, height, s_format, "scene");
  if (s_scene == nil)
    return false;

  s_bloomWidth = Max(width / 4, 1);
  s_bloomHeight = Max(height / 4, 1);
  s_bloom[0] = CreateTarget(s_bloomWidth, s_bloomHeight, s_format, "bloom");
  s_bloom[1] = CreateTarget(s_bloomWidth, s_bloomHeight, s_format, "bloom");
  if (s_bloom[0] == nil || s_bloom[1] == nil)
    return false;

  // The luminance target has to reach the CPU, and D3D9 will not lock a
  // floating point surface, so this one is a plain 8 bit image.
  s_lum = CreateTarget(LUM_SIZE, LUM_SIZE, D3DFMT_A8R8G8B8, "luminance");
  if (s_lum == nil)
    return false;
  if (FAILED(rw::d3d::d3ddevice->CreateOffscreenPlainSurface(
          LUM_SIZE, LUM_SIZE, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &s_lumCopy,
          nil))) {
    LOGW(LOGCAT_RENDERER, "coral: the luminance readback could not be made\n");
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Passes

static void *CreateShader(const unsigned char *code, const char *name) {
  void *shader = rw::d3d::createPixelShader((void *)code);
  if (shader == nil)
    LOGW(LOGCAT_RENDERER, "coral: the device refused pixel shader %s\n", name);
  return shader;
}

static bool CreateShaders(void) {
  if (s_toneShader)
    return true;

#include "shaders/obj/coralHDR_Bright_PS.inc"
#include "shaders/obj/coralHDR_Blur_PS.inc"
#include "shaders/obj/coralHDR_Average_PS.inc"
#include "shaders/obj/coralHDR_Tone_PS.inc"

  s_brightShader = CreateShader(coralHDR_Bright_PS_cso, "bright");
  s_blurShader = CreateShader(coralHDR_Blur_PS_cso, "blur");
  s_averageShader = CreateShader(coralHDR_Average_PS_cso, "average");
  s_toneShader = CreateShader(coralHDR_Tone_PS_cso, "tone");

  // The second sampler is the bloom, which librw never touches, so its sampler
  // states are set once here.
  rw::d3d::setSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
  rw::d3d::setSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
  rw::d3d::setSamplerState(1, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  rw::d3d::setSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
  rw::d3d::setSamplerState(1, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);

  return s_brightShader && s_blurShader && s_averageShader && s_toneShader;
}

static void BindTarget(rw::Raster *raster, int32 width, int32 height) {
  rw::d3d::setRenderTarget(raster);

  D3DVIEWPORT9 viewport;
  viewport.X = 0;
  viewport.Y = 0;
  viewport.Width = width;
  viewport.Height = height;
  viewport.MinZ = 0.0f;
  viewport.MaxZ = 1.0f;
  rw::d3d::d3ddevice->SetViewport(&viewport);
}

static void SetShaderConstants(float param0, float param1, float param2,
                               float param3, float stepX, float stepY) {
  float params[4] = {param0, param1, param2, param3};
  float step[4] = {stepX, stepY, 0.0f, 0.0f};
  rw::d3d::d3ddevice->SetPixelShaderConstantF(10, params, 1);
  rw::d3d::d3ddevice->SetPixelShaderConstantF(11, step, 1);
}

// The reciprocal of each curve at the white point, for the tone pass. It is a
// constant of the frame, so it is computed here rather than per pixel: the
// shader has three instructions of headroom in ps_2_0 and evaluating the curve
// at a register value in it costs more than that.
static void SetCurveWhite(float white) {
  float scale[4] = {1.0f / ToneCurve::AcesWhite(white),
                    1.0f / ToneCurve::ReinhardWhite(white), 0.0f, 0.0f};
  rw::d3d::d3ddevice->SetPixelShaderConstantF(12, scale, 1);
}

// The quad always covers the frame the camera is rendering, whatever the
// target's pixel size is: librw builds the 2D transform from the camera's own
// raster, and the viewport is what turns that into the smaller target.
static void DrawQuad(void *pixelShader) {
  float z = RwIm2DGetNearScreenZ();
  static const float corner[4][2] = {{0.0f, 0.0f},
                                     {0.0f, 1.0f},
                                     {1.0f, 1.0f},
                                     {1.0f, 0.0f}};
  for (int32 i = 0; i < 4; i++) {
    RwIm2DVertexSetScreenX(&s_quad[i], corner[i][0] * s_width);
    RwIm2DVertexSetScreenY(&s_quad[i], corner[i][1] * s_height);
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

static void BindSource(rw::Raster *raster) {
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, raster);
}

static void BindBloom(rw::Raster *raster) {
  rw::d3d::setRasterStage(1, raster);
}

static void QuadsState(void) {
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDZERO);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
}

// Back to the states the rest of the frame expects, the same set CPostFX
// leaves behind after its overlay.
static void RestoreQuadsState(void) {
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLBACK);
}

// The average of the 16x16 luminance target, read back over the bus. Only the
// adaptation asks for it, so this cost is behind Adapt.
static bool ReadAverage(float *average) {
  if (s_lum == nil || s_lumCopy == nil)
    return false;

  BindTarget(s_lum, LUM_SIZE, LUM_SIZE);
  BindSource(s_scene);
  SetShaderConstants(1.0f, 0.0f, 0.0f, 0.0f, 1.0f / (LUM_SIZE * 4),
                     1.0f / (LUM_SIZE * 4));
  DrawQuad(s_averageShader);

  // The luminance target has to reach the CPU, and D3D9 will not lock a
  // floating point surface, so this one is a plain 8 bit image whose level 0
  // surface librw hands over for the copy.
  IDirect3DSurface9 *target =
      (IDirect3DSurface9 *)rw::d3d::rasterGetSurface(s_lum);
  if (target == nil)
    return false;
  HRESULT result = rw::d3d::d3ddevice->GetRenderTargetData(target, s_lumCopy);
  target->Release();
  if (FAILED(result))
    return false;

  D3DLOCKED_RECT locked;
  if (FAILED(s_lumCopy->LockRect(&locked, nil, D3DLOCK_READONLY)))
    return false;

  // A8R8G8B8, so the first byte of a pixel is one of the channels; the pass
  // writes the same luminance into all three.
  uint32 total = 0;
  for (int32 y = 0; y < LUM_SIZE; y++) {
    const uint8 *row = (const uint8 *)locked.pBits + y * locked.Pitch;
    for (int32 x = 0; x < LUM_SIZE; x++)
      total += row[x * 4];
  }
  s_lumCopy->UnlockRect();

  *average = (float)total / (LUM_SIZE * LUM_SIZE) / 255.0f;
  return true;
}

// ---------------------------------------------------------------------------
// Frame

static bool EnsureReady(int32 width, int32 height) {
  if (s_failed || width <= 0 || height <= 0)
    return false;

  if (s_scene && (s_width != width || s_height != height))
    ReleaseTargets();
  s_width = width;
  s_height = height;
  if (s_scene)
    return true;

  if (s_format == 0) {
    // Called before the D3D device exists is not a failure, it is early.
    if (rw::d3d::d3ddevice == nil)
      return false;
    s_format = PickFormat(&s_formatName);
    if (s_format == 0) {
      s_failed = true;
      LOGW(LOGCAT_RENDERER,
           "coral: this device has no filtered render target for the frame, "
           "HDR stays off\n");
      return false;
    }
    // What the resolve actually got, once, for the log.
    LOGI(LOGCAT_RENDERER, "coral: HDR target %s\n", s_formatName);
  }

  if (!CreateShaders()) {
    s_failed = true;
    return false;
  }
  if (!CreateTargets(width, height)) {
    ReleaseTargets();
    s_failed = true;
    return false;
  }

  s_adapted = 1.0f;
  return true;
}

bool Init(int w, int h) {
  // The file is read by re3.cpp, which owns revc.toml. Reading it here failed -
  // the settings are not loaded at this call site - and turned the shipped
  // default into 0, so the caller's value is the one that counts.
  if (Hdr == 0)
    return false;
  return EnsureReady(w, h);
}

void Shutdown(void) {
  ReleaseTargets();

  if (s_brightShader) {
    rw::d3d::destroyPixelShader(s_brightShader);
    s_brightShader = nil;
  }
  if (s_blurShader) {
    rw::d3d::destroyPixelShader(s_blurShader);
    s_blurShader = nil;
  }
  if (s_averageShader) {
    rw::d3d::destroyPixelShader(s_averageShader);
    s_averageShader = nil;
  }
  if (s_toneShader) {
    rw::d3d::destroyPixelShader(s_toneShader);
    s_toneShader = nil;
  }

  s_inScene = false;
  s_frame = nil;
  s_failed = false;
  s_format = 0;
  s_formatName = nil;
}

void Resize(int w, int h) {
  if (w <= 0 || h <= 0)
    return;
  if (w == s_width && h == s_height)
    return;
  s_width = w;
  s_height = h;
  ReleaseTargets();
}

void SetEnabled(bool on) {
  Hdr = on ? 1 : 0;
  if (!on && !s_inScene && s_scene)
    ReleaseTargets();
}

bool Enabled(void) { return Hdr != 0 && !s_failed; }

void BeginScene(RwCamera *cam) {
  // HDR is Coral's own output stage, so it only exists while Coral is shading
  // the world. Keyed on [Coral] Hdr alone, a Coral-off frame with Hdr left on
  // went through the float target and the tone curve anyway: the sky came out
  // pure black and the whole picture was tone mapped twice, which looks like a
  // renderer bug in whichever install happened to have the key set. Same shape
  // as the AO gate - one selector, not two.
  if (!Coral::WantsWorld())
    return;
  {
    static int logged;
    if (logged < 3) {
      LOGD(LOGCAT_RENDERER, "coral hdr: begin Hdr=%d cam=%p inScene=%d\n",
           (int)Hdr, (void *)cam, (int)s_inScene);
      logged++;
    }
  }
  if (cam == nil || s_inScene)
    return;

  if (Hdr == 0) {
    // Off is off: the target does not stay in video memory while it is unused.
    if (s_scene)
      ReleaseTargets();
    return;
  }

  rw::Raster *frame = RwCameraGetRaster(cam);
  if (frame == nil || !EnsureReady(frame->width, frame->height)) {
    // A silent failure here leaves the frame on the backbuffer, so the picture
    // looks normal and the resolve never runs. Say so, with the reason.
    static uint32 lastLog;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastLog >= 2000) {
      lastLog = now;
      LOGW(LOGCAT_RENDERER,
           "coral hdr: no target this frame (frame %p %dx%d, failed %d)\n",
           (void *)frame, frame ? (int)frame->width : 0,
           frame ? (int)frame->height : 0, s_failed ? 1 : 0);
    }
    return;
  }

  // The camera update bound the frame's own target; it is where the resolve
  // has to put the picture back.
  s_frame = frame;
  rw::d3d::d3ddevice->GetViewport(&s_savedViewport);

  BindTarget(s_scene, s_width, s_height);
  // The frame's own clear went to the backbuffer before this call, so the
  // target starts black; what the game draws over it (the sky, the menu
  // background) covers it.
  rw::d3d::d3ddevice->Clear(0, nil, D3DCLEAR_TARGET,
                            D3DCOLOR_RGBA(0, 0, 0, 255), 0.0f, 0);

  s_inScene = true;
}

void RebindScene(void) {
  if (!s_inScene || s_scene == nil)
    return;
  BindTarget(s_scene, s_width, s_height);
}

void EndScene(void) {
  if (!s_inScene)
    return;
  s_inScene = false;

  // What the device was drawing into at the end of the scene, before this
  // function rebinds anything: if it is not the HDR target, something re-entered
  // the camera inside the scene and part of the frame went to the backbuffer.
  // The number is worth having in the log rather than in a black picture.
  IDirect3DSurface9 *rtAtEnd = nil;
  if (rw::d3d::d3ddevice != nil)
    rw::d3d::d3ddevice->GetRenderTarget(0, &rtAtEnd);
  void *sceneSurf = rw::d3d::rasterGetSurface(s_scene);
  if (rtAtEnd != nil && sceneSurf != nil &&
      (void *)rtAtEnd != sceneSurf) {
    static uint32 lastWarn;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastWarn >= 1000) {
      lastWarn = now;
      LOGW(LOGCAT_RENDERER,
           "coral hdr: the scene ended on the wrong target (%p, scene %p) - "
           "something re-entered the camera and the frame was split\n",
           (void *)rtAtEnd, sceneSurf);
    }
  }

  QuadsState();

  float exposure = Exposure;
  if (Adapt) {
    float average = 0.0f;
    if (ReadAverage(&average)) {
      float target = ADAPT_KEY / Max(average, 0.002f);
      target = Min(Max(target, ADAPT_MIN), ADAPT_MAX);
      s_adapted += (target - s_adapted) * ADAPT_RATE;
    }
    exposure *= s_adapted;
  }

  bool bloom = Bloom > 0.0f && s_bloom[0] && s_bloom[1];
  if (s_probe) {
    static uint32 lastBloomLog;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastBloomLog >= 2000) {
      lastBloomLog = now;
      LOGD(LOGCAT_RENDERER,
           "coral hdr bloom: on %d (Bloom %.2f) targets %p %p %dx%d shaders "
           "bright %p blur %p threshold %.2f knee %.2f\n",
           bloom ? 1 : 0, Bloom, (void *)s_bloom[0], (void *)s_bloom[1],
           (int)s_bloomWidth, (int)s_bloomHeight, s_brightShader, s_blurShader,
           BLOOM_THRESHOLD, BLOOM_KNEE);
    }
  }
  if (bloom) {
    // Downsample, threshold, then one blur axis per draw.
    BindTarget(s_bloom[0], s_bloomWidth, s_bloomHeight);
    BindSource(s_scene);
    // The taps are on the *source* grid: this is a downsample of the full
    // resolution target, so half a bloom texel is four source texels. Handing it
    // the bloom texel size made every tap sample four texels away from its
    // neighbour's, which is a blur, not a downsample.
    SetShaderConstants(BLOOM_THRESHOLD, BLOOM_KNEE, 0.0f, 0.0f,
                       1.0f / s_width, 1.0f / s_height);
    DrawQuad(s_brightShader);

    BindTarget(s_bloom[1], s_bloomWidth, s_bloomHeight);
    BindSource(s_bloom[0]);
    SetShaderConstants(0.0f, 0.0f, 0.0f, 0.0f, 1.0f / s_bloomWidth, 0.0f);
    DrawQuad(s_blurShader);

    BindTarget(s_bloom[0], s_bloomWidth, s_bloomHeight);
    BindSource(s_bloom[1]);
    SetShaderConstants(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f / s_bloomHeight);
    DrawQuad(s_blurShader);
  }

  // The resolve itself: the whole frame, onto the target the camera was using.
  rw::d3d::setRenderTarget(s_frame);
  s_frame = nil;
  rw::d3d::d3ddevice->SetViewport(&s_savedViewport);

  BindSource(s_scene);
  BindBloom(bloom ? s_bloom[0] : nil);
  SetShaderConstants(exposure, bloom ? Bloom : 0.0f, (float)ToneMap,
                     TONE_WHITE, 1.0f / s_width, 1.0f / s_height);
  SetCurveWhite(TONE_WHITE);
  DrawQuad(s_toneShader);

  BindSource(nil);
  BindBloom(nil);
  RestoreQuadsState();

  // The probe last, because the source it reads is only readable once it is not
  // the bound render target: GetRenderTargetData refuses the current one. The
  // resolve has not touched s_scene, so the numbers are the ones the curve saw.
  {
    static uint32 lastProbe;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastProbe >= 1000) {
      lastProbe = now;
      if (s_probe) {
        float peak = 0.0f, pixel = 0.0f;
        int32 px = -1, py = -1;
        float rgb[3];
        bool ok = ProbeTarget(exposure, bloom, &peak, &pixel, &px, &py, rgb);
        LOGD(LOGCAT_RENDERER,
             "coral hdr: target max %.3f at %d %d  emitter pixel %.3f"
             " (rgb %.3f %.3f %.3f)  exposure "
             "%.3f  tonemap %d  bloom %.2f  scene %p sceneEnd %p%s\n",
             peak, px, py, pixel, rgb[0], rgb[1], rgb[2], exposure, (int32)ToneMap,
             bloom ? Bloom : 0.0f, sceneSurf, (void *)rtAtEnd,
             ok ? "" : "  (no readback)");
      } else {
        LOGD(LOGCAT_RENDERER, "coral hdr: end, probe off\n");
      }
    }
  }
  if (rtAtEnd != nil)
    rtAtEnd->Release();
  if (sceneSurf != nil)
    ((IDirect3DSurface9 *)sceneSurf)->Release();
}

} // namespace CoralHDR

#elif defined(RW_D3D12)

// The Direct3D 12 half: the target, the bloom and the resolve live in the
// backend (librw d3d12/d3d12coral.cpp), because they are resources and passes,
// not tuning. This side owns the numbers and the frame markers.
namespace CoralHDR {

static bool s_inScene;

bool Init(int w, int h) {
  (void)w;
  (void)h;
  ReadSettings();
  s_inScene = false;
  return Hdr != 0;
}

void Shutdown(void) { s_inScene = false; }
void Resize(int w, int h) {
  (void)w;
  (void)h;
}
void SetEnabled(bool on) { Hdr = on ? 1 : 0; }
bool Enabled(void) { return Hdr != 0; }

void BeginScene(RwCamera *cam) {
  // Every frame goes through the floating point target (the backend binds it at
  // frame begin); this call is the frame's marker. The resolve is published at
  // EndScene: the tone curve when HDR is on, a plain copy when it is off.
  if (cam == nil)
    return;
  s_inScene = true;
}

void EndScene(void) {
  if (!s_inScene)
    return;
  s_inScene = false;
  if (Hdr != 0)
    rw::d3d12::hdrEndScene(Exposure, Bloom, (int32)ToneMap, 2.0f);
  else
    // -1 is the copy: the scene is already display encoded, so the resolve
    // passes it through untouched.
    rw::d3d12::hdrEndScene(1.0f, 0.0f, -1, 2.0f);
}

// Nothing to re-assert: the device binds the scene target at frame begin and
// the shadow pass restores that same handle, which the device log checks.
void RebindScene(void) {}

// The pixel probe reads the resolve's source back on Direct3D 9; this backend's
// resolve is a pass of its own, so the switch is kept inert rather than lying.
void SetProbe(bool on) { (void)on; }
bool ProbeOn(void) { return false; }
void SetProbePixel(int32 x, int32 y) {
  (void)x;
  (void)y;
}

} // namespace CoralHDR

#elif defined(RW_VULKAN)

// The Vulkan half, modelled on the Direct3D 12 one: the float target, the scene
// and resolve passes and their image layouts live in the backend
// (librw src/vk/vkdevice.cpp), because they are resources and passes, not
// tuning. This side owns the numbers and the frame markers.
//
// One thing does differ from Direct3D 12, and it is why BeginScene is not a
// marker here. Vulkan opens a pass on the first command that touches an image,
// not at the camera update, so the backend cannot bind a float target at frame
// begin: it binds it when this call says the scene starts, and until then the
// frame is on the swap chain image exactly as a non-HDR frame is. Everything
// between BeginScene and EndScene is drawn into R16G16B16A16_SFLOAT and
// resolved; everything after EndScene is display space.
namespace CoralHDR {

static bool s_inScene;
static bool s_firstReport = true;

bool Init(int w, int h) {
  (void)w;
  (void)h;
  ReadSettings();
  s_inScene = false;
  bool on = Hdr != 0 && rw::vulkan::hdrAvailable() != 0;
  if (s_firstReport) {
    s_firstReport = false;
    LOGD(LOGCAT_RENDERER,
         "coral hdr: vulkan %s ([Coral] Hdr = %d, exposure %.2f, tonemap %d, "
         "bloom %.2f; no bloom and no eye adaptation on this backend)\n",
         on ? "float frame" : "frame left alone", (int32)Hdr, Exposure,
         (int32)ToneMap, Bloom);
  }
  return on;
}

void Shutdown(void) { s_inScene = false; }

// The target is rebuilt with the swap chain, so the backend only has to be told
// that the size the frame wants has changed.
void Resize(int w, int h) {
  (void)w;
  (void)h;
  rw::vulkan::hdrResize();
}

void SetEnabled(bool on) { Hdr = on ? 1 : 0; }

// The setting *and* a backend that has a target: with the switch on and no
// float target the coral shaders would write linear values into the LDR swap
// chain image, and the frame would come out washed out - a symptom that looks
// like a material bug and is not one.
bool Enabled(void) { return Hdr != 0 && rw::vulkan::hdrAvailable() != 0; }

void BeginScene(RwCamera *cam) {
  if (cam == 0)
    return;
  if (!Enabled())
    return;
  // A frame whose target could not be made stays on the swap chain image and
  // EndScene then has nothing of ours to resolve.
  if (!rw::vulkan::hdrBeginScene())
    return;
  s_inScene = true;
}

void EndScene(void) {
  if (!s_inScene)
    return;
  s_inScene = false;
  rw::vulkan::HdrParams params;
  params.exposure = Exposure;
  params.bloom = Bloom;
  params.toneMap = (int32)ToneMap;
  // The same white point the Direct3D 12 branch publishes: the curves are
  // normalised where the output reaches one, and Coral's target is scene
  // referred, so a white surface sits below it.
  params.white = 2.0f;
  rw::vulkan::hdrEndScene(&params);
}

// Nothing to re-assert. The hole the Direct3D 9 branch exists for is that its
// camera update binds the backbuffer; this backend picks the target per camera
// in beginUpdate and opens the pass on the next draw, so a pass that re-enters
// the scene camera - CoralShadow does, after drawing the sun map - reopens the
// float pass by itself. The one case that could go wrong is a re-entry that
// leaves the scene pass open, and that is the same pass, not the backbuffer.
void RebindScene(void) {}

// The resolve is a pass of its own, so there is no CPU readable source to
// probe: the switch is kept inert rather than lying about it.
void SetProbe(bool on) { (void)on; }
bool ProbeOn(void) { return false; }
void SetProbePixel(int32 x, int32 y) {
  (void)x;
  (void)y;
}

} // namespace CoralHDR

#else // neither backend

// These builds keep the switches and the settings so the menu and revc.toml
// still read the same, and say once why the frame does not change.
namespace CoralHDR {

static bool s_said;

bool Init(int w, int h) {
  (void)w;
  (void)h;
  ReadSettings();
  if (!s_said) {
    s_said = true;
    LOGW(LOGCAT_RENDERER, "coral: HDR needs the D3D9 or D3D12 backend, the "
                          "frame is left alone on this one\n");
  }
  return false;
}

void Shutdown(void) {}
void Resize(int w, int h) {
  (void)w;
  (void)h;
}
void SetEnabled(bool on) { Hdr = on ? 1 : 0; }
bool Enabled(void) { return false; }
void BeginScene(RwCamera *cam) { (void)cam; }
void EndScene(void) {}
// The frame is not drawn into a target of ours, so there is nothing to rebind
// after another pass, and nothing to probe: the switches still read and write,
// which is what the menu and the bridge need.
void RebindScene(void) {}
void SetProbe(bool on) { (void)on; }
bool ProbeOn(void) { return false; }
void SetProbePixel(int32 x, int32 y) {
  (void)x;
  (void)y;
}

} // namespace CoralHDR

#endif // backend
