-- A cutscene, as Lua: the block of opcodes a converted mission ran between
-- LOAD_CUTSCENE and CLEAR_CUTSCENE.
--
-- The engine side is CCutsceneMgr (src/animation/CutsceneMgr.cpp): a cutscene is
-- an IFP of animations and a camera spline out of CUTS.IMG, the objects that
-- play those animations, and a clock the script compares its lines against.
-- The engine exports those operations under the name `cutscene` itself, so this
-- file keeps that table before its own module takes the name, and every call
-- below is one of the engine's:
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

-- The engine's own cutscene table, before the module below is named cutscene.
local engine = cutscene

local cutscene = {}

-- How long a subtitle stays up when the caller does not say. 10000 is what
-- every print_now in main.scm gave its line, cutscene or not.
local DEFAULT_TIME = 10000

--- Loads a cutscene by the name CUTS.DIR gives it, e.g. "INT_B". The animation
--- file, the camera spline and the music track are all requested here, so the
--- call comes before anything else and can be slow on the first frame.
---@param name string
function cutscene.load(name)
    engine.load(name)
end

--- Where the cutscene's own coordinates start. The camera spline and the
--- objects' animations are relative to it, so it is set before any object
--- exists: set_cutscene_offset 231.411 -1277.707 19.069.
---@param x number
---@param y number
---@param z number
function cutscene.offset(x, y, z)
    engine.setOffset(x, y, z)
end

--- How close the cutscene camera may clip. The game's own near clip is too far
--- for a person filling the frame, which is what 0.1 is for.
---@param distance number
function cutscene.nearClip(distance)
    script.setNearClip(distance)
end

--- Takes the controls off a player and puts them out of harm's way for the
--- cutscene: make_player_safe_for_cutscene. LOAD_CUTSCENE does it for player 0
--- already; the opcode is for a cutscene that names the player itself.
---@param index integer player slot, 0 in single player
function cutscene.makePlayerSafe(index)
    player.makeSafeForCutscene(index)
end

--- Stops the cutscene's peds from casting the game's own shadows, for a set
--- whose light a baked shadow would fight: disable_cutscene_shadows.
function cutscene.disableShadows()
    fx.disableCutsceneShadows()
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
    local handle = objects.createCutscene(model)
    if anim ~= nil then
        engine.setAnim(handle, anim)
    end
    return handle
end

--- Makes one of the cutscene's animations repeat instead of stopping at its
--- end: set_cutscene_anim 'X' to_loop. It is named the way SET_CUTSCENE_ANIM
--- names it, since it changes an animation a cutscene object already has.
---@param anim string animation name in the cutscene's IFP
function cutscene.loop(anim)
    engine.setAnimToLoop(anim)
end

--- A head of its own for a cutscene object, for the case where the body is one
--- model and the face another: create_cutscene_head. The opcodes take the body
--- object first and the head model second, and hand back the head's handle.
---
--- The face does not animate out of the cutscene's IFP: SET_CUTSCENE_HEAD_ANIM
--- loads <cutscene>_<anim>.anm out of CUTS.IMG, one file per face, which is why
--- the animation is a method of its own here.
---@param body integer handle of the cutscene object the head belongs to
---@param model integer the head model, streamed like any other model
---@param anim? string face animation name, e.g. "TOMMY" for INT_B_TOMMY.anm
---@return integer handle
function cutscene.head(body, model, anim)
    local handle = engine.createHead(body, model)
    if anim ~= nil and handle ~= -1 then
        cutscene.headAnim(handle, anim)
    end
    return handle
end

--- Gives a cutscene head its face animation: set_cutscene_head_anim. The
--- engine looks for <cutscene>_<anim>.anm in CUTS.IMG and plays it on the
--- head's own hierarchy, so it runs beside the body's animation.
---@param handle integer a CREATE_CUTSCENE_HEAD handle
---@param anim string face animation name
function cutscene.headAnim(handle, anim)
    engine.setHeadAnim(handle, anim)
end

--- Hangs a cutscene object off one bone of another, so it moves with the body:
--- attach_cutscene_object_to_bone. The bone is a bone tag, 5 being the head.
---@param object integer handle of the cutscene object being attached
---@param body integer handle of the cutscene object it hangs from
---@param bone integer bone tag, e.g. 5 for the head
function cutscene.attachToBone(object, body, bone)
    objects.attachCutsceneToBone(object, body, bone)
end

--- Hangs a cutscene object off a named frame of another object, for a body that
--- is a plain clump rather than a skinned one:
--- attach_cutscene_object_to_component.
---@param object integer handle of the cutscene object being attached
---@param body integer handle of the object it hangs from
---@param frame string frame name in the body's clump
function cutscene.attachToComponent(object, body, frame)
    objects.attachCutsceneToComponent(object, body, frame)
end

--- Hangs a cutscene object off a vehicle, for the shots where something is
--- carried by a car: attach_cutscene_object_to_vehicle.
---@param object integer handle of the cutscene object being attached
---@param vehicle integer vehicle handle
function cutscene.attachToVehicle(object, vehicle)
    objects.attachCutsceneToVehicle(object, vehicle)
end

--- Starts the camera spline and the animations: start_cutscene.
function cutscene.start()
    engine.start()
end

--- Marks where the cutscene starts, for the builds whose streaming budget is
--- told what the sequence will need: mark_cutscene_start. The PC build has no
--- body for it, so it costs nothing here.
function cutscene.markStart()
    engine.markStart()
end

--- The cutscene's clock, in milliseconds since it started. This is the value
--- the SCM kept in $cut_scene_time.
---@return integer
function cutscene.time()
    return engine.getTime()
end

--- Whether the camera spline has run to its end. A skipped cutscene answers
--- yes too, because skipping moves the clock to the finish time.
---@return boolean
function cutscene.finished()
    return engine.hasFinished()
end

--- Whether the player skipped this cutscene: was_cutscene_skipped. The next
--- LOAD_CUTSCENE clears the flag, so a mission reads it before it starts the
--- next one.
---@return boolean
function cutscene.skipped()
    return engine.wasSkipped()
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
    messages.clear()
end

--- The end mark of a cutscene, the other half of markStart: mark_cutscene_end.
--- A no-op on PC, where only the mobile builds have a body for it.
function cutscene.markEnd()
    engine.markEnd()
end

--- The mobile builds' scrolling pass over the cutscene's objects, run between
--- the two marks. A no-op on PC.
function cutscene.scroll()
    engine.scroll()
end

--- Empties the world for a cutscene that needs all of it: every ped and vehicle
--- that can be deleted goes, collision is dropped and streaming stops until
--- CLEAR_CUTSCENE puts the world back. remove_everything_for_huge_cutscene.
function cutscene.removeEverything()
    engine.removeEverythingForHuge()
end

--- Deletes every object the cutscene created, drops the animation file, stops
--- the music, restores the camera and gives the player their controls back:
--- clear_cutscene. The wide screen bars go with it.
function cutscene.clear()
    engine.clear()
end

return cutscene
