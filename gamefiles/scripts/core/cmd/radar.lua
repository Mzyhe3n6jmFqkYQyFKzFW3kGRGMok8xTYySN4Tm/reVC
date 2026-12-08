-- Cmd: the radar commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/radar.lua) and is loaded after it.

local common = require("core.cmd.common")
local blipZ, atGround = common.blipZ, common.atGround

function cmd.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD(x, y, z, sprite)
    local blip = radar.addShortRange(x, y, blipZ(x, y, z), radar.coord, radar.both)
    if sprite ~= nil then
        radar.sprite(blip, sprite)
    end
    return blip
end

function cmd.ADD_SPRITE_BLIP_FOR_COORD(x, y, z, sprite)
    local blip = radar.addCoord(x, y, blipZ(x, y, z), radar.coord, radar.both)
    if sprite ~= nil then
        radar.sprite(blip, sprite)
    end
    return blip
end

function cmd.CHANGE_BLIP_SCALE(blip, scale)
    radar.scale(blip, scale)
end

function cmd.CHANGE_BLIP_COLOUR(blip, colour)
    radar.colour(blip, colour)
end

function cmd.CHANGE_BLIP_DISPLAY(blip, display)
    radar.display(blip, display)
end

function cmd.DIM_BLIP(blip, brightness)
    radar.brightness(blip, brightness)
end

function cmd.REMOVE_BLIP(blip)
    radar.remove(blip)
end

-- The blips. radar takes the blip type and the display the byte code passed,
-- and the sprite slot the old commands carried is dead in the engine's own
-- SetCoordBlip/SetEntityBlip: neither stores it, and a sprite comes from a
-- later sprite opcode. So there is nothing to carry over, and the handle the
-- create returns is what the command stored in its result variable.

-- 354 ADD_BLIP_FOR_CAR_OLD: car, the unused sprite slot, display.
function cmd.ADD_BLIP_FOR_CAR_OLD(handle, sprite, display)
    return radar.addEntity(radar.car, handle, display)
end

-- 355 ADD_BLIP_FOR_CHAR_OLD: char, the unused sprite slot, display.
function cmd.ADD_BLIP_FOR_CHAR_OLD(handle, sprite, display)
    return radar.addEntity(radar.char, handle, display)
end

-- 360 ADD_BLIP_FOR_COORD_OLD: a coordinate, the unused sprite slot, display.
function cmd.ADD_BLIP_FOR_COORD_OLD(x, y, z, sprite, display)
    return radar.addCoord(x, y, atGround(x, y, z), radar.coord, display)
end

-- 391 ADD_BLIP_FOR_CAR: a blip that follows the car, at the big size.
function cmd.ADD_BLIP_FOR_CAR(handle)
    local blip = radar.addEntity(radar.car, handle, radar.both)
    radar.scale(blip, 3)
    return blip
end

-- 392 ADD_BLIP_FOR_CHAR: the same for a character.
function cmd.ADD_BLIP_FOR_CHAR(handle)
    local blip = radar.addEntity(radar.char, handle, radar.both)
    radar.scale(blip, 3)
    return blip
end

-- 393 ADD_BLIP_FOR_OBJECT: and for an object.
function cmd.ADD_BLIP_FOR_OBJECT(handle)
    local blip = radar.addEntity(radar.object, handle, radar.both)
    radar.scale(blip, 3)
    return blip
end

-- 394 ADD_BLIP_FOR_CONTACT_POINT: a coordinate blip, at the big size.
function cmd.ADD_BLIP_FOR_CONTACT_POINT(x, y, z)
    local blip = radar.addCoord(x, y, atGround(x, y, z), radar.contact, radar.both)
    radar.scale(blip, 3)
    return blip
end

-- 395 ADD_BLIP_FOR_COORD: the same with the plain coordinate blip. This is the
-- whole command - the ground height and the big size included - so it replaces
-- the shorter body core/cmd has for this opcode.
function cmd.ADD_BLIP_FOR_COORD(x, y, z)
    local blip = radar.addCoord(x, y, atGround(x, y, z), radar.coord, radar.both)
    radar.scale(blip, 3)
    return blip
end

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

