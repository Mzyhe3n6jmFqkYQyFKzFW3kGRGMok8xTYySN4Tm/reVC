-- Cmd: opcodes 200..299, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0200_0299.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- Written out here: the questions that are a handle lookup and a comparison.
--
--   219..224  IS_CHAR_IN_CAR, IS_PLAYER_IN_CAR, IS_CHAR_IN_MODEL,
--             IS_PLAYER_IN_MODEL, IS_CHAR_IN_ANY_CAR, IS_PLAYER_IN_ANY_CAR
--   227..262  the twenty-four LOCATE_* that do not ask whether the subject is
--             stopped (the twelve that do are below): the box test, and the
--             on-foot or in-a-car answer
--
-- Still a module call, and why:
--
--   200..213, 215
--             VAR_FLOAT, LVAR_INT/FLOAT, LBRACKET/RBRACKET, REPEAT, ENDREPEAT,
--             IF, IFNOT, ELSE, ENDIF, WHILE, WHILENOT, ENDWHILE,
--             LAUNCH_MISSION: the byte code's own control flow and variables,
--             which utils/scm2lua.py writes as Lua's if/while/repeat, as
--             core/scm.lua's variables and as script.startMission, so no
--             converted script calls them. The C++ switch has no body for them
--             anyway (they hit script_assert), so there is nothing to write.
--   214       ANDOR: how many conditions follow and how they join. The
--             converter writes `and`/`or` into the expression, so nothing
--             calls it; the C++ body is per-thread state that the bridge would
--             keep on its one shared script object.
--   216       MISSION_HAS_FINISHED: ported in core/cmd.lua, where the mission
--             bookkeeping lives.
--   217, 218  STORE_CAR_CHAR_IS_IN, STORE_CAR_PLAYER_IS_IN: engine state a
--             script does not reach from Lua. CTheScripts::StoreVehicleIndex,
--             the interesting-vehicle list, CCarCtrl's random/mission counters
--             and the cleanup entry the opcode adds. Needs peds.storeCarIs /
--             player.storeCarIs written by hand (the bridges of that name are
--             these two opcodes).
--   225, 226  IS_BUTTON_PRESSED, GET_PAD_STATE: GetPadState(player, key). Needs
--             the input module written by hand (input.isButtonPressed).
--   230..259  the twelve LOCATE_STOPPED_*: the stopped test is
--             CTheScripts::IsPedStopped/IsPlayerStopped - the move state, the
--             run-stop and jump animations, bIsStanding, the animation move
--             delta, and for a car its travelled distance. Needs
--             peds.isStopped(handle) / player.isStopped(index).
--   263, 264  CREATE_OBJECT, DELETE_OBJECT: ported in core/cmd.lua.
--             DELETE_OBJECT there does not take the object off the mission
--             cleanup list the way the C++ did; that needs a Lua call for
--             CMissionCleanUp::RemoveEntityFromList (missions.untrackEntity).
--   265..267  ADD_SCORE, IS_SCORE_GREATER, STORE_SCORE: CPlayerInfo's money.
--             Needs stats.money(index) / stats.setMoney(index, amount).
--   268       GIVE_REMOTE_CONTROLLED_CAR_TO_PLAYER: CRemote::GivePlayer-
--             RemoteControlledCar, an engine setup, not a few lines of Lua.
--   269..272  the wanted level: ported in core/cmd.lua (player.setWanted...).
--   273, 274  SET_DEATHARREST_STATE, HAS_DEATHARREST_BEEN_EXECUTED: the
--             deatharrest flag is a CRunningScript field the engine reads when
--             the player dies; a Lua thread has no such field.
--   275..278  ADD_AMMO_TO_PLAYER/CHAR/CAR, IS_PLAYER_STILL_ALIVE: there is no
--             weapon API on the Lua side (CPed::GrantAmmo) and no player health
--             state; 275, 277 and 278 have no body in the C++ switch at all.
--   279       IS_PLAYER_DEAD: CPlayerInfo::m_WBState (wasted).
--   280, 281  IS_CHAR_DEAD, IS_CAR_DEAD: CPed::DyingOrDead() and the vehicle's
--             wrecked status plus bIsDrowning, and both answer true for a
--             handle that no longer resolves - the one place where a gone
--             handle is not an error. Needs peds.isDead / vehicles.isDead
--             written by hand (the bridge of that name is this opcode).
--   282       SET_CHAR_THREAT_SEARCH: m_fearFlags |= the argument. Needs
--             peds.addFearFlags(handle, flags).
--   283       SET_CHAR_THREAT_REACTION: no body in the C++ switch.
--   284, 295  SET_CHAR_OBJ_NO_OBJ, IS_CHAR_OBJECTIVE_PASSED: the objective and
--             bScriptObjectiveCompleted. Needs peds.clearObjective(handle) and
--             an objective-passed question that is not the opcode itself.
--   285..288, 294, 296, 297
--             no body in the C++ switch (commented out or "not implemented"),
--             so the opcode does nothing there and there is nothing to write.
--   289       IS_PLAYER_IN_ZONE: CTheZones' navigation zones (zones.dat). The
--             zone label comes in as a normal string argument. Needs
--             world.playerInZone(index, label).
--   290       IS_PLAYER_PRESSING_HORN: the driver's ped state and the pad's
--             horn. Needs input and a ped-state question.
--   291       HAS_CHAR_SPOTTED_PLAYER: CPed::OurPedCanSeeThisOne, the AI's own
--             visibility test.
--   292       HAS_PAD_IN_HANDS: CPad::GetPad(0)->IsAffectedByController.
--             Needs the input module.
--   298       CREATE_CHAR_INSIDE_CAR: the create's own class choice, the seat,
--             the in-car anims, the vehicle status and the cleanup entry. Needs
--             peds.createInCar(handle, pedType, model); peds.create plus
--             ped:enterVehicle is not the same warp.
--   299       WARP_PLAYER_FROM_CAR_TO_COORD: the player's exit from the car is
--             CPed's own code (RemoveInCarAnims, ReplaceWeaponWhenExiting-
--             Vehicle, the idle animation, ...). Needs player.warpFromCar.

