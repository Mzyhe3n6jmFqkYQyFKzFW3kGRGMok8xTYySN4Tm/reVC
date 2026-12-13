#ifndef __GTA_CROSSPLATFORM_H__
#define __GTA_CROSSPLATFORM_H__

#include <limits.h>
#include <time.h>

#ifdef LIBRW_SDL2
#include <SDL.h>
#endif

// This is the common include for platform/renderer specific skeletons(glfw.cpp,
// win.cpp etc.) and using cross platform things (like Windows directories
// wrapper, platform specific global arrays etc.) Functions that's different on
// glfw and win but have same signature, should be located on platform.h.

enum eWinVersion {
  OS_WIN95 = 0,
  OS_WIN98,
  OS_WINNT,
  OS_WIN2000,
  OS_WINXP,
};

#if !defined(_MSC_VER) && !defined(__CWCC__)
char *_strdate(char *buf);
#endif

#ifdef _WIN32

// As long as WITHWINDOWS isn't defined / <Windows.h> isn't included, we only
// need type definitions so let's include <IntSafe.h>. NOTE: It's perfectly fine
// to include <Windows.h> here, but it can increase build size and time in
// *some* conditions, and maybe substantially in future if we'll use
// crossplatform.h more.
#ifndef _INC_WINDOWS
#ifndef __MWERKS__
#include <IntSafe.h>
#else
#include <Windows.h>
#endif
#endif
#if defined RW_D3D9 || defined RW_D3D12 || defined RW_VULKAN || defined RWLIBS
#include "win.h"
#endif
extern DWORD _dwOperatingSystemVersion;
#define fcaseopen fopen
#define caserename rename
#else
char *strupr(char *str);
char *strlwr(char *str);

enum {
  LANG_OTHER,
  LANG_GERMAN,
  LANG_FRENCH,
  LANG_ENGLISH,
  LANG_ITALIAN,
  LANG_SPANISH,
};

enum { SUBLANG_OTHER, SUBLANG_ENGLISH_AUS };

extern long _dwOperatingSystemVersion;
char *casepath(char const *path, bool checkPathFirst = true);
FILE *_fcaseopen(char const *filename, char const *mode);
#define fcaseopen _fcaseopen
int _caserename(const char *old_filename, const char *new_filename);
#define caserename _caserename
#endif

// The glfw host: every file that asks the window or the pads a question needs
// GLFW's declarations, which the gl3 target gets from librw's own GL3 header.
// The Vulkan target's librw header carries no window system at all - the
// window is the host's - so on POSIX the declarations come from here.
#if defined GLFW_HOST && !defined _WIN32
#include <GLFW/glfw3.h>
#endif

// The gl3 target and the Vulkan one on POSIX share this host: GLFW owns the
// window in both, and the input this struct carries - cursor mode, the pad
// ids, the wheel - is the host's, not the renderer's.
#if defined GLFW_HOST
typedef struct {
#if defined(LIBRW_SDL2)
  SDL_Window *window;
#else
  GLFWwindow *window;
#endif
  RwBool fullScreen;
  RwV2d lastMousePos;
  double mouseWheel; // glfw doesn't cache it
  bool cursorIsInWindow;
  RwInt8 joy1id;
  RwInt8 joy2id;
} psGlobalType;

#define PSGLOBAL(var) (((psGlobalType *)(RsGlobal.ps))->var)

void CapturePad(RwInt32 padID);
void joysChangeCB(int jid, int event);
#endif

#ifdef DETECT_JOYSTICK_MENU
extern char gSelectedJoystickName[128];
#endif

enum eGameState {
  GS_START_UP = 0,
  GS_INIT_LOGO_MPEG,
  GS_LOGO_MPEG,
  GS_INIT_INTRO_MPEG,
  GS_INTRO_MPEG,
  GS_INIT_ONCE,
  GS_INIT_FRONTEND,
  GS_FRONTEND,
  GS_INIT_PLAYING_GAME,
  GS_PLAYING_GAME,
};
extern RwUInt32 gGameState;

RwBool IsForegroundApp();

#ifdef __APPLE__
const char *GetMacOSUserFilesFolder();
#endif

#ifndef MAX_PATH
#if !defined _WIN32 || defined __MINGW32__
#define MAX_PATH PATH_MAX
#else
#define MAX_PATH 260
#endif
#endif

// ---------------------------------------------------------------------------
// Files and directories
//
// Windows answers these with FindFirstFileA/FindNextFileA and
// GetFileAttributesExA; POSIX has opendir/readdir and stat, and no wildcard
// matching of its own. The callers (the mod loader, the streamer and the water
// levels) ask for the same facts on every platform through the helpers below,
// so the difference exists once instead of once per caller. Paths keep the
// backslashes the game's own data files use; the conversion to the platform's
// separator happens in the implementation, at the syscall.
// ---------------------------------------------------------------------------

struct CPFileInfo {
  char name[256];          // file name, no directory; truncated if longer
  unsigned long long size; // bytes, 0 for a directory
  time_t modified;         // last write time
  // Last write as an opaque tick: 100ns units of the Windows file time,
  // nanoseconds from st_mtim on POSIX. Comparing two stamps taken from the
  // same path is the only defined use.
  unsigned long long stamp;
  bool directory;
};

