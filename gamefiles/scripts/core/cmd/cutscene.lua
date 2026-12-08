-- Cmd: the cutscene commands, written by hand.
--
-- A function here takes the name over from the opcode table in
-- core/cmd/builtin.lua and is loaded after it.

local rects = require("core.rects")

function cmd.REQUEST_ANIMATION(key)
    streaming.requestAnim(key)
end

function cmd.REMOVE_ANIMATION(key)
    streaming.removeAnim(key)
end

function cmd.SET_SPRITES_DRAW_BEFORE_FADE(on)
    rects.beforeFade(on)
end

-- 363 DO_FADE: the milliseconds first, then the direction, which is the order
-- the byte code stores them in (the decompiler prints them the other way
-- round). playback.fade takes the same two.
function cmd.DO_FADE(ms, inOut)
    playback.fade(ms, inOut ~= 0)
end

-- 676 SWITCH_WIDESCREEN: the two bars on or off, which is playback's own call.
-- The argument arrives as 0 or 1, and a number is true to Lua whatever it is
-- (lua_toboolean(0) is true), so the comparison has to be here.
function cmd.SWITCH_WIDESCREEN(on)
    playback.widescreen(on ~= 0)
end

-- 1454/1455/1456 MARK_CUTSCENE_START, MARK_CUTSCENE_END and CUTSCENE_SCROLL:
-- their cases belong to the mobile and Xbox block of the switch, under the
-- comment saying it is unknown what they do, and each of them is a bare return.
-- This build has GTA_MOBILE, so they are live and they are empty.
-- core/cutscene.lua's markStart, markEnd and scroll call these three, so this is
-- where those calls end.
function cmd.MARK_CUTSCENE_START()
end

function cmd.MARK_CUTSCENE_END()
end

function cmd.CUTSCENE_SCROLL()
end
