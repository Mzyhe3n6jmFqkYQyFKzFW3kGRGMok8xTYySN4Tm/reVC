-- Cmd: the opcodes a converted .scm calls.
--
-- The generated table (CmdImpl) has every opcode, calling the engine's own
-- handler. A function defined here takes the name over, so an opcode can be
-- rewritten a few at a time on top of the engine modules instead of in C++:
--
--     function Cmd.NAME(...) ... end
--
-- Anything not rewritten falls through to CmdImpl.

Cmd = setmetatable({}, { __index = CmdImpl })

-- which opcodes are not the generated ones any more, for `Cmd.ported`
Cmd.ported = {}

-- Blips are the first ported group: Radar does the work, and the two forms the
-- byte code has (a blip at a coordinate, a short range one) differ only in
-- which call is made.
function Cmd.ADD_BLIP_FOR_COORD(x, y, z)
    return Radar.addCoord(x, y, z, Radar.coord, Radar.both)
end
Cmd.ported.ADD_BLIP_FOR_COORD = true

function Cmd.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD(x, y, z, sprite)
    local blip = Radar.addShortRange(x, y, z, Radar.coord, Radar.both)
    if sprite ~= nil then
        Radar.sprite(blip, sprite)
    end
    return blip
end
Cmd.ported.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD = true

function Cmd.ADD_SPRITE_BLIP_FOR_COORD(x, y, z, sprite)
    local blip = Radar.addCoord(x, y, z, Radar.coord, Radar.both)
    if sprite ~= nil then
        Radar.sprite(blip, sprite)
    end
    return blip
end
Cmd.ported.ADD_SPRITE_BLIP_FOR_COORD = true

function Cmd.CHANGE_BLIP_SCALE(blip, scale)
    Radar.scale(blip, scale)
end

function Cmd.CHANGE_BLIP_COLOUR(blip, colour)
    Radar.colour(blip, colour)
end

function Cmd.CHANGE_BLIP_DISPLAY(blip, display)
    Radar.display(blip, display)
end

function Cmd.DIM_BLIP(blip, brightness)
    Radar.brightness(blip, brightness)
end

function Cmd.REMOVE_BLIP(blip)
    Radar.remove(blip)
end

-- The mission dialogue. The opcodes number their slots from 1 and Audio from
-- 0, so every call subtracts one; the line itself and the question "is it
-- over" are the engine's.
function Cmd.LOAD_MISSION_AUDIO(slot, key)
    Audio.preload(slot - 1, key)
end
Cmd.ported.LOAD_MISSION_AUDIO = true

function Cmd.PLAY_MISSION_AUDIO(slot)
    Audio.play(slot - 1)
end
Cmd.ported.PLAY_MISSION_AUDIO = true

function Cmd.HAS_MISSION_AUDIO_LOADED(slot)
    return Audio.loaded(slot - 1)
end
Cmd.ported.HAS_MISSION_AUDIO_LOADED = true

function Cmd.HAS_MISSION_AUDIO_FINISHED(slot)
    return Audio.finished(slot - 1)
end
Cmd.ported.HAS_MISSION_AUDIO_FINISHED = true

function Cmd.SET_MISSION_AUDIO_POSITION(slot, x, y, z)
    Audio.position(slot - 1, x, y, z)
end
Cmd.ported.SET_MISSION_AUDIO_POSITION = true

function Cmd.CLEAR_MISSION_AUDIO(slot)
    Audio.clear(slot - 1)
end
Cmd.ported.CLEAR_MISSION_AUDIO = true

-- The mission bookkeeping. DECLARE_MISSION_FLAG names the slot the byte code
-- kept "on a mission" in, and MISSION_HAS_FINISHED ends the mission and takes
-- away what it created.
function Cmd.DECLARE_MISSION_FLAG(slot)
    Missions.declareFlag(slot)
end
Cmd.ported.DECLARE_MISSION_FLAG = true

