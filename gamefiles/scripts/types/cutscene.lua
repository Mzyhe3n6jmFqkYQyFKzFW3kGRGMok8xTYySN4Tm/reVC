---@meta
--
-- core/cutscene.lua, described for LuaLS.
--
-- A cutscene is a file, not a table the engine builds, so a script gets it with
-- `local cutscene = require("core.cutscene")`; this says what that table has.
-- Nothing here runs, and the game never loads this folder.

---@class cutscene
local cutscene = {}

--- Loads a cutscene by the name CUTS.DIR gives it, e.g. "INT_B". Its
--- animations, camera spline and music track are all requested here.
---@param name string
function cutscene.load(name) end

--- The point the cutscene's camera spline and objects are relative to.
---@param x number
---@param y number
---@param z number
function cutscene.offset(x, y, z) end

--- How close the cutscene camera may clip.
---@param distance number
function cutscene.nearClip(distance) end

--- Takes the controls off a player and puts them out of harm's way.
---@param player integer player slot, 0 in single player
function cutscene.makePlayerSafe(player) end

--- Stops the cutscene's peds from casting the game's own shadows.
function cutscene.disableShadows() end

--- Creates one object of the cutscene and gives it its animation. The model is
--- a plain model id (109 and 110 are the two special characters) or a
--- LOAD_SPECIAL_MODEL slot.
---@param model integer
---@param anim? string
---@return integer handle
function cutscene.object(model, anim) end

--- Makes one of the cutscene's animations repeat instead of stopping at its
--- end.
---@param anim string animation name in the cutscene's IFP
function cutscene.loop(anim) end

--- Creates a head of its own for a cutscene object, from the body object and
--- the head model.
---@param body integer handle of the cutscene object the head belongs to
---@param model integer the head model
---@param anim? string face animation name, e.g. "TOMMY" for INT_B_TOMMY.anm
---@return integer handle
function cutscene.head(body, model, anim) end

--- Gives a cutscene head its face animation, loaded from CUTS.IMG as
--- <cutscene>_<anim>.anm.
---@param handle integer a cutscene.head handle
---@param anim string face animation name
function cutscene.headAnim(handle, anim) end

--- Hangs a cutscene object off one bone of another, so it moves with the body.
---@param object integer handle of the cutscene object being attached
---@param body integer handle of the cutscene object it hangs from
---@param bone integer bone tag, e.g. 5 for the head
function cutscene.attachToBone(object, body, bone) end

--- Hangs a cutscene object off a named frame of another object.
---@param object integer handle of the cutscene object being attached
---@param body integer handle of the object it hangs from
---@param frame string frame name in the body's clump
function cutscene.attachToComponent(object, body, frame) end

--- Hangs a cutscene object off a vehicle.
---@param object integer handle of the cutscene object being attached
---@param vehicle integer vehicle handle
function cutscene.attachToVehicle(object, vehicle) end

--- Starts the camera spline and the objects' animations.
function cutscene.start() end

--- Marks where the cutscene starts; a no-op on PC.
function cutscene.markStart() end

--- Milliseconds on the cutscene's own clock since it started.
---@return integer
function cutscene.time() end

--- Whether the camera spline has run to its end; true as well when the player
--- skipped the cutscene.
---@return boolean
function cutscene.finished() end

--- Whether the player skipped this cutscene.
---@return boolean
function cutscene.skipped() end

--- Waits until the cutscene's clock reaches a mark, e.g. 6133.
---@param ms integer
function cutscene.untilTime(ms) end

--- Waits for the cutscene to end by itself.
function cutscene.wait() end

--- A subtitle at the current moment. The cutscene has its own audio track, so
--- this is only the text: no mission audio slot is played.
---@param key string text key, e.g. "INTB_B"
---@param time? integer how long it stays, 10000 by default
function cutscene.say(key, time) end

--- Empties the subtitles on screen.
function cutscene.clearPrints() end

--- Marks where the cutscene ends; a no-op on PC.
function cutscene.markEnd() end

--- The mobile builds' scrolling pass over the cutscene's objects; a no-op on
--- PC.
function cutscene.scroll() end

--- Empties the world for a cutscene that needs all of it: peds, vehicles,
--- collision and streaming, until clear() puts it back.
function cutscene.removeEverything() end

--- Deletes the cutscene's objects, restores the camera and gives the player
--- their controls back.
function cutscene.clear() end

return cutscene
