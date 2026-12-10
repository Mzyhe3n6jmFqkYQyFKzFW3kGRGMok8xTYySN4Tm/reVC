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

--- CLEAR_SPACE: moves the traffic out of the way of an entity about to be put
--- at that place. The entity is a ped, a vehicle or an object, as its userdata
--- or as its handle; without one the call does nothing, because the engine
--- reads the entity's own size on its first line.
---@param x number
---@param y number
---@param z number
---@param entity? GTA.Ped|GTA.Vehicle|GTA.Object|integer
function script.clearSpace(x, y, z, entity) end

--- CTheScripts::HighlightImportantArea: the ground indicator a mission draws
--- where it wants the player. The id is the caller's; two areas with the same
--- id share one indicator.
---@param id integer
---@param x1 number
---@param y1 number
---@param x2 number
---@param y2 number
---@param z? number below the map floor means the ground
function script.highlightArea(id, x1, y1, x2, y2, z) end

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

--- ADD_ONE_OFF_SOUND: one sound from a place, played once. The id is the script
--- sound number (0 a bank alarm loop, 3 a cell door clunk, ...). Eight of them
--- are front end samples instead of placed sounds (the mission passed jingle,
--- the race countdown, the Ammu-Nation sale), which play as they are.
---@param x number
---@param y number
---@param z number
---@param id integer
function audio.oneOff(x, y, z, id) end

--- ADD_CONTINUOUS_SOUND: a looping sound at a place, until removeLooping.
---@param x number
---@param y number
---@param z number
---@param id integer
---@return integer handle -1 when there is no audio device
function audio.looping(x, y, z, id) end

--- REMOVE_SOUND: stop a looping sound and free its slot. A handle that names
--- nothing does nothing.
---@param handle integer
function audio.removeLooping(handle) end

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
    camera: the view itself
--------------------------------------------------------------------------]]

---@class camera
camera = {}

--- SHAKE_CAM: shakes the whole view. The force is the opcode's number, in
--- thousandths.
---@param force number
function camera.shake(force) end

--- SHAKE_CAM_WITH_POINT: the same shake, as if the force came from that place.
---@param force number
---@param x number
---@param y number
---@param z number
function camera.shakeAt(force, x, y, z) end

--- IS_POINT_ON_SCREEN: whether a sphere at that place and size is in the view.
---@param x number
---@param y number
---@param z number below the map floor means the ground
---@param radius number
---@return boolean
function camera.sphereVisible(x, y, z, radius) end

--[[--------------------------------------------------------------------------
    radar: blips
--------------------------------------------------------------------------]]

---@class radar
radar = {}

-- What a blip is, the numbers addCoord and addShortRange take as `kind`:
--   radar.coord    a marker at a place
--   radar.contact  a contact point: the game's own mission icon, the one the
--                  SCM's ADD_SPRITE_BLIP_FOR_CONTACT_POINT made, and what
--                  core/contact.lua puts on the map
--   radar.car      follows a car
--   radar.char     follows a character
--   radar.object   follows an object
--
-- How much of it shows, the `display` argument:
--   radar.neither       nothing
--   radar.both          the radar icon and the marker in the world
--   radar.blipOnly      the radar icon only
--   radar.markerOnly    the marker in the world only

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

--- PRINT_SOON: waits for the messages already showing instead of replacing
--- them.
---@param key string
---@param time integer
---@param style integer
function messages.printSoon(key, time, style) end

--- The big centred message.
---@param key string
---@param time integer
---@param style integer
function messages.printBig(key, time, style) end

---@param key string
---@param time integer
---@param style integer
function messages.printBigJump(key, time, style) end

--- A message with a number inserted where the text has a placeholder. More
--- numbers may follow (n1..n6), in the order the placeholders expect them.
---@param key string
---@param time integer
---@param style integer
---@param number integer
function messages.printWithNumber(key, time, style, number) end

--- PRINT_WITH_NUMBER_NOW: the numbered message, replacing what is showing.
---@param key string
---@param time integer
---@param style integer
---@param number integer
function messages.printWithNumberJump(key, time, style, number) end

