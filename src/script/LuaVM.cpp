#include "common.h"

#include "FileMgr.h"
#include "LuaHooks.h"
#include "LuaVM.h"
#include "ModLoader.h"
#include "luaconsole.h"

#include <csetjmp>
#include <map>
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// How much a script may allocate and how many instructions it may run before it
// has to give the game a frame back. Both are ceilings, not targets. The budget
// is generous because the scripts spin on the game's random number generator
// while they wait (a "random pause" is a loop round a 1-in-65536 event), and a
// conversion of that loop to Lua needs a few million instructions. A real
// endless loop is still stopped, just after a moment instead of at once.
#define LUA_MEMORY_LIMIT (24u * 1024 * 1024)
#define LUA_INSTRUCTION_BUDGET (32000000)

lua_State *CLuaVM::ms_state;
// Room for an error with its traceback: the whole text is what the console and
// the log show, not the first line of it.
static char s_lastError[2048];

// ---------------------------------------------------------------- errors
//
// A Lua error must never be the end of the game. Every way in - a chunk, a
// require, the per-frame step, a hook, the console - goes through a pcall with
// a message handler that appends the stack (LuaMessageHandler, below), and the
// one entry Lua cannot be talked out of (an error nothing caught) is a panic:
// LuaPanic records it and jumps back to the frame instead of aborting.
//
// The same error every frame is one line, not sixty: s_errorMessage is the last
// one reported and s_errorCount how many times it happened in a row.

static char s_errorMessage[2048];
static int32 s_errorCount;

// The frame a panic comes back to. Only the outermost guard arms it: a nested
// entry has Lua calls above it, and a jump would skip them.
static std::jmp_buf s_panicJump;
static bool s_panicArmed;
static bool s_broken;

// What the last run of the same error produced, so the log says how often it
// happened once something else follows it.
static void CloseRepeat(void) {
  if (s_errorCount > 1)
    debug("lua error (x%d): %s\n", s_errorCount, s_errorMessage);
  s_errorMessage[0] = '\0';
  s_errorCount = 0;
}

void CLuaVM::ReportError(const char *where, const char *message) {
  snprintf(s_lastError, sizeof(s_lastError), "%s",
           message ? message : "unknown error");

  if (s_errorCount > 0 && strcmp(s_errorMessage, s_lastError) == 0) {
    // the same one again: the toast's counter is the only thing that changes
    s_errorCount++;
    CLuaConsole::ToastError(s_lastError, s_errorCount);
    return;
  }

  CloseRepeat();
  snprintf(s_errorMessage, sizeof(s_errorMessage), "%s", s_lastError);
  s_errorCount = 1;
  CLuaConsole::AddError(where, s_lastError);
  CLuaConsole::ToastError(s_lastError, 1);
}

bool CLuaVM::Broken(void) { return s_broken; }

// The message handler of every pcall here: the error as it was raised, with the
// Lua stack behind it, so the log and the console say where and not only what.
static int LuaMessageHandler(lua_State *L) {
  const char *message = lua_tostring(L, 1);
  if (message == nil) {
    if (luaL_callmeta(L, 1, "__tostring") && lua_type(L, -1) == LUA_TSTRING)
      message = lua_tostring(L, -1);
    else
      message = lua_pushfstring(L, "(error object is a %s value)",
                                luaL_typename(L, 1));
  }
  luaL_traceback(L, L, message, 1);
  return 1;
}

int CLuaVM::ProtectedCall(lua_State *L, int nargs, int nresults) {
  if (L == nil)
    return LUA_ERRRUN;
  int base = lua_gettop(L) - nargs; // the function
  if (base < 1)
    return LUA_ERRRUN; // nothing to call; the caller's stack is left alone
  lua_pushcfunction(L, LuaMessageHandler);
  lua_insert(L, base);
  int status = lua_pcall(L, nargs, nresults, base);
  lua_remove(L, base); // the handler, below the results
  return status;
}

// Lua's panic: an error raised where nothing catches it. Its own answer is to
// abort the process, which would let one bad script take the game down; here the
// message is recorded and the frame is abandoned instead, and the engine carries
// on with a rebuilt script system (CScriptThreads::Process sees Broken()).
//
// Coming out of Lua this way leaves its stack and its call info where the raise
// happened, so the state is thrown away rather than used again. The jump itself
// is safe: the game is single threaded, and every C++ frame between the setjmp
// and here is a Lua C function or an engine entry that holds nothing to unwind
// (no lock, no object whose destructor matters), while the scripts' own live
// state is in the Lua registry that is about to be rebuilt.
static int LuaPanic(lua_State *L) {
  const char *message = lua_tostring(L, -1);
  CLuaVM::ReportError("panic", message ? message : "unknown error");

  if (s_panicArmed) {
    s_panicArmed = false;
    s_broken = true;
    std::longjmp(s_panicJump, 1);
  }

  // Nothing armed, so there is no frame to return to. Everything that enters
  // Lua arms a guard first, which is why this is not reached.
  return 0;
}

