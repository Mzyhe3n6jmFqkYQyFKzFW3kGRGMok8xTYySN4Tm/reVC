#include "common.h"
#ifdef DEBUGMENU
#include "Clock.h"
#include "ColStore.h"
#include "ControllerConfig.h"
#include "Log.h"
#include "Pad.h"
#include "PlayerInfo.h"
#include "Pools.h"
#include "RwHelper.h"
#include "Streaming.h"
#include "Timer.h"
#include "TxdStore.h"
#include "Wanted.h"
#include "Weather.h"
#include "World.h"
#include "debugmenu.h"
#include "main.h"
#include "re3_inttypes.h"
#include "templates.h"

#include <string>
#include <type_traits>
#include <vector>

// The cursor comes from the window the skeleton owns, which is a different
// object per backend: crossplatform.h declares the platform global for this
// one (and pulls in win.h for the Win32 backend), and windows.h is what the
// HWND branch below reads through.
#include "crossplatform.h"
#if defined(_WIN32) && (defined RW_D3D9 || defined RWLIBS)
#include <windows.h>
#endif

#ifdef _WIN32
// psapi.h needs the Windows types (BOOL, HANDLE, WINAPI) and does not include
// them itself; the Direct3D build gets windows.h through common.h, the GL3 one
// does not, so it is asked for here and first.
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif

#include "imgui.h"
#include "imgui_rw.h"
#include "luaconsole.h"

// re3.cpp owns the settings file and the TOML parser.
bool ReadIniIfExists(const char *cat, const char *key, bool *out);
bool ReadIniIfExists(const char *cat, const char *key, int32 *out);
bool ReadIniIfExists(const char *cat, const char *key, char *out, int size);
void StoreIni(const char *cat, const char *key, int32 val);
void StoreIni(const char *cat, const char *key, char *val, int size);

// ImGui's scalar widgets need the matching data type enum for the C++ type the
// menu entries store.
template <typename T> struct ImGuiDataTypeOf;
#define IMGUI_TYPE(T, E)                                                       \
  template <> struct ImGuiDataTypeOf<T> {                                      \
    static const ImGuiDataType value = E;                                      \
  }
IMGUI_TYPE(int8, ImGuiDataType_S8);
IMGUI_TYPE(int16, ImGuiDataType_S16);
IMGUI_TYPE(int32, ImGuiDataType_S32);
IMGUI_TYPE(int64, ImGuiDataType_S64);
IMGUI_TYPE(uint8, ImGuiDataType_U8);
IMGUI_TYPE(uint16, ImGuiDataType_U16);
IMGUI_TYPE(uint32, ImGuiDataType_U32);
IMGUI_TYPE(uint64, ImGuiDataType_U64);
IMGUI_TYPE(float, ImGuiDataType_Float);
IMGUI_TYPE(double, ImGuiDataType_Double);
#undef IMGUI_TYPE

// The value format the widget carries, per type. The old entry formats were
// padded for the bitmap font's fixed-width columns, which a widget does not
// want.
template <typename T> const char *ValueFormat(void);
template <> const char *ValueFormat<int8>(void) { return "%d"; }
template <> const char *ValueFormat<int16>(void) { return "%d"; }
template <> const char *ValueFormat<int32>(void) { return "%d"; }
template <> const char *ValueFormat<int64>(void) { return "%lld"; }
template <> const char *ValueFormat<uint8>(void) { return "%u"; }
template <> const char *ValueFormat<uint16>(void) { return "%u"; }
template <> const char *ValueFormat<uint32>(void) { return "%u"; }
template <> const char *ValueFormat<uint64>(void) { return "%llu"; }
template <> const char *ValueFormat<float>(void) { return "%.3f"; }
template <> const char *ValueFormat<double>(void) { return "%.3f"; }

// The search box is case insensitive; there is no strcasestr on Windows.
static bool ContainsNoCase(const char *haystack, const char *needle) {
  if (needle == nil || needle[0] == '\0')
    return true;
  if (haystack == nil)
    return false;
  size_t length = strlen(needle);
  for (const char *at = haystack; *at != '\0'; at++)
    if (strncasecmp(at, needle, length) == 0)
      return true;
  return false;
}

/*
 * *****************************
 * The rows
 * *****************************
 */

// A row of the menu. The registration functions hand one back so a caller can
// change it afterwards (the wrap flag, the string list, the variable it points
// at), which is what the old interface did.
struct DebugMenuEntry {
  std::string name;
  virtual ~DebugMenuEntry(void) {}
  virtual void Draw(void) = 0;
  bool Matches(const char *filter) const {
    return ContainsNoCase(name.c_str(), filter);
  }
  // Only a scalar row has anything to set; a command ignores these.
  virtual void SetWrap(bool wrap) { (void)wrap; }
  virtual void SetStrings(const char **strings) { (void)strings; }
  virtual void SetAddress(void *address) { (void)address; }
};

