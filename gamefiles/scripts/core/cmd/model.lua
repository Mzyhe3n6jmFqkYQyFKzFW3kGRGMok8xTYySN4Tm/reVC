-- Cmd: the model arguments of the converted scripts.
--
-- The engine's methods take a model's name (LuaModelSlot in
-- src/script/LuaModels.cpp): it is what the data is keyed by, and a number there
-- would be a slot a mod may have moved. A converted script still passes the
-- number the .scm was compiled with, or the negative index of a LOAD_SPECIAL_MODEL
-- slot, so this module is the boundary where one becomes the other. Nothing
-- below it guesses: a value with no model raises, and the engine never sees the
-- number.
--
-- cmd.lua reads `args` for the generated table, and the hand-written bodies in
-- core/cmd/*.lua call arg() where they take a model themselves.

local model = {}

-- The opcode whose engine method takes a model, and which argument it is. One
-- row per name; the engine method behind it is the one builtin.lua names. A
-- command with a body in core/cmd/*.lua translates in that body instead (it
-- never reaches this table), which is why the ones that do are not all here.
local args = {
    CREATE_CHAR = { 2 },                        -- peds.create
    CREATE_CAR = { 1 },                         -- vehicles.create
    CREATE_OBJECT = { 1 },                      -- objects.create
    CREATE_OBJECT_NO_OFFSET = { 1 },            -- objects.createNoOffset
    CREATE_PICKUP = { 1 },                      -- pickups.create
    CREATE_CHAR_INSIDE_CAR = { 3 },             -- peds.createInsideCar
    CREATE_CHAR_AS_PASSENGER = { 3 },           -- peds.createAsPassenger
    CREATE_CAR_GENERATOR = { 5 },               -- vehicles.createGenerator
    GET_NUM_OF_MODELS_KILLED_BY_PLAYER = { 1 }, -- player.getNumOfModelsKilled
    IS_MODEL_AVAILABLE = { 1 },                 -- streaming.isAvailable
    IS_CHAR_MODEL = { 2 },                      -- peds.isModel
}

model.args = args

-- The commands that take a model where -1 means "no particular model": a car
-- generator with -1 puts down whatever car the zone calls for (the byte code's
-- own sentinel), and the engine takes that as no name at all. Scripts pass -1
-- for it, and it must not be read as a special model slot.
local anyModel = {
    CREATE_CAR_GENERATOR = true,
}

-- A script's model value as a name: the base game's number, the negative index
-- of a special model slot, or a name already. nil when there is no such model.
function model.name(value)
    if type(value) == "string" then
        return value
    end
    if type(value) ~= "number" then
        return nil
    end
    if value < 0 then
        return models.usedName(-value)
    end
    return models.baseName(value)
end

-- The slot a script's model value names now, for the commands that compare one
-- with the model a car or a character has. nil when there is no such model.
function model.slot(value)
    local name = model.name(value)
    if name == nil then
        return nil
    end
    return models.slotOf(name)
end

-- The name for `opcode`'s model argument, or a Lua error. The opcode is in the
-- message because the caller is a translator: the traceback is what says which
-- script line asked for it.
function model.arg(opcode, value)
    -- A command that takes -1 for "no particular model" first: it is not a
    -- special model slot, and the engine takes the absence as no name at all.
    if anyModel[opcode] and value == -1 then
        return nil
    end

    local name = model.name(value)
    if name == nil then
        error(string.format(
            "cmd.%s: %s is not a model (no base-game model has that number, and "
                .. "no special model slot holds it)", opcode, tostring(value)), 0)
    end
    return name
end

-- `...` with the model arguments of `opcode` replaced by their names.
function model.translate(opcode, ...)
    local at = args[opcode]
    if at == nil then
        return ...
    end
    local count = select("#", ...)
    local list = { ... }
    for i = 1, #at do
        local position = at[i]
        if position <= count then
            list[position] = model.arg(opcode, list[position])
        end
    end
    return table.unpack(list, 1, count)
end

return model