bool CLuaVM::Guard(bool (*body)(void *), void *data) {
  if (body == nil)
    return true;
  if (s_panicArmed)
    return body(data); // nested: the frame's guard is the net

  s_panicArmed = true;
  if (setjmp(s_panicJump) != 0) {
    s_panicArmed = false;
    return false; // from LuaPanic: the error is already reported
  }
  bool ok = body(data);
  s_panicArmed = false;
  return ok;
}

struct LuaArena {
  size_t used;
  size_t limit;
};

static void *LuaAlloc(void *ud, void *ptr, size_t oldSize, size_t newSize) {
  LuaArena *arena = (LuaArena *)ud;

  if (newSize == 0) {
    if (ptr != nil)
      arena->used -= oldSize;
    free(ptr);
    return nil;
  }

  size_t grown = newSize - (ptr ? oldSize : 0);
  if (ptr == nil)
    grown = newSize;
  else if (newSize <= oldSize)
    grown = 0;

  if (arena->used + grown > arena->limit)
    return nil; // Lua turns this into a normal "not enough memory" error

  void *p = realloc(ptr, newSize);
  if (p != nil)
    arena->used += grown;
  return p;
}

static LuaArena s_arena;

// A script that loops without yielding would freeze the game, so it is stopped
// with an ordinary Lua error instead.
static void InstructionHook(lua_State *L, lua_Debug *ar) {
  (void)ar;
  luaL_error(L, "script ran too long without yielding");
}

// Only the scripts folder, and never through a parent directory.
bool CLuaVM::ResolvePath(const char *name, char *out, int size) {
  if (name == nil || name[0] == '\0')
    return false;
  if (name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':'))
    return false;
  for (const char *p = name; *p; p++) {
    if (*p == '../' || (*p == '.' && p[1] == '.'))
      return false;
  }
  snprintf(out, size, "scripts/%s", name);
  return true;
}

static int LuaLog(lua_State *L) {
  // print keeps its usual shape: every argument, separated by a tab
  char text[512];
  size_t used = 0;
  text[0] = '\0';
  int n = lua_gettop(L);
  for (int i = 1; i <= n; i++) {
    size_t len;
    const char *part = luaL_tolstring(L, i, &len);
    if (used + 2 >= sizeof(text)) {
      lua_pop(L, 1);
      break;
    }
    size_t room = sizeof(text) - used - 2;
    if (len > room)
      len = room;
    if (i > 1 && used + 1 < sizeof(text))
      text[used++] = '\t';
    memcpy(text + used, part, len);
    used += len;
    text[used] = '\0';
    lua_pop(L, 1);
  }
  debug("lua: %s\n", text);
  CLuaConsole::AddLine(text);
  return 0;
}

// require is rooted at scripts/: a module name is a path under it, with dots or
// slashes, so the whole folder is the module space and scripts can be laid out
// however the author likes. (ModulePath, below, turns the name into the file.)

// require keeps what a module returned, the way package.loaded does: two
// scripts requiring the same module have to get the same table, or the shared
// state between them is lost. The key carries the source, so two mods that both
// call a module "helper" get two modules, and a reload drops one source's
// entries without touching another's.
#define REQUIRE_TABLE "gta.require"

// A script source: the game's own scripts ("game"), or one enabled mod by its
// folder name. The name in `ns` is what another source may ask for with
// mod.require, and `dir` is the folder that name publishes: a mod can keep part
// of its scripts to itself by publishing one folder and leaving the rest out.
struct ScriptSource {
  std::string name;
  std::string ns;
  // the folders the name publishes; one entry, empty, is the root
  std::vector<std::string> dirs;
  int env; // registry reference; LUA_NOREF until the first script runs
};

// "core, story" -> { "core", "story" }; an empty value is the root, which is
// what a mod with one flat scripts folder wants.
static std::vector<std::string> ParseDirectories(const char *text) {
  std::vector<std::string> dirs;
  std::string current;
  for (const char *p = text;; p++) {
    if (*p != ',' && *p != ';' && *p != '\0') {
      current += *p;
      continue;
    }
    size_t start = current.find_first_not_of(" \t");
    size_t end = current.find_last_not_of(" \t");
    if (start != std::string::npos) {
      std::string dir = current.substr(start, end - start + 1);
      for (size_t i = 0; i < dir.size(); i++)
        if (dir[i] == '\\')
          dir[i] = '/';
      while (!dir.empty() && dir[0] == '/')
        dir.erase(0, 1);
      while (!dir.empty() && dir.back() == '/')
        dir.pop_back();
      if (dir == ".")
        dir.clear();
      dirs.push_back(dir);
    }
    current.clear();
    if (*p == '\0')
      break;
  }
  if (dirs.empty())
    dirs.push_back("");
  return dirs;
}

