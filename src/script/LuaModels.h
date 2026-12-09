#ifndef __LUA_MODEL_H__
#define __LUA_MODEL_H__

struct lua_State;

// Models, by name.
//
// Everything the engine makes or asks about takes the model's name. A converted
// script still has the number the .scm was compiled with, and turning that into
// a name is the compatibility layer's job (scripts/core/cmd.lua, over the table
// below); an engine method that is handed a number says so instead of guessing
// which model the script meant.
int32 LuaModelSlot(lua_State *L, int index, const char *where);
// The same for a question rather than a use: false when no model has that
// name, and still an error when the argument is not a name.
bool LuaModelLookup(lua_State *L, int index, const char *where, int32 *slot);

// The model table the scripts read:
//
//   models.baseName(id)     the base game's model number -> its name
//   models.usedName(index)  a LOAD_SPECIAL_MODEL slot -> the name loaded in it
//   models.nameOf(value)    a model slot -> its name
//   models.slotOf(name)     a name -> the slot it lives in
void OpenModelsAPI(lua_State *L);

#endif
