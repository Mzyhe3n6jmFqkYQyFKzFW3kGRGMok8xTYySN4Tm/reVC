#include "common.h"

#include <chrono>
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
	bool mission;
	double timer[2];	// TIMERA, TIMERB in milliseconds
	uint32 timerAt;		// game time the timers were last advanced to
};

static std::vector<ScriptThread> s_threads;
static std::string s_current;
static bool s_currentMission;
static lua_State *s_currentCo;

const char *
CScriptThreads::Current(void)
{
	return s_current.c_str();
}

bool
CScriptThreads::CurrentIsMission(void)
{
	return s_currentMission;
}

// The thread that is running now; a script can start or stop another one while
// it runs, so the coroutine is what identifies it, not a position.
static ScriptThread *
CurrentThread(void)
{
	if(s_currentCo == nil)
		return nil;
	for(size_t i = 0; i < s_threads.size(); i++)
		if(s_threads[i].co == s_currentCo)
			return &s_threads[i];
	return nil;
}

double
CScriptThreads::Timer(int which)
{
	ScriptThread *thread = CurrentThread();
	if(thread == nil || which < 0 || which > 1)
		return 0.0;
	double since = (double)(CTimer::GetTimeInMilliseconds() - thread->timerAt);
	return thread->timer[which] + since;
}

void
CScriptThreads::SetTimer(int which, double value)
{
	ScriptThread *thread = CurrentThread();
	if(thread == nil || which < 0 || which > 1)
		return;
	thread->timer[which] = value;
	thread->timerAt = CTimer::GetTimeInMilliseconds();
}

// A script that failed: say where. A converted script is one long chunk with
// goto, so the line numbers in the traceback are the only thing that says which
// loop ran away.
static void
LogScriptError(lua_State *co, const char *name, const char *message)
{
	debug("scripts: %s: %s\n", name, message ? message : "unknown error");
	if(message != nil && strstr(message, "ran too long") != nil){
		luaL_traceback(co, co, message, 1);
		debug("scripts: %s: %s\n", name, lua_tostring(co, -1));
		lua_pop(co, 1);
	}
	CLuaConsole::AddError(name, message ? message : "unknown error");
}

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
CScriptThreads::Start(const char *name, const char *path, bool immediate, bool mission)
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

	auto compileAt = std::chrono::steady_clock::now();
	int status = luaL_loadbuffer(co, source, length, resolved);
	free(source);
	// A converted main.scm is one enormous chunk; say how long compiling it
	// took, since that is load time the player feels. The game clock does not
	// advance while a level is loading, so this is a wall clock.
	auto compiled = (uint32)std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - compileAt).count();
	if(length >= 256 * 1024 || compiled >= 20)
		debug("scripts: %s compiled in %u ms (%d KB)\n", path, compiled, length / 1024);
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
	thread.mission = mission;
	thread.timer[0] = thread.timer[1] = 0.0;
	thread.timerAt = CTimer::GetTimeInMilliseconds();
	size_t index = s_threads.size();
	s_threads.push_back(thread);

	// run it up to its first wait, unless it was asked to wait for a frame
	int results = 0;
	if(immediate){
		s_current = thread.name;
		s_currentMission = mission;
		s_currentCo = co;
		status = lua_resume(co, L, 0, &results);
		// the script may have started more of them already, so s_threads.back()
		// is not necessarily this one any more
		if(index < s_threads.size() && s_threads[index].co == co){
			if(status == LUA_YIELD){
				s_threads[index].wakeAt = CTimer::GetTimeInMilliseconds() + (uint32)lua_tointeger(co, -1);
				lua_pop(co, results);
			}else if(status != LUA_OK){
				LogScriptError(co, thread.name.c_str(), lua_tostring(co, -1));
				lua_pop(co, 1);
				s_threads[index].dead = true;
			}else
				s_threads[index].dead = true;	// finished on the spot
		}
	}

	debug("scripts: started %s%s%s\n", thread.name.c_str(),
	      immediate ? "" : " (next frame)", mission ? " (mission)" : "");
	return true;
}

