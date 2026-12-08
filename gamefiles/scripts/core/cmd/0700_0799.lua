-- Cmd: opcodes 700..799, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0700_0799.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- Written out here: the six commands of the block whose whole effect is a call
-- the Lua API already has, or one number the standard library answers.
--
--   748 RESTORE_CAMERA_JUMPCUT  playback.restoreJumpcut, the same camera call
--   759 SIN, 760 COS            degrees through math.rad and math.sin/math.cos
--   768 PRINT_WITH_3_NUMBERS    messages.printWithNumber, which is the
--   771 PRINT_WITH_4_NUMBERS    AddMessageWithNumber the opcode called, with
--   777 PRINT_WITH_6_NUMBERS    -1 in the number slots the message has none
--                               for
--
-- What is still a module call, and why.
--
-- A question about a field of an entity or of the player that no Lua binding
-- reads. The C++ body is one comparison and the module method is that same
-- body, so there is nothing to move until the getter exists:
-- 704 IS_CAR_IN_WATER (bIsInWater), 735 IS_PLAYER_IN_TAXI (CVehicle::IsTaxi,
-- and it wants the player's ped by index, which Lua only reaches as the player
-- in focus), 736 IS_PLAYER_SHOOTING and 737 IS_CHAR_SHOOTING (bIsShooting),
-- 726/727 the two *_SHOOTING_IN_AREA (bIsShooting plus CPed::IsWithinArea),
-- 728/729 IS_CURRENT_*_WEAPON (GetWeapon()->m_eWeaponType), 739
-- SET_CHAR_ACCURACY (m_wepAccuracy), 794 SET_CHAR_RUNNING (bIsRunning), 755
-- IS_CHAR_MODEL (GetModelIndex), 798/799 HAS_CHAR/CAR_BEEN_DAMAGED_BY_WEAPON
-- (m_lastWepDam and m_nLastWeaponDamage, and the ANYMELEE/ANYWEAPON forms go
-- through CRunningScript::CheckDamagedWeaponType, a switch over every weapon
-- type), 750 SET_COLLECTABLE1_TOTAL (CPlayerInfo::m_nTotalPackages).
--
-- A number the engine keeps and Lua does not: 781 PLAYER_MADE_PROGRESS and 782
-- SET_PROGRESS_TOTAL (CStats::ProgressMade, TotalProgressInGame and the
-- german-game -2), 783..787 the REGISTER_JUMP_* (each a Max against a stored
-- maximum), 788/789 the unique jump counters, 790/791 the taxi counters and
-- 792/793 REGISTER_MISSION_GIVEN/PASSED (MissionsGiven, LastMissionPassedName,
-- LastMissionPassedTime and CGameLogic::RemoveShortCutDropOffPointForMission).
--
-- Engine work with no Lua entry point: 705/706 GET_CLOSEST_CHAR/CAR_NODE (the
-- path node table), 707 CAR_GOTO_COORDINATES_ACCURATE (the road system join
-- and the autopilot mission), 724 BOAT_GOTO_COORDS, 725 BOAT_STOP and 732
-- SET_BOAT_CRUISE_SPEED (the boat autopilot and CWaterLevel), 715..717
-- IS_*_ON_SCREEN (TheCamera.IsSphereVisible on the bound sphere), 719
-- GET_GROUND_Z_FOR_3D_COORD (world.groundZ is CWorld::FindGroundZForCoord,
-- the 2D answer, which is a different z under a bridge), 720..722 and 795 the
-- script fires (CFireManager), 734 GET_RANDOM_CHAR_IN_ZONE (the ped pool
-- sweep), 740 GET_CAR_SPEED (CPhysical::GetSpeed, which adds
-- m_vecMoveFriction to the move speed vehicle:getSpeed returns, times
-- GAME_SPEED_TO_METERS_PER_SECOND = 50), 761/762 GET_CAR_FORWARD_X/Y (the
-- car's forward divided by its own 2D length: reconstructing it from the
-- heading would answer a number where the opcode divides by zero), 763
-- CHANGE_GARAGE_TYPE, 749
-- CREATE_COLLECTABLE1 (pickups.create sends its model through
-- CModelRegistry::ForScript, and MI_COLLECTABLE1 is the runtime variable, not
-- an id a script passes), 756 LOAD_SPECIAL_MODEL
-- (CStreaming::RequestSpecialModel into a scripted slot), and 741..747 with
-- 757/758 the cutscene group: core/cutscene.lua is the Lua side of exactly
-- these names and calls them, so the engine body is what has to stay under it.
--
-- 766 PRINT_WITH_2_NUMBERS_NOW is live, but it is AddMessageJumpQWithNumber
-- and messages has no jump variant that takes numbers (only printWithNumber,
-- printBigWithNumber and the two plain jumps), so it stays a module call.
--
-- The command's case in the C++ switch is commented out, so a release build
-- runs an unchanged nothing through the default branch. An empty Lua function
-- would make that nothing permanent, so those keep the generated wrapper: 700
-- HAS_CAR_BEEN_TAKEN_TO_GARAGE, 701..703 SET_SWAT/FBI/ARMY_REQUIRED, 708..714
-- and 730/731 the pacman group, 723 SET_COMEDY_CONTROLS, 733
-- GET_RANDOM_CHAR_IN_AREA, 751/752 IS_PROJECTILE_IN_AREA and
-- DESTROY_PROJECTILES_IN_AREA, 753/754 DROP_MINE and DROP_NAUTICAL_MINE, 764
-- ACTIVATE_CRUSHER_CRANE, 765 PRINT_WITH_2_NUMBERS, 767, 769/770, 772/773,
-- 774..776 and 778/779 the rest of the PRINT_WITH_N_NUMBERS family, 780
-- SET_CHAR_OBJ_FOLLOW_CHAR_IN_FORMATION and 796/797 IS_FIRST/SECOND_CAR_COLOUR.
--
-- 718 GOSUB_FILE has no case at all: it jumps inside the byte code, which a
-- Lua script does not have, so there is nothing to write for it.
--
-- 738 CREATE_MONEY_PICKUP is written in core/cmd.lua, so it is not repeated
-- here.

