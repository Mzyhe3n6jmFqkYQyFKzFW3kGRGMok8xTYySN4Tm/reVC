#include <csignal>
#define WITHWINDOWS
#include "common.h"
#include "win/crashdump.h"
#if defined DETECT_JOYSTICK_MENU && defined XINPUT
#include <xinput.h>
#if !defined(PSAPI_VERSION) || (PSAPI_VERSION > 1)
#pragma comment(lib, "Xinput9_1_0.lib")
#else
#pragma comment(lib, "Xinput.lib")
#endif
#endif
#include "AnimManager.h"
#include "Automobile.h"
#include "Bike.h"
#include "Boat.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "Clock.h"
#include "Clouds.h"
#include "Coronas.h"
#include "CoralLights.h"
#include "CoralShadow.h"
#include "testbridge.h"
#include "ColStore.h"
#include "ControllerConfig.h"
#include "Credits.h"
#include "Debug.h"
#include "FileMgr.h"
#include "Font.h"
#include "Frontend.h"
#include "Gps.h"
#include "Heli.h"
#include "Hud.h"
#include "IniFile.h"
#include "interp.h"
#include "Language.h"
#include "LodGen.h"
#include "MBlur.h"
#include "MemoryHeap.h"
#include "ModelIndices.h"
#include "Occlusion.h"
#include "Pad.h"
#include "PathFind.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Population.h"
#include "Radar.h"
#include "Renderer.h"
#include "SceneEdit.h"
#include "Script.h"
#include "Streaming.h"
#include "Timecycle.h"
#include "TxdStore.h"
#include "TrueTypeFont.h"
#include "Vehicle.h"
#include "WaterLevel.h"
#include "Weather.h"
#include "World.h"
#include "ZoneCull.h"
#include "Zones.h"
#include "coral.h"
#include "neopipes.h"
#include "debugmenu.h"
#include "main.h"
#include "postfx.h"
#include "CoralAO.h"
#include "CoralHDR.h"
#include "CoralMaterials.h"
#include "CoralWater.h"

#include "crossplatform.h"

#ifndef _WIN32
#include "assert.h"
#include <stdarg.h>
#endif

#include <list>

#ifdef RWLIBS
extern "C" int vsprintf(char *const _Buffer, char const *const _Format,
                        va_list _ArgList);
#endif

#ifdef USE_PS2_RAND
unsigned long long myrand_seed = 1;
#else
unsigned long int myrand_seed = 1;
#endif

int myrand(void) {
#ifdef USE_PS2_RAND
  // Use our own implementation of rand, stolen from PS2
  myrand_seed = 0x5851F42D4C957F2D * myrand_seed + 1;
  return ((myrand_seed >> 32) & 0x7FFFFFFF);
#else
  // or original codewarrior rand
  myrand_seed = myrand_seed * 1103515245 + 12345;
  return ((myrand_seed >> 16) & 0x7FFF);
#endif
}

void mysrand(unsigned int seed) { myrand_seed = seed; }

#ifdef CUSTOM_FRONTEND_OPTIONS
#include "frontendoption.h"


#ifdef EXTENDED_PIPELINES
// The vehicle-pipeline select offers MatFX and Coral. Neo keeps its enum value
// but is not offered: a car's reflection is Coral's material work from here on,
// and the Neo code stays in the tree for reference until Coral is mature.
static int8 vehPipelineSelect;
static void VehiclePipelineChange(int8 before, int8 after) {
  (void)before;
  CustomPipes::VehiclePipeSwitch = after == 0 ? CustomPipes::VEHICLEPIPE_MATFX
                                              : CustomPipes::VEHICLEPIPE_CORAL;
}
#endif

void CustomFrontendOptionsPopulate(void) {
  // Most of custom options are done statically in MenuScreensCustom.cpp, we add
  // them here only if they're dependent to extra files

  int fd;
  // These work only if the pipeline's folder is there, so they're dynamically
  // added: Neo reads neo/, Coral reads coral/.
#ifdef EXTENDED_PIPELINES
  // Neo is retired as an option: the vehicle pipeline is MatFX or Coral, and a
  // car's reflection is Coral's material work from here on. The Neo code stays
  // in the tree for reference and is deleted once Coral is mature, so it holds
  // its enum value but is no longer offered.
  const char *vehPipelineNames[] = {"FED_MFX", "FED_CRL"};
  const char *off_on[] = {"FEM_OFF", "FEM_ON"};
#if defined ANDROID
  CFileMgr::ChangeDir("\\");
#endif
  fd = CFileMgr::OpenFile("neo/neo.txd", "r");
  if (fd) {
#ifdef GRAPHICS_MENU_OPTIONS
    FrontendOptionSetCursor(MENUPAGE_GRAPHICS_SETTINGS, -3, false);
#else
    FrontendOptionSetCursor(MENUPAGE_DISPLAY_SETTINGS, -3, false);
#endif
    // One selector for the whole family: MatFX, Neo or Coral.
    vehPipelineSelect =
        CustomPipes::VehiclePipeSwitch == CustomPipes::VEHICLEPIPE_CORAL ? 1 : 0;
    FrontendOptionAddSelect("FED_VPL", 0, 0, MENUALIGN_LEFT, vehPipelineNames,
                            ARRAY_SIZE(vehPipelineNames),
                            (int8 *)&vehPipelineSelect, false,
                            VehiclePipelineChange, "Graphics",
                            "VehiclePipeline");
    FrontendOptionAddSelect("FED_PRM", 0, 0, MENUALIGN_LEFT, off_on, 2,
                            (int8 *)&NeoPipes::RimlightEnable, false, nil,
                            "Graphics", "NeoRimLight");
    FrontendOptionAddSelect("FED_WLM", 0, 0, MENUALIGN_LEFT, off_on, 2,
                            (int8 *)&NeoPipes::LightmapEnable, false, nil,
                            "Graphics", "NeoLightMaps");
    FrontendOptionAddSelect("FED_RGL", 0, 0, MENUALIGN_LEFT, off_on, 2,
                            (int8 *)&NeoPipes::GlossEnable, false, nil,
                            "Graphics", "NeoRoadGloss");
    CFileMgr::CloseFile(fd);
  }
  // Coral's own switches live under [Coral]; only the master switch and the
  // three that the shaded pass folds in are worth a frontend row, and they are
  // added whether or not coral/ exists, because the defaults work without it.
#ifdef GRAPHICS_MENU_OPTIONS
  FrontendOptionSetCursor(MENUPAGE_GRAPHICS_SETTINGS, -3, false);
#else
  FrontendOptionSetCursor(MENUPAGE_DISPLAY_SETTINGS, -3, false);
#endif
  FrontendOptionAddSelect("FED_CRL", 0, 0, MENUALIGN_LEFT, off_on, 2,
                          (int8 *)&Coral::Enabled, false, nil, "Coral",
                          "Enabled");
  FrontendOptionAddSelect("FED_PBR", 0, 0, MENUALIGN_LEFT, off_on, 2,
                          (int8 *)&Coral::UsePbr, false, nil, "Coral", "Pbr");
#endif
  // The languages are not added here: the language page is built from the
  // lang/*.toml files, so a file that is there is offered and one that is not
  // is not, whatever install this is.
}
#endif

#include "toml.hpp"

// The settings file is TOML, parsed with toml++. It is the only settings file
// this build reads: the retail gta_vc.set and the reVC.ini that replaced it for
// a while are not looked at.
#ifdef __APPLE__
static const char *GetINIFilePath() {
  static char path[PATH_MAX];
  int length =
      snprintf(path, sizeof(path), "%s/revc.toml", GetMacOSUserFilesFolder());
  return length >= 0 && length < (int)sizeof(path) ? path : "revc.toml";
}

static const char *kSettingsFile = nil; // filled in by the first call
#else
static const char kSettingsFile[] = "revc.toml";
#endif

toml::table cfg;

#ifdef __APPLE__
static const char *SettingsFile(void) {
  if (kSettingsFile == nil)
    kSettingsFile = GetINIFilePath();
  return kSettingsFile;
}
#else
static const char *SettingsFile(void) { return kSettingsFile; }
#endif

// The section a setting belongs to, created on first use. toml::table's
// operator[] is a view, so growing the document goes through this.
static toml::table &Section(const char *cat) {
  if (toml::node *node = cfg.get(cat); node != nil && node->is_table())
    return *node->as_table();
  cfg.insert_or_assign(cat, toml::table{});
  return *cfg.get(cat)->as_table();
}

// Reads the settings. Returns false when there is no settings file at all.
static bool ReadSettings(void) {
  try {
    cfg = toml::parse_file(SettingsFile());
    return true;
  } catch (const toml::parse_error &error) {
    LOGW(LOGCAT_DEFAULT, "settings: %s: %s\n", SettingsFile(), error.description().data());
  }
  return false;
}

// One value straight from the file, for systems that start before the settings
// are loaded (streaming picks its memory budget much earlier than the menu).
bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out) {
  try {
    toml::table settings = toml::parse_file(file);
    toml::node *section = settings.get(cat);
    if (section == nil || !section->is_table())
      return false;
    toml::node *node = section->as_table()->get(key);
    if (node == nil)
      return false;
    uint32 value = 0;
    if (auto number = node->value<int64_t>())
      value = (uint32)*number;
    else if (auto text = node->value<std::string>())
      value = strtoul(text->c_str(), nil, 0);
    else if (auto number = node->value<double>())
      value = (uint32)*number;
    *out = value;
    return true;
  } catch (const toml::parse_error &) {
    return false;
  }
}

// A string straight from the file, for the settings a system reads before the
// menu has loaded the table: the logger's own level and file, for one.
bool ReadSettingStringFromFile(const char *file, const char *cat,
                               const char *key, char *out, int size) {
  try {
    toml::table settings = toml::parse_file(file);
    toml::node *section = settings.get(cat);
    if (section == nil || !section->is_table())
      return false;
    toml::node *node = section->as_table()->get(key);
    if (node == nil)
      return false;
    auto text = node->value<std::string>();
    if (!text)
      return false;
    snprintf(out, size, "%s", text->c_str());
    return true;
  } catch (const toml::parse_error &) {
    return false;
  }
}

#ifdef __APPLE__
bool ReadGamePathFromINI(char *path, size_t pathSize) {
  try {
    toml::table settings = toml::parse_file(SettingsFile());
    toml::node *gamePath = settings["General"]["GamePath"].node();
    if (gamePath == nil)
      return false;
    auto text = gamePath->value<std::string>();
    if (!text)
      return false;
    int length = snprintf(path, pathSize, "%s", text->c_str());
    return length >= 0 && length < (int)pathSize;
  } catch (const toml::parse_error &) {
    return false;
  }
}

void WriteGamePathToINI(const char *path) {
  toml::table settings;
  try {
    settings = toml::parse_file(SettingsFile());
  } catch (const toml::parse_error &) {
  }
  settings.insert_or_assign("General", toml::table{{"GamePath", path}});
  std::ofstream file(SettingsFile());
  if (file)
    file << settings;
}
#endif

// One lookup for every type. Values written by the game are typed, but a hand
// edited file may use a string where a number was expected, so everything is
// turned back into text and converted the way the callers always did.
static const toml::node *LookupIni(const char *cat, const char *key) {
  toml::node *section = cfg.get(cat);
  if (section == nil || !section->is_table())
    return nil;
  return section->as_table()->get(key);
}

static std::string NodeText(const toml::node *node) {
  if (node->is_string()) {
    if (auto text = node->value<std::string>())
      return *text;
  } else if (node->is_boolean()) {
    if (auto flag = node->value<bool>())
      return *flag ? "true" : "false";
  } else if (node->is_integer()) {
    if (auto number = node->value<int64_t>())
      return std::to_string(*number);
  } else if (node->is_floating_point()) {
    if (auto number = node->value<double>()) {
      char temp[64];
      sprintf(temp, "%f", *number);
      return temp;
    }
  }
  return "";
}

bool ReadIniIfExists(const char *cat, const char *key, uint32 *out) {
  const toml::node *node = LookupIni(cat, key);
  if (node == nil)
    return false;
  *out = strtoul(NodeText(node).c_str(), nil, 0);
  return true;
}

bool ReadIniIfExists(const char *cat, const char *key, uint8 *out) {
  const toml::node *node = LookupIni(cat, key);
  if (node == nil)
    return false;
  *out = strtoul(NodeText(node).c_str(), nil, 0);
  return true;
}

