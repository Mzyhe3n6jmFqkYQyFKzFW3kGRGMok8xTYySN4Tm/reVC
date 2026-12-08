#include "common.h"

#include "LuaVM.h"
#include "Pools.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "SpecialFX.h"
#include "World.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Script: the pieces of the script system a script itself uses, as Lua.
//
//   Script.drawSphere(handle, x, y, z, radius)
//   Script.drawRect(rectangle)
//   Script.clearSpace(x, y, z, entity)
//   Script.highlightArea(id, x1, y1, x2, y2, z)
//
// A sphere is a trigger volume: the mission script watches whether something
// is inside it, and the list of them is scripts/core/spheres.lua. This is only
// the marker: the engine's own cylinder, in the script's colours. The byte code
// identified one by the address of the next command, so two spheres from
// different commands never shared a marker; the handle the list hands out is
// the same idea, a slot and a generation, and it is what goes here.
//
// clearSpace and highlightArea are the two things an area test does besides
// testing: move the traffic out of the way of a mission entity, and draw the
// ground indicator the script debugger shows for an area.

static CVector Position(lua_State *L, int first) {
  CVector pos;
  pos.x = (float)luaL_checknumber(L, first);
  pos.y = (float)luaL_checknumber(L, first + 1);
  pos.z = (float)luaL_checknumber(L, first + 2);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  return pos;
}

static int l_script_drawsphere(lua_State *L) {
  int32 id = (int32)luaL_checkinteger(L, 1);
  CVector pos = Position(L, 2);
  float radius = (float)luaL_checknumber(L, 5);

  C3dMarkers::PlaceMarkerSet((uint32)id, MARKERTYPE_CYLINDER, pos, radius,
                             SPHERE_MARKER_R, SPHERE_MARKER_G, SPHERE_MARKER_B,
                             SPHERE_MARKER_A, SPHERE_MARKER_PULSE_PERIOD,
                             SPHERE_MARKER_PULSE_FRACTION, 0);
  return 0;
}

// The sphere list is Lua's; this asks it to draw this tick
// (CTheScripts::Process).
void CTheScripts::DrawScriptSpheres() {
  CLuaVM::CallMethod(CLuaVM::State(), "spheres", "draw", 0, 0);
}

// One field of a rectangle table, with the value the engine's own rectangle
// struct had, so a script only sets what it changes.
static float RectNumber(lua_State *L, int table, const char *name,
                        float fallback) {
  lua_getfield(L, table, name);
  float value = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : fallback;
  lua_pop(L, 1);
  return value;
}

static int32 RectInt(lua_State *L, int table, const char *name,
                     int32 fallback) {
  lua_getfield(L, table, name);
  int32 value = lua_isnumber(L, -1) ? (int32)lua_tointeger(L, -1) : fallback;
  lua_pop(L, 1);
  return value;
}

// script.drawRect{texture=-1, left=..., top=..., right=..., bottom=...,
//                 red=..., green=..., blue=..., alpha=...}: one script
// rectangle, drawn the way CHud drew it. The list of them is
// scripts/core/rects.lua's; this is the drawing, so a script sprite keeps
// being the engine's own CSprite2d and the engine keeps the top/bottom swap.
static int l_script_drawrect(lua_State *L) {
  luaL_checktype(L, 1, LUA_TTABLE);

  // Yeah, top and bottom changed place. R* vision
  CRect rect(RectNumber(L, 1, "left", 0.0f), RectNumber(L, 1, "bottom", 0.0f),
             RectNumber(L, 1, "right", 0.0f), RectNumber(L, 1, "top", 0.0f));
  CRGBA colour((uint8)RectInt(L, 1, "red", 0), (uint8)RectInt(L, 1, "green", 0),
               (uint8)RectInt(L, 1, "blue", 0),
               (uint8)RectInt(L, 1, "alpha", 255));

  int32 texture = RectInt(L, 1, "texture", -1);
  if (texture >= 0 && texture < MAX_NUM_SCRIPT_SRPITES)
    CTheScripts::ScriptSprites[texture].Draw(rect, colour);
  else
    CSprite2d::DrawRect(rect, colour);
  return 0;
}

