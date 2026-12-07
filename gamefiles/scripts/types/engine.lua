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

--- Draws one script rectangle with the engine's own 2D calls, textured when the
--- rectangle names a script sprite. The list is core/rects.lua's; CHud asks for
--- the two passes (under the fade and over it) and each rectangle carries which
--- one it belongs to.
---@param rectangle table texture, left, top, right, bottom, red, green, blue, alpha
function script.drawRect(rectangle) end

--[[--------------------------------------------------------------------------
    rects: the rectangles a script draws for a frame
--------------------------------------------------------------------------]]

---@class rects
rects = {}

--- DRAW_RECT: a rectangle of one colour, x, y is a corner and w, h the size.
---@param x number
---@param y number
---@param w number
---@param h number
---@param r integer
---@param g integer
---@param b integer
---@param a integer
function rects.add(x, y, w, h, r, g, b, a) end

--- DRAW_SPRITE: the same rectangle, textured with a sprite LOAD_SPRITE loaded.
---@param texture integer script sprite slot from 0, -1 for a plain rectangle
---@param x number
---@param y number
---@param w number
---@param h number
---@param r integer
---@param g integer
---@param b integer
---@param a integer
function rects.sprite(texture, x, y, w, h, r, g, b, a) end

--- SET_SPRITES_DRAW_BEFORE_FADE: puts the next rectangle under the fade.
---@param on boolean|integer
function rects.beforeFade(on) end

--[[--------------------------------------------------------------------------
    vehiclechecks: the stateful car checks
--------------------------------------------------------------------------]]

---@class vehiclechecks
vehiclechecks = {}

--- ADD_STUCK_CAR_CHECK: the car is stuck when it has moved less than the radius
--- in the period the script gives. A handle that names no car adds nothing.
---@param handle integer
---@param radius number metres
---@param period integer milliseconds between checks
function vehiclechecks.addStuck(handle, radius, period) end

---@param handle integer
function vehiclechecks.removeStuck(handle) end

--- IS_CAR_STUCK: whether the first check on this car has seen it stay put.
---@param handle integer
---@return boolean
function vehiclechecks.isStuck(handle) end

--- ADD_UPSIDEDOWN_CAR_CHECK.
---@param handle integer
function vehiclechecks.addUpsideDown(handle) end

---@param handle integer
function vehiclechecks.removeUpsideDown(handle) end

--- IS_CAR_STUCK_ON_ROOF: whether the first check on this car has counted more
--- than a second of it being on its roof and still.
---@param handle integer
---@return boolean
function vehiclechecks.isUpsideDownForAWhile(handle) end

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

--- One blip that is on the map now.
---@class blipRecord
---@field index integer the handle the blip has (what addCoord returned)
---@field kind integer blip type: radar.coord, radar.contact, radar.car, ...
---@field x number
---@field y number
---@field z number
---@field display integer radar.neither, radar.both, ...
---@field sprite integer icon, one of the RADAR_SPRITE_* numbers
---@field colour integer one of the RADAR_TRACE_* numbers
---@field scale integer
---@field brightness integer 1 is bright, 0 is dim, as brightness() takes it
---@field shortRange boolean made by addShortRange, so only shown up close
---@field entity? integer the handle it follows, only on car, char and object blips

--- Every blip in use. A blip that follows an entity carries that entity's
--- handle, which does not survive a load: the caller has to find the entity
--- again, or leave the blip out.
---@return blipRecord[]
function radar.all() end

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
---@param heading? number facing, in radians, when the caller cares
---@param health? number
---@return integer handle
function peds.create(pedType, model, x, y, z, heading, health) end

---@param handle integer
function peds.remove(handle) end

--- One ped a script created.
---@class pedRecord
---@field handle integer the handle it has now
---@field model integer model index
---@field pedType integer the ped type it was made as
---@field x number
---@field y number
---@field z number
---@field heading number facing, in radians
---@field health number

--- Every character a script made (not the population, not the player). A ped
--- inside a car is listed like any other; the seat is not part of the record.
---@return pedRecord[]
function peds.list() end

---@class vehicles
vehicles = {}

---@param model integer script model id
---@param x number
---@param y number
---@param z number
---@param heading? number facing, in radians, when the caller cares
---@param health? number
---@return integer handle
function vehicles.create(model, x, y, z, heading, health) end

---@param handle integer
function vehicles.remove(handle) end

--- Whether a handle still names a car. game.vehicle wraps a handle without
--- looking, and every call through it raises once the car is gone, so a table
--- of handles kept across ticks asks this first (core/vehiclechecks.lua does).
---@param handle integer
---@return boolean
function vehicles.exists(handle) end

--- One car a script made.
---@class vehicleRecord
---@field handle integer the handle it has now
---@field model integer model index
---@field x number
---@field y number
---@field z number
---@field heading number facing, in radians
---@field health number

--- Every car a script made: the mission vehicles, not the traffic, and not the
--- game's own (car generators, trains and planes).
---@return vehicleRecord[]
function vehicles.list() end

--- The car a handle names, as the object API returns it (game.vehicle). Every
--- call resolves the handle again, and raises when the slot holds something
--- else now, so ask vehicles.exists first if the handle was kept.
---@class vehicle
---@field name fun(self: vehicle): string model name
---@field model fun(self: vehicle): integer model index
---@field getPosition fun(self: vehicle): { x: number, y: number, z: number }
---@field setPosition fun(self: vehicle, x: number, y: number, z: number)
---@field getHeading fun(self: vehicle): number radians
---@field setHeading fun(self: vehicle, heading: number)
---@field getHealth fun(self: vehicle): number
---@field setHealth fun(self: vehicle, health: number)
---@field getSpeed fun(self: vehicle): { x: number, y: number, z: number } per tick
---@field getUp fun(self: vehicle): { x: number, y: number, z: number } the car's own up vector; z below -0.97 is on its roof
---@field getTurnSpeed fun(self: vehicle): { x: number, y: number, z: number }
---@field setColour fun(self: vehicle, first: integer, second?: integer)
---@field getColour fun(self: vehicle): integer, integer
---@field setLocked fun(self: vehicle, on: boolean)
---@field isLocked fun(self: vehicle): boolean
---@field setEngineOn fun(self: vehicle, on: boolean)
---@field isEngineOn fun(self: vehicle): boolean
---@field kind fun(self: vehicle): "car"|"bike"|"boat"
---@field driver fun(self: vehicle): ped|nil

---@class objects
objects = {}

---@param model integer script model id
---@param x number
---@param y number
---@param z number
---@param heading? number facing, in radians, when the caller cares
---@return integer handle
function objects.create(model, x, y, z, heading) end

---@param handle integer
function objects.remove(handle) end

--- One object a script made.
---@class objectRecord
---@field handle integer the handle it has now
---@field model integer model index
---@field x number
---@field y number
---@field z number
---@field heading number facing, in radians

--- Every object a script made. The map's objects and the pickups are not a
--- script's: the pickups are the pickup system's own and are re-made with it.
---@return objectRecord[]
function objects.list() end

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
