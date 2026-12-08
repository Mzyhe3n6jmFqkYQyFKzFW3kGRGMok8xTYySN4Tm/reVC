#include "common.h"

#include "Script.h"
#include "ScriptCommands.h"

// The commands of this block are not here any more. Each body is a named method
// on the module that owns the work (peds.clearAllAnims,
// vehicles.setLoadCollisionForFlag, objects.getVelocity, ...), written in
// src/script/LuaCmdExports6.cpp, and the Lua wrappers in
// scripts/core/cmd/generated/1400_1499.lua and scripts/core/cmd/1400_1499.lua
// call those. The cases that could be written in Lua alone moved there earlier.
//
// Two commands were never cases in this build: SET_LOAD_COLLISION_FOR_OBJECT_FLAG
// and GET_RANDOM_ICE_CREAM_CUSTOMER_IN_ZONE are commented out in the original,
// and SET_ONSCREEN_COUNTER_FLASH_WHEN_FIRST_DISPLAYED belongs to the PS2 build's
// branch of the switch and has no opcode name here.
int8 CRunningScript::ProcessCommands1400To1499(int32 command)
{
	switch (command) {
	//case COMMAND_SET_LOAD_COLLISION_FOR_OBJECT_FLAG:
	//case COMMAND_GET_RANDOM_ICE_CREAM_CUSTOMER_IN_ZONE:
#if (defined GTAVC_JP_PATCH || defined SUPPORT_JAPANESE_SCRIPT)
	// COMMAND_IS_JAPANESE_GAME is game.isJapaneseGame now, so this branch has
	// nothing left in it.
#elif (!defined GTA_PS2)
	case COMMAND_SET_ONSCREEN_COUNTER_FLASH_WHEN_FIRST_DISPLAYED:
		// nothing to do: the counter itself is added with its flash flag
		return 0;
#endif
	default:
		script_assert(0);
	}
	return -1;
}
