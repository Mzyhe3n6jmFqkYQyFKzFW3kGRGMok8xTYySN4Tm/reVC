-- Cmd: opcodes 300..399, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0300_0399.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- What is still a module call in this block, and why:
--
--   * The engine owns the state: the on-screen timer and counter (335..338),
--     the zone tables (339, 341, 349), the car generators (332, 333), the
--     restarts (365..367), the time scale (350), the player's ammo (379), the
--     one-off and looping sounds (397..399). No module method reaches it yet.
--   * The camera that follows a ped or a car (344..346) and the plain
--     TheCamera.Restore (347, which is not playback's restoreJumpcut). The
--     camera's own entry points are not in playback.
--   * 369 GET_PLAYER_HEADING, 370 SET_PLAYER_HEADING and 388
--     IS_PLAYER_HEALTH_GREATER name a player by index, and the only way to a
--     player's ped from Lua is game.player(), which is the player in focus and
--     not player N.
--
-- The rest of the block does nothing at all in the engine: its body in
-- ProcessCommands300To399 is commented out (the ped and car flags, KILL_CHAR,
-- the favourite car and occupation, the proof flags, the trailered car, the
-- spline camera, the touching tests, ...), so the command falls through to
-- script_assert(0) and a release build runs an unchanged nothing. An empty Lua
-- function would make that permanent, so those keep the generated wrapper.

-- MAP_Z_LOW_LIMIT: a z at or below the map floor is not a height, it says "the
-- ground here". The blip commands below ask the world for it; radar itself
-- keeps the coordinate it is given.
local GROUND_Z = -100.0

local function atGround(x, y, z)
    if z <= GROUND_Z then
        return game.world.groundZ(x, y)
    end
    return z
end

-- 312 IS_CAR_MODEL: the car's model index against the id the script named. The
-- command does not convert the id (CREATE_CAR does), so neither does this.
function cmd.IS_CAR_MODEL(handle, model)
    local car = game.vehicle(handle)
    if car == nil then return false end
    return car:model() == model
end
cmd.ported.IS_CAR_MODEL = true

-- 352 SET_FIXED_CAMERA_POSITION: where the camera is, and which way is up.
function cmd.SET_FIXED_CAMERA_POSITION(x, y, z, upX, upY, upZ)
    playback.fixedCamera(x, y, z, upX, upY, upZ)
end
cmd.ported.SET_FIXED_CAMERA_POSITION = true

-- 353 POINT_CAMERA_AT_POINT: the same call, and playback's pointAt already
-- turns a z below the map floor into the ground height.
function cmd.POINT_CAMERA_AT_POINT(x, y, z, style)
    playback.pointAt(x, y, z, style)
end
cmd.ported.POINT_CAMERA_AT_POINT = true

-- The blips. radar takes the blip type and the display the byte code passed,
-- and the sprite slot the old commands carried is dead in the engine's own
-- SetCoordBlip/SetEntityBlip: neither stores it, and a sprite comes from a
-- later sprite opcode. So there is nothing to carry over, and the handle the
-- create returns is what the command stored in its result variable.

-- 354 ADD_BLIP_FOR_CAR_OLD: car, the unused sprite slot, display.
function cmd.ADD_BLIP_FOR_CAR_OLD(handle, sprite, display)
    return radar.addEntity(radar.car, handle, display)
end
cmd.ported.ADD_BLIP_FOR_CAR_OLD = true

-- 355 ADD_BLIP_FOR_CHAR_OLD: char, the unused sprite slot, display.
function cmd.ADD_BLIP_FOR_CHAR_OLD(handle, sprite, display)
    return radar.addEntity(radar.char, handle, display)
end
cmd.ported.ADD_BLIP_FOR_CHAR_OLD = true

-- 360 ADD_BLIP_FOR_COORD_OLD: a coordinate, the unused sprite slot, display.
function cmd.ADD_BLIP_FOR_COORD_OLD(x, y, z, sprite, display)
    return radar.addCoord(x, y, atGround(x, y, z), radar.coord, display)
end
cmd.ported.ADD_BLIP_FOR_COORD_OLD = true

-- 362 SET_FADING_COLOUR: playback is the fade.
function cmd.SET_FADING_COLOUR(r, g, b)
    playback.fadeColour(r, g, b)
end
cmd.ported.SET_FADING_COLOUR = true

-- 363 DO_FADE: the milliseconds are playback's too, which divides by a
-- thousand the way the command did.
function cmd.DO_FADE(ms, inOut)
    playback.fade(ms, inOut)
end
cmd.ported.DO_FADE = true

-- 364 GET_FADING_STATUS: whether a fade is still running.
function cmd.GET_FADING_STATUS()
    return playback.fading()
end
cmd.ported.GET_FADING_STATUS = true

-- 386 DECLARE_MISSION_FLAG_FOR_CONTACT: the engine's body is empty - a
-- contact's brief id is not kept there - so the command does nothing.
function cmd.DECLARE_MISSION_FLAG_FOR_CONTACT()
end
cmd.ported.DECLARE_MISSION_FLAG_FOR_CONTACT = true

-- 389 IS_CHAR_HEALTH_GREATER: the health the character has, not the maximum it
-- was given.
function cmd.IS_CHAR_HEALTH_GREATER(handle, health)
    local ped = game.ped(handle)
    if ped == nil then return false end
    return ped:getHealth() > health
end
cmd.ported.IS_CHAR_HEALTH_GREATER = true

-- 390 IS_CAR_HEALTH_GREATER: the same question about a car.
function cmd.IS_CAR_HEALTH_GREATER(handle, health)
    local car = game.vehicle(handle)
    if car == nil then return false end
    return car:getHealth() > health
end
cmd.ported.IS_CAR_HEALTH_GREATER = true

-- 391 ADD_BLIP_FOR_CAR: a blip that follows the car, at the big size.
function cmd.ADD_BLIP_FOR_CAR(handle)
    local blip = radar.addEntity(radar.car, handle, radar.both)
    radar.scale(blip, 3)
    return blip
end
cmd.ported.ADD_BLIP_FOR_CAR = true

-- 392 ADD_BLIP_FOR_CHAR: the same for a character.
function cmd.ADD_BLIP_FOR_CHAR(handle)
    local blip = radar.addEntity(radar.char, handle, radar.both)
    radar.scale(blip, 3)
    return blip
end
cmd.ported.ADD_BLIP_FOR_CHAR = true

-- 393 ADD_BLIP_FOR_OBJECT: and for an object.
function cmd.ADD_BLIP_FOR_OBJECT(handle)
    local blip = radar.addEntity(radar.object, handle, radar.both)
    radar.scale(blip, 3)
    return blip
end
cmd.ported.ADD_BLIP_FOR_OBJECT = true

-- 394 ADD_BLIP_FOR_CONTACT_POINT: a coordinate blip, at the big size.
function cmd.ADD_BLIP_FOR_CONTACT_POINT(x, y, z)
    local blip = radar.addCoord(x, y, atGround(x, y, z), radar.contact, radar.both)
    radar.scale(blip, 3)
    return blip
end
cmd.ported.ADD_BLIP_FOR_CONTACT_POINT = true

-- 395 ADD_BLIP_FOR_COORD: the same with the plain coordinate blip. This is the
-- whole command - the ground height and the big size included - so it replaces
-- the shorter body core/cmd.lua has for this opcode.
function cmd.ADD_BLIP_FOR_COORD(x, y, z)
    local blip = radar.addCoord(x, y, atGround(x, y, z), radar.coord, radar.both)
    radar.scale(blip, 3)
    return blip
end
cmd.ported.ADD_BLIP_FOR_COORD = true

return true
