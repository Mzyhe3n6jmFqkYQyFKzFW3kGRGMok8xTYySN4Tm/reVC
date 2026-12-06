#ifndef __GTA_SCRIPTTHREADS_H__
#define __GTA_SCRIPTTHREADS_H__

struct lua_State;

// Scripts run as coroutines, one per running script.
//
// A script is started once and then resumed by the game loop; `wait(ms)` gives
// the frame back and says when to come back. Nothing here is multithreaded:
// the same thread drives every script, in the same order, every frame.
class CScriptThreads
{
public:
	// Loads a script file and starts it. False when the file or the chunk is bad.
	static bool Start(const char *name, const char *path);
	static void Process(void);
	static void Stop(const char *name);
	static void StopAll(void);

	static int32 Count(void);
	static const char *NameAt(int32 index);
	static void Dump(void);
};

// wait(ms) as seen by a script.
int ScriptWait(lua_State *L);

#endif
