#ifndef __GTA_LUAHOOKS_H__
#define __GTA_LUAHOOKS_H__

struct lua_State;

// Game events a script can start a function on.
//
//   Game.on("init", function() ... end)   -- starts at each init
//   Game.off(id)                          -- stops a hook
//
// The engine sends "boot" (the state is up, the world is not) and "init" (the
// world is ready and the story is starting); a script can emit its own.
// A hook is not a call made from the event: it starts as its own script thread,
// so it can wait, and one hook that runs long does not hold the others. A
// hook registered after its event has already happened runs at once, which is
// what lets a script loaded at any time still see the start of the game.
void OpenHooksAPI(lua_State *L);

// Starts every function registered for the event, as script threads.
void EmitHook(const char *event);

// Forgets the hooks: the Lua state that held them is gone.
void ClearHooks(void);

#endif
