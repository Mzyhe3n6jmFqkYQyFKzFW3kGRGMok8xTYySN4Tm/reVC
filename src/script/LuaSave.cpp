#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A save is one file in one folder. Windows makes the folder with the Win32
// call, every other platform with mkdir; the timestamp in the header comes from
// crossplatform.h, which maps GetLocalTime to localtime outside Windows.
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#include "FileMgr.h"
#include "LuaSave.h"
#include "LuaVM.h"
#include "ScriptManager.h"
#include "crossplatform.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Save: the bytes of a save, as Lua sees them.
//
// The format is core/serialize.lua's business: the engine only carries one
// string to a file and back, behind a small fixed header the menu can read
// without a Lua parse.
//
//   Save.write(slot, data, mission)  -- replace the file for a slot
//   Save.read(slot)                  -- the bytes, or nil when there is no save
//   Save.exists(slot)
//   Save.remove(slot)
//   Save.storyName()                 -- the story the saves belong to
//   Save.slots()                     -- { {slot=, mission=, date=, money=}, ...
//   }
//
// A save belongs to a story, and its name says so: saves/main-slot1.vsav for
// the "main" story in the game's scripts/manifest.toml, freeroam-slot1.vsav for
// "freeroam". Two stories have two lists and cannot overwrite each other, and
// an old GTAVCsf*.b is never read or written.
//
// Slot 0 is the mission-replay quicksave: it is written and read like any other
// slot but has a name of its own, saves/main-quicksave.vsav, and Save.slots()
// never lists it.

#define SAVE_DIR "saves"
#define SAVE_EXT "vsav"

#define SAVE_MAGIC "VSAV"
#define SAVE_VERSION 1
#define STORY_LENGTH 24
#define MISSION_LENGTH 48

// A save's first bytes: enough for the menu to list it, and skipped on read.
struct SaveFileHeader {
  char magic[4];
  uint32 version;
  uint32 payloadSize;
  int32 slot;
  char story[STORY_LENGTH];
  char mission[MISSION_LENGTH];
  uint16 year, month, day, hour, minute;
  int32 money;
};

// The story the running game is, which is what its saves belong to. A mod's
// story is named "mod/name", and a save name is a file name, so the separator
// becomes a dash: mymod/main is mymod-main-slot1.vsav.
static void StoryName(char *out, int32 size) {
  const char *story = CScriptManager::SelectedStory();
  if (story == nil || story[0] == '\0')
    story = "main";

  int32 used = 0;
  for (const char *p = story; *p != '\0' && used < size - 1; p++) {
    char c = *p;
    bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-';
    out[used++] = safe ? c : '-';
  }
  out[used] = '\0';
}

// A story name is a file name: letters, digits, and nothing that could leave
// the saves folder.
static bool StoryIsSafe(const char *story) {
  if (story == nil || story[0] == '\0')
    return false;
  for (const char *p = story; *p; p++)
    if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
          (*p >= '0' && *p <= '9') || *p == '_' || *p == '-'))
      return false;
  return true;
}

// The game's root followed by one separator and `tail`. CFileMgr keeps the root
// with a trailing backslash and the game writes every other path that way too,
// which is what Windows wants; fopen and mkdir read a backslash as a literal
// character elsewhere, so the separator is the one the platform takes, and the
// root's own separator is dropped instead of being doubled.
#ifdef _WIN32
#define SAVE_SEP "\\"
#else
#define SAVE_SEP "/"
#endif

static bool RootPath(char *out, int32 size, const char *tail) {
  char root[FILEMGR_PATH_SIZE];
  snprintf(root, sizeof(root), "%s", CFileMgr::GetRootDirName());
  size_t length = strlen(root);
  while (length > 0 && (root[length - 1] == '\\' || root[length - 1] == '/'))
    root[--length] = '\0';
  int written = snprintf(out, size, "%s" SAVE_SEP "%s", root, tail);
  return written > 0 && written < size;
}