bool ReadIniIfExists(const char *cat, const char *key, bool *out) {
  const toml::node *node = LookupIni(cat, key);
  if (node == nil)
    return false;
  std::string text = NodeText(node);
  *out = text == "true" || strtoul(text.c_str(), nil, 0) != 0;
  return true;
}

bool ReadIniIfExists(const char *cat, const char *key, int32 *out) {
  const toml::node *node = LookupIni(cat, key);
  if (node == nil)
    return false;
  *out = strtol(NodeText(node).c_str(), nil, 0);
  return true;
}

bool ReadIniIfExists(const char *cat, const char *key, int8 *out) {
  const toml::node *node = LookupIni(cat, key);
  if (node == nil)
    return false;
  *out = strtol(NodeText(node).c_str(), nil, 0);
  return true;
}

bool ReadIniIfExists(const char *cat, const char *key, float *out) {
  const toml::node *node = LookupIni(cat, key);
  if (node == nil)
    return false;
  *out = strtof(NodeText(node).c_str(), nil);
  return true;
}

bool ReadIniIfExists(const char *cat, const char *key, char *out, int size) {
  const toml::node *node = LookupIni(cat, key);
  if (node == nil)
    return false;
  std::string text = NodeText(node);
  strncpy(out, text.c_str(), size - 1);
  out[size - 1] = '\0';
  return true;
}

void StoreIni(const char *cat, const char *key, uint32 val) {
  Section(cat).insert_or_assign(key, (int64_t)val);
}

void StoreIni(const char *cat, const char *key, uint8 val) {
  Section(cat).insert_or_assign(key, (int64_t)val);
}

void StoreIni(const char *cat, const char *key, int32 val) {
  Section(cat).insert_or_assign(key, (int64_t)val);
}

void StoreIni(const char *cat, const char *key, int8 val) {
  Section(cat).insert_or_assign(key, (int64_t)val);
}

void StoreIni(const char *cat, const char *key, float val) {
  Section(cat).insert_or_assign(key, (double)val);
}

void StoreIni(const char *cat, const char *key, char *val, int size) {
  Section(cat).insert_or_assign(key, std::string(val));
}

const char *iniControllerActions[] = {"PED_FIREWEAPON",
                                      "PED_CYCLE_WEAPON_RIGHT",
                                      "PED_CYCLE_WEAPON_LEFT",
                                      "GO_FORWARD",
                                      "GO_BACK",
                                      "GO_LEFT",
                                      "GO_RIGHT",
                                      "PED_SNIPER_ZOOM_IN",
                                      "PED_SNIPER_ZOOM_OUT",
                                      "VEHICLE_ENTER_EXIT",
                                      "CAMERA_CHANGE_VIEW_ALL_SITUATIONS",
                                      "PED_JUMPING",
                                      "PED_SPRINT",
                                      "PED_LOOKBEHIND",
                                      "PED_DUCK",
                                      "PED_ANSWER_PHONE",
#ifdef BIND_VEHICLE_FIREWEAPON
                                      "VEHICLE_FIREWEAPON",
#endif
                                      "VEHICLE_ACCELERATE",
                                      "VEHICLE_BRAKE",
                                      "VEHICLE_CHANGE_RADIO_STATION",
                                      "VEHICLE_HORN",
                                      "TOGGLE_SUBMISSIONS",
                                      "VEHICLE_HANDBRAKE",
                                      "PED_1RST_PERSON_LOOK_LEFT",
                                      "PED_1RST_PERSON_LOOK_RIGHT",
                                      "VEHICLE_LOOKLEFT",
                                      "VEHICLE_LOOKRIGHT",
                                      "VEHICLE_LOOKBEHIND",
                                      "VEHICLE_TURRETLEFT",
                                      "VEHICLE_TURRETRIGHT",
                                      "VEHICLE_TURRETUP",
                                      "VEHICLE_TURRETDOWN",
                                      "PED_CYCLE_TARGET_LEFT",
                                      "PED_CYCLE_TARGET_RIGHT",
                                      "PED_CENTER_CAMERA_BEHIND_PLAYER",
                                      "PED_LOCK_TARGET",
                                      "NETWORK_TALK",
                                      "PED_1RST_PERSON_LOOK_UP",
                                      "PED_1RST_PERSON_LOOK_DOWN",
                                      "_CONTROLLERACTION_36",
                                      "TOGGLE_DPAD",
                                      "SWITCH_DEBUG_CAM_ON",
                                      "TAKE_SCREEN_SHOT",
                                      "SHOW_MOUSE_POINTER_TOGGLE",
                                      "UNKNOWN_ACTION"};

const char *iniControllerTypes[] = {"kbd:", "2ndKbd:", "mouse:", "joy:"};

const char *iniMouseButtons[] = {"LEFT",    "MIDDLE", "RIGHT", "WHLUP",
                                 "WHLDOWN", "X1",     "X2"};

const char *iniKeyboardButtons[] = {
    "ESC",     "F1",      "F2",     "F3",       "F4",       "F5",
    "F6",      "F7",      "F8",     "F9",       "F10",      "F11",
    "F12",     "INS",     "DEL",    "HOME",     "END",      "PGUP",
    "PGDN",    "UP",      "DOWN",   "LEFT",     "RIGHT",    "DIVIDE",
    "TIMES",   "PLUS",    "MINUS",  "PADDEL",   "PADEND",   "PADDOWN",
    "PADPGDN", "PADLEFT", "PAD5",   "NUMLOCK",  "PADRIGHT", "PADHOME",
    "PADUP",   "PADPGUP", "PADINS", "PADENTER", "SCROLL",   "PAUSE",
    "BACKSP",  "TAB",     "CAPSLK", "ENTER",    "LSHIFT",   "RSHIFT",
    "SHIFT",   "LCTRL",   "RCTRL",  "LALT",     "RALT",     "LWIN",
    "RWIN",    "APPS",    "NULL"};

void LoadINIControllerSettings() {
#ifdef DETECT_JOYSTICK_MENU
#ifdef XINPUT
  int storedJoy1 = -1;
  if (ReadIniIfExists("Controller", "JoystickName", &storedJoy1)) {
    CPad::XInputJoy1 = -1;
    CPad::XInputJoy2 = -1;
    XINPUT_STATE xstate;
    memset(&xstate, 0, sizeof(XINPUT_STATE));

    // Firstly confirm & set joy 1
    if (XInputGetState(storedJoy1, &xstate) == ERROR_SUCCESS) {
      CPad::XInputJoy1 = storedJoy1;
    }

    for (int i = 0; i <= 3; i++) {
      if (XInputGetState(i, &xstate) == ERROR_SUCCESS) {
        if (CPad::XInputJoy1 == -1)
          CPad::XInputJoy1 = i;
        else if (CPad::XInputJoy2 == -1 && i != CPad::XInputJoy1)
          CPad::XInputJoy2 = i;
      }
    }

    // There is no plug event on XInput, so let's leave XInputJoy1/2 as 0/1
    // respectively, and hotplug will be possible.
    if (CPad::XInputJoy1 == -1) {
      CPad::XInputJoy1 = 0;
      CPad::XInputJoy2 = 1;
    } else if (CPad::XInputJoy2 == -1) {
      CPad::XInputJoy2 = (CPad::XInputJoy1 + 1) % 4;
    }
  }
#else
  ReadIniIfExists("Controller", "JoystickName", gSelectedJoystickName, 128);
#endif
#endif
  // force to default GTA behaviour (never overwrite bindings on joy
  // change/initialization) if user init'ed/set bindings before we introduced
  // that
  if (!ReadIniIfExists("Controller", "PadButtonsInited",
                       &ControlsManager.ms_padButtonsInited)) {
    toml::node *bindings = cfg.get("Bindings");
    bool hasBindings = bindings != nil && bindings->is_table() &&
                       !bindings->as_table()->empty();
    ControlsManager.ms_padButtonsInited = hasBindings ? 16 : 0;
  }

  for (int32 i = 0; i < MAX_CONTROLLERACTIONS; i++) {
    char value[128];
    if (ReadIniIfExists("Bindings", iniControllerActions[i], value, 128)) {
      for (int32 j = 0; j < MAX_CONTROLLERTYPES; j++) {
        ControlsManager.ClearSettingsAssociatedWithAction((e_ControllerAction)i,
                                                          (eControllerType)j);
      }

      for (char *binding = strtok(value, ", "); binding != nil;
           binding = strtok(nil, ", ")) {
        int contType = -1;
        for (int32 k = 0; k < ARRAY_SIZE(iniControllerTypes); k++) {
          int len = strlen(iniControllerTypes[k]);
          if (strncmp(binding, iniControllerTypes[k], len) == 0) {
            contType = k;
            binding += len;
            break;
          }
        }
        if (contType == -1)
          continue;

        int contKey;
        if (contType == JOYSTICK) {
          char *temp;
          contKey = strtol(binding, &temp, 0);

        } else if (contType == KEYBOARD || contType == OPTIONAL_EXTRA) {
          if (strlen(binding) == 1) {
            contKey = binding[0];
          } else if (strcmp(binding, "SPC") == 0) {
            contKey = ' ';
          } else {
            for (int32 k = 0; k < ARRAY_SIZE(iniKeyboardButtons); k++) {
              if (strcmp(binding, iniKeyboardButtons[k]) == 0) {
                contKey = 1000 + k;
                break;
              }
            }
          }
        } else if (contType == MOUSE) {
          for (int32 k = 0; k < ARRAY_SIZE(iniMouseButtons); k++) {
            if (strcmp(binding, iniMouseButtons[k]) == 0) {
              contKey = 1 + k;
              break;
            }
          }
        }

        ControlsManager.SetControllerKeyAssociatedWithAction(
            (e_ControllerAction)i, contKey, (eControllerType)contType);
      }
    }
  }
}

void SaveINIControllerSettings() {
  for (int32 i = 0; i < MAX_CONTROLLERACTIONS; i++) {
    char value[128] = {'\0'};

    // upper limit should've been GetNumOfSettingsForAction(i), but sadly even
    // R* doesn't use it's own system correctly, and there are gaps between
    // orders.
    for (int32 j = SETORDER_1; j < MAX_SETORDERS; j++) {

      // We respect the m_ContSetOrder, and join/implode/order the bindings
      // according to that; using comma as seperator.
      for (int32 k = 0; k < MAX_CONTROLLERTYPES; k++) {
        if (ControlsManager.m_aSettings[i][k].m_ContSetOrder == j) {
          char next[32];
          if (k == JOYSTICK) {
            snprintf(next, 32, "%s%d,", iniControllerTypes[k],
                     ControlsManager.m_aSettings[i][k].m_Key);

          } else if (k == KEYBOARD || k == OPTIONAL_EXTRA) {
            if (ControlsManager.m_aSettings[i][k].m_Key == ' ')
              snprintf(next, 32, "%sSPC,", iniControllerTypes[k]);
            else if (ControlsManager.m_aSettings[i][k].m_Key < 256)
              snprintf(next, 32, "%s%c,", iniControllerTypes[k],
                       ControlsManager.m_aSettings[i][k].m_Key);
            else
              snprintf(
                  next, 32, "%s%s,", iniControllerTypes[k],
                  iniKeyboardButtons[ControlsManager.m_aSettings[i][k].m_Key -
                                     1000]);

          } else if (k == MOUSE) {
            snprintf(
                next, 32, "%s%s,", iniControllerTypes[k],
                iniMouseButtons[ControlsManager.m_aSettings[i][k].m_Key - 1]);
          }
          strcat(value, next);
          break;
        }
      }
    }
    int len = strlen(value);
    if (len > 0)
      value[len - 1] = '\0'; // to remove comma

    StoreIni("Bindings", iniControllerActions[i], value, 128);
  }

#ifdef DETECT_JOYSTICK_MENU
#ifdef XINPUT
  StoreIni("Controller", "JoystickName", CPad::XInputJoy1);
#else
  StoreIni("Controller", "JoystickName", gSelectedJoystickName, 128);
#endif
#endif
  StoreIni("Controller", "PadButtonsInited",
           ControlsManager.ms_padButtonsInited);

  // toml++ writes the document; the next read parses it the same way
  std::ofstream file(SettingsFile());
  if (file) {
    file << "# reVC settings. The game rewrites this file, so comments added "
            "by hand are lost.\n";
    file << cfg;
  }
}

