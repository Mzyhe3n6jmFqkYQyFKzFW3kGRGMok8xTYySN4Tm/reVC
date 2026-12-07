-- The entities a mission created, so they go away when it ends.
--
-- The engine has a cleanup list of its own (CMissionCleanUp) and keeps doing
-- the rest of the mission teardown - density, camera, weather, the wanted
-- level - but the list itself is here now, because the script that created
-- the entity is Lua and the handles it gets are Lua's to remember.
--
-- cmd.lua tells this module what a mission created (only while a mission
-- thread is running), hasFinished deletes them through the ordinary opcodes,
-- and the engine's MISSION_HAS_FINISHED then finds nothing left of them.

local missions = missions

local list = {}

--- A mission created something.
---@param handle integer
---@param kind "ped"|"vehicle"|"object"
function missions.add(handle, kind)
    if handle == nil or handle < 0 then
        return
    end
    list[#list + 1] = { handle = handle, kind = kind }
end

--- How many entities the running mission still has.
---@return integer
function missions.entities()
    return #list
end

--- Deletes every entity the mission created and forgets the list.
function missions.clearEntities()
    for i = 1, #list do
        local entity = list[i]
        if entity.kind == "ped" then
            cmd.DELETE_CHAR(entity.handle)
        elseif entity.kind == "vehicle" then
            cmd.DELETE_CAR(entity.handle)
        elseif entity.kind == "object" then
            cmd.DELETE_OBJECT(entity.handle)
        end
    end
    list = {}
end

return missions
