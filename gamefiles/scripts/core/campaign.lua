---@class campaignMission
---@field id string the SCM's own script_name: what a save holds and what core/mission.lua calls the body
---@field requires? string|string[] the ids that have to be passed before this one is offered
---@field contact? contactSpec where the player walks in to start it
---@field watch? string the SCM name of the thread that watches the point, e.g. "LAW1"; unique in the programme
---@field intro? string text key printed big as the mission starts, e.g. "LAW_1"
---@field start? fun(campaign) the body, usually `function() module.start() end`

-- The story's programme: which mission is on offer, where its contact point is,
-- and the threads the story keeps alive.
--
-- main.scm has no such table. It has one thread per contact point, each a loop
-- that watches a box on the map and launches a mission when the player walks
-- in, plus a flag per mission saying whether it is available:
--
--   :HOT                            :LAW1
--   script_name 'HOT'               script_name 'LAW1'
--   if $222 == 1                    if $passed_LAW1_The_Party == 1
--     terminate_this_script           terminate_this_script
--   if locate_player_on_foot_3d ... if locate_player_on_foot_3d ...
--   if $onmission == 0              if $onmission == 0
--   if can_player_start_mission     if can_player_start_mission
--   print_big 'INT_B' ...           print_big 'LAW_1' ...
--   load_and_launch_mission_internal 2
--
-- That is the same programme in a different shape, and this module is the shape
-- the Lua side needs:
--
--   local campaign = require("core.campaign")
--   local vice = campaign.new("vice")
--   vice:mission{ id = "HOTEL", contact = { ... }, start = hotel.start }
--   vice:mission{ id = "LAWYER1", requires = "HOTEL", contact = { ... } }
--   vice:run()
--
-- What a mission is, as a state:
--
--   locked      what it requires has not happened yet
--   available   it is on offer: its contact point is up and watched
--   running     its body is running now, and no other mission may start
--   passed      it was won, which is what makes the next one available
--   failed      its last attempt was lost; it is offered again, the way the
--               SCM's passed flag stays 0 and the contact point stays up
--
-- Only passed, failed and running are stored (core/save.lua keeps them in the
-- story section); available and locked follow from the ids a mission requires,
-- so they are never written and can never disagree with what was passed.
--
-- Three jobs the SCM gave to different places and this one does in the same
-- place, once a tick:
--
--   * a mission becomes available, so its contact point goes up and a thread
--     watches it. This is where the SCM's `$222 = 1`, its
--     ADD_SPRITE_BLIP_FOR_CONTACT_POINT, its terminate_all_scripts_with_this_name
--     'LAW1' and its start_new_script @LAW1 end up: the story reads that the
--     hotel is passed and does all four, and the mission that was just passed
--     has nothing to do with it;
--   * the watcher starts the mission, in a mission thread of its own, and the
--     story is still there when it ends. A mission cannot start another one
--     from its own teardown (the framework refuses a second mission while the
--     first is finishing), so the hand-over is this module's business;
--   * nothing is written here about a mission that is passed: core/mission.lua
--     records the pass before it emits its end, and this reads that.

local contact = require("core.contact")
local save = require("core.save")

local campaign = {}
campaign.__index = campaign

--- main.scm polled a contact point every $default_wait_time, 250 ms. This looks
--- every tick instead: the test is one comparison and a 1.4 m box at a run is
--- easy to step over once every 250 ms, and a contact point nobody can enter is
--- a mission nobody can start.
local WATCH_MS = 0

-- The story thread's own wait. Both loops yield, so the game is never held up.
local SYNC_MS = 0

--- A story's programme, by the story's name (the one the manifest gives it).
---@param name string
---@return campaign
function campaign.new(name)
    return setmetatable({
        name = name,
        ---@type table<string, campaignMission>
        missions = {},
        ---@type string[] the order they were added in
        order = {},
        ---@type table<string, contactPoint>
        points = {},
        running = false,
    }, campaign)
end