bool LoadINISettings() {
  if (!ReadSettings())
    return false;

  // Settings that no longer exist. Leaving the keys in the file would make it
  // describe options this build does not have; the frame limiter is gone with
  // the 30 fps cap and the island loading knob with the island LOD models.
  if (toml::node *graphics = cfg.get("Graphics");
      graphics != nil && graphics->is_table()) {
    graphics->as_table()->erase("FrameLimiter");
    graphics->as_table()->erase("IslandLoading");
  }

#ifdef IMPROVED_VIDEOMODE
  ReadIniIfExists("VideoMode", "Width", &FrontEndMenuManager.m_nPrefsWidth);
  ReadIniIfExists("VideoMode", "Height", &FrontEndMenuManager.m_nPrefsHeight);
  ReadIniIfExists("VideoMode", "Depth", &FrontEndMenuManager.m_nPrefsDepth);
  ReadIniIfExists("VideoMode", "Subsystem",
                  &FrontEndMenuManager.m_nPrefsSubsystem);
  // Windowed mode is loaded below in CUSTOM_FRONTEND_OPTIONS section
#else
  ReadIniIfExists("Graphics", "VideoMode",
                  &FrontEndMenuManager.m_nDisplayVideoMode);
#endif
  ReadIniIfExists("Controller", "HeadBob1stPerson", &TheCamera.m_bHeadBob);
  ReadIniIfExists("Controller", "HorizantalMouseSens",
                  &TheCamera.m_fMouseAccelHorzntl);
  ReadIniIfExists("Controller", "InvertMouseVertically",
                  &MousePointerStateHelper.bInvertVertically);
  ReadIniIfExists("Controller", "DisableMouseSteering",
                  &CVehicle::m_bDisableMouseSteering);
  ReadIniIfExists("Controller", "Vibration",
                  &FrontEndMenuManager.m_PrefsUseVibration);
  ReadIniIfExists("Audio", "SfxVolume", &FrontEndMenuManager.m_PrefsSfxVolume);
  ReadIniIfExists("Audio", "MusicVolume",
                  &FrontEndMenuManager.m_PrefsMusicVolume);
  ReadIniIfExists("Audio", "MP3BoostVolume",
                  &FrontEndMenuManager.m_PrefsMP3BoostVolume);
  ReadIniIfExists("Audio", "Radio", &FrontEndMenuManager.m_PrefsRadioStation);
#ifdef EXTERNAL_3D_SOUND
  ReadIniIfExists("Audio", "SpeakerType", &FrontEndMenuManager.m_PrefsSpeakers);
  ReadIniIfExists("Audio", "Provider",
                  &FrontEndMenuManager.m_nPrefsAudio3DProviderIndex);
#endif
  ReadIniIfExists("Audio", "DynamicAcoustics", &FrontEndMenuManager.m_PrefsDMA);
  ReadIniIfExists("Display", "Brightness",
                  &FrontEndMenuManager.m_PrefsBrightness);
  ReadIniIfExists("Display", "DrawDistance", &FrontEndMenuManager.m_PrefsLOD);
  {
    float farClipScale = CDraw::GetFarClipScale();
    ReadIniIfExists("Display", "FarClipScale", &farClipScale);
    if (!(farClipScale > 0.0f))
      farClipScale = 1.0f;
    if (farClipScale < FARCLIP_MIN)
      farClipScale = FARCLIP_MIN;
    if (farClipScale > FARCLIP_MAX)
      farClipScale = FARCLIP_MAX;
    CDraw::SetFarClipScale(farClipScale);
  }
  ReadIniIfExists("Display", "Subtitles",
                  &FrontEndMenuManager.m_PrefsShowSubtitles);
  ReadIniIfExists("Graphics", "AspectRatio",
                  &FrontEndMenuManager.m_PrefsUseWideScreen);
#ifdef LEGACY_MENU_OPTIONS
  ReadIniIfExists("Graphics", "VSync", &FrontEndMenuManager.m_PrefsVsyncDisp);
  ReadIniIfExists("Graphics", "Trails", &CMBlur::BlurOn);
#endif
  ReadIniIfExists("General", "SkinFile", FrontEndMenuManager.m_PrefsSkinFile,
                  256);
  ReadIniIfExists("Controller", "Method", &FrontEndMenuManager.m_ControlMethod);
  ReadIniIfExists("Display", "ShowHud", &FrontEndMenuManager.m_PrefsShowHud);
  ReadIniIfExists("Display", "RadarMode",
                  &FrontEndMenuManager.m_PrefsRadarMode);
  ReadIniIfExists("Display", "ShowLegends",
                  &FrontEndMenuManager.m_PrefsShowLegends);
  {
    // The text font: where its file comes from and which renderer draws it.
    // Both are names in the file, so a hand edit reads as a word.
    char fontName[16];
    if (ReadIniIfExists("Display", "FontSource", fontName, sizeof(fontName)))
      CTrueTypeFonts::SetSource(CTrueTypeFonts::SourceFromName(fontName));
    if (ReadIniIfExists("Display", "FontStyle", fontName, sizeof(fontName)))
      CTrueTypeFonts::SetRenderer(CTrueTypeFonts::RendererFromName(fontName));
    if (ReadIniIfExists("Display", "ZoneFont", fontName, sizeof(fontName)))
      CTrueTypeFonts::SetZoneFont(CTrueTypeFonts::ZoneFontFromName(fontName));
  }

#ifdef EXTENDED_COLOURFILTER
  ReadIniIfExists("PostFX", "Intensity", &CPostFX::Intensity);
#endif
#ifdef EXTENDED_PIPELINES
  {
    // Neo: the pipeline that was here before Coral, with its own settings and
    // its own look. Both are read every start; the selector below decides which
    // one attaches to the world.
    ReadIniIfExists("CustomPipesValues", "NeoVehicleShininess",
                    &NeoPipes::VehicleShininess);
    ReadIniIfExists("CustomPipesValues", "NeoVehicleSpecularity",
                    &NeoPipes::VehicleSpecularity);
    ReadIniIfExists("CustomPipesValues", "RimlightMult",
                    &NeoPipes::RimlightMult);
    ReadIniIfExists("CustomPipesValues", "LightmapMult",
                    &NeoPipes::LightmapMult);
    ReadIniIfExists("CustomPipesValues", "GlossMult", &NeoPipes::GlossMult);
    ReadIniIfExists("Graphics", "NeoRimLight", &NeoPipes::RimlightEnable);
    ReadIniIfExists("Graphics", "NeoLightMaps", &NeoPipes::LightmapEnable);
    ReadIniIfExists("Graphics", "NeoRoadGloss", &NeoPipes::GlossEnable);

    // Coral: the shaded pipeline, its options and the material guesses that
    // stand in for the metalness and roughness the game's materials do not
    // have. Off unless the file says otherwise.
    ReadIniIfExists("Coral", "Enabled", &Coral::Enabled);
    ReadIniIfExists("Coral", "Pbr", &Coral::UsePbr);
    ReadIniIfExists("Coral", "VehicleMetalness", &Coral::VehicleMetalness);
    ReadIniIfExists("Coral", "VehicleRoughness", &Coral::VehicleRoughness);
    ReadIniIfExists("Coral", "WorldMetalness", &Coral::WorldMetalness);
    ReadIniIfExists("Coral", "WorldRoughness", &Coral::WorldRoughness);
    ReadIniIfExists("Coral", "SunIntensity", &Coral::SunIntensity);
  ReadIniIfExists("Coral", "AmbientShare", &Coral::AmbientShare);
  ReadIniIfExists("Coral", "GroundBounce", &Coral::GroundBounce);
  ReadIniIfExists("Coral", "Hdr", &CoralHDR::Hdr);
  ReadIniIfExists("Coral", "Exposure", &CoralHDR::Exposure);
  ReadIniIfExists("Coral", "ToneMap", &CoralHDR::ToneMap);
  ReadIniIfExists("Coral", "Bloom", &CoralHDR::Bloom);
  ReadIniIfExists("Coral", "Adapt", &CoralHDR::Adapt);
    ReadIniIfExists("Coral", "DebugView", &Coral::DebugView);
  ReadIniIfExists("Coral", "DebugZeroLights", &Coral::DebugZeroLights);
    ReadIniIfExists("Coral", "LightMaps", &Coral::LightmapEnable);
    ReadIniIfExists("Coral", "LightmapMult", &Coral::LightmapMult);
    ReadIniIfExists("Coral", "RoadGloss", &Coral::GlossEnable);
    ReadIniIfExists("Coral", "GlossMult", &Coral::GlossMult);
    ReadIniIfExists("Coral", "NormalMaps", &Coral::NormalMaps);
    ReadIniIfExists("Coral", "NormalStrength", &Coral::NormalStrength);
    // The emitter's own brightness: the pair for the lamp glow is this at 4 and
    // at 0, and nothing else in the frame changes between them.
    ReadIniIfExists("Coral", "EmitterStrength", &CoralLights::EmitterStrength);
    ReadIniIfExists("Coral", "MaterialMaps", &Coral::MaterialMaps);
    ReadIniIfExists("Coral", "MaterialAO", &Coral::MaterialAO);

    // The one selector for the whole family. A word reads as a word and a
    // number - which is what the frontend select saves - reads as the enum it
    // always was, because the value arrives as text either way.
    char pipelineName[16];
    int32 pipeline = CustomPipes::VEHICLEPIPE_MATFX;
    if (ReadIniIfExists("Graphics", "VehiclePipeline", pipelineName,
                        sizeof(pipelineName))) {
      char *end = nil;
      long number = strtol(pipelineName, &end, 0);
      if (end != pipelineName && *end == '\0') {
        // The select offers two entries now, so 1 is Coral; a legacy 2 was Neo
        // and maps to Coral as well, since Neo is no longer reachable.
        pipeline = number == 0 ? CustomPipes::VEHICLEPIPE_MATFX
                               : CustomPipes::VEHICLEPIPE_CORAL;
      }
      else if (cpstricmp(pipelineName, "neo") == 0)
        pipeline = CustomPipes::VEHICLEPIPE_NEO;
      else if (cpstricmp(pipelineName, "coral") == 0)
        pipeline = CustomPipes::VEHICLEPIPE_CORAL;
      else
        pipeline = CustomPipes::VEHICLEPIPE_MATFX;
      if (pipeline < CustomPipes::VEHICLEPIPE_MATFX ||
          pipeline > CustomPipes::VEHICLEPIPE_CORAL)
        pipeline = CustomPipes::VEHICLEPIPE_MATFX;
    } else if (ReadIniIfExists("Graphics", "VehiclePipeline", &pipeline)) {
      if (pipeline < CustomPipes::VEHICLEPIPE_MATFX ||
          pipeline > CustomPipes::VEHICLEPIPE_CORAL)
        pipeline = CustomPipes::VEHICLEPIPE_MATFX;
    }
    // Coral off cannot be selected; the pipeline and the switch are one thing.
    if (pipeline == CustomPipes::VEHICLEPIPE_CORAL && !Coral::Enabled)
      pipeline = CustomPipes::VEHICLEPIPE_MATFX;
    CustomPipes::VehiclePipeSwitch = pipeline;

    static const char *pipelineNames[] = {"MatFX", "Neo", "Coral"};
    LOGI(LOGCAT_DEFAULT, "graphics: pipeline %s\n",
         pipelineNames[CustomPipes::VehiclePipeSwitch]);
  }
#endif
  ReadIniIfExists("Rendering", "BackfaceCulling", &gBackfaceCulling);
  ReadIniIfExists("Rendering", "CoronaBatch", &gbBatchedCoronas);
#ifdef NEW_RENDERER
  ReadIniIfExists("Rendering", "NewRenderer", &gbNewRenderer);
#endif
  ReadIniIfExists("Lod", "Enabled", &LodGen::Enabled);
  ReadIniIfExists("Lod", "Distance", &LodGen::Distance);
  ReadIniIfExists("Lod", "FarDistance", &LodGen::FarDistance);
  ReadIniIfExists("Lod", "CoarseDistance", &LodGen::CoarseDistance);
  ReadIniIfExists("Lod", "Detail1", &LodGen::Detail[LodGen::LEVEL_L1]);
  ReadIniIfExists("Lod", "Detail2", &LodGen::Detail[LodGen::LEVEL_L2]);
  ReadIniIfExists("Lod", "Detail3", &LodGen::Detail[LodGen::LEVEL_L3]);
  ReadIniIfExists("Lod", "Detail4", &LodGen::Detail[LodGen::LEVEL_L4]);
  ReadIniIfExists("Lod", "AtlasSize", &LodGen::AtlasSize);
  ReadIniIfExists("Lod", "Threads", &LodGen::Threads);
  LodGen::ClampDistances();
  {
    char mode[16];
    if (ReadIniIfExists("Lod", "Mode", mode, sizeof(mode)))
      LodGen::ModeIndex = cpstricmp(mode, "original") == 0 ? LOD_MODE_ORIGINAL
                                                          : LOD_MODE_GENERATED;
  }
  // The mode is switchable in game, so the stored one is the one this start
  // begins with; LodGen::Started only tells a first start from a reload.
  LodGen::ActiveMode = LodGen::ModeIndex;

  // The render interpolation. Bones used to be [Graphics] AnimationInterp, and
  // a file that only has that key keeps the setting it had. A Cull that is not
  // a positive number is "interpolate everything", the same as 0.
  if (!ReadIniIfExists("Interp", "Bones", &Interp::Bones))
    ReadIniIfExists("Graphics", "AnimationInterp", &Interp::Bones);
  ReadIniIfExists("Interp", "Cull", &Interp::Cull);
  if (!(Interp::Cull > 0.0f))
    Interp::Cull = 0.0f;

#ifdef PROPER_SCALING
  ReadIniIfExists("Draw", "ProperScaling", &CDraw::ms_bProperScaling);
#endif
#ifdef FIX_RADAR
  ReadIniIfExists("Draw", "FixRadar", &CDraw::ms_bFixRadar);
#endif
#ifdef FIX_SPRITES
  ReadIniIfExists("Draw", "FixSprites", &CDraw::ms_bFixSprites);
#endif
#ifdef DEBUGMENU
  // which debug windows are open, and where they were left
  DebugWindowsLoadSettings();
#endif
  // The font overlays these used to switch are gone (the ImGui windows show
  // the same numbers). Dropping the keys means the next save, which writes the
  // whole document back, does not keep writing settings nothing reads.
  if (toml::node *general = cfg.get("General");
      general != nil && general->is_table()) {
    general->as_table()->erase("DrawVersionText");
    general->as_table()->erase("ShowPosition");
  }
#ifdef NO_MOVIES
  ReadIniIfExists("General", "NoMovies", &gbNoMovies);
#endif

#ifdef CUSTOM_FRONTEND_OPTIONS
  toml::table *frontendOptions = nil;
  if (toml::node *node = cfg.get("FrontendOptions");
      node != nil && node->is_table())
    frontendOptions = node->as_table();
  bool migrate = frontendOptions != nil && !frontendOptions->empty();
  for (int i = 0; i < MENUPAGES; i++) {
    for (int j = 0; j < NUM_MENUROWS; j++) {
      CMenuScreenCustom::CMenuEntry &option = aScreens[i].m_aEntries[j];
      if (option.m_Action == MENUACTION_NOTHING)
        break;

      // CFO check
      if (option.m_Action < MENUACTION_NOTHING && option.m_CFO->save) {
        // Migrate from old .ini to new .ini
        // Old values can only be int8, new ones can contain float if it is
        // slider
        if (migrate && ReadIniIfExists("FrontendOptions", option.m_CFO->save,
                                       (int8 *)option.m_CFO->value))
          frontendOptions->erase(option.m_CFO->save);
        else if (option.m_Action == MENUACTION_CFO_SLIDER)
          ReadIniIfExists(option.m_CFO->saveCat, option.m_CFO->save,
                          (float *)option.m_CFO->value);
        else
          ReadIniIfExists(option.m_CFO->saveCat, option.m_CFO->save,
                          (int8 *)option.m_CFO->value);

        if (option.m_Action == MENUACTION_CFO_SELECT) {
          option.m_CFOSelect->lastSavedValue =
              option.m_CFOSelect->displayedValue = *(int8 *)option.m_CFO->value;
        }
      }
    }
  }

  // A file written before the menu had three states carries a separate
  // Borderless switch. It is folded into the mode and removed, so that choosing
  // Windowed afterwards means windowed and does not turn borderless again on
  // the next launch.
  if (FrontEndMenuManager.m_nPrefsWindowed == 1) {
    uint32 borderless = 0;
    if (ReadIniIfExists("VideoMode", "Borderless", &borderless) && borderless) {
      FrontEndMenuManager.m_nPrefsWindowed = 2;
      if (toml::node *section = cfg.get("VideoMode");
          section != nil && section->is_table())
        section->as_table()->erase("Borderless");
    }
  }
#endif

  // Fetched in above block, but needs evaluation
#ifdef PED_CAR_DENSITY_SLIDERS
  CPopulation::MaxNumberOfPedsInUse =
      DEFAULT_MAX_NUMBER_OF_PEDS * CIniFile::PedNumberMultiplier;
  CPopulation::MaxNumberOfPedsInUseInterior =
      DEFAULT_MAX_NUMBER_OF_PEDS_INTERIOR * CIniFile::PedNumberMultiplier;
  CCarCtrl::MaxNumberOfCarsInUse =
      DEFAULT_MAX_NUMBER_OF_CARS * CIniFile::CarNumberMultiplier;

  // The sea as a shader: [Coral] Water and its three amounts. Off is the
  // default and leaves the engine's own water path in place.
  CoralWater::LoadSettings();
  CoralAO::LoadSettings();
#endif

  return true;
}

