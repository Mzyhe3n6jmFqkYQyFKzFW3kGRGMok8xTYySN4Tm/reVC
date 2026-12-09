#ifndef __GTA_LUACONSOLE_H__
#define __GTA_LUACONSOLE_H__

// An in-game Lua console: the script log, the errors, and a line to type into.
//
// It is ImGui (the readable font matters more than matching the game font) and
// it only holds text the script system already produced, so a script problem
// can be looked at without leaving the game or reading the log file.
class CLuaConsole {
public:
  static void AddLine(const char *line);
  static void Clear(void);
  static void AddError(const char *where, const char *message);

  // The error toast: the summary of a Lua error in the corner of the screen for
  // a few seconds, and the whole message - the traceback with it - while the
  // pointer is over it, which also stops the countdown. `repeats` is what the
  // xN counter shows when the same error keeps coming back.
  //
  // It is a display: the window takes no input, never captures the mouse and
  // never takes the focus, so the game stays controllable while it is up.
  static void ToastError(const char *message, int32 repeats);
  static bool HasToast(void);
  static void RenderToast(void);

  static bool IsOpen(void);
  static void SetOpen(bool open);
  static void Toggle(void);

  static void Process(void);
  static void Render(void);

  // A window message, forwarded by the platform layer. The console owns the
  // keyboard while it is open: the game never reads characters, and ImGui
  // needs them. True when the message belongs to the console.
  static bool HandleInput(unsigned int message, unsigned long long wParam);

  static void LoadSettings(void);
  static void SaveSettings(void);
};

#endif
