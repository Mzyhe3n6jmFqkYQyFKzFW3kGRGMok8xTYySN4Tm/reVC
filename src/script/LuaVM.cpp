#include "common.h"

#include "FileMgr.h"
#include "LuaVM.h"
#include "LuaHooks.h"
#include "ModLoader.h"
#include "luaconsole.h"

#include <map>
#include <string>
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

// How much a script may allocate and how many instructions it may run before it
// has to give the game a frame back. Both are ceilings, not targets. The budget
// is generous because the scripts spin on the game's random number generator
// while they wait (a "random pause" is a loop round a 1-in-65536 event), and a
// conversion of that loop to Lua needs a few million instructions. A real
// endless loop is still stopped, just after a moment instead of at once.
#define LUA_MEMORY_LIMIT	(24u * 1024 * 1024)
#define LUA_INSTRUCTION_BUDGET	(32000000)

lua_State *CLuaVM::ms_state;
static char s_lastError[512];

struct LuaArena
{
	size_t used;
	size_t limit;
};

static void *
LuaAlloc(void *ud, void *ptr, size_t oldSize, size_t newSize)
{
	LuaArena *arena = (LuaArena*)ud;

	if(newSize == 0){
		if(ptr != nil)
			arena->used -= oldSize;
		free(ptr);
		return nil;
	}

	size_t grown = newSize - (ptr ? oldSize : 0);
	if(ptr == nil)
		grown = newSize;
	else if(newSize <= oldSize)
		grown = 0;

	if(arena->used + grown > arena->limit)
		return nil;		// Lua turns this into a normal "not enough memory" error

	void *p = realloc(ptr, newSize);
	if(p != nil)
		arena->used += grown;
	return p;
}

static LuaArena s_arena;

// A script that loops without yielding would freeze the game, so it is stopped
// with an ordinary Lua error instead.
static void
InstructionHook(lua_State *L, lua_Debug *ar)
{
	(void)ar;
	luaL_error(L, "script ran too long without yielding");
}

// Only the scripts folder, and never through a parent directory.
bool
CLuaVM::ResolvePath(const char *name, char *out, int size)
{
	if(name == nil || name[0] == '\0')
		return false;
	if(name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':'))
		return false;
	for(const char *p = name; *p; p++){
		if(*p == '../' || (*p == '.' && p[1] == '.'))
			return false;
	}
	snprintf(out, size, "scripts/%s", name);
	return true;
}