--- The big message with a number in it, same argument order.
---@param key string
---@param time integer
---@param style integer
---@param number integer
function messages.printBigWithNumber(key, time, style, number) end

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

--- The ped the player is, as a handle, or nil while he has none (wasted, and
--- between that and the respawn). Every other call that needs him as a ped
--- takes the index, like the health calls below.
---@param index integer 0 is the player
---@return integer|nil handle
function player.ped(index) end

--- IS_PLAYER_PLAYING: is this player in the game, as opposed to wasted, busted
--- or in the middle of a critical mission's restart.
---@param index integer
---@return boolean
function player.isPlaying(index) end

--- GET_PLAYER_HEALTH: the health he has left.
---@param index integer
---@return number
function player.health(index) end

--- SET_PLAYER_HEALTH: sets the health, and never above his maximum.
---@param index integer
---@param health number
function player.setHealth(index, health) end

--- The most health he can be given.
---@param index integer
---@return integer
function player.getMaxHealth(index) end

--- SET_PLAYER_MAX_HEALTH: the maximum itself. A health above it comes down
--- with it; unlike maxHealth it does not fill him up.
---@param index integer
---@param value integer
function player.setMaxHealth(index, value) end

---@param level integer
function player:setWanted(level) end

---@param level integer
function player:setWantedNoDrop(level) end

function player:clearWanted() end

---@return integer
function player:wanted() end

---@param on boolean
function player:fireProof(on) end

