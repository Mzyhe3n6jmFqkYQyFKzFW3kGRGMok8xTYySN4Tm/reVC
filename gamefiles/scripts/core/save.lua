---@class SaveSection
---@field name string section name, what the file calls it
---@field get fun(): table|nil everything this part of the game wants kept
---@field set fun(data: table) puts it back

-- The save file: one Lua table, turned into bytes by core/serialize and
-- written by the engine.
--
--   Save.write(slot)   -- 0..99, saves/slot<N>.vsav
--   Save.read(slot)    -- true when a save was there and was read
--   Save.exists(slot)
--   Save.remove(slot)
--
-- A save is a set of sections, each registered by the thing that owns the
-- data:
--
--   Save.register("story", function() return { phase = Story.phase } end,
--                           function(data) Story.phase = data.phase end)
--
-- What is stored is the state, never the code: a mission is an id, not a line
-- of a script, and a model is a name, not the slot number the IDE happened to
-- give it. Changing a mission's script therefore does not invalidate a save.
--
-- The old format and its files (GTAVCsf*.b) are not read or written at all.
local Serialize = require("core.serialize")

local Save = Save
local rawWrite, rawRead = Save.write, Save.read
local rawExists, rawRemove = Save.exists, Save.remove

Save.version = 1
Save.format = "revc-save"

---@type table<string, SaveSection>
local sections = {}

--- Sections in a fixed order, so the same state writes the same bytes.
local order = {}

--- Registers the state of one system.
---@param name string
---@param get fun(): table|nil
---@param set fun(data: table)
function Save.register(name, get, set)
    if sections[name] == nil then
        order[#order + 1] = name
    end
    sections[name] = { name = name, get = get, set = set }
end

--- Everything the registered sections want kept, as one table.
---@return table
function Save.snapshot()
    local data = {
        format = Save.format,
        version = Save.version,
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
function Save.restore(data)
    if type(data) ~= "table" or data.format ~= Save.format then
        return false, "not a save of this game"
    end
    if type(data.version) ~= "number" or data.version > Save.version then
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
function Save.write(slot)
    local bytes = Serialize.encode(Save.snapshot())
    return rawWrite(slot, bytes)
end

--- Reads a slot and restores it.
---@param slot integer
---@return boolean ok
function Save.read(slot)
    local bytes = rawRead(slot)
    if bytes == nil then
        return false
    end
    local data, err = Serialize.decode(bytes)
    if data == nil then
        print("save: " .. tostring(err))
        return false
    end
    return Save.restore(data)
end

---@param slot integer
---@return boolean
function Save.exists(slot)
    return rawExists(slot)
end

---@param slot integer
---@return boolean
function Save.remove(slot)
    return rawRemove(slot)
end

-- The state of the world as Lua can see it. The pools (vehicles, peds,
-- objects) are not here yet: they are the engine's, and will be written as
-- named records in a section of their own.
Save.register("player", function()
    local x, y, z = Cmd.GET_PLAYER_COORDINATES(0)
    return {
        position = { x, y, z },
        health = Cmd.GET_PLAYER_HEALTH(0),
        money = Cmd.STORE_SCORE(0),
    }
end, function(data)
    if not Cmd.IS_PLAYER_PLAYING(0) then
        return
    end
    if data.position ~= nil then
        Cmd.SET_PLAYER_COORDINATES(0, data.position[1], data.position[2], data.position[3])
    end
    if data.health ~= nil then
        Cmd.SET_PLAYER_HEALTH(0, data.health)
    end
    if data.money ~= nil then
        Cmd.ADD_SCORE(0, data.money - Cmd.STORE_SCORE(0))
    end
end)

Save.register("clock", function()
    local hours, minutes = Game.getClock()
    return { hours = hours, minutes = minutes, weather = Game.weather() }
end, function(data)
    if data.hours ~= nil then
        Game.setClock(data.hours, data.minutes or 0)
    end
end)

-- Story progress: ids and flags, never code.
Save.story = Save.story or { phase = "free", mission = nil, completed = {}, money = 0 }
Save.register("story", function()
    return Save.story
end, function(data)
    Save.story = data
end)

return Save
