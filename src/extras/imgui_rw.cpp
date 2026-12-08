#include "common.h"

#include "imgui.h"
#include "imgui_rw.h"

#ifdef _WIN32
#include <windows.h>

// ImGui copies and pastes through these; without them ctrl+v did nothing.
static char s_clipboard[4096];

static const char *GetClipboardText(void *) {
  s_clipboard[0] = '\0';
  if (!OpenClipboard(nil))
    return s_clipboard;

  HANDLE handle = GetClipboardData(CF_UNICODETEXT);
  if (handle != nil) {
    const wchar_t *wide = (const wchar_t *)GlobalLock(handle);
    if (wide != nil) {
      WideCharToMultiByte(CP_UTF8, 0, wide, -1, s_clipboard,
                          sizeof(s_clipboard), nil, nil);
      GlobalUnlock(handle);
    }
  }
  CloseClipboard();
  return s_clipboard;
}

static void SetClipboardText(void *, const char *text) {
  if (!OpenClipboard(nil))
    return;

  EmptyClipboard();
  wchar_t wide[4096];
  int length =
      MultiByteToWideChar(CP_UTF8, 0, text ? text : "", -1, wide, 4096);
  if (length > 0) {
    HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, length * sizeof(wchar_t));
    if (handle != nil) {
      void *dest = GlobalLock(handle);
      if (dest != nil) {
        memcpy(dest, wide, length * sizeof(wchar_t));
        GlobalUnlock(handle);
        SetClipboardData(CF_UNICODETEXT, handle);
      }
    }
  }
  CloseClipboard();
}
#endif

static RwTexture *g_fontTexture;
static RwIm2DVertex *g_vertices;
static int g_vertexCount;

static void CreateFontTexture(void) {
  ImGuiIO &io = ImGui::GetIO();
  unsigned char *pixels;
  int width, height;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

  RwImage *image = RwImageCreate(width, height, 32);
  RwImageAllocatePixels(image);
  for (int y = 0; y < height; y++)
    memcpy(RwImageGetPixels(image) + RwImageGetStride(image) * y,
           pixels + width * 4 * y, width * 4);

  RwInt32 w, h, d, flags;
  RwImageFindRasterFormat(image, rwRASTERTYPETEXTURE, &w, &h, &d, &flags);
  RwRaster *raster = RwRasterCreate(w, h, d, flags);
  raster = RwRasterSetFromImage(raster, image);
  RwImageDestroy(image);

  g_fontTexture = RwTextureCreate(raster);
  RwTextureSetFilterMode(g_fontTexture, rwFILTERLINEAR);

  io.Fonts->SetTexID((ImTextureID)(intptr_t)g_fontTexture);
}

void ImGuiRW_Init(void) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();

  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = nil;
  io.LogFilename = nil;
  io.BackendPlatformName = "reVC";
  io.BackendRendererName = "librw";
  // The game hides the system cursor, so let ImGui draw one where it thinks
  // the mouse is.
  io.MouseDrawCursor = true;

#ifdef _WIN32
  io.GetClipboardTextFn = GetClipboardText;
  io.SetClipboardTextFn = SetClipboardText;
  io.ClipboardUserData = nil;
#endif

  // The game runs at 1440p and up, the 13 px default font is unreadable.
  ImFontConfig font;
  font.SizePixels = 26.0f;
  io.Fonts->AddFontDefault(&font);

  ImGui::StyleColorsDark();
  ImGuiStyle &style = ImGui::GetStyle();
  style.WindowRounding = 4.0f;
  style.FrameRounding = 2.0f;
  style.ScrollbarSize = 22.0f;
  style.GrabMinSize = 14.0f;
}

void ImGuiRW_Shutdown(void) {
  if (ImGui::GetCurrentContext() != nil)
    ImGui::DestroyContext();
  if (g_fontTexture) {
    // The texture owns its raster and destroys it: destroying the raster
    // again here freed it twice, which crashed on exit once the freed block
    // had been reused.
    RwTextureDestroy(g_fontTexture);
    g_fontTexture = nil;
  }
}