function Cmd.MISSION_HAS_FINISHED()
    Missions.hasFinished()
end
Cmd.ported.MISSION_HAS_FINISHED = true

-- The text opcodes. PRINT_BIG passes a style flag and the engine takes it one
-- lower, which is why the -1 is here and not in Messages.
function Cmd.PRINT(key, time, pos)
    Messages.print(key, time, pos)
end
Cmd.ported.PRINT = true

function Cmd.PRINT_NOW(key, time, pos)
    Messages.printJump(key, time, pos)
end
Cmd.ported.PRINT_NOW = true

function Cmd.PRINT_BIG(key, time, style)
    Messages.printBig(key, time, style - 1)
end
Cmd.ported.PRINT_BIG = true

function Cmd.CLEAR_PRINTS()
    Messages.clear()
end
Cmd.ported.CLEAR_PRINTS = true

function Cmd.CLEAR_THIS_PRINT(key)
    Messages.clearThis(key)
end
Cmd.ported.CLEAR_THIS_PRINT = true

function Cmd.CLEAR_THIS_BIG_PRINT(key)
    Messages.clearThisBig(key)
end

-- The stat opcodes: each one is a single call, so they are one line each.
local statOps = {
    ADD_MONEY_SPENT_ON_CLOTHES           = Stats.moneySpentOnClothes,
    ADD_MONEY_SPENT_ON_WEAPONS           = Stats.moneySpentOnWeapons,
    ADD_MONEY_SPENT_ON_PROPERTY          = Stats.moneySpentOnProperty,
    ADD_NUMBER_OF_ASSASSINATIONS         = Stats.assassinations,
    ADD_PIZZAS_DELIVERED                 = Stats.pizzasDelivered,
    ADD_ICE_CREAMS_SOLD                  = Stats.iceCreamSold,
    ADD_STORES_KNOCKED_OFF               = Stats.storesKnockedOff,
    ADD_BLOOD_RING_KILLS                 = Stats.bloodRingKills,
    SET_LONGEST_TIME_IN_BLOOD_RING       = Stats.bloodRingTime,
    SET_PROPERTY_AS_OWNED                = Stats.propertyOwned,
    SET_TOTAL_NUMBER_OF_KILL_FRENZIES    = Stats.totalKillFrenzies,
    SET_TOTAL_NUMBER_OF_MISSIONS         = Stats.totalMissions,
    REGISTER_FASTEST_TIME                = Stats.fastestTime,
    REGISTER_HIGHEST_SCORE               = Stats.highestScore,
    REGISTER_BEST_POSITION               = Stats.bestPosition,
    REGISTER_LONGEST_DODO_FLIGHT         = Stats.dodoFlight,
    REGISTER_CRIMINAL_CAUGHT             = Stats.criminalCaught,
    REGISTER_LIFE_SAVED                  = Stats.lifeSaved,
    REGISTER_FIRE_EXTINGUISHED           = Stats.fireExtinguished,
    REGISTER_KILL_FRENZY_PASSED          = Stats.killFrenzyPassed,
    REGISTER_MISSION_PASSED              = Stats.missionPassed,
    REGISTER_ODDJOB_MISSION_PASSED       = Stats.missionPassed,
    REGISTER_AMBULANCE_LEVEL             = Stats.ambulanceLevel,
    REGISTER_FIRE_LEVEL                  = Stats.fireLevel,
    REGISTER_VIGILANTE_LEVEL             = Stats.vigilanteLevel,
}

for name, fn in pairs(statOps) do
    Cmd[name] = function(...) return fn(...) end
    Cmd.ported[name] = true
end

-- the one with a result
function Cmd.GET_PROGRESS_PERCENTAGE()
    return Stats.progress()
end
Cmd.ported.GET_PROGRESS_PERCENTAGE = true

-- The clock. GET_TIME_OF_DAY returns both numbers in one go, the way the
-- byte code stored them into two variables.
function Cmd.SET_TIME_OF_DAY(hours, minutes)
    Clock.set(hours, minutes)