struct DebugMenuEntryCmd : DebugMenuEntry {
  TriggerFunc triggerFunc;

  DebugMenuEntryCmd(const char *entryName, TriggerFunc func) {
    name = entryName;
    triggerFunc = func;
  }

  void Draw(void) override {
    if (ImGui::Button(name.c_str()) && triggerFunc != nil)
      triggerFunc();
  }
};

// One scalar the game owns. The type is the caller's: the registration passes a
// pointer of the type it stores, so the bounds and the step are that type too
// and the widget edits the variable directly.
template <typename T> struct DebugMenuEntryVar : DebugMenuEntry {
  T *variable;
  T lowerBound, upperBound, step;
  bool wrapAround;
  const char **strings;
  TriggerFunc triggerFunc;

  DebugMenuEntryVar(const char *entryName, T *ptr, TriggerFunc func, T valueStep,
                    T lower, T upper, const char **names) {
    name = entryName;
    variable = ptr;
    triggerFunc = func;
    step = valueStep;
    lowerBound = lower;
    upperBound = upper;
    strings = names;
    wrapAround = false;
  }

  void SetWrap(bool wrap) override { wrapAround = wrap; }
  void SetStrings(const char **names) override { strings = names; }
  void SetAddress(void *address) override {
    // The two types the old callers retarget with this.
    if constexpr (std::is_same_v<T, int32> || std::is_same_v<T, float>)
      variable = (T *)address;
    else
      (void)address;
  }

  void Changed(T value) {
    if (*variable == value)
      return;
    *variable = value;
    if (triggerFunc != nil)
      triggerFunc();
  }

  // A string list turned the old value into a word ("Sunny", "Foggy"); the
  // combo keeps the words.
  void DrawStrings(void) {
    int count = (int)(upperBound - lowerBound) + 1;
    if (count < 1)
      return;
    int index = (int)(*variable - lowerBound);
    if (index < 0)
      index = 0;
    if (index >= count)
      index = count - 1;
    if (ImGui::Combo("##value", &index, strings, count))
      Changed((T)(lowerBound + index));
  }

  // The old menu had a name column and a value column; the widget keeps that
  // shape, because a slider with no name next to it says nothing about what it
  // is changing.
  void NameColumn(void) {
    float available = ImGui::GetContentRegionAvail().x;
    float labelWidth = Min(280.0f, available * 0.45f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name.c_str());
    ImGui::SameLine(labelWidth);
    ImGui::SetNextItemWidth(-1.0f);
  }

  // The old menu stepped a value with left/right and wrapped it: past the last
  // value the next step starts again at the first. The buttons keep that.
  void Step(T delta) {
    T value = *variable;
    if (delta >= (T)0) {
      if (value + delta > upperBound)
        value = wrapAround
                    ? (T)(lowerBound + ((value + delta) - upperBound) - (T)1)
                    : upperBound;
      else
        value = (T)(value + delta);
    } else {
      T magnitude = (T)((T)0 - delta);
      if (value < lowerBound + magnitude)
        value = wrapAround
                    ? (T)(upperBound - ((lowerBound + magnitude) - value) +
                          (T)1)
                    : lowerBound;
      else
        value = (T)(value - magnitude);
    }
    Changed(value);
  }

  void Draw(void) override {
    ImGui::PushID(name.c_str());
    if (strings != nil) {
      NameColumn();
      DrawStrings();
      ImGui::PopID();
      return;
    }
    // Wrapped 0/1 is a switch, and a switch carries its name on the right.
    if constexpr (std::is_integral_v<T>) {
      if (wrapAround && lowerBound == (T)0 && upperBound == (T)1) {
        bool value = *variable != 0;
        if (ImGui::Checkbox(name.c_str(), &value))
          Changed(value ? (T)1 : (T)0);
        ImGui::PopID();
        return;
      }
    }

    T lo = lowerBound, hi = upperBound;
    const char *format = ValueFormat<T>();

    NameColumn();
    if constexpr (std::is_integral_v<T>) {
      if (wrapAround) {
        // Step and wrap, the way left/right did on the old menu.
        if (ImGui::Button("-", ImVec2(26.0f, 0.0f)))
          Step((T)((T)0 - step));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-34.0f);
        if (ImGui::SliderScalar("##value", ImGuiDataTypeOf<T>::value, variable,
                                &lo, &hi, format))
          Changed(*variable);
        ImGui::SameLine();
        if (ImGui::Button("+", ImVec2(26.0f, 0.0f)))
          Step(step);
        ImGui::PopID();
        return;
      }
    }
    if (ImGui::SliderScalar("##value", ImGuiDataTypeOf<T>::value, variable, &lo,
                            &hi, format))
      Changed(*variable);
    ImGui::PopID();
  }
};

/*
 * *****************************
 * Pages
 * *****************************
 */

// A page is what used to be a top-level menu path ("Cam", "Render", "Debug");
// a path with a "|" in it nests, and the nest becomes a collapsing section.
struct DebugMenuGroup {
  std::string name;
  std::vector<DebugMenuEntry *> entries;
  std::vector<DebugMenuGroup> groups;