void SaveINISettings() {
#ifdef IMPROVED_VIDEOMODE
  StoreIni("VideoMode", "Width", FrontEndMenuManager.m_nPrefsWidth);
  StoreIni("VideoMode", "Height", FrontEndMenuManager.m_nPrefsHeight);
  StoreIni("VideoMode", "Depth", FrontEndMenuManager.m_nPrefsDepth);
  StoreIni("VideoMode", "Subsystem", FrontEndMenuManager.m_nPrefsSubsystem);
  // Windowed mode is loaded below in CUSTOM_FRONTEND_OPTIONS section
#else
  StoreIni("Graphics", "VideoMode", FrontEndMenuManager.m_nDisplayVideoMode);
#endif
  StoreIni("Controller", "HeadBob1stPerson", TheCamera.m_bHeadBob);
  StoreIni("Controller", "HorizantalMouseSens", TheCamera.m_fMouseAccelHorzntl);
  StoreIni("Controller", "InvertMouseVertically",
           MousePointerStateHelper.bInvertVertically);
  StoreIni("Controller", "DisableMouseSteering",
           CVehicle::m_bDisableMouseSteering);
  StoreIni("Controller", "Vibration", FrontEndMenuManager.m_PrefsUseVibration);
  StoreIni("Audio", "SfxVolume", FrontEndMenuManager.m_PrefsSfxVolume);
  StoreIni("Audio", "MusicVolume", FrontEndMenuManager.m_PrefsMusicVolume);
  StoreIni("Audio", "MP3BoostVolume",
           FrontEndMenuManager.m_PrefsMP3BoostVolume);
  StoreIni("Audio", "Radio", FrontEndMenuManager.m_PrefsRadioStation);
#ifdef EXTERNAL_3D_SOUND
  StoreIni("Audio", "SpeakerType", FrontEndMenuManager.m_PrefsSpeakers);
  StoreIni("Audio", "Provider",
           FrontEndMenuManager.m_nPrefsAudio3DProviderIndex);
#endif
  StoreIni("Audio", "DynamicAcoustics", FrontEndMenuManager.m_PrefsDMA);
  StoreIni("Display", "Brightness", FrontEndMenuManager.m_PrefsBrightness);
  StoreIni("Display", "DrawDistance", FrontEndMenuManager.m_PrefsLOD);
  StoreIni("Display", "FarClipScale", CDraw::GetFarClipScale());
  StoreIni("Display", "Subtitles", FrontEndMenuManager.m_PrefsShowSubtitles);
  StoreIni("Graphics", "AspectRatio", FrontEndMenuManager.m_PrefsUseWideScreen);
#ifdef LEGACY_MENU_OPTIONS
  StoreIni("Graphics", "VSync", FrontEndMenuManager.m_PrefsVsyncDisp);
  StoreIni("Graphics", "Trails", CMBlur::BlurOn);
#endif
  StoreIni("General", "SkinFile", FrontEndMenuManager.m_PrefsSkinFile, 256);
  StoreIni("Controller", "Method", FrontEndMenuManager.m_ControlMethod);
  {
    // the language is its code, not a position in a list that a new file moves
    char languageCode[32];
    strncpy(languageCode, TheLanguages.CurrentCode(), sizeof(languageCode) - 1);
    languageCode[sizeof(languageCode) - 1] = '\0';
    StoreIni("General", "Language", languageCode, sizeof(languageCode));
  }
  StoreIni("Display", "ShowHud", FrontEndMenuManager.m_PrefsShowHud);
  StoreIni("Display", "RadarMode", FrontEndMenuManager.m_PrefsRadarMode);
  StoreIni("Display", "ShowLegends", FrontEndMenuManager.m_PrefsShowLegends);
  {
    char fontName[16];
    snprintf(fontName, sizeof(fontName), "%s",
             CTrueTypeFonts::SourceName(CTrueTypeFonts::Source()));
    StoreIni("Display", "FontSource", fontName, sizeof(fontName));
    snprintf(fontName, sizeof(fontName), "%s",
             CTrueTypeFonts::RendererName(CTrueTypeFonts::Renderer()));
    StoreIni("Display", "FontStyle", fontName, sizeof(fontName));
    snprintf(fontName, sizeof(fontName), "%s",
             CTrueTypeFonts::ZoneFontName(CTrueTypeFonts::ZoneFont()));
    StoreIni("Display", "ZoneFont", fontName, sizeof(fontName));
  }
  StoreIni("Radar", "RouteColour", CGps::RouteColour());

#ifdef EXTENDED_COLOURFILTER
  StoreIni("PostFX", "Intensity", CPostFX::Intensity);
#endif
#ifdef EXTENDED_PIPELINES
  StoreIni("CustomPipesValues", "NeoVehicleShininess",
           NeoPipes::VehicleShininess);
  StoreIni("CustomPipesValues", "NeoVehicleSpecularity",
           NeoPipes::VehicleSpecularity);
  StoreIni("CustomPipesValues", "RimlightMult", NeoPipes::RimlightMult);
  StoreIni("CustomPipesValues", "LightmapMult", NeoPipes::LightmapMult);
  StoreIni("CustomPipesValues", "GlossMult", NeoPipes::GlossMult);
  StoreIni("Graphics", "NeoRimLight", NeoPipes::RimlightEnable);
  StoreIni("Graphics", "NeoLightMaps", NeoPipes::LightmapEnable);
  StoreIni("Graphics", "NeoRoadGloss", NeoPipes::GlossEnable);

  StoreIni("Coral", "Enabled", Coral::Enabled);
  StoreIni("Coral", "Pbr", Coral::UsePbr);
  StoreIni("Coral", "VehicleMetalness", Coral::VehicleMetalness);
  StoreIni("Coral", "VehicleRoughness", Coral::VehicleRoughness);
  StoreIni("Coral", "WorldMetalness", Coral::WorldMetalness);
  StoreIni("Coral", "WorldRoughness", Coral::WorldRoughness);
  StoreIni("Coral", "SunIntensity", Coral::SunIntensity);
  StoreIni("Coral", "AmbientShare", Coral::AmbientShare);
  StoreIni("Coral", "GroundBounce", Coral::GroundBounce);
  // The HDR keys are read but not written back: a settings save can run before
  // the module has read them, and writing the not-yet-read default would turn
  // HDR off in the file on every start. The file is the source; the menu edits
  // the session.
  StoreIni("Coral", "DebugView", Coral::DebugView);
  StoreIni("Coral", "DebugZeroLights", Coral::DebugZeroLights);
  StoreIni("Coral", "LightMaps", Coral::LightmapEnable);
  StoreIni("Coral", "LightmapMult", Coral::LightmapMult);
  StoreIni("Coral", "RoadGloss", Coral::GlossEnable);
  StoreIni("Coral", "GlossMult", Coral::GlossMult);
  StoreIni("Coral", "NormalMaps", Coral::NormalMaps);
  StoreIni("Coral", "NormalStrength", Coral::NormalStrength);
  StoreIni("Coral", "EmitterStrength", CoralLights::EmitterStrength);
  StoreIni("Coral", "MaterialMaps", Coral::MaterialMaps);
  StoreIni("Coral", "MaterialAO", Coral::MaterialAO);

  // The selector is one setting for the whole family, so it is written as the
  // word it selects rather than as the index of a list that a fourth pipeline
  // would renumber.
  {
    static const char *pipelineNames[] = {"matfx", "neo", "coral"};
    int32 pipeline = CustomPipes::VehiclePipeSwitch;
    if (pipeline < CustomPipes::VEHICLEPIPE_MATFX ||
        pipeline > CustomPipes::VEHICLEPIPE_CORAL)
      pipeline = CustomPipes::VEHICLEPIPE_MATFX;
    StoreIni("Graphics", "VehiclePipeline", (char *)pipelineNames[pipeline],
             16);
  }
  // Keys Coral used while it was being built and no longer reads: the selector
  // moved to [Graphics] with the rest of the pipeline family, and the rim and
  // the per-vehicle shininess belong to Neo, which has its own section. Leaving
  // them would make the file claim a state the game is not in.
  if (toml::node *coral = cfg.get("Coral");
      coral != nil && coral->is_table()) {
    coral->as_table()->erase("VehiclePipeline");
    coral->as_table()->erase("VehicleShininess");
    coral->as_table()->erase("VehicleSpecularity");
    coral->as_table()->erase("RimLight");
    coral->as_table()->erase("RimlightMult");
  }
#endif
  StoreIni("Rendering", "BackfaceCulling", gBackfaceCulling);
  StoreIni("Rendering", "CoronaBatch", gbBatchedCoronas);
#ifdef NEW_RENDERER
  StoreIni("Rendering", "NewRenderer", gbNewRenderer);
#endif
  StoreIni("Lod", "Enabled", (int32)LodGen::Enabled);
  // The chosen distances and details are stored as they are: the hard ceiling
  // is large on purpose (the chain covers the whole map), so nothing the slider
  // can reach is silently rewritten.
  StoreIni("Lod", "Distance", LodGen::Distance);
  StoreIni("Lod", "FarDistance", LodGen::FarDistance);
  StoreIni("Lod", "CoarseDistance", LodGen::CoarseDistance);
  StoreIni("Lod", "Detail1", LodGen::Detail[LodGen::LEVEL_L1]);
  StoreIni("Lod", "Detail2", LodGen::Detail[LodGen::LEVEL_L2]);
  StoreIni("Lod", "Detail3", LodGen::Detail[LodGen::LEVEL_L3]);
  StoreIni("Lod", "Detail4", LodGen::Detail[LodGen::LEVEL_L4]);
  StoreIni("Lod", "AtlasSize", LodGen::AtlasSize);
  StoreIni("Lod", "Threads", (int32)LodGen::Threads);
  StoreIni("Interp", "Bones", (int32)Interp::Bones);
  StoreIni("Interp", "Cull", Interp::Cull);
  // [Coral] Water and the three amounts under it; the module owns the keys.
  CoralWater::SaveSettings();
  // [Debug] TestBridge is read straight from the file by the bridge, so it has
  // to be written back or the next run cannot be driven.
  TestBridgeSaveSettings();
  // Same for the shadow's own keys: it reads them itself, so it must restore
  // them or every run after the first would lose the switch.
  CoralShadow::SaveSettings();
  CoralAO::SaveSettings();
  // The bone blending moved to [Interp] Bones. Leaving the old key behind would
  // write one setting twice, and a stale value there would be read again by an
  // older build.
  if (toml::node *graphics = cfg.get("Graphics");
      graphics != nil && graphics->is_table())
    graphics->as_table()->erase("AnimationInterp");
  {
    char modeName[16];
    strcpy(modeName, LodGen::ModeIndex == LOD_MODE_ORIGINAL ? "original"
                                                            : "generated");
    StoreIni("Lod", "Mode", modeName, sizeof(modeName));
  }
#ifdef PROPER_SCALING
  StoreIni("Draw", "ProperScaling", CDraw::ms_bProperScaling);
#endif
#ifdef FIX_RADAR
  StoreIni("Draw", "FixRadar", CDraw::ms_bFixRadar);
#endif
#ifdef FIX_SPRITES
  StoreIni("Draw", "FixSprites", CDraw::ms_bFixSprites);
#endif
#ifdef DEBUGMENU
  DebugWindowsSaveSettings();
#endif
#ifdef NO_MOVIES
  StoreIni("General", "NoMovies", gbNoMovies);
#endif
#ifdef CUSTOM_FRONTEND_OPTIONS
  for (int i = 0; i < MENUPAGES; i++) {
    for (int j = 0; j < NUM_MENUROWS; j++) {
      CMenuScreenCustom::CMenuEntry &option = aScreens[i].m_aEntries[j];
      if (option.m_Action == MENUACTION_NOTHING)
        break;

      if (option.m_Action < MENUACTION_NOTHING && option.m_CFO->save) {
        if (option.m_Action == MENUACTION_CFO_SLIDER)
          StoreIni(option.m_CFO->saveCat, option.m_CFO->save,
                   *(float *)option.m_CFO->value);
        else
          StoreIni(option.m_CFO->saveCat, option.m_CFO->save,
                   *(int8 *)option.m_CFO->value);
      }
    }
  }
#endif

  // the ceilings the stores were given; they are only read at startup, but
  // keeping them in the file is what lets a big mod raise them. SaveINISettings
  // also runs before the pools exist, and then there is nothing to ask yet.
  if (CPools::GetPtrNodePool() != nil) {
    // The pool and zone ceilings are compiled in now, so a file written by an
    // older build still carries keys the game no longer reads. The section is
    // rebuilt from what it does read, which drops them on the next save.
    cfg.erase("Limits");
    StoreIni("Limits", "MaxColSlots", CColStore::GetSlotCapacity());
    StoreIni("Limits", "MaxTexDictionaries", CTxdStore::GetSlotCapacity());
    StoreIni("Limits", "MaxAnimBlocks", CAnimManager::GetBlockLimit());
    StoreIni("Limits", "MaxAnimations", CAnimManager::GetAnimationLimit());
    // The budget is one number now: the divisor keys a build used to read
    // (ReserveMB and the per-pool ceilings) are gone, and the section is
    // rebuilt so an old file drops them.
    cfg.erase("Budgets");
    StoreIni("Budgets", "TotalMB", (uint32)(PoolBudgetTotal() / (1024 * 1024)));
    StoreIni("Limits", "MaxModels", gModelInfoSize);
    StoreIni("Limits", "MaxSimpleModels", CModelInfo::GetSimpleModelCapacity());
    StoreIni("Limits", "MaxTimeModels", CModelInfo::GetTimeModelCapacity());
    StoreIni("Limits", "MaxWeaponModels", CModelInfo::GetWeaponModelCapacity());
    StoreIni("Limits", "MaxClumpModels", CModelInfo::GetClumpModelCapacity());
    StoreIni("Limits", "MaxPedModels", CModelInfo::GetPedModelCapacity());
    StoreIni("Limits", "MaxVehicleModels",
             CModelInfo::GetVehicleModelCapacity());
    StoreIni("Limits", "Max2dEffects", CModelInfo::Get2dEffectCapacity());
    StoreIni("Limits", "MaxPathNodes", ThePaths.m_pathNodeCapacity);
    StoreIni("Limits", "MaxCarPathLinks", ThePaths.m_carPathLinkCapacity);
    StoreIni("Limits", "MaxPathConnections", ThePaths.m_connectionCapacity);
  }

  // toml++ writes the document; the next read parses it the same way
  std::ofstream file(SettingsFile());
  if (file) {
    file << "# reVC settings. The game rewrites this file, so comments added "
            "by hand are lost.\n";
    file << cfg;
  }
}