--- Adds a mission to the programme. The id is the link to the mission body: it
--- is the script_name the SCM gave the block and the id core/mission.lua stores,
--- so renaming the file or the body does not move the mission in the story.
---@param def campaignMission
---@return campaign
function campaign:mission(def)
    if def.id == nil then
        error("campaign " .. self.name .. ": a mission needs an id", 2)
    end
    if self.missions[def.id] == nil then
        self.order[#self.order + 1] = def.id
    end
    self.missions[def.id] = def
    return self
end

---@param id string
---@return campaignMission|nil
function campaign:find(id)
    return self.missions[id]
end

--- Whether a mission was passed: what the story reads instead of the SCM's
--- $passed_<name> variables.
---@param id string
---@return boolean
function campaign:passed(id)
    return save.story.completed[id] == true
end

--- Whether what a mission requires has happened: every id it names has been
--- passed, or the story unlocked it with unlock (main.scm's $222 = 1, for a
--- mission something other than a pass opens).
---@param def campaignMission
---@return boolean
function campaign:reached(def)
    if save.story.unlocked[def.id] then
        return true
    end
    local needs = def.requires
    if needs == nil then
        return true
    end
    if type(needs) == "string" then
        return save.story.completed[needs] == true
    end
    for _, id in ipairs(needs) do
        if not save.story.completed[id] then
            return false
        end
    end
    return true
end

--- The state of one mission: "locked", "available", "running", "passed" or
--- "failed", or nil for an id the programme does not have.
---@param id string
---@return string|nil
function campaign:state(id)
    local def = self.missions[id]
    if def == nil then
        return nil
    end
    if save.story.phase == "mission" and save.story.mission == id then
        return "running"
    end
    if save.story.completed[id] then
        return "passed"
    end
    if save.story.failed[id] then
        return "failed"
    end
    if self:reached(def) then
        return "available"
    end
    return "locked"
end

--- Whether the mission is on offer: available, or available again after a lost
--- attempt. This is the test a contact point asks, and what makes a failed
--- mission walkable-in again.
---@param id string
---@return boolean
function campaign:offered(id)
    local state = self:state(id)
    return state == "available" or state == "failed"
end

--- Every mission id the story has, in the order it added them.
---@return string[]
function campaign:ids()
    return self.order
end

--- Opens a mission that no pass opens, the way main.scm set a flag: the id is
--- in the save from then on.
---@param id string
function campaign:unlock(id)
    save.story.unlocked[id] = true
end

--- Closes it again.
---@param id string
function campaign:lock(id)
    save.story.unlocked[id] = nil
end

--- Starts a mission in a thread of its own, and says whether it went.
--- The mission body is the mission's own `start`, which runs core/mission.lua
--- in the thread it is given; the caller keeps its own place, so the story is
--- still there to see the mission end and to put the next contact point up.
---
--- It does not ask whether the mission is on offer: that is the watcher's
--- question, and asking it here would make a console start of a passed mission
--- impossible. What it does refuse is a second mission, which the framework
--- refuses as well.
---@param id string
---@return boolean started
---@return string|nil reason
function campaign:start(id)
    local def = self.missions[id]
    if def == nil then
        return false, "no mission " .. tostring(id) .. " in the programme"
    end
    if def.start == nil then
        return false, "the mission has no body yet"
    end
    if save.story.phase == "mission" then
        return false, "a mission is already running: " .. tostring(save.story.mission)
    end
    if missions.onMission() then
        return false, "the game is already on a mission"
    end
    if def.intro ~= nil then
        -- print_big 'LAW_1' 15000 ms 2: the engine takes the style one lower
        messages.printBig(def.intro, 15000, 1)
    end
    scheduler.start(function()
        def.start(self)
    end, "lua:mission:" .. id, true, true)
    return true
end

--- The thread name a contact point's watcher is given: "lua:" so a new game
--- stops it with the rest of the story's threads, then the SCM's own name of
--- that thread when the mission gives one.
---@param def campaignMission
---@return string
local function watcherName(def)
    return "lua:" .. (def.watch or ("contact:" .. def.id))
end

--- Keeps a thread the story owns, by a name of its own: starts it when it is not
--- running, and does nothing when it is. START_NEW_SCRIPT and TERMINATE_ALL_
--- SCRIPTS_WITH_THIS_NAME are one call each here, and a background thread (the
--- lawyer's office, a phone that rings) is the same call a watcher gets.
---@param name string
---@param fn fun()
---@return boolean started false when it was already running
function campaign:thread(name, fn)
    if scheduler.running(name) then
        return false
    end
    return scheduler.start(fn, name, false, false)
end

--- Stops every thread with this name, the way the SCM stopped a script by its
--- SCRIPT_NAME.
---@param name string
function campaign:stopThread(name)
    scheduler.stopByName(name)
end

-- A contact point's watcher: main.scm's ADD_SPRITE_BLIP_FOR_CONTACT_POINT loop.
-- It is a thread of the story's, not of the mission it starts, so the mission
-- ends without taking its watcher with it and the story can stop it whenever
-- the mission stops being on offer.
local function watch(self, def, point)
    local id = def.id
    while true do
        wait(WATCH_MS)
        if self:offered(id) and point:inside() and player.canStartMission(0) then
            self:start(id)
            return
        end
    end
end

-- Whether the mission's contact point should be up and watched: it is on offer,
-- it has somewhere to walk in, and there is a mission to run when you get there.
local function watchesPoint(self, def)
    return self:offered(def.id) and def.contact ~= nil and def.start ~= nil
end

--- One pass over the programme: what is on offer has its point on the map and a
--- thread watching it, everything else has neither. A pass, a load or an unlock
--- needs no announcement then: the next pass sees it, which is what makes the
--- hand-over from one mission to the next the story's own doing.
function campaign:tick()
    for _, id in ipairs(self.order) do
        local def = self.missions[id]
        local point = self.points[id]
        local name = watcherName(def)
        if watchesPoint(self, def) then
            if point == nil then
                point = contact.new(def.contact)
                self.points[id] = point
            end
            point:show()
            self:thread(name, function()
                watch(self, def, point)
            end)
        else
            if point ~= nil then
                point:hide()
            end
            if scheduler.running(name) then
                self:stopThread(name)
            end
        end
    end
end

--- Takes the story's map back from a save that was just read.
function campaign:resumed()
    -- A save keeps the blips with the rest of the world, but not the point that
    -- made one: take every contact blip off the map and let the next pass put
    -- up the ones the loaded state says are there.
    contact.reset()
    for _, point in pairs(self.points) do
        point:forget()
    end
end

--- Runs the story: a thread that keeps the programme and the map in step until
--- the game goes away. Called once, from the story script.
function campaign:run()
    if self.running then
        return
    end
    self.running = true
    game.on("load", function()
        self:resumed()
    end)
    while self.running do
        self:tick()
        wait(SYNC_MS)
    end
end

--- Stops the story's own loop.
function campaign:stop()
    self.running = false
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("campaign", campaign)

return campaign