// A map, not a vector: NamespaceSource hands out the stored name and the
// entries must not move under it.
static std::map<std::string, ScriptSource> s_sources;

// The shared layer: what the core scripts export with mod.export, and what
// every environment reads through to. Its metatable reaches the engine's own
// table, where the C++ API lives (cmd, game, print, the libraries).
static int s_shared = LUA_NOREF;
// Who exported a name, so a mod reload takes its exports back instead of
// leaving a name that the next run cannot export again.
static std::map<std::string, std::string> s_exportOwners;

static void PushShared(lua_State *L) {
  if (s_shared == LUA_NOREF) {
    lua_newtable(L);        // the shared layer
    lua_newtable(L);        // its metatable
    lua_pushglobaltable(L); // the engine's own table
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    s_shared = luaL_ref(L, LUA_REGISTRYINDEX);
  }
  lua_rawgeti(L, LUA_REGISTRYINDEX, s_shared);
}

// mod.export(name, value): puts something in the shared layer, where the core
// scripts and every mod see it. A name that is already there - print, or
// anything another source exported - is refused with an error rather than
// taken over, so a mod cannot change what print is for the whole game.
static int l_mod_export(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  const char *source = lua_tostring(L, lua_upvalueindex(1));
  if (source == nil)
    source = "game";

  lua_getglobal(L, name);
  bool taken = !lua_isnil(L, -1);
  lua_pop(L, 1);
  if (!taken) {
    PushShared(L);
    lua_getfield(L, -1, name);
    taken = !lua_isnil(L, -1);
    lua_pop(L, 2);
  }
  if (taken)
    return luaL_error(L, "mod.export: `%s` is already taken", name);

  if (lua_isnone(L, 2))
    lua_pushnil(L);
  else
    lua_pushvalue(L, 2);

  PushShared(L);
  lua_pushvalue(L, -2);
  lua_setfield(L, -2, name);
  lua_pop(L, 2);

  s_exportOwners[name] = source;
  return 0;
}

// The mod table an environment sees: the engine's own has require, this one
// adds export bound to the source that is asking.
static void PushModProxy(lua_State *L, const char *source) {
  lua_getglobal(L, "mod");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    lua_newtable(L);
  }

  lua_newtable(L);      // the proxy
  lua_newtable(L);      // its metatable
  lua_pushvalue(L, -3); // the engine table
  lua_setfield(L, -2, "__index");
  lua_setmetatable(L, -2);

  lua_pushstring(L, source);
  lua_pushcclosure(L, l_mod_export, 1);
  lua_setfield(L, -2, "export");

  lua_remove(L, -2); // leave the proxy
}

static ScriptSource *FindSource(const char *name) {
  if (name == nil)
    return nil;
  std::map<std::string, ScriptSource>::iterator it = s_sources.find(name);
  return it == s_sources.end() ? nil : &it->second;
}

static ScriptSource *FindNamespace(const char *name) {
  if (name == nil || name[0] == '\0')
    return nil;
  for (std::map<std::string, ScriptSource>::iterator it = s_sources.begin();
       it != s_sources.end(); ++it)
    if (!it->second.ns.empty() && it->second.ns == name)
      return &it->second;
  return nil;
}

static int LoadScriptEnvironment(lua_State *L, const char *source,
                                 const char *directory, const char *name,
                                 bool ownOnly);
static bool ModulePath(const char *directory, const char *name, char *out,
                       int pathSize);

static int LuaRequire(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  // the game's own require has no upvalue; a sandboxed one carries its source
  const char *source = lua_tostring(L, lua_upvalueindex(1));
  if (source == nil)
    source = "game";
  return LoadScriptEnvironment(L, source, nil, name,
                               strcmp(source, "game") != 0);
}

// mod.require(namespace, name): the way from one source's scripts into another
// source's modules. The name is read inside the folder that source published,
// so what it did not publish stays private.
static int l_mod_require(lua_State *L) {
  const char *ns = luaL_checkstring(L, 1);
  const char *name = luaL_checkstring(L, 2);
  const char *source = CLuaVM::NamespaceSource(ns);
  if (source == nil)
    return luaL_error(L, "mod.require: no namespace named %s", ns);

  // The name is read inside each folder the source published, in the order
  // the manifest lists them; the first one that has the file is the module.
  ScriptSource *target = FindSource(source);
  if (target != nil) {
    for (size_t i = 0; i < target->dirs.size(); i++) {
      char path[300];
      if (!ModulePath(target->dirs[i].c_str(), name, path, sizeof(path)))
        continue;
      int fd = CFileMgr::OpenFile(path, "rb");
      if (fd > 0) {
        CFileMgr::CloseFile(fd);
        return LoadScriptEnvironment(L, source, target->dirs[i].c_str(), name,
                                     false);
      }
    }
  }
  return luaL_error(L, "mod.require: %s has no module %s", ns, name);
}

