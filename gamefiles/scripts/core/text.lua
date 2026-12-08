-- The text a script puts at a screen position: DISPLAY_TEXT and the SET_TEXT_*
-- opcodes that style the line that comes next, as Lua.
--
-- The line is a key, a position and whatever style the script set; the wording
-- stays the game's (a GXT key, so the language still applies when it is drawn)
-- and the engine draws it with the same font calls it always used, in the two
-- passes CHud asks for: the lines marked before-fade go under the fade, the
-- rest over it.
--
-- The byte code kept a line per array slot and restarted from the defaults on
-- the next one, which is why the style is a pending table here: a SET_TEXT_*
-- styles the line the next DISPLAY_TEXT adds, and then it is gone.
--
-- USE_TEXT_COMMANDS decides whether the lines are per frame at all. Without it
-- the list is never emptied, which is what the story script relied on for its
-- opening titles; with 1 it is emptied once more and the flag falls back to 0,
-- with 2 it stays on.

---@class text
text = text or {}

local MAX_LINES = 48

-- the lines to draw, in the order they were added
local lines = {}
-- the style of the next line
local style = {}
-- 0 = the list is not per frame, 1 = once more, 2 = always
local enabled = 0

---@param on any the opcode's 0/1, or a boolean
---@return boolean
local function flag(on)
    if on == nil then
        return true
    end
    if on == false or on == 0 then
        return false
    end
    return true
end

--- The size of the next line's text.
---@param x number
---@param y number
function text.scale(x, y)
    style.scaleX = x
    style.scaleY = y
end

---@param r integer
---@param g integer
---@param b integer
---@param a integer
function text.colour(r, g, b, a)
    style.red = r
    style.green = g
    style.blue = b
    style.alpha = a
end

---@param on boolean|integer
function text.justify(on)
    style.justify = flag(on)
end

---@param on boolean|integer
function text.rightJustify(on)
    style.rightJustify = flag(on)
end

---@param on boolean|integer
function text.centre(on)
    style.centred = flag(on)
end

---@param x number
function text.wrapX(x)
    style.wrapX = x
end

---@param size number
function text.centreSize(size)
    style.centreSize = size
end

---@param on boolean|integer
function text.background(on)
    style.background = flag(on)
end

---@param r integer
---@param g integer
---@param b integer
---@param a integer
function text.backgroundColor(r, g, b, a)
    style.backgroundRed = r
    style.backgroundGreen = g
    style.backgroundBlue = b
    style.backgroundAlpha = a
end

---@param on boolean|integer
function text.backgroundOnly(on)
    style.backgroundOnly = flag(on)
end

---@param on boolean|integer
function text.proportional(on)
    style.proportional = flag(on)
end

---@param font integer
function text.font(font)
    style.font = font
end

---@param on boolean|integer
function text.beforeFade(on)
    style.beforeFade = flag(on)
end

--- Adds a line at a screen position; numbers fill the key's placeholders, in
--- the order the game's text expects them.
---@param x number
---@param y number
---@param key string GXT key
---@param ... integer the numbers, up to six
function text.display(x, y, key, ...)
    if #lines >= MAX_LINES then
        return
    end
    local line = { key = key, x = x, y = y }
    for i = 1, select("#", ...) do
        line["n" .. i] = select(i, ...)
    end
    setmetatable(line, { __index = style })
    lines[#lines + 1] = line
    style = {}
end

---@param mode integer 0 off, 1 once more, 2 keep
function text.useCommands(mode)
    enabled = mode or 0
end

--- A new tick: ends the lines of the last one, if the script asked for that.
---@return boolean whether the list is per frame at all
function text.tick()
    local on = enabled ~= 0
    if on then
        lines = {}
        style = {}
        if enabled == 1 then
            enabled = 0
        end
    end
    return on
end

--- Forgets everything, for a new game.
function text.reset()
    lines = {}
    style = {}
    enabled = 0
end

--- Draws the lines of one pass; called from C++ (CHud).
---@param beforeFade boolean
function text.draw(beforeFade)
    for i = 1, #lines do
        local line = lines[i]
        local before = line.beforeFade
        if before == nil then
            before = false
        end
        if before == beforeFade then
            messages.drawText(line)
        end
    end
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("text", text)

return text