  DebugMenuGroup *FindOrAdd(const char *groupName) {
    for (auto &group : groups)
      if (group.name == groupName)
        return &group;
    groups.emplace_back();
    groups.back().name = groupName;
    return &groups.back();
  }

  void DeleteEntries(void) {
    for (auto *entry : entries)
      delete entry;
    entries.clear();
    for (auto &group : groups)
      group.DeleteEntries();
  }
};

struct DebugMenuPage {
  std::string name;
  DebugMenuGroup root;
};

static std::vector<DebugMenuPage> s_pages;

static DebugMenuPage *FindPage(const char *name) {
  for (auto &page : s_pages)
    if (page.name == name)
      return &page;
  // The old menu sorted its top level, so the navigation reads alphabetically
  // however the registrations happen to be ordered.
  auto at = s_pages.begin();
  while (at != s_pages.end() && at->name < name)
    ++at;
  at = s_pages.emplace(at);
  at->name = name;
  return &*at;
}

// Walks "Page|Group|Group" and hands back where new rows go.
static DebugMenuGroup *FindGroup(const char *path) {
  if (path == nil)
    return nil;
  std::string text(path);
  size_t start = 0;
  bool first = true;
  DebugMenuGroup *group = nil;
  while (start <= text.size()) {
    size_t end = text.find('|', start);
    std::string part = text.substr(
        start, end == std::string::npos ? std::string::npos : end - start);
    if (!part.empty()) {
      if (first) {
        group = &FindPage(part.c_str())->root;
        first = false;
      } else {
        group = group->FindOrAdd(part.c_str());
      }
    }
    if (end == std::string::npos)
      break;
    start = end + 1;
  }
  return group;
}

static int CountEntries(const DebugMenuGroup &group) {
  int count = (int)group.entries.size();
  for (auto &child : group.groups)
    count += CountEntries(child);
  return count;
}

static bool GroupMatches(const DebugMenuGroup &group, const char *filter) {
  for (auto *entry : group.entries)
    if (entry->Matches(filter))
      return true;
  for (auto &child : group.groups)
    if (GroupMatches(child, filter))
      return true;
  return false;
}

static void DrawGroup(const DebugMenuGroup &group, const char *filter) {
  for (auto *entry : group.entries)
    if (entry->Matches(filter))
      entry->Draw();

  for (auto &child : group.groups) {
    if (!GroupMatches(child, filter))
      continue;
    if (!ImGui::CollapsingHeader(child.name.c_str(),
                                 ImGuiTreeNodeFlags_DefaultOpen))
      continue;
    ImGui::PushID(child.name.c_str());
    ImGui::Indent(12.0f);
    DrawGroup(child, filter);
    ImGui::Unindent(12.0f);
    ImGui::PopID();
  }
}

/*
 * *****************************
 * Registration
 * *****************************
 */

template <typename T>
static DebugMenuEntry *AddVar(const char *path, const char *name, T *ptr,
                              TriggerFunc triggerFunc, T step, T lowerBound,
                              T upperBound, const char **strings) {
  DebugMenuGroup *group = FindGroup(path);
  if (group == nil)
    return nil;
  auto *entry = new DebugMenuEntryVar<T>(name, ptr, triggerFunc, step,
                                         lowerBound, upperBound, strings);
  group->entries.push_back(entry);
  return entry;
}

