-- Cmd: opcodes 600..699, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0600_0699.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- Written out here: the two commands of the block whose whole body is a call
-- the Lua API already has.
--
--   676 SWITCH_WIDESCREEN                 playback.widescreen
--   680 ADD_SPRITE_BLIP_FOR_CONTACT_POINT  radar.addCoord at the ground height,
--                                         then the radar sprite
--
-- 681 ADD_SPRITE_BLIP_FOR_COORD is the same shape and is already written in
-- core/cmd.lua, so it is not repeated here.
--
-- What is still a module call, and why.
--
-- A field on an entity that no Lua binding writes. The C++ body is one
-- assignment and the module method is that same body, so there is nothing to
-- move until the setter exists:
--
--   658 SET_CHAR_HEED_THREATS and 659 SET_PLAYER_HEED_THREATS
--       (CPed::bRespondsToThreats; the player form also needs player N's ped,
--       and the API only reaches the player's ped through game.player())
--   682 SET_CHAR_ONLY_DAMAGED_BY_PLAYER and 683 SET_CAR_ONLY_DAMAGED_BY_PLAYER
--       (bOnlyDamagedByPlayer)
--   684 SET_CHAR_PROOFS and 685 SET_CAR_PROOFS (the five b*Proof flags, one
--       command each)
--   661 SET_CAN_RESPRAY_CAR (CAutomobile::bFixedColour, and the flag is the
--       opposite of the argument: a 0 means the car can be resprayed)
--
-- Engine state with no Lua entry point:
--
--   660 GET_CONTROLLER_MODE: the pad's mode, a CPad field.
--   663 UNLOAD_SPECIAL_CHARACTER: CStreaming::SetMissionDoesntRequireSpecialChar
--       with the argument one lower. streaming.release releases a model, not an
--       entry of the special character list.
--   664 RESET_NUM_OF_MODELS_KILLED_BY_PLAYER and
--   665 GET_NUM_OF_MODELS_KILLED_BY_PLAYER: CDarkel's per-model tally.
--   668 CREATE_OBJECT_NO_OFFSET: objects.create is the other create, the one
--       that adds the model's centre-of-mass offset to the z. This command is
--       the same create without it - it is how a script puts an object exactly
--       where it says - and nothing in the object API places an object at the
--       coordinate it is given.
--   672 IS_PLAYER_STOPPED: CTheScripts::IsPlayerStopped, the ped's move state,
--       standing and run-stop animations - the same test the 400s block left on
--       the engine side for the player area commands.
--
-- The ten IS_PLAYER_*_ANGLED_AREA_* (686..697): the rotated box is arithmetic,
-- but the "on foot", "in a car" and "stopped" forms ask about player N's ped.
-- Lua reaches the ped in focus (game.player()) and player N's position
-- (player.coords), not player N's ped, so the 400s block left the ten plain
-- IS_PLAYER_* area tests for exactly this reason.
--
-- The command already does nothing in the engine. The collective opcodes
-- (600..657 and 671) are inside #ifdef GTA_SCRIPT_COLLECTIVE, which
-- src/control/Script.h leaves undefined - 600 listed in ProcessCommands500To599
-- and the rest in this block's - and the cases of 662 IS_TAXI,
-- 666 ACTIVATE_GARAGE, 667 SWITCH_TAXI_TIMER, 669 IS_BOAT,
-- 670 SET_CHAR_OBJ_GOTO_AREA_ANY_MEANS, 673 IS_CHAR_STOPPED, 674 MESSAGE_WAIT,
-- 675 ADD_PARTICLE_EFFECT, 677..679 ADD_SPRITE_BLIP_FOR_CAR, _CHAR and _OBJECT,
-- 698 DEACTIVATE_GARAGE and 699 GET_NUMBER_OF_CARS_COLLECTED_BY_GARAGE are
-- commented out, so they fall through to script_assert(0) and a release build
-- runs an unchanged nothing. An empty Lua function would make that nothing
-- permanent, so they keep the generated wrapper. (The three sprite blips above
-- are a line each through radar.addEntity and radar.sprite whenever somebody
-- decides they should work; as it stands the engine has no behaviour of theirs
-- to copy, and the copies would be new behaviour, not a port.)

-- MAP_Z_LOW_LIMIT: a z at or below the map floor is not a height, it says "the
-- ground here", the same -100.0 the blip bodies in core/cmd.lua and
-- core/cmd/0300_0399.lua test for.
local GROUND_Z = -100.0

local function atGround(x, y, z)
    if z <= GROUND_Z then
        return game.world.groundZ(x, y)
    end
    return z
end

-- 676 SWITCH_WIDESCREEN: the two bars on or off, which is playback's own call.
-- The argument arrives as 0 or 1, and a number is true to Lua whatever it is
-- (lua_toboolean(0) is true), so the comparison has to be here.
function cmd.SWITCH_WIDESCREEN(on)
    playback.widescreen(on ~= 0)
end
cmd.ported.SWITCH_WIDESCREEN = true

-- 680 ADD_SPRITE_BLIP_FOR_CONTACT_POINT: the contact blip at the ground height,
-- carrying the radar sprite the command names. The colour the body hands
-- SetCoordBlip (2) is dropped by the engine: SetCoordBlip stores
-- RADAR_TRACE_MAGENTA whatever it is given, so radar.addCoord's own colour is
-- the same blip. The command does not change the blip's scale, unlike
-- ADD_BLIP_FOR_CONTACT_POINT in the 300s block.
function cmd.ADD_SPRITE_BLIP_FOR_CONTACT_POINT(x, y, z, sprite)
    local blip = radar.addCoord(x, y, atGround(x, y, z), radar.contact, radar.both)
    if sprite ~= nil then
        radar.sprite(blip, sprite)
    end
    return blip
end
cmd.ported.ADD_SPRITE_BLIP_FOR_CONTACT_POINT = true

return true
