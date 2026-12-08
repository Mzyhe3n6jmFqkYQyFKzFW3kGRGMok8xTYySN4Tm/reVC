-- cmd: the opcodes a converted .scm calls, written in Lua.
--
-- Every name here is a Lua function. A command the engine has to do is one
-- call to the module that owns the work (peds.isDead, vehicles.create,
-- player.setControl, ...), and a command that is only bookkeeping is written
-- out. There is no fallback to the C++ opcode table: an opcode cmd does not
-- define does not exist.
--
-- One file per module, in two passes: the generated wrapper of every module
-- first (it only defines a name that is still nil), then the hand-written
-- body of every module (it takes the name over).

cmd = cmd or {}

for _, module in ipairs(require("core.cmd.generated.modules")) do
    require("core.cmd.generated." .. module)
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