// A module name as a file under scripts/. `directory` is the folder a source
// published: with it, the name is read inside that folder.
static bool ModulePath(const char *directory, const char *name, char *out,
                       int pathSize) {
  if (name == nil || name[0] == '\0')
    return false;

  char relative[300];
  snprintf(relative, sizeof(relative), "%s", name);
  // core.story and core/story are the same module; a name may come with the
  // extension already on it
  size_t length = strlen(relative);
  if (length > 4 && strcasecmp(relative + length - 4, ".lua") == 0)
    relative[length - 4] = '\0';
  for (char *p = relative; *p; p++)
    if (*p == '.')
      *p = '/';

  char full[400];
  if (directory != nil && directory[0] != '\0')
    snprintf(full, sizeof(full), "%s/%s", directory, relative);
  else
    snprintf(full, sizeof(full), "%s", relative);
  strncat(full, ".lua", sizeof(full) - strlen(full) - 1);

  return CLuaVM::ResolvePath(full, out, pathSize);
}

// The file a resolved module path names.
static bool LoadScriptFile(const char *path, char **source, int *len) {
  int fd = CFileMgr::OpenFile(path, "rb");
  if (fd <= 0)
    return false;
  *len = CFileMgr::GetFileLength(fd);
  *source = (char *)malloc(*len + 1);
  if (*source == nil || CFileMgr::Read(fd, *source, *len) != (size_t)*len) {
    free(*source);
    CFileMgr::CloseFile(fd);
    return false;
  }
  (*source)[*len] = '\0';
  CFileMgr::CloseFile(fd);
  return true;
}

static int LoadScriptEnvironment(lua_State *L, const char *source,
                                 const char *directory, const char *name,
                                 bool ownOnly) {
  char path[300];
  char *text = nil;
  int len = 0;

  if (name == nil || strstr(name, "..") != nil)
    return luaL_error(L, "require: bad module name");
  if (!ModulePath(directory, name, path, sizeof(path)))
    return luaL_error(L, "require: no module %s", name);

  // The cache is per file, so a module a source required by its own path and
  // the same module another source asked for through the namespace are one
  // instance, not two with two states.
  char key[400];
  snprintf(key, sizeof(key), "%s|%s", source, path);

  lua_getfield(L, LUA_REGISTRYINDEX, REQUIRE_TABLE);
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, REQUIRE_TABLE);
  }
  lua_getfield(L, -1, key);
  if (!lua_isnil(L, -1))
    return 1; // already loaded
  lua_pop(L, 2);

  if (!LoadScriptFile(path, &text, &len))
    return luaL_error(L, "require: no module %s", name);

  // A mod only reads the files it brought. The game's own scripts are not
  // visible from a mod: a mod that wants core.util asks for it with
  // mod.require("game", "core.util"), which is the same call that reaches
  // another mod. The game itself loads anything under scripts/, which is what
  // lets a mod replace one of its files.
  if (ownOnly) {
    const char *owner = CModLoader::GetFileOwner(path);
    if (owner == nil || strcmp(owner, source) != 0) {
      free(text);
      return luaL_error(L, "require: %s is not a script of %s", name, source);
    }
  }

  if (luaL_loadbuffer(L, text, len, path) != LUA_OK) {
    free(text);
    return lua_error(L);
  }
  free(text);
  CLuaVM::SetEnvironment(L, -1, source);
  if (CLuaVM::ProtectedCall(L, 0, 1) != LUA_OK)
    return lua_error(L);

  // store it: a module that returns nothing is true, as in Lua
  lua_getfield(L, LUA_REGISTRYINDEX, REQUIRE_TABLE);
  if (lua_isnil(L, -1))
    lua_pop(L, 1);
  else {
    if (lua_isnil(L, -2))
      lua_pushboolean(L, 1);
    else
      lua_pushvalue(L, -2);
    lua_setfield(L, -2, key);
    lua_pop(L, 1);
  }
  return 1;
}

// One core module, through the same require the scripts use, so the module is
// in the cache and a later require of it returns this copy instead of running
// the file a second time.
static bool RequireModuleBody(void *data) {
  const char *name = (const char *)data;
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return true;
  lua_getglobal(L, "require");
  if (!lua_isfunction(L, -1)) {
    lua_pop(L, 1);
    return true;
  }
  lua_pushstring(L, name);
  if (CLuaVM::ProtectedCall(L, 1, 1) != LUA_OK) {
    CLuaVM::ReportError("require", lua_tostring(L, -1));
    lua_pop(L, 1);
    return false;
  }
  lua_pop(L, 1);
  return true;
}

static void RequireModule(const char *name) {
  CLuaVM::Guard(RequireModuleBody, (void *)name);
}