#ifdef DEBUGMENU
void WeaponCheat1();
void WeaponCheat2();
void WeaponCheat3();
void HealthCheat();
void VehicleCheat(int model);
void BlowUpCarsCheat();
void ChangePlayerCheat();
void MayhemCheat();
void EverybodyAttacksPlayerCheat();
void WeaponsForAllCheat();
void FastTimeCheat();
void SlowTimeCheat();
void MoneyCheat();
void ArmourCheat();
void WantedLevelUpCheat();
void WantedLevelDownCheat();
void SunnyWeatherCheat();
void CloudyWeatherCheat();
void RainyWeatherCheat();
void FoggyWeatherCheat();
void FastWeatherCheat();
void OnlyRenderWheelsCheat();
void ChittyChittyBangBangCheat();
void StrongGripCheat();
void SpecialCarCheats();
void PickUpChicksCheat();

// What the next spawned car gets. The entries edit these two values; pointing
// them at the freshly spawned vehicle instead (as this used to) left the menu
// entries aimed at a car that could be deleted again.
static int32 spawnColour1;
static int32 spawnColour2;
static bool8 spawnColourChosen; // untouched entries keep the model's own colour

static void SpawnColourChosen(void) { spawnColourChosen = true; }

void SpawnCar(int id) {
  CVector playerpos;
  CStreaming::RequestModel(id, 0);
  CStreaming::LoadAllRequestedModels(false);
  if (CStreaming::HasModelLoaded(id)) {
    playerpos = FindPlayerCoors();

    CVehicle *v;
    if (CModelInfo::IsBoatModel(id))
      v = new CBoat(id, RANDOM_VEHICLE);
    else if (CModelInfo::IsBikeModel(id))
      v = new CBike(id, RANDOM_VEHICLE);
    else
      v = new CAutomobile(id, RANDOM_VEHICLE);

    v->bHasBeenOwnedByPlayer = true;
    if (spawnColourChosen) {
      v->m_currentColour1 = Clamp(spawnColour1, 0, 255);
      v->m_currentColour2 = Clamp(spawnColour2, 0, 255);
    }

    // always in front of the player: spawning at the nearest path node put
    // the car somewhere else entirely, which made this menu useless
    CVector forward = TheCamera.GetForward();
    forward.z = 0.0f;
    if (forward.MagnitudeSqr() < 0.001f)
      forward = CVector(0.0f, 1.0f, 0.0f);
    forward.Normalise();

    v->SetPosition(playerpos +
                   forward * (CModelInfo::IsBoatModel(id) ? 12.0f : 6.0f));
    v->GetMatrix().GetPosition().z += 3.0f;
    v->SetOrientation(0.0f, 0.0f, TheCamera.GetForward().Heading());
    v->SetStatus(STATUS_ABANDONED);
    v->m_nDoorLock = CARLOCK_UNLOCKED;
    CWorld::Add(v);
  }
}

static void FixCar(void) {
  CVehicle *veh = FindPlayerVehicle();
  if (veh == nil)
    return;
  veh->m_fHealth = 1000.0f;
  if (veh->IsCar()) {
    ((CAutomobile *)veh)->Damage.SetEngineStatus(0);
    ((CAutomobile *)veh)->Fix();
  } else if (veh->IsBike()) {
    ((CBike *)veh)->Fix();
  }
}

#ifdef MAP_ENHANCEMENTS
static void TeleportToWaypoint(void) {
  if (CRadar::TargetMarkerId == -1)
    return;
  CEntity *pEntityToTeleport = FindPlayerEntity();
  CVector vNewPos = CRadar::TargetMarkerPos;
  CStreaming::LoadScene(vNewPos);
  CStreaming::LoadSceneCollision(vNewPos);
  vNewPos.z = CWorld::FindGroundZForCoord(vNewPos.x, vNewPos.y) +
              pEntityToTeleport->GetDistanceFromCentreOfMassToBaseOfModel();
  pEntityToTeleport->Teleport(vNewPos);
}
#endif

static void TeleportToMapCopy(void) {
  // a duplicate of Vice City sits at +8000/+8000 (see utils/iploffset.py)
  CEntity *pEntityToTeleport = FindPlayerEntity();
  if (pEntityToTeleport == nil)
    return;
  CVector vNewPos(6970.0f, 7473.0f, 0.0f);
  CStreaming::LoadScene(vNewPos);
  CStreaming::LoadSceneCollision(vNewPos);
  // no synchronous LoadAllRequestedModels here: this runs inside the debug
  // menu callback while streaming is being processed, and re-entering it
  // crashes. Let the LOD stand-ins fade out on their own instead.

  // look for a spot that is actually above the water, so a teleport next to
  // an area that is mostly sea does not drop the player into it
  float waterZ;
  bool found = false;
  for (int32 ring = 0; ring < 12 && !found; ring++) {
    float radius = ring * 40.0f;
    for (int32 step = 0; step < (ring == 0 ? 1 : 8); step++) {
      float angle = step * (TWOPI / 8.0f);
      CVector p(vNewPos.x + Sin(angle) * radius,
                vNewPos.y + Cos(angle) * radius, 0.0f);
      float ground = CWorld::FindGroundZForCoord(p.x, p.y);
      if (CWaterLevel::GetWaterLevel(p.x, p.y, ground, &waterZ, true) &&
          ground < waterZ + 1.0f)
        continue;
      if (ground < -50.0f)
        continue;
      vNewPos = p;
      found = true;
      break;
    }
  }

  vNewPos.z = CWorld::FindGroundZForCoord(vNewPos.x, vNewPos.y) +
              pEntityToTeleport->GetDistanceFromCentreOfMassToBaseOfModel();
  pEntityToTeleport->Teleport(vNewPos);
}

