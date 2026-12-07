local scm = require("core.scm")

-- cmd: the opcodes a converted .scm calls, written in Lua.
--
-- Every name in here is a Lua function. A command that the engine has to do is
-- one call to the module that owns the work (peds.isDead, vehicles.create,
-- player.setControl, ...), and a command that is only bookkeeping is written
-- out. There is no fallback to the C++ opcode table: an opcode cmd does not
-- define does not exist.
--
-- The wrappers for the opcodes still expressed as a module call are generated
-- into core/cmd/NNNN_MMMM.lua by utils/gen_cmd_modules.py. A function written
-- here takes the name over: the generated wrapper only defines a name that is
-- still nil.

cmd = cmd or {}

-- which opcodes are not the generated ones any more, for `cmd.ported`
cmd.ported = {}

-- The mission flag is the Lua side's now. The opcode used to name a slot in
-- the byte code's variable space; here it records the slot, and writing that
-- slot tells the engine (missions.setFlag) that a mission is running.
function cmd.DECLARE_MISSION_FLAG(slot)
    scm.setFlagSlot(slot)
end
cmd.ported.DECLARE_MISSION_FLAG = true

-- Blips are the first ported group: radar does the work, and the two forms the
-- byte code has (a blip at a coordinate, a short range one) differ only in
-- which call is made.
-- A script says "put it on the ground" by passing a z under the map's limit;
-- the opcode asked the world for the ground height then. MAP_Z_LOW_LIMIT is
-- -100.0f in src/core/World.h.
local function blipZ(x, y, z)
    if z <= -100.0 then
        return game.world.groundZ(x, y)
    end
    return z
end

function cmd.ADD_BLIP_FOR_COORD(x, y, z)
    local blip = radar.addCoord(x, y, blipZ(x, y, z), radar.coord, radar.both)
    radar.scale(blip, 3)
    return blip
end
cmd.ported.ADD_BLIP_FOR_COORD = true

function cmd.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD(x, y, z, sprite)
    local blip = radar.addShortRange(x, y, blipZ(x, y, z), radar.coord, radar.both)
    if sprite ~= nil then
        radar.sprite(blip, sprite)
    end
    return blip
end
cmd.ported.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD = true

function cmd.ADD_SPRITE_BLIP_FOR_COORD(x, y, z, sprite)
    local blip = radar.addCoord(x, y, blipZ(x, y, z), radar.coord, radar.both)
    if sprite ~= nil then
        radar.sprite(blip, sprite)
    end
    return blip
end
cmd.ported.ADD_SPRITE_BLIP_FOR_COORD = true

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

-- The mission dialogue. The opcodes number their slots from 1 and audio from
-- 0, so every call subtracts one; the line itself and the question "is it
-- over" are the engine's.
function cmd.LOAD_MISSION_AUDIO(slot, key)
    audio.preload(slot - 1, key)
end
cmd.ported.LOAD_MISSION_AUDIO = true

function cmd.PLAY_MISSION_AUDIO(slot)
    audio.play(slot - 1)
end
cmd.ported.PLAY_MISSION_AUDIO = true

function cmd.HAS_MISSION_AUDIO_LOADED(slot)
    return audio.loaded(slot - 1)
end
cmd.ported.HAS_MISSION_AUDIO_LOADED = true

function cmd.HAS_MISSION_AUDIO_FINISHED(slot)
    return audio.finished(slot - 1)
end
cmd.ported.HAS_MISSION_AUDIO_FINISHED = true

function cmd.SET_MISSION_AUDIO_POSITION(slot, x, y, z)
    audio.position(slot - 1, x, y, z)
end
cmd.ported.SET_MISSION_AUDIO_POSITION = true

function cmd.CLEAR_MISSION_AUDIO(slot)
    audio.clear(slot - 1)
end
cmd.ported.CLEAR_MISSION_AUDIO = true

-- The mission bookkeeping. The entity list is core/missions.lua's, filled by
-- the engine as the create opcodes run; ending a mission hands its entities
-- back and then runs the engine's own reset (density, camera, wanted, hud).
local missionsApi = require("core.missions")

function cmd.MISSION_HAS_FINISHED()
    missionsApi.releaseEntities()
    missions.endEngine()
end
cmd.ported.MISSION_HAS_FINISHED = true

-- The text opcodes. PRINT_BIG passes a style flag and the engine takes it one
-- lower, which is why the -1 is here and not in messages.
function cmd.PRINT(key, time, pos)
    messages.print(key, time, pos)