end
Cmd.ported.SET_TIME_OF_DAY = true

function Cmd.GET_TIME_OF_DAY()
    return Clock.get()
end
Cmd.ported.GET_TIME_OF_DAY = true

function Cmd.GET_MINUTES_TO_TIME_OF_DAY(hours, minutes)
    return Clock.minutesUntil(hours, minutes)
end
Cmd.ported.GET_MINUTES_TO_TIME_OF_DAY = true

function Cmd.STORE_CLOCK()
    Clock.store()
end
Cmd.ported.STORE_CLOCK = true

function Cmd.RESTORE_CLOCK()
    Clock.restore()
end
Cmd.ported.RESTORE_CLOCK = true

-- The streaming requests. The model id is the script's own: a negative one
-- names an entry in the object table, which Streaming.request resolves.
function Cmd.REQUEST_MODEL(model)
    Streaming.request(model)
end
Cmd.ported.REQUEST_MODEL = true

function Cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    Streaming.release(model)
end
Cmd.ported.MARK_MODEL_AS_NO_LONGER_NEEDED = true

function Cmd.LOAD_ALL_MODELS_NOW()
    Streaming.loadAll()
end
Cmd.ported.LOAD_ALL_MODELS_NOW = true

function Cmd.HAS_MODEL_LOADED(model)
    return Streaming.isLoaded(model)
end
Cmd.ported.HAS_MODEL_LOADED = true

function Cmd.LOAD_SCENE(x, y, z)
    Streaming.loadScene(x, y, z)
end
Cmd.ported.LOAD_SCENE = true

function Cmd.REQUEST_ANIMATION(key)
    Streaming.requestAnim(key)
end
Cmd.ported.REQUEST_ANIMATION = true

function Cmd.REMOVE_ANIMATION(key)
    Streaming.removeAnim(key)
end
Cmd.ported.REMOVE_ANIMATION = true

function Cmd.SET_AREA_VISIBLE(area)
    Streaming.setAreaVisible(area)
end
Cmd.ported.SET_AREA_VISIBLE = true

-- The player. The first number is the player index, the way the opcodes take
-- it; everything else follows it.
function Cmd.ALTER_WANTED_LEVEL(player, level)
    Player.setWanted(player, level)
end
Cmd.ported.ALTER_WANTED_LEVEL = true

function Cmd.ALTER_WANTED_LEVEL_NO_DROP(player, level)
    Player.setWantedNoDrop(player, level)
end
Cmd.ported.ALTER_WANTED_LEVEL_NO_DROP = true

function Cmd.CLEAR_WANTED_LEVEL(player)
    Player.clearWanted(player)
end
Cmd.ported.CLEAR_WANTED_LEVEL = true

function Cmd.IS_WANTED_LEVEL_GREATER(player, level)
    return Player.wanted(player) > level
end
Cmd.ported.IS_WANTED_LEVEL_GREATER = true

function Cmd.MAKE_PLAYER_FIRE_PROOF(player, on)
    Player.fireProof(player, on ~= 0)
end
Cmd.ported.MAKE_PLAYER_FIRE_PROOF = true

function Cmd.INCREASE_PLAYER_MAX_HEALTH(player, amount)
    Player.maxHealth(player, amount)
end
Cmd.ported.INCREASE_PLAYER_MAX_HEALTH = true

function Cmd.INCREASE_PLAYER_MAX_ARMOUR(player, amount)
    Player.maxArmour(player, amount)
end
Cmd.ported.INCREASE_PLAYER_MAX_ARMOUR = true

function Cmd.GET_PLAYER_COORDINATES(player)
    return Player.coords(player)
end
Cmd.ported.GET_PLAYER_COORDINATES = true