static void SwitchCarCollision(void) {
  if (FindPlayerVehicle() && FindPlayerVehicle()->IsCar())
    FindPlayerVehicle()->bUsesCollision = !FindPlayerVehicle()->bUsesCollision;
}

static void ToggleComedy(void) {
  CVehicle *veh = FindPlayerVehicle();
  if (veh == nil)
    return;
  veh->bComedyControls = !veh->bComedyControls;
}

static void PlaceOnRoad(void) {
  CVehicle *veh = FindPlayerVehicle();
  if (veh == nil)
    return;

  if (veh->IsCar())
    ((CAutomobile *)veh)->PlaceOnRoadProperly();
}

static void ResetCamStatics(void) {
  TheCamera.Cams[TheCamera.ActiveCam].ResetStatics = true;
}

static const char *carnames[] = {
    "landstal", "idaho",    "stinger",  "linerun",  "peren",    "sentinel",
    "rio",      "firetruk", "trash",    "stretch",  "manana",   "infernus",
    "voodoo",   "pony",     "mule",     "cheetah",  "ambulan",  "fbicar",
    "moonbeam", "esperant", "taxi",     "washing",  "bobcat",   "mrwhoop",
    "bfinject", "hunter",   "police",   "enforcer", "securica", "banshee",
    "predator", "bus",      "rhino",    "barracks", "cuban",    "chopper",
    "angel",    "coach",    "cabbie",   "stallion", "rumpo",    "rcbandit",
    "romero",   "packer",   "sentxs",   "admiral",  "squalo",   "seaspar",
    "pizzaboy", "gangbur",  "airtrain", "deaddodo", "speeder",  "reefer",
    "tropic",   "flatbed",  "yankee",   "caddy",    "zebra",    "topfun",
    "skimmer",  "pcj600",   "faggio",   "freeway",  "rcbaron",  "rcraider",
    "glendale", "oceanic",  "sanchez",  "sparrow",  "patriot",  "lovefist",
    "coastg",   "dinghy",   "hermes",   "sabre",    "sabretur", "pheonix",
    "walton",   "regina",   "comet",    "deluxo",   "burrito",  "spand",
    "marquis",  "baggage",  "kaufman",  "maverick", "vcnmav",   "rancher",
    "fbiranch", "virgo",    "greenwoo", "jetmax",   "hotring",  "sandking",
    "blistac",  "polmav",   "boxville", "benson",   "mesa",     "rcgoblin",
    "hotrina",  "hotrinb",  "bloodra",  "bloodrb",  "vicechee"};

static CTweakVar **TweakVarsList;
static int TweakVarsListSize = -1;
static bool bAddTweakVarsNow = false;
static const char *pTweakVarsDefaultPath = NULL;

void CTweakVars::Add(CTweakVar *var) {
  if (TweakVarsListSize == -1) {
    TweakVarsList = (CTweakVar **)malloc(64 * sizeof(CTweakVar *));
    TweakVarsListSize = 0;
  }
  if (TweakVarsListSize > 63)
    TweakVarsList = (CTweakVar **)realloc(
        TweakVarsList, (TweakVarsListSize + 1) * sizeof(CTweakVar *));

  TweakVarsList[TweakVarsListSize++] = var;
  //	TweakVarsList.push_back(var);

  if (bAddTweakVarsNow)
    var->AddDBG(pTweakVarsDefaultPath);
}

void CTweakVars::AddDBG(const char *path) {
  pTweakVarsDefaultPath = path;

  for (int i = 0; i < TweakVarsListSize; ++i)
    TweakVarsList[i]->AddDBG(pTweakVarsDefaultPath);

  bAddTweakVarsNow = true;
}

void CTweakSwitch::AddDBG(const char *path) {
  DebugMenuEntry *e =
      DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName,
                      (int32_t *)m_pIntVar, m_pFunc, 1, m_nMin, m_nMax, m_aStr);
  DebugMenuEntrySetWrap(e, true);
}

void CTweakFunc::AddDBG(const char *path) {
  DebugMenuAddCmd(m_pPath == NULL ? path : m_pPath, m_pVarName, m_pFunc);
}
void CTweakBool::AddDBG(const char *path) {
  DebugMenuAddVarBool8(m_pPath == NULL ? path : m_pPath, m_pVarName,
                       (int8_t *)m_pBoolVar, NULL);
}
void CTweakInt8::AddDBG(const char *path) {
  DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName,
                  (int8_t *)m_pIntVar, NULL, m_nStep, m_nLoawerBound,
                  m_nUpperBound, NULL);
}
void CTweakUInt8::AddDBG(const char *path) {
  DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName,
                  (uint8_t *)m_pIntVar, NULL, m_nStep, m_nLoawerBound,
                  m_nUpperBound, NULL);
}
void CTweakInt16::AddDBG(const char *path) {
  DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName,
                  (int16_t *)m_pIntVar, NULL, m_nStep, m_nLoawerBound,
                  m_nUpperBound, NULL);
}
void CTweakUInt16::AddDBG(const char *path) {
  DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName,
                  (uint16_t *)m_pIntVar, NULL, m_nStep, m_nLoawerBound,
                  m_nUpperBound, NULL);
}
void CTweakInt32::AddDBG(const char *path) {
  DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName,
                  (int32_t *)m_pIntVar, NULL, m_nStep, m_nLoawerBound,
                  m_nUpperBound, NULL);
}
void CTweakUInt32::AddDBG(const char *path) {
  DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName,
                  (uint32_t *)m_pIntVar, NULL, m_nStep, m_nLoawerBound,
                  m_nUpperBound, NULL);
}
void CTweakFloat::AddDBG(const char *path) {
  DebugMenuAddVar(m_pPath == NULL ? path : m_pPath, m_pVarName,
                  (float *)m_pIntVar, NULL, m_nStep, m_nLoawerBound,
                  m_nUpperBound);
}

/*
static const char *wt[] = {
                        "Sunny", "Cloudy", "Rainy", "Foggy"
                };

SETTWEAKPATH("TEST");
TWEAKSWITCH(CWeather::NewWeatherType, 0, 3, wt, NULL);
*/

void switchWeather(void) { CWeather::StreamAfterRainTimer = 0; }

// The material tables' tuning loop: re-read materials/*.toml and drop the
// textures they named, so the next frame of every material that is on screen
// resolves against the file again. It is the debug menu's row and the
// testbridge's "coral materials" command, which is the same call.
void ReloadMaterialTables(void) {
  int entries = CoralMaterials::Reload();
  LOGD(LOGCAT_DEFAULT,
       "coral materials: %d entries, %d textures loaded after a reload\n",
       entries, CoralMaterials::TextureCount());
}