end
cmd.ported.PRINT = true

function cmd.PRINT_NOW(key, time, pos)
    messages.printJump(key, time, pos)
end
cmd.ported.PRINT_NOW = true

function cmd.PRINT_BIG(key, time, style)
    messages.printBig(key, time, style - 1)
end
cmd.ported.PRINT_BIG = true

function cmd.CLEAR_PRINTS()
    messages.clear()
end
cmd.ported.CLEAR_PRINTS = true

function cmd.CLEAR_THIS_PRINT(key)
    messages.clearThis(key)
end
cmd.ported.CLEAR_THIS_PRINT = true

function cmd.CLEAR_THIS_BIG_PRINT(key)
    messages.clearThisBig(key)
end

-- The script text: DISPLAY_TEXT puts a line at a screen position, and the
-- SET_TEXT_* opcodes style the line that comes next. The list is
-- core/text.lua's; the engine draws it, in the two passes CHud asks for.
local text = require("core.text")

function cmd.DISPLAY_TEXT(x, y, key)
    text.display(x, y, key)
end
cmd.ported.DISPLAY_TEXT = true

function cmd.DISPLAY_TEXT_WITH_NUMBER(x, y, key, number)
    text.display(x, y, key, number)
end
cmd.ported.DISPLAY_TEXT_WITH_NUMBER = true

function cmd.DISPLAY_TEXT_WITH_2_NUMBERS(x, y, key, first, second)
    text.display(x, y, key, first, second)
end
cmd.ported.DISPLAY_TEXT_WITH_2_NUMBERS = true

function cmd.DISPLAY_TEXT_WITH_3_NUMBERS(x, y, key, first, second, third)
    text.display(x, y, key, first, second, third)
end
cmd.ported.DISPLAY_TEXT_WITH_3_NUMBERS = true

-- Each of these only sets a field on the next line, so it is the module's own
-- method. A flag arrives as 0 or 1 and text.lua reads either.
local textStyles = {
    SET_TEXT_SCALE                   = text.scale,
    SET_TEXT_COLOUR                  = text.colour,
    SET_TEXT_JUSTIFY                 = text.justify,
    SET_TEXT_CENTRE                  = text.centre,
    SET_TEXT_WRAPX                   = text.wrapX,
    SET_TEXT_CENTRE_SIZE             = text.centreSize,
    SET_TEXT_BACKGROUND              = text.background,
    SET_TEXT_BACKGROUND_COLOUR       = text.backgroundColor,
    SET_TEXT_BACKGROUND_ONLY_TEXT    = text.backgroundOnly,
    SET_TEXT_PROPORTIONAL            = text.proportional,
    SET_TEXT_FONT                    = text.font,
    SET_TEXT_DRAW_BEFORE_FADE        = text.beforeFade,
    SET_TEXT_RIGHT_JUSTIFY           = text.rightJustify,
}

for name, set in pairs(textStyles) do
    cmd[name] = function(...) return set(...) end
    cmd.ported[name] = true
end

-- USE_TEXT_COMMANDS is the "are these lines per frame" switch: on is 2
-- ("always"), off leaves 1, which keeps them one more tick and falls back to 0.
function cmd.USE_TEXT_COMMANDS(on)
    text.useCommands(on ~= 0 and 2 or 1)
end
cmd.ported.USE_TEXT_COMMANDS = true

-- The name a script gives itself, and stopping the scripts that carry one. The
-- byte code had a thread list keyed by that name; here it is a field on the
-- scheduler's thread, and script.start names a thread by its file.
function cmd.SCRIPT_NAME(name)
    scheduler.setName(name)
end
cmd.ported.SCRIPT_NAME = true

function cmd.TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME(name)
    scheduler.stopByName(name)
end
cmd.ported.TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME = true

