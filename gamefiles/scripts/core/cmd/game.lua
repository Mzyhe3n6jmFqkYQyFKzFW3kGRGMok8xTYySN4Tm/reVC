-- Cmd: the game commands, written by hand.
--
-- A function here takes the name over from the opcode table in
-- core/cmd/builtin.lua and is loaded after it.

local common = require("core.cmd.common")
local degrees = common.degrees
local vars = require("core.vars")
local timers = require("core.timers")

-- The player. The first number is the player index, the way the opcodes take
-- it; everything else follows it.
function cmd.ALTER_WANTED_LEVEL(index, level)
    player.setWanted(index, level)
end

function cmd.ALTER_WANTED_LEVEL_NO_DROP(index, level)
    player.setWantedNoDrop(index, level)
end

function cmd.CLEAR_WANTED_LEVEL(index)
    player.clearWanted(index)
end

function cmd.IS_WANTED_LEVEL_GREATER(index, level)
    return player.wanted(index) > level
end

-- 152 GENERATE_RANDOM_FLOAT: three draws thrown away and a fourth scaled to
-- 0..1, which is exactly the engine's own float draw (game.randomFloat), so the
-- command reads from the same stream the byte code did. The C++ case is gone
-- with the byte code pointer; this is its FIX_BUGS body.
function cmd.GENERATE_RANDOM_FLOAT()
    return game.randomFloat()
end

-- 449 STORE_WANTED_LEVEL: the player's wanted level, which player.wanted reads
-- from the same CPlayerPed::m_pWanted the command did.
function cmd.STORE_WANTED_LEVEL(index)
    return player.wanted(index)
end

-- 508 SQRT: the opcode was sqrtf of one float. It is the math library's own
-- call, so the answer is a double rather than a float (the one difference) and a
-- negative input is NaN in both.
function cmd.SQRT(value)
    return math.sqrt(value)
end

-- 759 SIN / 760 COS: the opcode is Sin(DEGTORAD(x)) and Cos(DEGTORAD(x)), and
-- Sin/Cos are sinf/cosf (src/math/maths.h), so the answer here is a double
-- rather than a float - the one difference, the same one SQRT has in the
-- block before this.
function cmd.SIN(degrees)
    return math.sin(math.rad(degrees))
end

function cmd.COS(degrees)
    return math.cos(math.rad(degrees))
end

