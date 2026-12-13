#include "common.h"
#if defined DETECT_JOYSTICK_MENU && defined XINPUT
#include <windows.h>
#include <xinput.h>
#if !defined(PSAPI_VERSION) || (PSAPI_VERSION > 1)
#pragma comment(lib, "Xinput9_1_0.lib")
#else
#pragma comment(lib, "Xinput.lib")
#endif
#endif
#include "Camera.h"
#include "CarCtrl.h"
#include "Collision.h"
#include "ControllerConfig.h"
#include "DMAudio.h"
#include "FileLoader.h"
#include "Font.h"
#include "Frontend.h"
#include "GenericGameStorage.h"
#include "IniFile.h"
#include "interp.h"
#include "LodGen.h"
#include "MBlur.h"
#include "Timecycle.h"
#include "ModLoader.h"
#include "Language.h"
#include "ModelInfo.h"
#include "PCSave.h"
#include "Pad.h"
#include "Population.h"
#include "Renderer.h"
#include "RwHelper.h"
#include "ScriptManager.h"
#include "Streaming.h"
#include "Text.h"
#include "TrueTypeFont.h"
#include "crossplatform.h"
#include "coral.h"
#include "pipes.h"
#include "main.h"
#include "platform.h"
#include "postfx.h"

// Menu screens array is at the bottom of the file.

#ifdef PC_MENU

#ifdef CUSTOM_FRONTEND_OPTIONS

#if defined(IMPROVED_VIDEOMODE) && !defined(GTA_HANDHELD)
#define VIDEOMODE_SELECTOR                                                     \
  MENUACTION_CFO_SELECT, "FEM_SCF",                                            \
      {new CCFOSelect((int8 *)&FrontEndMenuManager.m_nPrefsWindowed,           \
                      "VideoMode", "Windowed", screenModes, 3, true,           \
                      ScreenModeAfterChange, true)},                           \
      0, 0, MENUALIGN_LEFT,
#else
#define VIDEOMODE_SELECTOR
#endif

#ifdef MULTISAMPLING
#define MULTISAMPLING_SELECTOR                                                 \
  MENUACTION_CFO_DYNAMIC, "FED_AAS",                                           \
      {new CCFODynamic((int8 *)&FrontEndMenuManager.m_nPrefsMSAALevel,         \
                       "Graphics", "MultiSampling", MultiSamplingDraw,         \
                       MultiSamplingButtonPress)},                             \
      0, 0, MENUALIGN_LEFT,
#else
#define MULTISAMPLING_SELECTOR
#endif

#ifdef CUTSCENE_BORDERS_SWITCH
#define CUTSCENE_BORDERS_TOGGLE                                                \
  MENUACTION_CFO_SELECT, "FEM_CSB",                                            \
      {new CCFOSelect((int8 *)&FrontEndMenuManager.m_PrefsCutsceneBorders,     \
                      "Display", "CutsceneBorders", off_on, 2, false)},        \
      0, 0, MENUALIGN_LEFT,
#else
#define CUTSCENE_BORDERS_TOGGLE
#endif

#ifdef FREE_CAM
#define FREE_CAM_TOGGLE                                                        \
  MENUACTION_CFO_SELECT, "FEC_FRC",                                            \
      {new CCFOSelect((int8 *)&TheCamera.bFreeCam, "Display", "FreeCam",       \
                      off_on, 2, false)},                                      \
      0, 0, MENUALIGN_LEFT,
#else
#define FREE_CAM_TOGGLE
#endif

#ifdef PS2_ALPHA_TEST
#define DUALPASS_SELECTOR                                                      \
  MENUACTION_CFO_SELECT, "FEM_2PR",                                            \
      {new CCFOSelect((int8 *)&gPS2alphaTest, "Graphics", "PS2AlphaTest",      \
                      off_on, 2, false)},                                      \
      0, 0, MENUALIGN_LEFT,
#else
#define DUALPASS_SELECTOR
#endif

#ifdef PED_CAR_DENSITY_SLIDERS
// 0.2f - 3.4f makes it possible to have 1.0f somewhere inbetween
#define DENSITY_SLIDERS                                                        \
  MENUACTION_CFO_SLIDER, "FEM_PED",                                            \
      {new CCFOSlider(&CIniFile::PedNumberMultiplier, "Display", "PedDensity", \
                      0.2f, 3.4f, PedDensityChange)},                          \
      0, 0, MENUALIGN_LEFT, MENUACTION_CFO_SLIDER, "FEM_CAR",                  \
      {new CCFOSlider(&CIniFile::CarNumberMultiplier, "Display", "CarDensity", \
                      0.2f, 3.4f, CarDensityChange)},                          \
      0, 0, MENUALIGN_LEFT,
#else
#define DENSITY_SLIDERS
#endif

#ifdef EXTENDED_COLOURFILTER
#define POSTFX_SELECTORS                                                       \
  MENUACTION_CFO_SELECT, "FED_CLF",                                            \
      {new CCFOSelect((int8 *)&CPostFX::EffectSwitch, "Graphics",              \
                      "ColourFilter", filterNames, ARRAY_SIZE(filterNames),    \
                      false)},                                                 \
      0, 0, MENUALIGN_LEFT, MENUACTION_CFO_SELECT, "FED_MBL",                  \
      {new CCFOSelect((int8 *)&CPostFX::MotionBlurOn, "Graphics",              \
                      "MotionBlur", off_on, 2, false)},                        \
      0, 0, MENUALIGN_LEFT,
#else
#define POSTFX_SELECTORS
#endif

#ifdef INVERT_LOOK_FOR_PAD
#define INVERT_PAD_SELECTOR                                                    \
  MENUACTION_CFO_SELECT, "FEC_ILU",                                            \
      {new CCFOSelect((int8 *)&CPad::bInvertLook4Pad, "Controller",            \
                      "InvertPad", off_on, 2, false)},                         \
      0, 0, MENUALIGN_LEFT,
#else
#define INVERT_PAD_SELECTOR
#endif

#ifdef GAMEPAD_MENU
#define SELECT_CONTROLLER_TYPE                                                 \
  MENUACTION_CFO_SELECT, "FEC_TYP",                                            \
      {new CCFOSelect((int8 *)&FrontEndMenuManager.m_PrefsControllerType,      \
                      "Controller", "Type", controllerTypes,                   \
                      ARRAY_SIZE(controllerTypes), false,                      \
                      ControllerTypeAfterChange)},                             \
      0, 0, MENUALIGN_LEFT,
#else
#define SELECT_CONTROLLER_TYPE
#endif

const char *filterNames[] = {"FEM_NON", "FEM_SIM", "FEM_NRM", "FEM_MOB"};
const char *off_on[] = {"FEM_OFF", "FEM_ON"};

// The two rows of the text font. The source says where its file comes from; the
// style says which renderer draws the text, and the bitmap one is only a choice
// for a language that has a bitmap font this install can draw.
const char *fontSourceNames[CTrueTypeFonts::SOURCES] = {"FEM_BUN", "FEM_SYS",
                                                       "FEM_AUT"};

static wchar *FontSourceDraw(bool *, bool) {
  return TheText.Get(fontSourceNames[CTrueTypeFonts::Source()]);
}

static void FontSourcePress(int8 action) {
  if (action != FEOPTION_ACTION_LEFT && action != FEOPTION_ACTION_RIGHT &&
      action != FEOPTION_ACTION_SELECT)
    return;
  const int step = action == FEOPTION_ACTION_LEFT ? -1 : 1;
  int source = CTrueTypeFonts::Source() + step;
  if (source < 0)
    source = CTrueTypeFonts::SOURCES - 1;
  if (source >= CTrueTypeFonts::SOURCES)
    source = 0;
  CTrueTypeFonts::SetSource(source);
  FrontEndMenuManager.SaveSettings();
}

// The value of the style row, greyed out when there is nothing to switch to:
// the language has no bitmap font, so the text font stays.
static wchar *FontStyleDraw(bool *disabled, bool) {
  const bool bitmap = CTrueTypeFonts::Renderer() == CTrueTypeFonts::RENDER_BITMAP;
  if (!CFont::BitmapFontUsable() && !bitmap)
    *disabled = true;
  return TheText.Get(bitmap ? "FEM_BMP" : "FEM_TTF");
}

static void FontStylePress(int8 action) {
  const int wanted = action == FEOPTION_ACTION_LEFT ||
                             action == FEOPTION_ACTION_RIGHT ||
                             action == FEOPTION_ACTION_SELECT
                         ? (CTrueTypeFonts::Renderer() ==
                                    CTrueTypeFonts::RENDER_TRUETYPE
                                ? CTrueTypeFonts::RENDER_BITMAP
                                : CTrueTypeFonts::RENDER_TRUETYPE)
                         : CTrueTypeFonts::Renderer();
  // A language with no bitmap font of its own cannot be drawn with one, and the
  // row does not change: the helper line of the page says why.
  if (wanted == CTrueTypeFonts::RENDER_BITMAP && !CFont::BitmapFontUsable())
    return;
  CTrueTypeFonts::SetRenderer(wanted);
  FrontEndMenuManager.SaveSettings();
}

// The row of the graphics page that chooses the renderer, for the helper line
// of the page. It is looked for by its key: the page is a table of entries and
// the row moves when a build has more or fewer of them.
int FontStyleRowIndex(void) {
  CMenuScreenCustom &screen = aScreens[MENUPAGE_GRAPHICS_SETTINGS];
  for (int i = 0; i < NUM_MENUROWS; i++) {
    if (screen.m_aEntries[i].m_Action == MENUACTION_NOTHING)
      break;
    if (strncmp(screen.m_aEntries[i].m_EntryName, "FED_FNT",
                sizeof(screen.m_aEntries[i].m_EntryName)) == 0)
      return i;
  }
  return -1;
}

void RestoreDefGraphics(int8 action) {
  if (action != FEOPTION_ACTION_SELECT)
    return;

#ifdef PS2_ALPHA_TEST
  gPS2alphaTest = false;
#endif
#ifdef MULTISAMPLING
  FrontEndMenuManager.m_nPrefsMSAALevel =
      FrontEndMenuManager.m_nDisplayMSAALevel = 0;
#endif
#ifdef GRAPHICS_MENU_OPTIONS // otherwise Frontend will handle those
  FrontEndMenuManager.m_PrefsVsyncDisp = true;
#ifdef LEGACY_MENU_OPTIONS
  FrontEndMenuManager.m_PrefsVsync = true;
#endif
  FrontEndMenuManager.m_PrefsUseWideScreen = false;
  FrontEndMenuManager.m_nDisplayVideoMode =
      FrontEndMenuManager.m_nPrefsVideoMode;
  CMBlur::BlurOn = false;
  FrontEndMenuManager.SaveSettings();
#endif
}

void RestoreDefDisplay(int8 action) {
  if (action != FEOPTION_ACTION_SELECT)
    return;

#ifdef CUTSCENE_BORDERS_SWITCH
  FrontEndMenuManager.m_PrefsCutsceneBorders = true;
#endif
#ifdef FREE_CAM
  TheCamera.bFreeCam = false;
#endif
#ifdef PED_CAR_DENSITY_SLIDERS
  CIniFile::LoadIniFile();
#endif
#ifdef GRAPHICS_MENU_OPTIONS // otherwise Frontend will handle those
  FrontEndMenuManager.m_PrefsBrightness = 256;
  FrontEndMenuManager.m_PrefsLOD = 1.5f;
  CRenderer::ms_lodDistScale = 1.5f;
  FrontEndMenuManager.m_PrefsShowSubtitles = false;
  FrontEndMenuManager.m_PrefsShowLegends = true;
  FrontEndMenuManager.m_PrefsRadarMode = 0;
  FrontEndMenuManager.m_PrefsShowHud = true;
  FrontEndMenuManager.SaveSettings();
#endif
}

#ifdef PED_CAR_DENSITY_SLIDERS
void PedDensityChange(float before, float after) {
  CPopulation::MaxNumberOfPedsInUse = DEFAULT_MAX_NUMBER_OF_PEDS * after;
  CPopulation::MaxNumberOfPedsInUseInterior =
      DEFAULT_MAX_NUMBER_OF_PEDS_INTERIOR * after;
}

void CarDensityChange(float before, float after) {
  CCarCtrl::MaxNumberOfCarsInUse = DEFAULT_MAX_NUMBER_OF_CARS * after;
}
#endif

// The chain's distances have to stay ordered: a band can never start before the
// one below it ends. Nothing is clamped to the world draw distance - the chain
// is meant to reach across the whole map.
void LodDistanceChange(float before, float after) { LodGen::ClampDistances(); }

void LodFarDistanceChange(float before, float after) {
  LodGen::ClampDistances();
}

void LodCoarseDistanceChange(float before, float after) {
  LodGen::ClampDistances();
}

// The far clip scale is read every frame, so the change is visible at once.
void FarClipScaleChange(float before, float after) {
  debug("lod: far clip scale %.2f -> %.0f m (the timecycle value times the "
        "scale; the camera uses it from the next frame)\n",
        CDraw::GetFarClipScale(),
        CTimeCycle::GetFarClip() * CDraw::GetFarClipScale());
}

