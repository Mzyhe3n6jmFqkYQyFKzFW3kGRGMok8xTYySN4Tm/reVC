-- The shared script variables, as a Lua table.
--
-- The byte code had one variable space shared by every script, and the
-- converted scripts still share one: `vars.int(8)` is the player handle the
-- main script put there. It lives here instead of in CTheScripts, so the script
-- state is Lua's like everything else. It is a table, not an interpreter: the
-- .scm is converted by utils/scm2lua.py, and what is left of it is the slots
-- the scripts still agree on.
--
-- A slot holds one number; a script that reads a float wrote a float and a
-- script that reads an integer gets the floor of it. A slot nobody wrote reads
-- as 0, the way the byte code's space did.

local vars = {}
local slots = {}
-- The mission flag slot is a global: the opcode that names it (cmd.lua) and
-- the writes that set it (here) can be in different chunks.
local flagSlot = nil

---@param index integer byte offset in the shared space
---@return integer
function vars.int(index)
    local value = slots[index]
    if value == nil then
        return 0
    end
    if math.type(value) == "float" then
        return math.floor(value)
    end
    return value
end

---@param index integer
---@return number
function vars.float(index)
    return slots[index] or 0.0
end

---@param index integer
---@param value integer
function vars.setInt(index, value)
    slots[index] = value
    if index == missionFlagSlot then
        missions.setFlag(value ~= 0)
    end
end

---@param index integer
---@param value number
function vars.setFloat(index, value)
    slots[index] = value
    if index == missionFlagSlot then
        missions.setFlag(value ~= 0)
    end
end

--- The slot that means "on a mission"; DECLARE_MISSION_FLAG records it, and
--- writing it goes to the engine's flag as well.
---@param index integer
function vars.setFlagSlot(index)
    missionFlagSlot = index
    flagSlot = index
end

--- Everything the space holds, for a save.
---@return table
function vars.snapshot()
    return slots
end

---@param data table|nil
function vars.restore(data)
    slots = data or {}
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("vars", vars)

return vars