static bool SavePath(char *out, int32 size, const char *story, int32 slot) {
  if (slot < LUA_QUICKSAVE_SLOT || slot > 100)
    return false;
  if (!StoryIsSafe(story))
    return false;

  char tail[FILEMGR_PATH_SIZE];
  if (slot == LUA_QUICKSAVE_SLOT)
    snprintf(tail, sizeof(tail), SAVE_DIR SAVE_SEP "%s-quicksave.%s", story,
             SAVE_EXT);
  else
    snprintf(tail, sizeof(tail), SAVE_DIR SAVE_SEP "%s-slot%d.%s", story,
             slot, SAVE_EXT);
  return RootPath(out, size, tail);
}

static bool ReadHeader(const char *path, SaveFileHeader *header) {
  FILE *f = fopen(path, "rb");
  if (f == nil)
    return false;
  size_t got = fread(header, 1, sizeof(*header), f);
  fclose(f);
  if (got != sizeof(*header) || memcmp(header->magic, SAVE_MAGIC, 4) != 0 ||
      header->version != SAVE_VERSION)
    return false;
  header->story[STORY_LENGTH - 1] = '\0';
  header->mission[MISSION_LENGTH - 1] = '\0';
  return true;
}

static const char *MissionText(lua_State *L, int32 index) {
  if (lua_isstring(L, index))
    return lua_tostring(L, index);
  return "";
}

static void MakeDirectory(void) {
  char dir[FILEMGR_PATH_SIZE];
  if (!RootPath(dir, sizeof(dir), SAVE_DIR))
    return;
#ifdef _WIN32
  CreateDirectoryA(dir, nil);
#else
  mkdir(dir, 0755); // EEXIST once the folder is there
#endif
}

static int l_save_write(lua_State *L) {
  int32 slot = (int32)luaL_checkinteger(L, 1);
  size_t length = 0;
  const char *data = luaL_checklstring(L, 2, &length);

  char story[STORY_LENGTH];
  StoryName(story, sizeof(story));

  char path[FILEMGR_PATH_SIZE];
  if (!SavePath(path, sizeof(path), story, slot))
    return luaL_error(L, "Save.write: %d is not a slot (0..100)", slot);

  SaveFileHeader header;
  memset(&header, 0, sizeof(header));
  memcpy(header.magic, SAVE_MAGIC, 4);
  header.version = SAVE_VERSION;
  header.payloadSize = (uint32)length;
  header.slot = slot;
  snprintf(header.story, sizeof(header.story), "%s", story);
  snprintf(header.mission, sizeof(header.mission), "%s", MissionText(L, 3));
  header.money = lua_isnumber(L, 4) ? (int32)lua_tointeger(L, 4) : 0;
  SYSTEMTIME now;
  GetLocalTime(&now);
  header.year = now.wYear;
  header.month = now.wMonth;
  header.day = now.wDay;
  header.hour = now.wHour;
  header.minute = now.wMinute;

  MakeDirectory();

  FILE *f = fopen(path, "wb");
  if (f == nil)
    return luaL_error(L, "Save.write: cannot open %s", path);
  size_t wroteHeader = fwrite(&header, 1, sizeof(header), f);
  size_t written = fwrite(data, 1, length, f);
  fclose(f);
  if (wroteHeader != sizeof(header) || written != length)
    return luaL_error(L, "Save.write: wrote %d of %d bytes", (int32)written,
                      (int32)length);

  lua_pushboolean(L, true);
  return 1;
}