DebugMenuEntry *DebugMenuAddInt8(const char *path, const char *name, int8 *ptr,
                                 TriggerFunc triggerFunc, int8 step,
                                 int8 lowerBound, int8 upperBound,
                                 const char **strings) {
  return AddVar<int8>(path, name, ptr, triggerFunc, step, lowerBound, upperBound,
                      strings);
}
DebugMenuEntry *DebugMenuAddInt16(const char *path, const char *name, int16 *ptr,
                                  TriggerFunc triggerFunc, int16 step,
                                  int16 lowerBound, int16 upperBound,
                                  const char **strings) {
  return AddVar<int16>(path, name, ptr, triggerFunc, step, lowerBound,
                       upperBound, strings);
}
DebugMenuEntry *DebugMenuAddInt32(const char *path, const char *name, int32 *ptr,
                                  TriggerFunc triggerFunc, int32 step,
                                  int32 lowerBound, int32 upperBound,
                                  const char **strings) {
  return AddVar<int32>(path, name, ptr, triggerFunc, step, lowerBound,
                       upperBound, strings);
}
DebugMenuEntry *DebugMenuAddInt64(const char *path, const char *name, int64 *ptr,
                                  TriggerFunc triggerFunc, int64 step,
                                  int64 lowerBound, int64 upperBound,
                                  const char **strings) {
  return AddVar<int64>(path, name, ptr, triggerFunc, step, lowerBound,
                       upperBound, strings);
}
DebugMenuEntry *DebugMenuAddUInt8(const char *path, const char *name,
                                  uint8 *ptr, TriggerFunc triggerFunc,
                                  uint8 step, uint8 lowerBound,
                                  uint8 upperBound, const char **strings) {
  return AddVar<uint8>(path, name, ptr, triggerFunc, step, lowerBound,
                       upperBound, strings);
}
DebugMenuEntry *DebugMenuAddUInt16(const char *path, const char *name,
                                   uint16 *ptr, TriggerFunc triggerFunc,
                                   uint16 step, uint16 lowerBound,
                                   uint16 upperBound, const char **strings) {
  return AddVar<uint16>(path, name, ptr, triggerFunc, step, lowerBound,
                        upperBound, strings);
}
DebugMenuEntry *DebugMenuAddUInt32(const char *path, const char *name,
                                   uint32 *ptr, TriggerFunc triggerFunc,
                                   uint32 step, uint32 lowerBound,
                                   uint32 upperBound, const char **strings) {
  return AddVar<uint32>(path, name, ptr, triggerFunc, step, lowerBound,
                        upperBound, strings);
}
DebugMenuEntry *DebugMenuAddUInt64(const char *path, const char *name,
                                   uint64 *ptr, TriggerFunc triggerFunc,
                                   uint64 step, uint64 lowerBound,
                                   uint64 upperBound, const char **strings) {
  return AddVar<uint64>(path, name, ptr, triggerFunc, step, lowerBound,
                        upperBound, strings);
}
DebugMenuEntry *DebugMenuAddFloat32(const char *path, const char *name,
                                    float *ptr, TriggerFunc triggerFunc,
                                    float step, float lowerBound,
                                    float upperBound) {
  return AddVar<float>(path, name, ptr, triggerFunc, step, lowerBound,
                       upperBound, nil);
}
DebugMenuEntry *DebugMenuAddFloat64(const char *path, const char *name,
                                    double *ptr, TriggerFunc triggerFunc,
                                    double step, double lowerBound,
                                    double upperBound) {
  return AddVar<double>(path, name, ptr, triggerFunc, step, lowerBound,
                        upperBound, nil);
}

DebugMenuEntry *DebugMenuAddCmd(const char *path, const char *name,
                                TriggerFunc triggerFunc) {
  DebugMenuGroup *group = FindGroup(path);
  if (group == nil)
    return nil;
  auto *entry = new DebugMenuEntryCmd(name, triggerFunc);
  group->entries.push_back(entry);
  return entry;
}

void DebugMenuEntrySetWrap(DebugMenuEntry *e, bool wrap) {
  if (e != nil)
    e->SetWrap(wrap);
}

void DebugMenuEntrySetStrings(DebugMenuEntry *e, const char **strings) {
  if (e != nil)
    e->SetStrings(strings);
}

// The entries live and die with the page that owns them, and the tree is
// rebuilt when the game is re-initialised, so a pointer a caller kept can be
// stale. Walking the tree turns a stale entry into a no-op instead of a write
// to freed memory.
static bool IsLiveEntry(const DebugMenuGroup &group, DebugMenuEntry *entry) {
  for (auto *e : group.entries)
    if (e == entry)
      return true;
  for (auto &child : group.groups)
    if (IsLiveEntry(child, entry))
      return true;
  return false;
}

void DebugMenuEntrySetAddress(DebugMenuEntry *e, void *addr) {
  if (e == nil)
    return;
  for (auto &page : s_pages)
    if (IsLiveEntry(page.root, e)) {
      e->SetAddress(addr);
      return;
    }
}

/*
 * *****************************
 * The menu
 * *****************************
 */

#define KEYJUSTDOWN(k) ControlsManager.GetIsKeyboardKeyJustDown((RsKeyCodes)k)
#define KEYDOWN(k) ControlsManager.GetIsKeyboardKeyDown((RsKeyCodes)k)
#define CTRLJUSTDOWN(key)                                                      \
  ((KEYDOWN(rsLCTRL) || KEYDOWN(rsRCTRL)) && KEYJUSTDOWN((RsKeyCodes)key) ||   \
   (KEYJUSTDOWN(rsLCTRL) || KEYJUSTDOWN(rsRCTRL)) && KEYDOWN((RsKeyCodes)key))

static bool s_menuOn;
static bool s_menuInitialized;
static int s_screenWidth, s_screenHeight;
static float s_mouseX, s_mouseY;
// Wheel notches taken from the game while the UI is up, handed to ImGui on the
// next frame.
static float s_wheel;
static char s_search[128];
static std::string s_selectedPage = "Cam";

static int32 s_menuX = 12, s_menuY = 40;
static int32 s_memoryX = 12, s_memoryY = 40;
static int32 s_memoryW = 500, s_memoryH = 700;
static int32 s_playerX = 12, s_playerY = 420;