-- The car a ped is in, as the handle the scripts pass around, or nil.
local function carOf(ped)
    if not ped:isInVehicle() then
        return nil
    end
    return game.handle(ped:getVehicle())
end

-- 219 IS_CHAR_IN_CAR: in that car, not merely in a car.
function cmd.IS_CHAR_IN_CAR(handle, vehicle)
    local car = carOf(game.ped(handle))
    return car ~= nil and car == vehicle
end

-- 220 IS_PLAYER_IN_CAR: the same question about the player. The index names a
-- player slot and there is one (NUMPLAYERS), the one game.player() answers.
function cmd.IS_PLAYER_IN_CAR(index, vehicle)
    local car = carOf(game.player())
    return car ~= nil and car == vehicle
end

-- 221 IS_CHAR_IN_MODEL: the model of the car the character is sitting in. The
-- model is compared as the script gives it, which is what the opcode did.
function cmd.IS_CHAR_IN_MODEL(handle, model)
    local ped = game.ped(handle)
    if not ped:isInVehicle() then
        return false
    end
    return ped:getVehicle():model() == model
end

-- 222 IS_PLAYER_IN_MODEL
function cmd.IS_PLAYER_IN_MODEL(index, model)
    local ped = game.player()
    if not ped:isInVehicle() then
        return false
    end
    return ped:getVehicle():model() == model
end

-- 223 IS_CHAR_IN_ANY_CAR
function cmd.IS_CHAR_IN_ANY_CAR(handle)
    return game.ped(handle):isInVehicle()
end

-- 224 IS_PLAYER_IN_ANY_CAR
function cmd.IS_PLAYER_IN_ANY_CAR(index)
    return game.player():isInVehicle()
end

-- The byte code's box test: the point is inside the box whose half-extents are
-- dX, dY (and dZ), compared the way the C++ compared them.
local function inBox2(px, py, x, y, dx, dy)
    return x - dx <= px and x + dx >= px
        and y - dy <= py and y + dy >= py
end

local function inBox3(px, py, pz, x, y, z, dx, dy, dz)
    return inBox2(px, py, x, y, dx, dy)
        and z - dz <= pz and z + dz >= pz
end

-- Where a character is for these tests: a character in a car is where the car
-- is (the C++ read m_pMyVehicle->GetPosition()).
local function charSpot(handle)
    local ped = game.ped(handle)
    local inCar = ped:isInVehicle()
    local p
    if inCar then
        p = ped:getVehicle():getPosition()
    else
        p = ped:getPosition()
    end
    return p.x, p.y, p.z, inCar
end

