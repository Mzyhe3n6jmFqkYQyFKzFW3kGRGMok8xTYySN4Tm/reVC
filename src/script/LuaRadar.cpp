#include "common.h"

#include "Radar.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Radar: the blips, as Lua. This is the first of the engine modules the story
// scripts use, and the pattern for the rest: one Lua table per class, the
// methods named the way the object API names things, and the opcodes that used
// to do this by hand call these instead.
//
//   local blip = Radar.addCoord(x, y, z, kind, display)
//   Radar.sprite(blip, icon)
//   Radar.remove(blip)

static int l_radar_addcoord(lua_State *L) {
  float x = (float)luaL_checknumber(L, 1);
  float y = (float)luaL_checknumber(L, 2);
  float z = (float)luaL_checknumber(L, 3);
  int32 kind = (int32)luaL_optinteger(L, 4, BLIP_COORD);
  int32 display = (int32)luaL_optinteger(L, 5, BLIP_DISPLAY_BOTH);

  lua_pushinteger(L, CRadar::SetCoordBlip((eBlipType)kind, CVector(x, y, z), 5,
                                          (eBlipDisplay)display));
  return 1;
}

static int l_radar_addshortrange(lua_State *L) {
  float x = (float)luaL_checknumber(L, 1);
  float y = (float)luaL_checknumber(L, 2);
  float z = (float)luaL_checknumber(L, 3);
  int32 kind = (int32)luaL_optinteger(L, 4, BLIP_COORD);
  int32 display = (int32)luaL_optinteger(L, 5, BLIP_DISPLAY_BOTH);

  lua_pushinteger(L, CRadar::SetShortRangeCoordBlip((eBlipType)kind,
                                                    CVector(x, y, z), 5,
                                                    (eBlipDisplay)display));
  return 1;
}

static int l_radar_addentity(lua_State *L) {
  int32 kind = (int32)luaL_checkinteger(L, 1);
  int32 entity = (int32)luaL_checkinteger(L, 2);
  int32 display = (int32)luaL_optinteger(L, 3, BLIP_DISPLAY_BOTH);

  lua_pushinteger(L, CRadar::SetEntityBlip((eBlipType)kind, entity, 5,
                                           (eBlipDisplay)display));
  return 1;
}

static int l_radar_remove(lua_State *L) {
  CRadar::ClearBlip((int32)luaL_checkinteger(L, 1));
  return 0;
}

static int l_radar_sprite(lua_State *L) {
  CRadar::SetBlipSprite((int32)luaL_checkinteger(L, 1),
                        (int32)luaL_checkinteger(L, 2));
  return 0;
}

static int l_radar_scale(lua_State *L) {
  CRadar::ChangeBlipScale((int32)luaL_checkinteger(L, 1),
                          (int32)luaL_checkinteger(L, 2));
  return 0;
}

static int l_radar_colour(lua_State *L) {
  CRadar::ChangeBlipColour((int32)luaL_checkinteger(L, 1),
                           (int32)luaL_checkinteger(L, 2));
  return 0;
}

static int l_radar_display(lua_State *L) {
  CRadar::ChangeBlipDisplay((int32)luaL_checkinteger(L, 1),
                            (eBlipDisplay)luaL_checkinteger(L, 2));
  return 0;
}

static int l_radar_brightness(lua_State *L) {
  CRadar::ChangeBlipBrightness((int32)luaL_checkinteger(L, 1),
                               (int32)luaL_checkinteger(L, 2));
  return 0;
}

static int l_radar_entity(lua_State *L) {
  CRadar::ClearBlipForEntity((eBlipType)luaL_checkinteger(L, 1),
                             (int32)luaL_checkinteger(L, 2));
  return 0;
}

// The handle the module handed out for the trace in this slot: the slot in the
// low bits, the trace's generation above it. Reading it must not bump the
// generation the way GetNewUniqueBlipIndex does, so it is spelled out.
static int32 BlipHandle(int32 i) {
  return i | ((int32)CRadar::ms_RadarTrace[i].m_BlipIndex << 16);
}