// The overlays: separate windows, each with its own toggle on the Debug page.
// On to begin with for the debug numbers, because they are what replaced the
// frame and position the game font used to draw.
bool gbShowMemoryInfo;
bool gbShowDebugInfo = true;
bool gbShowPlayerInfo;

static void UpdateCursor(void) {
  // The game hides the system cursor and turns relative mouse movement into
  // camera deltas. While the UI is up the recentring is skipped, so the real
  // cursor can still be read from the window the skeleton owns and used for the
  // UI. Which window that is depends on the backend, so each one asks its own
  // library; PSGLOBAL(window) is only an HWND on Win32, and the glfw host - gl3
  // and Vulkan on POSIX - answers with the cursor GLFW tracks.
#if (defined(RW_D3D9) || defined(RW_D3D12) || defined(RW_VULKAN) || defined(RWLIBS)) && \
    !defined GLFW_HOST
  POINT pt;
  if (GetCursorPos(&pt)) {
    HWND wnd = (HWND)PSGLOBAL(window);
    if (wnd && ScreenToClient(wnd, &pt)) {
      s_mouseX = (float)pt.x;
      s_mouseY = (float)pt.y;
    }
  }
#elif defined(GLFW_HOST) && defined(LIBRW_SDL2)
  int x, y;
  SDL_GetMouseState(&x, &y);
  s_mouseX = (float)x;
  s_mouseY = (float)y;
#elif defined(GLFW_HOST)
  double x, y;
  glfwGetCursorPos(PSGLOBAL(window), &x, &y);
  s_mouseX = (float)x;
  s_mouseY = (float)y;
#endif

  if (s_mouseX < 0.0f)
    s_mouseX = 0.0f;
  if (s_mouseY < 0.0f)
    s_mouseY = 0.0f;
  if (s_screenWidth > 0 && s_mouseX >= s_screenWidth)
    s_mouseX = s_screenWidth - 1.0f;
  if (s_screenHeight > 0 && s_mouseY >= s_screenHeight)
    s_mouseY = s_screenHeight - 1.0f;
}

// Opens or closes the menu from a script, so a page can be photographed without
// a keyboard: the same state Ctrl+J toggles.
void DebugMenuSetOpen(bool on) {
  s_menuOn = on;
  if (on) {
    s_mouseX = (s_screenWidth > 0 ? s_screenWidth : 1280) * 0.5f;
    s_mouseY = (s_screenHeight > 0 ? s_screenHeight : 720) * 0.5f;
  }
}

// Selects a page by name from a script, so a page can be photographed.
void DebugMenuSetPage(const char *name) {
  if (name != nil && name[0] != '\0')
    s_selectedPage = name;
}

bool DebugMenuActive(void) {
  // the game recentres the mouse every frame unless this says otherwise, and
  // the console needs the pointer as much as the menu does
  return s_menuOn || CLuaConsole::IsOpen();
}

bool DebugMenuWantsKeyboard(void) {
  return s_menuOn && ImGui::GetCurrentContext() != nil &&
         ImGui::GetIO().WantCaptureKeyboard;
}

void DebugMenuInputGate(void) {
  // Only the menu and the console take the wheel. The overlays are displays: a
  // wheel over one of them is still the game's, the way it was before.
  if (!DebugMenuActive())
    return;

  // The wheel reaches the game two ways: CPad counts notches for the radio
  // (TakeMouseWheelNotches) and sets WHEELUP/WHEELDN, which the camera zoom
  // reads. Both belong to the UI while it is up, so both are taken here - this
  // runs right after the pad has been read, before anything asks it.
  int32 notches = CPad::TakeMouseWheelNotches();
  if (notches != 0)
    s_wheel += (float)notches;

  CPad *pad = CPad::GetPad(0);
  pad->NewMouseControllerState.WHEELUP = false;
  pad->NewMouseControllerState.WHEELDN = false;
  pad->OldMouseControllerState.WHEELUP = false;
  pad->OldMouseControllerState.WHEELDN = false;
}

void DebugMenuProcess(void) {
  CLuaConsole::Process();

  if (CTRLJUSTDOWN('M')) {
    s_menuOn = !s_menuOn;
    if (s_menuOn) {
      // The cursor starts in the middle so it is on screen and visible the
      // moment the menu opens.
      s_mouseX = (s_screenWidth > 0 ? s_screenWidth : 1280) * 0.5f;
      s_mouseY = (s_screenHeight > 0 ? s_screenHeight : 720) * 0.5f;
    }
  }
  // The console takes the mouse and the keys the same way the menu does, so a
  // script line can be typed without the camera turning or the player walking.
  if (!s_menuOn && !CLuaConsole::IsOpen())
    return;

  // Do not set DisablePlayerControls here. Every car, AI ones included, is
  // driven through pad 0, and the car controller brakes when pad 0 reports that
  // the player is not in control, which stopped all traffic. Clearing the pad
  // state only stops the player from walking while the menu is open.
  CPad *pad = CPad::GetPad(0);
  pad->NewState.Clear();
  pad->OldState.Clear();

  if (!s_menuInitialized)
    DebugMenuInit();

  UpdateCursor();
  // Zero the mouse position so the camera won't move
  pad->NewMouseControllerState.x = 0.0f;
  pad->NewMouseControllerState.y = 0.0f;
}

