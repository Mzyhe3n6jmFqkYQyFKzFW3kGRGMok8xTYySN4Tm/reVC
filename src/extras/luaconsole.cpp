#include "common.h"

#include <deque>
#include <string>

#include "LuaVM.h"
#include "luaconsole.h"

#ifdef DEBUGMENU
#include "debugmenu.h"
#endif

#include "imgui.h"

#ifdef _WIN32
#include <windows.h>
#endif

extern void StoreIni(const char *section, const char *key, int32 value);
extern void StoreIni(const char *section, const char *key, bool value);
extern bool ReadIniIfExists(const char *section, const char *key, int32 *value);
extern bool ReadIniIfExists(const char *section, const char *key, bool *value);

// Enough to scroll back through a bad script without holding the whole log.
#define CONSOLE_MAX_LINES 2000

namespace {

struct Line {
  std::string text;
  bool error;
};

std::deque<Line> s_lines;
bool s_open;
bool s_scrollToBottom;
bool s_focusInput;

char s_input[512];
// A change handed to the active field, applied by its callback on the next
// frame (see SetInput).
char s_pendingInput[512];
bool s_applyPending;

// Completion: the names the word at the end of the line can be, and which of
// them Tab is on. The list survives while the line holds what Tab put there,
// so another Tab walks it; the text the list was asked for is what says
// whether it still applies.
#define COMPLETE_MAX 16
char s_completeHead[256];
char s_completeNames[COMPLETE_MAX][64];
int32 s_completeCount;
int32 s_completeAt = -1;
char s_completeFor[512];
std::deque<std::string> s_history;
int32 s_historyAt = -1;

int32 s_x = 420, s_y = 130;
int32 s_width = 760, s_height = 460;

// The error toast, bottom right: the summary of the last Lua error, and the
// whole message while the pointer is over it. It takes no input of its own
// (ImGuiWindowFlags_NoInputs), so the pointer is read from the mouse position
// against the window rectangle instead: no capture, no focus, nothing to click,
// which is what makes it safe to show during play.
#define TOAST_SECONDS 6.0f
#define TOAST_WIDTH 360.0f
std::string s_toastSummary;
std::string s_toastText;
int32 s_toastCount;
float s_toastLeft;

void Push(const char *text, bool error) {
  Line line;
  line.text = text ? text : "";
  line.error = error;
  s_lines.push_back(line);
  while ((int32)s_lines.size() > CONSOLE_MAX_LINES)
    s_lines.pop_front();
  s_scrollToBottom = true;
}

} // namespace

void CLuaConsole::AddLine(const char *line) { Push(line, false); }

// The logger's queue, drained once a frame: what the file got is what is shown.
static void DrainLog(void) {
  Log::DrainConsole([](eLogLevel level, const char *text) {
    Push(text, level >= LOGLEVEL_WARN);
  });
}

void CLuaConsole::Clear(void) {
  s_lines.clear();
  s_scrollToBottom = true;
}

void CLuaConsole::AddError(const char *where, const char *message) {
  // A whole error, traceback and all: the console is where it is read in full,
  // so it is not cut to a fixed buffer on the way in.
  std::string text;
  if (where != nil && where[0] != '\0') {
    text += where;
    text += ": ";
  }
  text += message ? message : "";
  // The console is not the only reader: what happens in a test run has to
  // reach the log as well. The log's console sink feeds the same text back into
  // the console, so it is not pushed a second time here.
  Log::Write(LOGCAT_SCRIPT, LOGLEVEL_ERROR, "lua error: %s", text.c_str());
}

bool CLuaConsole::IsOpen(void) { return s_open; }

void CLuaConsole::ToastError(const char *message, int32 repeats) {
  const char *text = message ? message : "";
  size_t length = strcspn(text, "\n\r");
  s_toastSummary.assign(text, length);
  s_toastText = text;
  s_toastCount = repeats < 1 ? 1 : repeats;
  s_toastLeft = TOAST_SECONDS;
}

bool CLuaConsole::HasToast(void) { return s_toastLeft > 0.0f; }