--- INCREASE_PLAYER_MAX_HEALTH: raises the maximum by that much and fills him to
--- the new one. The plain maximum is getMaxHealth.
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
---@param model string model name (scripts/core/cmd.lua turns a script's number into one)
---@param x number
---@param y number
---@param z number
---@param heading? number facing, in radians, when the caller cares
---@param health? number
---@return integer handle
function peds.create(pedType, model, x, y, z, heading, health) end

---@param handle integer
function peds.remove(handle) end

--- MARK_CHAR_AS_NO_LONGER_NEEDED: he stops being the script's. The population
--- may keep him, drive him away and forget him again, and the mission cleanup
--- list drops him. A handle that is already gone does nothing.
---@param handle integer
function peds.release(handle) end

--- IS_CHAR_DEAD: dying or dead, and true for a handle that no longer names a
--- character - the one place the byte code answered instead of failing.
---@param handle integer
---@return boolean
function peds.isDead(handle) end

--- IS_CHAR_STOPPED: not moving at all this frame (the move state, not in the
--- air, standing, and an animation that has not moved him). In a car it is the
--- car's own answer.
---@param handle integer
---@return boolean
function peds.isStopped(handle) end

--- CLEAR_CHAR_THREAT_SEARCH: he stops looking for things to fear.
---@param handle integer
function peds.clearThreats(handle) end

--- GIVE_WEAPON_TO_CHAR: gives the weapon and ammo and makes it the one in his
--- hand. In a car the hand model is put away again, as the opcode did.
---@param handle integer
---@param type integer weapon type
---@param ammo integer
function peds.giveWeapon(handle, type, ammo) end

--- SET_CURRENT_CHAR_WEAPON: makes a type he already carries the one in his
--- hand. A type he does not carry changes nothing.
---@param handle integer
---@param type integer weapon type
function peds.selectWeapon(handle, type) end

--- SET_CHAR_OBJ_*: gives the character an objective, by the opcode's own name:
---
---   setObjective(h, "killPlayerOnFoot", playerIndex)
---   setObjective(h, "killCharOnFoot", targetHandle)
---   setObjective(h, "gotoCoordOnFoot", x, y)
---   setObjective(h, "runToCoord", x, y)
---   setObjective(h, "gotoAreaOnFoot", x1, y1, x2, y2)
---
--- The z of a coordinate is the ground there, and the area's corners may come
--- in either order.
---@param handle integer
---@param objective string
---@param target? integer|number
---@param ... number
function peds.setObjective(handle, objective, target, ...) end

--- SET_CHAR_OBJ_NO_OBJ: nothing to do, and the objective-passed answer starts
--- over as false.
---@param handle integer
function peds.clearObjective(handle) end

--- IS_CHAR_OBJECTIVE_PASSED: whether he reached what he was sent to do.
---@param handle integer
---@return boolean
function peds.objectivePassed(handle) end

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

---@param model string model name (scripts/core/cmd.lua turns a script's number into one)
---@param x number
---@param y number
---@param z number
---@param heading? number facing, in radians, when the caller cares
---@param health? number
---@return integer handle
function vehicles.create(model, x, y, z, heading, health) end

---@param handle integer
function vehicles.remove(handle) end

--- MARK_CAR_AS_NO_LONGER_NEEDED: the traffic system takes it over - unlocked,
--- dropped from the interesting list, counted as a random car. A handle that is
--- already gone does nothing.
---@param handle integer
function vehicles.release(handle) end

--- IS_CAR_DEAD: a wreck, or a car its occupants are drowning in. True for a
--- handle that no longer names a car, as the opcode answered.
---@param handle integer
---@return boolean
function vehicles.isDead(handle) end

--- IS_CAR_STOPPED: it has not moved a measurable distance this tick.
---@param handle integer
---@return boolean
function vehicles.isStopped(handle) end

--- How many passengers are in it and how many seats it has. The driver is not a
--- passenger.
---@param handle integer
---@return integer passengers
---@return integer seats
function vehicles.passengers(handle) end

--- SET_CAR_HEAVY: three times the mass and five times the turn mass, or the
--- model's own handling again.
---@param handle integer
---@param on boolean
function vehicles.setHeavy(handle, on) end

--- SET_CAR_DENSITY_MULTIPLIER: how much traffic the game spawns, as a factor of
--- the normal density. It is the whole population's number, not one car's.
---@param multiplier number
function vehicles.setDensityMultiplier(multiplier) end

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
---@field getUp fun(self: vehicle): { x: number, y: number, z: number } the car's own up vector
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

---@param model string model name (scripts/core/cmd.lua turns a script's number into one)
---@param x number
---@param y number
---@param z number
---@param heading? number facing, in radians, when the caller cares
---@return integer handle
function objects.create(model, x, y, z, heading) end

---@param handle integer
function objects.remove(handle) end

--- MARK_OBJECT_AS_NO_LONGER_NEEDED: it stops being a mission's and becomes the
--- engine's temporary debris, to be cleaned up with the rest of it. A handle
--- that is already gone does nothing.
---@param handle integer
function objects.release(handle) end

--- An object a script has, as game.object returns it. Every call resolves the
--- handle again and raises when the slot holds something else now, so ask
--- whether it still exists first if the handle was kept.
---@class GTA.Object
---@field getPosition fun(self: GTA.Object): { x: number, y: number, z: number }
---@field setPosition fun(self: GTA.Object, x: number, y: number, z: number) puts it there and clears the space
---@field getHeading fun(self: GTA.Object): number radians
---@field setHeading fun(self: GTA.Object, heading: number)
---@field setVelocity fun(self: GTA.Object, x: number, y: number, z: number) metres per second
---@field setCollision fun(self: GTA.Object, on: boolean)
---@field isVisible fun(self: GTA.Object): boolean
---@field setVisible fun(self: GTA.Object, on: boolean)
---@field hasBeenDamaged fun(self: GTA.Object): boolean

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

--- The object a handle names, as a GTA.Object. Every call resolves the handle
--- again and raises when the object is gone.
---@param handle integer
---@return GTA.Object
function game.object(handle) end

--- GET_GAME_TIMER: milliseconds since the game started, counting through a load.
---@return integer
function game.timer() end

---@return integer hours
---@return integer minutes
function game.getClock() end

---@param hours integer
---@param minutes integer
function game.setClock(hours, minutes) end

---@return integer weather id
function game.weather() end

--- Everything the on-screen timers are, which is the save's `timers` section:
--- the clock in the HUD's corner and the counters beside it. A timer owns its id
--- (the script's variable slot, the stable key a save names it by) and the
--- number it shows; `value` is milliseconds for a clock and a plain number for a
--- counter, `text` is the key of its label when it has one.
---
---   { frozen = false,
---     clocks = { { id = 100, value = 45000, goingDown = true, text = "TIMER" } },
---     counters = { { id = 200, value = 7, type = 0, pos = 0 } } }
---@return table
function game.onscreenTimers() end

--- Puts the timers back as the table says, which is the whole of what is on
--- screen: a timer the table does not have is cleared. Every field defaults, so a
--- short or malformed record puts up a timer with what it does have.
---@param data table
function game.setOnscreenTimers(data) end

--- The number the timer with this id shows, or nil when no timer has that id.
---@param id integer
---@return integer|nil
function game.onscreenTimerValue(id) end

--- Moves the number the timer with this id shows, which is what a script's write
--- to the variable it displays does (core/vars.lua over core/timers.lua). False
--- when no timer has that id.
---@param id integer
---@param value integer
---@return boolean found
function game.setOnscreenTimerValue(id, value) end

---@param name string model name, e.g. "infernus"
---@return integer script model id
function game.modelId(name) end

---@param id integer script model id
---@return string
function game.modelName(id) end

---@return integer 0..65535, the game's own stream
function game.randomInt() end

--- GENERATE_RANDOM_INT's fixed body: a whole number from low to high, from the
--- game's own stream. randomInt is the bare draw (0..32767). This is also the
--- body of GENERATE_RANDOM_INT_IN_RANGE, under the same name (the generated
--- generateRandomIntInRange is the same function).
---@param low integer
---@param high integer
---@return integer
function game.randomIntInRange(low, high) end

---@return number 0..1
function game.randomFloat() end

---@return number the last tick's length in the units GetTimeStep uses
function game.timeStep() end

--- The angle of a 2D vector, in radians.
---@param x number
---@param y number
---@return number
function game.atanOfXY(x, y) end

--- DEBUG_ON and DEBUG_OFF: the script debugger's own drawing, which the game
--- clears at the start of every frame - a script that wants it on sets it every
--- frame.
---@param on boolean
function game.setDebugDraw(on) end

---@param code string a Lua expression to run in the console
function game.eval(code) end

--- Reloads every script, or one source's. A source is "game", or a mod by its
--- folder name (what game.sources() lists). A single source reload stops its
--- threads and hooks, drops its modules and runs its entries again, while the
--- game and the other mods keep running. Returns false for a name it does not
--- know, and nil when it reloaded everything.
---@param source? string
---@return boolean|nil
function game.reloadScripts(source) end

--- The manifest entries: name is the identity a thread and a story are named by
--- ("vice" for the game's, "mymod/probe" for a mod's).
---@return { name: string, path: string, kind: string, source: string, namespace: string|nil }[]
function game.scripts() end

--- The sources a mod.require can name, as the manifests declared them. The
--- game's own is always "game"; a mod without `namespace` has no name, and
--- `directory` is the folder that name reaches (nil for the whole source).
---@return { source: string, namespace: string|nil, directory: string|nil }[]
function game.sources() end

--[[--------------------------------------------------------------------------
    mod: the shared layer and the other sources' modules
--------------------------------------------------------------------------]]

--- Every script runs in its own environment, over a shared layer the core
--- scripts export into. require() only finds the files the source brought;
--- mod.require reaches another source's published folder, and mod.export is
--- how a script puts something where everyone sees it.
---@class mod
mod = {}

--- Puts a value in the shared layer, where the core scripts and every mod see
--- it. A name that is already taken - print, or anything another source
--- exported - is refused with an error instead of being taken over.
---@param name string
---@param value any
function mod.export(name, value) end

---@param namespace string the target's published name, "game" for the game's own
---@param name string a module name, read inside the folder it published
---@return any
function mod.require(namespace, name) end

--[[--------------------------------------------------------------------------
    game.world: the map itself
--------------------------------------------------------------------------]]

---@class gameWorld
game.world = {}

--- The height of the ground at that place.
---@param x number
---@param y number
---@return number
function game.world.groundZ(x, y) end

--- SWITCH_ROADS_ON and SWITCH_ROADS_OFF: the road nodes in the box stop
--- carrying traffic (off true) or start again (off false). The area is a table
--- {x1, y1, z1, x2, y2, z2}, or the six numbers with the flag last.
---@param area { x1: number, y1: number, z1: number, x2: number, y2: number, z2: number }
---@param off boolean
function game.world.switchRoads(area, off) end

--- A script error the Lua layer caught itself: the log, the console (in red) and
--- the error toast get it, the way an error the engine caught does.
---@param where string what was running
---@param message string the error
function game.luaError(where, message) end

--[[--------------------------------------------------------------------------
    models: the numbers a converted script knows, as names
--------------------------------------------------------------------------]]

--- The engine's model table. The engine's own methods take a model's name; a
--- converted script passes the number the .scm was compiled with, and
--- scripts/core/cmd.lua turns one into the other through here.
---@class models
models = {}

--- The name the base game's data gives the model with this number, or nil when
--- no base model has it.
---@param id integer
---@return string|nil
function models.baseName(id) end

--- The model a script's LOAD_SPECIAL_MODEL slot holds, which is what the
--- negative model id -index means, or nil.
---@param index integer
---@return string|nil
function models.usedName(index) end

--- The name of the model in a slot. A name is given back unchanged, so a record
--- written either way reads back.
---@param value integer|string
---@return string|nil
function models.nameOf(value) end

--- The slot the model called name lives in now, or nil.
---@param name string
---@return integer|nil
function models.slotOf(name) end

--[[--------------------------------------------------------------------------
    streaming: models and the scene
--------------------------------------------------------------------------]]

---@class streaming
streaming = {}

--- Requests a script model id (negative ids name the script's object table).
---@param model integer
function streaming.request(model) end

---@param model integer
---@return boolean
function streaming.isLoaded(model) end

--- IS_MODEL_AVAILABLE: whether this install has a model with that name. A name
--- that is not there answers false, not an error.
---@param model string
---@return boolean
function streaming.isAvailable(model) end

--- LOAD_SPECIAL_CHARACTER: streams one of the special character models into a
--- slot the script names it in. The slot is the engine's, 0-based; the opcode's
--- was one more. The model is renamed to the key, lower case.
---@param index integer
---@param key string
function streaming.requestSpecialChar(index, key) end

--- HAS_SPECIAL_CHARACTER_LOADED for the same slot.
---@param index integer
---@return boolean
function streaming.hasSpecialCharLoaded(index) end

--[[--------------------------------------------------------------------------
    stats: the player's record
--------------------------------------------------------------------------]]

---@class stats
stats = {}

--- STORE_SCORE: the money the player has.
---@param index integer player slot
---@return integer
function stats.money(index) end

--- ADD_SCORE's field, as a setter: the money, and never below zero.
---@param index integer player slot
---@param amount integer
function stats.setMoney(index, amount) end

--[[--------------------------------------------------------------------------
    input: the pad
--------------------------------------------------------------------------]]

---@class input
input = {}

--- IS_BUTTON_PRESSED: a key was pressed this frame. The key numbers are the byte
--- code's: 0 left stick X, 1 left stick Y, 2/3 the right stick, 4..7 the
--- shoulders, 8..11 the d-pad, 12 start, 13 select, 14 square, 15 triangle,
--- 16 cross, 17 circle, 18/19 the shocks.
---@param player integer player slot
---@param key integer
---@return boolean
function input.isButtonPressed(player, key) end

--- GET_PAD_STATE: the same key's value this frame, not just whether it is down.
---@param player integer
---@param key integer
---@return integer
function input.getPadState(player, key) end

--- HAS_PAD_IN_HANDS: the pad being used is a controller, not the keyboard and
--- mouse.
---@return boolean
function input.hasPadInHands() end

--- IS_PLAYER_PRESSING_HORN: he is driving, and the horn is down.
---@param player integer
---@return boolean
function input.isPressingHorn(player) end

--- APPLY_BRAKES_TO_PLAYERS_CAR: the handbrake, put on by a script.
---@param player integer
---@param on boolean
function input.applyBrakes(player, on) end

--- Whether the last input came from a controller at all.
---@return boolean
function input.isAffectedByController() end