-- 1392 ADD_SHORT_RANGE_SPRITE_BLIP_FOR_CONTACT_POINT: the blip the body made,
-- a coordinate blip shown on the radar and on the map, and then its sprite.
-- It is returned the way the body left it in ScriptParams[0].
function cmd.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_CONTACT_POINT(x, y, z, sprite)
    local blip = radar.addShortRange(x, y, blipZ(x, y, z), radar.coord, radar.both)
    radar.sprite(blip, sprite)
    return blip
end

-- Written out here: the six commands of the block whose whole body the Lua
-- side reaches.
--
--   1434 IS_AUSTRALIAN_GAME        false, which is the whole case
--   1445 DO_2D_RECTANGLES_COLLIDE  two boxes from a centre and a size, and
--                                  four "one is past the other" comparisons
--   1453 DUMMY, 1454 MARK_CUTSCENE_START, 1455 MARK_CUTSCENE_END and 1456
--        CUTSCENE_SCROLL            a `return 0` with nothing in front of it
--
-- The four empty bodies are exact, not gaps: this build has GTA_PC and
-- GTA_MOBILE, so the mobile block of ProcessCommands1400To1499 is compiled in,
-- and those are the cases in it that only `return 0`. DUMMY is the mobile
-- build's "unknown command, takes no parameters"; the three cutscene marks are
-- the same here (core/cutscene.lua says so of each of them).
--
-- What is still a module call, and why.
--
-- A field of a character, a vehicle, an object or the engine that no Lua
-- binding reads or writes. The C++ body is one assignment, one comparison or
-- one engine method with nothing around it, so the module method is that same
-- body and there is nothing to move until the accessor exists:
-- 1401 CLEAR_ALL_CHAR_ANIMS (the ped's own state machine: m_pVehicleAnim,
-- RestartNonPartialAnims, the animation associations, SetPedState and
-- SetMoveState, ClearAimFlag and AddAnimation), 1402
-- SET_MAXIMUM_NUMBER_OF_CARS_IN_GARAGE (CGarages), 1403
-- WANTED_STARS_ARE_FLASHING (m_nMinWantedLevel; player.wanted is
-- GetWantedLevel, the level the stars show, not the minimum it is climbing
-- to), 1404 SET_ALLOW_HURRICANES (CStats::NoMoreHurricanes), 1406
-- SET_PLAYER_IS_IN_STADIUM (CTheScripts::bPlayerIsInTheStatium), 1407
-- GET_BUS_FARES_COLLECTED_BY_PLAYER (m_nLastBusFareCollected, which the body
-- also clears), 1408/1412/1414/1419 the ice cream van's four (m_objective,
-- bHasAlreadyUsedAttractor, bBoughtIceCream and the ped attractor manager),
-- 1415/1416 SET_LOAD_COLLISION_FOR_CAR_FLAG and
-- _CHAR_FLAG (bDontLoadCollision, bIsStaticWaitingForCollision, the world and
-- the moving list), 1428 SET_VEHICLE_TO_FADE_IN
-- (CVisibilityPlugins::SetClumpAlpha), 1431 IS_CHAR_DUCKING (the
-- ANIM_STD_DUCK_DOWN association), 1435 DISARM_CAR_BOMB (m_bombType and
-- m_pBombRigger), 1443 IS_OBJECT_STATIC (bIsStatic; the object API has create,
-- remove, release and list, and the object's own position, heading, velocity,
-- collision and visibility, and not this).
--
-- A pool sweep, which needs the pool: 1423 GET_RANDOM_ICE_CREAM_CUSTOMER_IN_AREA
-- (every ped, through the created-by, wait state, leader and area tests, and
-- then MISSION_CHAR plus the cleanup list), 1425 UNLOCK_ALL_CAR_DOORS_IN_AREA
-- (every vehicle in the area, into m_nDoorLock, which is not a vehicles field
-- Lua can write; vehicles.list is the script's own cars, not the pool).
--
-- An engine subsystem with no Lua entry point: 1405 PLAY_ANNOUNCEMENT
-- (DMAudio.PlayRadioAnnouncement, with STREAMED_SOUND_ANNOUNCE_BRIDGE_CLOSED
-- added to the index), 1411 IS_PLAYER_IN_INFO_ZONE (CTheZones'
-- FindInformationZoneForPosition and the zone's name against the eight
-- characters of the key), 1418 ADD_BIG_GUN_FLASH
-- (CWeapon::AddGunFlashBigGuns), 1421/1422 the two shortcut points
-- (CGameLogic), 1426 SET_GANG_ATTACK_PLAYER_WITH_COPS (CGangs), 1427
-- SET_CHAR_FRIGHTENED_IN_JACKED_CAR (bHeldHostageInCar), 1430
-- IS_PLAYER_IN_SHORTCUT_TAXI (CGameLogic::pShortCutTaxi), 1432
-- CREATE_DUST_EFFECT_FOR_CUTSCENE_HELI (CVehicle::HeliDustGenerate with the
-- ground or water height under the heli), 1436 IS_JAPANESE_GAME (this build
-- has SUPPORT_JAPANESE_SCRIPT and MORE_LANGUAGES, so the case is
-- FrontEndMenuManager.m_PrefsLanguage against LANGUAGE_JAPANESE, and no Lua
-- binding reads the chosen language), 1437/1438 SHUFFLE_CARD_DECKS and
-- FETCH_NEXT_CARD (CTheScripts::CardStack and the game's own random stream),
-- 1440 IS_DEBUG_CAMERA_ON (TheCamera.WorldViewerBeingUsed; camera has shake,
-- shakeAt and sphereVisible), 1449..1452 IS_MISSION_SKIP, SET_IN_AMMUNATION,
-- DO_SAVE_GAME and IS_RETRY (the mobile replay globals MissionSkipLevel,
-- IsInAmmunation and AllowMissionReplay, SaveGameForPause, and for IS_RETRY
-- the script's own .scm name compared against "porno4").
--
-- The object's motion: 1439 GET_OBJECT_VELOCITY and 1448 GET_OBJECT_SPEED (the
-- move speed with the meters-per-second factor; object.setVelocity writes a
-- velocity and nothing reads one back), 1441 ADD_TO_OBJECT_ROTATION_VELOCITY,
-- 1442 SET_OBJECT_ROTATION_VELOCITY and 1446 GET_OBJECT_ROTATION_VELOCITY (the
-- turn speed, which a vehicle has as getTurnSpeed and an object has not at all),
-- and 1447 ADD_VELOCITY_RELATIVE_TO_OBJECT_VELOCITY, which needs the speed read,
-- turned and written back.
--
-- One where a Lua body would be close and not equal: 1444
-- GET_ANGLE_BETWEEN_2D_VECTORS is Acos of the dot product over the product of
-- the two lengths. Acos is acosf on a float quotient, and math.acos on a double
-- one is a different function: two parallel vectors put the float quotient on
-- either side of 1.0 (and acosf answers NaN on the far side) while the double
-- one stays inside, and near 0 or 180 degrees a last-bit difference is a
-- visible angle. FIX_BUGS also makes the answer degrees. It wants the engine's
-- own Acos, or a game.angleBetween2dVectors that is this body.
--
-- The commands whose case in ProcessCommands1400To1499 is commented out, so the
-- engine already did nothing: 1417 SET_LOAD_COLLISION_FOR_OBJECT_FLAG and 1424
-- GET_RANDOM_ICE_CREAM_CUSTOMER_IN_ZONE. An empty Lua function would make that
-- nothing permanent, so they keep the generated wrapper.
--
-- Already written in core/cmd, so not repeated here: 1400
-- REGISTER_VIGILANTE_LEVEL, 1410 REGISTER_BEST_POSITION, 1420
-- GET_PROGRESS_PERCENTAGE and 1433 REGISTER_FIRE_LEVEL.
--
-- 1409, 1413 and 1429 are written below because the generated name was not the
-- one to call or the body core/cmd has is shorter than the case.
--
-- Two cases to look at in the C++ rather than here: 1447's new speed adds
-- vecAddition.z times vecCurrSpeed where the z term should be the third axis it
-- has just built, and its inner bIsStatic test sits inside "not static" (both
-- kept as they are). A handle that has gone is a Lua error in every method of
-- the block, which is the script_assert the case opened with.

-- 1409 DISPLAY_RADAR: whether the HUD draws the radar at all. Its module
-- method is radar.setVisible, because radar.display is one blip's own display
-- flags (ChangeBlipDisplay) and the generated name would have called that.
function cmd.DISPLAY_RADAR(on)
    radar.setVisible(on)
end