-- 748 RESTORE_CAMERA_JUMPCUT: the camera back where the player's own one
-- would be, without the cut the scripted one left. playback is that call.
function cmd.RESTORE_CAMERA_JUMPCUT()
    playback.restoreJumpcut()
end
cmd.ported.RESTORE_CAMERA_JUMPCUT = true

-- 740 GET_CAR_SPEED: CPhysical::GetSpeed plus the move friction, in metres per
-- second. The generated name for it is vehicles.getSpeed, which is already the
-- car's velocity vector, so the command is getSpeedMps on the module and the
-- name is pointed at it here.
function cmd.GET_CAR_SPEED(handle)
    return vehicles.getSpeedMps(handle)
end
cmd.ported.GET_CAR_SPEED = true

-- 759 SIN / 760 COS: the opcode is Sin(DEGTORAD(x)) and Cos(DEGTORAD(x)), and
-- Sin/Cos are sinf/cosf (src/math/maths.h), so the answer here is a double
-- rather than a float - the one difference, the same one SQRT has in the
-- block before this.
function cmd.SIN(degrees)
    return math.sin(math.rad(degrees))
end
cmd.ported.SIN = true

function cmd.COS(degrees)
    return math.cos(math.rad(degrees))
end
cmd.ported.COS = true

-- 768 PRINT_WITH_3_NUMBERS: a message with three numbers in it. The opcode's
-- arguments are the key, then the numbers, then how long it stays and its
-- position, and messages takes the time and the position first. The numbers
-- it does not use are -1 in the C++ call, not the 0 a call that leaves them
-- out would give, which is what PRINT_WITH_2_NUMBERS_BIG in the next block
-- does too.
function cmd.PRINT_WITH_3_NUMBERS(key, first, second, third, time, pos)
    messages.printWithNumber(key, time, pos, first, second, third, -1, -1, -1)
end
cmd.ported.PRINT_WITH_3_NUMBERS = true

-- 771 PRINT_WITH_4_NUMBERS: the same call with four numbers and two -1s.
function cmd.PRINT_WITH_4_NUMBERS(key, first, second, third, fourth, time, pos)
    messages.printWithNumber(key, time, pos, first, second, third, fourth, -1, -1)
end
cmd.ported.PRINT_WITH_4_NUMBERS = true

-- 777 PRINT_WITH_6_NUMBERS: the one that fills all six.
function cmd.PRINT_WITH_6_NUMBERS(key, first, second, third, fourth, fifth, sixth, time, pos)
    messages.printWithNumber(key, time, pos, first, second, third, fourth, fifth, sixth)
end
cmd.ported.PRINT_WITH_6_NUMBERS = true

return true