// The environment a source's scripts run in: a sandbox that reads through to
// the shared layer, which itself reads through to the engine's own table. The
// core scripts export what the rest may see with mod.export; a mod's own writes
// stay in its sandbox.
static void PushSandbox(lua_State *L, const char *source) {
  lua_newtable(L); // the environment
  lua_newtable(L); // its metatable
  PushShared(L);   // what core scripts exported, then the engine
  lua_setfield(L, -2, "__index");
  lua_setmetatable(L, -2);

  // _G inside a sandbox is the sandbox, so writing through it stays here;
  // reading still falls through.
  lua_pushvalue(L, -1);
  lua_setfield(L, -2, "_G");

  lua_pushstring(L, source);
  lua_pushcclosure(L, LuaRequire, 1);
  lua_setfield(L, -2, "require");

  // game.on and mod.export have to know which source is asking: a reload
  // drops the hooks and the exports that source made
  PushGameProxy(L, source);
  lua_setfield(L, -2, "game");

  PushModProxy(L, source);
  lua_setfield(L, -2, "mod");
}

void CLuaVM::AddSource(const char *source, const char *namespaceName,
                       const char *directory) {
  if (source == nil || source[0] == '\0')
    return;

  // A published name is what mod.require asks for, so it belongs to one
  // source. The first one registered keeps it; a later mod that declares the
  // same namespace is private instead, and the log says why.
  if (namespaceName != nil && namespaceName[0] != '\0') {
    ScriptSource *taken = FindNamespace(namespaceName);
    if (taken != nil && taken->name != source) {
      debug("lua: namespace %s is %s's, %s keeps its own\n", namespaceName,
            taken->name.c_str(), source);
      namespaceName = "";
    }
  }

  ScriptSource *entry = FindSource(source);
  if (entry != nil) {
    // a rescan can publish, unpublish or move what the name reaches
    entry->ns = namespaceName ? namespaceName : "";
    entry->dirs = ParseDirectories(directory ? directory : "");
    return;
  }

  ScriptSource created;
  created.name = source;
  created.ns = namespaceName ? namespaceName : "";
  created.dirs = ParseDirectories(directory ? directory : "");
  created.env = LUA_NOREF;
  s_sources[source] = created;
}

void CLuaVM::ResetSources(void) {
  // the Lua state they pointed into is gone
  s_sources.clear();
  s_exportOwners.clear();
  s_shared = LUA_NOREF;
}

const char *CLuaVM::NamespaceSource(const char *name) {
  ScriptSource *entry = FindNamespace(name);
  return entry ? entry->name.c_str() : nil;
}

bool CLuaVM::PushSourceEnvironment(lua_State *L, const char *source) {
  ScriptSource *entry = FindSource(source);
  if (L == nil || entry == nil)
    return false;

  if (entry->env != LUA_NOREF) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, entry->env);
    return true;
  }

  PushSandbox(L, source);
  entry->env = luaL_ref(L, LUA_REGISTRYINDEX);
  lua_rawgeti(L, LUA_REGISTRYINDEX, entry->env);
  return true;
}

bool CLuaVM::PushGlobal(lua_State *L, const char *name) {
  if (L == nil || name == nil)
    return false;

  lua_getglobal(L, name);
  if (!lua_isnil(L, -1))
    return true;
  lua_pop(L, 1);

  // The core scripts keep their globals in their own environment now, and
  // what they exported is in the shared layer the environment reaches: the
  // engine asks the same place a script would.
  if (!PushSourceEnvironment(L, "game"))
    return false;
  lua_getfield(L, -1, name);
  lua_remove(L, -2);
  return true;
}

bool CLuaVM::SetEnvironment(lua_State *L, int functionIndex,
                            const char *source) {
  if (L == nil)
    return false;

  int top = lua_gettop(L);
  if (functionIndex < 0)
    functionIndex = top + functionIndex + 1;
  if (functionIndex < 1 || functionIndex > top ||
      !lua_isfunction(L, functionIndex))
    return false;

  if (!PushSourceEnvironment(L, source)) {
    // a source that was never registered: no sandbox, and no silent
    // promotion to the game's own table either
    debug("lua: no environment for source %s\n", source ? source : "(nil)");
    return false;
  }
  lua_setupvalue(L, functionIndex, 1); // the chunk's _ENV
  return true;
}

