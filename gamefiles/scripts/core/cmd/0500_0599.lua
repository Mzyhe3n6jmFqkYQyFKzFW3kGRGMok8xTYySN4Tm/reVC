-- Cmd: opcodes 500..599, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0500_0599.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- What is still a module call is the rest of the block, for one of three
-- reasons.
--
-- The command is a question about engine state Lua cannot reach, so the module
-- method (which is the C++ body) is the only way to ask: IS_CAR_IN_AIR_PROPER
-- (m_nCollisionRecords), GET_PLAYER_CHAR, CANCEL_OVERRIDE_RESTART,
-- SET_POLICE_IGNORE_PLAYER, START_KILL_FRENZY, READ_KILL_FRENZY_STATUS, the
-- twelve LOCATE_*_CAR_* (the engine's own search around a car),
-- GENERATE_RANDOM_FLOAT_IN_RANGE and GENERATE_RANDOM_INT_IN_RANGE (CGeneral's
-- stream, its float arithmetic and MYRAND_MAX+1, which is a build-time
-- constant), LOCK_CAR_DOORS (m_nDoorLock, not the object API's locked flag),
-- EXPLODE_CAR, ADD_EXPLOSION (and its SIMPLER_MISSIONS branch), the three
-- TURN_*_TO_FACE_* (CGeneral::GetATanOfXY is an approximation table, not
-- atan2), SET_CHAR_OBJ_GOTO_COORD_ON_FOOT, SET_CHAR_OBJ_RUN_TO_COORD,
-- SET_TAXI_LIGHTS, SET_GARAGE, SET_TARGET_CAR_FOR_MISSION_GARAGE,
-- IS_CAR_IN_MISSION_GARAGE, APPLY_BRAKES_TO_PLAYERS_CAR (a pad field),
-- SET_PLAYER_HEALTH and GET_PLAYER_HEALTH (the player's own ped and its maximum
-- health), SWITCH_PED_ROADS_ON, SWITCH_PED_ROADS_OFF, the CHAR_LOOK and
-- STOP_LOOKING family, SET_GANG_PED_MODELS, SET_GANG_CAR_MODEL,
-- SET_GANG_WEAPONS, LOAD_SPECIAL_CHARACTER, HAS_SPECIAL_CHARACTER_LOADED,
-- IS_PLAYER_IN_REMOTE_MODE, SET_CHAR_PERSONALITY, SET_CUTSCENE_OFFSET,
-- SET_ANIM_GROUP_FOR_CHAR, GRAB_PHONE, TURN_PHONE_OFF, DRAW_CORONA, DRAW_LIGHT
-- and IS_PLAYER_PLAYING.
--
-- The command's case in the C++ switch is commented out, so it already does
-- nothing through the default branch and a Lua body would have to invent
-- behaviour: ADD_PAGER_MESSAGE_WITH_NUMBER, PRINT_WITH_NUMBER_BIG_Q,
-- SET_GARAGE_WITH_CAR_MODEL, SET_FREE_BOMBS, SET_POWERPOINT,
-- SET_ALL_TAXI_LIGHTS, IS_CAR_ARMED_WITH_ANY_BOMB, IS_CAR_ARMED_WITH_BOMB,
-- SET_CHAR_OBJ_GOTO_COORD_IN_CAR, SET_CHAR_OBJ_RUN_TO_AREA,
-- IS_PLAYER_TOUCHING_OBJECT_ON_FOOT, IS_CHAR_TOUCHING_OBJECT_ON_FOOT,
-- FLASH_CAR, FLASH_CHAR, FLASH_OBJECT, SWITCH_HELICOPTER, SET_GANG_ATTITUDE,
-- SET_GANG_GANG_ATTITUDE, SET_GANG_PLAYER_ATTITUDE, SET_ANIM_GROUP_FOR_PLAYER,
-- SET_REPEATED_PHONE_MESSAGE, SET_PHONE_MESSAGE, HAS_PHONE_DISPLAYED_MESSAGE,
-- STORE_WEATHER, RESTORE_WEATHER and RESTART_CRITICAL_MISSION.
--
-- The command is already written in core/cmd.lua, so it is not repeated here:
-- REQUEST_MODEL, HAS_MODEL_LOADED, MARK_MODEL_AS_NO_LONGER_NEEDED,
-- CREATE_PICKUP, HAS_PICKUP_BEEN_COLLECTED, REMOVE_PICKUP, SET_CHAR_HEALTH,
-- SET_CAR_HEALTH, GET_CHAR_HEALTH, GET_CAR_HEALTH, STORE_CLOCK and
-- RESTORE_CLOCK.

-- 501 IS_CAR_UPSIDEDOWN: the car's own up vector, which is the one the C++ read.
-- A handle that no longer names a car raises a Lua error here, where the
-- opcode's script_assert fired on it; every object call in cmd has that shape.
function cmd.IS_CAR_UPSIDEDOWN(handle)
    return game.vehicle(handle):getUp().z <= -0.97
end
cmd.ported.IS_CAR_UPSIDEDOWN = true

-- 508 SQRT: the opcode was sqrtf of one float. It is the math library's own
-- call, so the answer is a double rather than a float (the one difference) and a
-- negative input is NaN in both.
function cmd.SQRT(value)
    return math.sqrt(value)
end
cmd.ported.SQRT = true

-- 526 IS_CAR_UPRIGHT: the same up vector, the other side of zero.
function cmd.IS_CAR_UPRIGHT(handle)
    return game.vehicle(handle):getUp().z >= 0.0
end
cmd.ported.IS_CAR_UPRIGHT = true

-- 536 PRINT_BIG_Q: a big message that replaces the one showing. The opcode
-- hands the engine its style one lower, which is why the -1 is here and not in
-- messages; PRINT_BIG does the same in core/cmd.lua.
function cmd.PRINT_BIG_Q(key, time, style)
    messages.printBigJump(key, time, style - 1)
end
cmd.ported.PRINT_BIG_Q = true

-- 554 CHANGE_CAR_COLOUR: both colours at once, through the object API. The
-- opcode only printed a warning for a value of 256 or more and then stored the
-- byte, which is what the setter's cast does too.
function cmd.CHANGE_CAR_COLOUR(handle, first, second)
    game.vehicle(handle):setColour(first, second)
end
cmd.ported.CHANGE_CAR_COLOUR = true

return true
