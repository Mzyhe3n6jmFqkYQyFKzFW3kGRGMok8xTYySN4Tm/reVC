-- Cmd: the world commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/world.lua) and is loaded after it.

function cmd.SET_AREA_VISIBLE(area)
    streaming.setAreaVisible(area)
end