// What GetFileAttributesExA used to answer, and whether it answered at all: a
// path that is not there is false, not an error, like the call it replaces.
bool CPGetFileInfo(const char *path, CPFileInfo *info);
bool CPFileExists(const char *path);
// CreateDirectoryA, with the access a game ever needs on a folder it made.
bool CPMakeDirectory(const char *path);
// The same path with the separator this system's C library wants. The game's
// own paths keep the backslashes its data files use, so every hand-over to
// fopen, a std::ifstream or toml++ goes through this first. On Windows it
// changes nothing, because every call there takes both separators.
void CPHostPath(const char *path, char *out, size_t outSize);

// One directory listing, one entry at a time:
//
//     for (CPDirectoryIterator it(dir, "*.txt"); it.Next();)
//       const CPFileInfo &entry = it.Entry();
//
// `pattern` is a file name wildcard as FindFirstFileA takes one: "*" for
// everything, "*.txt" for an extension, and "*.*" also for everything. "." and
// ".." are never returned, on any platform.
class CPDirectoryIterator {
public:
  CPDirectoryIterator(const char *directory, const char *pattern = "*");
  ~CPDirectoryIterator(void);
  bool Next(void);
  const CPFileInfo &Entry(void) const { return m_entry; }

private:
  CPDirectoryIterator(const CPDirectoryIterator &);            // not copyable
  CPDirectoryIterator &operator=(const CPDirectoryIterator &);

  void *m_state; // a find handle or a DIR*, owned by the implementation
  CPFileInfo m_entry;
};

// Case-insensitive string compare: _stricmp on Windows, strcasecmp elsewhere.
// Only the sign against 0 is used, and only "equal" matters to the callers.
int cpstricmp(const char *str1, const char *str2);

// True when `path` ends in `extension`, compared without case: a name decides
// which file this is, and a Windows-installed game (or a mod) carries
// "TEXTURE.DFF" where the engine asks for a ".dff".
bool PathHasExtension(const char *path, const char *extension);

// `path` with the case of every component corrected, written into `out`, for
// the readers that take a path rather than a FILE*: std::ifstream, toml++,
// stbi_load. Answers `path` itself when nothing has to change, which is every
// call on Windows.
//
// Reads only. A write has to create exactly the (lowercase) name it was given;
// handing it a corrected path would silently land on a file that differs only
// by case.
const char *CPReadPath(const char *path, char *out, size_t outSize);

// The process' command line as one string, or nil where the platform keeps it
// out of reach. Windows answers with GetCommandLineA, the POSIX platforms with
// their arguments joined and quoted, so that the same parser can read it on all
// of them.
const char *CPCommandLine(void);

// Codes compatible with Windows and Linux
#ifndef _WIN32
#define DeleteFile unlink

// Needed for save games
struct SYSTEMTIME {
  RwUInt16 wYear;
  RwUInt16 wMonth;
  RwUInt16 wDayOfWeek;
  RwUInt16 wDay;
  RwUInt16 wHour;
  RwUInt16 wMinute;
  RwUInt16 wSecond;
  RwUInt16 wMilliseconds;
};

void GetLocalTime_CP(SYSTEMTIME *out);
#define GetLocalTime GetLocalTime_CP
#define OutputDebugString(s) re3_debug("[DBG-2]: %s\n", s)
#endif

// Compatible with Linux/POSIX and MinGW on Windows
#ifndef _WIN32
#include <dirent.h>
#include <iostream>
#include <langinfo.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

typedef void *HANDLE;
#define INVALID_HANDLE_VALUE NULL
#define FindClose(h)                                                           \
  do {                                                                         \
    if (h != nil)                                                              \
      closedir((DIR *)h);                                                      \
  } while (0)

#define LOCALE_USER_DEFAULT 0
#define DATE_SHORTDATE 0

struct WIN32_FIND_DATA {
  char extension[32];    // for searching
  char folder[MAX_PATH]; // for searching
  char cFileName[256];   // because tSkinInfo has it 256
  time_t ftLastWriteTime;
};

HANDLE FindFirstFile(const char *, WIN32_FIND_DATA *);
bool FindNextFile(HANDLE, WIN32_FIND_DATA *);
void FileTimeToSystemTime(time_t *, SYSTEMTIME *);
void GetDateFormat(int, int, SYSTEMTIME *, int, char *, int);
#endif

#ifdef __SWITCH__

#ifndef LIBRW_SDL2
// tweak glfw values for switch to match expected pc bindings
#ifdef GLFW_GAMEPAD_BUTTON_A
#undef GLFW_GAMEPAD_BUTTON_A
#endif
#define GLFW_GAMEPAD_BUTTON_A 1

#ifdef GLFW_GAMEPAD_BUTTON_B
#undef GLFW_GAMEPAD_BUTTON_B
#endif
#define GLFW_GAMEPAD_BUTTON_B 0

#ifdef GLFW_GAMEPAD_BUTTON_X
#undef GLFW_GAMEPAD_BUTTON_X
#endif
#define GLFW_GAMEPAD_BUTTON_X 3

#ifdef GLFW_GAMEPAD_BUTTON_Y
#undef GLFW_GAMEPAD_BUTTON_Y
#endif
#define GLFW_GAMEPAD_BUTTON_Y 2
#endif

#endif

#endif // __GTA_CROSSPLATFORM_H__
