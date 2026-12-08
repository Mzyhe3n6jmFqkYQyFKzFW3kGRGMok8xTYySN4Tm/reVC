#ifndef __GTA_SCRIPTTHREADS_H__
#define __GTA_SCRIPTTHREADS_H__

struct lua_State;

// Scripts run as coroutines, one per running script.
//
// A script is started once and then resumed by the game loop; `wait(ms)` gives
// the frame back and says when to come back. Nothing here is multithreaded:
// the same thread drives every script, in the same order, every frame.
class CScriptThreads {
public:
  // Loads a script file and starts it. False when the file or the chunk is bad.
  // A deferred script is queued and runs on the next frame instead of now,
  // which is what START_NEW_SCRIPT did: the script it started first ran on
  // the next CTheScripts::Process, not inside the command that started it.
  // A mission script is one the game may clean up (LAUNCH_MISSION and the
  // mission table): what it creates goes on the cleanup list, and the opcodes
  // see m_bIsMissionScript.
  static bool Start(const char *name, const char *path, bool immediate = true,
                    bool mission = false, const char *source = "game");
  // Starts a function that is already in the Lua registry as a thread of its
  // own. `argument` is passed to it when it is not nil. This is how a hook
  // runs: the function is kept, and the thread is made when the event fires.
  static bool StartFunction(const char *name, int32 reference,
                            const char *argument = nil,
                            const char *source = "game");
  static void Process(void);
  static void Stop(const char *name);
  static void StopAll(void);
  // Stops every thread one source started: the game's own, or one mod's. What
  // a single mod reload does before it runs the mod's scripts again.
  static void StopSource(const char *source);
  // Stops the threads a script started (Script.start), which are named
  // "lua:<path>", and leaves the manifest's own entries alone.
  static void StopStarted(void);

  static int32 Count(void);
  static const char *NameAt(int32 index);
  // Logs where each running thread is: a converted script is one long chunk,
  // so the line number is the only thing that says what it is waiting on.
  static void Trace(void);
  // The thread that is running now, for the opcode trace: a converted script
  // that stops has to be findable, and the trace alone does not say which
  // script it was.
  static const char *Current(void);
  // Whether the thread that is running is a mission script.
  static bool CurrentIsMission(void);
  // TIMERA and TIMERB (local slots 16 and 17): the byte code's runner added
  // the frame time to them every frame, and a converted script keeps them as
  // ordinary local slots. Each thread has its own pair.
  static void SetCurrent(const char *name, bool mission);
  static double Timer(int which);
  static void SetTimer(int which, double value);
  static void Dump(void);
};

// wait(ms) is Lua now (scripts/core/scheduler.lua): a coroutine yield.

#endif
