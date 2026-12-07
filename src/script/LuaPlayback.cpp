#include "common.h"

#include "Camera.h"
#include "World.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Playback: the camera and the fade, as Lua.
//
//   Playback.fade(ms, inOut)      -- 0 fades to black, 1 comes back
//   Playback.fadeColour(r, g, b)
//   if Playback.fading() then ... end
//   Playback.widescreen(on)
//   Playback.fixedCamera(x,y,z, rx,ry,rz)
//   Playback.pointAt(x, y, z, style)
//   Playback.behindPlayer()
//   Playback.restoreJumpcut()
//
// These are the pieces a cutscene is made of, and they used to be opcodes with
// their arguments in slots. The dialogue itself (a subtitle and its sound) is
// core/playback.lua on top of these and Audio.

static int
l_playback_fade(lua_State *L)
{
	float ms = (float)luaL_optnumber(L, 1, 0.0);
	bool fadeIn = lua_toboolean(L, 2) != 0;
	TheCamera.Fade(ms / 1000.0f, fadeIn);
	return 0;
}

static int
l_playback_fadecolour(lua_State *L)
{
	TheCamera.SetFadeColour((uint8)luaL_checkinteger(L, 1),
	                        (uint8)luaL_checkinteger(L, 2),
	                        (uint8)luaL_checkinteger(L, 3));
	return 0;
}

static int
l_playback_fading(lua_State *L)
{
	lua_pushboolean(L, TheCamera.GetFading());
	return 1;
}

static int
l_playback_widescreen(lua_State *L)
{
	if(lua_toboolean(L, 1))
		TheCamera.SetWideScreenOn();
	else
		TheCamera.SetWideScreenOff();
	return 0;
}

static int
l_playback_fixedcamera(lua_State *L)
{
	CVector pos((float)luaL_checknumber(L, 1),
	            (float)luaL_checknumber(L, 2),
	            (float)luaL_checknumber(L, 3));
	CVector up((float)luaL_optnumber(L, 4, 0.0),
	           (float)luaL_optnumber(L, 5, 0.0),
	           (float)luaL_optnumber(L, 6, 0.0));
	TheCamera.SetCamPositionForFixedMode(pos, up);
	return 0;
}

static int
l_playback_pointat(lua_State *L)
{
	CVector pos((float)luaL_checknumber(L, 1),
	            (float)luaL_checknumber(L, 2),
	            (float)luaL_checknumber(L, 3));
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	TheCamera.TakeControlNoEntity(pos, (int32)luaL_optinteger(L, 4, 2), CAMCONTROL_SCRIPT);
	return 0;
}

static int
l_playback_behindplayer(lua_State *L)
{
	(void)L;
	TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
	return 0;
}

static int
l_playback_restorejumpcut(lua_State *L)
{
	(void)L;
	TheCamera.RestoreWithJumpCut();
	return 0;
}

void
OpenPlaybackAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "fade",		l_playback_fade },
		{ "fadeColour",		l_playback_fadecolour },
		{ "fading",		l_playback_fading },
		{ "widescreen",		l_playback_widescreen },
		{ "fixedCamera",	l_playback_fixedcamera },
		{ "pointAt",		l_playback_pointat },
		{ "behindPlayer",	l_playback_behindplayer },
		{ "restoreJumpcut",	l_playback_restorejumpcut },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "Playback");
}
