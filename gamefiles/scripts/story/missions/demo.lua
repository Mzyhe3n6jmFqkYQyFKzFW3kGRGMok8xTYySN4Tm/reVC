-- A mission written in Lua, to try the framework: a help line, a blip, wait
-- until the player walks into it, then pass. Start it with
--
--   script.startMission("story/missions/demo.lua")
--
-- from the console, or from the story script the way the converted missions
-- are started.
local Mission = require("core.mission")

local X, Y, Z = 231.4, -1277.7, 19.0

Mission.run{
    id = "demo",
    title = "Demo",
    money = 100,
    body = function(m)
        m:objective("HELP61", X, Y, Z)
        local reached = m:waitUntil(function()
            return m:playerInArea(X, Y, Z, 3.0)
        end, 60000)
        if reached then
            m:passed()
        else
            m:fail("the player never arrived")
        end
    end,
}