void CLuaVM::DropSource(const char *source) {
  if (ms_state == nil || source == nil)
    return;

  // the modules the source loaded go with it: their chunks closed over the
  // environment that is about to go away
  char prefix[300];
  snprintf(prefix, sizeof(prefix), "%s|", source);
  size_t prefixLength = strlen(prefix);

  lua_getfield(ms_state, LUA_REGISTRYINDEX, REQUIRE_TABLE);
  if (lua_istable(ms_state, -1)) {
    std::vector<std::string> drop;
    lua_pushnil(ms_state);
    while (lua_next(ms_state, -2) != 0) {
      if (lua_type(ms_state, -2) == LUA_TSTRING) {
        const char *key = lua_tostring(ms_state, -2);
        if (strncmp(key, prefix, prefixLength) == 0)
          drop.push_back(key);
      }
      lua_pop(ms_state, 1);
    }
    // the table may not be changed while lua_next walks it
    for (size_t i = 0; i < drop.size(); i++) {
      lua_pushnil(ms_state);
      lua_setfield(ms_state, -2, drop[i].c_str());
    }
  }
  lua_pop(ms_state, 1);

  // what it exported goes with it, or the next run would find its own names
  // taken by the run before
  if (!s_exportOwners.empty()) {
    PushShared(ms_state);
    for (std::map<std::string, std::string>::iterator it =
             s_exportOwners.begin();
         it != s_exportOwners.end();) {
      if (it->second == source) {
        lua_pushnil(ms_state);
        lua_setfield(ms_state, -2, it->first.c_str());
        s_exportOwners.erase(it++);
      } else {
        ++it;
      }
    }
    lua_pop(ms_state, 1);
  }

  ScriptSource *entry = FindSource(source);
  if (entry == nil)
    return;
  if (entry->env != LUA_NOREF)
    luaL_unref(ms_state, LUA_REGISTRYINDEX, entry->env);
  entry->env = LUA_NOREF;
}

static int LuaCollect(lua_State *L) {
  // collecting is fine, turning the collector off is not
  int what = luaL_optinteger(L, 1, LUA_GCCOLLECT);
  if (what == LUA_GCSTOP)
    return 0;
  lua_gc(L, what, (int)luaL_optinteger(L, 2, 0));
  return 0;
}

static void OpenSandbox(lua_State *L) {
  luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
  luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
  luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
  luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
  luaL_requiref(L, LUA_COLIBNAME, luaopen_coroutine, 1);
  luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
  luaL_requiref(L, LUA_DBLIBNAME, luaopen_debug, 1);
  lua_pop(L, 7);

  // remove everything that could read a file, reach the machine, load code or
  // turn the collector off
  const char *removed[] = {"dofile",  "loadfile", "load", "collectgarbage",
                           "require", "print",    nil};
  for (int i = 0; removed[i]; i++) {
    lua_pushnil(L);
    lua_setglobal(L, removed[i]);
  }

  lua_pushcfunction(L, LuaLog);
  lua_setglobal(L, "print");

  lua_pushcfunction(L, LuaRequire);
  lua_setglobal(L, "require");

  // mod.require(namespace, name): the one way from a source's scripts to
  // another source's modules. A mod that did not publish a namespace in its
  // manifest cannot be reached this way at all.
  lua_newtable(L);
  lua_pushcfunction(L, l_mod_require);
  lua_setfield(L, -2, "require");
  lua_setglobal(L, "mod");

  lua_pushcfunction(L, LuaCollect);
  lua_setglobal(L, "collectgarbage");

  // no io/os/package is opened at all, because the only files a script may
  // touch are the ones the engine hands it (scripts, saves). debug is there:
  // it cannot leave the process, and it is what a script author needs to see
  // a traceback or a line number. Two things are taken out of it because both
  // end in a frozen picture rather than an error: sethook can turn the
  // instruction budget off, and debug() waits on stdin.
  lua_pushnil(L);
  lua_setglobal(L, "io");
  lua_pushnil(L);
  lua_setglobal(L, "os");
  lua_pushnil(L);
  lua_setglobal(L, "package");

  lua_getglobal(L, "debug");
  if (lua_istable(L, -1)) {
    lua_pushnil(L);
    lua_setfield(L, -2, "sethook");
    lua_pushnil(L);
    lua_setfield(L, -2, "debug");
  }
  lua_pop(L, 1);
}

