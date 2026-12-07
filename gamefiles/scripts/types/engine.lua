---@meta
--
-- The engine modules a script can call, written for LuaLS.
--
-- Nothing here runs: the file only describes the tables the game builds in C++
-- (src/script/Lua*.cpp), so an editor can complete them and check a script
-- before it is loaded. It is never required by the game.
--
-- Cmd is generated separately, in types/cmd.lua.

--[[--------------------------------------------------------------------------
    Script threads
--------------------------------------------------------------------------]]

---@class Script
Script = {}

--- Start a script file from the scripts folder, on the next frame.
---@param path string path relative to scripts/, e.g. "story/missions/demo.lua"
---@return boolean started false when the file is missing or does not compile
function Script.start(path) end

--- Like Script.start, but the thread is a mission: what it creates goes on the
--- cleanup list and the mission opcodes see it as one.
---@param path string
---@return boolean started
function Script.startMission(path) end

--[[--------------------------------------------------------------------------
    Missions
--------------------------------------------------------------------------]]

---@class Missions
Missions = {}

--- The name of the mission thread that is running, or nil.
---@return string|nil
function Missions.running() end

--- Make a variable slot the engine's "on a mission" flag.
---@param slot integer byte offset in the script variable space
function Missions.declareFlag(slot) end

--- Whether that flag is set, which is what the engine asks.
---@return boolean
function Missions.onMission() end

--- The mission is over: remove the entities it created.
function Missions.hasFinished() end

--- How many entities it still has to remove.
---@return integer
function Missions.entities() end

--[[--------------------------------------------------------------------------
    Audio: the two mission audio slots
--------------------------------------------------------------------------]]

---@class Audio
Audio = {}

--- Load a sound into a slot so play does not have to.
---@param slot integer 0 or 1
---@param key string text key, e.g. "INTRO1"
function Audio.preload(slot, key) end

--- Whether the slot has a sound loaded.
---@param slot integer
---@return boolean
function Audio.loaded(slot) end

--- Start playing what the slot holds.
---@param slot integer
function Audio.play(slot) end

--- Whether the slot is playing now.
---@param slot integer
---@return boolean
function Audio.playing(slot) end

--- Whether the slot has played to its end.
---@param slot integer
---@return boolean
function Audio.finished(slot) end

--- Place the sound in the world so it fades with distance.
---@param slot integer
---@param x number
---@param y number
---@param z number
function Audio.position(slot, x, y, z) end

--- Stop the slot and forget the sound.
---@param slot integer
function Audio.clear(slot) end

--[[--------------------------------------------------------------------------
    Playback: fades and the camera
--------------------------------------------------------------------------]]

---@class Playback
Playback = {}

--- Fade the screen.
---@param ms number how long the fade takes, 0 for the default
---@param inOut integer 0 fades to black, 1 comes back
function Playback.fade(ms, inOut) end

--- The colour the fade goes through.
---@param r integer
---@param g integer
---@param b integer
function Playback.fadeColour(r, g, b) end

--- Whether a fade is still running.
---@return boolean
function Playback.fading() end

--- Turn the widescreen bars on or off.
---@param on boolean
function Playback.widescreen(on) end

--- Put the camera at a fixed place, looking at an optional up vector.
---@param x number
---@param y number
---@param z number
---@param rx? number
---@param ry? number
---@param rz? number
function Playback.fixedCamera(x, y, z, rx, ry, rz) end

--- Point the camera at a place.
---@param x number
---@param y number
---@param z number
---@param style? integer camera mode, 2 by default
function Playback.pointAt(x, y, z, style) end

--- Put the camera behind the player again.
function Playback.behindPlayer() end

--- Undo a cutscene's camera and give the view back to the game.
function Playback.restoreJumpcut() end

--[[--------------------------------------------------------------------------
    Radar: blips
--------------------------------------------------------------------------]]

---@class Radar
Radar = {}

---@param x number
---@param y number
---@param z number
---@param kind? integer blip type, Radar.coord by default
---@param display? integer Radar.both by default
---@return integer blip
function Radar.addCoord(x, y, z, kind, display) end