-- The stat opcodes: each one is a single call, so they are one line each.
local statOps = {
    ADD_MONEY_SPENT_ON_CLOTHES           = stats.moneySpentOnClothes,
    ADD_MONEY_SPENT_ON_WEAPONS           = stats.moneySpentOnWeapons,
    ADD_MONEY_SPENT_ON_PROPERTY          = stats.moneySpentOnProperty,
    ADD_NUMBER_OF_ASSASSINATIONS         = stats.assassinations,
    ADD_PIZZAS_DELIVERED                 = stats.pizzasDelivered,
    ADD_ICE_CREAMS_SOLD                  = stats.iceCreamSold,
    ADD_STORES_KNOCKED_OFF               = stats.storesKnockedOff,
    ADD_BLOOD_RING_KILLS                 = stats.bloodRingKills,
    SET_LONGEST_TIME_IN_BLOOD_RING       = stats.bloodRingTime,
    SET_PROPERTY_AS_OWNED                = stats.propertyOwned,
    SET_TOTAL_NUMBER_OF_KILL_FRENZIES    = stats.totalKillFrenzies,
    SET_TOTAL_NUMBER_OF_MISSIONS         = stats.totalMissions,
    REGISTER_FASTEST_TIME                = stats.fastestTime,
    REGISTER_HIGHEST_SCORE               = stats.highestScore,
    REGISTER_BEST_POSITION               = stats.bestPosition,
    REGISTER_LONGEST_DODO_FLIGHT         = stats.dodoFlight,
    REGISTER_CRIMINAL_CAUGHT             = stats.criminalCaught,
    REGISTER_LIFE_SAVED                  = stats.lifeSaved,
    REGISTER_FIRE_EXTINGUISHED           = stats.fireExtinguished,
    REGISTER_KILL_FRENZY_PASSED          = stats.killFrenzyPassed,
    REGISTER_MISSION_PASSED              = stats.missionPassed,
    REGISTER_ODDJOB_MISSION_PASSED       = stats.missionPassed,
    REGISTER_AMBULANCE_LEVEL             = stats.ambulanceLevel,
    REGISTER_FIRE_LEVEL                  = stats.fireLevel,
    REGISTER_VIGILANTE_LEVEL             = stats.vigilanteLevel,
}

for name, fn in pairs(statOps) do
    cmd[name] = function(...) return fn(...) end
    cmd.ported[name] = true
end

-- the one with a result
function cmd.GET_PROGRESS_PERCENTAGE()
    return stats.progress()
end
cmd.ported.GET_PROGRESS_PERCENTAGE = true

-- The clock. GET_TIME_OF_DAY returns both numbers in one go, the way the
-- byte code stored them into two variables.
function cmd.SET_TIME_OF_DAY(hours, minutes)
    clock.set(hours, minutes)
end
cmd.ported.SET_TIME_OF_DAY = true

function cmd.GET_TIME_OF_DAY()
    return clock.get()
end
cmd.ported.GET_TIME_OF_DAY = true

function cmd.GET_MINUTES_TO_TIME_OF_DAY(hours, minutes)
    return clock.minutesUntil(hours, minutes)
end
cmd.ported.GET_MINUTES_TO_TIME_OF_DAY = true

function cmd.STORE_CLOCK()
    clock.store()
end
cmd.ported.STORE_CLOCK = true

function cmd.RESTORE_CLOCK()
    clock.restore()
end
cmd.ported.RESTORE_CLOCK = true

-- The streaming requests. The model id is the script's own: a negative one
-- names an entry in the object table, which streaming.request resolves.
function cmd.REQUEST_MODEL(model)
    streaming.request(model)
end
cmd.ported.REQUEST_MODEL = true

function cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    streaming.release(model)
end
cmd.ported.MARK_MODEL_AS_NO_LONGER_NEEDED = true

function cmd.LOAD_ALL_MODELS_NOW()
    streaming.loadAll()
end
cmd.ported.LOAD_ALL_MODELS_NOW = true

function cmd.HAS_MODEL_LOADED(model)
    return streaming.isLoaded(model)
end
cmd.ported.HAS_MODEL_LOADED = true

function cmd.LOAD_SCENE(x, y, z)
    streaming.loadScene(x, y, z)
end
cmd.ported.LOAD_SCENE = true

function cmd.REQUEST_ANIMATION(key)
    streaming.requestAnim(key)
end
cmd.ported.REQUEST_ANIMATION = true

function cmd.REMOVE_ANIMATION(key)
    streaming.removeAnim(key)
end
cmd.ported.REMOVE_ANIMATION = true

function cmd.SET_AREA_VISIBLE(area)
    streaming.setAreaVisible(area)
end
cmd.ported.SET_AREA_VISIBLE = true

-- The player. The first number is the player index, the way the opcodes take
-- it; everything else follows it.
function cmd.ALTER_WANTED_LEVEL(index, level)
    player.setWanted(index, level)
end
cmd.ported.ALTER_WANTED_LEVEL = true

function cmd.ALTER_WANTED_LEVEL_NO_DROP(index, level)
    player.setWantedNoDrop(index, level)
end
cmd.ported.ALTER_WANTED_LEVEL_NO_DROP = true