-- The player's position, which is CPlayerInfo::GetPos (the car when he is in
-- one), and whether he is in a car.
local function playerSpot(index)
    local px, py, pz = player.coords(index)
    return px, py, pz, game.player():isInVehicle()
end

-- The three questions the LOCATE_* family asks once the box is hit: any means
-- is being there at all, on foot is being there and not in a car, in a car is
-- being there and in one.
local function answer(kind, inCar, inside)
    if not inside then
        return false
    end
    if kind == "any" then
        return true
    end
    if kind == "foot" then
        return not inCar
    end
    return inCar
end

local function playerPoint2d(index, kind, x, y, dx, dy)
    local px, py, _, inCar = playerSpot(index)
    return answer(kind, inCar, inBox2(px, py, x, y, dx, dy))
end

local function playerPoint3d(index, kind, x, y, z, dx, dy, dz)
    local px, py, pz, inCar = playerSpot(index)
    return answer(kind, inCar, inBox3(px, py, pz, x, y, z, dx, dy, dz))
end

local function charPoint2d(handle, kind, x, y, dx, dy)
    local px, py, _, inCar = charSpot(handle)
    return answer(kind, inCar, inBox2(px, py, x, y, dx, dy))
end

local function charPoint3d(handle, kind, x, y, z, dx, dy, dz)
    local px, py, pz, inCar = charSpot(handle)
    return answer(kind, inCar, inBox3(px, py, pz, x, y, z, dx, dy, dz))
end

-- Around another character: the box is where that character is, and the on foot
-- or in a car answer is still about the subject, not about the target.
local function playerChar2d(index, target, kind, dx, dy)
    local px, py, _, inCar = playerSpot(index)
    local tx, ty = charSpot(target)
    return answer(kind, inCar, inBox2(px, py, tx, ty, dx, dy))
end

local function playerChar3d(index, target, kind, dx, dy, dz)
    local px, py, pz, inCar = playerSpot(index)
    local tx, ty, tz = charSpot(target)
    return answer(kind, inCar, inBox3(px, py, pz, tx, ty, tz, dx, dy, dz))
end

local function charChar2d(handle, target, kind, dx, dy)
    local px, py, _, inCar = charSpot(handle)
    local tx, ty = charSpot(target)
    return answer(kind, inCar, inBox2(px, py, tx, ty, dx, dy))
end

local function charChar3d(handle, target, kind, dx, dy, dz)
    local px, py, pz, inCar = charSpot(handle)
    local tx, ty, tz = charSpot(target)
    return answer(kind, inCar, inBox3(px, py, pz, tx, ty, tz, dx, dy, dz))
end

-- The debug flag is the one thing here that is not the question itself: a
-- nonzero value asks the engine to outline the box for the script debugger
-- (CTheScripts::HighlightImportantArea), and that drawing has no Lua call. That
-- one case is the module method, which is the body the generated wrapper
-- called; everything else is the lines above.

-- 227 LOCATE_PLAYER_ANY_MEANS_2D
function cmd.LOCATE_PLAYER_ANY_MEANS_2D(index, x, y, dx, dy, debug)
    if debug ~= 0 then return player.locateAnyMeans2d(index, x, y, dx, dy, debug) end
    return playerPoint2d(index, "any", x, y, dx, dy)
end

-- 228 LOCATE_PLAYER_ON_FOOT_2D
function cmd.LOCATE_PLAYER_ON_FOOT_2D(index, x, y, dx, dy, debug)
    if debug ~= 0 then return player.locateOnFoot2d(index, x, y, dx, dy, debug) end
    return playerPoint2d(index, "foot", x, y, dx, dy)
end

-- 229 LOCATE_PLAYER_IN_CAR_2D
function cmd.LOCATE_PLAYER_IN_CAR_2D(index, x, y, dx, dy, debug)
    if debug ~= 0 then return player.locateInCar2d(index, x, y, dx, dy, debug) end
    return playerPoint2d(index, "car", x, y, dx, dy)
end

-- 233 LOCATE_PLAYER_ANY_MEANS_CHAR_2D
function cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_2D(index, target, dx, dy, debug)
    if debug ~= 0 then return player.locateAnyMeansChar2d(index, target, dx, dy, debug) end
    return playerChar2d(index, target, "any", dx, dy)
end

