-- The rectangles a script draws, as Lua.
--
--   DRAW_RECT                     rects.add(x, y, w, h, r, g, b, a)
--   DRAW_SPRITE                   rects.sprite(texture, x, y, w, h, r, g, b, a)
--   SET_SPRITES_DRAW_BEFORE_FADE  rects.beforeFade(on)
--
-- A rectangle is a screen rectangle plus a colour, and it may be a script
-- sprite: LOAD_SPRITE fills the engine's own sprite slots and DRAW_SPRITE names
-- one of them, so a texture is the slot (from 0) and -1 is a plain rectangle.
--
-- The list is one frame long. What "a frame" means is USE_TEXT_COMMANDS' answer,
-- the same one the text lines follow: a new tick empties the list only when the
-- script said its lines are per frame, which is how the opening titles kept
-- their rectangles on screen. C++ asks text.tick first and empties this list
-- only when that said yes.
--
-- The drawing is not here: script.drawRect is the engine's CSprite2d call, so a
-- rectangle keeps its sprite and the before/after-fade passes the hud draws in.
--
-- The C++ list was sixteen slots filled from the first one, and the before-fade
-- flag was a field of the slot the next rectangle would take: it therefore
-- belongs to the next rectangle and to nothing after it, which is how it works
-- here too.

rects = rects or {}

local MAX_RECTS = 16

-- this tick's rectangles, in the order the script added them
local list = {}
-- what SET_SPRITES_DRAW_BEFORE_FADE set for the next rectangle
local beforeFade = false

---@param on boolean|integer
---@return boolean
local function flag(on)
    return on ~= 0 and on ~= false
end

--- Adds a rectangle, with the before-fade flag of the moment it is added.
---@param rectangle table
local function push(rectangle)
    if #list >= MAX_RECTS then
        return
    end
    rectangle.beforeFade = beforeFade
    beforeFade = false
    list[#list + 1] = rectangle
end

--- DRAW_RECT: x, y is a corner and w, h the size, in screen pixels.
---@param x number
---@param y number
---@param w number
---@param h number
---@param r integer
---@param g integer
---@param b integer
---@param a integer
function rects.add(x, y, w, h, r, g, b, a)
    push({
        texture = -1,
        left = x,
        top = y,
        right = x + w,
        bottom = y + h,
        red = r,
        green = g,
        blue = b,
        alpha = a,
    })
end

--- DRAW_SPRITE: the same rectangle, textured with a sprite LOAD_SPRITE loaded.
---@param texture integer script sprite slot from 0, -1 for none
---@param x number
---@param y number
---@param w number
---@param h number
---@param r integer
---@param g integer
---@param b integer
---@param a integer
function rects.sprite(texture, x, y, w, h, r, g, b, a)
    push({
        texture = texture,
        left = x,
        top = y,
        right = x + w,
        bottom = y + h,
        red = r,
        green = g,
        blue = b,
        alpha = a,
    })
end

--- SET_SPRITES_DRAW_BEFORE_FADE: puts the next rectangle under the fade.
---@param on boolean|integer
function rects.beforeFade(on)
    beforeFade = flag(on)
end

--- A new tick: the rectangles of the last one are gone. Called from C++
--- (CTheScripts::Process) only when the text lines are per frame.
function rects.tick()
    list = {}
    beforeFade = false
end

--- Forgets everything, for a new game.
function rects.reset()
    list = {}
    beforeFade = false
end

--- Draws the rectangles of one pass; called from C++ (CHud), which asks for the
--- under-fade pass first.
---@param underFade boolean
function rects.draw(underFade)
    for i = 1, #list do
        local rectangle = list[i]
        if rectangle.beforeFade == underFade then
            script.drawRect(rectangle)
        end
    end
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("rects", rects)

return rects
