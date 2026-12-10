---@class SaveSection
---@field name string section name, what the file calls it
---@field get fun(): table|nil everything this part of the game wants kept
---@field set fun(data: table) puts it back

-- The save file: one Lua table, turned into bytes by core/serialize and
-- written by the engine.
--
--   save.write(slot)   -- 1..100, saves/<story>-slot<N>.vsav
--   save.read(slot)    -- true when a save was there and was read
--   save.exists(slot)
--   save.remove(slot)
--   save.slots()       -- the story's saves: slot, mission, date, money
--
-- A save belongs to the story it was made in, and the name says so:
-- saves/main-slot1.vsav next to saves/freeroam-slot1.vsav. The story is the
-- name the manifest gives it (scripts/manifest.toml), so two campaigns have two
-- lists and cannot overwrite each other.
--
-- A save is a set of sections, each registered by the thing that owns the
-- data:
--
--   save.register("story", function() return { phase = story.phase } end,
--                           function(data) story.phase = data.phase end)
--
-- What is stored is the state, never the code: a mission is an id, not a line
-- of a script, and a model is a name, not the slot number the IDE happened to
-- give it. Changing a mission's script therefore does not invalidate a save.
--
-- The old format and its files (GTAVCsf*.b) are not read or written at all.
local serialize = require("core.serialize")
local timers = require("core.timers")

local save = save
local rawWrite, rawRead = save.write, save.read
local rawExists, rawRemove = save.exists, save.remove
local rawPath = save.path

-- The format the file carries. The header in LuaSave.cpp has the same number
-- and reads exactly it: this one is the payload's own check (the table inside
-- the file), and a mismatch is refused the same way - one line, an empty slot.
save.version = 2
save.format = "revc-save"

---@type table<string, SaveSection>
local sections = {}

--- Sections in a fixed order, so the same state writes the same bytes.
local order = {}