static int l_save_read(lua_State *L) {
  int32 slot = (int32)luaL_checkinteger(L, 1);
  char story[STORY_LENGTH];
  StoryName(story, sizeof(story));

  char path[FILEMGR_PATH_SIZE];
  if (!SavePath(path, sizeof(path), story, slot)) {
    lua_pushnil(L);
    return 1;
  }

  SaveFileHeader header;
  if (!ReadHeader(path, &header)) {
    lua_pushnil(L);
    return 1;
  }

  FILE *f = fopen(path, "rb");
  if (f == nil) {
    lua_pushnil(L);
    return 1;
  }
  fseek(f, (long)sizeof(header), SEEK_SET);
  long length = (long)header.payloadSize;
  char *buffer = (char *)malloc(length > 0 ? length : 1);
  if (buffer == nil) {
    fclose(f);
    return luaL_error(L, "Save.read: out of memory for %d bytes",
                      (int32)length);
  }
  size_t got = fread(buffer, 1, length, f);
  fclose(f);
  lua_pushlstring(L, buffer, got);
  free(buffer);
  return 1;
}

static int l_save_exists(lua_State *L) {
  int32 slot = (int32)luaL_checkinteger(L, 1);
  char story[STORY_LENGTH];
  StoryName(story, sizeof(story));

  char path[FILEMGR_PATH_SIZE];
  SaveFileHeader header;
  lua_pushboolean(L, SavePath(path, sizeof(path), story, slot) &&
                         ReadHeader(path, &header));
  return 1;
}

static int l_save_remove(lua_State *L) {
  int32 slot = (int32)luaL_checkinteger(L, 1);
  char story[STORY_LENGTH];
  StoryName(story, sizeof(story));

  char path[FILEMGR_PATH_SIZE];
  if (!SavePath(path, sizeof(path), story, slot)) {
    lua_pushboolean(L, false);
    return 1;
  }
  lua_pushboolean(L, remove(path) == 0);
  return 1;
}

static int l_save_storyname(lua_State *L) {
  char story[STORY_LENGTH];
  StoryName(story, sizeof(story));
  lua_pushstring(L, story);
  return 1;
}

static int l_save_slots(lua_State *L) {
  char story[STORY_LENGTH];
  StoryName(story, sizeof(story));

  lua_newtable(L);
  int32 count = 0;
  for (int32 slot = 1; slot <= 100; slot++) {
    char path[FILEMGR_PATH_SIZE];
    SaveFileHeader header;
    if (!SavePath(path, sizeof(path), story, slot) ||
        !ReadHeader(path, &header))
      continue;
    lua_newtable(L);
    lua_pushinteger(L, slot);
    lua_setfield(L, -2, "slot");
    lua_pushstring(L, header.mission);
    lua_setfield(L, -2, "mission");
    lua_pushinteger(L, header.money);
    lua_setfield(L, -2, "money");
    char date[32];
    snprintf(date, sizeof(date), "%04d-%02d-%02d %02d:%02d", header.year,
             header.month, header.day, header.hour, header.minute);
    lua_pushstring(L, date);
    lua_setfield(L, -2, "date");
    count++;
    lua_rawseti(L, -2, count);
  }
  return 1;
}

// ---------------------------------------------------------------- the engine

bool LuaSaveCall(const char *method, int32 slot) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return false;
  lua_pushinteger(L, slot);
  if (!CLuaVM::CallMethod(L, "save", method, 1, 1))
    return false;
  bool ok = lua_toboolean(L, -1) != 0;
  lua_pop(L, 1);
  return ok;
}

bool LuaSaveHeader(const char *story, int32 slot, LuaSaveInfo *info) {
  char path[FILEMGR_PATH_SIZE];
  SaveFileHeader header;
  if (info == nil || !SavePath(path, sizeof(path), story, slot) ||
      !ReadHeader(path, &header))
    return false;
  memset(info, 0, sizeof(*info));
  snprintf(info->mission, sizeof(info->mission), "%s", header.mission);
  info->money = header.money;
  info->year = header.year;
  info->month = header.month;
  info->day = header.day;
  info->hour = header.hour;
  info->minute = header.minute;
  return true;
}

void OpenSaveAPI(lua_State *L) {
  static const luaL_Reg functions[] = {{"write", l_save_write},
                                       {"read", l_save_read},
                                       {"exists", l_save_exists},
                                       {"remove", l_save_remove},
                                       {"storyName", l_save_storyname},
                                       {"slots", l_save_slots},
                                       {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "save");
}