void DebugMenuPopulate(void) {
  if (1) {
    static const char *weathers[] = {"Sunny", "Cloudy",     "Rainy",
                                     "Foggy", "Extrasunny", "Stormy"};
    static const char *extracols[] = {"1 - Malibu club",
                                      "2 - Strib club",
                                      "3 - Hotel",
                                      "4 - Bank",
                                      "5 - Police HQ",
                                      "6 - Mall",
                                      "7 - Rifle Range",
                                      "8 - Mansion",
                                      "9 - Dirt ring",
                                      "10 - Blood ring",
                                      "11 - Hot ring",
                                      "12 - Concert hall",
                                      "13 - Auntie Poulets",
                                      "14 - Intro at docks",
                                      "15 - Biker bar",
                                      "16 - Intro cafe",
                                      "17 - Studio",
                                      "18",
                                      "19",
                                      "20",
                                      "21",
                                      "22",
                                      "23",
                                      "24"};
    DebugMenuEntry *e;
    e = DebugMenuAddVar("Time & Weather", "Current Hour",
                        &CClock::GetHoursRef(), nil, 1, 0, 23, nil);
    DebugMenuEntrySetWrap(e, true);
    e = DebugMenuAddVar(
        "Time & Weather", "Current Minute", &CClock::GetMinutesRef(),
        []() { CWeather::InterpolationValue = CClock::GetMinutes() / 60.0f; },
        1, 0, 59, nil);
    DebugMenuEntrySetWrap(e, true);
    e = DebugMenuAddVar("Time & Weather", "Old Weather",
                        (int16 *)&CWeather::OldWeatherType, switchWeather, 1, 0,
                        5, weathers);
    DebugMenuEntrySetWrap(e, true);
    e = DebugMenuAddVar("Time & Weather", "New Weather",
                        (int16 *)&CWeather::NewWeatherType, switchWeather, 1, 0,
                        5, weathers);
    DebugMenuEntrySetWrap(e, true);
    DebugMenuAddVarBool32("Time & Weather", "Extracolours On",
                          &CTimeCycle::m_bExtraColourOn, nil);
    DebugMenuAddVar("Time & Weather", "Extracolour", &CTimeCycle::m_ExtraColour,
                    nil, 1, 0, 23, extracols);
    DebugMenuAddVar("Time & Weather", "Time scale",
                    (float *)&CTimer::GetTimeScale(), nil, 0.1f, 0.0f, 10.0f);

    DebugMenuAddCmd("Cheats", "Weapon set 1", WeaponCheat1);
    DebugMenuAddCmd("Cheats", "Weapon set 2", WeaponCheat2);
    DebugMenuAddCmd("Cheats", "Weapon set 3", WeaponCheat3);
    DebugMenuAddCmd("Cheats", "Money", MoneyCheat);
    DebugMenuAddCmd("Cheats", "Health", HealthCheat);
    DebugMenuAddCmd("Cheats", "Wanted level up", WantedLevelUpCheat);
    DebugMenuAddCmd("Cheats", "Wanted level down", WantedLevelDownCheat);
    DebugMenuAddCmd("Cheats", "Tank", []() { VehicleCheat(MI_TAXI); });
    DebugMenuAddCmd("Cheats", "Blow up cars", BlowUpCarsCheat);
    DebugMenuAddCmd("Cheats", "Change player", ChangePlayerCheat);
    DebugMenuAddCmd("Cheats", "Mayhem", MayhemCheat);
    DebugMenuAddCmd("Cheats", "Everybody attacks player",
                    EverybodyAttacksPlayerCheat);
    DebugMenuAddCmd("Cheats", "Weapons for all", WeaponsForAllCheat);
    DebugMenuAddCmd("Cheats", "Fast time", FastTimeCheat);
    DebugMenuAddCmd("Cheats", "Slow time", SlowTimeCheat);
    DebugMenuAddCmd("Cheats", "Armour", ArmourCheat);
    DebugMenuAddCmd("Cheats", "Sunny weather", SunnyWeatherCheat);
    DebugMenuAddCmd("Cheats", "Cloudy weather", CloudyWeatherCheat);
    DebugMenuAddCmd("Cheats", "Rainy weather", RainyWeatherCheat);
    DebugMenuAddCmd("Cheats", "Foggy weather", FoggyWeatherCheat);
    DebugMenuAddCmd("Cheats", "Fast weather", FastWeatherCheat);
    DebugMenuAddCmd("Cheats", "Only render wheels", OnlyRenderWheelsCheat);
    DebugMenuAddCmd("Cheats", "Chitty chitty bang bang",
                    ChittyChittyBangBangCheat);
    DebugMenuAddCmd("Cheats", "Strong grip", StrongGripCheat);
    DebugMenuAddCmd("Cheats", "Special car", SpecialCarCheats);
    DebugMenuAddCmd("Cheats", "Pickup chicks", PickUpChicksCheat);

    static int spawnCarId = MI_LANDSTAL;
    e = DebugMenuAddVar("Spawn", "Spawn Car ID", &spawnCarId, nil, 1,
                        MI_LANDSTAL, MI_VICECHEE, carnames);
    DebugMenuEntrySetWrap(e, true);
    DebugMenuAddCmd("Spawn", "Spawn Car", []() {
      if (spawnCarId == MI_CHOPPER || spawnCarId == MI_AIRTRAIN ||
          spawnCarId == MI_DEADDODO)
        return;
      SpawnCar(spawnCarId);
    });
    DebugMenuAddVar("Spawn", "First colour", &spawnColour1, SpawnColourChosen,
                    1, 0, 255, nil);
    DebugMenuAddVar("Spawn", "Second colour", &spawnColour2, SpawnColourChosen,
                    1, 0, 255, nil);
    DebugMenuAddCmd("Spawn", "Spawn Stinger", []() { SpawnCar(MI_STINGER); });
    DebugMenuAddCmd("Spawn", "Spawn Infernus", []() { SpawnCar(MI_INFERNUS); });
    DebugMenuAddCmd("Spawn", "Spawn Cheetah", []() { SpawnCar(MI_CHEETAH); });
    DebugMenuAddCmd("Spawn", "Spawn Phoenix", []() { SpawnCar(MI_PHEONIX); });
    DebugMenuAddCmd("Spawn", "Spawn Banshee", []() { SpawnCar(MI_BANSHEE); });
    DebugMenuAddCmd("Spawn", "Spawn Esperanto",
                    []() { SpawnCar(MI_ESPERANT); });
    DebugMenuAddCmd("Spawn", "Spawn Stallion", []() { SpawnCar(MI_STALLION); });
    DebugMenuAddCmd("Spawn", "Spawn Admiral", []() { SpawnCar(MI_ADMIRAL); });
    DebugMenuAddCmd("Spawn", "Spawn Washington",
                    []() { SpawnCar(MI_WASHING); });
    DebugMenuAddCmd("Spawn", "Spawn Taxi", []() { SpawnCar(MI_TAXI); });
    DebugMenuAddCmd("Spawn", "Spawn Police", []() { SpawnCar(MI_POLICE); });
    DebugMenuAddCmd("Spawn", "Spawn Enforcer", []() { SpawnCar(MI_ENFORCER); });
    DebugMenuAddCmd("Spawn", "Spawn Cuban", []() { SpawnCar(MI_CUBAN); });
    DebugMenuAddCmd("Spawn", "Spawn Voodoo", []() { SpawnCar(MI_VOODOO); });
    DebugMenuAddCmd("Spawn", "Spawn BF injection",
                    []() { SpawnCar(MI_BFINJECT); });
    DebugMenuAddCmd("Spawn", "Spawn Maverick", []() { SpawnCar(MI_MAVERICK); });
    DebugMenuAddCmd("Spawn", "Spawn VCN Maverick",
                    []() { SpawnCar(MI_VCNMAV); });
    DebugMenuAddCmd("Spawn", "Spawn Sparrow", []() { SpawnCar(MI_SPARROW); });
    DebugMenuAddCmd("Spawn", "Spawn Sea Sparrow",
                    []() { SpawnCar(MI_SEASPAR); });
    DebugMenuAddCmd("Spawn", "Spawn Hunter", []() { SpawnCar(MI_HUNTER); });
    DebugMenuAddCmd("Spawn", "Spawn Rhino", []() { SpawnCar(MI_RHINO); });
    DebugMenuAddCmd("Spawn", "Spawn Firetruck",
                    []() { SpawnCar(MI_FIRETRUCK); });
    DebugMenuAddCmd("Spawn", "Spawn Predator", []() { SpawnCar(MI_PREDATOR); });
    DebugMenuAddCmd("Spawn", "Spawn PCJ 600", []() { SpawnCar(MI_PCJ600); });
    DebugMenuAddCmd("Spawn", "Spawn Faggio", []() { SpawnCar(MI_FAGGIO); });
    DebugMenuAddCmd("Spawn", "Spawn Freeway", []() { SpawnCar(MI_FREEWAY); });
    DebugMenuAddCmd("Spawn", "Spawn Squalo", []() { SpawnCar(MI_SQUALO); });
    DebugMenuAddCmd("Spawn", "Spawn Skimmer", []() { SpawnCar(MI_SKIMMER); });

    DebugMenuAddVarBool8("Render", "Draw hud", &CHud::m_Wants_To_Draw_Hud, nil);
#ifdef PROPER_SCALING
    DebugMenuAddVarBool8("Render", "Proper Scaling", &CDraw::ms_bProperScaling,
                         nil);
#endif
#ifdef FIX_RADAR
    DebugMenuAddVarBool8("Render", "Fix Radar", &CDraw::ms_bFixRadar, nil);
#endif
#ifdef FIX_SPRITES
    DebugMenuAddVarBool8("Render", "Fix Sprites", &CDraw::ms_bFixSprites, nil);
#endif
    DebugMenuAddVarBool8("Render", "Backface Culling", &gBackfaceCulling, nil);
    DebugMenuAddVarBool8("Render", "Batched Coronas", &gbBatchedCoronas, nil);
    DebugMenuAddVarBool8("Render", "PS2 Alpha test Emu", &gPS2alphaTest, nil);
    DebugMenuAddVarBool8("Render", "VSynch", &FrontEndMenuManager.m_PrefsVsync,
                         nil);
#ifdef NEW_RENDERER
    DebugMenuAddVarBool8("Render", "New Renderer", &gbNewRenderer, nil);
    extern bool gbRenderRoads;
    extern bool gbRenderEverythingBarRoads;
    extern bool gbRenderFadingInUnderwaterEntities;
    extern bool gbRenderFadingInEntities;
    extern bool gbRenderWater;
    extern bool gbRenderBoats;
    extern bool gbRenderVehicles;
    extern bool gbRenderWorld0;
    extern bool gbRenderWorld1;
    extern bool gbRenderWorld2;
    DebugMenuAddVarBool8("Debug Render", "gbRenderRoads", &gbRenderRoads, nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderEverythingBarRoads",
                         &gbRenderEverythingBarRoads, nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderFadingInUnderwaterEntities",
                         &gbRenderFadingInUnderwaterEntities, nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderFadingInEntities",
                         &gbRenderFadingInEntities, nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderWater", &gbRenderWater, nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderBoats", &gbRenderBoats, nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderVehicles", &gbRenderVehicles,
                         nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderWorld0", &gbRenderWorld0,
                         nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderWorld1", &gbRenderWorld1,
                         nil);
    DebugMenuAddVarBool8("Debug Render", "gbRenderWorld2", &gbRenderWorld2,
                         nil);

    // The four rings of the far field, one switch each. These are read every
    // frame by the draw path, so a switch takes effect on the next frame and
    // nothing is rebuilt: a level is either drawn in its ring or it is not.
    DebugMenuAddVarBool8("LOD", "Level 1", &LodGen::ShowLevel[0], nil);
    DebugMenuAddVarBool8("LOD", "Level 2", &LodGen::ShowLevel[1], nil);
    DebugMenuAddVarBool8("LOD", "Level 3", &LodGen::ShowLevel[2], nil);
    DebugMenuAddVarBool8("LOD", "Level 4", &LodGen::ShowLevel[3], nil);
#endif

#ifdef EXTENDED_COLOURFILTER
    static const char *filternames[] = {"None", "Simple", "Normal", "Mobile"};
    e = DebugMenuAddVar("Render", "Colourfilter", &CPostFX::EffectSwitch, nil,
                        1, CPostFX::POSTFX_OFF, CPostFX::POSTFX_MOBILE,
                        filternames);
    DebugMenuEntrySetWrap(e, true);
    DebugMenuAddVar("Render", "Intensity", &CPostFX::Intensity, nil, 0.05f, 0,
                    10.0f);
    DebugMenuAddVarBool8("Render", "Blur", &CPostFX::BlurOn, nil);
    DebugMenuAddVarBool8("Render", "Motion Blur", &CPostFX::MotionBlurOn, nil);
#endif
    DebugMenuAddVar("Render", "Drunkness", &CMBlur::Drunkness, nil, 0.05f, 0,
                    1.0f);
#ifndef MASTER
    DebugMenuAddVarBool8("Render", "Occlusion debug", &bDispayOccDebugStuff,
                         nil);
#endif
#ifdef LIBRW
    DebugMenuAddVarBool32("Render", "MatFX env map apply light",
                          &rw::MatFX::envMapApplyLight, nil);
    DebugMenuAddVarBool32("Render", "MatFX env map flip U",
                          &rw::MatFX::envMapFlipU, nil);
    DebugMenuAddVarBool32("Render", "MatFX env map use matcolor",
                          &rw::MatFX::envMapUseMatColor, nil);
#endif
#ifdef EXTENDED_PIPELINES
    // Neo's rows, where they always were: the selector and the switches of the
    // pipeline that was here first.
    static const char *vehpipenames[] = {"MatFX", "Neo", "Coral"};
    e = DebugMenuAddVar("Render", "Vehicle Pipeline",
                        &CustomPipes::VehiclePipeSwitch, nil, 1,
                        CustomPipes::VEHICLEPIPE_MATFX,
                        CustomPipes::VEHICLEPIPE_CORAL, vehpipenames);
    DebugMenuEntrySetWrap(e, true);
    DebugMenuAddVar("Render", "Neo Vehicle Shininess",
                    &NeoPipes::VehicleShininess, nil, 0.1f, 0, 1.0f);
    DebugMenuAddVar("Render", "Neo Vehicle Specularity",
                    &NeoPipes::VehicleSpecularity, nil, 0.1f, 0, 1.0f);
    DebugMenuAddVarBool8("Render", "Neo Ped Rim light enable",
                         &NeoPipes::RimlightEnable, nil);
    DebugMenuAddVar("Render", "Mult", &NeoPipes::RimlightMult, nil, 0.1f, 0,
                    1.0f);
    DebugMenuAddVarBool8("Render", "Neo World Lightmaps enable",
                         &NeoPipes::LightmapEnable, nil);
    DebugMenuAddVar("Render", "Mult", &NeoPipes::LightmapMult, nil, 0.1f, 0,
                    1.0f);
    DebugMenuAddVarBool8("Render", "Neo Road Gloss enable",
                         &NeoPipes::GlossEnable, nil);
    DebugMenuAddVar("Render", "Mult", &NeoPipes::GlossMult, nil, 0.1f, 0,
                    1.0f);

    // The Coral page: every switch the shaded pipeline has, so a look can be
    // dialled in without restarting. The shadow, HDR and water rows are added by
    // their own subsystems on this page.
    DebugMenuAddVarBool8("Coral", "Enabled", &Coral::Enabled, nil);
    DebugMenuAddVarBool8("Coral", "PBR", &Coral::UsePbr, nil);
    DebugMenuAddVar("Coral", "Vehicle Metalness", &Coral::VehicleMetalness, nil,
                    0.05f, 0, 1.0f);
    DebugMenuAddVar("Coral", "Vehicle Roughness", &Coral::VehicleRoughness, nil,
                    0.05f, 0.03f, 1.0f);
    DebugMenuAddVar("Coral", "World Metalness", &Coral::WorldMetalness, nil,
                    0.05f, 0, 1.0f);
    DebugMenuAddVar("Coral", "World Roughness", &Coral::WorldRoughness, nil,
                    0.05f, 0.03f, 1.0f);
    DebugMenuAddVar("Coral", "Sun Intensity", &Coral::SunIntensity, nil, 0.1f, 0,
                    8.0f);
    DebugMenuAddVarBool8("Coral", "World Lightmaps", &Coral::LightmapEnable,
                         nil);
    DebugMenuAddVar("Coral", "Lightmap mult", &Coral::LightmapMult, nil, 0.1f,
                    0, 1.0f);
    DebugMenuAddVarBool8("Coral", "Road Gloss", &Coral::GlossEnable, nil);
    DebugMenuAddVar("Coral", "Gloss mult", &Coral::GlossMult, nil, 0.1f, 0,
                    1.0f);
    // The material tables, materials/*.toml. The switch is the fast A/B: with
    // normal maps off every material shades exactly as it did before the
    // tables existed, which is what makes a before/after frame honest.
    DebugMenuAddVarBool8("Coral", "Normal maps", &Coral::NormalMaps, nil);
    DebugMenuAddVar("Coral", "Normal strength", &Coral::NormalStrength, nil,
                    0.05f, 0, 4.0f);
    // The rest of the standard set: one switch for the packed maps and the
    // emissive map, and the dial that takes the occlusion channel out of the
    // ambient without touching anything else.
    DebugMenuAddVarBool8("Coral", "Material maps", &Coral::MaterialMaps, nil);
    DebugMenuAddVar("Coral", "Material AO", &Coral::MaterialAO, nil, 0.05f, 0,
                    1.0f);
    // Editing a table and pressing this is the tuning loop: no restart, no
    // level load, the next frame draws with the file's values.
    DebugMenuAddCmd("Coral", "Reload material tables", ReloadMaterialTables);
    static const char *viewnames[] = {"shaded", "albedo", "normal", "sky",
                                      "specular", "prelit", "fog"};
    e = DebugMenuAddVar("Coral", "Debug view", &Coral::DebugView, nil, 1, 0, 6,
                        viewnames);
    DebugMenuEntrySetWrap(e, true);
#endif
    DebugMenuAddVarBool8("Debug Render", "Show Ped Paths", &gbShowPedPaths,
                         nil);
    DebugMenuAddVarBool8("Debug Render", "Show Car Paths", &gbShowCarPaths,
                         nil);
    DebugMenuAddVarBool8("Debug Render", "Show Car Path Links",
                         &gbShowCarPathsLinks, nil);
    DebugMenuAddVarBool8("Debug Render", "Show Collision Lines",
                         &gbShowCollisionLines, nil);
    DebugMenuAddVarBool8("Debug Render", "Show Collision Polys",
                         &gbShowCollisionPolys, nil);
    DebugMenuAddVarBool8("Debug Render", "Don't render Buildings",
                         &gbDontRenderBuildings, nil);
    DebugMenuAddVarBool8("Debug Render", "Don't render Big Buildings",
                         &gbDontRenderBigBuildings, nil);
    DebugMenuAddVarBool8("Debug Render", "Don't render Peds", &gbDontRenderPeds,
                         nil);
    DebugMenuAddVarBool8("Debug Render", "Don't render Vehicles",
                         &gbDontRenderVehicles, nil);
    DebugMenuAddVarBool8("Debug Render", "Don't render Objects",
                         &gbDontRenderObjects, nil);
    DebugMenuAddVarBool8("Debug Render", "Don't Render Water",
                         &gbDontRenderWater, nil);
    // The fill below the horizon with no geometry in it, magenta for tests.
    DebugMenuAddVarBool8("Debug Render", "Void colour", &gbShowVoidColour,
                         nil);

    DebugMenuAddVarBool8("Debug", "Memory window", (int8 *)&gbShowMemoryInfo,
                         nil);
    DebugMenuAddVarBool8("Debug", "Debug window", (int8 *)&gbShowDebugInfo,
                         nil);
    DebugMenuAddVarBool8("Debug", "Player window", (int8 *)&gbShowPlayerInfo,
                         nil);
    DebugMenuAddVarBool8("Debug", "Show DebugStuffInRelease",
                         &gbDebugStuffInRelease, nil);
#ifdef TIMEBARS
    DebugMenuAddVarBool8("Debug", "Show Timebars", &gbShowTimebars, nil);
#endif
#ifndef FINAL
    DebugMenuAddVarBool8("Debug", "Use debug render groups",
                         &bDebugRenderGroups, nil);
#ifdef USE_CUSTOM_ALLOCATOR
    DebugMenuAddCmd("Debug", "Parse Heap", ParseHeap);
    DebugMenuAddCmd("Debug", "Log memory budget", [] {
      LOGI(LOGCAT_DEFAULT, "memory: %u of %u MB committed\n",
            (uint32)(PoolBudgetUsed() / (1024 * 1024)),
            (uint32)(PoolBudgetTotal() / (1024 * 1024)));
    });
#endif
#endif

    DebugMenuAddVarBool8("Debug", "pad 1 -> pad 2", &CPad::m_bMapPadOneToPadTwo,
                         nil);
#ifdef GTA_SCENE_EDIT
    DebugMenuAddVarBool8("Debug", "Edit on", &CSceneEdit::m_bEditOn, nil);
#endif
    // DebugMenuAddCmd("Debug", "Start Credits", CCredits::Start);
    // DebugMenuAddCmd("Debug", "Stop Credits", CCredits::Stop);

#ifdef RELOADABLES
// maybe put it back if we have more to reload
//		DebugMenuAddCmd("Reload", "HUD.TXD", CHud::ReloadTXD);
#endif

    DebugMenuAddCmd("Game", "Teleport to map copy", TeleportToMapCopy);
#ifdef MAP_ENHANCEMENTS
    DebugMenuAddCmd("Game", "Teleport to map waypoint", TeleportToWaypoint);
#endif
    DebugMenuAddCmd("Game", "Fix Car", FixCar);
    DebugMenuAddCmd("Game", "Place Car on Road", PlaceOnRoad);
    DebugMenuAddCmd("Game", "Switch car collision", SwitchCarCollision);
    DebugMenuAddCmd("Game", "Toggle Comedy Controls", ToggleComedy);

    // Water editing: the world's water comes from one 128x128 page that
    // every map copy shares, and these write exceptions to
    // data/waterfix.toml, which is applied on top of the page.
    DebugMenuAddCmd("Water", "Toggle hole/water here",
                    CWaterLevel::ToggleWaterFixAtPlayer);
    DebugMenuAddCmd("Water", "Dump cell at player",
                    CWaterLevel::DumpWaterAtPlayer);
    DebugMenuAddCmd("Water", "Reload waterfix.toml",
                    CWaterLevel::LoadWaterFixes);

    // The pause menu map is a window on the world and the route to the
    // marker is drawn on it and on the radar.
    DebugMenuAddVarBool8("Map", "GPS route", (int8 *)&CGps::ms_bEnabled, nil);
    DebugMenuAddCmd("Map", "Drop the GPS route", CGps::Clear);
    DebugMenuAddCmd("Map", "Set marker here", [] {
      const CVector &pos = FindPlayerCentreOfWorld_NoSniperShift();
      CRadar::ToggleTargetMarker(pos.x, pos.y);
    });

    extern bool PrintDebugCode;
    extern int16 DebugCamMode;
    DebugMenuAddVarBool8("Cam", "Use mouse Cam", &CCamera::m_bUseMouse3rdPerson,
                         nil);
#ifdef FREE_CAM
    DebugMenuAddVarBool8("Cam", "Free Cam", &CCamera::bFreeCam, nil);
#endif
    DebugMenuAddVarBool8("Cam", "Print Debug Code", &PrintDebugCode, nil);
    DebugMenuAddVar("Cam", "Cam Mode", &DebugCamMode, nil, 1, 0,
                    CCam::MODE_EDITOR, nil);
    DebugMenuAddCmd("Cam", "Normal", []() { DebugCamMode = 0; });
    DebugMenuAddCmd("Cam", "Reset Statics", ResetCamStatics);

    // Coral sun shadow map: its own page, its own file. The switch is
    // [Coral] Shadow in revc.toml, with ShadowResolution and ShadowDistance.
    CoralShadow::AddDebugMenu();

    CTweakVars::AddDBG("Debug");
    // The sea as a shader, in its own Water section on the Coral page.
    DebugMenuAddVarBool8("Coral|Water", "Shader sea",
                         &CoralWater::WaterEnabled, nil);
    DebugMenuAddVar("Coral|Water", "Waves", &CoralWater::WaterWaves, nil, 0.1f,
                    0.0f, 2.0f);
    DebugMenuAddVar("Coral|Water", "Reflection",
                    &CoralWater::WaterReflection, nil, 0.05f, 0.0f, 1.0f);
    DebugMenuAddVar("Coral|Water", "Foam", &CoralWater::WaterFoam, nil, 0.1f,
                    0.0f, 2.0f);


    // Coral's HDR half: the same switches as [Coral] in revc.toml, driving
    // src/renderer/CoralHDR.cpp. The page is separate from the Render rows
    // above so the two halves of Coral stay apart.
    {
      static const char *coralToneMaps[] = {"None", "ACES", "Reinhard"};
      DebugMenuAddVarBool8("Coral", "Hdr", &CoralHDR::Hdr, nil);
      DebugMenuAddVar("Coral", "Exposure", &CoralHDR::Exposure, nil, 0.05f,
                      0.05f, 8.0f);
      DebugMenuEntry *toneMap =
          DebugMenuAddVar("Coral", "Tone map", &CoralHDR::ToneMap, nil, 1,
                          CoralHDR::TONEMAP_NONE, CoralHDR::TONEMAP_REINHARD,
                          coralToneMaps);
      DebugMenuEntrySetWrap(toneMap, true);
      DebugMenuAddVar("Coral", "Bloom", &CoralHDR::Bloom, nil, 0.05f, 0.0f,
                      1.0f);
      DebugMenuAddVarBool8("Coral", "Eye adaptation", &CoralHDR::Adapt, nil);
    }

  }
}
#endif

