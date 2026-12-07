---@meta
--
-- core/contact.lua, described for LuaLS.
--
-- A contact point is a blip on the map and the box around it the player has to
-- walk into. A module, so a script gets it with
-- `local contact = require("core.contact")`; this says what that table has.
-- Nothing here runs, and the game never loads this folder.

---@class contactSpec
---@field x number the point the player has to reach
---@field y number
---@field z number
---@field radius? number|number[] half-extent of the trigger box, 4.0 when absent
---@field icon? integer radar sprite, 0 when absent
---@field marker? number[] where the icon sits on the map, the trigger point when absent
---@field display? integer radar.blipOnly and friends, radar.both when absent
---@field shortRange? boolean only shown on the radar up close
---@field onFoot? boolean on foot when absent, which is what the missions asked

---@class contactPoint
---@field x number
---@field y number
---@field z number
---@field rx number half-extent in x
---@field ry number half-extent in y
---@field rz number half-extent in z
---@field icon? integer the radar sprite
---@field marker { x: number, y: number, z: number } where the icon sits
---@field display? integer
---@field shortRange boolean
---@field onFoot boolean
---@field blip? integer the blip handle while it is on the map

---@class contact
local contact = {}

--- Makes a point. It is not on the map until show is called.
---@param spec contactSpec
---@return contactPoint
function contact.new(spec) end

--- Takes every contact blip off the map: what a load does, since the save gives
--- the blips back without the points that made them.
function contact.reset() end

--- Puts the point on the map: ADD_SPRITE_BLIP_FOR_CONTACT_POINT.
---@param self contactPoint
---@return integer|nil blip
function contactPoint.show(self) end

--- Takes it off the map: REMOVE_BLIP.
---@param self contactPoint
function contactPoint.hide(self) end

---@param self contactPoint
---@return boolean whether it is on the map
function contactPoint.shows(self) end

--- Forgets the blip without removing it, for a point whose blip a load replaced.
---@param self contactPoint
function contactPoint.forget(self) end

--- Whether the player is inside the trigger box: LOCATE_PLAYER_ON_FOOT_3D, or
--- LOCATE_PLAYER_ANY_MEANS_3D for a point that says so.
---@param self contactPoint
---@return boolean
function contactPoint.inside(self) end

return contact
