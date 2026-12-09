-- cmd: the opcodes a converted .scm calls, written in Lua.
--
-- Every name here is a Lua function. A command the engine has to do is one
-- call to the module that owns the work (peds.isDead, vehicles.create,
-- player.setControl, ...), and a command that is only bookkeeping is written
-- out. There is no fallback to a C++ opcode table: an opcode cmd does not
-- define does not exist, and asking for one is an error.
--
-- The table is lazy. `cmd.NAME` is looked up on the first call: the name is
-- resolved through the generated table (core/cmd/builtin.lua, which names the
-- module method behind each opcode), that method is wrapped, and the wrapper
-- takes the name's place so the next call is a plain field read. A name that is
-- not there - an opcode this build does not have - raises at once, with the
-- place it was called from.
--
-- A command whose method takes a model gets the model's name even though the
-- script passes a number: core/cmd/model.lua is the translation, and it is the
-- only place a number turns into a name.

cmd = cmd or {}

-- The opcode -> module method table, read once: { NAME = { module, method } }.
local builtin = {}
for _, op in ipairs(require("core.cmd.builtin")) do
    builtin[op[1]] = { op[2], op[3] }
end

local model = require("core.cmd.model")

setmetatable(cmd, {
    __index = function(_, name)
        local op = builtin[name]
        if op == nil then
            error(string.format("cmd.%s: no such opcode", tostring(name)), 2)
        end

        -- the module table is the engine's, found through the environment the
        -- core scripts run in
        local owner = _ENV[op[1]]
        local impl = owner ~= nil and owner[op[2]] or nil
        if impl == nil then
            error(string.format("cmd.%s: %s.%s is not implemented in this build",
                tostring(name), op[1], op[2]), 2)
        end

        local wrapper
        if model.args[name] == nil then
            wrapper = function(...) return impl(...) end
        else
            wrapper = function(...) return impl(model.translate(name, ...)) end
        end
        cmd[name] = wrapper
        return wrapper
    end,
})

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