void DebugMenuInit(void) {
  if (s_menuInitialized)
    return;
  ImGuiRW_Init();
  s_menuInitialized = true;
}

void DebugMenuShutdown(void) {
  if (!s_menuInitialized)
    return;
  ImGuiRW_Shutdown();
  for (auto &page : s_pages)
    page.root.DeleteEntries();
  s_pages.clear();
  s_selectedPage = "Cam";
  s_menuOn = false;
  s_menuInitialized = false;
}

/*
 * *****************************
 * The windows
 * *****************************
 */

template <typename P> static void PoolRow(const char *name, P *pool) {
  if (pool == nil)
    return;
  ImGui::Text("%-10s %6d / %d", name, pool->GetNoOfUsedSpaces(),
              pool->GetSize());
}

// Memory only: what the budget has committed, where it went, and how full each
// store is. Everything that is not a number about memory lives in the Debug and
// Player windows. The three overlays are windows of their own and stay up with
// the menu closed: they are what one wants on screen while playing.
static void DrawMemoryBody(void) {
  const uint32 MB = 1024 * 1024;
  ImGui::Text("budget    %u / %u MB", (uint32)(PoolBudgetUsed() / MB),
              (uint32)(PoolBudgetTotal() / MB));
  ImGui::Text("  pools   %u MB",
              (uint32)((PoolBudgetUsed() - PoolBudgetRwUsed() -
                        PoolBudgetVideoUsed() - PoolBudgetAudioUsed()) /
                       MB));
  ImGui::Text("  heap    %u MB", (uint32)(PoolBudgetRwUsed() / MB));
  ImGui::Text("  video   %u MB", (uint32)(PoolBudgetVideoUsed() / MB));
  ImGui::Text("  audio   %u MB", (uint32)(PoolBudgetAudioUsed() / MB));
  // the sector size of the files that are loaded, not their heap size; the
  // geometry and textures built from them take a good deal more
  ImGui::Text("  files   %u MB  (cd size)",
              (uint32)(CStreaming::ms_memoryUsed / MB));
#ifdef _WIN32
  {
    // what the process really costs, so the numbers above can be compared with
    // something outside the engine
    PROCESS_MEMORY_COUNTERS_EX pmc;
    memset(&pmc, 0, sizeof(pmc));
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc))) {
      ImGui::Text("private   %u MB", (uint32)(pmc.PrivateUsage / MB));
      ImGui::Text("ws        %u MB   peak %u MB",
                  (uint32)(pmc.WorkingSetSize / MB),
                  (uint32)(pmc.PeakWorkingSetSize / MB));
    }
  }
#endif
  ImGui::Separator();
  PoolRow("PtrNode", CPools::GetPtrNodePool());
  PoolRow("EntryInfo", CPools::GetEntryInfoNodePool());
  PoolRow("Ped", CPools::GetPedPool());
  PoolRow("Vehicle", CPools::GetVehiclePool());
  PoolRow("Building", CPools::GetBuildingPool());
  PoolRow("Treadable", CPools::GetTreadablePool());
  PoolRow("Object", CPools::GetObjectPool());
  PoolRow("Dummy", CPools::GetDummyPool());
  PoolRow("AudioScript", CPools::GetAudioScriptObjectPool());
  PoolRow("ColModel", CPools::GetColModelPool());
  ImGui::Text("%-10s %6d / %d", "TXD", CTxdStore::GetNumSlots(),
              CTxdStore::GetSlotCapacity());
  ImGui::Text("%-10s %6d / %d", "COL", CColStore::GetNumSlots(),
              CColStore::GetSlotCapacity());
}

// The memory overlay. It is its own top-level window, with its own toggle and
// its own place and size, so it can be up on its own with the menu closed.
static void RenderMemoryInfo(void) {
  // Where it was left, kept on screen: a layout from a bigger display must not
  // put it outside the window.
  float width = (float)s_memoryW;
  float height = (float)s_memoryH;
  if (s_screenWidth > 0) {
    if (width > (float)s_screenWidth - 16.0f)
      width = (float)s_screenWidth - 16.0f;
    if (height > (float)s_screenHeight - 16.0f)
      height = (float)s_screenHeight - 16.0f;
  }
  float x = (float)s_memoryX;
  float y = (float)s_memoryY;
  if (s_screenWidth > 0 && x + width > (float)s_screenWidth)
    x = (float)s_screenWidth - width;
  if (s_screenHeight > 0 && y + height > (float)s_screenHeight)
    y = (float)s_screenHeight - height;
  if (x < 0.0f)
    x = 0.0f;
  if (y < 0.0f)
    y = 0.0f;

  ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.85f);
  ImGui::Begin("Memory", nil, ImGuiWindowFlags_NoSavedSettings);
  ImVec2 pos = ImGui::GetWindowPos();
  ImVec2 size = ImGui::GetWindowSize();
  s_memoryX = (int32)pos.x;
  s_memoryY = (int32)pos.y;
  s_memoryW = (int32)size.x;
  s_memoryH = (int32)size.y;

  DrawMemoryBody();
  ImGui::End();
}