void CLuaConsole::RenderToast(void) {
  if (!HasToast())
    return;

  // Running out of time is the only way it goes away by itself; the countdown
  // is held while the pointer is over the window (below), so what is being read
  // stays up.
  ImGuiViewport *viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(
      ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 12.0f,
             viewport->WorkPos.y + viewport->WorkSize.y - 12.0f),
      ImGuiCond_Always, ImVec2(1.0f, 1.0f));
  // A fixed width and a height that follows the text: AlwaysAutoResize does the
  // height, and the constraint keeps the summary from running across the screen.
  ImGui::SetNextWindowSizeConstraints(ImVec2(TOAST_WIDTH, 0.0f),
                                      ImVec2(TOAST_WIDTH, FLT_MAX));

  // A panel of its own, not a see-through label: the debug windows sit in the
  // same corner, and an error that cannot be read over the Memory window is no
  // better than no message at all.
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.08f, 0.11f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.75f, 0.30f, 0.28f, 1.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));

  // NoFocusOnAppearing, NoNav, NoNavFocus and NoInputs together are what keeps
  // the display out of the way: no capture, no focus, no key or button ever
  // read. Nothing here sets MouseDrawCursor.
  ImGui::Begin("Lua error", nil,
               ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                   ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoInputs |
                   ImGuiWindowFlags_NoDecoration |
                   ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_AlwaysAutoResize);

  ImVec2 corner = ImGui::GetWindowPos();
  ImVec2 size = ImGui::GetWindowSize();
  ImVec2 mouse = ImGui::GetIO().MousePos;
  bool hovered = mouse.x >= corner.x && mouse.y >= corner.y &&
                 mouse.x < corner.x + size.x && mouse.y < corner.y + size.y;

  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.55f, 0.50f, 1.0f));
  ImGui::TextUnformatted("Lua error");
  ImGui::PopStyleColor();
  if (s_toastCount > 1)
    ImGui::TextWrapped("%s  (x%d)", s_toastSummary.c_str(), s_toastCount);
  else
    ImGui::TextWrapped("%s", s_toastSummary.c_str());

  // The whole message - the traceback with it - while the pointer is over it.
  // The window is anchored by its bottom right corner, so growing upward to
  // show it cannot push the pointer out of the box it is expanding.
  if (hovered && s_toastText.size() > s_toastSummary.size()) {
    ImGui::Separator();
    float room = viewport->WorkSize.y * 0.45f;
    ImGui::BeginChild("traceback", ImVec2(0.0f, room), false);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.85f, 0.85f, 1.0f));
    ImGui::TextUnformatted(s_toastText.c_str());
    ImGui::PopStyleColor();
    ImGui::EndChild();
  }

  ImGui::End();
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor(2);

  if (!hovered)
    s_toastLeft -= ImGui::GetIO().DeltaTime;
}

void CLuaConsole::SetOpen(bool open) {
  s_open = open;
  if (open) {
    s_scrollToBottom = true;
    // the line is what the console is for, so it takes the keyboard at once
    s_focusInput = true;
  }
}

void CLuaConsole::Toggle(void) { SetOpen(!s_open); }

void CLuaConsole::LoadSettings(void) {
  ReadIniIfExists("Debug", "LuaConsole", &s_open);
  ReadIniIfExists("Debug", "LuaX", &s_x);
  ReadIniIfExists("Debug", "LuaY", &s_y);
  ReadIniIfExists("Debug", "LuaWidth", &s_width);
  ReadIniIfExists("Debug", "LuaHeight", &s_height);
}

void CLuaConsole::SaveSettings(void) {
  int32 open = s_open;
  StoreIni("Debug", "LuaConsole", open);
  StoreIni("Debug", "LuaX", s_x);
  StoreIni("Debug", "LuaY", s_y);
  StoreIni("Debug", "LuaWidth", s_width);
  StoreIni("Debug", "LuaHeight", s_height);
}

static void ClearCompletion(void);

