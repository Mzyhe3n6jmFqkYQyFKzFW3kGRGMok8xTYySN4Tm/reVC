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

-- A contact point: the blip that says "the mission is here", and the box around
-- it that the player has to walk into. This is main.scm's
-- ADD_SPRITE_BLIP_FOR_CONTACT_POINT and the LOCATE_PLAYER_*_3D test that went
-- with it, in one record:
--
--   local contact = require("core.contact")
--   local point = contact.new{ x = 209.5, y = -1288.9, z = 12.4,
--                              radius = {1.4, 1.8, 1.5}, icon = 19,
--                              marker = {219.8, -1273.5, 11.0},
--                              display = radar.blipOnly }
--   point:show()                       -- ADD_SPRITE_BLIP_FOR_CONTACT_POINT
--   if point:inside() then ... end     -- LOCATE_PLAYER_ON_FOOT_3D
--   point:hide()                       -- REMOVE_BLIP
--
-- A point is a place and an icon; whether the mission is on offer is the
-- story's business (core/campaign.lua), so nothing here knows about missions.
-- Several points can be on the map at once, which is what the campaign does
-- when two missions are available.
--
-- The blip is the game's contact blip type, the one the SCM's
-- ADD_SPRITE_BLIP_FOR_CONTACT_POINT created, so the icon on the radar and the
-- marker in the world are the engine's own. It is also why RADAR has the point
-- in its list: a save keeps it with the rest of the blips. A load gives the
-- blips back without the point that made them, which is what contact.reset is
-- for.

local contact = {}

-- The box is three half-extents, the way the opcodes take them: main.scm wrote
-- `radius 1.4 1.8 1.5`, which is 1.4 metres either side in x, 1.8 in y and 1.5
-- in z. One number means the same in all three.
local function halfExtents(radius)
    if radius == nil then
        return 4.0, 4.0, 4.0
    end
    if type(radius) == "table" then
        return radius[1], radius[2] or radius[1], radius[3] or radius[1]
    end
    return radius, radius, radius
end

-- The three numbers of a position, whether it is written {x, y, z} or {x=, y=, z=}.
local function position(at, x, y, z)
    if at == nil then
        return x, y, z
    end
    return at[1] or at.x, at[2] or at.y, at[3] or at.z
end

local point = {}
point.__index = point

--- Makes a contact point. It is not on the map until show is called.
---@param spec contactSpec
---@return contactPoint
function contact.new(spec)
    local rx, ry, rz = halfExtents(spec.radius)
    local mx, my, mz = position(spec.marker, spec.x, spec.y, spec.z)
    return setmetatable({
        x = spec.x, y = spec.y, z = spec.z,
        rx = rx, ry = ry, rz = rz,
        icon = spec.icon,
        marker = { x = mx, y = my, z = mz },
        display = spec.display,
        shortRange = spec.shortRange and true or false,
        onFoot = spec.onFoot ~= false,
        blip = nil,
    }, point)
end

--- Puts the point on the map: the icon at its marker, and the marker the engine
--- draws for a contact blip. Showing a point that is already up does nothing.
---@return integer|nil blip
function point:show()
    if self.blip ~= nil then
        return self.blip
    end
    local marker = self.marker
    local handle
    if self.shortRange then
        -- ADD_SHORT_RANGE_SPRITE_BLIP_FOR_CONTACT_POINT
        handle = radar.addShortRange(marker.x, marker.y, marker.z, radar.contact, self.display)
    else
        handle = radar.addCoord(marker.x, marker.y, marker.z, radar.contact, self.display)
    end
    if handle ~= nil and handle >= 0 then
        self.blip = handle
        if self.icon ~= nil then
            radar.sprite(handle, self.icon)
        end
    end
    return self.blip
end

--- Takes the point off the map.
function point:hide()
    if self.blip ~= nil then
        radar.remove(self.blip)
        self.blip = nil
    end
end

---@return boolean whether the point is on the map
function point:shows()
    return self.blip ~= nil
end

--- Forgets the blip without removing it. A load puts the blips back as plain
--- records, so the handle a point held names nothing: the point is forgotten
--- and contact.reset has already taken those blips off the map.
function point:forget()
    self.blip = nil
end

--- Whether the player is inside the trigger box. On foot unless the point says
--- any means, and false while the player is not playing: a point nobody can
--- walk into is not a point that was entered.
---@return boolean
function point:inside()
    if not cmd.IS_PLAYER_PLAYING(0) then
        return false
    end
    if self.onFoot then
        -- LOCATE_PLAYER_ON_FOOT_3D $player_char 0 x y z radius rx ry rz
        return cmd.LOCATE_PLAYER_ON_FOOT_3D(0, self.x, self.y, self.z,
                                            self.rx, self.ry, self.rz, 0) == true
    end
    return cmd.LOCATE_PLAYER_ANY_MEANS_3D(0, self.x, self.y, self.z,
                                          self.rx, self.ry, self.rz, 0) == true
end

--- Takes every contact blip off the map. The story re-derives which ones should
--- be there from the state a load brought back, so this is what puts the map
--- and that state in step: a blip restored by the save is not a point the story
--- can watch any more.
function contact.reset()
    for _, record in ipairs(radar.all()) do
        if record.kind == radar.contact then
            radar.remove(record.index)
        end
    end
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("contact", contact)

return contact