--- A blip that only appears when the player is close.
---@param x number
---@param y number
---@param z number
---@param kind? integer
---@param display? integer
---@return integer blip
function Radar.addShortRange(x, y, z, kind, display) end

--- A blip that follows an entity.
---@param handle integer ped, vehicle or object handle
---@param kind? integer
---@param display? integer
---@return integer blip
function Radar.addEntity(handle, kind, display) end

---@param blip integer
function Radar.remove(blip) end

--- Remove the blip that follows an entity.
---@param handle integer
---@param blip integer
function Radar.removeForEntity(handle, blip) end

---@param blip integer
---@param icon integer
function Radar.sprite(blip, icon) end

---@param blip integer
---@param scale integer
function Radar.scale(blip, scale) end

---@param blip integer
---@param colour integer
function Radar.colour(blip, colour) end

---@param blip integer
---@param display integer
function Radar.display(blip, display) end

---@param blip integer
---@param brightness integer
function Radar.brightness(blip, brightness) end

--[[--------------------------------------------------------------------------
    Messages: text on screen
--------------------------------------------------------------------------]]

---@class Messages
Messages = {}

--- A message that waits its turn.
---@param key string text key
---@param time integer how long it stays, in milliseconds
---@param style integer
function Messages.print(key, time, style) end

--- The same, but it replaces whatever is showing.
---@param key string
---@param time integer
---@param style integer
function Messages.printJump(key, time, style) end

--- The big centred message.
---@param key string
---@param time integer
---@param style integer
function Messages.printBig(key, time, style) end

---@param key string
---@param time integer
---@param style integer
function Messages.printBigJump(key, time, style) end

--- A message with a number inserted where the text has a placeholder.
---@param key string
---@param number integer
---@param time integer
---@param style integer
function Messages.printWithNumber(key, number, time, style) end

---@param key string
---@param number integer
---@param time integer
---@param style integer
function Messages.printBigWithNumber(key, number, time, style) end

function Messages.clear() end
function Messages.clearSmall() end

---@param key string
function Messages.clearThis(key) end

---@param key string
function Messages.clearThisBig(key) end

--[[--------------------------------------------------------------------------
    Player
--------------------------------------------------------------------------]]

---@class Player
Player = {}

---@param level integer
function Player:setWanted(level) end

---@param level integer
function Player:setWantedNoDrop(level) end

function Player:clearWanted() end

---@return integer
function Player:wanted() end

---@param on boolean
function Player:fireProof(on) end

---@param health integer
function Player:maxHealth(health) end

---@param armour integer
function Player:maxArmour(armour) end

---@return number x
---@return number y
---@return number z
function Player:coords() end

--[[--------------------------------------------------------------------------
    Entities a mission creates
--------------------------------------------------------------------------]]

---@class Peds
Peds = {}

---@param pedType integer
---@param model integer script model id
---@param x number
---@param y number
---@param z number
---@return integer handle
function Peds.create(pedType, model, x, y, z) end

---@class Vehicles
Vehicles = {}

---@param model integer script model id
---@param x number
---@param y number
---@param z number
---@return integer handle
function Vehicles.create(model, x, y, z) end

---@param handle integer
function Vehicles.remove(handle) end

---@class Objects
Objects = {}

---@param model integer script model id
---@param x number
---@param y number
---@param z number
---@return integer handle
function Objects.create(model, x, y, z) end

---@param handle integer
function Objects.remove(handle) end

--[[--------------------------------------------------------------------------
    Game: the clock, the player, the random numbers
--------------------------------------------------------------------------]]

---@class Game
Game = {}

---@return integer handle player ped
function Game.player() end

---@return integer hours
---@return integer minutes
function Game.getClock() end

---@param hours integer
---@param minutes integer
function Game.setClock(hours, minutes) end

---@return integer weather id
function Game.weather() end

---@param name string model name, e.g. "infernus"
---@return integer script model id
function Game.modelId(name) end

---@param id integer script model id
---@return string
function Game.modelName(id) end

---@return integer 0..65535, the game's own stream
function Game.randomInt() end

---@return number 0..1
function Game.randomFloat() end

---@return number the last tick's length in the units GetTimeStep uses
function Game.timeStep() end

---@param code string a Lua expression to run in the console
function Game.eval(code) end

function Game.reloadScripts() end
