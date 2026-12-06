#include "common.h"

#include <string>
#include <vector>

#include "FileMgr.h"
#include "LuaVM.h"
#include "Timer.h"
#include "ScriptThreads.h"
#include "luaconsole.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

// One running script: its coroutine, when it asked to be resumed, and what it
// is called. The coroutine is kept alive by a reference in the Lua registry.
struct ScriptThread
{
	lua_State *co;
	int32 reference;
	std::string name;
	uint32 wakeAt;
	bool dead;
};

static std::vector<ScriptThread> s_threads;

int
ScriptWait(lua_State *L)
{
	// the value goes back to the scheduler, which resumes us after that long
	lua_pushinteger(L, luaL_optinteger(L, 1, 0));
	return lua_yield(L, 1);
}

static bool
LoadSource(const char *path, char **source, int *length)
{
	int fd = CFileMgr::OpenFile(path, "rb");
	if(fd <= 0)
		return false;
	*length = CFileMgr::GetFileLength(fd);
	*source = (char*)malloc(*length + 1);
	if(*source == nil || CFileMgr::Read(fd, *source, *length) != (size_t)*length){
		free(*source);
		*source = nil;
		CFileMgr::CloseFile(fd);
		return false;
	}
	(*source)[*length] = '\0';
	CFileMgr::CloseFile(fd);
	return true;
}

bool
CScriptThreads::Start(const char *name, const char *path)
{
	lua_State *L = CLuaVM::State();
	if(L == nil && !CLuaVM::Init())
		return false;
	L = CLuaVM::State();

	char resolved[300];
	if(!CLuaVM::ResolvePath(path, resolved, sizeof(resolved))){
		debug("scripts: %s is outside the scripts folder\n", path);
		return false;
	}

	char *source = nil;
	int length = 0;
	if(!LoadSource(resolved, &source, &length)){
		debug("scripts: cannot read %s\n", resolved);
		return false;
	}

	lua_State *co = lua_newthread(L);
	int32 reference = luaL_ref(L, LUA_REGISTRYINDEX);

	int status = luaL_loadbuffer(co, source, length, resolved);
	free(source);
	if(status != LUA_OK){
		debug("scripts: %s: %s\n", path, lua_tostring(co, -1));
		lua_pop(co, 1);
		luaL_unref(L, LUA_REGISTRYINDEX, reference);
		return false;
	}

	ScriptThread thread;
	thread.co = co;
	thread.reference = reference;
	thread.name = name ? name : path;
	thread.wakeAt = 0;
	thread.dead = false;
	s_threads.push_back(thread);

	// run it up to its first wait
	int results = 0;
	status = lua_resume(co, L, 0, &results);
	if(status == LUA_YIELD){
		s_threads.back().wakeAt = CTimer::GetTimeInMilliseconds() + (uint32)lua_tointeger(co, -1);
		lua_pop(co, results);
	}else if(status != LUA_OK){
		debug("scripts: %s: %s\n", path, lua_tostring(co, -1));
		lua_pop(co, 1);
		s_threads.back().dead = true;
	}else
		s_threads.back().dead = true;	// finished on the spot

	debug("scripts: started %s\n", thread.name.c_str());
	return true;
}

void
CScriptThreads::Process(void)
{
	lua_State *L = CLuaVM::State();
	if(L == nil)
		return;

	uint32 now = CTimer::GetTimeInMilliseconds();
	for(size_t i = 0; i < s_threads.size(); i++){
		ScriptThread &thread = s_threads[i];
		if(thread.dead || now < thread.wakeAt)
			continue;

		int results = 0;
		int status = lua_resume(thread.co, L, 0, &results);
		if(status == LUA_YIELD){
			int32 delay = (int32)lua_tointeger(thread.co, -1);
			if(delay < 0) delay = 0;
			thread.wakeAt = now + (uint32)delay;
			lua_pop(thread.co, results);
		}else if(status == LUA_OK){
			thread.dead = true;
		}else{
			debug("scripts: %s: %s\n", thread.name.c_str(), lua_tostring(thread.co, -1));
			CLuaConsole::AddError(thread.name.c_str(), lua_tostring(thread.co, -1));
			lua_pop(thread.co, 1);
			thread.dead = true;
		}
	}

	// drop the ones that are finished
	for(size_t i = 0; i < s_threads.size(); ){
		if(s_threads[i].dead){
			luaL_unref(L, LUA_REGISTRYINDEX, s_threads[i].reference);
			s_threads.erase(s_threads.begin() + i);
		}else
			i++;
	}
}

void
CScriptThreads::Stop(const char *name)
{
	lua_State *L = CLuaVM::State();
	for(size_t i = 0; i < s_threads.size(); i++){
		if(name == nil || s_threads[i].name == name){
			if(L != nil)
				luaL_unref(L, LUA_REGISTRYINDEX, s_threads[i].reference);
			s_threads.erase(s_threads.begin() + i);
			if(name != nil)
				return;
			i--;
		}
	}
}

void
CScriptThreads::StopAll(void)
{
	Stop(nil);
}

int32
CScriptThreads::Count(void)
{
	return (int32)s_threads.size();
}

const char *
CScriptThreads::NameAt(int32 index)
{
	if(index < 0 || index >= (int32)s_threads.size())
		return nil;
	return s_threads[index].name.c_str();
}

void
CScriptThreads::Dump(void)
{
	uint32 now = CTimer::GetTimeInMilliseconds();
	debug("scripts: %d running\n", (int32)s_threads.size());
	for(size_t i = 0; i < s_threads.size(); i++){
		ScriptThread &thread = s_threads[i];
		debug("scripts:   %-24s %s\n", thread.name.c_str(),
		      thread.wakeAt > now ? "waiting" : "ready");
	}
}