// Player state, none of it memory. It stays a window of its own: it is what one
// wants on screen while playing with the menu closed.
static void RenderPlayerInfo(void) {
  ImGui::SetNextWindowPos(ImVec2((float)s_playerX, (float)s_playerY),
                          ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.85f);
  ImGui::Begin("Player", nil,
               ImGuiWindowFlags_AlwaysAutoResize |
                   ImGuiWindowFlags_NoSavedSettings);
  ImVec2 pos = ImGui::GetWindowPos();
  s_playerX = (int32)pos.x;
  s_playerY = (int32)pos.y;

  CPed *player = FindPlayerPed();
  if (player) {
    ImGui::Text("speed     %.1f", FindPlayerSpeed().Magnitude());
    CPlayerPed *pp = static_cast<CPlayerPed *>(player);
    if (pp->m_pWanted)
      ImGui::Text("wanted    %d", pp->m_pWanted->GetWantedLevel());
  }
  // The cheat string the user types on the keyboard.
  if (CPad::KeyBoardCheatString[0])
    ImGui::Text("cheat     %s", CPad::KeyBoardCheatString);
  ImGui::End();
}

// The navigation column, then the page beside it: one window, pages on the
// left, and a search box on top that filters both. Only the settings the legacy
// registrations brought live here; the numbers are windows of their own.
static void RenderMenu(void) {
  ImGui::SetNextWindowPos(ImVec2((float)s_menuX, (float)s_menuY),
                          ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2(1180.0f, 720.0f), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSizeConstraints(
      ImVec2(620.0f, 260.0f),
      ImVec2((float)s_screenWidth - 40.0f, (float)s_screenHeight - 80.0f));
  // Opaque: the overlays are drawn first and often sit under this window, and
  // their numbers showing through the page made both unreadable.
  ImGui::SetNextWindowBgAlpha(1.0f);
  ImGui::Begin("Debug Menu", nil, ImGuiWindowFlags_NoSavedSettings);
  ImVec2 pos = ImGui::GetWindowPos();
  s_menuX = (int32)pos.x;
  s_menuY = (int32)pos.y;

  CPlayerInfo &player = CWorld::Players[CWorld::PlayerInFocus];
  if (player.m_pPed)
    ImGui::Text("x %.1f  y %.1f  z %.1f", player.GetPos().x,
                player.GetPos().y, player.GetPos().z);
  else
    ImGui::TextUnformatted("(no player yet)");
  ImGui::SameLine();
  ImGui::SetNextItemWidth(-1.0f);
  ImGui::InputTextWithHint("##search", "search pages and entries", s_search,
                           sizeof(s_search));

  ImGui::BeginChild("pages", ImVec2(320.0f, 0.0f), true);
  for (auto &page : s_pages) {
    if (s_search[0] != '\0' && !ContainsNoCase(page.name.c_str(), s_search) &&
        !GroupMatches(page.root, s_search))
      continue;
    char label[160];
    snprintf(label, sizeof(label), "%s  (%d)", page.name.c_str(),
             CountEntries(page.root));
    if (ImGui::Selectable(label, s_selectedPage == page.name))
      s_selectedPage = page.name;
  }
  ImGui::EndChild();

  ImGui::SameLine();
  ImGui::BeginChild("content", ImVec2(0.0f, 0.0f), false);
  if (s_search[0] != '\0') {
    // A search is not about one page: every row that matches is listed under
    // the page it belongs to, so a setting does not have to be hunted for.
    for (auto &page : s_pages) {
      if (!ContainsNoCase(page.name.c_str(), s_search) &&
          !GroupMatches(page.root, s_search))
        continue;
      ImGui::PushID(page.name.c_str());
      ImGui::SeparatorText(page.name.c_str());
      DrawGroup(page.root, s_search);
      ImGui::PopID();
    }
  } else {
    for (auto &page : s_pages) {
      if (s_selectedPage != page.name)
        continue;
      ImGui::PushID(page.name.c_str());
      DrawGroup(page.root, nil);
      ImGui::PopID();
      break;
    }
  }
  ImGui::EndChild();
  ImGui::End();
}

void DebugMenuRender(void) {
  // No frame, and therefore no ImGui cursor, unless one of our windows is on
  // screen. The overlays count: they are drawn with the menu closed too.
  if (!s_menuInitialized ||
      (!s_menuOn && !gbShowMemoryInfo && !gbShowDebugInfo && !gbShowPlayerInfo &&
       !CLuaConsole::HasToast()))
    return;

  RwCamera *cam = RwCameraGetCurrentCamera();
  if (cam == nil)
    return;
  s_screenWidth = RwRasterGetWidth(RwCameraGetRaster(cam));
  s_screenHeight = RwRasterGetHeight(RwCameraGetRaster(cam));

  float wheel = s_wheel;
  s_wheel = 0.0f;

  if (s_menuOn || CLuaConsole::IsOpen())
    UpdateCursor();

  CPad *pad = CPad::GetPad(0);
  // With only an overlay up the pointer is not read (the game hides it and the
  // overlay is a display): ImGui is told there is no mouse, so a click in the
  // game cannot grab or move a window.
  bool interactive = s_menuOn || CLuaConsole::IsOpen();
  ImGuiRW_NewFrame(CTimer::GetFrameDelta(), (float)s_screenWidth,
                   (float)s_screenHeight,
                   interactive ? s_mouseX : -FLT_MAX,
                   interactive ? s_mouseY : -FLT_MAX,
                   interactive && pad->NewMouseControllerState.LMB != 0,
                   interactive && pad->NewMouseControllerState.RMB != 0,
                   interactive && pad->NewMouseControllerState.MMB != 0, wheel);
  // the game draws its own pointer while it is playing
  ImGui::GetIO().MouseDrawCursor = s_menuOn || CLuaConsole::IsOpen();

  if (gbShowMemoryInfo)
    RenderMemoryInfo();
  if (gbShowDebugInfo) {
    extern void RenderDebugInfoImGui(void);
    RenderDebugInfoImGui();
  }
  if (gbShowPlayerInfo)
    RenderPlayerInfo();
  CLuaConsole::Render();
  CLuaConsole::RenderToast();

  if (s_menuOn)
    RenderMenu();

  ImGui::EndFrame();
  ImGui::Render();
  ImGuiRW_RenderDrawData(ImGui::GetDrawData());
}

void DebugWindowsLoadSettings(void) {
  ReadIniIfExists("Debug", "MenuX", &s_menuX);
  ReadIniIfExists("Debug", "MenuY", &s_menuY);
  // ImGui's own ini is off (io.IniFilename is nil), so the page that was open
  // is remembered here, with the rest of [Debug].
  char page[64];
  page[0] = '\0';
  if (ReadIniIfExists("Debug", "MenuPage", page, sizeof(page)) &&
      page[0] != '\0')
    s_selectedPage = page;
  ReadIniIfExists("Debug", "MemoryWindow", &gbShowMemoryInfo);
  ReadIniIfExists("Debug", "MemoryX", &s_memoryX);
  ReadIniIfExists("Debug", "MemoryY", &s_memoryY);
  ReadIniIfExists("Debug", "MemoryW", &s_memoryW);
  ReadIniIfExists("Debug", "MemoryH", &s_memoryH);
  ReadIniIfExists("Debug", "DebugWindow", &gbShowDebugInfo);
  ReadIniIfExists("Debug", "DebugX", &gDebugInfoWindowX);
  ReadIniIfExists("Debug", "DebugY", &gDebugInfoWindowY);
  ReadIniIfExists("Debug", "PlayerWindow", &gbShowPlayerInfo);
  ReadIniIfExists("Debug", "PlayerX", &s_playerX);
  ReadIniIfExists("Debug", "PlayerY", &s_playerY);
  CLuaConsole::LoadSettings();
}

void DebugWindowsSaveSettings(void) {
  StoreIni("Debug", "MenuX", s_menuX);
  StoreIni("Debug", "MenuY", s_menuY);
  char page[64];
  snprintf(page, sizeof(page), "%s", s_selectedPage.c_str());
  StoreIni("Debug", "MenuPage", page, sizeof(page));
  StoreIni("Debug", "MemoryWindow", gbShowMemoryInfo);
  StoreIni("Debug", "MemoryX", s_memoryX);
  StoreIni("Debug", "MemoryY", s_memoryY);
  StoreIni("Debug", "MemoryW", s_memoryW);
  StoreIni("Debug", "MemoryH", s_memoryH);
  StoreIni("Debug", "DebugWindow", gbShowDebugInfo);
  StoreIni("Debug", "DebugX", gDebugInfoWindowX);
  StoreIni("Debug", "DebugY", gDebugInfoWindowY);
  StoreIni("Debug", "PlayerWindow", gbShowPlayerInfo);
  StoreIni("Debug", "PlayerX", s_playerX);
  StoreIni("Debug", "PlayerY", s_playerY);
  // the log's own settings, written here because this is where [Debug] goes
  char level[32], file[512];
  snprintf(level, sizeof(level), "%s", Log::LevelName(Log::Level()));
  snprintf(file, sizeof(file), "%s", Log::FileSetting());
  StoreIni("Debug", "LogLevel", level, sizeof(level));
  StoreIni("Debug", "LogFile", file, sizeof(file));
  CLuaConsole::SaveSettings();
}
#endif