-- Written out here: the two commands of the block whose whole body is
-- arithmetic on their arguments and nothing else.
--
--   1290 GET_DISTANCE_BETWEEN_COORDS_2D   length of the 2D difference
--   1291 GET_DISTANCE_BETWEEN_COORDS_3D   length of the 3D difference
--
-- What is still a module call, and why.
--
-- A field on an entity that no Lua binding writes. The C++ body is one
-- assignment and the module method is that same body, so there is nothing to
-- move until the setter exists:
--
--   1209 GET_CHAR_WEAPON_IN_SLOT (CPed::GetWeapon, three results: the weapon
--        type, its total ammo and the pickup model for it)
--   1214 MARK_CAR_AS_CONVOY_CAR (bPartOfConvoy)
--   1240 FREEZE_CHAR_POSITION (bIsFrozen)
--   1241 SET_CHAR_DROWNS_IN_WATER (bDrownsInWater)
--   1242 SET_OBJECT_RECORDS_COLLISIONS and 1243 HAS_OBJECT_COLLIDED_WITH_ANYTHING
--        (bUseCollisionRecords and m_nCollisionRecords; objects has create,
--        remove and list only)
--   1248 SET_HELI_STABILISER (bHeliMinimumTilt)
--   1249 SET_CAR_STRAIGHT_LINE_DISTANCE (AutoPilot.m_nSwitchDistance)
--   1256 IS_OBJECT_IN_WATER (bIsInWater)
--   1260 SET_CHAR_CROUCH (bCrouchWhenShooting, then SetDuck or ClearDuck)
--   1265..1267 IS_CHAR/CAR/OBJECT_WAITING_FOR_WORLD_COLLISION
--        (bIsStaticWaitingForCollision)
--   1270 SET_CHAR_AS_PLAYER_FRIEND (bIsPlayerFriend, from the body's third
--        argument, not its second)
--   1295 SORT_OUT_OBJECT_COLLISION_WITH_CAR (m_pCollidingEntity)
--
-- A question about a ped's objective state machine, which the ped API does not
-- expose: 1219 SET_CHAR_OBJ_WALK_TO_CHAR, 1223 SET_CHAR_OBJ_AIM_GUN_AT_CHAR,
-- 1283 SET_CHAR_OBJ_SPRINT_TO_COORD, 1294 IS_CHAR_LEAVING_VEHICLE_TO_DIE and
-- 1280 IS_CHAR_OBJ_NO_OBJ. Each is one SetObjective with the
-- bScriptObjectiveCompleted reset in front of it, or a read of m_objective and
-- m_prevObjective; the object API has neither.
--
-- A player's own state, which the player module reaches only for the five
-- things it writes: 1215 RESET_HAVOC_CAUSED_BY_PLAYER and 1216
-- GET_HAVOC_CAUSED_BY_PLAYER (m_nHavocLevel), 1282 SET_PLAYER_CAN_DO_DRIVE_BY
-- (m_bDriveByAllowed), 1277 GET_WHEELIE_STATS (the three wheelie and stoppie
-- tallies with their distances, six results, and the reset) and 1281
-- IS_PLAYER_WEARING (the name of the model the player's ped wears, and a ped
-- has no model getter). 1226 IS_PLAYER_IN_FLYING_VEHICLE is not that either:
-- it asks the car's appearance, and vehicle.kind only says car, bike or boat,
-- so a heli and a plane both read as cars.
--
-- Engine subsystems with no Lua entry point: 1210 GET_CLOSEST_STRAIGHT_ROAD and
-- 1236 GET_NTH_CLOSEST_CAR_NODE (ThePaths), 1217 CREATE_SCRIPT_ROADBLOCK and
-- 1218 CLEAR_ALL_SCRIPT_ROADBLOCKS (CRoadBlocks), 1221
-- GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS (Multiply3x3 with the ped's whole
-- matrix; the heading the ped API reads back is GetForward().Heading(), which
-- is not that matrix to the last bit, and a ped in a car carries the car's),
-- 1222 HAS_CHAR_BEEN_PHOTOGRAPHED (bHasBeenPhotographed, which the command
-- also clears), 1224 SWITCH_SECURITY_CAMERA and 1288 SWITCH_LIFT_CAMERA
-- (CSpecialFX statics), 1233 SET_HELI_ORIENTATION and 1234
-- CLEAR_HELI_ORIENTATION, 1235 PLANE_GOTO_COORDS, 1238 DRAW_WEAPONSHOP_CORONA
-- (CCoronas), 1239 SET_ENABLE_RC_DETONATE_ON_CONTACT (a static CVehicle field,
-- and the flag it writes is the opposite of its argument), 1244
-- REMOVE_RC_BUGGY, 1250 POP_CAR_BOOT, 1289 CLOSE_ALL_CAR_DOORS and 1292
-- POP_CAR_BOOT_USING_PHYSICS (CAutomobile), 1251 SHUT_PLAYER_UP and 1252
-- SET_PLAYER_MOOD (DMAudio), 1253 REQUEST_COLLISION (CColStore), 1254/1255
-- LOCATE_OBJECT_2D and _3D and 1258/1259 IS_OBJECT_IN_AREA_2D and _3D (the
-- object's position, which the object API does not hand out; the 400s block
-- left GET_OBJECT_COORDINATES for the same reason), 1261
-- SET_ZONE_CIVILIAN_CAR_INFO (CTheZones), 1263 HAS_ANIMATION_LOADED
-- (CAnimManager::GetAnimationBlock(key)->isLoaded), 1268
-- SET_CHAR_SHUFFLE_INTO_DRIVERS_SEAT (PedShuffle), 1269 ATTACH_CHAR_TO_OBJECT
-- (AttachPedToEntity), 1273 ADD_SET_PIECE
-- (CSetPieces), 1274 SET_EXTRA_COLOURS and 1275 CLEAR_EXTRA_COLOURS
-- (CTimeCycle, the first one with its index one lower), 1279 BURST_CAR_TYRE (a
-- bike has its tyre 2 and 3 folded onto 0 and 1 first), 1284 CREATE_SWAT_ROPE
-- (CRopes), 1287 SET_CAR_MODEL_COMPONENTS (CVehicleModelInfo), 1297
-- IS_CHAR_WANDER_PATH_CLEAR (CWorld::IsWanderPathClear) and 1299
-- PRINT_HELP_FOREVER (CHud's help line, which messages only has for the
-- mission text).
--
-- The commands whose case in ProcessCommands1200To1299 is commented out, so the
-- engine already did nothing: 1220 IS_PICKUP_IN_ZONE, 1225
-- IS_CHAR_IN_FLYING_VEHICLE, 1227 HAS_SONY_CD_BEEN_READ, 1228
-- GET_NUMBER_OF_SONY_CDS_READ, 1229 ADD_SHORT_RANGE_BLIP_FOR_COORD_OLD, 1230
-- ADD_SHORT_RANGE_BLIP_FOR_COORD, 1237 GET_NTH_CLOSEST_CHAR_NODE, 1245
-- HAS_PHOTOGRAPH_BEEN_TAKEN, 1257 SET_CHAR_OBJ_STEAL_ANY_CAR_EVEN_MISSION_CAR,
-- 1276 CLOSE_CAR_BOOT, 1278 DISARM_CHAR,
-- 1285 SET_FIRST_PERSON_CONTROL_CAMERA, 1286 GET_NEAREST_TYRE_TO_POINT, 1293
-- SET_FIRST_PERSON_WEAPON_CAMERA, 1296 GET_MAX_WANTED_LEVEL and 1298
-- PRINT_HELP_WITH_NUMBER. An empty Lua function would make that nothing
-- permanent, so they keep the generated wrapper.
--
-- 1270..1272, the on-screen counters, are neither: core/cmd/script.lua has
-- them, over core/timers.lua and the timer's own number.
--
-- 1200..1208, SET_LVAR_INT_TO_CONSTANT and the eight comparisons against a
-- constant, have no case in the switch at all, and in a converted script they
-- never reach Cmd: the converter writes them as a Lua assignment or a
-- comparison (utils/scm2lua.py, ASSIGN and COMPARE_NAME). They keep the
-- generated wrapper, which calls the same nothing.
--
-- Already written in core/cmd, so not repeated here: 1212 SET_AREA_VISIBLE,
-- 1231 ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD, 1232 ADD_MONEY_SPENT_ON_CLOTHES,
-- 1246 GET_CHAR_ARMOUR, 1247 SET_CHAR_ARMOUR (whose case here is commented out;
-- peds.setArmour is the hand method that replaces it), 1262 REQUEST_ANIMATION
-- and 1264 REMOVE_ANIMATION.

-- 1290 GET_DISTANCE_BETWEEN_COORDS_2D and 1291 GET_DISTANCE_BETWEEN_COORDS_3D:
-- the length of the vector between the two points, which is the whole body.
-- Vector2D::Magnitude and CVector::Magnitude are Sqrt of the summed squares,
-- and Sqrt is sqrtf, so this is the math library's own sqrt of the same sum: a
-- double rather than a float, which is the one difference (SQRT in the 500s
-- block has the same one). The sum cannot go negative, so there is no NaN the
-- C++ did not have, and a NaN coordinate is NaN in both.
function cmd.GET_DISTANCE_BETWEEN_COORDS_2D(x1, y1, x2, y2)
    local dx, dy = x1 - x2, y1 - y2
    return math.sqrt(dx * dx + dy * dy)
end

function cmd.GET_DISTANCE_BETWEEN_COORDS_3D(x1, y1, z1, x2, y2, z2)
    local dx, dy, dz = x1 - x2, y1 - y2, z1 - z2
    return math.sqrt(dx * dx + dy * dy + dz * dz)
end

-- 1434 IS_AUSTRALIAN_GAME: the case sets the condition to false and has
-- nothing else in it - the comment in it only asks whether there should be a
-- check. A constant is the whole body, the way IS_PC_VERSION is.
function cmd.IS_AUSTRALIAN_GAME()
    return false
end

-- 334 DISPLAY_ONSCREEN_TIMER / DISPLAY_ONSCREEN_TIMER_WITH_STRING: the clock in
-- the corner of the screen, counting down when the second argument is set and up
-- when it is not, showing the number in `variable`.
--
-- The timer owns the number it shows (core/timers.lua, src/control/OnscreenTimer)
-- and the script keeps the number in its variable (core/vars.lua), so the call
-- hands over what the variable holds and the two stay in step from then on: the
-- clock counts in the slot, and a script that reads the slot reads the clock.
-- The string form takes the key of the label.
function cmd.DISPLAY_ONSCREEN_TIMER(variable, countDown)
    timers.displayClock(variable, vars.int(variable), countDown ~= 0, nil)
end

function cmd.DISPLAY_ONSCREEN_TIMER_WITH_STRING(variable, countDown, text)
    timers.displayClock(variable, vars.int(variable), countDown ~= 0, text)
end

-- 335 CLEAR_ONSCREEN_TIMER: the clock showing that variable goes away.
function cmd.CLEAR_ONSCREEN_TIMER(variable)
    timers.clearClock(variable)
end

-- 919 FREEZE_ONSCREEN_TIMER: the engine's one flag for the clock and every
-- counter, so it freezes the lot rather than one timer.
function cmd.FREEZE_ONSCREEN_TIMER(frozen)
    timers.freeze(frozen ~= 0)
end