-- 234 LOCATE_PLAYER_ON_FOOT_CHAR_2D
function cmd.LOCATE_PLAYER_ON_FOOT_CHAR_2D(index, target, dx, dy, debug)
    if debug ~= 0 then return player.locateOnFootChar2d(index, target, dx, dy, debug) end
    return playerChar2d(index, target, "foot", dx, dy)
end

-- 235 LOCATE_PLAYER_IN_CAR_CHAR_2D
function cmd.LOCATE_PLAYER_IN_CAR_CHAR_2D(index, target, dx, dy, debug)
    if debug ~= 0 then return player.locateInCarChar2d(index, target, dx, dy, debug) end
    return playerChar2d(index, target, "car", dx, dy)
end

-- 236 LOCATE_CHAR_ANY_MEANS_2D
function cmd.LOCATE_CHAR_ANY_MEANS_2D(handle, x, y, dx, dy, debug)
    if debug ~= 0 then return peds.locateAnyMeans2d(handle, x, y, dx, dy, debug) end
    return charPoint2d(handle, "any", x, y, dx, dy)
end

-- 237 LOCATE_CHAR_ON_FOOT_2D
function cmd.LOCATE_CHAR_ON_FOOT_2D(handle, x, y, dx, dy, debug)
    if debug ~= 0 then return peds.locateOnFoot2d(handle, x, y, dx, dy, debug) end
    return charPoint2d(handle, "foot", x, y, dx, dy)
end

-- 238 LOCATE_CHAR_IN_CAR_2D
function cmd.LOCATE_CHAR_IN_CAR_2D(handle, x, y, dx, dy, debug)
    if debug ~= 0 then return peds.locateInCar2d(handle, x, y, dx, dy, debug) end
    return charPoint2d(handle, "car", x, y, dx, dy)
end

-- 242 LOCATE_CHAR_ANY_MEANS_CHAR_2D
function cmd.LOCATE_CHAR_ANY_MEANS_CHAR_2D(handle, target, dx, dy, debug)
    if debug ~= 0 then return peds.locateCharAnyMeansChar2d(handle, target, dx, dy, debug) end
    return charChar2d(handle, target, "any", dx, dy)
end

-- 243 LOCATE_CHAR_ON_FOOT_CHAR_2D
function cmd.LOCATE_CHAR_ON_FOOT_CHAR_2D(handle, target, dx, dy, debug)
    if debug ~= 0 then return peds.locateCharOnFootChar2d(handle, target, dx, dy, debug) end
    return charChar2d(handle, target, "foot", dx, dy)
end

-- 244 LOCATE_CHAR_IN_CAR_CHAR_2D
function cmd.LOCATE_CHAR_IN_CAR_CHAR_2D(handle, target, dx, dy, debug)
    if debug ~= 0 then return peds.locateCharInCarChar2d(handle, target, dx, dy, debug) end
    return charChar2d(handle, target, "car", dx, dy)
end