static int
LuaLog(lua_State *L)
{
	// print keeps its usual shape: every argument, separated by a tab
	char text[512];
	size_t used = 0;
	text[0] = '\0';
	int n = lua_gettop(L);
	for(int i = 1; i <= n; i++){
		size_t len;
		const char *part = luaL_tolstring(L, i, &len);
		if(used + 2 >= sizeof(text)){
			lua_pop(L, 1);
			break;
		}
		size_t room = sizeof(text) - used - 2;
		if(len > room)
			len = room;
		if(i > 1 && used + 1 < sizeof(text))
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
// however the author likes.
static bool
LoadScriptSource(const char *name, char *path, int pathSize, char **source, int *len)
{
	char relative[300];
	snprintf(relative, sizeof(relative), "%s", name);
	// core.story and core/story are the same module; a name may come with the
	// extension already on it
	size_t length = strlen(relative);
	if(length > 4 && strcasecmp(relative + length - 4, ".lua") == 0)
		relative[length - 4] = '\0';
	for(char *p = relative; *p; p++)
		if(*p == '.')
			*p = '/';
	strncat(relative, ".lua", sizeof(relative) - strlen(relative) - 1);
	if(!CLuaVM::ResolvePath(relative, path, pathSize))
		return false;

	int fd = CFileMgr::OpenFile(path, "rb");
	if(fd <= 0)
		return false;
	*len = CFileMgr::GetFileLength(fd);
	*source = (char*)malloc(*len + 1);
	if(*source == nil || CFileMgr::Read(fd, *source, *len) != (size_t)*len){
		free(*source);
		CFileMgr::CloseFile(fd);
		return false;
	}
	(*source)[*len] = '\0';
	CFileMgr::CloseFile(fd);
	return true;
}

// require keeps what a module returned, the way package.loaded does: two
// scripts requiring the same module have to get the same table, or the shared
// state between them is lost. The key carries the source, so two mods that both
// call a module "helper" get two modules, and a reload drops one source's
// entries without touching another's.
#define REQUIRE_TABLE "gta.require"

// A script source: the game's own scripts ("game"), or one enabled mod by its
// folder name. The name in `ns` is what another source may ask for with
// mod.require; it is empty when the mod did not publish one.
struct ScriptSource
{
	std::string name;
	std::string ns;
	int env;	// registry reference; LUA_NOREF until the first script runs
};

// A map, not a vector: NamespaceSource hands out the stored name and the
// entries must not move under it.
static std::map<std::string, ScriptSource> s_sources;

static ScriptSource *
FindSource(const char *name)
{
	if(name == nil)
		return nil;
	std::map<std::string, ScriptSource>::iterator it = s_sources.find(name);
	return it == s_sources.end() ? nil : &it->second;
}

static int
LoadScriptEnvironment(lua_State *L, const char *source, const char *name,
                      bool ownOnly);

static int
LuaRequire(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	// the game's own require has no upvalue; a sandboxed one carries its source
	const char *source = lua_tostring(L, lua_upvalueindex(1));
	if(source == nil)
		source = "game";
	return LoadScriptEnvironment(L, source, name, strcmp(source, "game") != 0);
}

// mod.require(namespace, name): the way from one source's scripts into another
// source's modules. A source that did not publish a namespace has no name to
// ask for, so it stays private.
static int
l_mod_require(lua_State *L)
{
	const char *ns = luaL_checkstring(L, 1);
	const char *name = luaL_checkstring(L, 2);
	const char *source = CLuaVM::NamespaceSource(ns);
	if(source == nil)
		return luaL_error(L, "mod.require: no namespace named %s", ns);
	return LoadScriptEnvironment(L, source, name, false);
}

static int
LoadScriptEnvironment(lua_State *L, const char *source, const char *name,
                      bool ownOnly)
{
	char path[300];
	char *text = nil;
	int len = 0;
	if(name == nil || strstr(name, "..") != nil)
		return luaL_error(L, "require: bad module name");

	char key[400];
	snprintf(key, sizeof(key), "%s|%s", source, name);

	lua_getfield(L, LUA_REGISTRYINDEX, REQUIRE_TABLE);
	if(!lua_istable(L, -1)){
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, LUA_REGISTRYINDEX, REQUIRE_TABLE);
	}
	lua_getfield(L, -1, key);
	if(!lua_isnil(L, -1))
		return 1;	// already loaded
	lua_pop(L, 2);

	if(!LoadScriptSource(name, path, sizeof(path), &text, &len))
		return luaL_error(L, "require: no module %s", name);

	// A mod only reads the files it brought. The game's own scripts are not
	// visible from a sandbox: a mod that wants core.util asks for it with
	// mod.require("game", "core.util"), which is the same call that reaches
	// another mod. The game itself loads anything under scripts/, which is what
	// lets a mod replace one of its files.
	if(ownOnly){
		const char *owner = CModLoader::GetFileOwner(path);
		if(owner == nil || strcmp(owner, source) != 0){
			free(text);
			return luaL_error(L, "require: %s is not a script of %s", name, source);
		}
	}

	if(luaL_loadbuffer(L, text, len, path) != LUA_OK){
		free(text);
		return lua_error(L);
	}
	free(text);
	CLuaVM::SetEnvironment(L, -1, source);
	if(lua_pcall(L, 0, 1, 0) != LUA_OK)
		return lua_error(L);

	// store it: a module that returns nothing is true, as in Lua
	lua_getfield(L, LUA_REGISTRYINDEX, REQUIRE_TABLE);
	if(lua_isnil(L, -1))
		lua_pop(L, 1);
	else{
		if(lua_isnil(L, -2))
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
static void
RequireModule(const char *name)
{
	lua_State *L = CLuaVM::State();
	if(L == nil)
		return;
	lua_getglobal(L, "require");
	if(!lua_isfunction(L, -1)){
		lua_pop(L, 1);
		return;
	}
	lua_pushstring(L, name);
	if(lua_pcall(L, 1, 1, 0) != LUA_OK){
		debug("lua: require %s: %s\n", name, lua_tostring(L, -1));
		lua_pop(L, 1);
		return;
	}
	lua_pop(L, 1);
}

// The environment a source's scripts run in. The game's own is the real global
// table: the core modules set globals up there and the engine looks them up by
// name. A mod's is a sandbox that reads through to it, so a stray global is
// written into the sandbox and not into everyone's.
static void
PushSandbox(lua_State *L, const char *source)
{
	lua_newtable(L);			// the environment
	lua_newtable(L);			// its metatable
	lua_pushglobaltable(L);
	lua_setfield(L, -2, "__index");
	lua_setmetatable(L, -2);

	// _G inside the sandbox is the sandbox, so writing through it stays here;
	// reading still falls through to the real table.
	lua_pushvalue(L, -1);
	lua_setfield(L, -2, "_G");

	lua_pushstring(L, source);
	lua_pushcclosure(L, LuaRequire, 1);
	lua_setfield(L, -2, "require");

	// game.on has to know which source is asking, or a reload cannot drop the
	// hooks it registered
	PushGameProxy(L, source);
	lua_setfield(L, -2, "game");
}

void
CLuaVM::AddSource(const char *source, const char *name)
{
	if(source == nil || source[0] == '\0')
		return;

	// A published name is what mod.require asks for, so it belongs to one
	// source. The first one registered keeps it; a later mod that declares the
	// same namespace is private instead, and the log says why.
	if(name != nil && name[0] != '\0'){
		for(std::map<std::string, ScriptSource>::iterator it = s_sources.begin();
		    it != s_sources.end(); ++it){
			if(it->first != source && it->second.ns == name){
				debug("lua: namespace %s is %s's, %s keeps its own\n",
				      name, it->first.c_str(), source);
				name = "";
				break;
			}
		}
	}

	if(FindSource(source) != nil){
		// a rescan can publish or unpublish the name
		FindSource(source)->ns = name ? name : "";
		return;
	}

	ScriptSource entry;
	entry.name = source;
	entry.ns = name ? name : "";
	entry.env = LUA_NOREF;
	s_sources[source] = entry;
}

void
CLuaVM::ResetSources(void)
{
	// the Lua state they pointed into is gone
	s_sources.clear();
}

const char *
CLuaVM::NamespaceSource(const char *name)
{
	if(name == nil || name[0] == '\0')
		return nil;

	for(std::map<std::string, ScriptSource>::iterator it = s_sources.begin();
	    it != s_sources.end(); ++it){
		if(!it->second.ns.empty() && it->second.ns == name)
			return it->second.name.c_str();
	}
	return nil;
}

bool
CLuaVM::PushSourceEnvironment(lua_State *L, const char *source)
{
	ScriptSource *entry = FindSource(source);
	if(L == nil || entry == nil)
		return false;

	if(entry->env != LUA_NOREF){
		lua_rawgeti(L, LUA_REGISTRYINDEX, entry->env);
		return true;
	}

	if(strcmp(source, "game") == 0){
		// the game's own scripts read and write the real table
		lua_pushglobaltable(L);
		return true;
	}

	PushSandbox(L, source);
	entry->env = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_rawgeti(L, LUA_REGISTRYINDEX, entry->env);
	return true;
}

bool
CLuaVM::SetEnvironment(lua_State *L, int functionIndex, const char *source)
{
	if(L == nil)
		return false;

	int top = lua_gettop(L);
	if(functionIndex < 0)
		functionIndex = top + functionIndex + 1;
	if(functionIndex < 1 || functionIndex > top || !lua_isfunction(L, functionIndex))
		return false;

	if(!PushSourceEnvironment(L, source)){
		// a source that was never registered: no sandbox, and no silent
		// promotion to the game's own table either
		debug("lua: no environment for source %s\n", source ? source : "(nil)");
		return false;
	}
	lua_setupvalue(L, functionIndex, 1);	// the chunk's _ENV
	return true;
}

void
CLuaVM::DropSource(const char *source)
{
	if(ms_state == nil || source == nil)
		return;

	// the modules the source loaded go with it: their chunks closed over the
	// environment that is about to go away
	char prefix[300];
	snprintf(prefix, sizeof(prefix), "%s|", source);
	size_t prefixLength = strlen(prefix);

	lua_getfield(ms_state, LUA_REGISTRYINDEX, REQUIRE_TABLE);
	if(lua_istable(ms_state, -1)){
		std::vector<std::string> drop;
		lua_pushnil(ms_state);
		while(lua_next(ms_state, -2) != 0){
			if(lua_type(ms_state, -2) == LUA_TSTRING){
				const char *key = lua_tostring(ms_state, -2);
				if(strncmp(key, prefix, prefixLength) == 0)
					drop.push_back(key);
			}
			lua_pop(ms_state, 1);
		}
		// the table may not be changed while lua_next walks it
		for(size_t i = 0; i < drop.size(); i++){
			lua_pushnil(ms_state);
			lua_setfield(ms_state, -2, drop[i].c_str());
		}
	}
	lua_pop(ms_state, 1);

	ScriptSource *entry = FindSource(source);
	if(entry == nil)
		return;
	if(entry->env != LUA_NOREF)
		luaL_unref(ms_state, LUA_REGISTRYINDEX, entry->env);
	entry->env = LUA_NOREF;
}

static int
LuaCollect(lua_State *L)
{
	// collecting is fine, turning the collector off is not
	int what = luaL_optinteger(L, 1, LUA_GCCOLLECT);
	if(what == LUA_GCSTOP)
		return 0;
	lua_gc(L, what, (int)luaL_optinteger(L, 2, 0));
	return 0;
}

static void
OpenSandbox(lua_State *L)
{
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
	const char *removed[] = {
		"dofile", "loadfile", "load", "collectgarbage", "require", "print",
		nil
	};
	for(int i = 0; removed[i]; i++){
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
	lua_pushnil(L); lua_setglobal(L, "io");
	lua_pushnil(L); lua_setglobal(L, "os");
	lua_pushnil(L); lua_setglobal(L, "package");

	lua_getglobal(L, "debug");
	if(lua_istable(L, -1)){
		lua_pushnil(L); lua_setfield(L, -2, "sethook");
		lua_pushnil(L); lua_setfield(L, -2, "debug");
	}
	lua_pop(L, 1);
}

bool
CLuaVM::Init(void)
{
	if(ms_state != nil)
		return true;

	s_arena.used = 0;
	s_arena.limit = LUA_MEMORY_LIMIT;

	ms_state = lua_newstate(LuaAlloc, &s_arena);
	if(ms_state == nil){
		debug("lua: cannot create a state\n");
		return false;
	}

	// The game's own scripts are a source: their modules are keyed "game|<name>"
	// and their environment is the real table. A mod gets its own, made when its
	// first script runs.
	AddSource("game", "game");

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
	// wait(ms) and the thread list: the scripts own their own scheduling
	RequireModule("core.scheduler");
	// the save module: the engine carries the bytes, this decides what is in
	// them, and the menu asks it to write and read a slot
	RequireModule("core.save");

	lua_sethook(ms_state, InstructionHook, LUA_MASKCOUNT, LUA_INSTRUCTION_BUDGET);

	debug("lua: ready, %d KB limit\n", (int)(LUA_MEMORY_LIMIT / 1024));
	return true;
}

void
CLuaVM::Shutdown(void)
{
	if(ms_state == nil)
		return;
	ClearHooks();
	lua_close(ms_state);
	ms_state = nil;
	ResetSources();
}

lua_State *
CLuaVM::State(void)
{
	return ms_state;
}

bool
CLuaVM::RunString(const char *chunk, const char *chunkName, const char *logTag)
{
	if(!Init())
		return false;

	s_lastError[0] = '\0';
	int status = luaL_loadbuffer(ms_state, chunk, strlen(chunk), chunkName ? chunkName : "chunk");
	if(status == LUA_OK)
		status = lua_pcall(ms_state, 0, 0, 0);

	if(status != LUA_OK){
		const char *message = lua_tostring(ms_state, -1);
		snprintf(s_lastError, sizeof(s_lastError), "%s", message ? message : "unknown error");
		debug("lua: %s: %s\n", logTag ? logTag : "error", s_lastError);
		CLuaConsole::AddError(logTag, s_lastError);
		lua_pop(ms_state, 1);
		return false;
	}
	return true;
}

int32
CLuaVM::RunCommand(const char *line, char *out, int outSize)
{
	if(out != nil && outSize > 0)
		out[0] = '\0';
	if(line == nil || line[0] == '\0')
		return 0;
	if(!Init())
		return -1;

	lua_getglobal(ms_state, "console");
	if(!lua_istable(ms_state, -1)){
		lua_pop(ms_state, 1);
		return 0;
	}
	lua_getfield(ms_state, -1, "_dispatch");
	if(!lua_isfunction(ms_state, -1)){
		lua_pop(ms_state, 2);
		return 0;
	}
	lua_pushstring(ms_state, line);
	if(lua_pcall(ms_state, 1, 1, 0) != LUA_OK){
		const char *message = lua_tostring(ms_state, -1);
		snprintf(out, outSize, "%s", message ? message : "unknown error");
		lua_pop(ms_state, 2);
		return -1;
	}
	int32 handled = lua_toboolean(ms_state, -1) ? 1 : 0;
	lua_pop(ms_state, 2);
	return handled;
}

bool
CLuaVM::Complete(const char *line, char *out, int outSize,
                 char *matches, int matchesSize)
{
	if(out == nil || outSize <= 0)
		return false;
	out[0] = '\0';
	if(matches != nil && matchesSize > 0)
		matches[0] = '\0';
	if(line == nil || !Init())
		return false;

	lua_getglobal(ms_state, "console");
	if(!lua_istable(ms_state, -1)){
		lua_pop(ms_state, 1);
		return false;
	}
	lua_getfield(ms_state, -1, "_complete");
	if(!lua_isfunction(ms_state, -1)){
		lua_pop(ms_state, 2);
		return false;
	}
	lua_pushstring(ms_state, line);
	if(lua_pcall(ms_state, 1, 2, 0) != LUA_OK){
		const char *message = lua_tostring(ms_state, -1);
		if(message != nil)
			debug("lua: complete: %s\n", message);
		lua_pop(ms_state, 3);
		return false;
	}

	// the line, then the names that matched
	if(lua_isstring(ms_state, -2))
		snprintf(out, outSize, "%s", lua_tostring(ms_state, -2));
	if(matches != nil && matchesSize > 0 && lua_istable(ms_state, -1)){
		int count = (int)lua_rawlen(ms_state, -1);
		size_t used = 0;
		for(int i = 1; i <= count; i++){
			lua_rawgeti(ms_state, -1, i);
			if(lua_isstring(ms_state, -1)){
				const char *name = lua_tostring(ms_state, -1);
				size_t len = strlen(name);
				if(used + len + 2 < (size_t)matchesSize){
					if(used > 0)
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

bool
CLuaVM::RunConsole(const char *code, char *out, int outSize)
{
	if(out != nil && outSize > 0)
		out[0] = '\0';
	if(code == nil || code[0] == '\0')
		return true;
	if(!Init())
		return false;

	// an expression is what a console is usually asked for
	char expression[600];
	snprintf(expression, sizeof(expression), "return %s", code);
	int status = luaL_loadbuffer(ms_state, expression, strlen(expression), "console");
	if(status != LUA_OK){
		lua_pop(ms_state, 1);
		status = luaL_loadbuffer(ms_state, code, strlen(code), "console");
	}
	if(status == LUA_OK)
		status = lua_pcall(ms_state, 0, LUA_MULTRET, 0);

	if(status != LUA_OK){
		const char *message = lua_tostring(ms_state, -1);
		snprintf(out, outSize, "%s", message ? message : "unknown error");
		lua_settop(ms_state, 0);
		return false;
	}

	size_t used = 0;
	int results = lua_gettop(ms_state);
	for(int i = 1; i <= results && used + 2 < (size_t)outSize; i++){
		size_t len;
		const char *text = luaL_tolstring(ms_state, i, &len);
		if(i > 1 && used + 1 < (size_t)outSize)
			out[used++] = '\t';
		if(len > (size_t)outSize - used - 1)
			len = (size_t)outSize - used - 1;
		memcpy(out + used, text, len);
		used += len;
		out[used] = '\0';
		lua_pop(ms_state, 1);
	}
	lua_settop(ms_state, 0);
	return true;
}

bool
CLuaVM::CallMethod(lua_State *L, const char *table, const char *name,
                   int nargs, int nresults)
{
	if(L == nil)
		return false;

	lua_getglobal(L, table);
	if(!lua_istable(L, -1)){
		lua_pop(L, 1 + nargs);
		debug("scripts: %s is not there\n", table);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if(!lua_isfunction(L, -1)){
		lua_pop(L, 1 + nargs);
		debug("scripts: %s has no %s\n", table, name);
		return false;
	}
	lua_insert(L, -(nargs + 1));	// function below the arguments
	if(lua_pcall(L, nargs, nresults, 0) != LUA_OK){
		debug("scripts: %s.%s: %s\n", table, name, lua_tostring(L, -1));
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool
CLuaVM::RunFile(const char *name)
{
	char path[260];
	if(!ResolvePath(name, path, sizeof(path))){
		debug("lua: %s is outside the scripts folder\n", name);
		return false;
	}

	int fd = CFileMgr::OpenFile(path, "rb");
	if(fd <= 0){
		debug("lua: no script %s\n", path);
		return false;
	}
	int len = CFileMgr::GetFileLength(fd);
	char *source = (char*)malloc(len + 1);
	if(source == nil || CFileMgr::Read(fd, source, len) != (size_t)len){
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

int32
CLuaVM::MemoryUsed(void)
{
	return (int32)s_arena.used;
}

const char *
CLuaVM::LastError(void)
{
	return s_lastError;
}
