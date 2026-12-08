#include "common.h"

#include "Font.h"
#include "LuaVM.h"
#include "Messages.h"
#include "Script.h"
#include "Text.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Messages: the text the script puts on screen, as Lua.
//
//   Messages.print(key, time, pos)
//   Messages.printSoon(key, time, pos)
//   Messages.printBig(key, time, pos)
//   Messages.printWithNumber(key, time, pos, n1, ...)
//   Messages.printWithNumberJump(key, time, pos, n1, ...)
//
// The key is a GXT name, not a string of text: the game owns the wording and
// the language, and the scripts only name it.

static wchar *Key(lua_State *L, int index) {
  const char *name = luaL_checkstring(L, index);
  return TheText.Get(name);
}

static int l_messages_print(lua_State *L) {
  CMessages::AddMessage(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
                        (uint16)luaL_checkinteger(L, 3));
  return 0;
}

static int l_messages_printjump(lua_State *L) {
  CMessages::AddMessageJumpQ(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
                             (uint16)luaL_checkinteger(L, 3));
  return 0;
}

static int l_messages_printbig(lua_State *L) {
  CMessages::AddBigMessage(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
                           (uint16)luaL_checkinteger(L, 3));
  return 0;
}

// PRINT_SOON: the message waits for the ones already on screen instead of
// replacing them. The opcode's own case is commented out in the switch; this is
// what it was, CMessages::AddMessageSoon.
static int l_messages_printsoon(lua_State *L) {
  CMessages::AddMessageSoon(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
                            (uint16)luaL_checkinteger(L, 3));
  return 0;
}

static int l_messages_printbigjump(lua_State *L) {
  CMessages::AddBigMessageQ(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
                            (uint16)luaL_checkinteger(L, 3));
  return 0;
}

// The number variants take up to six numbers, in the order the GXT placeholders
// expect them; whatever is left out is zero.
static void ReadNumbers(lua_State *L, int first, int32 *numbers) {
  for (int i = 0; i < 6; i++) {
    numbers[i] = (int32)luaL_optinteger(L, first + i, 0);
  }
}

static int l_messages_printnumber(lua_State *L) {
  int32 numbers[6];
  ReadNumbers(L, 4, numbers);
  CMessages::AddMessageWithNumber(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
                                  (uint16)luaL_checkinteger(L, 3), numbers[0],
                                  numbers[1], numbers[2], numbers[3],
                                  numbers[4], numbers[5]);
  return 0;
}

// PRINT_WITH_NUMBER_NOW: the numbered message, replacing what is showing rather
// than waiting its turn. Same argument order as printWithNumber: the key, how
// long it stays, the style, and then the numbers the placeholders take.
static int l_messages_printnumberjump(lua_State *L) {
  int32 numbers[6];
  ReadNumbers(L, 4, numbers);
  CMessages::AddMessageJumpQWithNumber(
      Key(L, 1), (uint32)luaL_checkinteger(L, 2),
      (uint16)luaL_checkinteger(L, 3), numbers[0], numbers[1], numbers[2],
      numbers[3], numbers[4], numbers[5]);
  return 0;
}

static int l_messages_printbignumber(lua_State *L) {
  int32 numbers[6];
  ReadNumbers(L, 4, numbers);
  CMessages::AddBigMessageWithNumber(Key(L, 1), (uint32)luaL_checkinteger(L, 2),
                                     (uint16)luaL_checkinteger(L, 3),
                                     numbers[0], numbers[1], numbers[2],
                                     numbers[3], numbers[4], numbers[5]);
  return 0;
}

static int l_messages_clear(lua_State *L) {
  (void)L;
  CMessages::ClearMessages();
  return 0;
}

static int l_messages_clearsmall(lua_State *L) {
  (void)L;
  CMessages::ClearSmallMessagesOnly();
  return 0;
}

static int l_messages_clearprint(lua_State *L) {
  CMessages::ClearThisPrint(Key(L, 1));
  return 0;
}

static int l_messages_clearbigprint(lua_State *L) {
  CMessages::ClearThisBigPrint(Key(L, 1));
  return 0;
}

// One field of a line table, with the value intro_text_line::Reset() would
// have, so a script only sets what it changes.
static float TextNumber(lua_State *L, int table, const char *name,
                        float fallback) {
  lua_getfield(L, table, name);
  float value = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : fallback;
  lua_pop(L, 1);
  return value;
}

static int32 TextInt(lua_State *L, int table, const char *name,
                     int32 fallback) {
  lua_getfield(L, table, name);
  int32 value = lua_isnumber(L, -1) ? (int32)lua_tointeger(L, -1) : fallback;
  lua_pop(L, 1);
  return value;
}

static bool TextFlag(lua_State *L, int table, const char *name, bool fallback) {
  lua_getfield(L, table, name);
  bool value = lua_isnil(L, -1) ? fallback : lua_toboolean(L, -1) != 0;
  lua_pop(L, 1);
  return value;
}