-- Characters and vehicles: the handle the opcodes use is a pool slot, and the
-- object API already turns one into an object, so these are a lookup and a
-- method call. An invalid handle returns nothing instead of crashing.
function Cmd.GET_CHAR_COORDINATES(handle)
    local ped = Game.ped(handle)
    if ped == nil then return 0.0, 0.0, 0.0 end
    local p = ped:getPosition()
    return p.x, p.y, p.z
end
Cmd.ported.GET_CHAR_COORDINATES = true

function Cmd.SET_CHAR_COORDINATES(handle, x, y, z)
    local ped = Game.ped(handle)
    if ped ~= nil then ped:setPosition(x, y, z) end
end
Cmd.ported.SET_CHAR_COORDINATES = true

-- Headings: the byte code works in degrees, 0..360, and the object API works in
-- radians. The conversion lives here so the object API keeps one unit.
local function degrees(radians)
    local deg = math.deg(radians)
    if deg < 0.0 then deg = deg + 360.0 end
    if deg > 360.0 then deg = deg - 360.0 end
    return deg
end

function Cmd.GET_CHAR_HEADING(handle)
    local ped = Game.ped(handle)
    if ped == nil then return 0.0 end
    if ped:isInVehicle() then
        local car = ped:getVehicle()
        if car ~= nil then return degrees(car:getHeading()) end
    end
    return degrees(ped:getHeading())
end
Cmd.ported.GET_CHAR_HEADING = true

function Cmd.SET_CHAR_HEADING(handle, heading)
    local ped = Game.ped(handle)
    -- a ped in a car does not turn, the car does
    if ped ~= nil and not ped:isInVehicle() then
        ped:setHeading(math.rad(heading))
    end
end
Cmd.ported.SET_CHAR_HEADING = true

function Cmd.GET_CHAR_HEALTH(handle)
    local ped = Game.ped(handle)
    if ped == nil then return 0 end
    return math.floor(ped:getHealth())
end
Cmd.ported.GET_CHAR_HEALTH = true

function Cmd.SET_CHAR_HEALTH(handle, health)
    local ped = Game.ped(handle)
    if ped ~= nil then ped:setHealth(health) end
end
Cmd.ported.SET_CHAR_HEALTH = true

function Cmd.GET_CHAR_ARMOUR(handle)
    local ped = Game.ped(handle)
    if ped == nil then return 0 end
    return math.floor(ped:getArmour())
end
Cmd.ported.GET_CHAR_ARMOUR = true

function Cmd.SET_CHAR_ARMOUR(handle, armour)
    local ped = Game.ped(handle)
    if ped ~= nil then ped:setArmour(armour) end
end
Cmd.ported.SET_CHAR_ARMOUR = true

function Cmd.IS_CHAR_IN_CAR(handle)
    local ped = Game.ped(handle)
    return ped ~= nil and ped:isInVehicle()
end
Cmd.ported.IS_CHAR_IN_CAR = true

function Cmd.GET_CAR_COORDINATES(handle)
    local car = Game.vehicle(handle)
    if car == nil then return 0.0, 0.0, 0.0 end
    local p = car:getPosition()
    return p.x, p.y, p.z
end
Cmd.ported.GET_CAR_COORDINATES = true

function Cmd.SET_CAR_COORDINATES(handle, x, y, z)
    local car = Game.vehicle(handle)
    if car ~= nil then car:setPosition(x, y, z) end
end
Cmd.ported.SET_CAR_COORDINATES = true

function Cmd.GET_CAR_HEADING(handle)
    local car = Game.vehicle(handle)
    if car == nil then return 0.0 end
    return degrees(car:getHeading())
end
Cmd.ported.GET_CAR_HEADING = true

function Cmd.SET_CAR_HEADING(handle, heading)
    local car = Game.vehicle(handle)
    if car ~= nil then car:setHeading(math.rad(heading)) end
end
Cmd.ported.SET_CAR_HEADING = true

function Cmd.GET_CAR_HEALTH(handle)
    local car = Game.vehicle(handle)
    if car == nil then return 0 end
    return math.floor(car:getHealth())
end
Cmd.ported.GET_CAR_HEALTH = true

