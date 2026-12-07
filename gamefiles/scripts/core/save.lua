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
    return {
        position = { x, y, z },
        health = cmd.GET_PLAYER_HEALTH(0),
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

-- story progress: ids and flags, never code.
save.story = save.story or { phase = "free", mission = nil, completed = {}, money = 0 }
save.register("story", function()
    return save.story
end, function(data)
    save.story = data
end)

return save