-- 245 LOCATE_PLAYER_ANY_MEANS_3D
function cmd.LOCATE_PLAYER_ANY_MEANS_3D(index, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateAnyMeans3d(index, x, y, z, dx, dy, dz, debug) end
    return playerPoint3d(index, "any", x, y, z, dx, dy, dz)
end

-- 246 LOCATE_PLAYER_ON_FOOT_3D
function cmd.LOCATE_PLAYER_ON_FOOT_3D(index, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateOnFoot3d(index, x, y, z, dx, dy, dz, debug) end
    return playerPoint3d(index, "foot", x, y, z, dx, dy, dz)
end

-- 247 LOCATE_PLAYER_IN_CAR_3D
function cmd.LOCATE_PLAYER_IN_CAR_3D(index, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateInCar3d(index, x, y, z, dx, dy, dz, debug) end
    return playerPoint3d(index, "car", x, y, z, dx, dy, dz)
end

-- 251 LOCATE_PLAYER_ANY_MEANS_CHAR_3D
function cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_3D(index, target, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateAnyMeansChar3d(index, target, dx, dy, dz, debug) end
    return playerChar3d(index, target, "any", dx, dy, dz)
end

-- 252 LOCATE_PLAYER_ON_FOOT_CHAR_3D
function cmd.LOCATE_PLAYER_ON_FOOT_CHAR_3D(index, target, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateOnFootChar3d(index, target, dx, dy, dz, debug) end
    return playerChar3d(index, target, "foot", dx, dy, dz)
end

-- 253 LOCATE_PLAYER_IN_CAR_CHAR_3D
function cmd.LOCATE_PLAYER_IN_CAR_CHAR_3D(index, target, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateInCarChar3d(index, target, dx, dy, dz, debug) end
    return playerChar3d(index, target, "car", dx, dy, dz)
end

-- 254 LOCATE_CHAR_ANY_MEANS_3D
function cmd.LOCATE_CHAR_ANY_MEANS_3D(handle, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateAnyMeans3d(handle, x, y, z, dx, dy, dz, debug) end
    return charPoint3d(handle, "any", x, y, z, dx, dy, dz)
end

-- 255 LOCATE_CHAR_ON_FOOT_3D
function cmd.LOCATE_CHAR_ON_FOOT_3D(handle, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateOnFoot3d(handle, x, y, z, dx, dy, dz, debug) end
    return charPoint3d(handle, "foot", x, y, z, dx, dy, dz)
end

-- 256 LOCATE_CHAR_IN_CAR_3D
function cmd.LOCATE_CHAR_IN_CAR_3D(handle, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateInCar3d(handle, x, y, z, dx, dy, dz, debug) end
    return charPoint3d(handle, "car", x, y, z, dx, dy, dz)
end

-- 260 LOCATE_CHAR_ANY_MEANS_CHAR_3D
function cmd.LOCATE_CHAR_ANY_MEANS_CHAR_3D(handle, target, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateCharAnyMeansChar3d(handle, target, dx, dy, dz, debug) end
    return charChar3d(handle, target, "any", dx, dy, dz)
end

-- 261 LOCATE_CHAR_ON_FOOT_CHAR_3D
function cmd.LOCATE_CHAR_ON_FOOT_CHAR_3D(handle, target, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateCharOnFootChar3d(handle, target, dx, dy, dz, debug) end
    return charChar3d(handle, target, "foot", dx, dy, dz)
end

-- 262 LOCATE_CHAR_IN_CAR_CHAR_3D
function cmd.LOCATE_CHAR_IN_CAR_CHAR_3D(handle, target, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateCharInCarChar3d(handle, target, dx, dy, dz, debug) end
    return charChar3d(handle, target, "car", dx, dy, dz)
end

-- which of these are not the generated wrappers any more, for `cmd.ported`
for _, name in ipairs({
    "IS_CHAR_IN_CAR",
    "IS_PLAYER_IN_CAR",
    "IS_CHAR_IN_MODEL",
    "IS_PLAYER_IN_MODEL",
    "IS_CHAR_IN_ANY_CAR",
    "IS_PLAYER_IN_ANY_CAR",
    "LOCATE_PLAYER_ANY_MEANS_2D",
    "LOCATE_PLAYER_ON_FOOT_2D",
    "LOCATE_PLAYER_IN_CAR_2D",
    "LOCATE_PLAYER_ANY_MEANS_CHAR_2D",
    "LOCATE_PLAYER_ON_FOOT_CHAR_2D",
    "LOCATE_PLAYER_IN_CAR_CHAR_2D",
    "LOCATE_CHAR_ANY_MEANS_2D",
    "LOCATE_CHAR_ON_FOOT_2D",
    "LOCATE_CHAR_IN_CAR_2D",
    "LOCATE_CHAR_ANY_MEANS_CHAR_2D",
    "LOCATE_CHAR_ON_FOOT_CHAR_2D",
    "LOCATE_CHAR_IN_CAR_CHAR_2D",
    "LOCATE_PLAYER_ANY_MEANS_3D",
    "LOCATE_PLAYER_ON_FOOT_3D",
    "LOCATE_PLAYER_IN_CAR_3D",
    "LOCATE_PLAYER_ANY_MEANS_CHAR_3D",
    "LOCATE_PLAYER_ON_FOOT_CHAR_3D",
    "LOCATE_PLAYER_IN_CAR_CHAR_3D",
    "LOCATE_CHAR_ANY_MEANS_3D",
    "LOCATE_CHAR_ON_FOOT_3D",
    "LOCATE_CHAR_IN_CAR_3D",
    "LOCATE_CHAR_ANY_MEANS_CHAR_3D",
    "LOCATE_CHAR_ON_FOOT_CHAR_3D",
    "LOCATE_CHAR_IN_CAR_CHAR_3D",
}) do
    cmd.ported[name] = true
end

return true