function Cmd.SET_CAR_HEALTH(handle, health)
    local car = Game.vehicle(handle)
    if car ~= nil then car:setHealth(health) end
end
Cmd.ported.SET_CAR_HEALTH = true

-- Pickups. The z the script gives may be a 2D position (0 or below the map),
-- which Pickups turns into the ground height; a create returns the handle the
-- byte code would have stored.
function Cmd.CREATE_MONEY_PICKUP(x, y, z, quantity)
    return Pickups.money(x, y, z, quantity)
end
Cmd.ported.CREATE_MONEY_PICKUP = true

function Cmd.CREATE_PICKUP(model, type, x, y, z)
    return Pickups.create(model, type, x, y, z, 0)
end
Cmd.ported.CREATE_PICKUP = true

-- the ammo is the quantity, so the two forms only differ in which slot it is in
function Cmd.CREATE_PICKUP_WITH_AMMO(model, type, ammo, x, y, z)
    return Pickups.create(model, type, x, y, z, ammo)
end
Cmd.ported.CREATE_PICKUP_WITH_AMMO = true

function Cmd.REMOVE_PICKUP(handle)
    Pickups.remove(handle)
end
Cmd.ported.REMOVE_PICKUP = true

function Cmd.HAS_PICKUP_BEEN_COLLECTED(handle)
    return Pickups.isCollected(handle)
end
Cmd.ported.HAS_PICKUP_BEEN_COLLECTED = true

function Cmd.IS_ANY_PICKUP_AT_COORDS(x, y, z)
    return Pickups.anyAt(x, y, z)
end
Cmd.ported.IS_ANY_PICKUP_AT_COORDS = true

-- Spheres are trigger volumes. The byte code named one by the address of the
-- next command; here a counter names it, which is what the converted script
-- keeps in the variable the byte code would have written the handle to.
local sphereId = 0

function Cmd.ADD_SPHERE(x, y, z, radius)
    sphereId = sphereId + 1
    return Script.addSphere(sphereId, x, y, z, radius)
end
Cmd.ported.ADD_SPHERE = true

function Cmd.REMOVE_SPHERE(sphere)
    Script.removeSphere(sphere)
end
Cmd.ported.REMOVE_SPHERE = true

-- Objects: created in the world and identified by a pool handle, exactly like
-- the byte code did.
function Cmd.CREATE_OBJECT(model, x, y, z)
    return Objects.create(model, x, y, z)
end
Cmd.ported.CREATE_OBJECT = true

function Cmd.DELETE_OBJECT(handle)
    Objects.remove(handle)
end
Cmd.ported.DELETE_OBJECT = true

-- Vehicles: create is the opcode's own setup (abandoned, locked, autopilot
-- cleared), and it returns the handle the byte code would have stored.
function Cmd.CREATE_CAR(model, x, y, z)
    return Vehicles.create(model, x, y, z)
end
Cmd.ported.CREATE_CAR = true

function Cmd.DELETE_CAR(handle)
    Vehicles.remove(handle)
end
Cmd.ported.DELETE_CAR = true

function Cmd.DELETE_CHAR(handle)
    Script.removePed(handle)
end
Cmd.ported.DELETE_CHAR = true

-- CREATE_CHAR stays on the generated table for now. Peds.create is written
-- (src/script/LuaPeds.cpp) but every test crashed: the script model id goes
-- through CModelRegistry::ForScript, which expects the id the .scm used, and
-- with mods moving models a value that is already a slot does not survive it.
-- It needs a converted mission (which passes script ids) to verify.

Cmd.ported.CLEAR_THIS_BIG_PRINT = true
Cmd.ported.REMOVE_BLIP = true
Cmd.ported.CHANGE_BLIP_SCALE = true
Cmd.ported.CHANGE_BLIP_COLOUR = true
Cmd.ported.CHANGE_BLIP_DISPLAY = true
Cmd.ported.DIM_BLIP = true