bool CLuaVM::Init(void) {
  if (ms_state != nil)
    return true;

  s_arena.used = 0;
  s_arena.limit = LUA_MEMORY_LIMIT;

  ms_state = lua_newstate(LuaAlloc, &s_arena);
  if (ms_state == nil) {
    debug("lua: cannot create a state\n");
    return false;
  }

  // An error nothing catches comes back to the frame instead of aborting.
  lua_atpanic(ms_state, LuaPanic);
  s_broken = false;

  // The game's own scripts are a source like a mod's: their environment is
  // where the core modules live, and what they export with mod.export is what
  // a mod's scripts see. The manifest scan already registered it when there is
  // a manifest; the name and the folder it publishes come from there.
  if (FindSource("game") == nil)
    AddSource("game", "game", "");

  OpenSandbox(ms_state);
  OpenGameAPI(ms_state);
  OpenHooksAPI(ms_state);

  // The core modules are loaded through require, not as bare files: a story
  // that requires one later (core.mission requires core.save) must get the
  // copy that is already running. Running the file twice made two module
  // states - for save, the second copy captured the first one's read as its
  // raw read, and a read then called itself and returned its boolean.
  //
  // the console commands are Lua, so they come up with the state
  RequireModule("core.console");
  // and so is Cmd, over the generated table
  RequireModule("core.cmd");
  // the rest of the core modules, so the shared layer they export is complete
  // before the first script (a mod's too) runs
  RequireModule("core.modules");
  // wait(ms) and the thread list: the scripts own their own scheduling
  RequireModule("core.scheduler");
  // the save module: the engine carries the bytes, this decides what is in
  // them, and the menu asks it to write and read a slot
  RequireModule("core.save");

  lua_sethook(ms_state, InstructionHook, LUA_MASKCOUNT, LUA_INSTRUCTION_BUDGET);

  debug("lua: ready, %d KB limit\n", (int)(LUA_MEMORY_LIMIT / 1024));
  return true;
}

void CLuaVM::Shutdown(void) {
  if (ms_state == nil)
    return;
  ClearHooks();
  // lua_close unwinds the call info itself (close_state resets it before it
  // walks the stack), so it is the way out of a state a panic left behind too.
  lua_close(ms_state);
  ms_state = nil;
  s_panicArmed = false;
  s_broken = false;
  s_errorMessage[0] = '\0';
  s_errorCount = 0;
  ResetSources();
}

lua_State *CLuaVM::State(void) { return ms_state; }

// A chunk of the engine's own: the console, `lua run`, game.eval. It runs where
// the core scripts run, so it sees what they exported (scheduler, wait,
// console) and nothing else's sandbox.
struct RunStringArgs {
  const char *chunk;
  const char *chunkName;
  int status;
};

static bool RunStringBody(void *data) {
  RunStringArgs *args = (RunStringArgs *)data;
  lua_State *L = CLuaVM::State();
  args->status = luaL_loadbuffer(L, args->chunk, strlen(args->chunk),
                                 args->chunkName ? args->chunkName : "chunk");
  if (args->status == LUA_OK) {
    CLuaVM::SetEnvironment(L, -1, "game");
    args->status = CLuaVM::ProtectedCall(L, 0, 0);
  }
  return args->status == LUA_OK;
}

bool CLuaVM::RunString(const char *chunk, const char *chunkName,
                       const char *logTag) {
  if (!Init())
    return false;

  s_lastError[0] = '\0';
  RunStringArgs args;
  args.chunk = chunk ? chunk : "";
  args.chunkName = chunkName;
  args.status = LUA_OK;

  bool ok = Guard(RunStringBody, &args);
  if (Broken() || ms_state == nil)
    return false; // the panic was reported where it happened

  if (!ok || args.status != LUA_OK) {
    const char *message = lua_tostring(ms_state, -1);
    ReportError(logTag ? logTag : "error",
                message ? message : "unknown error");
    lua_pop(ms_state, 1);
    return false;
  }
  return true;
}

int32 CLuaVM::RunCommand(const char *line, char *out, int outSize) {
  if (out != nil && outSize > 0)
    out[0] = '\0';
  if (line == nil || line[0] == '\0')
    return 0;
  if (!Init())
    return -1;

  PushGlobal(ms_state, "console");
  if (!lua_istable(ms_state, -1)) {
    lua_pop(ms_state, 1);
    return 0;
  }
  lua_getfield(ms_state, -1, "_dispatch");
  if (!lua_isfunction(ms_state, -1)) {
    lua_pop(ms_state, 2);
    return 0;
  }
  lua_pushstring(ms_state, line);
  if (ProtectedCall(ms_state, 1, 1) != LUA_OK) {
    const char *message = lua_tostring(ms_state, -1);
    snprintf(out, outSize, "%s", message ? message : "unknown error");
    lua_pop(ms_state, 2);
    return -1;
  }
  int32 handled = lua_toboolean(ms_state, -1) ? 1 : 0;
  lua_pop(ms_state, 2);
  return handled;
}

