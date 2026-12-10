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

// A converted script's model id as the engine's slot, which is what the command
// bodies that still take the number resolve it to:
//
//   >= 0   a base game model's number, found by name so a model the data had to
//          move is still the one the script meant
//   < 0    a LOAD_SPECIAL_MODEL slot: -id is the slot, and the name loaded into
//          it is the name to look up
//
// The name lookup is the same one models.usedName and the compatibility layer
// (scripts/core/cmd/model.lua) do, so a command and a converted script agree.
// When the name names no model of the registry's - a slot LOAD_SPECIAL_MODEL
// renamed, which the registry does not hear about - the slot itself is the
// answer, because that is where the model was streamed. A command that created
// or hid something by a number before this did it through
// CTheScripts::UsedObjectArray, which is gone: the table it held was main.scm's
// and nothing fills it any more.
int32 LuaScriptModelSlot(int32 id);

// The model table the scripts read:
//
//   models.baseName(id)     the base game's model number -> its name
//   models.usedName(index)  a LOAD_SPECIAL_MODEL slot -> the name loaded in it
//   models.nameOf(value)    a model slot -> its name
//   models.slotOf(name)     a name -> the slot it lives in
void OpenModelsAPI(lua_State *L);

#endif