function cmd.CLEAR_WANTED_LEVEL(index)
    player.clearWanted(index)
end
cmd.ported.CLEAR_WANTED_LEVEL = true

function cmd.IS_WANTED_LEVEL_GREATER(index, level)
    return player.wanted(index) > level
end
cmd.ported.IS_WANTED_LEVEL_GREATER = true

function cmd.MAKE_PLAYER_FIRE_PROOF(index, on)
    player.fireProof(index, on ~= 0)
end
cmd.ported.MAKE_PLAYER_FIRE_PROOF = true

function cmd.INCREASE_PLAYER_MAX_HEALTH(index, amount)
    player.maxHealth(index, amount)
end
cmd.ported.INCREASE_PLAYER_MAX_HEALTH = true

function cmd.INCREASE_PLAYER_MAX_ARMOUR(index, amount)
    player.maxArmour(index, amount)
end
cmd.ported.INCREASE_PLAYER_MAX_ARMOUR = true

function cmd.GET_PLAYER_COORDINATES(index)
    return player.coords(index)
end
cmd.ported.GET_PLAYER_COORDINATES = true

-- Characters and vehicles: the handle the opcodes use is a pool slot, and the
-- object API already turns one into an object, so these are a lookup and a
-- method call. An invalid handle returns nothing instead of crashing.
function cmd.GET_CHAR_COORDINATES(handle)
    local ped = game.ped(handle)
    if ped == nil then return 0.0, 0.0, 0.0 end
    local p = ped:getPosition()
    return p.x, p.y, p.z
end
cmd.ported.GET_CHAR_COORDINATES = true

function cmd.SET_CHAR_COORDINATES(handle, x, y, z)
    local ped = game.ped(handle)
    if ped ~= nil then ped:setPosition(x, y, z) end
end
cmd.ported.SET_CHAR_COORDINATES = true

-- Headings: the byte code works in degrees, 0..360, and the object API works in
-- radians. The conversion lives here so the object API keeps one unit.
local function degrees(radians)
    local deg = math.deg(radians)
    if deg < 0.0 then deg = deg + 360.0 end
    if deg > 360.0 then deg = deg - 360.0 end
    return deg
end

function cmd.GET_CHAR_HEADING(handle)
    local ped = game.ped(handle)
    if ped == nil then return 0.0 end
    if ped:isInVehicle() then
        local car = ped:getVehicle()
        if car ~= nil then return degrees(car:getHeading()) end
    end
    return degrees(ped:getHeading())
end
cmd.ported.GET_CHAR_HEADING = true

function cmd.SET_CHAR_HEADING(handle, heading)
    local ped = game.ped(handle)
    -- a ped in a car does not turn, the car does; and the opcode sets the
    -- rotation the ped is turning to, not only where it faces this frame
    if ped ~= nil and not ped:isInVehicle() then
        ped:setRotation(math.rad(heading))
    end
end
cmd.ported.SET_CHAR_HEADING = true

function cmd.GET_CHAR_HEALTH(handle)
    local ped = game.ped(handle)
    if ped == nil then return 0 end
    return math.floor(ped:getHealth())
end
cmd.ported.GET_CHAR_HEALTH = true

function cmd.SET_CHAR_HEALTH(handle, health)
    local ped = game.ped(handle)
    if ped == nil then
        return
    end
    -- zero is not "no health left", it is the opcode's way of killing a
    -- character: in a car the ped is set dead and flagged for destruction, on
    -- foot it is set to die
    if health ~= 0 then
        ped:setHealth(health)
    elseif ped:isInVehicle() then
        ped:setDead()
    else
        ped:setDie()
    end
end
cmd.ported.SET_CHAR_HEALTH = true

function cmd.GET_CHAR_ARMOUR(handle)
    local ped = game.ped(handle)
    if ped == nil then return 0 end
    return math.floor(ped:getArmour())
end
cmd.ported.GET_CHAR_ARMOUR = true

function cmd.SET_CHAR_ARMOUR(handle, armour)
    local ped = game.ped(handle)
    if ped ~= nil then ped:setArmour(armour) end
end
cmd.ported.SET_CHAR_ARMOUR = true

function cmd.IS_CHAR_IN_CAR(handle)
    local ped = game.ped(handle)
    return ped ~= nil and ped:isInVehicle()
end
cmd.ported.IS_CHAR_IN_CAR = true