bool
CScriptThreads::StartFunction(const char *name, int32 reference, const char *argument)
{
	lua_State *L = CLuaVM::State();
	if(L == nil)
		return false;

	// the function from the registry, moved onto a thread of its own
	lua_rawgeti(L, LUA_REGISTRYINDEX, reference);
	if(!lua_isfunction(L, -1)){
		lua_pop(L, 1);
		return false;
	}
	lua_State *co = lua_newthread(L);
	lua_insert(L, -2);
	lua_xmove(L, co, 1);

	ScriptThread thread;
	thread.co = co;
	thread.reference = luaL_ref(L, LUA_REGISTRYINDEX);	// pops the thread
	thread.name = name ? name : "function";
	thread.wakeAt = 0;
	thread.dead = false;
	thread.mission = false;
	thread.timer[0] = thread.timer[1] = 0.0;
	thread.timerAt = CTimer::GetTimeInMilliseconds();
	size_t index = s_threads.size();
	s_threads.push_back(thread);

	int nargs = 0;
	if(argument != nil){
		lua_pushstring(co, argument);
		nargs = 1;
	}

	int results = 0;
	s_current = thread.name;
	s_currentMission = false;
	s_currentCo = co;
	int status = lua_resume(co, L, nargs, &results);
	if(index < s_threads.size() && s_threads[index].co == co){
		if(status == LUA_YIELD){
			s_threads[index].wakeAt = CTimer::GetTimeInMilliseconds() + (uint32)lua_tointeger(co, -1);
			lua_pop(co, results);
		}else if(status != LUA_OK){
			LogScriptError(co, thread.name.c_str(), lua_tostring(co, -1));
			lua_pop(co, 1);
			s_threads[index].dead = true;
		}else
			s_threads[index].dead = true;
	}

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
		if(s_threads[i].dead || now < s_threads[i].wakeAt)
			continue;
		// A script can start another one (Script.start) or stop one while it
		// runs, so the vector may grow or shrink under this loop. Only the
		// index and the coroutine are kept across the resume, and the thread is
		// found again by the coroutine afterwards.
		lua_State *co = s_threads[i].co;
		s_current = s_threads[i].name;
		s_currentMission = s_threads[i].mission;
		s_currentCo = co;

		// TIMERA and TIMERB grow with game time, including the waiting
		s_threads[i].timer[0] += (double)(now - s_threads[i].timerAt);
		s_threads[i].timer[1] += (double)(now - s_threads[i].timerAt);
		s_threads[i].timerAt = now;

		int results = 0;
		int status = lua_resume(co, L, 0, &results);

		size_t at = s_threads.size();
		for(size_t j = 0; j < s_threads.size(); j++){
			if(s_threads[j].co == co){
				at = j;
				break;
			}
		}
		if(at >= s_threads.size())
			continue;	// the thread stopped itself while it ran

		ScriptThread &thread = s_threads[at];
		if(status == LUA_YIELD){
			int32 delay = (int32)lua_tointeger(co, -1);
			if(delay < 0) delay = 0;
			thread.wakeAt = now + (uint32)delay;
			lua_pop(co, results);
		}else if(status == LUA_OK){
			thread.dead = true;
		}else{
			LogScriptError(co, thread.name.c_str(), lua_tostring(co, -1));
			lua_pop(co, 1);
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

void
CScriptThreads::StopStarted(void)
{
	lua_State *L = CLuaVM::State();
	for(size_t i = 0; i < s_threads.size(); ){
		if(s_threads[i].name.compare(0, 4, "lua:") == 0){
			if(L != nil)
				luaL_unref(L, LUA_REGISTRYINDEX, s_threads[i].reference);
			s_threads.erase(s_threads.begin() + i);
		}else
			i++;
	}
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
CScriptThreads::Trace(void)
{
	lua_State *L = CLuaVM::State();
	if(L == nil)
		return;
	for(size_t i = 0; i < s_threads.size(); i++){
		if(s_threads[i].dead)
			continue;
		// The innermost frames are the C function the script waits in, so the
		// traceback, not the top frame, is what says where it is: the last
		// "lines/missions/..." entry of it is the line it stopped on.
		luaL_traceback(L, s_threads[i].co, nil, 1);
		debug("scripts: %s%s: %s\n", s_threads[i].name.c_str(),
		      s_threads[i].mission ? " (mission)" : "", lua_tostring(L, -1));
		lua_pop(L, 1);
	}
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
