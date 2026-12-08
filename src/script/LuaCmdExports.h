#ifndef __LUA_CMD_EXPORTS_H__
#define __LUA_CMD_EXPORTS_H__

struct lua_State;

// the same shape as lua_CFunction, without dragging lua.h into every file that
// adds a method
typedef int (*CmdExportFunction)(lua_State *);

// The engine methods the command bodies became.
//
// An opcode is not a command any more once its body is a named method on the
// module that owns it (peds.setWaitState, vehicles.setCruiseSpeed, ...); Cmd is
// the Lua name for it.
//
// Each block of opcode numbers has its own file, so the work of porting a block
// does not touch another block's: the file adds the block's methods to their
// modules, and OpenCmdExports asks every block for its share.
void AddCmdExport(lua_State *L, const char *module, const char *name, CmdExportFunction function);

void OpenCmdExports0(lua_State *L);     // opcodes 0..299
void OpenCmdExports1(lua_State *L);     // opcodes 300..499
void OpenCmdExports2(lua_State *L);     // opcodes 500..799
void OpenCmdExports3(lua_State *L);     // opcodes 800..999
void OpenCmdExports4(lua_State *L);     // opcodes 1000..1199
void OpenCmdExports5(lua_State *L);     // opcodes 1200..1399
void OpenCmdExports6(lua_State *L);     // opcodes 1400..1499

void OpenCmdExports(lua_State *L);

// The id a command's ground indicator is drawn under: the C function that
// runs the command, one per opcode.
uint32 ScriptCommandId(lua_State *L);

#endif
