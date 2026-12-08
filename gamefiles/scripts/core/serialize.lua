--- Binary encode/decode for the values a save holds.
---
--- A save is one Lua table: strings, numbers, booleans and nested tables (and
--- nil inside a table is simply absent). This turns that table into a byte
--- string and back, so the file is compact, has a version of its own and owes
--- nothing to the old GTAVCsf*.b layout.
---
--- Every value is a tag byte and then its payload, little endian:
---
---   0 nil, 1 false, 2 true
---   3 integer (int64), 4 float (double)
---   5 string: uint32 length, bytes
---   6 table: uint32 pair count, then key and value for each
---
--- The format is deliberately flat: a value the writer did not mean to write
--- (a function, a userdata) is an error, not a silently empty field.
local serialize = {}

local T_NIL = 0
local T_FALSE = 1
local T_TRUE = 2
local T_INT = 3
local T_FLOAT = 4
local T_STRING = 5
local T_TABLE = 6

local MAX_DEPTH = 32

---@param value any
---@param out string[]
---@param depth integer
local function encodeValue(value, out, depth)
    local kind = type(value)
    if value == nil then
        out[#out + 1] = string.char(T_NIL)
    elseif kind == "boolean" then
        out[#out + 1] = string.char(value and T_TRUE or T_FALSE)
    elseif kind == "number" then
        if math.type(value) == "integer" then
            out[#out + 1] = string.pack("<Bj", T_INT, value)
        else
            out[#out + 1] = string.pack("<Bd", T_FLOAT, value)
        end
    elseif kind == "string" then
        out[#out + 1] = string.pack("<BI4", T_STRING, #value) .. value
    elseif kind == "table" then
        if depth >= MAX_DEPTH then
            error("serialize: a table nests more than " .. MAX_DEPTH .. " deep", 0)
        end
        local count = 0
        for _ in pairs(value) do
            count = count + 1
        end
        out[#out + 1] = string.pack("<BI4", T_TABLE, count)
        for key, item in pairs(value) do
            encodeValue(key, out, depth + 1)
            encodeValue(item, out, depth + 1)
        end
    else
        error("serialize: cannot save a " .. kind, 0)
    end
end

--- The bytes of a value.
---@param value any
---@return string
function serialize.encode(value)
    local out = {}
    encodeValue(value, out, 0)
    return table.concat(out)
end

---@param bytes string
---@param at integer
---@return any value
---@return integer nextAt
local function decodeValue(bytes, at)
    local tag = string.byte(bytes, at)
    if tag == nil then
        error("serialize: the data ends in the middle of a value", 0)
    end
    at = at + 1

    if tag == T_NIL then
        return nil, at
    elseif tag == T_FALSE then
        return false, at
    elseif tag == T_TRUE then
        return true, at
    elseif tag == T_INT then
        return string.unpack("<j", bytes, at)
    elseif tag == T_FLOAT then
        return string.unpack("<d", bytes, at)
    elseif tag == T_STRING then
        local length
        length, at = string.unpack("<I4", bytes, at)
        return string.sub(bytes, at, at + length - 1), at + length
    elseif tag == T_TABLE then
        local count
        count, at = string.unpack("<I4", bytes, at)
        local result = {}
        for _ = 1, count do
            local key
            local value
            key, at = decodeValue(bytes, at)
            value, at = decodeValue(bytes, at)
            result[key] = value
        end
        return result, at
    end
    error("serialize: unknown tag " .. tostring(tag) .. " at " .. (at - 1), 0)
end

--- The value the bytes hold, or nil and a reason.
---@param bytes string
---@return any value
---@return string|nil error
function serialize.decode(bytes)
    if type(bytes) ~= "string" then
        return nil, "not a string"
    end
    local ok, value, at = pcall(decodeValue, bytes, 1)
    if not ok then
        return nil, value
    end
    if at ~= #bytes + 1 then
        return nil, "trailing bytes after the value"
    end
    return value
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("serialize", serialize)

return serialize