// The rectangles are Lua's too; CHud asks for the two passes and this asks it
// to draw one, the way the text lines are drawn.
void CTheScripts::DrawScriptRects(bool beforeFade) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  lua_pushboolean(L, beforeFade);
  CLuaVM::CallMethod(L, "rects", "draw", 1, 0);
}

static int l_script_removeped(lua_State *L) {
  CPed *ped = CPools::GetPedPool()->GetAt((int32)luaL_checkinteger(L, 1));
  if (ped != nil)
    CTheScripts::RemoveThisPed(ped);
  return 0;
}

// CLEAR_SPACE: the engine's placement helper, which moves the traffic out of
// the way of a mission entity about to be put down. It reads the entity's own
// bound radius and colmodel on its first line, so there is nothing safe to pass
// when the script does not say which entity it means: the call without one
// does nothing. The entity is a ped, a vehicle or an object, as its userdata or
// as its handle.
static int l_script_clearspace(lua_State *L) {
  CVector pos;
  pos.x = (float)luaL_checknumber(L, 1);
  pos.y = (float)luaL_checknumber(L, 2);
  pos.z = (float)luaL_checknumber(L, 3);

  if (lua_isnoneornil(L, 4))
    return 0;

  CEntity *entity = LuaEntity(L, 4);
  if (entity == nil)
    return luaL_error(L, "script.clearSpace: %d is not an entity",
                      (int32)luaL_checkinteger(L, 4));
  CTheScripts::ClearSpaceForMissionEntity(pos, entity);
  return 0;
}

// IS_*_IN_AREA's debug flag: CTheScripts::HighlightImportantArea puts the
// ground indicator where a mission wants the player. The byte code used the
// script's own address as the id, so two areas never shared one; from Lua the
// id is the caller's to choose (a sphere's handle, a number of its own). A z at
// or below the map floor means the ground, which the engine does itself.
static int l_script_highlightarea(lua_State *L) {
  uint32 id = (uint32)luaL_checkinteger(L, 1);
  float x1 = (float)luaL_checknumber(L, 2);
  float y1 = (float)luaL_checknumber(L, 3);
  float x2 = (float)luaL_checknumber(L, 4);
  float y2 = (float)luaL_checknumber(L, 5);
  float z = (float)luaL_optnumber(L, 6, (double)MAP_Z_LOW_LIMIT);
  CTheScripts::HighlightImportantArea(id, x1, y1, x2, y2, z);
  return 0;
}

// TIMERA/TIMERB: a converted script keeps them in local slots 16 and 17, and
// the serial runner used to add the frame time to them. A script waits on them
// ("until TIMERB >= 30000"), so they have to keep moving.
static int l_script_enter(lua_State *L) {
  // the scheduler says who is running, for the opcodes and the mission flag
  CScriptThreads::SetCurrent(luaL_checkstring(L, 1), lua_toboolean(L, 2) != 0);
  return 0;
}

static int l_script_leave(lua_State *L) {
  CScriptThreads::SetCurrent(nil, false);
  return 0;
}
void OpenScriptAPI(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"drawSphere", l_script_drawsphere},
      {"drawRect", l_script_drawrect},
      {"clearSpace", l_script_clearspace},
      {"highlightArea", l_script_highlightarea},
      {"removePed", l_script_removeped},
      {"enter", l_script_enter},
      {"leave", l_script_leave},
      {nil, nil}};

  // Script.start already exists (LuaAPI.cpp), so this adds to that table
  lua_getglobal(L, "script");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setglobal(L, "script");
  }
  luaL_setfuncs(L, functions, 0);
  lua_pop(L, 1);
}
