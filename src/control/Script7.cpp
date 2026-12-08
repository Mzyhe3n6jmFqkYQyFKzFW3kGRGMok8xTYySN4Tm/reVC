#include "common.h"

#include "Script.h"
#include "ScriptCommands.h"

#include "CarCtrl.h"
#include "ColStore.h"
#include "Coronas.h"
#include "CutsceneMgr.h"
#include "DMAudio.h"
#include "Explosion.h"
#include "GameLogic.h"
#include "General.h"
#include "Glass.h"
#include "Fluff.h"
#include "Hud.h"
#include "MBlur.h"
#include "Pad.h"
#include "Pickups.h"
#include "Pools.h"
#include "Population.h"
#include "Radar.h"
#include "RoadBlocks.h"
#include "Ropes.h"
#include "SetPieces.h"
#include "SpecialFX.h"
#include "Stats.h"
#include "Streaming.h"
#include "Timecycle.h"
#include "User.h"
#include "World.h"
#include "Zones.h"

// The commands of this block are not here any more. Each body is a named
// method on the module that owns the work (peds.getWeaponInSlot,
// vehicles.setForwardSpeed, objects.attachCutsceneToBone, ...), written in
// src/script/LuaCmdExports5.cpp, and the Lua wrappers in
// scripts/core/cmd/generated/1200_1299.lua and 1300_1399.lua, with the two
// block files beside them, call those.
//
// The cases that were already commented out in this build stay as the record
// of what the engine never ran; a release build went through to
// script_assert(0) for them and a condition answered no, which the generated
// wrappers still do.
int8 CRunningScript::ProcessCommands1200To1299(int32 command)
{
	switch (command) {
	//case COMMAND_IS_PICKUP_IN_ZONE:
	//case COMMAND_IS_CHAR_IN_FLYING_VEHICLE:
	//case COMMAND_HAS_SONY_CD_BEEN_READ:
	//case COMMAND_GET_NUMBER_OF_SONY_CDS_READ:
	//case COMMAND_ADD_SHORT_RANGE_BLIP_FOR_COORD_OLD:
	//case COMMAND_ADD_SHORT_RANGE_BLIP_FOR_COORD:
	//case COMMAND_GET_NTH_CLOSEST_CHAR_NODE:
	//case COMMAND_HAS_PHOTOGRAPH_BEEN_TAKEN:
	//case COMMAND_SET_CHAR_ARMOUR:
	//case COMMAND_SET_CHAR_OBJ_STEAL_ANY_CAR_EVEN_MISSION_CAR:
	//case COMMAND_DISPLAY_NTH_ONSCREEN_COUNTER:
	//case COMMAND_CLOSE_CAR_BOOT:
	//case COMMAND_DISARM_CHAR:
	//case COMMAND_SET_FIRST_PERSON_CONTROL_CAMERA:
	//case COMMAND_GET_NEAREST_TYRE_TO_POINT:
	//case COMMAND_SET_FIRST_PERSON_WEAPON_CAMERA:
	//case COMMAND_GET_MAX_WANTED_LEVEL:
	//case COMMAND_PRINT_HELP_WITH_NUMBER:
	//case COMMAND_PRINT_HELP_FOREVER_WITH_NUMBER:
	default:
		script_assert(0);
	}
	return -1;
}

int8 CRunningScript::ProcessCommands1300To1399(int32 command)
{
	switch (command) {
	//case COMMAND_IS_MISSION_AUDIO_PLAYING:
	//case COMMAND_HAS_CHAR_BEEN_DAMAGED_BY_CAR:
	//case COMMAND_HAS_CAR_BEEN_DAMAGED_BY_CHAR:
	//case COMMAND_HAS_CAR_BEEN_DAMAGED_BY_CAR:
	//case COMMAND_GET_RADIO_CHANNEL:
	//case COMMAND_DISPLAY_TEXT_WITH_3_NUMBERS:
	//case COMMAND_IS_CAR_DROWNING_IN_WATER:
	//case COMMAND_IS_MISSION_AUDIO_LOADING:
	//case COMMAND_ADD_MONEY_SPENT_ON_AUTO_PAINTING:
	//case COMMAND_GET_PLAYER_DRUNKENNESS:
	//case COMMAND_SET_PLAYER_DRUG_LEVEL:
	//case COMMAND_GET_PLAYER_DRUG_LEVEL:
	//case COMMAND_ADD_LOAN_SHARK_VISITS:
	//case COMMAND_ADD_MOVIE_STUNTS:
	//case COMMAND_ADD_GARBAGE_PICKUPS:
	//case COMMAND_SET_TOP_SHOOTING_RANGE_SCORE:
	//case COMMAND_ADD_SHOOTING_RANGE_RANK:
	//case COMMAND_ADD_MONEY_SPENT_ON_GAMBLING:
	//case COMMAND_ADD_MONEY_WON_ON_GAMBLING:
	//case COMMAND_SET_LARGEST_GAMBLING_WIN:
	//case COMMAND_IS_CHAR_TOUCHING_VEHICLE:
	//case COMMAND_CLEAR_CAR_LAST_DAMAGE_ENTITY:
	//case COMMAND_IS_CAR_IN_ANGLED_AREA_2D:
	//case COMMAND_IS_CAR_IN_ANGLED_AREA_3D:
	//case COMMAND_REMOVE_WEAPON_FROM_CHAR:
	//case COMMAND_SET_CHAR_OBJ_GOTO_CAR_ON_FOOT:
	//case COMMAND_GET_CLOSEST_WATER_NODE:
	//case COMMAND_CHANGE_BLIP_THRESHOLD:
	//case COMMAND_WAS_VEHICLE_EVER_POLICE:
	//case COMMAND_DOES_VEHICLE_EXIST:
	//case COMMAND_ADD_SHORT_RANGE_BLIP_FOR_CONTACT_POINT:
	//case COMMAND_FREEZE_CHAR_POSITION_AND_DONT_LOAD_COLLISION:
	//case COMMAND_FREEZE_OBJECT_POSITION_AND_DONT_LOAD_COLLISION:
	//case COMMAND_SET_FADE_AND_JUMPCUT_AFTER_RC_EXPLOSION:
	default:
		script_assert(0);
	}
	return -1;
}
