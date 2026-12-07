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

local save = save
local rawWrite, rawRead = save.write, save.read
local rawExists, rawRemove = save.exists, save.remove

save.version = 1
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
--- left alone, so an older save still loads after a new system is added.
---@param data table
function save.restore(data)
    if type(data) ~= "table" or data.format ~= save.format then
        return false, "not a save of this game"
    end
    if type(data.version) ~= "number" or data.version > save.version then
        return false, "a newer save than this build"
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

--- Writes the current state to a slot.
---@param slot integer
---@return boolean ok
function save.write(slot)
    local bytes = serialize.encode(save.snapshot())
    -- the engine writes the header the slot list shows: which story, the
    -- mission it was made in, and the money
    local ok = rawWrite(slot, bytes, save.story.mission or "", cmd.STORE_SCORE(0))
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
        return false
    end
    local data, err = serialize.decode(bytes)
    if data == nil then
        print("save: " .. tostring(err))
        return false
    end
    local ok = save.restore(data)
    if ok then
        game.emit("load")
    end
    return ok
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

-- The state of the world as Lua can see it. The pools (vehicles, peds,
-- objects) are not here yet: they are the engine's, and will be written as
-- named records in a section of their own.
save.register("player", function()
    local x, y, z = cmd.GET_PLAYER_COORDINATES(0)
    local ped = game.player()
    return {
        position = { x, y, z },
        health = cmd.GET_PLAYER_HEALTH(0),
        -- no opcode reads the player's armour, the ped object does, and the
        -- player's ped is the one game.player() hands out
        armour = ped ~= nil and ped:getArmour() or nil,
        money = cmd.STORE_SCORE(0),
    }
end, function(data)
    if not cmd.IS_PLAYER_PLAYING(0) then
        return
    end
    if data.position ~= nil then
        cmd.SET_PLAYER_COORDINATES(0, data.position[1], data.position[2], data.position[3])
    end
    if data.health ~= nil then
        cmd.SET_PLAYER_HEALTH(0, data.health)
    end
    if data.armour ~= nil then
        local ped = game.player()
        if ped ~= nil then
            ped:setArmour(data.armour)
        end
    end
    if data.money ~= nil then
        cmd.ADD_SCORE(0, data.money - cmd.STORE_SCORE(0))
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

-- Story progress: ids and flags, never code. core/mission.lua writes the
-- mission fields as a mission starts and ends, so a save made during a mission
-- and one made after it both say what actually happened; the money is the
-- score, read at the moment of the save.
---@class saveStory
---@field phase "free"|"mission" "mission" while a Lua mission is running
---@field mission? string the running mission's id, absent when none is
---@field completed table<string, boolean> the mission ids that were passed
---@field money integer the score at the moment the save was written

---@type saveStory
save.story = save.story or { phase = "free", mission = nil, completed = {}, money = 0 }

save.register("story", function()
    -- the score is the only copy of the money: read it now rather than store
    -- what the last save said
    save.story.money = cmd.STORE_SCORE(0)
    return save.story
end, function(data)
    -- a load does not put a mission back: the script that was running is not
    -- restored, only what it finished. A mission running right now keeps its
    -- place, which is the case where the story got that far before the load
    local running = save.story.phase == "mission" and save.story.mission or nil
    save.story = {
        phase = running ~= nil and "mission" or "free",
        mission = running,
        completed = data.completed or {},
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
    if not cmd.IS_PLAYER_PLAYING(0) then
        return nil
    end
    local list = {}
    for weapon = FIRST_WEAPON, LAST_WEAPON do
        if cmd.HAS_PLAYER_GOT_WEAPON(0, weapon) then
            list[#list + 1] = {
                weapon = weapon,
                ammo = cmd.GET_AMMO_IN_PLAYER_WEAPON(0, weapon),
            }
        end
    end
    return { list = list, current = cmd.GET_CURRENT_PLAYER_WEAPON(0) }
end, function(data)
    if not cmd.IS_PLAYER_PLAYING(0) then
        return
    end
    -- emptied first: the saved list is the whole loadout, and a give into an
    -- empty slot takes its ammo as given instead of adding to what was there
    cmd.REMOVE_ALL_PLAYER_WEAPONS(0)
    for _, entry in ipairs(data.list or {}) do
        cmd.GIVE_WEAPON_TO_PLAYER(0, entry.weapon, entry.ammo or 0)
    end
    -- the give leaves its own choice selected; put back the one saved. The
    -- opcode moves the selection, it does not put a model in the player's hand
    if data.current ~= nil then
        cmd.SET_CURRENT_PLAYER_WEAPON(0, data.current)
    end
end)

-- The wanted level, 0 (clean) to 6 (the most the game has). Only the level is
-- kept: the crimes behind it are the engine's queue and are not part of what a
-- load should bring back. Restoring it is the same call a script makes, so the
-- police react to the level from then on the way they always do.
---@class saveWanted
---@field level integer 0..6

save.register("wanted", function()
    if not cmd.IS_PLAYER_PLAYING(0) then
        return nil
    end
    return { level = cmd.STORE_WANTED_LEVEL(0) }
end, function(data)
    if not cmd.IS_PLAYER_PLAYING(0) then
        return
    end
    local level = data.level or 0
    if level < 0 then
        level = 0
    elseif level > 6 then
        level = 6
    end
    if level == 0 then
        cmd.CLEAR_WANTED_LEVEL(0)
    else
        cmd.ALTER_WANTED_LEVEL(0, level)
    end
end)

return save