bool CLuaVM::Complete(const char *line, char *out, int outSize, char *matches,
                      int matchesSize) {
  if (out == nil || outSize <= 0)
    return false;
  out[0] = '\0';
  if (matches != nil && matchesSize > 0)
    matches[0] = '\0';
  if (line == nil || !Init())
    return false;

  PushGlobal(ms_state, "console");
  if (!lua_istable(ms_state, -1)) {
    lua_pop(ms_state, 1);
    return false;
  }
  lua_getfield(ms_state, -1, "_complete");
  if (!lua_isfunction(ms_state, -1)) {
    lua_pop(ms_state, 2);
    return false;
  }
  lua_pushstring(ms_state, line);
  if (ProtectedCall(ms_state, 1, 2) != LUA_OK) {
    const char *message = lua_tostring(ms_state, -1);
    if (message != nil)
      debug("lua: complete: %s\n", message);
    lua_pop(ms_state, 3);
    return false;
  }

  // the line, then the names that matched
  if (lua_isstring(ms_state, -2))
    snprintf(out, outSize, "%s", lua_tostring(ms_state, -2));
  if (matches != nil && matchesSize > 0 && lua_istable(ms_state, -1)) {
    int count = (int)lua_rawlen(ms_state, -1);
    size_t used = 0;
    for (int i = 1; i <= count; i++) {
      lua_rawgeti(ms_state, -1, i);
      if (lua_isstring(ms_state, -1)) {
        const char *name = lua_tostring(ms_state, -1);
        size_t len = strlen(name);
        if (used + len + 2 < (size_t)matchesSize) {
          if (used > 0)
            matches[used++] = ' ';
          memcpy(matches + used, name, len);
          used += len;
          matches[used] = '\0';
        }
      }
      lua_pop(ms_state, 1);
    }
  }
  lua_pop(ms_state, 3);
  return true;
}

bool CLuaVM::RunConsole(const char *code, char *out, int outSize) {
  if (out != nil && outSize > 0)
    out[0] = '\0';
  if (code == nil || code[0] == '\0')
    return true;
  if (!Init())
    return false;

  // an expression is what a console is usually asked for
  char expression[600];
  snprintf(expression, sizeof(expression), "return %s", code);
  int status =
      luaL_loadbuffer(ms_state, expression, strlen(expression), "console");
  if (status != LUA_OK) {
    lua_pop(ms_state, 1);
    status = luaL_loadbuffer(ms_state, code, strlen(code), "console");
  }
  if (status == LUA_OK) {
    // the console runs in the core scripts' environment: it is their
    // commands it calls, and it should see what they see
    SetEnvironment(ms_state, -1, "game");
    status = ProtectedCall(ms_state, 0, LUA_MULTRET);
  }

  if (status != LUA_OK) {
    const char *message = lua_tostring(ms_state, -1);
    snprintf(out, outSize, "%s", message ? message : "unknown error");
    ReportError("console", out);
    lua_settop(ms_state, 0);
    return false;
  }

  size_t used = 0;
  int results = lua_gettop(ms_state);
  for (int i = 1; i <= results && used + 2 < (size_t)outSize; i++) {
    size_t len;
    const char *text = luaL_tolstring(ms_state, i, &len);
    if (i > 1 && used + 1 < (size_t)outSize)
      out[used++] = '\t';
    if (len > (size_t)outSize - used - 1)
      len = (size_t)outSize - used - 1;
    memcpy(out + used, text, len);
    used += len;
    out[used] = '\0';
    lua_pop(ms_state, 1);
  }
  lua_settop(ms_state, 0);
  return true;
}

bool CLuaVM::CallMethod(lua_State *L, const char *table, const char *name,
                        int nargs, int nresults) {
  if (L == nil)
    return false;

  if (!PushGlobal(L, table)) {
    lua_pop(L, nargs);
    debug("scripts: %s is not there\n", table);
    return false;
  }
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1 + nargs);
    debug("scripts: %s is not there\n", table);
    return false;
  }
  lua_getfield(L, -1, name);
  lua_remove(L, -2);
  if (!lua_isfunction(L, -1)) {
    lua_pop(L, 1 + nargs);
    debug("scripts: %s has no %s\n", table, name);
    return false;
  }
  lua_insert(L, -(nargs + 1)); // function below the arguments
  if (ProtectedCall(L, nargs, nresults) != LUA_OK) {
    char where[96];
    snprintf(where, sizeof(where), "%s.%s", table ? table : "?",
             name ? name : "?");
    ReportError(where, lua_tostring(L, -1));
    lua_pop(L, 1);
    return false;
  }
  return true;
}

bool CLuaVM::RunFile(const char *name) {
  char path[260];
  if (!ResolvePath(name, path, sizeof(path))) {
    debug("lua: %s is outside the scripts folder\n", name);
    return false;
  }

  int fd = CFileMgr::OpenFile(path, "rb");
  if (fd <= 0) {
    debug("lua: no script %s\n", path);
    return false;
  }
  int len = CFileMgr::GetFileLength(fd);
  char *source = (char *)malloc(len + 1);
  if (source == nil || CFileMgr::Read(fd, source, len) != (size_t)len) {
    free(source);
    CFileMgr::CloseFile(fd);
    debug("lua: cannot read %s\n", path);
    return false;
  }
  source[len] = '\0';
  CFileMgr::CloseFile(fd);

  bool ok = RunString(source, path, path);
  free(source);
  return ok;
}

int32 CLuaVM::MemoryUsed(void) { return (int32)s_arena.used; }

const char *CLuaVM::LastError(void) { return s_lastError; }