--- Registers the state of one system.
---@param name string
---@param get fun(): table|nil
---@param set fun(data: table)
function save.register(name, get, set)
    if sections[name] == nil then
        order[#order + 1] = name
    end
    sections[name] = { name = name, get = get, set = set }
end

--- Everything the registered sections want kept, as one table.
---@return table
function save.snapshot()
    local data = {
        format = save.format,
        version = save.version,
        sections = {},
    }
    for _, name in ipairs(order) do
        local section = sections[name]
        local ok, value = pcall(section.get)
        if ok and value ~= nil then
            data.sections[name] = value
        elseif not ok then
            print("save: section " .. name .. ": " .. tostring(value))
        end
    end
    return data
end

--- Restores every section the save holds. A section the save does not have is
--- left alone, so what it would have put back keeps what the world's start made
--- (a save without the timers section loads with no timers on screen).
---@param data table
---@return boolean ok
---@return string|nil why
function save.restore(data)
    if type(data) ~= "table" or data.format ~= save.format then
        return false, "it is not a save of this game"
    end
    if type(data.version) ~= "number" or data.version ~= save.version then
        return false, "it is save format " .. tostring(data.version) ..
                          ", and this build reads " .. save.version
    end
    for _, name in ipairs(order) do
        local section = sections[name]
        local value = data.sections[name]
        if section ~= nil and value ~= nil then
            local ok, err = pcall(section.set, value)
            if not ok then
                print("save: cannot restore " .. name .. ": " .. tostring(err))
            end
        end
    end
    return true
end

--- A file that is there but cannot be read: one line in the log naming it and
--- why, and the slot is empty for the rest of the run. Nothing is deleted,
--- renamed or rewritten - the file is not this build's to load, and the next
--- build reads it exactly the same way.
---@param slot integer
---@param why string
---@return boolean ok always false
function save.refuse(slot, why)
    print("save: " .. rawPath(slot) .. " is not loaded: " .. why)
    return false
end

--- Writes the current state to a slot.
---@param slot integer
---@return boolean ok
function save.write(slot)
    local bytes = serialize.encode(save.snapshot())
    -- the engine writes the header the slot list shows: which story, the
    -- mission it was made in, and the money
    local ok = rawWrite(slot, bytes, save.story.mission or "", stats.storeScore(0))
    if ok then
        game.emit("save")
    end
    return ok
end

--- Reads a slot and restores it.
---@param slot integer
---@return boolean ok
function save.read(slot)
    local bytes = rawRead(slot)
    if bytes == nil then
        -- no file there, or the engine refused it and said which and why
        return false
    end
    local data, err = serialize.decode(bytes)
    if data == nil then
        return save.refuse(slot, "it does not parse: " .. tostring(err))
    end
    local ok, why = save.restore(data)
    if not ok then
        return save.refuse(slot, tostring(why))
    end
    game.emit("load")
    return true
end

---@param slot integer
---@return boolean
function save.exists(slot)
    return rawExists(slot)
end

---@param slot integer
---@return boolean
function save.remove(slot)
    return rawRemove(slot)
end

-- The state of the world. The player's own record comes first, then the world
-- the scripts made.

save.register("player", function()
    local x, y, z = player.coords(0)
    local ped = game.player()
    return {
        position = { x, y, z },
        health = player.getHealth(0),
        -- no opcode reads the player's armour, the ped object does, and the
        -- player's ped is the one game.player() hands out
        armour = ped ~= nil and ped:getArmour() or nil,
        money = stats.storeScore(0),
    }
end, function(data)
    if not player.isPlaying(0) then
        return
    end
    if data.position ~= nil then
        player.setCoordinates(0, data.position[1], data.position[2], data.position[3])
    end
    if data.health ~= nil then
        player.setHealth(0, data.health)
    end
    if data.armour ~= nil then
        local ped = game.player()
        if ped ~= nil then
            ped:setArmour(data.armour)
        end
    end
    if data.money ~= nil then
        stats.addScore(0, data.money - stats.storeScore(0))
    end
end)

save.register("clock", function()
    local hours, minutes = game.getClock()
    return { hours = hours, minutes = minutes, weather = game.weather() }
end, function(data)
    if data.hours ~= nil then
        game.setClock(data.hours, data.minutes or 0)
    end
end)

-- The clock in the corner of the HUD and the counters beside it. The SCM kept
-- their numbers in its variable space and nothing carried them across a load,
-- so a mission that was mid-countdown after a load had no timer at all. A timer
-- owns its number now (src/control/OnscreenTimer.h), so what is written is the
-- timer and not a variable:
--
--   timers = {
--       frozen = false,
--       clocks = {
--           { id = 100, value = 45000, goingDown = true, text = "TIMER" },
--       },
--       counters = {
--           { id = 200, value = 7, type = 0, pos = 0, text = "PKGS" },
--       },
--   }
--
-- `id` is the slot of the variable the script shows, which is the stable key a
-- save can name (the byte offset it used to key them by means nothing now);
-- `value` is what is on screen (milliseconds for a clock, a plain number for a
-- counter); `goingDown` is which way the clock counts; `type` is a number or a
-- bar and `pos` the row a counter is drawn in; `text` is the key of the label,
-- absent when the timer has none. Freezing is the engine's one flag for every
-- timer, so it is the section's.
--
-- A save without the section loads with no timers, which is what the world's
-- start makes: nothing here runs, and the HUD is as bare as a new game's.
save.register("timers", function()
    return timers.snapshot()
end, function(data)
    timers.restore(data)
end)

-- Story progress: ids and flags, never code. core/mission.lua writes the
-- mission fields as a mission starts and ends, and core/campaign.lua reads them
-- to decide what is on offer, so a save made during a mission and one made after
-- it both say what actually happened; the money is the score, read at the
-- moment of the save.
--
-- What a mission is, as far as the file is concerned:
--
--   passed     its id is in completed
--   failed     its id is in failed, and it is offered again, the way main.scm
--              leaves $passed_<name> at 0 and keeps the contact point up
--   running    phase is "mission" and mission is its id
--   available  nothing is stored for it: whether a mission is on offer follows
--              from the ids it requires, so a stored copy could only disagree
--   locked     the same, the other way round
--
-- A mission is an id and never a script position, so rewriting a mission does
-- not invalidate a save. The save has to say which ids were opened by something
-- other than a pass (unlocked), because that has no other source: it is
-- main.scm's `$222 = 1`, a story opening a mission by hand.
--
--   story = {
--       phase    = "free",                 -- "mission" while one runs
--       mission  = nil,                    -- the running mission's id
--       completed = { HOTEL = true },      -- passed
--       failed    = { LAWYER1 = true },    -- last attempt lost, offered again
--       unlocked  = { LAWYER2 = true },    -- opened by the story, not by a pass
--       money     = 1250,                  -- the score when it was written
--   }
--
-- A save from before failed and unlocked existed has neither and starts them
-- empty, which is why they are read with `or {}` and not required.
---@class saveStory
---@field phase "free"|"mission" "mission" while a Lua mission is running
---@field mission? string the running mission's id, absent when none is
---@field completed table<string, boolean> the mission ids that were passed
---@field failed table<string, boolean> the mission ids whose last attempt was lost
---@field unlocked table<string, boolean> ids the story opened without a pass
---@field money integer the score at the moment the save was written

---@type saveStory
save.story = save.story or { phase = "free", mission = nil, completed = {},
                             failed = {}, unlocked = {}, money = 0 }

-- A new game starts the story from nothing. BeginGame emits "init" before the
-- story script starts, and a load is applied a frame or more after it (the
-- engine waits for the player to exist before it reads the file), so clearing
-- here is right for both paths: a load puts its own story section back a moment
-- later, and a new game has none. Without it a game started after another one
-- in the same process would inherit the progress of the one before, because the
-- Lua state outlives the world.
--
-- This file is run twice, once by the engine bringing the Lua state up and once
-- by the first script that requires it, so the hook is registered by the first
-- of those only.
if save.storyHooked == nil then
    save.storyHooked = true
    game.on("init", function()
        save.story = { phase = "free", mission = nil, completed = {}, failed = {},
                       unlocked = {}, money = 0 }
    end)
end

save.register("story", function()
    -- the score is the only copy of the money: read it now rather than store
    -- what the last save said
    save.story.money = stats.storeScore(0)
    return save.story
end, function(data)
    -- a load does not put a mission back: the script that was running is not
    -- restored, only what it finished. A mission that is still running here
    -- keeps its place, which is a save read by hand; the game's own load
    -- restarts the world, and "init" has cleared this before the file is read
    local running = save.story.phase == "mission" and save.story.mission or nil
    save.story = {
        phase = running ~= nil and "mission" or "free",
        mission = running,
        completed = data.completed or {},
        failed = data.failed or {},
        unlocked = data.unlocked or {},
        money = data.money or 0,
    }
end)

-- The player's weapons. The id is the weapon's own number, the one the game's
-- data files and the opcodes use (eWeaponType: 1 is the knuckleduster, 36 the
-- camera), so it outlives the order the models happen to be in; a slot number
-- would not. The count is the engine's WEAPONTYPE_TOTALWEAPONS, which no
-- binding exposes, hence the literal. 0 is unarmed and every empty slot answers
-- as unarmed, so the search starts above it.
local FIRST_WEAPON = 1
local LAST_WEAPON = 36

---@class saveWeapon
---@field weapon integer weapon id, 1..36
---@field ammo integer rounds, total

---@class saveWeapons
---@field list saveWeapon[] every weapon the player had
---@field current integer the id of the one in hand, 0 for fists

save.register("weapons", function()
    if not player.isPlaying(0) then
        return nil
    end
    local list = {}
    for weapon = FIRST_WEAPON, LAST_WEAPON do
        if player.hasGotWeapon(0, weapon) then
            list[#list + 1] = {
                weapon = weapon,
                ammo = player.getAmmoInWeapon(0, weapon),
            }
        end
    end
    return { list = list, current = player.getCurrentWeapon(0) }
end, function(data)
    if not player.isPlaying(0) then
        return
    end
    -- emptied first: the saved list is the whole loadout, and a give into an
    -- empty slot takes its ammo as given instead of adding to what was there
    player.removeAllWeapons(0)
    for _, entry in ipairs(data.list or {}) do
        player.giveWeapon(0, entry.weapon, entry.ammo or 0)
    end
    -- the give leaves its own choice selected; put back the one saved. The
    -- opcode moves the selection, it does not put a model in the player's hand
    if data.current ~= nil then
        player.setCurrentWeapon(0, data.current)
    end
end)

-- The wanted level, 0 (clean) to 6 (the most the game has). Only the level is
-- kept: the crimes behind it are the engine's queue and are not part of what a
-- load should bring back. Restoring it is the same call a script makes, so the
-- police react to the level from then on the way they always do.
---@class saveWanted
---@field level integer 0..6

save.register("wanted", function()
    if not player.isPlaying(0) then
        return nil
    end
    return { level = player.wanted(0) }
end, function(data)
    if not player.isPlaying(0) then
        return
    end
    local level = data.level or 0
    if level < 0 then
        level = 0
    elseif level > 6 then
        level = 6
    end
    if level == 0 then
        player.clearWanted(0)
    else
        player.setWanted(0, level)
    end
end)

-- The world the scripts made: their cars, their characters, their objects and
-- their blips. Every world section is one list of records, exactly what the
-- module's list() reports, so what is written is what the engine calls a
-- script's:
--
--   vehicles  { handle, model, x, y, z, heading, health }
--   peds      { handle, model, pedType, x, y, z, heading, health }
--   objects   { handle, model, x, y, z, heading }
--   blips     { kind, x, y, z, display, sprite, colour, scale, brightness,
--               shortRange, entity? }
--
-- A handle is the one the entity had when the save was written, and a load
-- gives it another one. Each world section therefore remembers what it turned
-- each handle into, and the blips section, which runs last, uses that to put an
-- entity blip back on the entity that came back. A record that cannot be
-- created is skipped and logged: one bad model must not cost the rest of the
-- load. A section the save does not have is left alone, which is what keeps an
-- older save loadable.
--
-- A ped that was in a car is written as the ped it is, in its own section. The
-- seat it was in is not part of this: the car comes back empty and the ped
-- comes back standing where the car is. Putting the driver and the passengers
-- back needs the seat number per ped, which the bindings do not carry; that is
-- the next pass.

--- old handle -> new handle, per kind, for the blips section
local restored = { vehicle = {}, ped = {}, object = {} }

--- Takes away every entity a module lists: what the new game's start put there
--- is what the save's own records are about to put back.
---@param module table vehicles, peds or objects
local function removeListed(module)
    for _, entry in ipairs(module.list()) do
        pcall(module.remove, entry.handle)
    end
end

save.register("vehicles", function()
    return { list = vehicles.list() }
end, function(data)
    restored.vehicle = {}
    removeListed(vehicles)
    for _, entry in ipairs(data.list or {}) do
        -- The list writes the slot a car had, and the create takes a name:
        -- models.nameOf is the slot -> name lookup, and a record written with a
        -- name already (a save from after the move to names) comes back as it
        -- is.
        local ok, handle = pcall(vehicles.create, models.nameOf(entry.model), entry.x,
                                  entry.y, entry.z, entry.heading, entry.health)
        if ok and handle ~= nil and handle >= 0 then
            restored.vehicle[entry.handle] = handle
        else
            print("save: cannot restore vehicle " .. tostring(entry.model) .. ": " .. tostring(handle))
        end
    end
end)

save.register("peds", function()
    return { list = peds.list() }
end, function(data)
    restored.ped = {}
    removeListed(peds)
    for _, entry in ipairs(data.list or {}) do
        local ok, handle = pcall(peds.create, entry.pedType, models.nameOf(entry.model),
                                 entry.x, entry.y, entry.z, entry.heading, entry.health)
        if ok and handle ~= nil and handle >= 0 then
            restored.ped[entry.handle] = handle
        else
            print("save: cannot restore ped " .. tostring(entry.model) .. ": " .. tostring(handle))
        end
    end
end)

save.register("objects", function()
    return { list = objects.list() }
end, function(data)
    restored.object = {}
    removeListed(objects)
    for _, entry in ipairs(data.list or {}) do
        local ok, handle = pcall(objects.create, models.nameOf(entry.model), entry.x,
                                 entry.y, entry.z, entry.heading)
        if ok and handle ~= nil and handle >= 0 then
            restored.object[entry.handle] = handle
        else
            print("save: cannot restore object " .. tostring(entry.model) .. ": " .. tostring(handle))
        end
    end
end)

-- The blips the scripts put on the map. A blip at a coordinate, short range or
-- not, is written whole and made again with radar.addCoord/addShortRange. A
-- blip that follows an entity keeps the entity's handle, which no load gives
-- back, so it is put on whatever the world sections turned that entity into.
-- One whose entity did not come back (a population ped, the player, a car the
-- save did not keep) is left out and logged: a handle that now means something
-- else would be a marker pointing at the wrong thing.
local ENTITY_KIND = {
    [radar.car] = "vehicle",
    [radar.char] = "ped",
    [radar.object] = "object",
}

save.register("blips", function()
    local list = {}
    for _, blip in ipairs(radar.all()) do
        list[#list + 1] = {
            kind = blip.kind,
            x = blip.x, y = blip.y, z = blip.z,
            display = blip.display,
            sprite = blip.sprite,
            colour = blip.colour,
            scale = blip.scale,
            brightness = blip.brightness,
            shortRange = blip.shortRange,
            entity = blip.entity,
        }
    end
    return { list = list }
end, function(data)
    -- the blips the new game's start made are replaced by the saved ones, so
    -- the same marker is not on the map twice
    for _, blip in ipairs(radar.all()) do
        radar.remove(blip.index)
    end
    for _, entry in ipairs(data.list or {}) do
        local handle
        local entityKind = ENTITY_KIND[entry.kind]
        if entityKind ~= nil then
            local entity = entry.entity ~= nil and restored[entityKind][entry.entity] or nil
            if entity ~= nil then
                handle = radar.addEntity(entry.kind, entity, entry.display)
            else
                print("save: a blip on " .. entityKind .. " " .. tostring(entry.entity) ..
                      " is left out, that entity did not come back")
            end
        elseif entry.shortRange then
            handle = radar.addShortRange(entry.x, entry.y, entry.z, entry.kind, entry.display)
        else
            handle = radar.addCoord(entry.x, entry.y, entry.z, entry.kind, entry.display)
        end
        if handle ~= nil and handle >= 0 then
            if entry.sprite ~= nil then
                radar.sprite(handle, entry.sprite)
            end
            if entry.colour ~= nil then
                radar.colour(handle, entry.colour)
            end
            if entry.scale ~= nil then
                radar.scale(handle, entry.scale)
            end
            if entry.brightness ~= nil then
                radar.brightness(handle, entry.brightness)
            end
        end
    end
end)

-- The engine's own state, which the sections above only half cover: the world
-- sections are what the scripts made this session, and these are the systems
-- the engine keeps for them.
--
--   garages   the doors, their timers, what each garage does and the counters
--   pickups   every pickup slot that holds something, and what was taken
--   zones     the zone values a mission changed, against the world's own setup
--   cranes    what each activated crane is doing and the car it holds
--   generators  how many spawns each car generator has left
--   stats     the player's record, every number of it
--   pedTypes  the player's ped type and skin, and the threat table
--   restart   the restart points a mission added
--   sounds    the looping sounds a script started
--
-- Each of these is one call into the module that owns the system, and a record
-- is a value per garage, pickup, zone, crane or generator rather than a dump of
-- the struct. A section the save does not have is never asked for: an older
-- save leaves the state its own world start made, and nothing here runs.

-- Which garage doors are open and how far, which garage is a bomb shop and
-- which a respray (its type), whether it is deactivated, the car it waits for,
-- and the timer a spray or a bomb is on. The doors themselves are map entities
-- that come back with the world, so only their height is written.
--
--   garages = {
--       bombsFree = false, respraysFree = false,
--       carsCollected = 3, bankVans = 0, policeCars = 1,
--       carTypes = { 1, 0, 0, 0 },
--       list = { { index = 4, type = 5, state = 1, doorPos = 4.0, ... } },
--   }
save.register("garages", function()
    return world.garages()
end, function(data)
    world.setGarages(data)
end)

-- The pickups in the world and the record of what was taken, so a taken one is
-- not put back in the street when the save is loaded. The list is one entry per
-- slot that holds a pickup: its model, type, how much of it is left, its unique
-- id, the time left on it and where it is (the shop and asset pickups also carry
-- their flags and revenue). `taken` is the ring buffer of collected ids the
-- collectable code reads, and the two package counts are what the hidden-package
-- scripts report.
--
-- Every pickup in this game is placed by a script (the world's own start lays
-- out the map's), so the list is all of them: a pickup is only left out when the
-- slot holds nothing (PICKUP_NONE), which is also how a taken one stays taken.
--
--   pickups = {
--       list = { { slot = 3, model = 292, type = 3, quantity = 0,
--                  index = 7, timer = 12500, removed = false,
--                  pos = { x, y, z } } },
--       taken = { 3 | (7 << 16), 0, ... }, takenIndex = 1,
--       packages = 12, packagesTotal = 100,
--   }
save.register("pickups", function()
    return pickups.state()
end, function(data)
    pickups.setState(data)
end)

-- The zone values a mission changes: how much traffic and how many people, the
-- gang and cop densities and the ped group, for the zone entries that differ
-- from what the game itself set up. The zone names and coordinates are the
-- map's and are never written, and an untouched zone is not in the list at all.
--
-- The game's own levels set the whole zone table as their story starts (the
-- converted main.scm does), so the comparison is not against the zone file: the
-- baseline is taken when this world's first save has a started game to compare
-- against, and CTheZones drops it when a level is built. That keeps the section
-- to what a mission changed after the world was set up.
--
--   zones = { list = { { index = 41,
--                        car = { density = 8, cop = 2, gangs = {...},
--                                classes = {...}, boats = {...} },
--                        ped = { density = 6, cop = 1, gangs = {...} },
--                        group = 3 } } }
save.register("zones", function()
    return zones.state()
end, function(data)
    zones.setState(data)
end)

-- What each activated crane is doing and the car it has picked up. The car is
-- a handle the load cannot keep, so it comes back only when the pool still
-- holds that model in that slot; a crane whose car did not come back is left
-- idle rather than reaching for whatever took its place.
--
--   cranes = { count = 3, list = { { index = 0, status = 1, state = 1,
--                                  collected = 2,
--                                  car = { handle = 41, model = 140 } } } }
save.register("cranes", function()
    return cranes.state()
end, function(data)
    cranes.setState(data)
end)

-- The parked cars the map's car generators place: how many spawns each has
-- left, the time left until the next one, and the car it placed, so a generator
-- that already put its car down does not put a second one on top of it.
--
--   generators = { count = 180,
--                  list = { { index = 4, uses = 65535, timer = 400,
--                             handle = 120, model = 152 } } }
save.register("generators", function()
    return vehicles.generators()
end, function(data)
    vehicles.setGenerators(data)
end)

-- The player's record: every number the front end and the stats page read, as
-- the fields they are in the engine, plus the arrays (peds killed by type, the
-- fastest times, the highest scores, the properties owned, the radio stations)
-- and the name of the last mission passed, which the slot list shows.
--
--   stats = { DaysPassed = 4, PeopleKilledByPlayer = 47, ...
--             FastestTimes = { -1, 0, ... }, PropertyOwned = { false, ... } }
save.register("stats", function()
    return stats.state()
end, function(data)
    stats.setState(data)
end)

-- The player's own ped type and the skin his model is built with, and the threat
-- table a mission changes (a gang made to attack the player, a type made to
-- leave him alone). The ped's model *index* is the player model whatever he
-- wears - a change of clothes is a streamed special model set on the same ped -
-- so what is kept is the skin, which is what the front end and a mission set.
--
--   pedTypes = { type = 0, skin = "player", threats = { 0, 0, 1024, ... } }
save.register("pedTypes", function()
    if not player.isPlaying(0) then
        return nil
    end
    return player.pedTypes(0)
end, function(data)
    if not player.isPlaying(0) then
        return
    end
    player.setPedTypes(0, data)
end)

-- The restart points a mission added, which are otherwise only in memory: the
-- hospital and police lists as they were, and the restart that overrides the
-- next death or arrest. The lists are the whole list, so a load replaces the
-- ones the world's start added instead of adding to them.
--
--   restart = {
--       hospital = { { x, y, z, heading }, ... },
--       police   = { { x, y, z, heading }, ... },
--       override = { x, y, z, heading },
--   }
save.register("restart", function()
    return script.restartPoints()
end, function(data)
    script.setRestartPoints(data)
end)

-- The looping sounds a script started (a fire, a machine, a phone). A sound is
-- an id and where it is; the load stops whatever the world's start left and
-- starts these again, so no loop is left playing at nothing.
--
--   sounds = { { id = 20, pos = { x, y, z } }, ... }
save.register("sounds", function()
    return audio.sounds()
end, function(data)
    audio.setSounds(data)
end)

return save