#ifndef __MWERKS__
#ifndef MASTER
const int re3_buffsize = 1024;
static char re3_buff[re3_buffsize];
#endif

#ifndef MASTER
void re3_assert(const char *expr, const char *filename, unsigned int lineno,
                const char *func) {
#ifdef _WIN32
  int nCode;

  strcpy_s(re3_buff, re3_buffsize, "Assertion failed!");
  strcat_s(re3_buff, re3_buffsize, "\n");

  strcat_s(re3_buff, re3_buffsize, "File: ");
  strcat_s(re3_buff, re3_buffsize, filename);
  strcat_s(re3_buff, re3_buffsize, "\n");

  strcat_s(re3_buff, re3_buffsize, "Line: ");
  _itoa_s(lineno, re3_buff + strlen(re3_buff), re3_buffsize - strlen(re3_buff),
          10);
  strcat_s(re3_buff, re3_buffsize, "\n");

  strcat_s(re3_buff, re3_buffsize, "Function: ");
  strcat_s(re3_buff, re3_buffsize, func);
  strcat_s(re3_buff, re3_buffsize, "\n");

  strcat_s(re3_buff, re3_buffsize, "Expression: ");
  strcat_s(re3_buff, re3_buffsize, expr);
  strcat_s(re3_buff, re3_buffsize, "\n");

  strcat_s(re3_buff, re3_buffsize, "\n");
  strcat_s(re3_buff, re3_buffsize, "(Press Retry to debug the application)");

  // A dialog needs someone at the keyboard, which is not what a script being
  // brought up can afford: [Debug] AssertDialog = 0 leaves the failure in the
  // log and lets the game continue.
  uint32 dialog = 1;
  ReadSettingFromFile("revc.toml", "Debug", "AssertDialog", &dialog);
  if (dialog == 0) {
    char text[re3_buffsize];
    strcpy_s(text, re3_buffsize, re3_buff);
    debug("[ASSERT] %s\n", text);
    return;
  }

  // leave a dump behind even if the message box is dismissed or the process
  // is killed from the outside
  WriteCrashDumpNow(re3_buff);

  nCode = ::MessageBoxA(nil, re3_buff, "reVC Assertion Failed!",
                        MB_ABORTRETRYIGNORE | MB_ICONHAND | MB_SETFOREGROUND |
                            MB_TASKMODAL);

  if (nCode == IDABORT) {
    raise(SIGABRT);
    _exit(3);
  }

  if (nCode == IDRETRY) {
    __debugbreak();
    return;
  }

  if (nCode == IDIGNORE)
    return;

  abort();
#else
  // TODO
  printf("\nreVC ASSERT FAILED\n\tFile: %s\n\tLine: %d\n\tFunction: "
         "%s\n\tExpression: %s\n",
         filename, lineno, func, expr);
  assert(false);
#endif
}
#endif

void re3_debug(const char *format, ...) {
#ifndef MASTER
  char buff[re3_buffsize];
  va_list va;
  va_start(va, format);
#ifdef _WIN32
  vsprintf_s(buff, re3_buffsize, format, va);
#else
  vsprintf(buff, format, va);
#endif
  va_end(va);
#if defined ANDROID
  __android_log_print(ANDROID_LOG_DEBUG, "reVC-DEBUG", buff);
#endif
  // The logger adds the marker, the file and the console sink; the old
  // CDebug text buffer went with the bitmap menu.
  Log::Write(LOGCAT_DEFAULT, LOGLEVEL_DEBUG, "%s", buff);
#endif
}

#ifndef MASTER
void re3_trace(const char *filename, unsigned int lineno, const char *func,
               const char *format, ...) {
  char format2[re3_buffsize];
  va_list va;
  va_start(va, format);
  vsnprintf(format2, sizeof(format2), format, va);
  va_end(va);

  Log::Write(LOGCAT_DEFAULT, LOGLEVEL_TRACE, "[%s.%s:%d]: %s", filename, func,
             lineno, format2);
}
#endif

#ifndef MASTER
void re3_usererror(const char *format, ...) {
  va_list va;
  va_start(va, format);
#ifdef _WIN32
  vsprintf_s(re3_buff, re3_buffsize, format, va);
  va_end(va);

  ::MessageBoxA(nil, re3_buff, "reVC Error!",
                MB_OK | MB_ICONHAND | MB_SETFOREGROUND | MB_TASKMODAL);

  raise(SIGABRT);
  _exit(3);
#else
  vsprintf(re3_buff, format, va);
#if defined ANDROID
  __android_log_print(ANDROID_LOG_ERROR, "reVC-ERROR", re3_buff);
#endif
  printf("\nreVC Error!\n\t%s\n", re3_buff);
  assert(false);
#endif
}
#endif
#endif

#ifdef VALIDATE_SAVE_SIZE
int32 _saveBufCount;
#endif
