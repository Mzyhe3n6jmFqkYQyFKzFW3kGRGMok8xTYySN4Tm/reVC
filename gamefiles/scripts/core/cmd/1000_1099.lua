-- Cmd: opcodes 1000..1099, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/1000_1099.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- Most of this block stays a module call, because its body in
-- src/control/Script6.cpp reaches for state the Lua API has no method for
-- yet: a ped's own state (IsPedInControl, PED_DRIVING), the pad, the
-- particle system, a car's or an object's matrix, the phone, the RC buggy,
-- the credits. What is left is bookkeeping Lua can write itself.
--
-- A few of the names in this block have no body at all: their case is
-- commented out in src/control/Script6.cpp (FLASH_RADAR_BLIP, MAKE_PLAYER_SAFE,
-- INCREASE_CHAR_MONEY, WARP_CHAR_INTO_CAR_AS_PASSENGER, the two fade-in
-- flags, ...), or missing from it (IS_CAR_DOOR_CLOSED, LOAD_AND_LAUNCH_MISSION,
-- LOAD_AND_LAUNCH_MISSION_INTERNAL). Called, they fall through to the switch's
-- default and do nothing; the generated wrapper is left as it is rather than
-- written out as a no-op that would claim a body the engine does not have.

-- The text clears. CLEAR_PRINTS (cmd.lua) empties the lot; this one only
-- takes the small messages, which is the engine's own split of them.
function cmd.CLEAR_SMALL_PRINTS()
    messages.clearSmall()
end
cmd.ported.CLEAR_SMALL_PRINTS = true

-- The two colours the car was painted. The byte code wrote them into two
-- result slots; the car already carries both, so they come out together.
function cmd.GET_CAR_COLOURS(handle)
    return game.vehicle(handle):getColour()
end
cmd.ported.GET_CAR_COLOURS = true

-- The model the car carries. It is the engine's model index, the same number
-- the opcode stored, and the script's own id was resolved when it was made.
function cmd.GET_CAR_MODEL(handle)
    return game.vehicle(handle):model()
end
cmd.ported.GET_CAR_MODEL = true

-- The measurements switch, and the two conversions behind it. The answers
-- follow src/core/config.h, which defines USE_MEASUREMENTS_IN_METERS and
-- USE_PRECISE_MEASUREMENT_CONVERTION for this build: metres, and the precise
-- constants of src/control/Script.h (METERS_IN_FOOT 0.3048f, FEET_IN_METER
-- 3.28084f, not the older 0.3 and 3.33).
local METRES_IN_FOOT = 0.3048
local FEET_IN_METRE = 3.28084

function cmd.ARE_MEASUREMENTS_IN_METRES()
    return true
end
cmd.ported.ARE_MEASUREMENTS_IN_METRES = true

function cmd.CONVERT_METRES_TO_FEET(metres)
    return metres / METRES_IN_FOOT
end
cmd.ported.CONVERT_METRES_TO_FEET = true

-- The integer form is the same product, stored back into an int: it truncates
-- towards zero, which math.modf does and math.floor would only do above zero.
function cmd.CONVERT_METRES_TO_FEET_INT(metres)
    return (math.modf(metres * FEET_IN_METRE))
end
cmd.ported.CONVERT_METRES_TO_FEET_INT = true

return true