// Whether the world draws the map's own LOD models or the generated chain.
// Switching is live: the other set is freed and the new one takes over on the
// next frame, no restart.
void LodModeChange(int8 before, int8 after) { LodGen::SwitchMode(after); }

const char *lodModeNames[] = {"FED_LDG", "FED_LDO"};

// The render interpolation is read every frame, so a change is live. The log
// line is what a run reads back to see that the row did something.
void InterpBonesChange(int8 before, int8 after) {
  debug("interp: bone pose blending %s\n", after ? "on" : "off");
}

void InterpCullChange(float before, float after) {
  if (after > 0.0f)
    debug("interp: only entities within %.0f m of the camera are blended\n",
          after);
  else
    debug("interp: every entity is blended\n");
}

// LOD (on/off), the mode, the far clip scale, and the three band distances.
// The detail of each level is per level of the chain and lives in the settings
// file ([Lod] Detail1..Detail4), because the page has no room for four more
// sliders.
#define LOD_SETTINGS_ROWS                                                      \
  MENUACTION_CFO_SELECT, "FED_LOD",                                            \
      {new CCFOSelect((int8 *)&LodGen::Enabled, "Lod", "Enabled", off_on, 2,    \
                      false)},                                                 \
      0, 0, MENUALIGN_LEFT, MENUACTION_CFO_SELECT, "FED_LDM",                  \
      {new CCFOSelect((int8 *)&LodGen::ModeIndex, nil, nil, lodModeNames, 2,    \
                      false, LodModeChange)},                                  \
      0, 0, MENUALIGN_LEFT, MENUACTION_CFO_SLIDER, "FED_FCS",                  \
      {new CCFOSlider(&CDraw::ms_farClipScale, "Display", "FarClipScale",      \
                      1.0f, 8.0f, FarClipScaleChange)},                        \
      0, 0, MENUALIGN_LEFT, MENUACTION_CFO_SLIDER, "FED_LDL",                  \
      {new CCFOSlider(&LodGen::Distance, "Lod", "Distance", 150.0f, 2000.0f,   \
                      LodDistanceChange)},                                     \
      0, 0, MENUALIGN_LEFT, MENUACTION_CFO_SLIDER, "FED_LDF",                  \
      {new CCFOSlider(&LodGen::FarDistance, "Lod", "FarDistance", 300.0f,      \
                      5000.0f, LodFarDistanceChange)},                         \
      0, 0, MENUALIGN_LEFT, MENUACTION_CFO_SLIDER, "FED_LDC",                  \
      {new CCFOSlider(&LodGen::CoarseDistance, "Lod", "CoarseDistance",        \
                      300.0f, 5000.0f, LodCoarseDistanceChange)},               \
      0, 0, MENUALIGN_LEFT,

// The interpolation rows, on the Graphics page: the bone-pose blending on the
// peds, and how far from the camera an entity is still blended ([Interp] in the
// settings file, 0 = everything). The Display page is exactly full, and this is
// where the rest of what a frame is built from is set.
#define INTERP_SETTINGS_ROWS                                                   \
  MENUACTION_CFO_SELECT, "FED_IPB",                                            \
      {new CCFOSelect((int8 *)&Interp::Bones, "Interp", "Bones", off_on, 2,    \
                      false, InterpBonesChange)},                              \
      0, 0, MENUALIGN_LEFT, MENUACTION_CFO_SLIDER, "FED_IPC",                  \
      {new CCFOSlider(&Interp::Cull, "Interp", "Cull", 0.0f, 400.0f,           \
                      InterpCullChange)},                                      \
      0, 0, MENUALIGN_LEFT,

#ifndef MULTISAMPLING
void GraphicsGoBack() {}
#else
void GraphicsGoBack() {
  FrontEndMenuManager.m_nDisplayMSAALevel =
      FrontEndMenuManager.m_nPrefsMSAALevel;
}

void MultiSamplingButtonPress(int8 action) {
  if (action == FEOPTION_ACTION_SELECT) {
    if (FrontEndMenuManager.m_nDisplayMSAALevel !=
        FrontEndMenuManager.m_nPrefsMSAALevel) {
      FrontEndMenuManager.m_nPrefsMSAALevel =
          FrontEndMenuManager.m_nDisplayMSAALevel;
      _psSelectScreenVM(FrontEndMenuManager.m_nPrefsVideoMode);
      DMAudio.ChangeMusicMode(MUSICMODE_FRONTEND);
      DMAudio.Service();
      FrontEndMenuManager.SetHelperText(0);
      FrontEndMenuManager.SaveSettings();
    }
  } else if (action == FEOPTION_ACTION_LEFT ||
             action == FEOPTION_ACTION_RIGHT) {
    if (FrontEndMenuManager.m_bGameNotLoaded) {
      FrontEndMenuManager.m_nDisplayMSAALevel +=
          (action == FEOPTION_ACTION_RIGHT ? 1 : -1);

      int i = 0;
      int maxAA = RwD3D8EngineGetMaxMultiSamplingLevels();
      while (maxAA != 1) {
        i++;
        maxAA >>= 1;
      }

      if (FrontEndMenuManager.m_nDisplayMSAALevel < 0)
        FrontEndMenuManager.m_nDisplayMSAALevel = i;
      else if (FrontEndMenuManager.m_nDisplayMSAALevel > i)
        FrontEndMenuManager.m_nDisplayMSAALevel = 0;
    }
  } else if (action == FEOPTION_ACTION_FOCUSLOSS) {
    if (FrontEndMenuManager.m_nDisplayMSAALevel !=
        FrontEndMenuManager.m_nPrefsMSAALevel) {
      FrontEndMenuManager.m_nDisplayMSAALevel =
          FrontEndMenuManager.m_nPrefsMSAALevel;
      FrontEndMenuManager.SetHelperText(3);
    }
  }
}

wchar *MultiSamplingDraw(bool *disabled, bool userHovering) {
  static wchar unicodeTemp[64];
  if (userHovering) {
    if (FrontEndMenuManager.m_nDisplayMSAALevel ==
        FrontEndMenuManager.m_nPrefsMSAALevel) {
      if (FrontEndMenuManager.m_nHelperTextMsgId == 1) // Press enter to apply
        FrontEndMenuManager.ResetHelperText();
    } else {
      FrontEndMenuManager.SetHelperText(1);
    }
  } else {
    if (FrontEndMenuManager.m_nDisplayMSAALevel !=
        FrontEndMenuManager.m_nPrefsMSAALevel) {
      FrontEndMenuManager.m_nDisplayMSAALevel =
          FrontEndMenuManager.m_nPrefsMSAALevel;
    }
  }

  if (!FrontEndMenuManager.m_bGameNotLoaded)
    *disabled = true;

  switch (FrontEndMenuManager.m_nDisplayMSAALevel) {
  case 0:
    return TheText.Get("FEM_OFF");
  default:
    sprintf(gString, "%iX", 1 << (FrontEndMenuManager.m_nDisplayMSAALevel));
    AsciiToUnicode(gString, unicodeTemp);
    return unicodeTemp;
  }
}
#endif

#ifdef IMPROVED_VIDEOMODE
// Three states, because Direct3D 12 and Vulkan have no exclusive mode to switch
// to: 0 is the borderless popup that covers the monitor (the only fullscreen
// there is), 1 a window with a frame, 2 a window without one.
const char *screenModes[] = {"FED_FLS", "FED_WND", "FED_BDR"};
void ScreenModeAfterChange(int8 before, int8 after) {
  _psSelectScreenVM(
      FrontEndMenuManager.m_nPrefsVideoMode); // apply same resolution
  DMAudio.ChangeMusicMode(MUSICMODE_FRONTEND);
  DMAudio.Service();
  FrontEndMenuManager.SetHelperText(0);
}

#endif

#ifdef DETECT_JOYSTICK_MENU
wchar selectedJoystickUnicode[128];
int cachedButtonNum = -1;

wchar *DetectJoystickDraw(bool *disabled, bool userHovering) {

#if defined GLFW_HOST && !defined LIBRW_SDL2
  int numButtons;
  int found = -1;
  const char *joyname;
  if (userHovering) {
    for (int i = 0; i <= GLFW_JOYSTICK_LAST; i++) {
      if ((joyname = glfwGetJoystickName(i))) {
        const uint8 *buttons = glfwGetJoystickButtons(i, &numButtons);
        for (int j = 0; j < numButtons; j++) {
          if (buttons[j]) {
            found = i;
            break;
          }
        }
        if (found != -1)
          break;
      }
    }

    if (found != -1 && PSGLOBAL(joy1id) != found) {
      if (PSGLOBAL(joy1id) != -1 && PSGLOBAL(joy1id) != found)
        PSGLOBAL(joy2id) = PSGLOBAL(joy1id);
      else
        PSGLOBAL(joy2id) = -1;

      strcpy(gSelectedJoystickName, joyname);
      PSGLOBAL(joy1id) = found;
      cachedButtonNum = numButtons;
    }
  }
  if (PSGLOBAL(joy1id) == -1)
#elif defined XINPUT
  int found = -1;
  XINPUT_STATE xstate;
  memset(&xstate, 0, sizeof(XINPUT_STATE));
  if (userHovering) {
    for (int i = 0; i <= 3; i++) {
      if (XInputGetState(i, &xstate) == ERROR_SUCCESS) {
        if (xstate.Gamepad.bLeftTrigger || xstate.Gamepad.bRightTrigger) {
          found = i;
          break;
        }
        for (int j = XINPUT_GAMEPAD_DPAD_UP; j != XINPUT_GAMEPAD_Y << 1;
             j = (j << 1)) {
          if (xstate.Gamepad.wButtons & j) {
            found = i;
            break;
          }
        }
        if (found != -1)
          break;
      }
    }
    if (found != -1 && CPad::XInputJoy1 != found) {
      // We should never leave pads -1, so we can process them when they're
      // connected and kinda support hotplug.
      CPad::XInputJoy2 =
          (CPad::XInputJoy1 == -1 ? (found + 1) % 4 : CPad::XInputJoy1);
      CPad::XInputJoy1 = found;
      cachedButtonNum = 0; // fake too, because xinput bypass CControllerConfig
    }
  }
  sprintf(gSelectedJoystickName, "%d",
          CPad::XInputJoy1); // fake, on xinput we only store gamepad ids(thanks
                             // MS) so this is a temp variable to be used below
  if (CPad::XInputJoy1 == -1)
#endif
    TextCopy(selectedJoystickUnicode, TheText.Get("MEN_NFD"));
  else
    AsciiToUnicode(gSelectedJoystickName, selectedJoystickUnicode);

  return selectedJoystickUnicode;
}

void DetectJoystickGoBack() {
  if (cachedButtonNum != -1) {
    ControlsManager.InitDefaultControlConfigJoyPad(cachedButtonNum);
    SaveINIControllerSettings();
    cachedButtonNum = -1;
  }
}
#endif

#ifdef GAMEPAD_MENU
const char *controllerTypes[] = {"FEC_DS2", "FEC_DS3", "FEC_DS4",
                                 "FEC_360", "FEC_ONE", "FEC_NSW"};
void ControllerTypeAfterChange(int8 before, int8 after) {
  FrontEndMenuManager.LoadController(after);
}
#endif


// A list page's own foot: the page number, the row that turns the page and the
// rows that close it. Every one of them has its own place, so a page with two
// stories and a page with eight close the same way and the rows do not move
// with the list. The page row carries both directions on one line: the word on
// the left is the page before, the one on the right the page after, and a side
// the page does not have has no word on it.
#define MENU_FOOT_PAGE_Y 278
#define MENU_FOOT_PAGE_ROW_Y 303
#define MENU_FOOT_EXTRA_Y 328
#define MENU_FOOT_BACK_Y 353

// One row of a page under construction: the entry, where it sits and how it is
// aligned. Returns the index the row got, so the page can remember where its
// PREV and NEXT rows ended up.
static int PageRow(CMenuScreenCustom::CMenuEntry *rows, int count,
                   const CMenuScreenCustom::CMenuEntry &entry, int x, int y,
                   int align) {
  rows[count] = entry;
  rows[count].m_X = x;
  rows[count].m_Y = y;
  rows[count].m_Align = align;
  return count;
}

// The engine's own characters from ASCII digits and punctuation: the words of a
// row are keys now, and only the numbers are made here.
static wchar *AsciiWide(wchar *out, int size, const char *ascii) {
  int i = 0;
  for (; i < size - 1 && ascii[i] != '\0'; i++)
    out[i] = (unsigned char)ascii[i];
  out[i] = '\0';
  return out;
}

// A row's word from the table with a number after it: "Slot 3", "Page 1/3".
// The word is a key like every other one; what is put together here is a space,
// digits and a slash.
static wchar *NumberedText(wchar *out, int size, const char *key,
                           const char *number) {
  const wchar *word = TheText.Get(key);
  int c = 0;
  for (; c < size - 16 && word[c] != '\0'; c++)
    out[c] = word[c];
  out[c++] = ' ';
  for (int i = 0; number[i] != '\0' && c < size - 1; i++)
    out[c++] = (wchar)(unsigned char)number[i];
  out[c] = '\0';
  return out;
}