// messages.drawText{key="HELP61", x=100, y=200, ...}: one script text line, the
// way CHud drew it. The list of lines is scripts/core/text.lua's; this is the
// font work, with the defaults the engine's line struct had.
static int l_messages_drawtext(lua_State *L) {
  luaL_checktype(L, 1, LUA_TTABLE);

  lua_getfield(L, 1, "key");
  if (!lua_isstring(L, -1)) {
    lua_pop(L, 1);
    return 0;
  }
  const char *key = lua_tostring(L, -1);
  wchar *text = TheText.Get(key);
  lua_pop(L, 1);
  if (text == nil)
    return 0;

  wchar buffer[SCRIPT_TEXT_MAX_LENGTH];
  lua_getfield(L, 1, "n1");
  bool numbered = !lua_isnil(L, -1);
  lua_pop(L, 1);
  if (numbered) {
    int32 numbers[6];
    for (int i = 0; i < 6; i++) {
      char name[8];
      snprintf(name, sizeof(name), "n%d", i + 1);
      numbers[i] = TextInt(L, 1, name, -1);
    }
    CMessages::InsertNumberInString(text, numbers[0], numbers[1], numbers[2],
                                    numbers[3], numbers[4], numbers[5], buffer);
    text = buffer;
  }

  CFont::SetScale(SCREEN_SCALE_X(TextNumber(L, 1, "scaleX", 0.48f)),
                  SCREEN_SCALE_Y(TextNumber(L, 1, "scaleY", 1.12f)) / 2);
  CFont::SetColor(CRGBA(
      (uint8)TextInt(L, 1, "red", 225), (uint8)TextInt(L, 1, "green", 225),
      (uint8)TextInt(L, 1, "blue", 225), (uint8)TextInt(L, 1, "alpha", 255)));

  if (TextFlag(L, 1, "justify", false))
    CFont::SetJustifyOn();
  else
    CFont::SetJustifyOff();

  if (TextFlag(L, 1, "rightJustify", false))
    CFont::SetRightJustifyOn();
  else
    CFont::SetRightJustifyOff();

  if (TextFlag(L, 1, "centred", false))
    CFont::SetCentreOn();
  else
    CFont::SetCentreOff();

  CFont::SetWrapx(SCALE_AND_CENTER_X(TextNumber(L, 1, "wrapX", 182.0f)));
  CFont::SetCentreSize(SCREEN_SCALE_X(
      TextNumber(L, 1, "centreSize", (float)DEFAULT_SCREEN_WIDTH)));

  if (TextFlag(L, 1, "background", false))
    CFont::SetBackgroundOn();
  else
    CFont::SetBackgroundOff();

  CFont::SetBackgroundColor(
      CRGBA((uint8)TextInt(L, 1, "backgroundRed", 128),
            (uint8)TextInt(L, 1, "backgroundGreen", 128),
            (uint8)TextInt(L, 1, "backgroundBlue", 128),
            (uint8)TextInt(L, 1, "backgroundAlpha", 128)));

  if (TextFlag(L, 1, "backgroundOnly", false))
    CFont::SetBackGroundOnlyTextOn();
  else
    CFont::SetBackGroundOnlyTextOff();

  if (TextFlag(L, 1, "proportional", true))
    CFont::SetPropOn();
  else
    CFont::SetPropOff();

  CFont::SetFontStyle(FONT_LOCALE(TextInt(L, 1, "font", FONT_STANDARD)));

  float x = TextNumber(L, 1, "x", 0.0f);
  float y = TextNumber(L, 1, "y", 0.0f);
  CFont::PrintString(
      SCREEN_WIDTH - SCALE_AND_CENTER_X(DEFAULT_SCREEN_WIDTH - x),
      SCREEN_HEIGHT - SCREEN_SCALE_Y(DEFAULT_SCREEN_HEIGHT - y), text);
  return 0;
}

// The text lines are Lua's; CHud asks for the two passes and this asks it to
// draw one.
void CTheScripts::DrawScriptText(bool beforeFade) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  lua_pushboolean(L, beforeFade);
  CLuaVM::CallMethod(L, "text", "draw", 1, 0);
}

// A new tick. text.lua says whether the lines are per frame at all, because the
// rectangles next to them in the engine follow the same rule.
bool LuaTextTick(void) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return false;
  if (!CLuaVM::CallMethod(L, "text", "tick", 0, 1))
    return false;
  bool perFrame = lua_toboolean(L, -1) != 0;
  lua_pop(L, 1);
  return perFrame;
}

void OpenMessagesAPI(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"print", l_messages_print},
      {"printJump", l_messages_printjump},
      {"printSoon", l_messages_printsoon},
      {"printBig", l_messages_printbig},
      {"printBigJump", l_messages_printbigjump},
      {"printWithNumber", l_messages_printnumber},
      {"printWithNumberJump", l_messages_printnumberjump},
      {"printBigWithNumber", l_messages_printbignumber},
      {"clear", l_messages_clear},
      {"clearSmall", l_messages_clearsmall},
      {"clearThis", l_messages_clearprint},
      {"clearThisBig", l_messages_clearbigprint},
      {"drawText", l_messages_drawtext},
      {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "messages");
}
