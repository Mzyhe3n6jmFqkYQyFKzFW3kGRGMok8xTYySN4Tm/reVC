-- The entities a mission created, so they are released when it ends.
--
-- The engine still keeps its own copy of the list (CMissionCleanUp), because
-- collision streaming asks it every frame whether a mission entity needs its
-- collision slot kept alive; that is engine work, not script state. What moved
-- here is the decision at the end of a mission: which entities were the
-- mission's, and what happens to them.
--
-- The list belongs to the mission thread that filled it, never to "the" one
-- mission: a mission only ever releases what it created itself. Two missions do
-- not run at once (mission.lua refuses a second one), so this mostly keeps a
-- thread that was stopped without MISSION_HAS_FINISHED from having its
-- entities taken away by the next mission.
--
-- track/untrack are called from C++ (CMissionCleanup::AddEntityToList and
-- RemoveEntityFromList), so every opcode that creates a mission entity is
-- covered, not only the ones with a Lua wrapper in cmd.lua. The thread a call
-- belongs to is whatever missions.running() names, which is the engine's idea
-- of the running thread - the same answer inside a create opcode and inside
-- the mission body around it.

local missions = missions

-- keyed by the mission thread's name, emptied by releaseEntities
local lists = {}

---@return string|nil the mission thread this call belongs to
local function threadName()
    return missions.running()
end

---@param name string
---@return table
local function listFor(name)
    local list = lists[name]
    if list == nil then
        list = {}
        lists[name] = list
    end
    return list
end

--- The engine says a mission entity exists: this mission created it.
---@param handle integer
---@param kind "ped"|"vehicle"|"object"
function missions.track(handle, kind)
    local name = threadName()
    if name == nil then
        return
    end
    local list = listFor(name)
    list[#list + 1] = { handle = handle, kind = kind }
end

--- The engine says the entity is not a mission's any more.
---@param handle integer
---@param kind "ped"|"vehicle"|"object"
function missions.untrack(handle, kind)
    local name = threadName()
    local list = name and lists[name]
    if list == nil then
        return
    end
    for i = #list, 1, -1 do
        if list[i].handle == handle and list[i].kind == kind then
            table.remove(list, i)
            return
        end
    end
end

--- How many entities the running mission still has.
---@return integer
function missions.entities()
    local name = threadName()
    return name and #listFor(name) or 0
end

--- Hands back everything this mission created, the way the mission end always
--- did: a mission ped becomes a random ped, a mission car a random car, a
--- mission object a temporary one. They are released, not deleted, so a car a
--- mission gave the player is still there when it is over.
---
--- The opcodes do the counters and take the entity off the engine's list as
--- they go, which also untracks it here; the list is copied out first because
--- of that.
function missions.releaseEntities()
    local name = threadName()
    if name == nil then
        return
    end
    local list = lists[name]
    lists[name] = nil
    if list == nil then
        return
    end
    for i = 1, #list do
        local entity = list[i]
        if entity.kind == "ped" then
            cmd.MARK_CHAR_AS_NO_LONGER_NEEDED(entity.handle)
        elseif entity.kind == "vehicle" then
            cmd.MARK_CAR_AS_NO_LONGER_NEEDED(entity.handle)
        elseif entity.kind == "object" then
            cmd.MARK_OBJECT_AS_NO_LONGER_NEEDED(entity.handle)
        end
    end
end

return missions