// The three LOD rows on the Display page and the two interpolation rows on the
// Graphics page are this fork's own settings; their words are in the language
// files like the game's.
void LodMenuTextInit(void) {
  // The mode and level count come from the settings file, and
  // CMenuManager::LoadSettings has already read them by now.
  CMenuScreenCustom &page = aScreens[MENUPAGE_DISPLAY_SETTINGS];
  for (int i = 0;
       i < NUM_MENUROWS && page.m_aEntries[i].m_Action != MENUACTION_NOTHING;
       i++) {
    CMenuScreenCustom::CMenuEntry &entry = page.m_aEntries[i];
    if (entry.m_Action != MENUACTION_CFO_SELECT)
      continue;
    if (strncmp(entry.m_EntryName, "FED_LDM", 7) == 0)
      entry.m_CFOSelect->displayedValue = entry.m_CFOSelect->lastSavedValue =
          LodGen::ModeIndex;
  }
}

// MENUPAGE_LANGUAGE_SETTINGS: one row per lang/*.toml of the game, named in the
// language that is in use and sorted by that name, because the list a player
// reads is the one in their own words. The rows are built by
// LanguageMenuRefresh before the page is drawn and again when the language
// changes, and a file that says its text was machine converted says so as the
// helper text of its row.
//
// The list is however long the language folder is - twelve files today and a
// mod may add its own - so it is one column that scrolls: the frontend's own
// scrollbar, the arrow keys, the pad and the wheel move it, and the row that
// closes the page is the last row of the list, so every language is reachable.
// The rows are centred like the other menu items, so a language is one line of
// the menu and not an entry of a table.
#define LANG_FIRST_Y 86
#define LANG_LINE_HEIGHT 29
#define LANG_CENTRE_X 320

static CMenuScreenCustom::CMenuEntry languageBackEntry;
static bool languageCaptured;
// The language each row of the page stands for; -1 for the row that closes it.
static int languageRows[NUM_MENUROWS];

// UTF-8 from the language files into the engine's own characters.
static void Utf8ToEngine(const char *text, wchar *out, int size) {
  LanguageText wide;
  Utf8ToWide(text, wide);

  int count = (int)wide.size();
  if (count > size - 1)
    count = size - 1;
  for (int i = 0; i < count; i++)
    out[i] = (wchar)wide[i];
  out[count] = '\0';
}

// The languages in the order the page shows them: by the name the selected
// language gives them, and by code where two names read the same.
struct LanguageOrder {
  int index;
  const char *name;

  static bool Before(const LanguageOrder &a, const LanguageOrder &b) {
    int order = cpstricmp(a.name, b.name);
    if (order != 0)
      return order < 0;
    return strcmp(TheLanguages.At(a.index).code.c_str(),
                  TheLanguages.At(b.index).code.c_str()) < 0;
  }
};

void LanguageMenuRefresh(void) {
  CMenuScreenCustom &screen = aScreens[MENUPAGE_LANGUAGE_SETTINGS];

  if (!languageCaptured) {
    // the page is defined with its back row alone
    languageBackEntry = screen.m_aEntries[0];
    languageCaptured = true;
  }

  int languages = TheLanguages.Count();
  // the array of a page holds NUM_MENUROWS rows, and the row that closes this
  // one is one of them
  if (languages > NUM_MENUROWS - 1) {
    WARN("menu: %d languages, a page holds %d\n", languages, NUM_MENUROWS - 1);
    languages = NUM_MENUROWS - 1;
  }

  LanguageOrder order[NUM_MENUROWS];
  for (int i = 0; i < languages; i++) {
    order[i].index = i;
    order[i].name = TheLanguages.DisplayName(i);
  }
  // an insertion sort over at most a page's worth of languages
  for (int i = 1; i < languages; i++) {
    LanguageOrder key = order[i];
    int at = i;
    while (at > 0 && LanguageOrder::Before(key, order[at - 1])) {
      order[at] = order[at - 1];
      at--;
    }
    order[at] = key;
  }

  CMenuScreenCustom::CMenuEntry rows[NUM_MENUROWS];
  memset(rows, 0, sizeof(rows));
  for (int i = 0; i < NUM_MENUROWS; i++)
    languageRows[i] = -1;

  int count = 0;
  for (int i = 0; i < languages; i++) {
    int index = order[i].index;

    char key[8];
    snprintf(key, sizeof(key), "LAN_%02d", i + 1);

    wchar name[96];
    Utf8ToEngine(TheLanguages.DisplayName(index), name, ARRAY_SIZE(name));
    TheText.AddCustomKey(key, name);

    const LanguageInfo &language = TheLanguages.At(index);
    if (!language.note.empty()) {
      char noteKey[8];
      snprintf(noteKey, sizeof(noteKey), "LAN_N%02d", index + 1);
      // The helper line belongs to the menu, not to the file: a note that goes
      // on with the details of a conversion is cut at the first part of it, so
      // the line stays a line.
      std::string noteText = language.note;
      size_t cut = noteText.find_first_of(";\n");
      if (cut != std::string::npos)
        noteText = noteText.substr(0, cut);
      if (noteText.size() > 56)
        noteText = noteText.substr(0, 53) + "...";
      wchar note[128];
      Utf8ToEngine(noteText.c_str(), note, ARRAY_SIZE(note));
      TheText.AddCustomKey(noteKey, note);
    }

    CMenuScreenCustom::CMenuEntry &row = rows[count];
    row.m_Action = MENUACTION_LANG_LIST;
    strncpy(row.m_EntryName, key, sizeof(row.m_EntryName) - 1);
    // the language is named by its key, not by a field of the row: m_SaveSlot
    // is what the frontend reads as a save slot, and a language number in it
    // would draw the row as one
    row.m_SaveSlot = SAVESLOT_NONE;
    row.m_TargetMenu = MENUPAGE_LANGUAGE_SETTINGS;
    row.m_X = LANG_CENTRE_X;
    row.m_Y = (uint16)(LANG_FIRST_Y + count * LANG_LINE_HEIGHT);
    row.m_Align = MENUALIGN_CENTER;
    languageRows[count] = index;
    count++;
  }

  PageRow(rows, count++, languageBackEntry, LANG_CENTRE_X,
          (uint16)(LANG_FIRST_Y + count * LANG_LINE_HEIGHT), MENUALIGN_CENTER);

  for (int i = count; i < NUM_MENUROWS; i++)
    rows[i].m_Action = MENUACTION_NOTHING;
  memcpy(screen.m_aEntries, rows, sizeof(rows));

  // The list is as long as it is: when it does not fit the frontend draws its
  // scrollbar beside it and moves the window with the cursor. The cursor is on
  // the language that is in use - a switch rebuilds the page in the new
  // language, whose names put that row somewhere else - and the window is moved
  // so the row is on screen.
  FrontEndMenuManager.m_nTotalListRow = count;
  int currentRow = 0;
  for (int i = 0; i < count; i++)
    if (languageRows[i] == TheLanguages.CurrentIndex()) {
      currentRow = i;
      break;
    }
  FrontEndMenuManager.m_nCurrOption = currentRow;
  FrontEndMenuManager.m_nSelectedListRow = currentRow;
  if (FrontEndMenuManager.m_nFirstVisibleRowOnList > currentRow)
    FrontEndMenuManager.m_nFirstVisibleRowOnList = currentRow;
  if (FrontEndMenuManager.m_nFirstVisibleRowOnList <
      currentRow - LANGUAGE_VISIBLE_ROWS + 1)
    FrontEndMenuManager.m_nFirstVisibleRowOnList =
        Max(0, currentRow - LANGUAGE_VISIBLE_ROWS + 1);
  FrontEndMenuManager.m_nScrollbarTopMargin =
      (SCROLLBAR_MAX_HEIGHT / count) *
      FrontEndMenuManager.m_nFirstVisibleRowOnList;
  if (FrontEndMenuManager.m_nCurrScreen == MENUPAGE_LANGUAGE_SETTINGS &&
      FrontEndMenuManager.m_nOptionMouseHovering >= count)
    FrontEndMenuManager.m_nOptionMouseHovering = -1;
}

int LanguageRowIndex(int row) {
  if (row < 0 || row >= NUM_MENUROWS)
    return -1;
  if (aScreens[MENUPAGE_LANGUAGE_SETTINGS].m_aEntries[row].m_Action !=
      MENUACTION_LANG_LIST)
    return -1;
  return languageRows[row];
}

const char *LanguageRowNoteKey(int row) {
  static char key[8];
  int index = LanguageRowIndex(row);
  if (index < 0 || TheLanguages.At(index).note.empty())
    return nil;

  snprintf(key, sizeof(key), "LAN_N%02d", index + 1);
  return key;
}

// The right side of a page row: the direction the page has in front of it, by
// the key the language files give that word.
static wchar *PageRight(const char *key) { return TheText.Get(key); }

// The word on the left of the row that turns a page: "Previous Page" when there
// is a page behind, and nothing on the first page, where the key is the empty
// one.
static void PageBackText(CMenuScreenCustom::CMenuEntry &entry, bool back) {
  strncpy(entry.m_EntryName, back ? "MEN_PRV" : "MEN_NON",
          sizeof(entry.m_EntryName) - 1);
  entry.m_EntryName[sizeof(entry.m_EntryName) - 1] = '\0';
}

// What a press on a page row means: LEFT goes back a page, RIGHT goes forward,
// and a selection goes the way of the word the mouse is on - a pad or the
// keyboard has no pointer, so there a selection goes forward. FOCUSLOSS is not
// a press - it arrives when the cursor leaves the row - and stepping on it
// made the page flip by itself as the mouse crossed the row.
static bool PageStepAction(int8 action, int *step) {
  if (action == FEOPTION_ACTION_LEFT) {
    *step = -1;
    return true;
  }
  if (action == FEOPTION_ACTION_RIGHT) {
    *step = 1;
    return true;
  }
  if (action == FEOPTION_ACTION_SELECT) {
    // a mouse click is the left button let go, the way the frontend itself
    // reads one; a pad button or Enter has no pointer behind it
    if (CPad::GetPad(0)->GetLeftMouseJustUp())
      *step = FrontEndMenuManager.m_nMousePosX < SCREEN_STRETCH_X(320) ? -1 : 1;
    else
      *step = 1;
    return true;
  }
  return false;
}

// MENUPAGE_MODS: the mod list as a normal frontend page. One row per mod with
// its switch and priority, then the profile above it and, at the foot of the
// page, the page number, the page row, the reload and back. The names are not
// strings in the GXT, so CModLoader::UpdateMenuText fills the keys the rows
// use. The page is laid out again whenever the list changes.
//
// Six per page keeps the list at seven rows, and the four rows under it are
// pinned, so the whole page is twelve rows - what the menu shows without a
// scrollbar, so the wheel is free to adjust the values.
#define MODS_ROW_PROFILE 0
#define MODS_ROW_FIRST 1
#define MODS_ROW_PAGE (MODS_ROW_FIRST + MODS_PAGE_ROWS)
#define MODS_ROW_PAGEROW (MODS_ROW_PAGE + 1)
#define MODS_ROW_RELOAD (MODS_ROW_PAGEROW + 1)
#define MODS_ROW_BACK (MODS_ROW_RELOAD + 1)

static int modsPage;
// where the page row ended up in the list just built, -1 when there is no
// second page to turn to
static int modsPageRow = -1;
static int modsPending[MODS_PAGE_ROWS];
static wchar modsText[MODS_PAGE_ROWS][64];

static int ModsPageCount(void) {
  int count = CModLoader::GetModCount();
  return count > 0 ? (count + MODS_PAGE_ROWS - 1) / MODS_PAGE_ROWS : 1;
}

// The mod on this slot of the page that is shown, or -1 for one past the end.
static int ModsModAtSlot(int slot) {
  int index = modsPage * MODS_PAGE_ROWS + slot;
  return index < CModLoader::GetModCount() ? index : -1;
}

static wchar *ModsWide(int slot, const char *ascii) {
  int i = 0;
  for (; i < 63 && ascii[i] != '\0'; i++)
    modsText[slot][i] = (unsigned char)ascii[i];
  modsText[slot][i] = '\0';
  return modsText[slot];
}


// The rows as they are in the array to begin with: the page is rebuilt from
// these every time, because an unused mod row is dropped instead of staying an
// empty line that still counts as an option.
static CMenuScreenCustom::CMenuEntry modsEntries[MODS_ROW_BACK + 1];
static bool modsCaptured;

// Takes the priorities of the page that is now shown, so a change made with
// the arrows can be kept when the cursor leaves it.
static void ModsResetPending(void) {
  for (int slot = 0; slot < MODS_PAGE_ROWS; slot++) {
    int mod = ModsModAtSlot(slot);
    modsPending[slot] = mod >= 0 ? CModLoader::GetModPriority(mod) : 0;
  }
}

