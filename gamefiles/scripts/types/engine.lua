---@meta
--
-- The engine modules a script can call, written for LuaLS.
--
-- Nothing here runs: the file only describes the tables the game builds in C++
-- (src/script/Lua*.cpp), so an editor can complete them and check a script
-- before it is loaded. It is never required by the game.
--
-- cmd is generated separately, in types/cmd.lua.

--[[--------------------------------------------------------------------------
    script threads
--------------------------------------------------------------------------]]

---@class script
script = {}

--- Start a script file from the scripts folder, on the next frame.
---@param path string path relative to scripts/, e.g. "story/missions/demo.lua"
---@return boolean started false when the file is missing or does not compile
function script.start(path) end

--- Like script.start, but the thread is a mission: what it creates goes on the
--- cleanup list and the mission opcodes see it as one.
---@param path string
---@return boolean started
function script.startMission(path) end

--- Draws the engine's cylinder marker for one sphere, once a tick. The list of
--- spheres is core/spheres.lua, which is what calls this; the handle is its
--- slot and generation, so a marker keeps its identity while it exists.
---@param handle integer
---@param x number
---@param y number
---@param z number below the map floor means the ground
---@param radius number
function script.drawSphere(handle, x, y, z, radius) end

--[[--------------------------------------------------------------------------
    missions
--------------------------------------------------------------------------]]

---@class missions
missions = {}

--- The name of the mission thread that is running, or nil.
---@return string|nil
function missions.running() end

--- Make a variable slot the engine's "on a mission" flag.
---@param slot integer byte offset in the script variable space
function missions.declareFlag(slot) end

--- Whether that flag is set, which is what the engine asks.
---@return boolean
function missions.onMission() end

--- The engine's half of the mission teardown: density, camera, weather, the
--- wanted level, the hud, and the cleanup list going empty. The entities
--- themselves are core/missions.lua's (missions.releaseEntities).
function missions.endEngine() end

--- How many entities the running mission still has.
---@return integer
function missions.entities() end

--- A mission entity appeared, from the engine. Called by CMissionCleanup, not
--- by a script.
---@param handle integer
---@param kind "ped"|"vehicle"|"object"
function missions.track(handle, kind) end

--- A mission entity is not the mission's any more, from the engine.
---@param handle integer
---@param kind "ped"|"vehicle"|"object"
function missions.untrack(handle, kind) end

--- Hands back every entity this mission created, through the
--- mark-as-no-longer-needed opcodes.
function missions.releaseEntities() end

--[[--------------------------------------------------------------------------
    audio: the two mission audio slots
--------------------------------------------------------------------------]]

---@class audio
audio = {}

--- Load a sound into a slot so play does not have to.
---@param slot integer 0 or 1
---@param key string text key, e.g. "INTRO1"
function audio.preload(slot, key) end

--- Whether the slot has a sound loaded.
---@param slot integer
---@return boolean
function audio.loaded(slot) end

--- Start playing what the slot holds.
---@param slot integer
function audio.play(slot) end

--- Whether the slot is playing now.
---@param slot integer
---@return boolean
function audio.playing(slot) end

--- Whether the slot has played to its end.
---@param slot integer
---@return boolean
function audio.finished(slot) end

--- Place the sound in the world so it fades with distance.
---@param slot integer
---@param x number
---@param y number
---@param z number
function audio.position(slot, x, y, z) end

--- Stop the slot and forget the sound.
---@param slot integer
function audio.clear(slot) end

--[[--------------------------------------------------------------------------
    playback: fades and the camera
--------------------------------------------------------------------------]]

---@class playback
playback = {}

--- Fade the screen.
---@param ms number how long the fade takes, 0 for the default
---@param inOut integer 0 fades to black, 1 comes back
function playback.fade(ms, inOut) end

--- The colour the fade goes through.
---@param r integer
---@param g integer
---@param b integer
function playback.fadeColour(r, g, b) end

--- Whether a fade is still running.
---@return boolean
function playback.fading() end

--- Turn the widescreen bars on or off.
---@param on boolean
function playback.widescreen(on) end

--- Put the camera at a fixed place, looking at an optional up vector.
---@param x number
---@param y number
---@param z number
---@param rx? number
---@param ry? number
---@param rz? number
function playback.fixedCamera(x, y, z, rx, ry, rz) end

--- Point the camera at a place.
---@param x number
---@param y number
---@param z number
---@param style? integer camera mode, 2 by default
function playback.pointAt(x, y, z, style) end

--- Put the camera behind the player again.
function playback.behindPlayer() end

--- Undo a cutscene's camera and give the view back to the game.
function playback.restoreJumpcut() end

--[[--------------------------------------------------------------------------
    radar: blips
--------------------------------------------------------------------------]]

---@class radar
radar = {}

---@param x number
---@param y number
---@param z number
---@param kind? integer blip type, radar.coord by default
---@param display? integer radar.both by default
---@return integer blip
function radar.addCoord(x, y, z, kind, display) end

--- A blip that only appears when the player is close.
---@param x number
---@param y number
---@param z number
---@param kind? integer
---@param display? integer
---@return integer blip
function radar.addShortRange(x, y, z, kind, display) end

--- A blip that follows an entity.
---@param handle integer ped, vehicle or object handle
---@param kind? integer
---@param display? integer
---@return integer blip
function radar.addEntity(handle, kind, display) end

---@param blip integer
function radar.remove(blip) end

--- Remove the blip that follows an entity.
---@param handle integer
---@param blip integer
function radar.removeForEntity(handle, blip) end