function cmd.GET_CAR_COORDINATES(handle)
    local car = game.vehicle(handle)
    if car == nil then return 0.0, 0.0, 0.0 end
    local p = car:getPosition()
    return p.x, p.y, p.z
end
cmd.ported.GET_CAR_COORDINATES = true

function cmd.SET_CAR_COORDINATES(handle, x, y, z)
    local car = game.vehicle(handle)
    if car ~= nil then car:setPosition(x, y, z) end
end
cmd.ported.SET_CAR_COORDINATES = true

function cmd.GET_CAR_HEADING(handle)
    local car = game.vehicle(handle)
    if car == nil then return 0.0 end
    return degrees(car:getHeading())
end
cmd.ported.GET_CAR_HEADING = true

function cmd.SET_CAR_HEADING(handle, heading)
    local car = game.vehicle(handle)
    if car ~= nil then car:setHeading(math.rad(heading)) end
end
cmd.ported.SET_CAR_HEADING = true

function cmd.GET_CAR_HEALTH(handle)
    local car = game.vehicle(handle)
    if car == nil then return 0 end
    return math.floor(car:getHealth())
end
cmd.ported.GET_CAR_HEALTH = true

function cmd.SET_CAR_HEALTH(handle, health)
    local car = game.vehicle(handle)
    if car ~= nil then car:setHealth(health) end
end
cmd.ported.SET_CAR_HEALTH = true

-- pickups. The z the script gives may be a 2D position (0 or below the map),
-- which pickups turns into the ground height; a create returns the handle the
-- byte code would have stored.
function cmd.CREATE_MONEY_PICKUP(x, y, z, quantity)
    return pickups.money(x, y, z, quantity)
end
cmd.ported.CREATE_MONEY_PICKUP = true

function cmd.CREATE_PICKUP(model, type, x, y, z)
    return pickups.create(model, type, x, y, z, 0)
end
cmd.ported.CREATE_PICKUP = true

-- the ammo is the quantity, so the two forms only differ in which slot it is in
function cmd.CREATE_PICKUP_WITH_AMMO(model, type, ammo, x, y, z)
    return pickups.create(model, type, x, y, z, ammo)
end
cmd.ported.CREATE_PICKUP_WITH_AMMO = true

function cmd.REMOVE_PICKUP(handle)
    pickups.remove(handle)
end
cmd.ported.REMOVE_PICKUP = true

function cmd.HAS_PICKUP_BEEN_COLLECTED(handle)
    return pickups.isCollected(handle)
end
cmd.ported.HAS_PICKUP_BEEN_COLLECTED = true

function cmd.IS_ANY_PICKUP_AT_COORDS(x, y, z)
    return pickups.anyAt(x, y, z)
end
cmd.ported.IS_ANY_PICKUP_AT_COORDS = true

-- Spheres are trigger volumes, and the list is core/spheres.lua's: the byte
-- code named one by the address of the next command, here by a handle the
-- module hands out, which is what the converted script keeps in the variable
-- the byte code would have written it to.
local spheres = require("core.spheres")

function cmd.ADD_SPHERE(x, y, z, radius)
    return spheres.add(x, y, z, radius)
end
cmd.ported.ADD_SPHERE = true

function cmd.REMOVE_SPHERE(sphere)
    spheres.remove(sphere)
end
cmd.ported.REMOVE_SPHERE = true

-- A sphere that is only there for this tick (the marker missions draw where
-- something has to go). The drawing is the same pass as ADD_SPHERE's.
function cmd.DRAW_SPHERE(x, y, z, radius)
    spheres.drawAt(x, y, z, radius)
end
cmd.ported.DRAW_SPHERE = true

-- Rectangles are script state for one frame, and the list is core/rects.lua's;
-- the engine still draws them, in the two passes the hud asks for. DRAW_SPRITE
-- names a sprite slot from 1 (LOAD_SPRITE's), and rects stores the engine's own
-- index, where -1 is a plain rectangle.
local rects = require("core.rects")

function cmd.DRAW_RECT(x, y, w, h, r, g, b, a)
    rects.add(x, y, w, h, r, g, b, a)
end
cmd.ported.DRAW_RECT = true

function cmd.DRAW_SPRITE(sprite, x, y, w, h, r, g, b, a)
    rects.sprite(sprite - 1, x, y, w, h, r, g, b, a)
end
cmd.ported.DRAW_SPRITE = true

function cmd.SET_SPRITES_DRAW_BEFORE_FADE(on)
    rects.beforeFade(on)
end
cmd.ported.SET_SPRITES_DRAW_BEFORE_FADE = true

-- objects: created in the world and identified by a pool handle, exactly like
-- the byte code did.
function cmd.CREATE_OBJECT(model, x, y, z)
    return objects.create(model, x, y, z)
end
cmd.ported.CREATE_OBJECT = true

function cmd.DELETE_OBJECT(handle)
    objects.remove(handle)
    -- the engine took a deleted entity off the mission list as well; a stale
    -- entry would later hand a reused pool slot back to the mission
    missions.untrack(handle, "object")
end
cmd.ported.DELETE_OBJECT = true

-- vehicles: create is the opcode's own setup (abandoned, locked, autopilot
-- cleared), and it returns the handle the byte code would have stored.
function cmd.CREATE_CAR(model, x, y, z)
    return vehicles.create(model, x, y, z)