// Lays the page out for the current page and mod count. Called before the menu
// is processed, never while it is being drawn.
void ModsMenuRefresh(void) {
  CMenuScreenCustom &screen = aScreens[MENUPAGE_MODS];

  if (!modsCaptured) {
    for (int i = 0; i <= MODS_ROW_BACK; i++)
      modsEntries[i] = screen.m_aEntries[i];
    modsCaptured = true;
  }

  int pages = ModsPageCount();
  if (modsPage >= pages)
    modsPage = pages - 1;
  if (modsPage < 0)
    modsPage = 0;

  ModsResetPending();

  CMenuScreenCustom::CMenuEntry rows[NUM_MENUROWS];
  memset(rows, 0, sizeof(rows));

  int count = 0;
  PageRow(rows, count++, modsEntries[MODS_ROW_PROFILE], 0, 0, MENUALIGN_LEFT);
  for (int slot = 0; slot < MODS_PAGE_ROWS; slot++) {
    if (ModsModAtSlot(slot) < 0)
      break;
    PageRow(rows, count++, modsEntries[MODS_ROW_FIRST + slot], 0, 0,
            MENUALIGN_LEFT);
  }

  // The list ends here. The page number, the page row, the reload and back are
  // pinned to the foot of the page, so they stay where they are whatever the
  // list holds and only the rows above them move with it.
  modsPageRow = -1;
  if (pages > 1) {
    PageRow(rows, count++, modsEntries[MODS_ROW_PAGE], 40, MENU_FOOT_PAGE_Y,
            MENUALIGN_LEFT);
    modsPageRow = count;
    // the row that turns the page says there is a page behind it, or nothing on
    // the first page; the word itself is in the language files
    CMenuScreenCustom::CMenuEntry pageRow = modsEntries[MODS_ROW_PAGEROW];
    PageBackText(pageRow, modsPage > 0);
    PageRow(rows, count++, pageRow, 40, MENU_FOOT_PAGE_ROW_Y, MENUALIGN_LEFT);
  }

  PageRow(rows, count++, modsEntries[MODS_ROW_RELOAD], 40, MENU_FOOT_EXTRA_Y,
          MENUALIGN_LEFT);
  PageRow(rows, count++, modsEntries[MODS_ROW_BACK], 320, MENU_FOOT_BACK_Y,
          MENUALIGN_CENTER);

  for (int i = count; i < NUM_MENUROWS; i++)
    rows[i].m_Action = MENUACTION_NOTHING;

  memcpy(screen.m_aEntries, rows, sizeof(rows));

  FrontEndMenuManager.m_nTotalListRow = count;
  FrontEndMenuManager.m_nFirstVisibleRowOnList = 0;
  if (FrontEndMenuManager.m_nCurrOption >= count)
    FrontEndMenuManager.m_nCurrOption = count - 1;

  // the mouse marker is drawn without checking what the row is, so a row that
  // no longer exists would leave a bar under the list
  if (FrontEndMenuManager.m_nCurrScreen == MENUPAGE_MODS &&
      FrontEndMenuManager.m_nOptionMouseHovering >= count)
    FrontEndMenuManager.m_nOptionMouseHovering = -1;

  // every label of the page is a key now; the mod names are the only text made
  // here
  CModLoader::UpdateMenuText(modsPage);
}

static wchar *ModsProfileDraw(bool *disabled, bool) {
  char text[128];
  int index = CModLoader::GetProfileIndex();
  // the profile name is written in mods.toml, so it is as long as its author
  // made it; the row keeps what fits
  snprintf(text, sizeof(text), "%s (%d/%d)", CModLoader::GetProfileName(index),
           index + 1, CModLoader::GetProfileCount());
  if (CModLoader::IsProfileLocked())
    *disabled = true;
  return ModsWide(0, text);
}

static void ModsProfilePress(int8 action) {
  if (action != FEOPTION_ACTION_SELECT && action != FEOPTION_ACTION_LEFT &&
      action != FEOPTION_ACTION_RIGHT)
    return;

  int count = CModLoader::GetProfileCount();
  if (count <= 1 || CModLoader::IsProfileLocked())
    return;

  int step = action == FEOPTION_ACTION_LEFT ? -1 : 1;
  CModLoader::SelectProfile((CModLoader::GetProfileIndex() + step + count) %
                            count);
  ModsResetPending();
}

static wchar *ModsRowDraw(int slot, bool *disabled, bool) {
  int mod = ModsModAtSlot(slot);
  if (mod < 0) {
    *disabled = true;
    return ModsWide(slot, "");
  }

  // on or off is the game's own word for it, and the priority is a number
  char number[16];
  sprintf(number, "%d", modsPending[slot]);
  return NumberedText(
      modsText[slot], 64,
      CModLoader::GetModEnabled(mod) ? "FEM_ON" : "FEM_OFF", number);
}

static void ModsRowPress(int slot, int8 action) {
  int mod = ModsModAtSlot(slot);
  if (mod < 0)
    return;

  switch (action) {
  case FEOPTION_ACTION_SELECT:
    CModLoader::SetModEnabled(mod, !CModLoader::GetModEnabled(mod));
    ModsResetPending();
    break;
  case FEOPTION_ACTION_LEFT:
    if (modsPending[slot] > 0)
      modsPending[slot]--;
    break;
  case FEOPTION_ACTION_RIGHT:
    if (modsPending[slot] < 100)
      modsPending[slot]++;
    break;
  case FEOPTION_ACTION_FOCUSLOSS:
    if (modsPending[slot] != CModLoader::GetModPriority(mod))
      CModLoader::SetModPriority(mod, modsPending[slot]);
    break;
  }
}

static wchar *ModsPageDraw(bool *, bool) {
  char text[32];
  int pages = ModsPageCount();
  sprintf(text, "%d/%d", modsPage + 1, pages);
  return ModsWide(0, text);
}

// A page step is the same for every list page: move the page, lay it out
// again, and leave the cursor on the row that turned it.
static void ModsPageStep(int step) {
  int pages = ModsPageCount();
  int next = modsPage + step;
  if (next < 0 || next >= pages)
    return;

  modsPage = next;
  ModsMenuRefresh();
  FrontEndMenuManager.m_nCurrOption = modsPageRow;
  if (FrontEndMenuManager.m_nCurrOption < 0)
    FrontEndMenuManager.m_nCurrOption = 0;
}

static wchar *ModsPageRowDraw(bool *, bool) {
  return PageRight(modsPage < ModsPageCount() - 1 ? "MEN_NXT" : "MEN_NON");
}

static void ModsPageRowPress(int8 action) {
  int step;
  if (!PageStepAction(action, &step))
    return;
  ModsPageStep(step);
}

static wchar *ModsReloadDraw(bool *, bool) { return ModsWide(0, ""); }

static void ModsReloadPress(int8 action) {
  if (action != FEOPTION_ACTION_SELECT)
    return;
  // The scripts and the files are read again in place. A changed IDE or a new
  // model needs the game started again, which is a new game, not a row here.
  CModLoader::Reload();
  ModsMenuRefresh();
}

// The frontend callbacks get no context, so each row gets a small wrapper that
// knows its slot in the page.
#define MODS_ROW_CALLBACKS(n)                                                  \
  static wchar *ModsRowDraw##n(bool *disabled, bool hovering) {                \
    return ModsRowDraw(n, disabled, hovering);                                 \
  }                                                                            \
  static void ModsRowPress##n(int8 action) { ModsRowPress(n, action); }
MODS_ROW_CALLBACKS(0)
MODS_ROW_CALLBACKS(1)
MODS_ROW_CALLBACKS(2)
MODS_ROW_CALLBACKS(3)
MODS_ROW_CALLBACKS(4)
MODS_ROW_CALLBACKS(5)
MODS_ROW_CALLBACKS(6)
MODS_ROW_CALLBACKS(7)
#undef MODS_ROW_CALLBACKS

