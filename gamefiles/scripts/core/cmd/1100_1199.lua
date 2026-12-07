-- Cmd: opcodes 1100..1199, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/1100_1199.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- Written out here: the nine commands of the block whose whole body the Lua
-- API reaches.
--
--   1133 GET_DRIVER_OF_CAR   car:driver, then that ped's handle; -1 for an
--                            empty seat, which is the number that was stored
--   1138..1143               the six LOCATE_CHAR_*_OBJECT_2D/3D: the box
--                            around game.object(handle), and whether the
--                            character is on foot or in a car
--   1158 IS_PC_VERSION       the constant true, which is all the body sets
--   1173 GET_POSITION_OF_ANALOGUE_STICKS
--                            input.getPadState for the four axes
--
-- Six of those (1138..1143) lean on the object userdata (game.object in
-- src/script/LuaAPI.cpp): they are the block's most used commands, and there
-- was no way to ask an object where it is before it existed.
--
-- What is still a module call, and why.
--
-- A field of a character, a car, an object or the engine that no Lua binding
-- reads or writes. The C++ body is one assignment, one comparison or one
-- engine method with nothing around it, and the module method is that same
-- body, so there is nothing to move until the accessor exists:
-- 1125/1126 ATTACH_CHAR_TO_CAR and DETACH_CHAR_FROM_CAR
-- (AttachPedToEntity, DettachPedFromEntity and m_attachedTo, which the detach
-- also tests before it does anything), 1127 SET_CAR_CHANGE_LANE
-- (AutoPilot.m_bStayInFastLane, and the command inverts its argument),
-- 1128/1129 CLEAR_CHAR/CAR_LAST_WEAPON_DAMAGE (m_lastWepDam and
-- m_nLastWeaponDamage, both set to -1; a handle that is gone is logged and
-- skipped, which is the one body here that survives a dead handle),
-- 1144 SET_CAR_TEMP_ACTION (the autopilot's temp action and the moment it
-- ends, from CTimer), 1147 IS_CHAR_ON_ANY_BIKE, 1154/1155
-- SET_ENTER_CAR_RANGE_MULTIPLIER and SET_THREAT_REACTION_RANGE_MULTIPLIER
-- (two static CPed floats), 1156 SET_CHAR_CEASE_ATTACK_TIMER, 1162
-- SHUT_CHAR_UP (DMAudio.SetPedTalkingStatus, and the argument is inverted),
-- 1163 SET_ENABLE_RC_DETONATE (CVehicle::bDisableRemoteDetonation,
-- inverted), 1164 SET_CAR_RANDOM_ROUTE_SEED, 1168 REMOVE_ALL_CHAR_WEAPONS
-- (CPed::ClearWeapons), 1172 SET_TANK_DETONATE_CARS (bTankDetonateCars),
-- 1174 IS_CAR_ON_FIRE (m_pCarFire, the engine damage status, and health
-- under 250), 1175 IS_CAR_TYRE_BURST (the wheel status, and for a car whose
-- index is not 4 the body passes a bool where the index belongs),
-- 1198 IS_CHAR_IN_WATER (bIsInWater).
--
-- 1108 SET_OBJECT_ROTATION: an object handle is there now, but the userdata
-- turns it on one axis (setHeading); the command sets all three orientation
-- angles from the degrees it is given, with the object out of the world while
-- the matrix moves. It stays until the object has a setRotation.
--
-- 1192/1194/1196 IS_CHAR_IN_ANY_BOAT/HELI/PLANE: bInVehicle and then the
-- vehicle's *appearance*, which GetVehicleAppearance reads from the model's
-- handling flags. The object API's vehicle:kind() is IsBoat/IsBike, which is
-- m_vehType and set by the class, so the two questions only agree while
-- handling.cfg does. Not the same question, so they stay. The PLAYER forms of
-- them (1151, and 1193/1195/1197) want player N as well.
--
-- A weapon a character or the player carries: 1136 GET_CURRENT_PLAYER_WEAPON
-- and 1137 GET_CURRENT_CHAR_WEAPON (GetWeapon()->m_eWeaponType), and 1169
-- HAS_PLAYER_GOT_WEAPON (a sweep of the slots for one type). peds.giveWeapon
-- and peds.selectWeapon write a weapon; nothing reads one yet.
--
-- 1100 IS_CHAR_ON_FOOT and 1132 SET_CHAR_OBJ_FLEE_CAR: the ped's m_objective
-- (and bScriptObjectiveCompleted, which the flee command clears first). "On
-- foot" is not "not in a car" - a ped walking to the car he was told to enter
-- is in neither - and only the C++ side keeps the objective.
--
-- Engine work with no Lua entry point: 1102 LOAD_SPLASH_SCREEN (LoadSplash on
-- the lowercased key; script has no loadSplashScreen), 1105
-- SET_JAMES_CAR_ON_PATH_TO_PLAYER (CCarCtrl::JoinCarWithRoadSystemGotoCoors),
-- 1106 LOAD_END_OF_GAME_TUNE (the music mode and the cutscene preload),
-- 1109/1124 the debug camera (TheCamera.Cams[2], which the camera has no
-- method for), 1112 IS_PLAYER_TARGETTING_CHAR (the aim point, a screen-space
-- test through CSprite::CalcScreenCoors and a static 20-tick counter), 1117
-- FAIL_CURRENT_MISSION (CTheScripts::FailCurrentMission, which
-- core/mission.lua's failure path calls and nothing else can set), 1120
-- SET_ALL_OCCUPANTS_OF_CAR_LEAVE_CAR (CCarAI::TellOccupantsToLeaveCar, which
-- also staggers the passengers with m_leaveCarTimer and says a line in an
-- ambulance), 1121 SET_INTERPOLATION_PARAMETERS (TheCamera's scripted
-- interpolation), 1130 GET_RANDOM_COP_IN_AREA (a ped pool sweep that also
-- turns the cop into a MISSION_CHAR, counts him and puts him on the cleanup
-- list), 1134 GET_NUMBER_OF_FOLLOWERS (a ped pool sweep over m_leader),
-- 1135 GIVE_REMOTE_CONTROLLED_MODEL_TO_PLAYER (CRemote),
-- 1150 GET_NUMBER_OF_SEATS_IN_MODEL (CVehicleModelInfo, from the model id as
-- it arrives), 1153 CAN_CHAR_SEE_DEAD_CHAR (the near-ped list and
-- OurPedCanSeeThisOne), 1157 GET_REMOTE_CONTROLLED_CAR
-- (CPlayerInfo::m_pRemoteVehicle), 1161 IS_MODEL_AVAILABLE
-- (CModelRegistry::ForScript, then the model info; streaming.isLoaded takes a
-- model *name*), 1181..1184 and 1186 the object paths (CScriptPaths, which the
-- engine steps every frame), 1187 HELI_GOTO_COORDS,
-- 1190 GET_DEAD_CHAR_PICKUP_COORDS (CreateDeadPedPickupCoors), 1191
-- CREATE_PROTECTION_PICKUP (MI_PICKUP_REVENUE and PICKUP_ASSET_REVENUE are not
-- ids a script can name, and the body also spends the pickup result slot
-- before it generates one).
--
-- 1166/1167 GET_FIRST_PICKUP_COORDS and GET_NEXT_PICKUP_COORDS: their two
-- case labels fell into REMOVE_ALL_CHAR_WEAPONS' body in this source, so the
-- command clears the weapons of ped ScriptParams[0] - a stale handle, since
-- neither takes an argument - and writes no coordinate at all. A Lua body
-- cannot reproduce that (ClearWeapons is not bound) and should not copy it:
-- it is a bug in src/control/Script6.cpp, worth an entry of its own there.
--
-- 1118 GET_CLOSEST_OBJECT_OF_TYPE is the same story from the other side: the
-- case exists, everything in it is commented out, so the body returns at once
-- and the result the opcode promises is never written. The generated wrapper
-- is the build's behaviour; a body here would have to invent an answer.
--
-- 1188/1189 IS_INT_VAR_EQUAL_TO_CONSTANT and IS_INT_LVAR_EQUAL_TO_CONSTANT,
-- and 1199 SET_VAR_INT_TO_CONSTANT, have no case in any of the ProcessCommands
-- families: the byte code's variable space is not something Lua uses, and
-- utils/scm2lua.py turns all three into scm.setInt / a Lua comparison before
-- they reach cmd. Nothing to write without inventing the slot semantics.
--
-- The command's case in the C++ switch is commented out, or missing, so it
-- falls through to script_assert(0) and a release build runs an unchanged
-- nothing. An empty Lua function would make that nothing permanent, so those
-- keep the generated wrapper: 1101 LOAD_COLLISION_WITH_SCREEN (no case at
-- all), 1103 SET_CAR_IGNORE_LEVEL_TRANSITIONS, 1104
-- MAKE_CRAIGS_CAR_A_BIT_STRONGER, 1107 ENABLE_PLAYER_CONTROL_CAMERA, 1110
-- GET_DEBUG_CAMERA_FRONT_VECTOR, 1111 IS_PLAYER_TARGETTING_ANY_CHAR, 1113
-- IS_PLAYER_TARGETTING_OBJECT, 1119 PLACE_OBJECT_RELATIVE_TO_OBJECT, 1122/
-- 1123 the two closest-car-node-with-heading commands, 1131
-- GET_RANDOM_COP_IN_ZONE, 1145/1146 SET_CAR_HANDBRAKE_TURN_RIGHT and
-- SET_CAR_HANDBRAKE_STOP, 1148/1149 LOCATE_SNIPER_BULLET_2D/3D, 1152
-- IS_CHAR_LYING_DOWN, 1159/1160 REPLAY and IS_REPLAY_PLAYING, 1170/1171
-- HAS_CHAR_GOT_WEAPON and IS_PLAYER_FACING_CHAR, 1176..1180
-- SET_CAR_DRIVE_STRAIGHT_AHEAD, SET_CAR_WAIT, IS_PLAYER_STANDING_ON_A_VEHICLE,
-- IS_PLAYER_FOOT_DOWN and IS_CHAR_FOOT_DOWN, and 1185
-- GET_OBJECT_DISTANCE_ALONG_PATH.
--
-- 1100 IS_CHAR_ON_FOOT is in that group for a second reason: its case is
-- written, but in ProcessCommands1000To1099 (src/control/Script6.cpp:711),
-- one function short of where the command number sends it. The 1100..1199
-- switch has no case for it, so the answer today is "no" and the case that
-- was written never runs. utils/dead_opcodes.py looks for the label and so
-- does not list it either. Fixing the C++ is the way to make it true again;
-- there is no body here that would.
--
-- The command is already written somewhere else and is not repeated: 1114
-- TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME (core/cmd.lua, scheduler.stopByName),
-- 1115/1116 DISPLAY_TEXT_WITH_NUMBER and _2_NUMBERS (core/cmd.lua, text), and
-- 1165 IS_ANY_PICKUP_AT_COORDS (core/cmd.lua, pickups.anyAt - the same
-- CPickups::TestForPickupsInBubble with the same 0.5 bubble).

-- MAP_Z_LOW_LIMIT (src/core/World.h). A z at or below the map floor is not a
-- height, it says "the ground here": the 2D area's highlight passes it on,
-- which is what the body did with the same number.
local GROUND_Z = -100.0

-- What a character area command tests is the character's own position, or the
-- car's while he is sitting in one: CPed::InVehicle is bInVehicle with a car to
-- point at, which is what the object API's isInVehicle and getVehicle say.
local function pedPosition(ped)
    if ped:isInVehicle() then
        local car = ped:getVehicle()
        if car ~= nil then
            return car:getPosition()
        end
    end
    return ped:getPosition()
end

-- The box around the object, as a centre and three half widths. A half width
-- is used as it comes, so a negative one answers "no" everywhere: the body
-- subtracts and adds it without putting the pair in order.
local function inBox2D(p, o, dx, dy)
    return o.x - dx <= p.x and o.x + dx >= p.x
        and o.y - dy <= p.y and o.y + dy >= p.y
end

local function inBox3D(p, o, dx, dy, dz)
    return inBox2D(p, o, dx, dy) and o.z - dz <= p.z and o.z + dz >= p.z
end

-- The last argument of the six below is the byte code's debug flag. In the
-- body it does two things: it asks the script debugger to highlight the area,
-- and with CTheScripts::DbgFlag on it draws the box. The highlight is
-- script.highlightArea, the same CTheScripts::HighlightImportantArea call; its
-- id is what tells two areas apart, and the byte code passed the script's own
-- address for it, so the command number is used here and no two areas share
-- one.
-- The DbgFlag box is engine drawing with no Lua entry point (game.setDebugDraw
-- sets the flag and nothing draws with it), so that half is not carried over.
local function highlightArea(id, debug, o, dx, dy, z)
    if debug ~= 0 then
        script.highlightArea(id, o.x - dx, o.y - dy, o.x + dx, o.y + dy, z)
    end
end

-- 1138 LOCATE_CHAR_ANY_MEANS_OBJECT_2D: whether the character is inside the
-- box around the object, in a car or on foot. The highlight is drawn whether
-- the answer is yes or no, as the body does it after the flag is set.
function cmd.LOCATE_CHAR_ANY_MEANS_OBJECT_2D(handle, object, dx, dy, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox2D(pedPosition(ped), o, dx, dy)
    highlightArea(1138, debug, o, dx, dy, GROUND_Z)
    return inside
end
cmd.ported.LOCATE_CHAR_ANY_MEANS_OBJECT_2D = true

-- 1139 LOCATE_CHAR_ON_FOOT_OBJECT_2D: the same box, and on top of it that the
-- character is not in a car.
function cmd.LOCATE_CHAR_ON_FOOT_OBJECT_2D(handle, object, dx, dy, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox2D(pedPosition(ped), o, dx, dy)
    highlightArea(1139, debug, o, dx, dy, GROUND_Z)
    if not inside then
        return false
    end
    return not ped:isInVehicle()
end
cmd.ported.LOCATE_CHAR_ON_FOOT_OBJECT_2D = true

-- 1140 LOCATE_CHAR_IN_CAR_OBJECT_2D: and that he is in one.
function cmd.LOCATE_CHAR_IN_CAR_OBJECT_2D(handle, object, dx, dy, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox2D(pedPosition(ped), o, dx, dy)
    highlightArea(1140, debug, o, dx, dy, GROUND_Z)
    if not inside then
        return false
    end
    return ped:isInVehicle()
end
cmd.ported.LOCATE_CHAR_IN_CAR_OBJECT_2D = true

-- 1141..1143 the three 3D forms: the same box with a half height, and the
-- highlight stands on the object's own z instead of the map floor.
function cmd.LOCATE_CHAR_ANY_MEANS_OBJECT_3D(handle, object, dx, dy, dz, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox3D(pedPosition(ped), o, dx, dy, dz)
    highlightArea(1141, debug, o, dx, dy, o.z)
    return inside
end
cmd.ported.LOCATE_CHAR_ANY_MEANS_OBJECT_3D = true

function cmd.LOCATE_CHAR_ON_FOOT_OBJECT_3D(handle, object, dx, dy, dz, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox3D(pedPosition(ped), o, dx, dy, dz)
    highlightArea(1142, debug, o, dx, dy, o.z)
    if not inside then
        return false
    end
    return not ped:isInVehicle()
end
cmd.ported.LOCATE_CHAR_ON_FOOT_OBJECT_3D = true

function cmd.LOCATE_CHAR_IN_CAR_OBJECT_3D(handle, object, dx, dy, dz, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox3D(pedPosition(ped), o, dx, dy, dz)
    highlightArea(1143, debug, o, dx, dy, o.z)
    if not inside then
        return false
    end
    return ped:isInVehicle()
end
cmd.ported.LOCATE_CHAR_IN_CAR_OBJECT_3D = true

-- 1133 GET_DRIVER_OF_CAR: the character in the driver's seat, as the handle
-- the command stored, or -1 for a car nobody drives. car:driver is the same
-- field (pDriver) and game.handle is the same pool index the body wrote.
function cmd.GET_DRIVER_OF_CAR(handle)
    local driver = game.vehicle(handle):driver()
    if driver == nil then
        return -1
    end
    return game.handle(driver)
end
cmd.ported.GET_DRIVER_OF_CAR = true

-- 1158 IS_PC_VERSION: the build is the PC one, and the body says so and
-- nothing else. A script asks it to choose between the platforms' branches;
-- the answer is a constant, the way ARE_MEASUREMENTS_IN_METRES is.
function cmd.IS_PC_VERSION()
    return true
end
cmd.ported.IS_PC_VERSION = true

-- 1173 GET_POSITION_OF_ANALOGUE_STICKS: the four axes of the pad the argument
-- names, in the order the command stored them. input.getPadState reads the same
-- CPad::NewState fields (keys 0..3: left X and Y, right X and Y).
function cmd.GET_POSITION_OF_ANALOGUE_STICKS(index)
    return input.getPadState(index, 0), input.getPadState(index, 1),
           input.getPadState(index, 2), input.getPadState(index, 3)
end
cmd.ported.GET_POSITION_OF_ANALOGUE_STICKS = true

return true