void ImGuiRW_NewFrame(float deltaTime, float width, float height, float mouseX,
                      float mouseY, bool leftDown, bool rightDown,
                      bool middleDown, float wheel) {
  if (g_fontTexture == nil)
    CreateFontTexture();

  ImGuiIO &io = ImGui::GetIO();
  io.DisplaySize = ImVec2(width, height);
  io.DeltaTime = deltaTime > 0.0f ? deltaTime : 1.0f / 60.0f;
  io.MousePos = ImVec2(mouseX, mouseY);
  io.MouseDown[0] = leftDown;
  io.MouseDown[1] = rightDown;
  io.MouseDown[2] = middleDown;
  io.MouseWheel = wheel;

  ImGui::NewFrame();
}

void ImGuiRW_RenderDrawData(ImDrawData *drawData) {
  if (drawData == nil || drawData->TotalVtxCount == 0)
    return;

  ImGuiIO &io = ImGui::GetIO();
  if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f)
    return;

  if (g_vertexCount < drawData->TotalVtxCount) {
    if (g_vertices)
      free(g_vertices);
    g_vertexCount = drawData->TotalVtxCount + 2000;
    g_vertices = (RwIm2DVertex *)malloc(sizeof(RwIm2DVertex) * g_vertexCount);
  }

  RwCamera *cam = RwCameraGetCurrentCamera();
  float nearClip = RwCameraGetNearClipPlane(cam);
  float recipZ = 1.0f / nearClip;
  float nearScreenZ = RwIm2DGetNearScreenZ();

  RwIm2DVertex *vert = g_vertices;
  for (int n = 0; n < drawData->CmdListsCount; n++) {
    const ImDrawList *list = drawData->CmdLists[n];
    for (int i = 0; i < list->VtxBuffer.Size; i++) {
      const ImDrawVert &v = list->VtxBuffer.Data[i];
      RwIm2DVertexSetScreenX(&vert[i], v.pos.x);
      RwIm2DVertexSetScreenY(&vert[i], v.pos.y);
      RwIm2DVertexSetScreenZ(&vert[i], nearScreenZ);
      RwIm2DVertexSetCameraZ(&vert[i], nearClip);
      RwIm2DVertexSetRecipCameraZ(&vert[i], recipZ);
      RwIm2DVertexSetIntRGBA(&vert[i], v.col & 0xFF, (v.col >> 8) & 0xFF,
                             (v.col >> 16) & 0xFF, (v.col >> 24) & 0xFF);
      RwIm2DVertexSetU(&vert[i], v.uv.x, recipZ);
      RwIm2DVertexSetV(&vert[i], v.uv.y, recipZ);
    }
    vert += list->VtxBuffer.Size;
  }

  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
  RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSU, (void *)rwTEXTUREADDRESSCLAMP);
  RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSV, (void *)rwTEXTUREADDRESSCLAMP);

  RwIm2DVertex *base = g_vertices;
  for (int n = 0; n < drawData->CmdListsCount; n++) {
    const ImDrawList *list = drawData->CmdLists[n];
    int indexOffset = 0;
    for (int c = 0; c < list->CmdBuffer.Size; c++) {
      const ImDrawCmd *cmd = &list->CmdBuffer[c];
      if (cmd->UserCallback) {
        cmd->UserCallback(list, cmd);
      } else {
        RwTexture *texture = (RwTexture *)(intptr_t)cmd->GetTexID();
        RwRenderStateSet(rwRENDERSTATETEXTURERASTER,
                         texture ? RwTextureGetRaster(texture) : nil);
        RwIm2DRenderIndexedPrimitive(
            rwPRIMTYPETRILIST, base, list->VtxBuffer.Size,
            (RwImVertexIndex *)list->IdxBuffer.Data + indexOffset,
            cmd->ElemCount);
      }
      indexOffset += cmd->ElemCount;
    }
    base += list->VtxBuffer.Size;
  }

  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
}
