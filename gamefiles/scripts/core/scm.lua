-- The script variable space, as a Lua table.
--
-- The byte code had one variable space shared by every script, and the
-- converted scripts still share one: `scm.int(8)` is the player handle the
-- main script put there. It lives here now instead of in CTheScripts, so the
-- script state is Lua's like everything else.
--
-- A slot holds one number; a script that reads a float wrote a float and a
-- script that reads an integer gets the floor of it. A slot nobody wrote reads
-- as 0, the way the byte code's space did.

local scm = {}

local vars = {}
-- The mission flag slot is a global: the opcode that names it (cmd.lua) and
-- the writes that set it (here) can be in different chunks.
local flagSlot = nil

---@param index integer byte offset in the shared space
---@return integer
function scm.int(index)
    local value = vars[index]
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
function scm.float(index)
    return vars[index] or 0.0
end

---@param index integer
---@param value integer
function scm.setInt(index, value)
    vars[index] = value
    if index == missionFlagSlot then
        missions.setFlag(value ~= 0)
    end
end

---@param index integer
---@param value number
function scm.setFloat(index, value)
    vars[index] = value
    if index == missionFlagSlot then
        missions.setFlag(value ~= 0)
    end
end

--- The slot that means "on a mission"; DECLARE_MISSION_FLAG records it, and
--- writing it goes to the engine's flag as well.
---@param index integer
function scm.setFlagSlot(index)
    missionFlagSlot = index
    flagSlot = index
end

--- Everything the space holds, for a save.
---@return table
function scm.snapshot()
    return vars
end

---@param data table|nil
function scm.restore(data)
    vars = data or {}
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("scm", scm)

return scm