static void RunInput(void) {
  char code[512];
  snprintf(code, sizeof(code), "%s", s_input);
  // the line is done: a completion still pending must not land in the next one
  s_input[0] = '\0';
  s_applyPending = false;
  ClearCompletion();

  char text[700];
  snprintf(text, sizeof(text), "> %s", code);
  CLuaConsole::AddLine(text);

  if (s_history.empty() || s_history.back() != code)
    s_history.push_back(code);
  if (s_history.size() > 100)
    s_history.pop_front();
  s_historyAt = -1;

  // only commands: a line of Lua is `lua <code>`
  char result[1024];
  int32 handled = CLuaVM::RunCommand(code, result, sizeof(result));
  if (handled < 0)
    CLuaConsole::AddError("console", result);
  else if (handled == 0)
    CLuaConsole::AddError("console", "unknown command, try `help`");

  // running a line takes the focus away; the next one starts at once instead
  // of needing a click first
  s_focusInput = true;
}

// While the field is active ImGui keeps its own copy of the text, so a change
// made from here is handed to it through this callback. Writing into s_input
// alone would only be read again once the field loses focus - which is why the
// history and the completion looked like they did nothing.
static void SetInput(const char *text) {
  snprintf(s_pendingInput, sizeof(s_pendingInput), "%s", text);
  s_applyPending = true;
}

static int InputCallback(ImGuiInputTextCallbackData *data) {
  if (!s_applyPending)
    return 0;
  s_applyPending = false;

  data->DeleteChars(0, data->BufTextLen);
  data->InsertChars(0, s_pendingInput);
  data->CursorPos = data->BufTextLen;
  data->SelectionStart = data->SelectionEnd = data->CursorPos;
  return 0;
}

static void ClearCompletion(void) {
  s_completeCount = 0;
  s_completeAt = -1;
  s_completeFor[0] = '\0';
}

// Asks Lua what the word at the end of the line can be, so the list under the
// line follows what is typed. The candidates are only right for the text they
// were asked about, which is what s_completeFor remembers.
static void RefreshCompletion(void) {
  snprintf(s_completeFor, sizeof(s_completeFor), "%s", s_input);
  s_completeCount = 0;
  s_completeAt = -1;

  if (s_input[0] == '\0')
    return;

  char next[512];
  char matched[512];
  if (!CLuaVM::Complete(s_input, next, sizeof(next), matched, sizeof(matched)))
    return;

  // the names come space separated; a command name never holds a space
  for (const char *p = matched; *p;) {
    const char *end = strchr(p, ' ');
    size_t len = end ? (size_t)(end - p) : strlen(p);
    if (len > 0 && s_completeCount < COMPLETE_MAX) {
      snprintf(s_completeNames[s_completeCount], sizeof(s_completeNames[0]),
               "%.*s", (int)len, p);
      s_completeCount++;
    }
    p = end ? end + 1 : p + len;
  }

  // what comes before the word, so a candidate replaces only the word and
  // leaves the arguments in front of it alone (`story ` keeps its command)
  const char *space = strrchr(s_input, ' ');
  size_t head = space ? (size_t)(space - s_input) + 1 : 0;
  snprintf(s_completeHead, sizeof(s_completeHead), "%.*s", (int)head, s_input);
}

// Puts a candidate in the line. It is written into the buffer as well as handed
// to the field: a click takes the focus away, and then only the buffer counts.
static void ApplyCandidate(int32 at) {
  if (at < 0 || at >= s_completeCount)
    return;

  s_completeAt = at;

  char line[512];
  snprintf(line, sizeof(line), "%s%s ", s_completeHead, s_completeNames[at]);
  snprintf(s_input, sizeof(s_input), "%s", line);
  snprintf(s_completeFor, sizeof(s_completeFor), "%s", line);
  SetInput(line);
}

// Tab walks the candidates. One of them is not a choice, so it is completed at
// once; with more the list under the line stays and Tab moves down it.
static void CompleteInput(void) {
  if (strcmp(s_input, s_completeFor) != 0)
    RefreshCompletion();

  if (s_completeCount == 0) {
    ClearCompletion();
    return;
  }

  ApplyCandidate((s_completeAt + 1) % s_completeCount);
}