#define MODS_ROW_ENTRY(n, key)                                                 \
  MENUACTION_CFO_DYNAMIC, key,                                                 \
      {new CCFODynamic(nil, nil, nil, ModsRowDraw##n, ModsRowPress##n)}, 0, 0, \
      MENUALIGN_LEFT,

// MENUPAGE_NEW_GAME: what the pause menu's "START NEW GAME" row opens - a new
// game, and the saves of the story that is running. Saving from the menu is an
// option ([Frontend] PauseSave), and a row that is off is not there at all
// rather than a row that does nothing, so the page is laid out again with the
// rows the setting asks for.
#define NEWGAME_ROW_NEW 0
#define NEWGAME_ROW_SAVE 1
#define NEWGAME_ROW_LOAD 2
#define NEWGAME_ROW_DELETE 3
#define NEWGAME_ROW_BACK 4
#define NEWGAME_ROW_COUNT (NEWGAME_ROW_BACK + 1)
#define NEWGAME_FIRST_Y 155

static CMenuScreenCustom::CMenuEntry newGameEntries[NEWGAME_ROW_COUNT];
static bool newGameCaptured;

// Lays the page out for the setting that offers a save. Called before the page
// is processed, never while it is being drawn.
void NewGameMenuRefresh(void) {
  CMenuScreenCustom &page = aScreens[MENUPAGE_NEW_GAME];

  if (!newGameCaptured) {
    for (int i = 0; i < NEWGAME_ROW_COUNT; i++)
      newGameEntries[i] = page.m_aEntries[i];
    newGameCaptured = true;
  }

  CMenuScreenCustom::CMenuEntry rows[NUM_MENUROWS];
  memset(rows, 0, sizeof(rows));

  int count = 0;
  rows[count++] = newGameEntries[NEWGAME_ROW_NEW];
  // the row is there when the setting asks for it, and not there at all when
  // it does not: a row that does nothing would be a row the player cannot use
  if (PauseSaveEnabled())
    rows[count++] = newGameEntries[NEWGAME_ROW_SAVE];
  rows[count++] = newGameEntries[NEWGAME_ROW_LOAD];
  rows[count++] = newGameEntries[NEWGAME_ROW_DELETE];
  rows[count++] = newGameEntries[NEWGAME_ROW_BACK];

  for (int i = count; i < NUM_MENUROWS; i++)
    rows[i].m_Action = MENUACTION_NOTHING;

  // the first row keeps its place and the rest follow it, so a page without
  // the save row closes the gap instead of leaving one
  for (int i = 0; i < count; i++) {
    rows[i].m_X = 320;
    rows[i].m_Y = i == 0 ? NEWGAME_FIRST_Y : 0;
  }

  memcpy(page.m_aEntries, rows, sizeof(rows));

  FrontEndMenuManager.m_nTotalListRow = count;
  FrontEndMenuManager.m_nFirstVisibleRowOnList = 0;
  if (FrontEndMenuManager.m_nCurrOption >= count)
    FrontEndMenuManager.m_nCurrOption = count - 1;
  if (FrontEndMenuManager.m_nCurrScreen == MENUPAGE_NEW_GAME &&
      FrontEndMenuManager.m_nOptionMouseHovering >= count)
    FrontEndMenuManager.m_nOptionMouseHovering = -1;
}

// MENUPAGE_STORY_SELECT: which campaign "START NEW GAME" begins, and
// MENUPAGE_LOAD_STORY_SELECT: which campaign the slots that get loaded belong
// to. The list is the story entries of scripts/manifest.toml, so another
// campaign is a manifest entry, not a row here. Seven per page keeps the list
// and the page's foot inside the twelve rows the menu shows without a
// scrollbar, the same count the mods page uses.
#define STORY_PAGE_ROWS 7
#define STORY_ROW_FIRST 0
#define STORY_ROW_PAGE (STORY_ROW_FIRST + STORY_PAGE_ROWS)
#define STORY_ROW_PAGEROW (STORY_ROW_PAGE + 1)
#define STORY_ROW_START (STORY_ROW_PAGEROW + 1)
#define STORY_ROW_BACK (STORY_ROW_START + 1)
#define STORY_ROW_COUNT (STORY_ROW_BACK + 1)

// The pages that list the stories: the one a new game starts, and the one the
// load game reads its slots from. They differ only in what a row press means.
enum { STORY_LIST_NEW_GAME, STORY_LIST_LOAD, STORY_LIST_COUNT };

static int storyPage[STORY_LIST_COUNT];
// Where the page row ended up in the list that was just built, so a step can
// leave the cursor on it. -1 when the list has one page and no row.
static int storyPageRow[STORY_LIST_COUNT] = {-1, -1};
static wchar storyText[STORY_PAGE_ROWS][64];

// The entries that do not move between rebuilds, as they are in the array.
static CMenuScreenCustom::CMenuEntry storyEntries[STORY_LIST_COUNT]
                                                 [STORY_ROW_COUNT];
static bool storyCaptured[STORY_LIST_COUNT];

// The slot list below is what a story row of the load page leads to, so it owns
// the pick; the story pages only hand the name over.
static void SlotMenuStorySet(const char *name);

static int StoryListOfScreen(int screen) {
  return screen == MENUPAGE_LOAD_STORY_SELECT ? STORY_LIST_LOAD
                                              : STORY_LIST_NEW_GAME;
}

static int StoryPageCount(void) {
  int count = CScriptManager::StoryCount();
  return count > 0 ? (count + STORY_PAGE_ROWS - 1) / STORY_PAGE_ROWS : 1;
}

// The campaign on this slot of the page that is shown, or -1 past the end.
static int StoryAtSlot(int list, int slot) {
  int index = storyPage[list] * STORY_PAGE_ROWS + slot;
  return index < CScriptManager::StoryCount() ? index : -1;
}

static wchar *StoryWide(int slot, const char *ascii) {
  return AsciiWide(storyText[slot], 64, ascii);
}


// Lays one of the story pages out for its page and story count. Called before
// the page is processed, never while it is being drawn.
static void StoryMenuRefreshList(int list, int screen) {
  // the manifest is read here too: the page can be opened before a game has
  // loaded the scripts
  CScriptManager::Scan();

  CMenuScreenCustom &page = aScreens[screen];

  if (!storyCaptured[list]) {
    for (int i = 0; i < STORY_ROW_COUNT; i++)
      storyEntries[list][i] = page.m_aEntries[i];
    storyCaptured[list] = true;
  }

  int pages = StoryPageCount();
  if (storyPage[list] >= pages)
    storyPage[list] = pages - 1;

  bool any = CScriptManager::StoryCount() > 0;

  CMenuScreenCustom::CMenuEntry rows[NUM_MENUROWS];
  memset(rows, 0, sizeof(rows));

  int count = 0;
  if (any) {
    for (int slot = 0; slot < STORY_PAGE_ROWS; slot++)
      if (StoryAtSlot(list, slot) >= 0)
        PageRow(rows, count++, storyEntries[list][STORY_ROW_FIRST + slot], 0,
                0, MENUALIGN_LEFT);
  } else {
    // nothing to start: one row says so instead of a START that cannot
    PageRow(rows, count++, storyEntries[list][STORY_ROW_FIRST], 0, 0,
            MENUALIGN_LEFT);
  }

  // The list ends here. The page number and the page row are pinned to the
  // foot of the page, so they stay where they are whatever the list holds: a
  // list with one page has neither row.
  storyPageRow[list] = -1;
  if (any && pages > 1) {
    PageRow(rows, count++, storyEntries[list][STORY_ROW_PAGE], 40,
            MENU_FOOT_PAGE_Y, MENUALIGN_LEFT);
    storyPageRow[list] = count;
    CMenuScreenCustom::CMenuEntry pageRow =
        storyEntries[list][STORY_ROW_PAGEROW];
    PageBackText(pageRow, storyPage[list] > 0);
    PageRow(rows, count++, pageRow, 40, MENU_FOOT_PAGE_ROW_Y, MENUALIGN_LEFT);
  }

  // a new game starts what its page picked, so that page has the row that
  // says so; loading a slot needs no such row
  if (any && list == STORY_LIST_NEW_GAME)
    PageRow(rows, count++, storyEntries[list][STORY_ROW_START], 320,
            MENU_FOOT_EXTRA_Y, MENUALIGN_CENTER);

  PageRow(rows, count++, storyEntries[list][STORY_ROW_BACK], 320,
          MENU_FOOT_BACK_Y, MENUALIGN_CENTER);

  for (int i = count; i < NUM_MENUROWS; i++)
    rows[i].m_Action = MENUACTION_NOTHING;

  memcpy(page.m_aEntries, rows, sizeof(rows));

  FrontEndMenuManager.m_nTotalListRow = count;
  FrontEndMenuManager.m_nFirstVisibleRowOnList = 0;
  if (FrontEndMenuManager.m_nCurrOption >= count)
    FrontEndMenuManager.m_nCurrOption = count - 1;

  // a row that no longer exists would leave the mouse bar under the list
  if (FrontEndMenuManager.m_nCurrScreen == screen &&
      FrontEndMenuManager.m_nOptionMouseHovering >= count)
    FrontEndMenuManager.m_nOptionMouseHovering = -1;

  // the titles and the fixed labels are not given per story: the page number
  // and the row that turns the page have their words in the language files, and
  // a row of the story list is the title the manifest gives it
  for (int slot = 0; slot < STORY_PAGE_ROWS; slot++) {
    int index = StoryAtSlot(list, slot);
    wchar *text = nil;
    if (!any && slot == 0)
      text = TheText.Get("MEN_NSS");
    else if (index >= 0)
      text = AsciiWide(storyText[slot], 64, CScriptManager::StoryTitleAt(index));

    char key[8];
    // the two pages register the same rows, so each needs its own keys
    sprintf(key, "%s%02d", list == STORY_LIST_LOAD ? "LS" : "MS", slot + 1);
    TheText.AddCustomKey(key, text != nil ? text : AsciiWide(storyText[slot], 64, ""));
  }
}

void StoryMenuRefresh(void) {
  StoryMenuRefreshList(STORY_LIST_NEW_GAME, MENUPAGE_STORY_SELECT);
}

void LoadStoryMenuRefresh(void) {
  StoryMenuRefreshList(STORY_LIST_LOAD, MENUPAGE_LOAD_STORY_SELECT);
}

// The row label is the title. The right side says which one is the story the
// game is set to, and nothing else: a script's own name is not a thing to
// read on a page about titles.
static wchar *StoryRowDraw(int slot, bool *disabled, bool) {
  int list = StoryListOfScreen(FrontEndMenuManager.m_nCurrScreen);
  int index = StoryAtSlot(list, slot);
  if (index < 0) {
    *disabled = true;
    return StoryWide(slot, "");
  }

  const char *name = CScriptManager::StoryNameAt(index);
  if (name == nil)
    return StoryWide(slot, "");
  const char *current = list == STORY_LIST_LOAD
                            ? SlotMenuStory()
                            : CScriptManager::SelectedStory();
  if (strcmp(name, current) != 0)
    return StoryWide(slot, "");
  // the word for the story the game is set to is a key like the rest
  return TheText.Get("MEN_CUR");
}

static void StoryRowPress(int slot, int8 action) {
  if (action != FEOPTION_ACTION_SELECT)
    return;

  int list = StoryListOfScreen(FrontEndMenuManager.m_nCurrScreen);
  int index = StoryAtSlot(list, slot);
  if (index < 0)
    return;

  const char *name = CScriptManager::StoryNameAt(index);
  if (name == nil)
    return;

  if (list == STORY_LIST_LOAD) {
    // the story is only remembered here: the ini keeps the story the game
    // starts until a load is what the player confirmed
    SlotMenuStorySet(name);
    FrontEndMenuManager.SwitchToNewScreen(MENUPAGE_CHOOSE_LOAD_SLOT);
    return;
  }

  if (CScriptManager::SelectStory(name)) {
    debug("story: %s starts the next new game\n", name);
    StoryMenuRefresh();
  }
}

static wchar *StoryPageDraw(bool *, bool) {
  int list = StoryListOfScreen(FrontEndMenuManager.m_nCurrScreen);
  char text[32];
  sprintf(text, "%d/%d", storyPage[list] + 1, StoryPageCount());
  return StoryWide(0, text);
}

// A page step: move the page, lay it out again, and leave the cursor on the
// row that turned it.
static void StoryPageStep(int step) {
  int list = StoryListOfScreen(FrontEndMenuManager.m_nCurrScreen);
  int pages = StoryPageCount();
  int next = storyPage[list] + step;
  if (next < 0 || next >= pages)
    return;

  storyPage[list] = next;
  if (list == STORY_LIST_LOAD)
    LoadStoryMenuRefresh();
  else
    StoryMenuRefresh();
  FrontEndMenuManager.m_nCurrOption = storyPageRow[list];
  if (FrontEndMenuManager.m_nCurrOption < 0)
    FrontEndMenuManager.m_nCurrOption = 0;
}

static wchar *StoryPageRowDraw(bool *, bool) {
  int list = StoryListOfScreen(FrontEndMenuManager.m_nCurrScreen);
  return PageRight(storyPage[list] < StoryPageCount() - 1 ? "MEN_NXT"
                                                          : "MEN_NON");
}

static void StoryPageRowPress(int8 action) {
  int step;
  if (!PageStepAction(action, &step))
    return;
  StoryPageStep(step);
}

// The frontend callbacks get no context, so each row gets a small wrapper that
// knows its slot in the page.
#define STORY_ROW_CALLBACKS(n)                                                 \
  static wchar *StoryRowDraw##n(bool *disabled, bool hovering) {               \
    return StoryRowDraw(n, disabled, hovering);                                \
  }                                                                            \
  static void StoryRowPress##n(int8 action) { StoryRowPress(n, action); }
STORY_ROW_CALLBACKS(0)
STORY_ROW_CALLBACKS(1)
STORY_ROW_CALLBACKS(2)
STORY_ROW_CALLBACKS(3)
STORY_ROW_CALLBACKS(4)
STORY_ROW_CALLBACKS(5)
STORY_ROW_CALLBACKS(6)
STORY_ROW_CALLBACKS(7)
#undef STORY_ROW_CALLBACKS

#define STORY_ROW_ENTRY(n, key)                                                \
  MENUACTION_CFO_DYNAMIC, key,                                                 \
      {new CCFODynamic(nil, nil, nil, StoryRowDraw##n, StoryRowPress##n)}, 0,  \
      0, MENUALIGN_LEFT,

// The slot pages: the saves of one story, eight to a page, then the row that
// turns the page and the row that closes the list. The two rows under the list
// are pinned to the foot of the menu; the list is the only part that moves, so
// a full page is eight slots and the page never has to scroll.
#define SLOT_PAGE_ROWS 8
#define SLOT_ROW_FIRST 0
#define SLOT_ROW_PAGE (SLOT_ROW_FIRST + SLOT_PAGE_ROWS)
#define SLOT_ROW_PAGEROW (SLOT_ROW_PAGE + 1)
#define SLOT_ROW_LAST (SLOT_ROW_PAGEROW + 1)
#define SLOT_ROW_COUNT (SLOT_ROW_LAST + 1)

// The three pages that list slots differ in what picking a row does and in the
// row that closes the page; the slot rows themselves are the same.
enum { SLOT_LIST_LOAD, SLOT_LIST_SAVE, SLOT_LIST_DELETE, SLOT_LIST_COUNT };

static int slotPage;
// where the page row ended up in the list just built, -1 when there is no
// second page to turn to
static int slotPageRow = -1;
// Set when the page was turned by its own row: the refresh keeps the page
// instead of starting at the first one.
static bool slotKeepPage;
// The story the load page picked, kept here because picking is not yet what the
// game starts: the ini is written when the load is confirmed.
static char pendingStory[80];
static bool pendingStorySet;
// The story the list that is open is about, for the page row.
static char slotStory[80];
static wchar slotText[SLOT_PAGE_ROWS][128];
static CMenuScreenCustom::CMenuEntry slotEntries[SLOT_LIST_COUNT]
                                                [SLOT_ROW_COUNT];
static bool slotCaptured[SLOT_LIST_COUNT];

static int SlotListOfScreen(int screen) {
  switch (screen) {
  case MENUPAGE_CHOOSE_SAVE_SLOT:
    return SLOT_LIST_SAVE;
  case MENUPAGE_CHOOSE_DELETE_SLOT:
    return SLOT_LIST_DELETE;
  default:
    return SLOT_LIST_LOAD;
  }
}

static int SlotConfirmScreen(int screen) {
  switch (screen) {
  case MENUPAGE_CHOOSE_LOAD_SLOT:
    return MENUPAGE_LOAD_SLOT_CONFIRM;
  case MENUPAGE_CHOOSE_SAVE_SLOT:
    return MENUPAGE_SAVE_OVERWRITE_CONFIRM;
  case MENUPAGE_CHOOSE_DELETE_SLOT:
    return MENUPAGE_DELETE_SLOT_CONFIRM;
  }
  return MENUPAGE_NONE;
}

// The story of the page that is open: the load page has one of its own, the
// others are about the story the game is set to.
static const char *SlotStoryOfScreen(int screen) {
  if (SlotListOfScreen(screen) == SLOT_LIST_LOAD)
    return SlotMenuStory();
  return CScriptManager::SelectedStory();
}

static const char *StoryTitleOf(const char *name) {
  for (int i = 0; i < CScriptManager::StoryCount(); i++)
    if (CScriptManager::StoryNameAt(i) != nil &&
        strcmp(CScriptManager::StoryNameAt(i), name) == 0)
      return CScriptManager::StoryTitleAt(i);
  return name;
}

static int SlotAtRow(int row) {
  int slot = slotPage * SLOT_PAGE_ROWS + row;
  return slot < SLOT_COUNT ? slot : -1;
}

// The slots that hold something, as a count: a save or a broken one, since both
// take the slot.
static int SlotUsedSlots(void) {
  int used = 0;
  for (int i = 0; i < SLOT_COUNT; i++)
    if (Slots[i] != SLOT_EMPTY)
      used = i + 1;
  return used;
}

// How many slots the list is about: every slot on the save page, so a save can
// be written to any of them, and on the other pages everything up to the last
// slot that holds something.
static int SlotListTotal(void) {
  if (FrontEndMenuManager.m_nCurrScreen == MENUPAGE_CHOOSE_SAVE_SLOT)
    return SLOT_COUNT;
  int used = SlotUsedSlots();
  return used < 1 ? 1 : used;
}

// The slots on the page that is shown, never more than fit.
static int SlotListRows(void) {
  int rows = SlotListTotal() - slotPage * SLOT_PAGE_ROWS;
  if (rows > SLOT_PAGE_ROWS)
    rows = SLOT_PAGE_ROWS;
  return rows > 0 ? rows : 0;
}

static int SlotPageCount(void) {
  return (SlotListTotal() + SLOT_PAGE_ROWS - 1) / SLOT_PAGE_ROWS;
}

static wchar *SlotWide(int row, const char *ascii) {
  int i = 0;
  for (; i < 127 && ascii[i] != '\0'; i++)
    slotText[row][i] = (unsigned char)ascii[i];
  slotText[row][i] = '\0';
  return slotText[row];
}

// Lays the slot page that is open out for its page, story and slots. Called
// before the page is processed, never while it is being drawn.
void SlotMenuRefresh(void) {
  int screen = FrontEndMenuManager.m_nCurrScreen;
  if (screen != MENUPAGE_CHOOSE_LOAD_SLOT &&
      screen != MENUPAGE_CHOOSE_SAVE_SLOT &&
      screen != MENUPAGE_CHOOSE_DELETE_SLOT)
    return;

  // a visit starts at the first page; coming back from a question keeps the
  // page the slot was picked on, and so does the page row that turned it
  int prev = FrontEndMenuManager.m_nPrevScreen;
  if (!slotKeepPage && prev != MENUPAGE_LOAD_SLOT_CONFIRM &&
      prev != MENUPAGE_SAVE_OVERWRITE_CONFIRM &&
      prev != MENUPAGE_DELETE_SLOT_CONFIRM)
    slotPage = 0;
  slotKeepPage = false;

  int list = SlotListOfScreen(screen);
  CMenuScreenCustom &page = aScreens[screen];

  if (!slotCaptured[list]) {
    for (int i = 0; i < SLOT_ROW_COUNT; i++)
      slotEntries[list][i] = page.m_aEntries[i];
    slotCaptured[list] = true;
  }

  // the rows are the saves of the story the page is about
  snprintf(slotStory, sizeof(slotStory), "%s", SlotStoryOfScreen(screen));
  PcSaveHelper.PopulateSlotInfo(slotStory);

  int pages = SlotPageCount();
  if (slotPage >= pages)
    slotPage = pages - 1;
  if (slotPage < 0)
    slotPage = 0;

  CMenuScreenCustom::CMenuEntry rows[NUM_MENUROWS];
  memset(rows, 0, sizeof(rows));

  int count = 0;
  int slots = SlotListRows();
  for (int i = 0; i < slots; i++) {
    // the slot a row is, not where the row happens to be: the page moves
    PageRow(rows, count, slotEntries[list][SLOT_ROW_FIRST + i], 0, 0,
            MENUALIGN_LEFT);
    rows[count].m_SaveSlot = SlotAtRow(i) + SAVESLOT_1;
    count++;
  }

  // The list ends here. The page number and the page row are pinned to the
  // foot of the menu, so they stay there whatever the list holds.
  slotPageRow = -1;
  if (pages > 1) {
    PageRow(rows, count++, slotEntries[list][SLOT_ROW_PAGE], 40,
            MENU_FOOT_PAGE_Y, MENUALIGN_LEFT);
    slotPageRow = count;
    CMenuScreenCustom::CMenuEntry pageRow = slotEntries[list][SLOT_ROW_PAGEROW];
    PageBackText(pageRow, slotPage > 0);
    PageRow(rows, count++, pageRow, 40, MENU_FOOT_PAGE_ROW_Y, MENUALIGN_LEFT);
  }

  PageRow(rows, count++, slotEntries[list][SLOT_ROW_LAST], 320,
          MENU_FOOT_BACK_Y, MENUALIGN_CENTER);

  for (int i = count; i < NUM_MENUROWS; i++)
    rows[i].m_Action = MENUACTION_NOTHING;

  memcpy(page.m_aEntries, rows, sizeof(rows));

  FrontEndMenuManager.m_nTotalListRow = count;
  FrontEndMenuManager.m_nFirstVisibleRowOnList = 0;
  if (FrontEndMenuManager.m_nCurrOption >= count)
    FrontEndMenuManager.m_nCurrOption = count - 1;

  // a row that no longer exists would leave the mouse bar under the list
  if (FrontEndMenuManager.m_nCurrScreen == screen &&
      FrontEndMenuManager.m_nOptionMouseHovering >= count)
    FrontEndMenuManager.m_nOptionMouseHovering = -1;

  // a slot that holds no save has no name of its own, so a row says which slot
  // it is: the word comes from the table and the number is made here
  for (int i = 0; i < slots; i++) {
    char number[16];
    sprintf(number, "%d", SlotAtRow(i) + 1);
    char key[8];
    sprintf(key, "SL%02d", i + 1);
    TheText.AddCustomKey(key, NumberedText(slotText[i], 128, "MEN_SLT", number));
  }
}

const char *SlotMenuStory(void) {
  if (!pendingStorySet || pendingStory[0] == '\0') {
    snprintf(pendingStory, sizeof(pendingStory), "%s",
             CScriptManager::SelectedStory());
    pendingStorySet = true;
  }
  return pendingStory;
}

static void SlotMenuStorySet(const char *name) {
  if (name == nil || name[0] == '\0')
    return;
  snprintf(pendingStory, sizeof(pendingStory), "%s", name);
  pendingStorySet = true;
}

// The left side of a slot row is the name of the save and the right side is its
// date, which the frontend fills in for a row that has a slot. A slot that
// holds nothing has no date and, on the pages that read or delete, cannot be
// picked.
static wchar *SlotRowDraw(int row, bool *disabled, bool) {
  int slot = SlotAtRow(row);
  if (slot < 0) {
    *disabled = true;
    return nil;
  }
  if (Slots[slot] != SLOT_OK) {
    // a save writes over a slot that holds nothing, so its page still
    // offers the row; a load or a delete has nothing to point at
    if (FrontEndMenuManager.m_nCurrScreen != MENUPAGE_CHOOSE_SAVE_SLOT)
      *disabled = true;
    return nil;
  }
  return GetSavedGameDateAndTime(slot);
}

static void SlotRowPress(int row, int8 action) {
  if (action != FEOPTION_ACTION_SELECT)
    return;

  int slot = SlotAtRow(row);
  if (slot < 0)
    return;

  int screen = FrontEndMenuManager.m_nCurrScreen;
  int target = SlotConfirmScreen(screen);
  if (target == MENUPAGE_NONE)
    return;

  // there is nothing to load or delete in an empty slot; a save writes over one
  if (screen != MENUPAGE_CHOOSE_SAVE_SLOT && Slots[slot] != SLOT_OK)
    return;

  FrontEndMenuManager.m_nCurrSaveSlot = slot;
  FrontEndMenuManager.SwitchToNewScreen(target);
}

static wchar *SlotPageDraw(bool *, bool) {
  char text[128];
  snprintf(text, sizeof(text), "%s  %d/%d", StoryTitleOf(slotStory),
           slotPage + 1, SlotPageCount());
  return SlotWide(0, text);
}

// A page step: move the page, lay it out again, and leave the cursor on the
// row that turned it.
static void SlotPageStep(int step) {
  int pages = SlotPageCount();
  int next = slotPage + step;
  if (next < 0 || next >= pages)
    return;

  slotPage = next;
  slotKeepPage = true;
  SlotMenuRefresh();
  FrontEndMenuManager.m_nCurrOption = slotPageRow;
  if (FrontEndMenuManager.m_nCurrOption < 0)
    FrontEndMenuManager.m_nCurrOption = 0;
}

static wchar *SlotPageRowDraw(bool *, bool) {
  return PageRight(slotPage < SlotPageCount() - 1 ? "MEN_NXT" : "MEN_NON");
}

static void SlotPageRowPress(int8 action) {
  int step;
  if (!PageStepAction(action, &step))
    return;
  SlotPageStep(step);
}

// The frontend callbacks get no context, so each row gets a small wrapper that
// knows its slot in the page.
#define SLOT_ROW_CALLBACKS(n)                                                  \
  static wchar *SlotRowDraw##n(bool *disabled, bool hovering) {                \
    return SlotRowDraw(n, disabled, hovering);                                 \
  }                                                                            \
  static void SlotRowPress##n(int8 action) { SlotRowPress(n, action); }
SLOT_ROW_CALLBACKS(0)
SLOT_ROW_CALLBACKS(1)
SLOT_ROW_CALLBACKS(2)
SLOT_ROW_CALLBACKS(3)
SLOT_ROW_CALLBACKS(4)
SLOT_ROW_CALLBACKS(5)
SLOT_ROW_CALLBACKS(6)
SLOT_ROW_CALLBACKS(7)

#undef SLOT_ROW_CALLBACKS

#define SLOT_ROW_ENTRY(n, key)                                                 \
  MENUACTION_CFO_DYNAMIC, key,                                                 \
      {new CCFODynamic(nil, nil, nil, SlotRowDraw##n, SlotRowPress##n)}, 0, 0, \
      MENUALIGN_LEFT,

CMenuScreenCustom aScreens[] = {
    // MENUPAGE_STATS = 0
    {
        "FEH_STA",
        MENUPAGE_NONE,
        nil,
        nil,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        190,
        320,
        MENUALIGN_RIGHT,
    },

    // MENUPAGE_NEW_GAME = 1
    // The rows are rebuilt by NewGameMenuRefresh before the page is shown,
    // since
    // the Save Game row is only there when the setting offers it.
    {
        "FEP_STG",
        MENUPAGE_NONE,
        nil,
        nil,
        MENUACTION_CHANGEMENU,
        "FES_NGA",
        {nil, SAVESLOT_NONE, MENUPAGE_STORY_SELECT},
        320,
        155,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FET_SG",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_SAVE_SLOT},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FES_LOA",
        {nil, SAVESLOT_NONE, MENUPAGE_LOAD_STORY_SELECT},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FES_DEL",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_DELETE_SLOT},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_BRIEFS = 2
    {
        "FEH_BRI",
        MENUPAGE_NONE,
        nil,
        nil,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        190,
        320,
        MENUALIGN_RIGHT,
    },

    // MENUPAGE_SOUND_SETTINGS = 3
    {
        "FEH_AUD",
        MENUPAGE_OPTIONS,
        nil,
        nil,
        MENUACTION_MUSICVOLUME,
        "FEA_MUS",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        40,
        76,
        MENUALIGN_LEFT,
        MENUACTION_SFXVOLUME,
        "FEA_SFX",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_MP3VOLUMEBOOST,
        "FEA_MPB",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
#ifdef EXTERNAL_3D_SOUND
        MENUACTION_AUDIOHW,
        "FEA_3DH",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_SPEAKERCONF,
        "FEA_SPK",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
#endif
        MENUACTION_DYNAMICACOUSTIC,
        "FET_DAM",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_RADIO,
        "FEA_RSS",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
#ifdef EXTERNAL_3D_SOUND
        MENUACTION_RESTOREDEF,
        "FET_DEF",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        320,
        367,
        MENUALIGN_CENTER,
#else
        MENUACTION_RESTOREDEF,
        "FET_DEF",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        320,
        327,
        MENUALIGN_CENTER,
#endif
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        MENUALIGN_CENTER,
    },

// MENUPAGE_DISPLAY_SETTINGS = 4
#ifndef GRAPHICS_MENU_OPTIONS
    {
        "FEH_DIS",
        MENUPAGE_OPTIONS,
        new CCustomScreenLayout({40, 78, 25, true}),
        nil,
        MENUACTION_BRIGHTNESS,
        "FED_BRI",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_DRAWDIST,
        "FEM_LOD",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        LOD_SETTINGS_ROWS
        DENSITY_SLIDERS
#ifdef LEGACY_MENU_OPTIONS
            MENUACTION_FRAMESYNC,
        "FEM_VSC",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
#endif
#if defined LEGACY_MENU_OPTIONS && !defined EXTENDED_COLOURFILTER
        MENUACTION_TRAILS,
        "FED_TRA",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
#endif
        MENUACTION_SUBTITLES,
        "FED_SUB",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_WIDESCREEN,
        "FED_WIS",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_LEGENDS,
        "MAP_LEG",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_RADARMODE,
        "FED_RDR",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_HUD,
        "FED_HUD",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_SCREENRES,
        "FED_RES",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        VIDEOMODE_SELECTOR MULTISAMPLING_SELECTOR DUALPASS_SELECTOR
            CUTSCENE_BORDERS_TOGGLE FREE_CAM_TOGGLE POSTFX_SELECTORS
                // re3.cpp inserts here pipeline selectors if coral/coral.txd exists
                // and EXTENDED_PIPELINES defined
                    MENUACTION_RESTOREDEF,
        "FET_DEF",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        320,
        0,
        MENUALIGN_CENTER,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },
#else
    {
        "FEH_DIS",
        MENUPAGE_OPTIONS,
        new CCustomScreenLayout({40, 78, 25, true}),
        nil,
        MENUACTION_BRIGHTNESS,
        "FED_BRI",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_DRAWDIST,
        "FEM_LOD",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        LOD_SETTINGS_ROWS
        DENSITY_SLIDERS CUTSCENE_BORDERS_TOGGLE FREE_CAM_TOGGLE
            MENUACTION_LEGENDS,
        "MAP_LEG",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_RADARMODE,
        "FED_RDR",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_HUD,
        "FED_HUD",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_SUBTITLES,
        "FED_SUB",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "FET_DEF",
        {new CCFODynamic(nil, nil, nil, nil, RestoreDefDisplay)},
        320,
        0,
        MENUALIGN_CENTER,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },
#endif

    // MENUPAGE_LANGUAGE_SETTINGS = 5
    // One row per lang/*.toml: LanguageMenuRefresh builds them before the page
    // is shown, in one centred column that scrolls; this is where the first row
    // sits and how far apart they are, and the back row, which is the last row
    // of the list.
    {
        "FEH_LAN",
        MENUPAGE_OPTIONS,
        new CCustomScreenLayout({320, 86, 29, false, true}),
        nil,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_MAP = 6
    {
        "FEH_MAP",
        MENUPAGE_NONE,
        nil,
        nil,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        70,
        380,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_NEW_GAME_RELOAD = 7
    {
        "FES_NGA",
        MENUPAGE_NEW_GAME,
        nil,
        nil,
        MENUACTION_LABEL,
        "FESZ_QR",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
        MENUACTION_NO,
        "FEM_NO",
        {nil, SAVESLOT_NONE, MENUPAGE_STORY_SELECT},
        320,
        200,
        MENUALIGN_CENTER,
        MENUACTION_NEWGAME,
        "FEM_YES",
        {nil, SAVESLOT_NONE, MENUPAGE_NEW_GAME_RELOAD},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_CHOOSE_LOAD_SLOT = 8
    // The rows are rebuilt by SlotMenuRefresh before the page is shown: the
    // saves of the story the load page picked, eight to a page.
    {
        "FET_LG",
        MENUPAGE_LOAD_STORY_SELECT,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        nil,
        SLOT_ROW_ENTRY(0, "SL01") SLOT_ROW_ENTRY(1, "SL02") SLOT_ROW_ENTRY(
            2, "SL03") SLOT_ROW_ENTRY(3, "SL04") SLOT_ROW_ENTRY(4, "SL05")
            SLOT_ROW_ENTRY(5, "SL06")
                SLOT_ROW_ENTRY(6, "SL07") SLOT_ROW_ENTRY(7, "SL08")
                    MENUACTION_CFO_DYNAMIC,
        "MEN_SPG",
        {new CCFODynamic(nil, nil, nil, SlotPageDraw, nil)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "MEN_PRV",
        {new CCFODynamic(nil, nil, nil, SlotPageRowDraw, SlotPageRowPress)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_CHOOSE_DELETE_SLOT = 9
    {
        "FES_DEL",
        MENUPAGE_NEW_GAME,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        nil,
        SLOT_ROW_ENTRY(0, "SL01") SLOT_ROW_ENTRY(1, "SL02") SLOT_ROW_ENTRY(
            2, "SL03") SLOT_ROW_ENTRY(3, "SL04") SLOT_ROW_ENTRY(4, "SL05")
            SLOT_ROW_ENTRY(5, "SL06")
                SLOT_ROW_ENTRY(6, "SL07") SLOT_ROW_ENTRY(7, "SL08")
                    MENUACTION_CFO_DYNAMIC,
        "MEN_SPG",
        {new CCFODynamic(nil, nil, nil, SlotPageDraw, nil)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "MEN_PRV",
        {new CCFODynamic(nil, nil, nil, SlotPageRowDraw, SlotPageRowPress)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_LOAD_SLOT_CONFIRM = 10
    {
        "FET_LG",
        MENUPAGE_CHOOSE_LOAD_SLOT,
        nil,
        nil,
        MENUACTION_LABEL,
        "FESZ_QL",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
        MENUACTION_NO,
        "FEM_NO",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_LOAD_SLOT},
        320,
        200,
        MENUALIGN_CENTER,
        MENUACTION_YES,
        "FEM_YES",
        {nil, SAVESLOT_NONE, MENUPAGE_LOADING_IN_PROGRESS},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_DELETE_SLOT_CONFIRM = 11
    {
        "FES_DEL",
        MENUPAGE_CHOOSE_DELETE_SLOT,
        nil,
        nil,
        MENUACTION_LABEL,
        "FESZ_QD",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_NO,
        "FEM_NO",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_DELETE_SLOT},
        320,
        200,
        MENUALIGN_CENTER,
        MENUACTION_YES,
        "FEM_YES",
        {nil, SAVESLOT_NONE, MENUPAGE_DELETING_IN_PROGRESS},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_LOADING_IN_PROGRESS = 12
    {
        "FET_LG",
        MENUPAGE_CHOOSE_LOAD_SLOT,
        nil,
        nil,
    },

    // MENUPAGE_DELETING_IN_PROGRESS = 13
    {
        "FES_DEL",
        MENUPAGE_CHOOSE_DELETE_SLOT,
        nil,
        nil,
    },

    // MENUPAGE_DELETE_SUCCESSFUL = 14
    {
        "FES_DEL",
        MENUPAGE_NEW_GAME,
        nil,
        nil,
        MENUACTION_LABEL,
        "FES_DSC",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
        MENUACTION_CHANGEMENU,
        "FEM_OK",
        {nil, SAVESLOT_NONE, MENUPAGE_NEW_GAME},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_CHOOSE_SAVE_SLOT = 15
    // The rows are rebuilt by SlotMenuRefresh before the page is shown: the
    // saves of the story the game is playing, and a free slot after them.
    {
        "FET_SG",
        MENUPAGE_DISABLED,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        nil,
        SLOT_ROW_ENTRY(0, "SL01") SLOT_ROW_ENTRY(1, "SL02") SLOT_ROW_ENTRY(
            2, "SL03") SLOT_ROW_ENTRY(3, "SL04") SLOT_ROW_ENTRY(4, "SL05")
            SLOT_ROW_ENTRY(5, "SL06")
                SLOT_ROW_ENTRY(6, "SL07") SLOT_ROW_ENTRY(7, "SL08")
                    MENUACTION_CFO_DYNAMIC,
        "MEN_SPG",
        {new CCFODynamic(nil, nil, nil, SlotPageDraw, nil)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "MEN_PRV",
        {new CCFODynamic(nil, nil, nil, SlotPageRowDraw, SlotPageRowPress)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_RESUME_FROM_SAVEZONE,
        "FESZ_CA",
        {nil, SAVESLOT_NONE, 0},
        320,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_SAVE_OVERWRITE_CONFIRM = 16
    {
        "FET_SG",
        MENUPAGE_CHOOSE_SAVE_SLOT,
        nil,
        nil,
        MENUACTION_LABEL,
        "FESZ_QZ",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_NO,
        "FEM_NO",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_SAVE_SLOT},
        320,
        200,
        MENUALIGN_CENTER,
        MENUACTION_YES,
        "FEM_YES",
        {nil, SAVESLOT_NONE, MENUPAGE_SAVING_IN_PROGRESS},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_SAVING_IN_PROGRESS = 17
    {
        "FET_SG",
        MENUPAGE_CHOOSE_SAVE_SLOT,
        nil,
        nil,
    },

    // MENUPAGE_SAVE_SUCCESSFUL = 18
    {
        "FET_SG",
        MENUPAGE_CHOOSE_SAVE_SLOT,
        nil,
        nil,
        MENUACTION_LABEL,
        "FES_SSC",
        {nil, SAVESLOT_LABEL, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_RESUME_FROM_SAVEZONE,
        "FEM_OK",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_SAVE_SLOT},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_SAVE_CUSTOM_WARNING = 19
    {
        "FET_SG",
        MENUPAGE_NONE,
        nil,
        nil,
        MENUACTION_LABEL,
        "",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
        MENUACTION_CHANGEMENU,
        "FEM_OK",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_SAVE_SLOT},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_SAVE_CHEAT_WARNING = 20
    {
        "FET_SG",
        MENUPAGE_NEW_GAME,
        nil,
        nil,
        MENUACTION_LABEL,
        "FES_CHE",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_CHANGEMENU,
        "FEM_OK",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_SAVE_SLOT},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_SKIN_SELECT = 21
    {
        "FET_PS",
        MENUPAGE_OPTIONS,
        nil,
        nil,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_OPTIONS},
        0,
        0,
        0,
    },

    // MENUPAGE_SAVE_UNUSED = 22
    {
        "FET_SG",
        MENUPAGE_NEW_GAME,
        nil,
        nil,
        MENUACTION_LABEL,
        "FED_LWR",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
        MENUACTION_CHANGEMENU,
        "FEC_OKK",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_SAVE_SLOT},
        0,
        0,
        0,
    },

    // MENUPAGE_SAVE_FAILED = 23
    {
        "FET_SG",
        MENUPAGE_CHOOSE_SAVE_SLOT,
        nil,
        nil,
        MENUACTION_LABEL,
        "FEC_SVU",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
        MENUACTION_CHANGEMENU,
        "FEC_OKK",
        {nil, SAVESLOT_NONE, MENUPAGE_CHOOSE_SAVE_SLOT},
        0,
        0,
        0,
    },

    // MENUPAGE_SAVE_FAILED_2 = 24
    {
        "FET_LG",
        MENUPAGE_CHOOSE_SAVE_SLOT,
        nil,
        nil,
        MENUACTION_LABEL,
        "FEC_SVU",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
    },

    // MENUPAGE_LOAD_FAILED = 25
    {
        "FET_LG",
        MENUPAGE_NEW_GAME,
        nil,
        nil,
        MENUACTION_LABEL,
        "FEC_LUN",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NEW_GAME},
        0,
        0,
        0,
    },

    // MENUPAGE_CONTROLLER_PC = 26
    {
        "FET_CTL",
        MENUPAGE_OPTIONS,
        new CCustomScreenLayout(
            {0, 0, MENU_DEFAULT_LINE_HEIGHT, false, false, 150}),
        nil,
#ifdef PC_PLAYER_CONTROLS
        MENUACTION_CTRLMETHOD,
        "FET_STI",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC},
        320,
        150,
        MENUALIGN_CENTER,
        MENUACTION_KEYBOARDCTRLS,
        "FEC_RED",
        {nil, SAVESLOT_NONE, MENUPAGE_KEYBOARD_CONTROLS},
        0,
        0,
        MENUALIGN_CENTER,
#else
        MENUACTION_KEYBOARDCTRLS,
        "FEC_RED",
        {nil, SAVESLOT_NONE, MENUPAGE_KEYBOARD_CONTROLS},
        320,
        150,
        MENUALIGN_CENTER,
#endif
#ifdef GAMEPAD_MENU
        MENUACTION_CHANGEMENU,
        "FET_AGS",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_SETTINGS},
        0,
        0,
        MENUALIGN_CENTER,
#endif
#ifdef DETECT_JOYSTICK_MENU
        MENUACTION_CHANGEMENU,
        "FEC_JOD",
        {nil, SAVESLOT_NONE, MENUPAGE_DETECT_JOYSTICK},
        0,
        0,
        MENUALIGN_CENTER,
#endif
        MENUACTION_CHANGEMENU,
        "FEC_MOU",
        {nil, SAVESLOT_NONE, MENUPAGE_MOUSE_CONTROLS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_RESTOREDEF,
        "FET_DEF",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC},
        320,
        0,
        MENUALIGN_CENTER,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, 0},
        320,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_OPTIONS = 27
    {
        "FET_OPT",
        MENUPAGE_NONE,
        nil,
        nil,
#ifdef GTA_HANDHELD
        MENUACTION_CHANGEMENU,
        "FEO_CON",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_SETTINGS},
        320,
        132,
        MENUALIGN_CENTER,
#else
        MENUACTION_CHANGEMENU,
        "FEO_CON",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC},
        320,
        132,
        MENUALIGN_CENTER,
#endif
        MENUACTION_LOADRADIO,
        "FEO_AUD",
        {nil, SAVESLOT_NONE, MENUPAGE_SOUND_SETTINGS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEO_DIS",
        {nil, SAVESLOT_NONE, MENUPAGE_DISPLAY_SETTINGS},
        0,
        0,
        MENUALIGN_CENTER,
#ifdef GRAPHICS_MENU_OPTIONS
        MENUACTION_CHANGEMENU,
        "FET_GFX",
        {nil, SAVESLOT_NONE, MENUPAGE_GRAPHICS_SETTINGS},
        0,
        0,
        MENUALIGN_CENTER,
#endif
        MENUACTION_CHANGEMENU,
        "FEO_LAN",
        {nil, SAVESLOT_NONE, MENUPAGE_LANGUAGE_SETTINGS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_PLAYERSETUP,
        "FET_PS",
        {nil, SAVESLOT_NONE, MENUPAGE_SKIN_SELECT},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_EXIT = 28
    {
        "FET_QG",
        MENUPAGE_NONE,
        nil,
        nil,
        MENUACTION_LABEL,
        "FEQ_SRE",
        {nil, SAVESLOT_NONE, 0},
        0,
        0,
        0,
        MENUACTION_DONTCANCEL,
        "FEM_NO",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        200,
        MENUALIGN_CENTER,
        MENUACTION_CANCELGAME,
        "FEM_YES",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        225,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_START_MENU = 29
    {
        "FEM_MM",
        MENUPAGE_DISABLED,
        nil,
        nil,
        MENUACTION_CHANGEMENU,
        "FEP_STG",
        {nil, SAVESLOT_NONE, MENUPAGE_NEW_GAME},
        320,
        170,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEO_MOD",
        {nil, SAVESLOT_NONE, MENUPAGE_MODS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEP_OPT",
        {nil, SAVESLOT_NONE, MENUPAGE_OPTIONS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEP_QUI",
        {nil, SAVESLOT_NONE, MENUPAGE_EXIT},
        0,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_KEYBOARD_CONTROLS = 30
    {
        "FET_STI",
        MENUPAGE_CONTROLLER_PC,
        nil,
        nil,
    },

    // MENUPAGE_MOUSE_CONTROLS = 31
    {
        "FEC_MOU",
        MENUPAGE_CONTROLLER_PC,
        nil,
        nil,
        MENUACTION_MOUSESENS,
        "FEC_MSH",
        {nil, SAVESLOT_NONE, MENUPAGE_MOUSE_CONTROLS},
        40,
        170,
        MENUALIGN_LEFT,
        MENUACTION_INVVERT,
        "FEC_IVV",
        {nil, SAVESLOT_NONE, MENUPAGE_MOUSE_CONTROLS},
        0,
        0,
        MENUALIGN_LEFT,
#ifndef GAMEPAD_MENU
        INVERT_PAD_SELECTOR
#endif
            MENUACTION_MOUSESTEER,
        "FET_MST",
        {nil, SAVESLOT_NONE, MENUPAGE_MOUSE_CONTROLS},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, 0},
        320,
        0,
        MENUALIGN_CENTER,
        // MENUACTION_GOBACK,		"FEDS_TB",	{nil, SAVESLOT_NONE, 0},
        // 320, 260, MENUALIGN_CENTER, // original y
    },

    // MENUPAGE_PAUSE_MENU = 32
    // Save, Load and Delete are not rows here: the game's own save is the save
    // point in the world, and this menu only has room for the original rows.
    {
        "FET_PAU",
        MENUPAGE_DISABLED,
        nil,
        nil,
        MENUACTION_RESUME,
        "FEP_RES",
        {nil, SAVESLOT_NONE, 0},
        320,
        120,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEH_SGA",
        {nil, SAVESLOT_NONE, MENUPAGE_NEW_GAME},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEO_MOD",
        {nil, SAVESLOT_NONE, MENUPAGE_MODS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEH_MAP",
        {nil, SAVESLOT_NONE, MENUPAGE_MAP},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEP_STA",
        {nil, SAVESLOT_NONE, MENUPAGE_STATS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEH_BRI",
        {nil, SAVESLOT_NONE, MENUPAGE_BRIEFS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FET_OPT",
        {nil, SAVESLOT_NONE, MENUPAGE_OPTIONS},
        0,
        0,
        MENUALIGN_CENTER,
        MENUACTION_CHANGEMENU,
        "FEP_QUI",
        {nil, SAVESLOT_NONE, MENUPAGE_EXIT},
        0,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_NONE = 33
    {
        "",
        0,
        nil,
        nil,
    },

#ifdef GAMEPAD_MENU
#ifdef GTA_HANDHELD
    {
        "FET_AGS",
        MENUPAGE_OPTIONS,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        nil,
#else
    {
        "FET_AGS",
        MENUPAGE_CONTROLLER_PC,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        nil,
#endif
        MENUACTION_CTRLCONFIG,
        "FEC_CCF",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_SETTINGS},
        40,
        76,
        MENUALIGN_LEFT,
        MENUACTION_CTRLDISPLAY,
        "FEC_CDP",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        INVERT_PAD_SELECTOR MENUACTION_CTRLVIBRATION,
        "FEC_VIB",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        SELECT_CONTROLLER_TYPE MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        MENUALIGN_LEFT,
    },
#endif
#ifdef LEGACY_MENU_OPTIONS
    // MENUPAGE_DEBUG_MENU = 18
    {
        "FED_DBG",
        MENUPAGE_NONE,
        nil,
        nil,
        MENUACTION_RELOADIDE,
        "FED_RID",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_SETDBGFLAG,
        "FED_DFL",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_SWITCHBIGWHITEDEBUGLIGHT,
        "FED_DLS",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_COLLISIONPOLYS,
        "FED_SCP",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
    },

    // MENUPAGE_CONTROLLER_PC_OLD1 = 36
    {
        "FET_CTL",
        MENUPAGE_CONTROLLER_PC,
        nil,
        nil,
        MENUACTION_GETKEY,
        "FEC_PLB",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_CWL",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_CWR",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_LKT",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_PJP",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_PSP",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_TLF",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_TRG",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_CCM",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD1},
        0,
        0,
        0,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
    },

    // MENUPAGE_CONTROLLER_PC_OLD2 = 37
    {
        "FET_CTL",
        MENUPAGE_CONTROLLER_PC,
        nil,
        nil,

    },

    // MENUPAGE_CONTROLLER_PC_OLD3 = 38
    {
        "FET_CTL",
        MENUPAGE_CONTROLLER_PC,
        nil,
        nil,
        MENUACTION_GETKEY,
        "FEC_LUP",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD3},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_LDN",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD3},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_SMS",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD3},
        0,
        0,
        0,
        MENUACTION_SHOWHEADBOB,
        "FEC_GSL",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_PC_OLD3},
        0,
        0,
        0,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
    },

    // MENUPAGE_CONTROLLER_PC_OLD4 = 39
    {
        "FET_CTL",
        MENUPAGE_CONTROLLER_PC,
        nil,
        nil,

    },

    // MENUPAGE_CONTROLLER_DEBUG = 40
    {
        "FEC_DBG",
        MENUPAGE_CONTROLLER_PC,
        nil,
        nil,
        MENUACTION_GETKEY,
        "FEC_TGD",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_DEBUG},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_TDO",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_DEBUG},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_TSS",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_DEBUG},
        0,
        0,
        0,
        MENUACTION_GETKEY,
        "FEC_SMS",
        {nil, SAVESLOT_NONE, MENUPAGE_CONTROLLER_DEBUG},
        0,
        0,
        0,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
    },
#endif

#ifdef GRAPHICS_MENU_OPTIONS
    // MENUPAGE_GRAPHICS_SETTINGS
    {
        "FET_GFX",
        MENUPAGE_OPTIONS,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        GraphicsGoBack,

#ifndef GTA_HANDHELD
        MENUACTION_SCREENRES,
        "FED_RES",
        {nil, SAVESLOT_NONE, MENUPAGE_GRAPHICS_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
#endif
        MENUACTION_WIDESCREEN,
        "FED_WIS",
        {nil, SAVESLOT_NONE, MENUPAGE_GRAPHICS_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
        VIDEOMODE_SELECTOR
#ifdef LEGACY_MENU_OPTIONS
            MENUACTION_FRAMESYNC,
        "FEM_VSC",
        {nil, SAVESLOT_NONE, MENUPAGE_GRAPHICS_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
#endif
        MULTISAMPLING_SELECTOR DUALPASS_SELECTOR
#ifdef EXTENDED_COLOURFILTER
            POSTFX_SELECTORS
#elif defined LEGACY_MENU_OPTIONS
                MENUACTION_TRAILS,
        "FED_TRA",
        {nil, SAVESLOT_NONE, MENUPAGE_GRAPHICS_SETTINGS},
        0,
        0,
        MENUALIGN_LEFT,
#endif
                // the render interpolation of the frame: peds' bones, and how
                // far away an entity is still blended
                INTERP_SETTINGS_ROWS
                // the text font: its source, and the renderer that draws it
                MENUACTION_CFO_DYNAMIC,
        "FED_FSR",
        {new CCFODynamic(nil, nil, nil, FontSourceDraw, FontSourcePress)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "FED_FNT",
        {new CCFODynamic(nil, nil, nil, FontStyleDraw, FontStylePress)},
        0,
        0,
        MENUALIGN_LEFT,
                // re3.cpp inserts here pipeline selectors if coral/coral.txd exists
                // and EXTENDED_PIPELINES defined
                    MENUACTION_CFO_DYNAMIC,
        "FET_DEF",
        {new CCFODynamic(nil, nil, nil, nil, RestoreDefGraphics)},
        320,
        0,
        MENUALIGN_CENTER,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },
#endif

#ifdef DETECT_JOYSTICK_MENU
    // MENUPAGE_DETECT_JOYSTICK
    {
        "FEC_JOD",
        MENUPAGE_CONTROLLER_PC,
        new CCustomScreenLayout({0, 0, 0, false, false, 30}),
        DetectJoystickGoBack,
        MENUACTION_LABEL,
        "FEC_JPR",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_CFO_DYNAMIC,
        "FEC_JDE",
        {new CCFODynamic(nil, nil, nil, DetectJoystickDraw, nil)},
        80,
        200,
        MENUALIGN_LEFT,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        225,
        MENUALIGN_CENTER,
    },
#endif

#ifdef MISSION_REPLAY
    // MENUPAGE_MISSION_RETRY = 57 on mobile

    {
        "M_FAIL",
        MENUPAGE_DISABLED,
        nil,
        nil,
        MENUACTION_LABEL,
        "FESZ_RM",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_CHANGEMENU,
        "FEM_YES",
        {nil, SAVESLOT_NONE, MENUPAGE_LOADING_IN_PROGRESS},
        320,
        200,
        MENUALIGN_CENTER,
        MENUACTION_REJECT_RETRY,
        "FEM_NO",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        225,
        MENUALIGN_CENTER,
    },
#endif

    // MENUPAGE_MODS
    // Previous page is NONE: the menu resolves that to the pause menu in a game
    // and to the main menu otherwise, which is where this page is opened from.
    {
        "FET_MOD",
        MENUPAGE_NONE,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        nil,
        MENUACTION_CFO_DYNAMIC,
        "MEN_MPF",
        {new CCFODynamic(nil, nil, nil, ModsProfileDraw, ModsProfilePress)},
        0,
        0,
        MENUALIGN_LEFT,
        MODS_ROW_ENTRY(0, "MM01") MODS_ROW_ENTRY(1, "MM02") MODS_ROW_ENTRY(
            2, "MM03") MODS_ROW_ENTRY(3, "MM04") MODS_ROW_ENTRY(4, "MM05")
            MODS_ROW_ENTRY(5, "MM06") MENUACTION_CFO_DYNAMIC,
        "MEN_MPG",
        {new CCFODynamic(nil, nil, nil, ModsPageDraw, nil)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "MEN_PRV",
        {new CCFODynamic(nil, nil, nil, ModsPageRowDraw, ModsPageRowPress)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "MEN_MPR",
        {new CCFODynamic(nil, nil, nil, ModsReloadDraw, ModsReloadPress)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_STORY_SELECT
    // The rows are rebuilt by StoryMenuRefresh before the page is shown; this
    // is
    // the layout they are rebuilt from, and the entries that do not move.
    {
        "FET_STO",
        MENUPAGE_NONE,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        nil,
        STORY_ROW_ENTRY(0, "MS01") STORY_ROW_ENTRY(1, "MS02") STORY_ROW_ENTRY(
            2, "MS03") STORY_ROW_ENTRY(3, "MS04") STORY_ROW_ENTRY(4, "MS05")
            STORY_ROW_ENTRY(5, "MS06")
                STORY_ROW_ENTRY(6, "MS07") MENUACTION_CFO_DYNAMIC,
        "MEN_SPG",
        {new CCFODynamic(nil, nil, nil, StoryPageDraw, nil)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "MEN_PRV",
        {new CCFODynamic(nil, nil, nil, StoryPageRowDraw, StoryPageRowPress)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CHANGEMENU,
        "MEN_SST",
        {nil, SAVESLOT_NONE, MENUPAGE_NEW_GAME_RELOAD},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_LOAD_STORY_SELECT
    // Same as the new game page, one row less: a story row here picks the list
    // of saves to load, it does not start anything.
    {
        "FET_LST",
        MENUPAGE_NONE,
        new CCustomScreenLayout({40, 78, 25, true, true}),
        nil,
        STORY_ROW_ENTRY(0, "LS01") STORY_ROW_ENTRY(1, "LS02") STORY_ROW_ENTRY(
            2, "LS03") STORY_ROW_ENTRY(3, "LS04") STORY_ROW_ENTRY(4, "LS05")
            STORY_ROW_ENTRY(5, "LS06")
                STORY_ROW_ENTRY(6, "LS07") MENUACTION_CFO_DYNAMIC,
        "MEN_SPG",
        {new CCFODynamic(nil, nil, nil, StoryPageDraw, nil)},
        0,
        0,
        MENUALIGN_LEFT,
        MENUACTION_CFO_DYNAMIC,
        "MEN_PRV",
        {new CCFODynamic(nil, nil, nil, StoryPageRowDraw, StoryPageRowPress)},
        0,
        0,
        MENUALIGN_LEFT,
        // the new game page starts what was picked, this one does not: the row
        // keeps the indices of the two pages the same and is never shown
        MENUACTION_NOTHING,
        "",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        0,
        0,
        0,
        MENUACTION_GOBACK,
        "FEDS_TB",
        {nil, SAVESLOT_NONE, MENUPAGE_NONE},
        320,
        0,
        MENUALIGN_CENTER,
    },

    // MENUPAGE_OUTRO = 34
    {
        "",
        0,
        nil,
        nil,
    },
};

#endif
#endif
