#include "common.h"

#include "Clock.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Clock: the game time, as Lua.
//
//   Clock.set(20, 30)          -- hours, minutes
//   local h, m = Clock.get()
//   Clock.minutesUntil(6, 0)   -- how long until that time

static int l_clock_set(lua_State *L) {
  CClock::SetGameClock((uint8)luaL_checkinteger(L, 1),
                       (uint8)luaL_checkinteger(L, 2));
  return 0;
}

static int l_clock_get(lua_State *L) {
  (void)L;
  lua_pushinteger(L, CClock::GetHours());
  lua_pushinteger(L, CClock::GetMinutes());
  return 2;
}

static int l_clock_until(lua_State *L) {
  lua_pushinteger(
      L, CClock::GetGameClockMinutesUntil((uint8)luaL_checkinteger(L, 1),
                                          (uint8)luaL_checkinteger(L, 2)));
  return 1;
}

static int l_clock_store(lua_State *L) {
  (void)L;
  CClock::StoreClock();
  return 0;
}

static int l_clock_restore(lua_State *L) {
  (void)L;
  CClock::RestoreClock();
  return 0;
}

void OpenClockAPI(lua_State *L) {
  static const luaL_Reg functions[] = {{"set", l_clock_set},
                                       {"get", l_clock_get},
                                       {"minutesUntil", l_clock_until},
                                       {"store", l_clock_store},
                                       {"restore", l_clock_restore},
                                       {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "clock");
}