end
cmd.ported.CREATE_CAR = true

function cmd.DELETE_CAR(handle)
    vehicles.remove(handle)
    missions.untrack(handle, "vehicle")
end
cmd.ported.DELETE_CAR = true

function cmd.DELETE_CHAR(handle)
    script.removePed(handle)
    missions.untrack(handle, "ped")
end
cmd.ported.DELETE_CHAR = true

-- The stateful car checks: a car the script watches for being stuck or on its
-- roof. The lists and the timers are core/vehiclechecks.lua's, stepped once a
-- tick from C++; the thresholds are the ones the C++ check used.
-- IS_CAR_UPSIDEDOWN is not here: that one is a single question about the car.
local vehiclechecks = require("core.vehiclechecks")

function cmd.ADD_STUCK_CAR_CHECK(handle, radius, time)
    vehiclechecks.addStuck(handle, radius, time)
end
cmd.ported.ADD_STUCK_CAR_CHECK = true

function cmd.REMOVE_STUCK_CAR_CHECK(handle)
    vehiclechecks.removeStuck(handle)
end
cmd.ported.REMOVE_STUCK_CAR_CHECK = true

function cmd.IS_CAR_STUCK(handle)
    return vehiclechecks.isStuck(handle)
end
cmd.ported.IS_CAR_STUCK = true

function cmd.ADD_UPSIDEDOWN_CAR_CHECK(handle)
    vehiclechecks.addUpsideDown(handle)
end
cmd.ported.ADD_UPSIDEDOWN_CAR_CHECK = true

function cmd.REMOVE_UPSIDEDOWN_CAR_CHECK(handle)
    vehiclechecks.removeUpsideDown(handle)
end
cmd.ported.REMOVE_UPSIDEDOWN_CAR_CHECK = true

function cmd.IS_CAR_STUCK_ON_ROOF(handle)
    return vehiclechecks.isUpsideDownForAWhile(handle)
end
cmd.ported.IS_CAR_STUCK_ON_ROOF = true

-- CREATE_CHAR stays on the generated table for now. peds.create is written
-- (src/script/LuaPeds.cpp) but every test crashed: the script model id goes
-- through CModelRegistry::ForScript, which expects the id the .scm used, and
-- with mods moving models a value that is already a slot does not survive it.
-- It needs a converted mission (which passes script ids) to verify.
--
-- What it does need here is its model in memory: the ped is built with the
-- model (its clump and animation frames), so an unloaded one built a ped with
-- nothing to animate. The cop types pick their model from the one the script
-- named, so the request is right for them too.
function cmd.CREATE_CHAR(pedType, model, x, y, z)
    streaming.request(model)
    streaming.loadAll()
    return peds.createChar(pedType, model, x, y, z)
end
cmd.ported.CREATE_CHAR = true

cmd.ported.CLEAR_THIS_BIG_PRINT = true
cmd.ported.REMOVE_BLIP = true
cmd.ported.CHANGE_BLIP_SCALE = true
cmd.ported.CHANGE_BLIP_COLOUR = true
cmd.ported.CHANGE_BLIP_DISPLAY = true
cmd.ported.DIM_BLIP = true

-- The opcodes that are still one call to an engine module: one file per block
-- of a hundred numbers, generated by utils/gen_cmd_modules.py. A name defined
-- above stays Lua, and the generated file leaves it alone.
for block = 0, 1400, 100 do
    require(string.format("core.cmd.generated.%04d_%04d", block, block + 99))
end

-- and the blocks written by hand, loaded after the generated ones so a body
-- there is the one that runs
for block = 0, 1400, 100 do
    require(string.format("core.cmd.%04d_%04d", block, block + 99))
end
