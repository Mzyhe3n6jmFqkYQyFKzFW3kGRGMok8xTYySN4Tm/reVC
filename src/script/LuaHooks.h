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
// A hook is usually not a call made from the event: it starts as its own script
// thread, so it can wait, and one hook that runs long does not hold the others.
// A hook registered after its event has already happened runs at once, which is
// what lets a script loaded at any time still see the start of the game.
//
// The events whose moment would be gone by the time a thread started are
// synchronous: "menuOpen", "menuClose" and "savePoint" run the hook inside the
// engine call that emits them, because the game is paused (or the screen is
// up) until the event is over. Such a hook cannot wait.
void OpenHooksAPI(lua_State *L);

// Pushes the game table an environment sees: the real one, with `on` bound to
// the source, so a hook is registered as the source that asked for it and a
// mod reload can drop exactly those. The rest (off, emit, fired) reads through
// from the real table.
void PushGameProxy(lua_State *L, const char *source);

// Runs every function registered for the event: as script threads, or straight
// away for the synchronous events above.
void EmitHook(const char *event);

// Forgets the hooks: the Lua state that held them is gone.
void ClearHooks(void);

// Forgets the hooks one source registered, keeping the game's own: what a
// single mod reload needs.
void ClearSourceHooks(const char *source);

#endif
