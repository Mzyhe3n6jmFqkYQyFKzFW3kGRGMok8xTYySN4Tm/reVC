#include "common.h"

#include "Messages.h"
#include "Text.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Messages: the text the script puts on screen, as Lua.
//
//   Messages.print(key, time, pos)
//   Messages.printBig(key, time, pos)
//   Messages.printWithNumber(key, time, pos, n1, ...)
//
// The key is a GXT name, not a string of text: the game owns the wording and
// the language, and the scripts only name it.

static wchar *
Key(lua_State *L, int index)
{
	const char *name = luaL_checkstring(L, index);
	return TheText.Get(name);
}

static int
l_messages_print(lua_State *L)
{
	CMessages::AddMessage(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
	                      (uint16)luaL_checkinteger(L, 3));
	return 0;
}

static int
l_messages_printjump(lua_State *L)
{
	CMessages::AddMessageJumpQ(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
	                           (uint16)luaL_checkinteger(L, 3));
	return 0;
}

static int
l_messages_printbig(lua_State *L)
{
	CMessages::AddBigMessage(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
	                         (uint16)luaL_checkinteger(L, 3));
	return 0;
}

static int
l_messages_printbigjump(lua_State *L)
{
	CMessages::AddBigMessageQ(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
	                          (uint16)luaL_checkinteger(L, 3));
	return 0;
}

// The number variants take up to six numbers, in the order the GXT placeholders
// expect them; whatever is left out is zero.
static void
ReadNumbers(lua_State *L, int first, int32 *numbers)
{
	for(int i = 0; i < 6; i++){
		numbers[i] = (int32)luaL_optinteger(L, first + i, 0);
	}
}

static int
l_messages_printnumber(lua_State *L)
{
	int32 numbers[6];
	ReadNumbers(L, 4, numbers);
	CMessages::AddMessageWithNumber(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
	                                (uint16)luaL_checkinteger(L, 3),
	                                numbers[0], numbers[1], numbers[2],
	                                numbers[3], numbers[4], numbers[5]);
	return 0;
}

static int
l_messages_printbignumber(lua_State *L)
{
	int32 numbers[6];
	ReadNumbers(L, 4, numbers);
	CMessages::AddBigMessageWithNumber(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
	                                   (uint16)luaL_checkinteger(L, 3),
	                                   numbers[0], numbers[1], numbers[2],
	                                   numbers[3], numbers[4], numbers[5]);
	return 0;
}

static int
l_messages_clear(lua_State *L)
{
	(void)L;
	CMessages::ClearMessages();
	return 0;
}

static int
l_messages_clearsmall(lua_State *L)
{
	(void)L;
	CMessages::ClearSmallMessagesOnly();
	return 0;
}

static int
l_messages_clearprint(lua_State *L)
{
	CMessages::ClearThisPrint(Key(L, 1));
	return 0;
}

static int
l_messages_clearbigprint(lua_State *L)
{
	CMessages::ClearThisBigPrint(Key(L, 1));
	return 0;
}

void
OpenMessagesAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "print",		l_messages_print },
		{ "printJump",		l_messages_printjump },
		{ "printBig",		l_messages_printbig },
		{ "printBigJump",	l_messages_printbigjump },
		{ "printWithNumber",	l_messages_printnumber },
		{ "printBigWithNumber",	l_messages_printbignumber },
		{ "clear",		l_messages_clear },
		{ "clearSmall",		l_messages_clearsmall },
		{ "clearThis",		l_messages_clearprint },
		{ "clearThisBig",	l_messages_clearbigprint },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "messages");
}
