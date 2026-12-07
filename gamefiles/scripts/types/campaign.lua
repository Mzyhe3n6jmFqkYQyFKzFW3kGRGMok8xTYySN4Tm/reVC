---@meta
--
-- core/campaign.lua, described for LuaLS.
--
-- The story's programme: which mission is on offer, where its contact point is,
-- and the threads the story keeps. A module, so a script gets it with
-- `local campaign = require("core.campaign")`; this says what that table has.
-- Nothing here runs, and the game never loads this folder.

---@class campaignMission
---@field id string the SCM's own script_name: what a save holds and what core/mission.lua calls the body
---@field requires? string|string[] the ids that have to be passed before this one is offered
---@field contact? contactSpec where the player walks in to start it
---@field watch? string the SCM name of the thread that watches that point, e.g. "LAW1"; unique in the programme
---@field intro? string text key printed big as the mission starts, e.g. "LAW_1"
---@field start? fun(campaign) the body, usually `function() module.start() end`

---@class campaign
local campaign = {}

--- A story's programme, by the story's name (the one the manifest gives it).
---@param name string
---@return campaign
function campaign.new(name) end

--- Adds a mission to the programme and returns the programme.
---@param self campaign
---@param def campaignMission
---@return campaign
function campaign.mission(self, def) end

--- One mission the programme has, or nil.
---@param self campaign
---@param id string
---@return campaignMission|nil
function campaign.find(self, id) end

--- Every mission id, in the order they were added.
---@param self campaign
---@return string[]
function campaign.ids(self) end

--- "locked", "available", "running", "passed" or "failed"; nil for an id the
--- programme does not have.
---@param self campaign
---@param id string
---@return string|nil
function campaign.state(self, id) end

--- Whether a mission was passed.
---@param self campaign
---@param id string
---@return boolean
function campaign.passed(self, id) end

--- Whether the mission is on offer: available, or available again after a lost
--- attempt.
---@param self campaign
---@param id string
---@return boolean
function campaign.offered(self, id) end

--- Whether what a mission requires has happened: every id it names was passed,
--- or the story unlocked it.
---@param self campaign
---@param def campaignMission
---@return boolean
function campaign.reached(self, def) end

--- Opens a mission no pass opens, the way main.scm set a flag: it is in the save
--- from then on.
---@param self campaign
---@param id string
function campaign.unlock(self, id) end

--- Closes it again.
---@param self campaign
---@param id string
function campaign.lock(self, id) end

--- Starts a mission in a thread of its own, and says whether it went.
---@param self campaign
---@param id string
---@return boolean started
---@return string|nil reason
function campaign.start(self, id) end

--- Keeps a thread the story owns, by name: starts it when it is not running and
--- does nothing when it is. START_NEW_SCRIPT, with the name as its own guard.
---@param self campaign
---@param name string
---@param fn fun()
---@return boolean started false when it was already running
function campaign.thread(self, name, fn) end

--- Stops every thread with this name: TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME.
---@param self campaign
---@param name string
function campaign.stopThread(self, name) end

--- One pass over the programme: what is on offer has its point and its watcher,
--- everything else has neither.
---@param self campaign
function campaign.tick(self) end

--- Takes the story's map back from a save that was just read.
---@param self campaign
function campaign.resumed(self) end

--- Runs the story's loop until the game goes away. Called once, by the story
--- script.
---@param self campaign
function campaign.run(self) end

--- Stops the story's loop.
---@param self campaign
function campaign.stop(self) end

return campaign
