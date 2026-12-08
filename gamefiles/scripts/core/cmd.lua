-- cmd: the opcodes a converted .scm calls, written in Lua.
--
-- Every name here is a Lua function. A command the engine has to do is one
-- call to the module that owns the work (peds.isDead, vehicles.create,
-- player.setControl, ...), and a command that is only bookkeeping is written
-- out. There is no fallback to the C++ opcode table: an opcode cmd does not
-- define does not exist.
--
-- One file per module for the bodies Lua writes itself, over one table for the
-- ones the engine still does: the table names the module method behind each
-- opcode, and a hand-written body loads after it and takes the name over.

cmd = cmd or {}

-- The opcodes whose body is a method on an engine module (peds.isDead,
-- vehicles.create, ...). builtin.lua is generated from OpcodeTable.inc by
-- utils/gen_cmd_modules.py; a command with no method in this build answers
-- with an error instead of running nothing (docs/opcodes-unsupported.md lists
-- them).
for _, op in ipairs(require("core.cmd.builtin")) do
    local name, module, method = op[1], op[2], op[3]
    local owner = _ENV[module]
    local impl = owner ~= nil and owner[method] or nil
    if impl ~= nil then
        cmd[name] = function(...) return impl(...) end
    else
        cmd[name] = function()
            error("cmd." .. name .. " is not implemented in this build", 2)
        end
    end
end

-- the bodies a module has; keep in step with core/cmd/*.lua
for _, module in ipairs({
    "audio",
    "camera",
    "clock",
    "cutscene",
    "game",
    "messages",
    "objects",
    "peds",
    "pickups",
    "player",
    "radar",
    "script",
    "stats",
    "streaming",
    "vehicles",
    "weapons",
    "world",
}) do
    require("core.cmd." .. module)
end

return cmd