bool CLuaConsole::HandleInput(unsigned int message, unsigned long long wParam) {
#ifdef DEBUGMENU
  // The debug menu has the only other text field, its search box: while ImGui
  // owns the keyboard the characters go there and the game sees no keys.
  bool wantsKeys = DebugMenuWantsKeyboard();
#else
  bool wantsKeys = false;
#endif
  if (!s_open && !wantsKeys)
    return false;
#ifdef _WIN32
  ImGuiIO &io = ImGui::GetIO();

  if (message == WM_CHAR) {
    // the toggle key would otherwise type itself into the line
    if (GetAsyncKeyState(VK_OEM_3) & 0x8000)
      return true;
    // control characters are not text: the keys below carry those
    unsigned int c = (unsigned int)wParam;
    if (c >= 32 && c != 127)
      io.AddInputCharacter(c);
    return true;
  }

  if (message == WM_KEYDOWN || message == WM_KEYUP) {
    bool down = message == WM_KEYDOWN;

    if (wParam == VK_SHIFT)
      io.AddKeyEvent(ImGuiMod_Shift, down);
    else if (wParam == VK_CONTROL)
      io.AddKeyEvent(ImGuiMod_Ctrl, down);
    else if (wParam == VK_MENU)
      io.AddKeyEvent(ImGuiMod_Alt, down);

    ImGuiKey key = ImGuiKey_None;
    switch (wParam) {
    case VK_BACK:
      key = ImGuiKey_Backspace;
      break;
    case VK_TAB:
      key = ImGuiKey_Tab;
      break;
    case VK_RETURN:
      key = ImGuiKey_Enter;
      break;
    case VK_ESCAPE:
      key = ImGuiKey_Escape;
      break;
    case VK_DELETE:
      key = ImGuiKey_Delete;
      break;
    case VK_HOME:
      key = ImGuiKey_Home;
      break;
    case VK_END:
      key = ImGuiKey_End;
      break;
    case VK_LEFT:
      key = ImGuiKey_LeftArrow;
      break;
    case VK_RIGHT:
      key = ImGuiKey_RightArrow;
      break;
    case VK_UP:
      key = ImGuiKey_UpArrow;
      break;
    case VK_DOWN:
      key = ImGuiKey_DownArrow;
      break;
    case VK_PRIOR:
      key = ImGuiKey_PageUp;
      break;
    case VK_NEXT:
      key = ImGuiKey_PageDown;
      break;
    default:
      break;
    }
    if (key != ImGuiKey_None)
      io.AddKeyEvent(key, down);

    // the console owns the keyboard while it is open, or typing would also
    // press game buttons
    return true;
  }
  return false;
#else
  (void)message;
  (void)wParam;
  return false;
#endif
}

void CLuaConsole::Process(void) {
#ifdef _WIN32
  // ~ is not one of the keys the pad maps, so ask Windows directly
  static bool wasDown;
  bool down = (GetAsyncKeyState(VK_OEM_3) & 0x8000) != 0;
  if (down && !wasDown)
    Toggle();
  wasDown = down;
#endif
}

