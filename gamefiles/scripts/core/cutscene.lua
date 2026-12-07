-- A cutscene, as Lua: the block of opcodes a converted mission ran between
-- LOAD_CUTSCENE and CLEAR_CUTSCENE.
--
-- The engine side is CCutsceneMgr (src/animation/CutsceneMgr.cpp): a cutscene is
-- an IFP of animations and a camera spline out of CUTS.IMG, the objects that
-- play those animations, and a clock the script compares its lines against.
-- There is no Lua binding for it yet, so this is the one place that goes
-- through the opcodes:
--
--   cutscene.load("INT_B")                  -- load_cutscene 'INT_B'
--   cutscene.offset(231.411, -1277.707, 19.069)
--   cutscene.nearClip(0.1)
--   local ped = cutscene.object(109, "CSPLAY")
--   cutscene.start()                        -- start_cutscene
--   cutscene.untilTime(6133)                    -- while 6133 > $cut_scene_time ... end
--   cutscene.say("INTB_B")                  -- print_now 'INTB_B' time 10000 1
--   ...
--   cutscene.clear()                        -- clear_cutscene
--
-- The objects belong to the engine's own list, so CLEAR_CUTSCENE is the only
-- cleanup a mission needs: it deletes them, restores the camera and gives the
-- player back their controls.
--
-- The clock is the cutscene's, not the game timer. A mark is a time in the
-- camera spline, so saying a line at ITS mark keeps the subtitle in step with
-- the picture however long a frame takes - and when the player skips the
-- cutscene the clock jumps to the end, which ends the waits the way the byte
-- code's loops did.
--
-- A cutscene plays its own audio track (the engine preloads it from the name),
-- so the dialogue is only subtitles here: no mission audio slot is used, and
-- there is nothing to wait for between lines but the clock.

local cutscene = {}

-- How long a subtitle stays up when the caller does not say. 10000 is what
-- every print_now in main.scm gave its line, cutscene or not.
local DEFAULT_TIME = 10000

--- Loads a cutscene by the name CUTS.DIR gives it, e.g. "INT_B". The animation
--- file, the camera spline and the music track are all requested here, so the
--- call comes before anything else and can be slow on the first frame.
---@param name string
function cutscene.load(name)
    cmd.LOAD_CUTSCENE(name)
end

--- Where the cutscene's own coordinates start. The camera spline and the
--- objects' animations are relative to it, so it is set before any object
--- exists: set_cutscene_offset 231.411 -1277.707 19.069.
---@param x number
---@param y number
---@param z number
function cutscene.offset(x, y, z)
    cmd.SET_CUTSCENE_OFFSET(x, y, z)
end

--- How close the cutscene camera may clip. The game's own near clip is too far
--- for a person filling the frame, which is what 0.1 is for.
---@param distance number
function cutscene.nearClip(distance)
    cmd.SET_NEAR_CLIP(distance)
end

--- One object taking part in the cutscene: create it from a model, give it its
--- animation, and hand back the handle the other cutscene opcodes take.
---
--- The model is either a plain model id (109 and 110 are the two special
--- characters) or a LOAD_SPECIAL_MODEL slot, which is why 295..298 appear
--- here the way they appear in the SCM.
---@param model integer
---@param anim? string animation name in the cutscene's IFP
---@return integer handle
function cutscene.object(model, anim)
    local handle = cmd.CREATE_CUTSCENE_OBJECT(model)
    if anim ~= nil then
        cmd.SET_CUTSCENE_ANIM(handle, anim)
    end
    return handle
end

--- Starts the camera spline and the animations: start_cutscene.
function cutscene.start()
    cmd.START_CUTSCENE()
end

--- The cutscene's clock, in milliseconds since it started. This is the value
--- the SCM kept in $cut_scene_time.
---@return integer
function cutscene.time()
    return cmd.GET_CUTSCENE_TIME()
end

--- Whether the camera spline has run to its end. A skipped cutscene answers
--- yes too, because skipping moves the clock to the finish time.
---@return boolean
function cutscene.finished()
    return cmd.HAS_CUTSCENE_FINISHED()
end

--- Waits until the cutscene's clock reaches a mark, replacing the byte code's
--- "if N > $cut_scene_time ... get_cutscene_time $cut_scene_time ... goto".
---@param ms integer
function cutscene.untilTime(ms)
    while cutscene.time() < ms do
        wait(0)
    end
end

--- Waits for the cutscene to end by itself.
function cutscene.wait()
    while not cutscene.finished() do
        wait(0)
    end
end

--- Puts a subtitle up at the current moment. The cutscene's audio is its own
--- track, so this is the text half of a dialogue line, without the sound and
--- without waiting for one: print_now 'INTB_B' time 10000 1.
---@param key string text key, e.g. "INTB_B"
---@param time? integer how long it stays, 10000 by default
function cutscene.say(key, time)
    messages.printJump(key, time or DEFAULT_TIME, 1)
end

--- Empties the subtitles on screen, the clear_prints a cutscene ends with.
function cutscene.clearPrints()
    cmd.CLEAR_PRINTS()
end

--- Deletes every object the cutscene created, drops the animation file, stops
--- the music, restores the camera and gives the player their controls back:
--- clear_cutscene. The wide screen bars go with it.
function cutscene.clear()
    cmd.CLEAR_CUTSCENE()
end

return cutscene