---@param blip integer
---@param icon integer
function radar.sprite(blip, icon) end

---@param blip integer
---@param scale integer
function radar.scale(blip, scale) end

---@param blip integer
---@param colour integer
function radar.colour(blip, colour) end

---@param blip integer
---@param display integer
function radar.display(blip, display) end

---@param blip integer
---@param brightness integer
function radar.brightness(blip, brightness) end

--[[--------------------------------------------------------------------------
    messages: text on screen
--------------------------------------------------------------------------]]

---@class messages
messages = {}

--- A message that waits its turn.
---@param key string text key
---@param time integer how long it stays, in milliseconds
---@param style integer
function messages.print(key, time, style) end

--- The same, but it replaces whatever is showing.
---@param key string
---@param time integer
---@param style integer
function messages.printJump(key, time, style) end

--- The big centred message.
---@param key string
---@param time integer
---@param style integer
function messages.printBig(key, time, style) end

---@param key string
---@param time integer
---@param style integer
function messages.printBigJump(key, time, style) end

--- A message with a number inserted where the text has a placeholder.
---@param key string
---@param number integer
---@param time integer
---@param style integer
function messages.printWithNumber(key, number, time, style) end

---@param key string
---@param number integer
---@param time integer
---@param style integer
function messages.printBigWithNumber(key, number, time, style) end

function messages.clear() end
function messages.clearSmall() end

---@param key string
function messages.clearThis(key) end

---@param key string
function messages.clearThisBig(key) end

--- Draws one script text line with the game's font calls. The list of lines is
--- core/text.lua's; the defaults are the engine line's own, so a line only
--- carries what the script set.
---@param line table key, x, y, n1..n6 and the style fields
function messages.drawText(line) end

--[[--------------------------------------------------------------------------
    player
--------------------------------------------------------------------------]]

---@class player
player = {}

---@param level integer
function player:setWanted(level) end

---@param level integer
function player:setWantedNoDrop(level) end

function player:clearWanted() end

---@return integer
function player:wanted() end

---@param on boolean
function player:fireProof(on) end

---@param health integer
function player:maxHealth(health) end

---@param armour integer
function player:maxArmour(armour) end

---@return number x
---@return number y
---@return number z
function player:coords() end

--[[--------------------------------------------------------------------------
    Entities a mission creates
--------------------------------------------------------------------------]]

---@class peds
peds = {}

---@param pedType integer
---@param model integer script model id
---@param x number
---@param y number
---@param z number
---@return integer handle
function peds.create(pedType, model, x, y, z) end

---@class vehicles
vehicles = {}

---@param model integer script model id
---@param x number
---@param y number
---@param z number
---@return integer handle
function vehicles.create(model, x, y, z) end

---@param handle integer
function vehicles.remove(handle) end

---@class objects
objects = {}

---@param model integer script model id
---@param x number
---@param y number
---@param z number
---@return integer handle
function objects.create(model, x, y, z) end

---@param handle integer
function objects.remove(handle) end

--[[--------------------------------------------------------------------------
    game: the clock, the player, the random numbers
--------------------------------------------------------------------------]]

---@class game
game = {}

--- Registers a hook for a game event. The function receives the event name.
---
--- Most events run the hook in its own script thread, so it may wait(). A hook
--- registered after its event has already fired runs at once, so a script
--- loaded late still sees the start of the game.
---
--- menuOpen, menuClose and savePoint are synchronous: the hook is called right
--- where the engine emits the event, before the game carries on, because the
--- game is paused while the menu is up and the save screen comes up as soon as
--- the opcode returns. A synchronous hook therefore CANNOT wait: wait() in one
--- is an error, which the game logs once with the event name and ignores. Keep
--- it short, and do not block on anything that takes frames.
---
--- Events the engine and the core modules send:
---   boot          the scripts are up, before the world              (thread)
---   init          the world is ready and the story is starting      (thread)
---   storyStart    a story's first script has been loaded            (thread)
---   missionStart  a Lua mission's body is about to run              (thread)
---   missionEnd    a Lua mission has finished                        (thread)
---   save          a save was written                                (thread)
---   load          a save was read back                              (thread)
---   wasted        the player has died, once per death               (thread)
---   busted        the player was arrested, once per arrest          (thread)
---   savePoint     a script asked for the save screen         (synchronous)
---   menuOpen      the frontend menu became active           (synchronous)
---   menuClose     the frontend menu became inactive         (synchronous)
---@param event string
---@param fn fun(event: string)
---@return integer id
function game.on(event, fn) end

---@param id integer
---@return boolean removed
function game.off(id) end

--- Sends an event of the script's own.
---@param event string
function game.emit(event) end

--- Whether an event has already happened.
---@param event string
---@return boolean
function game.fired(event) end

---@return integer handle player ped
function game.player() end

---@return integer hours
---@return integer minutes
function game.getClock() end

---@param hours integer
---@param minutes integer
function game.setClock(hours, minutes) end

---@return integer weather id
function game.weather() end

---@param name string model name, e.g. "infernus"
---@return integer script model id
function game.modelId(name) end

---@param id integer script model id
---@return string
function game.modelName(id) end

---@return integer 0..65535, the game's own stream
function game.randomInt() end

---@return number 0..1
function game.randomFloat() end

---@return number the last tick's length in the units GetTimeStep uses
function game.timeStep() end

---@param code string a Lua expression to run in the console
function game.eval(code) end

function game.reloadScripts() end