void CLuaConsole::Render(void) {
  if (!s_open)
    return;

  DrainLog();

  ImGui::SetNextWindowPos(ImVec2((float)s_x, (float)s_y),
                          ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2((float)s_width, (float)s_height),
                           ImGuiCond_FirstUseEver);
  // the debug window often sits under it, so no text may show through
  ImGui::SetNextWindowBgAlpha(1.0f);

  bool open = true;
  if (!ImGui::Begin("Lua Console", &open, ImGuiWindowFlags_NoSavedSettings)) {
    ImGui::End();
    if (!open)
      s_open = false;
    return;
  }
  ImVec2 pos = ImGui::GetWindowPos();
  ImVec2 size = ImGui::GetWindowSize();
  s_x = (int32)pos.x;
  s_y = (int32)pos.y;
  s_width = (int32)size.x;
  s_height = (int32)size.y;

  // the list under the line is part of the window, so the log makes room for
  // it; it is the list from the last frame, which is one frame behind at most
  float rows = s_completeCount > 1 ? (float)s_completeCount : 0.0f;
  float footer =
      ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
  if (rows > 0.0f)
    footer += ImGui::GetTextLineHeightWithSpacing() * rows + 8.0f;
  ImGui::BeginChild("lines", ImVec2(0.0f, -footer), false,
                    ImGuiWindowFlags_HorizontalScrollbar);

  // Follow new output. The count is what says there is something new: by the
  // time this runs the content has already grown, so the scroll position can
  // no longer tell whether the view was at the bottom. The scroll is set on
  // the last line instead of through SetScrollY, which would still be one
  // line behind because the child's content size is only final at EndChild.
  static size_t drawnLines = 0;
  bool follow = s_scrollToBottom || drawnLines != s_lines.size();
  drawnLines = s_lines.size();

  for (size_t i = 0; i < s_lines.size(); i++) {
    if (s_lines[i].error)
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.40f, 1.0f));
    else if (s_lines[i].text.size() > 0 && s_lines[i].text[0] == '>')
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.75f, 1.0f, 1.0f));
    else if (s_lines[i].text.size() > 0 && s_lines[i].text[0] == '<')
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.65f, 0.95f, 0.65f, 1.0f));
    else
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.85f, 0.85f, 1.0f));

    ImGui::TextUnformatted(s_lines[i].text.c_str());
    ImGui::PopStyleColor();

    if (follow && i + 1 == s_lines.size())
      ImGui::SetScrollHereY(1.0f);
  }
  s_scrollToBottom = false;
  ImGui::EndChild();

  // The candidates, above the line: clicking one is the same as tabbing to it.
  if (rows > 0.0f) {
    // it reads as a list that belongs to the line, not as more log
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.16f, 0.18f, 0.24f, 1.0f));
    ImGui::BeginChild(
        "complete",
        ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() * rows + 6.0f), true,
        ImGuiWindowFlags_NoScrollbar);
    for (int32 i = 0; i < s_completeCount; i++) {
      if (ImGui::Selectable(s_completeNames[i], i == s_completeAt)) {
        ApplyCandidate(i);
        s_focusInput = true;
      }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
  }

  // Up and down walk the history while the line is focused, tab completes.
  bool run = false;
  if (s_focusInput) {
    ImGui::SetKeyboardFocusHere();
    s_focusInput = false;
  }
  ImGui::SetNextItemWidth(-52.0f);
  // the hint is what makes the line visible: it is the same colour as the
  // window otherwise
  if (ImGui::InputTextWithHint("##input", "command, try `help` - or `lua 1+2`",
                               s_input, sizeof(s_input),
                               ImGuiInputTextFlags_EnterReturnsTrue |
                                   ImGuiInputTextFlags_CallbackAlways,
                               InputCallback, nil))
    run = true;

  // the list follows the line as it is typed
  if (strcmp(s_input, s_completeFor) != 0)
    RefreshCompletion();

  if (ImGui::IsItemFocused()) {
    if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
      CompleteInput();
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, false) && !s_history.empty()) {
      if (s_historyAt < 0)
        s_historyAt = (int32)s_history.size() - 1;
      else if (s_historyAt > 0)
        s_historyAt--;
      ClearCompletion();
      SetInput(s_history[s_historyAt].c_str());
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, false)) {
      if (s_historyAt >= 0 && s_historyAt < (int32)s_history.size() - 1) {
        s_historyAt++;
        SetInput(s_history[s_historyAt].c_str());
      } else {
        s_historyAt = -1;
        SetInput("");
      }
      ClearCompletion();
    }
  }

  ImGui::SameLine();
  if (ImGui::Button("Run"))
    run = true;

  if (run && s_input[0] != '\0')
    RunInput();

  ImGui::End();
  if (!open)
    s_open = false;
}