// What stands on the map, one record per blip in use, for the save. A blip at
// a coordinate carries everything it needs to be put back: where, what it
// looks like and how it shows. A blip that follows an entity carries the
// entity handle instead, and a load has to find the entity again by itself.
static int l_radar_all(lua_State *L) {
  int32 count = 0;

  lua_newtable(L);
  for (int32 i = 0; i < NUMRADARBLIPS; i++) {
    sRadarTrace *trace = &CRadar::ms_RadarTrace[i];
    if (!trace->m_bInUse)
      continue;
    lua_createtable(L, 0, 12);
    lua_pushinteger(L, BlipHandle(i));
    lua_setfield(L, -2, "index");
    lua_pushinteger(L, (int32)trace->m_eBlipType);
    lua_setfield(L, -2, "kind");
    lua_pushnumber(L, trace->m_vecPos.x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, trace->m_vecPos.y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, trace->m_vecPos.z);
    lua_setfield(L, -2, "z");
    lua_pushinteger(L, (int32)trace->m_eBlipDisplay);
    lua_setfield(L, -2, "display");
    // the sprite and the scale are stored narrow, and a sprite can be one
    // of the two negative ones (the engine's own marker for a blip)
    lua_pushinteger(L, (int32)(int16)trace->m_eRadarSprite);
    lua_setfield(L, -2, "sprite");
    lua_pushinteger(L, (int32)trace->m_nColor);
    lua_setfield(L, -2, "colour");
    lua_pushinteger(L, (int32)trace->m_wScale);
    lua_setfield(L, -2, "scale");
    // brightness is the dim flag the way ChangeBlipBrightness takes it
    lua_pushinteger(L, trace->m_bDim ? 0 : 1);
    lua_setfield(L, -2, "brightness");
    lua_pushboolean(L, trace->m_bShortRange != 0);
    lua_setfield(L, -2, "shortRange");
    if (trace->m_eBlipType == BLIP_CAR || trace->m_eBlipType == BLIP_CHAR ||
        trace->m_eBlipType == BLIP_OBJECT) {
      lua_pushinteger(L, trace->m_nEntityHandle);
      lua_setfield(L, -2, "entity");
    }
    lua_rawseti(L, -2, ++count);
  }
  return 1;
}

void OpenRadarAPI(lua_State *L) {
  static const luaL_Reg functions[] = {{"addCoord", l_radar_addcoord},
                                       {"addShortRange", l_radar_addshortrange},
                                       {"addEntity", l_radar_addentity},
                                       {"remove", l_radar_remove},
                                       {"removeForEntity", l_radar_entity},
                                       {"sprite", l_radar_sprite},
                                       {"scale", l_radar_scale},
                                       {"colour", l_radar_colour},
                                       {"display", l_radar_display},
                                       {"brightness", l_radar_brightness},
                                       {"all", l_radar_all},
                                       {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);

  // the numbers the scripts pass around, so a script can say Blip.coord
  // instead of remembering which one is which
  lua_pushinteger(L, BLIP_COORD);
  lua_setfield(L, -2, "coord");
  lua_pushinteger(L, BLIP_CONTACT_POINT);
  lua_setfield(L, -2, "contact");
  lua_pushinteger(L, BLIP_CAR);
  lua_setfield(L, -2, "car");
  lua_pushinteger(L, BLIP_CHAR);
  lua_setfield(L, -2, "char");
  lua_pushinteger(L, BLIP_OBJECT);
  lua_setfield(L, -2, "object");
  lua_pushinteger(L, BLIP_DISPLAY_NEITHER);
  lua_setfield(L, -2, "neither");
  lua_pushinteger(L, BLIP_DISPLAY_BOTH);
  lua_setfield(L, -2, "both");
  lua_pushinteger(L, BLIP_DISPLAY_BLIP_ONLY);
  lua_setfield(L, -2, "blipOnly");
  lua_pushinteger(L, BLIP_DISPLAY_MARKER_ONLY);
  lua_setfield(L, -2, "markerOnly");

  lua_setglobal(L, "radar");
}
