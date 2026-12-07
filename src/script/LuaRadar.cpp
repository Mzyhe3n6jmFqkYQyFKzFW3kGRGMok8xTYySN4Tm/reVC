#include "common.h"

#include "Radar.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Radar: the blips, as Lua. This is the first of the engine modules the story
// scripts use, and the pattern for the rest: one Lua table per class, the
// methods named the way the object API names things, and the opcodes that used
// to do this by hand call these instead.
//
//   local blip = Radar.addCoord(x, y, z, kind, display)
//   Radar.sprite(blip, icon)
//   Radar.remove(blip)

static int
l_radar_addcoord(lua_State *L)
{
	float x = (float)luaL_checknumber(L, 1);
	float y = (float)luaL_checknumber(L, 2);
	float z = (float)luaL_checknumber(L, 3);
	int32 kind = (int32)luaL_optinteger(L, 4, BLIP_COORD);
	int32 display = (int32)luaL_optinteger(L, 5, BLIP_DISPLAY_BOTH);

	lua_pushinteger(L, CRadar::SetCoordBlip((eBlipType)kind, CVector(x, y, z), 5,
	                                       (eBlipDisplay)display));
	return 1;
}

static int
l_radar_addshortrange(lua_State *L)
{
	float x = (float)luaL_checknumber(L, 1);
	float y = (float)luaL_checknumber(L, 2);
	float z = (float)luaL_checknumber(L, 3);
	int32 kind = (int32)luaL_optinteger(L, 4, BLIP_COORD);
	int32 display = (int32)luaL_optinteger(L, 5, BLIP_DISPLAY_BOTH);

	lua_pushinteger(L, CRadar::SetShortRangeCoordBlip((eBlipType)kind, CVector(x, y, z), 5,
	                                                 (eBlipDisplay)display));
	return 1;
}

static int
l_radar_addentity(lua_State *L)
{
	int32 kind = (int32)luaL_checkinteger(L, 1);
	int32 entity = (int32)luaL_checkinteger(L, 2);
	int32 display = (int32)luaL_optinteger(L, 3, BLIP_DISPLAY_BOTH);

	lua_pushinteger(L, CRadar::SetEntityBlip((eBlipType)kind, entity, 5,
	                                        (eBlipDisplay)display));
	return 1;
}

static int
l_radar_remove(lua_State *L)
{
	CRadar::ClearBlip((int32)luaL_checkinteger(L, 1));
	return 0;
}

static int
l_radar_sprite(lua_State *L)
{
	CRadar::SetBlipSprite((int32)luaL_checkinteger(L, 1), (int32)luaL_checkinteger(L, 2));
	return 0;
}

static int
l_radar_scale(lua_State *L)
{
	CRadar::ChangeBlipScale((int32)luaL_checkinteger(L, 1), (int32)luaL_checkinteger(L, 2));
	return 0;
}

static int
l_radar_colour(lua_State *L)
{
	CRadar::ChangeBlipColour((int32)luaL_checkinteger(L, 1), (int32)luaL_checkinteger(L, 2));
	return 0;
}

static int
l_radar_display(lua_State *L)
{
	CRadar::ChangeBlipDisplay((int32)luaL_checkinteger(L, 1),
	                          (eBlipDisplay)luaL_checkinteger(L, 2));
	return 0;
}

static int
l_radar_brightness(lua_State *L)
{
	CRadar::ChangeBlipBrightness((int32)luaL_checkinteger(L, 1), (int32)luaL_checkinteger(L, 2));
	return 0;
}

static int
l_radar_entity(lua_State *L)
{
	CRadar::ClearBlipForEntity((eBlipType)luaL_checkinteger(L, 1),
	                           (int32)luaL_checkinteger(L, 2));
	return 0;
}

void
OpenRadarAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "addCoord",		l_radar_addcoord },
		{ "addShortRange",	l_radar_addshortrange },
		{ "addEntity",		l_radar_addentity },
		{ "remove",		l_radar_remove },
		{ "removeForEntity",	l_radar_entity },
		{ "sprite",		l_radar_sprite },
		{ "scale",		l_radar_scale },
		{ "colour",		l_radar_colour },
		{ "display",		l_radar_display },
		{ "brightness",		l_radar_brightness },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);

	// the numbers the scripts pass around, so a script can say Blip.coord
	// instead of remembering which one is which
	lua_pushinteger(L, BLIP_COORD); lua_setfield(L, -2, "coord");
	lua_pushinteger(L, BLIP_CONTACT_POINT); lua_setfield(L, -2, "contact");
	lua_pushinteger(L, BLIP_CAR); lua_setfield(L, -2, "car");
	lua_pushinteger(L, BLIP_CHAR); lua_setfield(L, -2, "char");
	lua_pushinteger(L, BLIP_OBJECT); lua_setfield(L, -2, "object");
	lua_pushinteger(L, BLIP_DISPLAY_NEITHER); lua_setfield(L, -2, "neither");
	lua_pushinteger(L, BLIP_DISPLAY_BOTH); lua_setfield(L, -2, "both");
	lua_pushinteger(L, BLIP_DISPLAY_BLIP_ONLY); lua_setfield(L, -2, "blipOnly");
	lua_pushinteger(L, BLIP_DISPLAY_MARKER_ONLY); lua_setfield(L, -2, "markerOnly");

	lua_setglobal(L, "radar");
}
