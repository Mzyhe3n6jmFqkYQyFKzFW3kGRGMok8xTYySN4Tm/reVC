---@meta
-- Generated from opcodes.txt by Utils/gen_cmd_types.py; do not edit.
--
-- One function per script command. A condition answers a boolean, the
-- rest answer whatever the command produces.

---@class CmdImpl
CmdImpl = {}

---@class Cmd : CmdImpl
Cmd = {}

-- NOP
function Cmd.NOP() end

-- WAIT
---@param arg integer
function Cmd.WAIT(arg) end

-- GOTO
function Cmd.GOTO() end

-- SHAKE_CAM
---@param arg integer
function Cmd.SHAKE_CAM(arg) end

-- SET_VAR_INT
---@param arg integer
---@param a2 integer
function Cmd.SET_VAR_INT(arg, a2) end

-- SET_VAR_FLOAT
---@param arg number
---@param a2 number
function Cmd.SET_VAR_FLOAT(arg, a2) end

-- SET_LVAR_INT
---@param arg integer
---@param a2 integer
function Cmd.SET_LVAR_INT(arg, a2) end

-- SET_LVAR_FLOAT
---@param arg number
---@param a2 number
function Cmd.SET_LVAR_FLOAT(arg, a2) end

-- ADD_VAL_TO_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.ADD_VAL_TO_INT_VAR(arg, a2) end

-- ADD_VAL_TO_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.ADD_VAL_TO_FLOAT_VAR(arg, a2) end

-- ADD_VAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.ADD_VAL_TO_INT_LVAR(arg, a2) end

-- ADD_VAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.ADD_VAL_TO_FLOAT_LVAR(arg, a2) end

-- SUB_VAL_FROM_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.SUB_VAL_FROM_INT_VAR(arg, a2) end

-- SUB_VAL_FROM_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.SUB_VAL_FROM_FLOAT_VAR(arg, a2) end

-- SUB_VAL_FROM_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.SUB_VAL_FROM_INT_LVAR(arg, a2) end

-- SUB_VAL_FROM_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.SUB_VAL_FROM_FLOAT_LVAR(arg, a2) end

-- MULT_INT_VAR_BY_VAL
---@param arg integer
---@param a2 integer
function Cmd.MULT_INT_VAR_BY_VAL(arg, a2) end

-- MULT_FLOAT_VAR_BY_VAL
---@param arg number
---@param a2 number
function Cmd.MULT_FLOAT_VAR_BY_VAL(arg, a2) end

-- MULT_INT_LVAR_BY_VAL
---@param arg integer
---@param a2 integer
function Cmd.MULT_INT_LVAR_BY_VAL(arg, a2) end

-- MULT_FLOAT_LVAR_BY_VAL
---@param arg number
---@param a2 number
function Cmd.MULT_FLOAT_LVAR_BY_VAL(arg, a2) end

-- DIV_INT_VAR_BY_VAL
---@param arg integer
---@param a2 integer
function Cmd.DIV_INT_VAR_BY_VAL(arg, a2) end

-- DIV_FLOAT_VAR_BY_VAL
---@param arg number
---@param a2 number
function Cmd.DIV_FLOAT_VAR_BY_VAL(arg, a2) end

-- DIV_INT_LVAR_BY_VAL
---@param arg integer
---@param a2 integer
function Cmd.DIV_INT_LVAR_BY_VAL(arg, a2) end

-- DIV_FLOAT_LVAR_BY_VAL
---@param arg number
---@param a2 number
function Cmd.DIV_FLOAT_LVAR_BY_VAL(arg, a2) end

-- IS_INT_VAR_GREATER_THAN_NUMBER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_GREATER_THAN_NUMBER(arg, a2) end

-- IS_INT_LVAR_GREATER_THAN_NUMBER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_GREATER_THAN_NUMBER(arg, a2) end

-- IS_NUMBER_GREATER_THAN_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_NUMBER_GREATER_THAN_INT_VAR(arg, a2) end

-- IS_NUMBER_GREATER_THAN_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_NUMBER_GREATER_THAN_INT_LVAR(arg, a2) end

-- IS_INT_VAR_GREATER_THAN_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_GREATER_THAN_INT_VAR(arg, a2) end

-- IS_INT_LVAR_GREATER_THAN_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_GREATER_THAN_INT_LVAR(arg, a2) end

-- IS_INT_VAR_GREATER_THAN_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_GREATER_THAN_INT_LVAR(arg, a2) end

-- IS_INT_LVAR_GREATER_THAN_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_GREATER_THAN_INT_VAR(arg, a2) end

-- IS_FLOAT_VAR_GREATER_THAN_NUMBER
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_GREATER_THAN_NUMBER(arg, a2) end

-- IS_FLOAT_LVAR_GREATER_THAN_NUMBER
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_GREATER_THAN_NUMBER(arg, a2) end

-- IS_NUMBER_GREATER_THAN_FLOAT_VAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_NUMBER_GREATER_THAN_FLOAT_VAR(arg, a2) end

-- IS_NUMBER_GREATER_THAN_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_NUMBER_GREATER_THAN_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_VAR_GREATER_THAN_FLOAT_VAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_GREATER_THAN_FLOAT_VAR(arg, a2) end

-- IS_FLOAT_LVAR_GREATER_THAN_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_GREATER_THAN_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_VAR_GREATER_THAN_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_GREATER_THAN_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_LVAR_GREATER_THAN_FLOAT_VAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_GREATER_THAN_FLOAT_VAR(arg, a2) end

-- IS_INT_VAR_GREATER_OR_EQUAL_TO_NUMBER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_GREATER_OR_EQUAL_TO_NUMBER(arg, a2) end

-- IS_INT_LVAR_GREATER_OR_EQUAL_TO_NUMBER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_GREATER_OR_EQUAL_TO_NUMBER(arg, a2) end

-- IS_NUMBER_GREATER_OR_EQUAL_TO_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_NUMBER_GREATER_OR_EQUAL_TO_INT_VAR(arg, a2) end

-- IS_NUMBER_GREATER_OR_EQUAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_NUMBER_GREATER_OR_EQUAL_TO_INT_LVAR(arg, a2) end

-- IS_INT_VAR_GREATER_OR_EQUAL_TO_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_GREATER_OR_EQUAL_TO_INT_VAR(arg, a2) end

-- IS_INT_LVAR_GREATER_OR_EQUAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_GREATER_OR_EQUAL_TO_INT_LVAR(arg, a2) end

-- IS_INT_VAR_GREATER_OR_EQUAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_GREATER_OR_EQUAL_TO_INT_LVAR(arg, a2) end

-- IS_INT_LVAR_GREATER_OR_EQUAL_TO_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_GREATER_OR_EQUAL_TO_INT_VAR(arg, a2) end

-- IS_FLOAT_VAR_GREATER_OR_EQUAL_TO_NUMBER
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_GREATER_OR_EQUAL_TO_NUMBER(arg, a2) end

-- IS_FLOAT_LVAR_GREATER_OR_EQUAL_TO_NUMBER
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_GREATER_OR_EQUAL_TO_NUMBER(arg, a2) end

-- IS_NUMBER_GREATER_OR_EQUAL_TO_FLOAT_VAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_NUMBER_GREATER_OR_EQUAL_TO_FLOAT_VAR(arg, a2) end

-- IS_NUMBER_GREATER_OR_EQUAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_NUMBER_GREATER_OR_EQUAL_TO_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_VAR_GREATER_OR_EQUAL_TO_FLOAT_VAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_GREATER_OR_EQUAL_TO_FLOAT_VAR(arg, a2) end

-- IS_FLOAT_LVAR_GREATER_OR_EQUAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_GREATER_OR_EQUAL_TO_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_VAR_GREATER_OR_EQUAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_GREATER_OR_EQUAL_TO_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_LVAR_GREATER_OR_EQUAL_TO_FLOAT_VAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_GREATER_OR_EQUAL_TO_FLOAT_VAR(arg, a2) end

-- IS_INT_VAR_EQUAL_TO_NUMBER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_EQUAL_TO_NUMBER(arg, a2) end

-- IS_INT_LVAR_EQUAL_TO_NUMBER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_EQUAL_TO_NUMBER(arg, a2) end

-- IS_INT_VAR_EQUAL_TO_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_EQUAL_TO_INT_VAR(arg, a2) end

-- IS_INT_LVAR_EQUAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_EQUAL_TO_INT_LVAR(arg, a2) end

-- IS_INT_VAR_EQUAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_EQUAL_TO_INT_LVAR(arg, a2) end

-- IS_INT_VAR_NOT_EQUAL_TO_NUMBER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_NOT_EQUAL_TO_NUMBER(arg, a2) end

-- IS_INT_LVAR_NOT_EQUAL_TO_NUMBER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_NOT_EQUAL_TO_NUMBER(arg, a2) end

-- IS_INT_VAR_NOT_EQUAL_TO_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_NOT_EQUAL_TO_INT_VAR(arg, a2) end

-- IS_INT_LVAR_NOT_EQUAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_NOT_EQUAL_TO_INT_LVAR(arg, a2) end

-- IS_INT_VAR_NOT_EQUAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_NOT_EQUAL_TO_INT_LVAR(arg, a2) end

-- IS_FLOAT_VAR_EQUAL_TO_NUMBER
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_EQUAL_TO_NUMBER(arg, a2) end

-- IS_FLOAT_LVAR_EQUAL_TO_NUMBER
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_EQUAL_TO_NUMBER(arg, a2) end

-- IS_FLOAT_VAR_EQUAL_TO_FLOAT_VAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_EQUAL_TO_FLOAT_VAR(arg, a2) end

-- IS_FLOAT_LVAR_EQUAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_EQUAL_TO_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_VAR_EQUAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_EQUAL_TO_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_VAR_NOT_EQUAL_TO_NUMBER
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_NOT_EQUAL_TO_NUMBER(arg, a2) end

-- IS_FLOAT_LVAR_NOT_EQUAL_TO_NUMBER
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_NOT_EQUAL_TO_NUMBER(arg, a2) end

-- IS_FLOAT_VAR_NOT_EQUAL_TO_FLOAT_VAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_NOT_EQUAL_TO_FLOAT_VAR(arg, a2) end

-- IS_FLOAT_LVAR_NOT_EQUAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_LVAR_NOT_EQUAL_TO_FLOAT_LVAR(arg, a2) end

-- IS_FLOAT_VAR_NOT_EQUAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
---@return boolean
function Cmd.IS_FLOAT_VAR_NOT_EQUAL_TO_FLOAT_LVAR(arg, a2) end

-- GOTO_IF_TRUE
function Cmd.GOTO_IF_TRUE() end

-- GOTO_IF_FALSE
function Cmd.GOTO_IF_FALSE() end

-- TERMINATE_THIS_SCRIPT
function Cmd.TERMINATE_THIS_SCRIPT() end

-- START_NEW_SCRIPT
function Cmd.START_NEW_SCRIPT() end

-- GOSUB
function Cmd.GOSUB() end

-- RETURN
function Cmd.RETURN() end

-- LINE
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.LINE(arg, a2, a3, a4, a5, a6) end

-- CREATE_PLAYER
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@return integer
function Cmd.CREATE_PLAYER(arg, a2, a3, a4) end

-- GET_PLAYER_COORDINATES
---@param arg integer
---@return number
---@return number
---@return number
function Cmd.GET_PLAYER_COORDINATES(arg) end

-- SET_PLAYER_COORDINATES
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_PLAYER_COORDINATES(arg, a2, a3, a4) end

-- IS_PLAYER_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 boolean
---@return boolean
function Cmd.IS_PLAYER_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_PLAYER_IN_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 boolean
---@return boolean
function Cmd.IS_PLAYER_IN_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- ADD_INT_VAR_TO_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.ADD_INT_VAR_TO_INT_VAR(arg, a2) end

-- ADD_FLOAT_VAR_TO_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.ADD_FLOAT_VAR_TO_FLOAT_VAR(arg, a2) end

-- ADD_INT_LVAR_TO_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.ADD_INT_LVAR_TO_INT_LVAR(arg, a2) end

-- ADD_FLOAT_LVAR_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.ADD_FLOAT_LVAR_TO_FLOAT_LVAR(arg, a2) end

-- ADD_INT_VAR_TO_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.ADD_INT_VAR_TO_INT_LVAR(arg, a2) end

-- ADD_FLOAT_VAR_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.ADD_FLOAT_VAR_TO_FLOAT_LVAR(arg, a2) end

-- ADD_INT_LVAR_TO_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.ADD_INT_LVAR_TO_INT_VAR(arg, a2) end

-- ADD_FLOAT_LVAR_TO_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.ADD_FLOAT_LVAR_TO_FLOAT_VAR(arg, a2) end

-- SUB_INT_VAR_FROM_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.SUB_INT_VAR_FROM_INT_VAR(arg, a2) end

-- SUB_FLOAT_VAR_FROM_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.SUB_FLOAT_VAR_FROM_FLOAT_VAR(arg, a2) end

-- SUB_INT_LVAR_FROM_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.SUB_INT_LVAR_FROM_INT_LVAR(arg, a2) end

-- SUB_FLOAT_LVAR_FROM_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.SUB_FLOAT_LVAR_FROM_FLOAT_LVAR(arg, a2) end

-- SUB_INT_VAR_FROM_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.SUB_INT_VAR_FROM_INT_LVAR(arg, a2) end

-- SUB_FLOAT_VAR_FROM_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.SUB_FLOAT_VAR_FROM_FLOAT_LVAR(arg, a2) end

-- SUB_INT_LVAR_FROM_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.SUB_INT_LVAR_FROM_INT_VAR(arg, a2) end

-- SUB_FLOAT_LVAR_FROM_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.SUB_FLOAT_LVAR_FROM_FLOAT_VAR(arg, a2) end

-- MULT_INT_VAR_BY_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.MULT_INT_VAR_BY_INT_VAR(arg, a2) end

-- MULT_FLOAT_VAR_BY_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.MULT_FLOAT_VAR_BY_FLOAT_VAR(arg, a2) end

-- MULT_INT_LVAR_BY_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.MULT_INT_LVAR_BY_INT_LVAR(arg, a2) end

-- MULT_FLOAT_LVAR_BY_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.MULT_FLOAT_LVAR_BY_FLOAT_LVAR(arg, a2) end

-- MULT_INT_VAR_BY_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.MULT_INT_VAR_BY_INT_LVAR(arg, a2) end

-- MULT_FLOAT_VAR_BY_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.MULT_FLOAT_VAR_BY_FLOAT_LVAR(arg, a2) end

-- MULT_INT_LVAR_BY_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.MULT_INT_LVAR_BY_INT_VAR(arg, a2) end

-- MULT_FLOAT_LVAR_BY_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.MULT_FLOAT_LVAR_BY_FLOAT_VAR(arg, a2) end

-- DIV_INT_VAR_BY_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.DIV_INT_VAR_BY_INT_VAR(arg, a2) end

-- DIV_FLOAT_VAR_BY_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.DIV_FLOAT_VAR_BY_FLOAT_VAR(arg, a2) end

-- DIV_INT_LVAR_BY_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.DIV_INT_LVAR_BY_INT_LVAR(arg, a2) end

-- DIV_FLOAT_LVAR_BY_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.DIV_FLOAT_LVAR_BY_FLOAT_LVAR(arg, a2) end

-- DIV_INT_VAR_BY_INT_LVAR
---@param arg integer
---@param a2 integer
function Cmd.DIV_INT_VAR_BY_INT_LVAR(arg, a2) end

-- DIV_FLOAT_VAR_BY_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.DIV_FLOAT_VAR_BY_FLOAT_LVAR(arg, a2) end

-- DIV_INT_LVAR_BY_INT_VAR
---@param arg integer
---@param a2 integer
function Cmd.DIV_INT_LVAR_BY_INT_VAR(arg, a2) end

-- DIV_FLOAT_LVAR_BY_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.DIV_FLOAT_LVAR_BY_FLOAT_VAR(arg, a2) end

-- ADD_TIMED_VAL_TO_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.ADD_TIMED_VAL_TO_FLOAT_VAR(arg, a2) end

-- ADD_TIMED_VAL_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.ADD_TIMED_VAL_TO_FLOAT_LVAR(arg, a2) end

-- ADD_TIMED_FLOAT_VAR_TO_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.ADD_TIMED_FLOAT_VAR_TO_FLOAT_VAR(arg, a2) end

-- ADD_TIMED_FLOAT_LVAR_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.ADD_TIMED_FLOAT_LVAR_TO_FLOAT_LVAR(arg, a2) end

-- ADD_TIMED_FLOAT_LVAR_TO_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.ADD_TIMED_FLOAT_LVAR_TO_FLOAT_VAR(arg, a2) end

-- ADD_TIMED_FLOAT_VAR_TO_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.ADD_TIMED_FLOAT_VAR_TO_FLOAT_LVAR(arg, a2) end

-- SUB_TIMED_VAL_FROM_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.SUB_TIMED_VAL_FROM_FLOAT_VAR(arg, a2) end

-- SUB_TIMED_VAL_FROM_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.SUB_TIMED_VAL_FROM_FLOAT_LVAR(arg, a2) end

-- SUB_TIMED_FLOAT_VAR_FROM_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.SUB_TIMED_FLOAT_VAR_FROM_FLOAT_VAR(arg, a2) end

-- SUB_TIMED_FLOAT_LVAR_FROM_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.SUB_TIMED_FLOAT_LVAR_FROM_FLOAT_LVAR(arg, a2) end

-- SUB_TIMED_FLOAT_LVAR_FROM_FLOAT_VAR
---@param arg number
---@param a2 number
function Cmd.SUB_TIMED_FLOAT_LVAR_FROM_FLOAT_VAR(arg, a2) end

-- SUB_TIMED_FLOAT_VAR_FROM_FLOAT_LVAR
---@param arg number
---@param a2 number
function Cmd.SUB_TIMED_FLOAT_VAR_FROM_FLOAT_LVAR(arg, a2) end

-- SET_VAR_INT_TO_VAR_INT
---@param arg integer
---@param a2 integer
function Cmd.SET_VAR_INT_TO_VAR_INT(arg, a2) end

-- SET_LVAR_INT_TO_LVAR_INT
---@param arg integer
---@param a2 integer
function Cmd.SET_LVAR_INT_TO_LVAR_INT(arg, a2) end

-- SET_VAR_FLOAT_TO_VAR_FLOAT
---@param arg number
---@param a2 number
function Cmd.SET_VAR_FLOAT_TO_VAR_FLOAT(arg, a2) end

-- SET_LVAR_FLOAT_TO_LVAR_FLOAT
---@param arg number
---@param a2 number
function Cmd.SET_LVAR_FLOAT_TO_LVAR_FLOAT(arg, a2) end

-- SET_VAR_FLOAT_TO_LVAR_FLOAT
---@param arg number
---@param a2 number
function Cmd.SET_VAR_FLOAT_TO_LVAR_FLOAT(arg, a2) end

-- SET_LVAR_FLOAT_TO_VAR_FLOAT
---@param arg number
---@param a2 number
function Cmd.SET_LVAR_FLOAT_TO_VAR_FLOAT(arg, a2) end

-- SET_VAR_INT_TO_LVAR_INT
---@param arg integer
---@param a2 integer
function Cmd.SET_VAR_INT_TO_LVAR_INT(arg, a2) end

-- SET_LVAR_INT_TO_VAR_INT
---@param arg integer
---@param a2 integer
function Cmd.SET_LVAR_INT_TO_VAR_INT(arg, a2) end

-- CSET_VAR_INT_TO_VAR_FLOAT
---@param arg integer
---@param a2 number
function Cmd.CSET_VAR_INT_TO_VAR_FLOAT(arg, a2) end

-- CSET_VAR_FLOAT_TO_VAR_INT
---@param arg number
---@param a2 integer
function Cmd.CSET_VAR_FLOAT_TO_VAR_INT(arg, a2) end

-- CSET_LVAR_INT_TO_VAR_FLOAT
---@param arg integer
---@param a2 number
function Cmd.CSET_LVAR_INT_TO_VAR_FLOAT(arg, a2) end

-- CSET_LVAR_FLOAT_TO_VAR_INT
---@param arg number
---@param a2 integer
function Cmd.CSET_LVAR_FLOAT_TO_VAR_INT(arg, a2) end

-- CSET_VAR_INT_TO_LVAR_FLOAT
---@param arg integer
---@param a2 number
function Cmd.CSET_VAR_INT_TO_LVAR_FLOAT(arg, a2) end

-- CSET_VAR_FLOAT_TO_LVAR_INT
---@param arg number
---@param a2 integer
function Cmd.CSET_VAR_FLOAT_TO_LVAR_INT(arg, a2) end

-- CSET_LVAR_INT_TO_LVAR_FLOAT
---@param arg integer
---@param a2 number
function Cmd.CSET_LVAR_INT_TO_LVAR_FLOAT(arg, a2) end

-- CSET_LVAR_FLOAT_TO_LVAR_INT
---@param arg number
---@param a2 integer
function Cmd.CSET_LVAR_FLOAT_TO_LVAR_INT(arg, a2) end

-- ABS_VAR_INT
---@param arg integer
function Cmd.ABS_VAR_INT(arg) end

-- ABS_LVAR_INT
---@param arg integer
function Cmd.ABS_LVAR_INT(arg) end

-- ABS_VAR_FLOAT
---@param arg number
function Cmd.ABS_VAR_FLOAT(arg) end

-- ABS_LVAR_FLOAT
---@param arg number
function Cmd.ABS_LVAR_FLOAT(arg) end

-- GENERATE_RANDOM_FLOAT
---@return number
function Cmd.GENERATE_RANDOM_FLOAT() end

-- GENERATE_RANDOM_INT
---@return integer
function Cmd.GENERATE_RANDOM_INT() end

-- CREATE_CHAR
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@return integer
function Cmd.CREATE_CHAR(arg, a2, a3, a4, a5) end

-- DELETE_CHAR
---@param arg integer
function Cmd.DELETE_CHAR(arg) end

-- CHAR_WANDER_DIR
---@param arg integer
---@param a2 integer
function Cmd.CHAR_WANDER_DIR(arg, a2) end

-- CHAR_WANDER_RANGE
function Cmd.CHAR_WANDER_RANGE() end

-- CHAR_FOLLOW_PATH
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
function Cmd.CHAR_FOLLOW_PATH(arg, a2, a3, a4, a5, a6) end

-- CHAR_SET_IDLE
---@param arg integer
function Cmd.CHAR_SET_IDLE(arg) end

-- GET_CHAR_COORDINATES
---@param arg integer
---@return number
---@return number
---@return number
function Cmd.GET_CHAR_COORDINATES(arg) end

-- SET_CHAR_COORDINATES
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_CHAR_COORDINATES(arg, a2, a3, a4) end

-- IS_CHAR_STILL_ALIVE
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_STILL_ALIVE(arg) end

-- IS_CHAR_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 boolean
---@return boolean
function Cmd.IS_CHAR_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CHAR_IN_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 boolean
---@return boolean
function Cmd.IS_CHAR_IN_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- CREATE_CAR
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@return integer
function Cmd.CREATE_CAR(arg, a2, a3, a4) end

-- DELETE_CAR
---@param arg integer
function Cmd.DELETE_CAR(arg) end

-- CAR_GOTO_COORDINATES
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.CAR_GOTO_COORDINATES(arg, a2, a3, a4) end

-- CAR_WANDER_RANDOMLY
---@param arg integer
function Cmd.CAR_WANDER_RANDOMLY(arg) end

-- CAR_SET_IDLE
---@param arg integer
function Cmd.CAR_SET_IDLE(arg) end

-- GET_CAR_COORDINATES
---@param arg integer
---@return number
---@return number
---@return number
function Cmd.GET_CAR_COORDINATES(arg) end

-- SET_CAR_COORDINATES
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_CAR_COORDINATES(arg, a2, a3, a4) end

-- IS_CAR_STILL_ALIVE
---@param arg integer
---@return boolean
function Cmd.IS_CAR_STILL_ALIVE(arg) end

-- SET_CAR_CRUISE_SPEED
---@param arg integer
---@param a2 number
function Cmd.SET_CAR_CRUISE_SPEED(arg, a2) end

-- SET_CAR_DRIVING_STYLE
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_DRIVING_STYLE(arg, a2) end

-- SET_CAR_MISSION
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_MISSION(arg, a2) end

-- IS_CAR_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 boolean
---@return boolean
function Cmd.IS_CAR_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CAR_IN_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 boolean
---@return boolean
function Cmd.IS_CAR_IN_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- SPECIAL_0
function Cmd.SPECIAL_0() end

-- SPECIAL_1
function Cmd.SPECIAL_1() end

-- SPECIAL_2
function Cmd.SPECIAL_2() end

-- SPECIAL_3
function Cmd.SPECIAL_3() end

-- SPECIAL_4
function Cmd.SPECIAL_4() end

-- SPECIAL_5
function Cmd.SPECIAL_5() end

-- SPECIAL_6
function Cmd.SPECIAL_6() end

-- SPECIAL_7
function Cmd.SPECIAL_7() end

-- PRINT_BIG
---@param arg string
---@param a2 integer
---@param a3 integer
function Cmd.PRINT_BIG(arg, a2, a3) end

-- PRINT
---@param arg string
---@param a2 integer
---@param a3 integer
function Cmd.PRINT(arg, a2, a3) end

-- PRINT_NOW
---@param arg string
---@param a2 integer
---@param a3 integer
function Cmd.PRINT_NOW(arg, a2, a3) end

-- PRINT_SOON
---@param arg string
---@param a2 integer
---@param a3 integer
function Cmd.PRINT_SOON(arg, a2, a3) end

-- CLEAR_PRINTS
function Cmd.CLEAR_PRINTS() end

-- GET_TIME_OF_DAY
---@return integer
---@return integer
function Cmd.GET_TIME_OF_DAY() end

-- SET_TIME_OF_DAY
---@param arg integer
---@param a2 integer
function Cmd.SET_TIME_OF_DAY(arg, a2) end

-- GET_MINUTES_TO_TIME_OF_DAY
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.GET_MINUTES_TO_TIME_OF_DAY(arg, a2) end

-- IS_POINT_ON_SCREEN
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@return boolean
function Cmd.IS_POINT_ON_SCREEN(arg, a2, a3, a4) end

-- DEBUG_ON
function Cmd.DEBUG_ON() end

-- DEBUG_OFF
function Cmd.DEBUG_OFF() end

-- RETURN_TRUE
function Cmd.RETURN_TRUE() end

-- RETURN_FALSE
function Cmd.RETURN_FALSE() end

-- VAR_INT
function Cmd.VAR_INT() end

-- VAR_FLOAT
function Cmd.VAR_FLOAT() end

-- LVAR_INT
function Cmd.LVAR_INT() end

-- LVAR_FLOAT
function Cmd.LVAR_FLOAT() end

-- LBRACKET
function Cmd.LBRACKET() end

-- RBRACKET
function Cmd.RBRACKET() end

-- REPEAT
function Cmd.REPEAT() end

-- ENDREPEAT
function Cmd.ENDREPEAT() end

-- IF
function Cmd.IF() end

-- IFNOT
function Cmd.IFNOT() end

-- ELSE
function Cmd.ELSE() end

-- ENDIF
function Cmd.ENDIF() end

-- WHILE
function Cmd.WHILE() end

-- WHILENOT
function Cmd.WHILENOT() end

-- ENDWHILE
function Cmd.ENDWHILE() end

-- ANDOR
function Cmd.ANDOR() end

-- LAUNCH_MISSION
function Cmd.LAUNCH_MISSION() end

-- MISSION_HAS_FINISHED
function Cmd.MISSION_HAS_FINISHED() end

-- STORE_CAR_CHAR_IS_IN
---@param arg integer
---@return integer
function Cmd.STORE_CAR_CHAR_IS_IN(arg) end

-- STORE_CAR_PLAYER_IS_IN
---@param arg integer
---@return integer
function Cmd.STORE_CAR_PLAYER_IS_IN(arg) end

-- IS_CHAR_IN_CAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_IN_CAR(arg, a2) end

-- IS_PLAYER_IN_CAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_IN_CAR(arg, a2) end

-- IS_CHAR_IN_MODEL
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_IN_MODEL(arg, a2) end

-- IS_PLAYER_IN_MODEL
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_IN_MODEL(arg, a2) end

-- IS_CHAR_IN_ANY_CAR
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_IN_ANY_CAR(arg) end

-- IS_PLAYER_IN_ANY_CAR
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANY_CAR(arg) end

-- IS_BUTTON_PRESSED
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_BUTTON_PRESSED(arg, a2) end

-- GET_PAD_STATE
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.GET_PAD_STATE(arg, a2) end

-- LOCATE_PLAYER_ANY_MEANS_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ANY_MEANS_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_PLAYER_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_PLAYER_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_PLAYER_ANY_MEANS_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_PLAYER_ANY_MEANS_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_PLAYER_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_PLAYER_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_PLAYER_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_PLAYER_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_PLAYER_ANY_MEANS_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_PLAYER_ON_FOOT_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ON_FOOT_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_PLAYER_IN_CAR_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_PLAYER_IN_CAR_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_ANY_MEANS_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_ANY_MEANS_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_CHAR_ANY_MEANS_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_CHAR_ANY_MEANS_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_CHAR_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_CHAR_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_CHAR_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_CHAR_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_ANY_MEANS_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_ANY_MEANS_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_ON_FOOT_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_ON_FOOT_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_IN_CAR_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_IN_CAR_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_PLAYER_ANY_MEANS_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ANY_MEANS_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_PLAYER_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_PLAYER_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_PLAYER_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_STOPPED_PLAYER_ANY_MEANS_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_STOPPED_PLAYER_ANY_MEANS_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_STOPPED_PLAYER_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_STOPPED_PLAYER_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_STOPPED_PLAYER_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_STOPPED_PLAYER_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_PLAYER_ANY_MEANS_CHAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_PLAYER_ON_FOOT_CHAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ON_FOOT_CHAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_PLAYER_IN_CAR_CHAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_IN_CAR_CHAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_ANY_MEANS_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_CHAR_ANY_MEANS_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_CHAR_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_CHAR_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_CHAR_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_CHAR_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_STOPPED_CHAR_ANY_MEANS_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_STOPPED_CHAR_ANY_MEANS_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_STOPPED_CHAR_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_STOPPED_CHAR_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_STOPPED_CHAR_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_STOPPED_CHAR_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_CHAR_ANY_MEANS_CHAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_ANY_MEANS_CHAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_ON_FOOT_CHAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_ON_FOOT_CHAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_IN_CAR_CHAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_IN_CAR_CHAR_3D(arg, a2, a3, a4, a5, a6) end

-- CREATE_OBJECT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@return integer
function Cmd.CREATE_OBJECT(arg, a2, a3, a4) end

-- DELETE_OBJECT
---@param arg integer
function Cmd.DELETE_OBJECT(arg) end

-- ADD_SCORE
---@param arg integer
---@param a2 integer
function Cmd.ADD_SCORE(arg, a2) end

-- IS_SCORE_GREATER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_SCORE_GREATER(arg, a2) end

-- STORE_SCORE
---@param arg integer
---@return integer
function Cmd.STORE_SCORE(arg) end

-- GIVE_REMOTE_CONTROLLED_CAR_TO_PLAYER
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.GIVE_REMOTE_CONTROLLED_CAR_TO_PLAYER(arg, a2, a3, a4, a5) end

-- ALTER_WANTED_LEVEL
---@param arg integer
---@param a2 integer
function Cmd.ALTER_WANTED_LEVEL(arg, a2) end

-- ALTER_WANTED_LEVEL_NO_DROP
---@param arg integer
---@param a2 integer
function Cmd.ALTER_WANTED_LEVEL_NO_DROP(arg, a2) end

-- IS_WANTED_LEVEL_GREATER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_WANTED_LEVEL_GREATER(arg, a2) end

-- CLEAR_WANTED_LEVEL
---@param arg integer
function Cmd.CLEAR_WANTED_LEVEL(arg) end

-- SET_DEATHARREST_STATE
---@param arg integer
function Cmd.SET_DEATHARREST_STATE(arg) end

-- HAS_DEATHARREST_BEEN_EXECUTED
---@return boolean
function Cmd.HAS_DEATHARREST_BEEN_EXECUTED() end

-- ADD_AMMO_TO_PLAYER
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.ADD_AMMO_TO_PLAYER(arg, a2, a3) end

-- ADD_AMMO_TO_CHAR
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.ADD_AMMO_TO_CHAR(arg, a2, a3) end

-- ADD_AMMO_TO_CAR
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.ADD_AMMO_TO_CAR(arg, a2, a3) end

-- IS_PLAYER_STILL_ALIVE
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_STILL_ALIVE(arg) end

-- IS_PLAYER_DEAD
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_DEAD(arg) end

-- IS_CHAR_DEAD
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_DEAD(arg) end

-- IS_CAR_DEAD
---@param arg integer
---@return boolean
function Cmd.IS_CAR_DEAD(arg) end

-- SET_CHAR_THREAT_SEARCH
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_THREAT_SEARCH(arg, a2) end

-- SET_CHAR_THREAT_REACTION
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_THREAT_REACTION(arg, a2) end

-- SET_CHAR_OBJ_NO_OBJ
---@param arg integer
function Cmd.SET_CHAR_OBJ_NO_OBJ(arg) end

-- ORDER_DRIVER_OUT_OF_CAR
---@param arg integer
function Cmd.ORDER_DRIVER_OUT_OF_CAR(arg) end

-- ORDER_CHAR_TO_DRIVE_CAR
---@param arg integer
---@param a2 integer
function Cmd.ORDER_CHAR_TO_DRIVE_CAR(arg, a2) end

-- ADD_PATROL_POINT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.ADD_PATROL_POINT(arg, a2, a3, a4) end

-- IS_PLAYER_IN_GANGZONE
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_IN_GANGZONE(arg, a2) end

-- IS_PLAYER_IN_ZONE
---@param arg integer
---@param a2 string
---@return boolean
function Cmd.IS_PLAYER_IN_ZONE(arg, a2) end

-- IS_PLAYER_PRESSING_HORN
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_PRESSING_HORN(arg) end

-- HAS_CHAR_SPOTTED_PLAYER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CHAR_SPOTTED_PLAYER(arg, a2) end

-- HAS_PAD_IN_HANDS
---@return boolean
function Cmd.HAS_PAD_IN_HANDS() end

-- ADD_CHAR_TO_GANG
---@param arg integer
---@param a2 integer
function Cmd.ADD_CHAR_TO_GANG(arg, a2) end

-- IS_CHAR_OBJECTIVE_PASSED
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_OBJECTIVE_PASSED(arg) end

-- SET_CHAR_DRIVE_AGGRESSION
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_DRIVE_AGGRESSION(arg, a2) end

-- SET_CHAR_MAX_DRIVESPEED
---@param arg integer
---@param a2 number
function Cmd.SET_CHAR_MAX_DRIVESPEED(arg, a2) end

-- CREATE_CHAR_INSIDE_CAR
---@param arg integer
---@param a2 integer
---@param a3 integer
---@return integer
function Cmd.CREATE_CHAR_INSIDE_CAR(arg, a2, a3) end

-- WARP_PLAYER_FROM_CAR_TO_COORD
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.WARP_PLAYER_FROM_CAR_TO_COORD(arg, a2, a3, a4) end

-- MAKE_CHAR_DO_NOTHING
---@param arg integer
function Cmd.MAKE_CHAR_DO_NOTHING(arg) end

-- SET_CHAR_INVINCIBLE
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_INVINCIBLE(arg, a2) end

-- SET_PLAYER_INVINCIBLE
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_INVINCIBLE(arg, a2) end

-- SET_CHAR_GRAPHIC_TYPE
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHAR_GRAPHIC_TYPE(arg, a2, a3) end

-- SET_PLAYER_GRAPHIC_TYPE
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_PLAYER_GRAPHIC_TYPE(arg, a2, a3) end

-- HAS_PLAYER_BEEN_ARRESTED
---@param arg integer
---@return boolean
function Cmd.HAS_PLAYER_BEEN_ARRESTED(arg) end

-- STOP_CHAR_DRIVING
---@param arg integer
function Cmd.STOP_CHAR_DRIVING(arg) end

-- KILL_CHAR
---@param arg integer
function Cmd.KILL_CHAR(arg) end

-- SET_FAVOURITE_CAR_MODEL_FOR_CHAR
---@param arg integer
---@param a2 integer
function Cmd.SET_FAVOURITE_CAR_MODEL_FOR_CHAR(arg, a2) end

-- SET_CHAR_OCCUPATION
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OCCUPATION(arg, a2) end

-- CHANGE_CAR_LOCK
---@param arg integer
---@param a2 integer
function Cmd.CHANGE_CAR_LOCK(arg, a2) end

-- SHAKE_CAM_WITH_POINT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SHAKE_CAM_WITH_POINT(arg, a2, a3, a4) end

-- IS_CAR_MODEL
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CAR_MODEL(arg, a2) end

-- IS_CAR_REMAP
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CAR_REMAP(arg, a2) end

-- HAS_CAR_JUST_SUNK
---@param arg integer
---@return boolean
function Cmd.HAS_CAR_JUST_SUNK(arg) end

-- SET_CAR_NO_COLLIDE
---@param arg integer
function Cmd.SET_CAR_NO_COLLIDE(arg) end

-- IS_CAR_DEAD_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_CAR_DEAD_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CAR_DEAD_IN_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_CAR_DEAD_IN_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_TRAILER_ATTACHED
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_TRAILER_ATTACHED(arg, a2) end

-- IS_CAR_ON_TRAILER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CAR_ON_TRAILER(arg, a2) end

-- HAS_CAR_GOT_WEAPON
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CAR_GOT_WEAPON(arg, a2) end

-- PARK
---@param arg integer
---@param a2 integer
function Cmd.PARK(arg, a2) end

-- HAS_PARK_FINISHED
---@return boolean
function Cmd.HAS_PARK_FINISHED() end

-- KILL_ALL_PASSENGERS
---@param arg integer
function Cmd.KILL_ALL_PASSENGERS(arg) end

-- SET_CAR_BULLETPROOF
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_BULLETPROOF(arg, a2) end

-- SET_CAR_FLAMEPROOF
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_FLAMEPROOF(arg, a2) end

-- SET_CAR_ROCKETPROOF
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_ROCKETPROOF(arg, a2) end

-- IS_CARBOMB_ACTIVE
---@param arg integer
---@return boolean
function Cmd.IS_CARBOMB_ACTIVE(arg) end

-- GIVE_CAR_ALARM
---@param arg integer
function Cmd.GIVE_CAR_ALARM(arg) end

-- PUT_CAR_ON_TRAILER
---@param arg integer
---@param a2 integer
function Cmd.PUT_CAR_ON_TRAILER(arg, a2) end

-- IS_CAR_CRUSHED
---@param arg integer
---@return boolean
function Cmd.IS_CAR_CRUSHED(arg) end

-- CREATE_GANG_CAR
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@return integer
function Cmd.CREATE_GANG_CAR(arg, a2, a3, a4) end

-- CREATE_CAR_GENERATOR
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
---@param a10 integer
---@param a11 integer
---@param a12 integer
---@return integer
function Cmd.CREATE_CAR_GENERATOR(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12) end

-- SWITCH_CAR_GENERATOR
---@param arg integer
---@param a2 integer
function Cmd.SWITCH_CAR_GENERATOR(arg, a2) end

-- ADD_PAGER_MESSAGE
function Cmd.ADD_PAGER_MESSAGE() end

-- DISPLAY_ONSCREEN_TIMER
---@param arg integer
---@param a2 integer
function Cmd.DISPLAY_ONSCREEN_TIMER(arg, a2) end

-- CLEAR_ONSCREEN_TIMER
---@param arg integer
function Cmd.CLEAR_ONSCREEN_TIMER(arg) end

-- DISPLAY_ONSCREEN_COUNTER
---@param arg integer
---@param a2 integer
function Cmd.DISPLAY_ONSCREEN_COUNTER(arg, a2) end

-- CLEAR_ONSCREEN_COUNTER
---@param arg integer
function Cmd.CLEAR_ONSCREEN_COUNTER(arg) end

-- SET_ZONE_CAR_INFO
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
---@param a10 integer
---@param a11 integer
---@param a12 integer
---@param a13 integer
function Cmd.SET_ZONE_CAR_INFO(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13) end

-- IS_CHAR_IN_GANG_ZONE
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_IN_GANG_ZONE(arg, a2) end

-- IS_CHAR_IN_ZONE
---@param arg integer
---@param a2 string
---@return boolean
function Cmd.IS_CHAR_IN_ZONE(arg, a2) end

-- SET_CAR_DENSITY
---@param arg string
---@param a2 integer
---@param a3 integer
function Cmd.SET_CAR_DENSITY(arg, a2, a3) end

-- SET_PED_DENSITY
---@param arg string
---@param a2 integer
---@param a3 integer
function Cmd.SET_PED_DENSITY(arg, a2, a3) end

-- POINT_CAMERA_AT_PLAYER
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.POINT_CAMERA_AT_PLAYER(arg, a2, a3) end

-- POINT_CAMERA_AT_CAR
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.POINT_CAMERA_AT_CAR(arg, a2, a3) end

-- POINT_CAMERA_AT_CHAR
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.POINT_CAMERA_AT_CHAR(arg, a2, a3) end

-- RESTORE_CAMERA
function Cmd.RESTORE_CAMERA() end

-- SHAKE_PAD
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SHAKE_PAD(arg, a2, a3) end

-- SET_ZONE_PED_INFO
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
---@param a10 integer
---@param a11 integer
---@param a12 integer
---@param a13 integer
function Cmd.SET_ZONE_PED_INFO(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13) end

-- SET_TIME_SCALE
---@param arg number
function Cmd.SET_TIME_SCALE(arg) end

-- IS_CAR_IN_AIR
---@param arg integer
---@return boolean
function Cmd.IS_CAR_IN_AIR(arg) end

-- SET_FIXED_CAMERA_POSITION
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.SET_FIXED_CAMERA_POSITION(arg, a2, a3, a4, a5, a6) end

-- POINT_CAMERA_AT_POINT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
function Cmd.POINT_CAMERA_AT_POINT(arg, a2, a3, a4) end

-- ADD_BLIP_FOR_CAR_OLD
---@param arg integer
---@param a2 integer
---@param a3 integer
---@return integer
function Cmd.ADD_BLIP_FOR_CAR_OLD(arg, a2, a3) end

-- ADD_BLIP_FOR_CHAR_OLD
---@param arg integer
---@param a2 integer
---@param a3 integer
---@return integer
function Cmd.ADD_BLIP_FOR_CHAR_OLD(arg, a2, a3) end

-- ADD_BLIP_FOR_OBJECT_OLD
---@param arg integer
---@param a2 integer
---@param a3 integer
---@return integer
function Cmd.ADD_BLIP_FOR_OBJECT_OLD(arg, a2, a3) end

-- REMOVE_BLIP
---@param arg integer
function Cmd.REMOVE_BLIP(arg) end

-- CHANGE_BLIP_COLOUR
---@param arg integer
---@param a2 integer
function Cmd.CHANGE_BLIP_COLOUR(arg, a2) end

-- DIM_BLIP
---@param arg integer
---@param a2 integer
function Cmd.DIM_BLIP(arg, a2) end

-- ADD_BLIP_FOR_COORD_OLD
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@param a5 integer
---@return integer
function Cmd.ADD_BLIP_FOR_COORD_OLD(arg, a2, a3, a4, a5) end

-- CHANGE_BLIP_SCALE
---@param arg integer
---@param a2 integer
function Cmd.CHANGE_BLIP_SCALE(arg, a2) end

-- SET_FADING_COLOUR
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_FADING_COLOUR(arg, a2, a3) end

-- DO_FADE
---@param arg integer
---@param a2 integer
function Cmd.DO_FADE(arg, a2) end

-- GET_FADING_STATUS
---@return boolean
function Cmd.GET_FADING_STATUS() end

-- ADD_HOSPITAL_RESTART
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.ADD_HOSPITAL_RESTART(arg, a2, a3, a4) end

-- ADD_POLICE_RESTART
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.ADD_POLICE_RESTART(arg, a2, a3, a4) end

-- OVERRIDE_NEXT_RESTART
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.OVERRIDE_NEXT_RESTART(arg, a2, a3, a4) end

-- DRAW_SHADOW
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@param a8 integer
---@param a9 integer
---@param a10 integer
function Cmd.DRAW_SHADOW(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10) end

-- GET_PLAYER_HEADING
---@param arg integer
---@return number
function Cmd.GET_PLAYER_HEADING(arg) end

-- SET_PLAYER_HEADING
---@param arg integer
---@param a2 number
function Cmd.SET_PLAYER_HEADING(arg, a2) end

-- GET_CHAR_HEADING
---@param arg integer
---@return number
function Cmd.GET_CHAR_HEADING(arg) end

-- SET_CHAR_HEADING
---@param arg integer
---@param a2 number
function Cmd.SET_CHAR_HEADING(arg, a2) end

-- GET_CAR_HEADING
---@param arg integer
---@return number
function Cmd.GET_CAR_HEADING(arg) end

-- SET_CAR_HEADING
---@param arg integer
---@param a2 number
function Cmd.SET_CAR_HEADING(arg, a2) end

-- GET_OBJECT_HEADING
---@param arg integer
---@return number
function Cmd.GET_OBJECT_HEADING(arg) end

-- SET_OBJECT_HEADING
---@param arg integer
---@param a2 number
function Cmd.SET_OBJECT_HEADING(arg, a2) end

-- IS_PLAYER_TOUCHING_OBJECT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_TOUCHING_OBJECT(arg, a2) end

-- IS_CHAR_TOUCHING_OBJECT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_TOUCHING_OBJECT(arg, a2) end

-- SET_PLAYER_AMMO
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_PLAYER_AMMO(arg, a2, a3) end

-- SET_CHAR_AMMO
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHAR_AMMO(arg, a2, a3) end

-- SET_CAR_AMMO
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CAR_AMMO(arg, a2, a3) end

-- LOAD_CAMERA_SPLINE
---@param arg string
function Cmd.LOAD_CAMERA_SPLINE(arg) end

-- MOVE_CAMERA_ALONG_SPLINE
---@param arg integer
function Cmd.MOVE_CAMERA_ALONG_SPLINE(arg) end

-- GET_CAMERA_POSITION_ALONG_SPLINE
---@return number
function Cmd.GET_CAMERA_POSITION_ALONG_SPLINE() end

-- DECLARE_MISSION_FLAG
---@param arg integer
function Cmd.DECLARE_MISSION_FLAG(arg) end

-- DECLARE_MISSION_FLAG_FOR_CONTACT
---@param arg integer
---@param a2 integer
function Cmd.DECLARE_MISSION_FLAG_FOR_CONTACT(arg, a2) end

-- DECLARE_BASE_BRIEF_ID_FOR_CONTACT
---@param arg integer
---@param a2 integer
function Cmd.DECLARE_BASE_BRIEF_ID_FOR_CONTACT(arg, a2) end

-- IS_PLAYER_HEALTH_GREATER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_HEALTH_GREATER(arg, a2) end

-- IS_CHAR_HEALTH_GREATER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_HEALTH_GREATER(arg, a2) end

-- IS_CAR_HEALTH_GREATER
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CAR_HEALTH_GREATER(arg, a2) end

-- ADD_BLIP_FOR_CAR
---@param arg integer
---@return integer
function Cmd.ADD_BLIP_FOR_CAR(arg) end

-- ADD_BLIP_FOR_CHAR
---@param arg integer
---@return integer
function Cmd.ADD_BLIP_FOR_CHAR(arg) end

-- ADD_BLIP_FOR_OBJECT
---@param arg integer
---@return integer
function Cmd.ADD_BLIP_FOR_OBJECT(arg) end

-- ADD_BLIP_FOR_CONTACT_POINT
---@param arg number
---@param a2 number
---@param a3 number
---@return integer
function Cmd.ADD_BLIP_FOR_CONTACT_POINT(arg, a2, a3) end

-- ADD_BLIP_FOR_COORD
---@param arg number
---@param a2 number
---@param a3 number
---@return integer
function Cmd.ADD_BLIP_FOR_COORD(arg, a2, a3) end

-- CHANGE_BLIP_DISPLAY
---@param arg integer
---@param a2 integer
function Cmd.CHANGE_BLIP_DISPLAY(arg, a2) end

-- ADD_ONE_OFF_SOUND
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
function Cmd.ADD_ONE_OFF_SOUND(arg, a2, a3, a4) end

-- ADD_CONTINUOUS_SOUND
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return integer
function Cmd.ADD_CONTINUOUS_SOUND(arg, a2, a3, a4) end

-- REMOVE_SOUND
---@param arg integer
function Cmd.REMOVE_SOUND(arg) end

-- IS_CAR_STUCK_ON_ROOF
---@param arg integer
---@return boolean
function Cmd.IS_CAR_STUCK_ON_ROOF(arg) end

-- ADD_UPSIDEDOWN_CAR_CHECK
---@param arg integer
function Cmd.ADD_UPSIDEDOWN_CAR_CHECK(arg) end

-- REMOVE_UPSIDEDOWN_CAR_CHECK
---@param arg integer
function Cmd.REMOVE_UPSIDEDOWN_CAR_CHECK(arg) end

-- SET_CHAR_OBJ_WAIT_ON_FOOT
---@param arg integer
function Cmd.SET_CHAR_OBJ_WAIT_ON_FOOT(arg) end

-- SET_CHAR_OBJ_FLEE_ON_FOOT_TILL_SAFE
---@param arg integer
function Cmd.SET_CHAR_OBJ_FLEE_ON_FOOT_TILL_SAFE(arg) end

-- SET_CHAR_OBJ_GUARD_SPOT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_CHAR_OBJ_GUARD_SPOT(arg, a2, a3, a4) end

-- SET_CHAR_OBJ_GUARD_AREA
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.SET_CHAR_OBJ_GUARD_AREA(arg, a2, a3, a4, a5) end

-- SET_CHAR_OBJ_WAIT_IN_CAR
---@param arg integer
function Cmd.SET_CHAR_OBJ_WAIT_IN_CAR(arg) end

-- IS_PLAYER_IN_AREA_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_PLAYER_IN_AREA_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- IS_PLAYER_IN_AREA_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_PLAYER_IN_AREA_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- IS_PLAYER_STOPPED_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_PLAYER_STOPPED_IN_AREA_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_AREA_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- IS_PLAYER_STOPPED_IN_AREA_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_AREA_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- IS_PLAYER_IN_AREA_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_PLAYER_IN_AREA_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_PLAYER_IN_AREA_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_PLAYER_IN_AREA_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_PLAYER_STOPPED_IN_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_PLAYER_STOPPED_IN_AREA_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_AREA_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_PLAYER_STOPPED_IN_AREA_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_AREA_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_CHAR_IN_AREA_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_CHAR_IN_AREA_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CHAR_IN_AREA_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_CHAR_IN_AREA_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CHAR_STOPPED_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_CHAR_STOPPED_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CHAR_STOPPED_IN_AREA_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_CHAR_STOPPED_IN_AREA_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CHAR_STOPPED_IN_AREA_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_CHAR_STOPPED_IN_AREA_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CHAR_IN_AREA_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_CHAR_IN_AREA_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_CHAR_IN_AREA_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_CHAR_IN_AREA_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_CHAR_STOPPED_IN_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_CHAR_STOPPED_IN_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_CHAR_STOPPED_IN_AREA_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_CHAR_STOPPED_IN_AREA_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_CHAR_STOPPED_IN_AREA_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_CHAR_STOPPED_IN_AREA_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_CAR_STOPPED_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_CAR_STOPPED_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_CAR_STOPPED_IN_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_CAR_STOPPED_IN_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOCATE_STOPPED_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_STOPPED_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- GIVE_WEAPON_TO_PLAYER
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.GIVE_WEAPON_TO_PLAYER(arg, a2, a3) end

-- GIVE_WEAPON_TO_CHAR
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.GIVE_WEAPON_TO_CHAR(arg, a2, a3) end

-- GIVE_WEAPON_TO_CAR
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.GIVE_WEAPON_TO_CAR(arg, a2, a3) end

-- SET_PLAYER_CONTROL
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_CONTROL(arg, a2) end

-- FORCE_WEATHER
---@param arg integer
function Cmd.FORCE_WEATHER(arg) end

-- FORCE_WEATHER_NOW
---@param arg integer
function Cmd.FORCE_WEATHER_NOW(arg) end

-- RELEASE_WEATHER
function Cmd.RELEASE_WEATHER() end

-- SET_CURRENT_PLAYER_WEAPON
---@param arg integer
---@param a2 integer
function Cmd.SET_CURRENT_PLAYER_WEAPON(arg, a2) end

-- SET_CURRENT_CHAR_WEAPON
---@param arg integer
---@param a2 integer
function Cmd.SET_CURRENT_CHAR_WEAPON(arg, a2) end

-- SET_CURRENT_CAR_WEAPON
---@param arg integer
---@param a2 integer
function Cmd.SET_CURRENT_CAR_WEAPON(arg, a2) end

-- GET_OBJECT_COORDINATES
---@param arg integer
---@return number
---@return number
---@return number
function Cmd.GET_OBJECT_COORDINATES(arg) end

-- SET_OBJECT_COORDINATES
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_OBJECT_COORDINATES(arg, a2, a3, a4) end

-- GET_GAME_TIMER
---@return integer
function Cmd.GET_GAME_TIMER() end

-- TURN_CHAR_TO_FACE_COORD
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.TURN_CHAR_TO_FACE_COORD(arg, a2, a3, a4) end

-- TURN_PLAYER_TO_FACE_COORD
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.TURN_PLAYER_TO_FACE_COORD(arg, a2, a3, a4) end

-- STORE_WANTED_LEVEL
---@param arg integer
---@return integer
function Cmd.STORE_WANTED_LEVEL(arg) end

-- IS_CAR_STOPPED
---@param arg integer
---@return boolean
function Cmd.IS_CAR_STOPPED(arg) end

-- MARK_CHAR_AS_NO_LONGER_NEEDED
---@param arg integer
function Cmd.MARK_CHAR_AS_NO_LONGER_NEEDED(arg) end

-- MARK_CAR_AS_NO_LONGER_NEEDED
---@param arg integer
function Cmd.MARK_CAR_AS_NO_LONGER_NEEDED(arg) end

-- MARK_OBJECT_AS_NO_LONGER_NEEDED
---@param arg integer
function Cmd.MARK_OBJECT_AS_NO_LONGER_NEEDED(arg) end

-- DONT_REMOVE_CHAR
---@param arg integer
function Cmd.DONT_REMOVE_CHAR(arg) end

-- DONT_REMOVE_CAR
---@param arg integer
function Cmd.DONT_REMOVE_CAR(arg) end

-- DONT_REMOVE_OBJECT
---@param arg integer
function Cmd.DONT_REMOVE_OBJECT(arg) end

-- CREATE_CHAR_AS_PASSENGER
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@return integer
function Cmd.CREATE_CHAR_AS_PASSENGER(arg, a2, a3, a4) end

-- SET_CHAR_OBJ_KILL_CHAR_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_KILL_CHAR_ON_FOOT(arg, a2) end

-- SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT(arg, a2) end

-- SET_CHAR_OBJ_KILL_CHAR_ANY_MEANS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_KILL_CHAR_ANY_MEANS(arg, a2) end

-- SET_CHAR_OBJ_KILL_PLAYER_ANY_MEANS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_KILL_PLAYER_ANY_MEANS(arg, a2) end

-- SET_CHAR_OBJ_FLEE_CHAR_ON_FOOT_TILL_SAFE
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_FLEE_CHAR_ON_FOOT_TILL_SAFE(arg, a2) end

-- SET_CHAR_OBJ_FLEE_PLAYER_ON_FOOT_TILL_SAFE
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_FLEE_PLAYER_ON_FOOT_TILL_SAFE(arg, a2) end

-- SET_CHAR_OBJ_FLEE_CHAR_ON_FOOT_ALWAYS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_FLEE_CHAR_ON_FOOT_ALWAYS(arg, a2) end

-- SET_CHAR_OBJ_FLEE_PLAYER_ON_FOOT_ALWAYS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_FLEE_PLAYER_ON_FOOT_ALWAYS(arg, a2) end

-- SET_CHAR_OBJ_GOTO_CHAR_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_GOTO_CHAR_ON_FOOT(arg, a2) end

-- SET_CHAR_OBJ_GOTO_PLAYER_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_GOTO_PLAYER_ON_FOOT(arg, a2) end

-- SET_CHAR_OBJ_LEAVE_CAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_LEAVE_CAR(arg, a2) end

-- SET_CHAR_OBJ_ENTER_CAR_AS_PASSENGER
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_ENTER_CAR_AS_PASSENGER(arg, a2) end

-- SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER(arg, a2) end

-- SET_CHAR_OBJ_FOLLOW_CAR_IN_CAR
---@param arg integer
function Cmd.SET_CHAR_OBJ_FOLLOW_CAR_IN_CAR(arg) end

-- SET_CHAR_OBJ_FIRE_AT_OBJECT_FROM_VEHICLE
---@param arg integer
function Cmd.SET_CHAR_OBJ_FIRE_AT_OBJECT_FROM_VEHICLE(arg) end

-- SET_CHAR_OBJ_DESTROY_OBJECT
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_DESTROY_OBJECT(arg, a2) end

-- SET_CHAR_OBJ_DESTROY_CAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_DESTROY_CAR(arg, a2) end

-- SET_CHAR_OBJ_GOTO_AREA_ON_FOOT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.SET_CHAR_OBJ_GOTO_AREA_ON_FOOT(arg, a2, a3, a4, a5) end

-- SET_CHAR_OBJ_GOTO_AREA_IN_CAR
---@param arg integer
function Cmd.SET_CHAR_OBJ_GOTO_AREA_IN_CAR(arg) end

-- SET_CHAR_OBJ_FOLLOW_CAR_ON_FOOT_WITH_OFFSET
---@param arg integer
function Cmd.SET_CHAR_OBJ_FOLLOW_CAR_ON_FOOT_WITH_OFFSET(arg) end

-- SET_CHAR_OBJ_GUARD_ATTACK
---@param arg integer
function Cmd.SET_CHAR_OBJ_GUARD_ATTACK(arg) end

-- SET_CHAR_AS_LEADER
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_AS_LEADER(arg, a2) end

-- SET_PLAYER_AS_LEADER
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_AS_LEADER(arg, a2) end

-- LEAVE_GROUP
---@param arg integer
function Cmd.LEAVE_GROUP(arg) end

-- SET_CHAR_OBJ_FOLLOW_ROUTE
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHAR_OBJ_FOLLOW_ROUTE(arg, a2, a3) end

-- ADD_ROUTE_POINT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.ADD_ROUTE_POINT(arg, a2, a3, a4) end

-- PRINT_WITH_NUMBER_BIG
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
function Cmd.PRINT_WITH_NUMBER_BIG(arg, a2, a3, a4) end

-- PRINT_WITH_NUMBER
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
function Cmd.PRINT_WITH_NUMBER(arg, a2, a3, a4) end

-- PRINT_WITH_NUMBER_NOW
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
function Cmd.PRINT_WITH_NUMBER_NOW(arg, a2, a3, a4) end

-- PRINT_WITH_NUMBER_SOON
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
function Cmd.PRINT_WITH_NUMBER_SOON(arg, a2, a3, a4) end

-- SWITCH_ROADS_ON
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.SWITCH_ROADS_ON(arg, a2, a3, a4, a5, a6) end

-- SWITCH_ROADS_OFF
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.SWITCH_ROADS_OFF(arg, a2, a3, a4, a5, a6) end

-- GET_NUMBER_OF_PASSENGERS
---@param arg integer
---@return integer
function Cmd.GET_NUMBER_OF_PASSENGERS(arg) end

-- GET_MAXIMUM_NUMBER_OF_PASSENGERS
---@param arg integer
---@return integer
function Cmd.GET_MAXIMUM_NUMBER_OF_PASSENGERS(arg) end

-- SET_CAR_DENSITY_MULTIPLIER
---@param arg number
function Cmd.SET_CAR_DENSITY_MULTIPLIER(arg) end

-- SET_CAR_HEAVY
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_HEAVY(arg, a2) end

-- CLEAR_CHAR_THREAT_SEARCH
---@param arg integer
function Cmd.CLEAR_CHAR_THREAT_SEARCH(arg) end

-- ACTIVATE_CRANE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 number
---@param a10 number
function Cmd.ACTIVATE_CRANE(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10) end

-- DEACTIVATE_CRANE
---@param arg number
---@param a2 number
function Cmd.DEACTIVATE_CRANE(arg, a2) end

-- SET_MAX_WANTED_LEVEL
---@param arg integer
function Cmd.SET_MAX_WANTED_LEVEL(arg) end

-- SAVE_VAR_INT
function Cmd.SAVE_VAR_INT() end

-- SAVE_VAR_FLOAT
function Cmd.SAVE_VAR_FLOAT() end

-- IS_CAR_IN_AIR_PROPER
---@param arg integer
---@return boolean
function Cmd.IS_CAR_IN_AIR_PROPER(arg) end

-- IS_CAR_UPSIDEDOWN
---@param arg integer
---@return boolean
function Cmd.IS_CAR_UPSIDEDOWN(arg) end

-- GET_PLAYER_CHAR
---@param arg integer
---@return integer
function Cmd.GET_PLAYER_CHAR(arg) end

-- CANCEL_OVERRIDE_RESTART
function Cmd.CANCEL_OVERRIDE_RESTART() end

-- SET_POLICE_IGNORE_PLAYER
---@param arg integer
---@param a2 integer
function Cmd.SET_POLICE_IGNORE_PLAYER(arg, a2) end

-- ADD_PAGER_MESSAGE_WITH_NUMBER
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
function Cmd.ADD_PAGER_MESSAGE_WITH_NUMBER(arg, a2, a3, a4, a5) end

-- START_KILL_FRENZY
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.START_KILL_FRENZY(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- READ_KILL_FRENZY_STATUS
---@return integer
function Cmd.READ_KILL_FRENZY_STATUS() end

-- SQRT
---@param arg number
---@return number
function Cmd.SQRT(arg) end

-- LOCATE_PLAYER_ANY_MEANS_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ANY_MEANS_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_PLAYER_ON_FOOT_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ON_FOOT_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_PLAYER_IN_CAR_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_PLAYER_IN_CAR_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_PLAYER_ANY_MEANS_CAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ANY_MEANS_CAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_PLAYER_ON_FOOT_CAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_ON_FOOT_CAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_PLAYER_IN_CAR_CAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_PLAYER_IN_CAR_CAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_ANY_MEANS_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_ANY_MEANS_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_ON_FOOT_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_ON_FOOT_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_IN_CAR_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_IN_CAR_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_ANY_MEANS_CAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_ANY_MEANS_CAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_ON_FOOT_CAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_ON_FOOT_CAR_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_IN_CAR_CAR_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_IN_CAR_CAR_3D(arg, a2, a3, a4, a5, a6) end

-- GENERATE_RANDOM_FLOAT_IN_RANGE
---@param arg number
---@param a2 number
---@return number
function Cmd.GENERATE_RANDOM_FLOAT_IN_RANGE(arg, a2) end

-- GENERATE_RANDOM_INT_IN_RANGE
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.GENERATE_RANDOM_INT_IN_RANGE(arg, a2) end

-- LOCK_CAR_DOORS
---@param arg integer
---@param a2 integer
function Cmd.LOCK_CAR_DOORS(arg, a2) end

-- EXPLODE_CAR
---@param arg integer
function Cmd.EXPLODE_CAR(arg) end

-- ADD_EXPLOSION
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
function Cmd.ADD_EXPLOSION(arg, a2, a3, a4) end

-- IS_CAR_UPRIGHT
---@param arg integer
---@return boolean
function Cmd.IS_CAR_UPRIGHT(arg) end

-- TURN_CHAR_TO_FACE_CHAR
---@param arg integer
---@param a2 integer
function Cmd.TURN_CHAR_TO_FACE_CHAR(arg, a2) end

-- TURN_CHAR_TO_FACE_PLAYER
---@param arg integer
---@param a2 integer
function Cmd.TURN_CHAR_TO_FACE_PLAYER(arg, a2) end

-- TURN_PLAYER_TO_FACE_CHAR
---@param arg integer
---@param a2 integer
function Cmd.TURN_PLAYER_TO_FACE_CHAR(arg, a2) end

-- SET_CHAR_OBJ_GOTO_COORD_ON_FOOT
---@param arg integer
---@param a2 number
---@param a3 number
function Cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(arg, a2, a3) end

-- SET_CHAR_OBJ_GOTO_COORD_IN_CAR
---@param arg integer
function Cmd.SET_CHAR_OBJ_GOTO_COORD_IN_CAR(arg) end

-- CREATE_PICKUP
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@return integer
function Cmd.CREATE_PICKUP(arg, a2, a3, a4, a5) end

-- HAS_PICKUP_BEEN_COLLECTED
---@param arg integer
---@return boolean
function Cmd.HAS_PICKUP_BEEN_COLLECTED(arg) end

-- REMOVE_PICKUP
---@param arg integer
function Cmd.REMOVE_PICKUP(arg) end

-- SET_TAXI_LIGHTS
---@param arg integer
---@param a2 integer
function Cmd.SET_TAXI_LIGHTS(arg, a2) end

-- PRINT_BIG_Q
---@param arg string
---@param a2 integer
---@param a3 integer
function Cmd.PRINT_BIG_Q(arg, a2, a3) end

-- PRINT_WITH_NUMBER_BIG_Q
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
function Cmd.PRINT_WITH_NUMBER_BIG_Q(arg, a2, a3, a4) end

-- SET_GARAGE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@return integer
function Cmd.SET_GARAGE(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- SET_GARAGE_WITH_CAR_MODEL
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@param a10 integer
---@return integer
function Cmd.SET_GARAGE_WITH_CAR_MODEL(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10) end

-- SET_TARGET_CAR_FOR_MISSION_GARAGE
---@param arg integer
---@param a2 integer
function Cmd.SET_TARGET_CAR_FOR_MISSION_GARAGE(arg, a2) end

-- IS_CAR_IN_MISSION_GARAGE
---@param arg integer
---@return boolean
function Cmd.IS_CAR_IN_MISSION_GARAGE(arg) end

-- SET_FREE_BOMBS
---@param arg integer
function Cmd.SET_FREE_BOMBS(arg) end

-- SET_POWERPOINT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
function Cmd.SET_POWERPOINT(arg, a2, a3, a4, a5, a6, a7) end

-- SET_ALL_TAXI_LIGHTS
---@param arg integer
function Cmd.SET_ALL_TAXI_LIGHTS(arg) end

-- IS_CAR_ARMED_WITH_ANY_BOMB
---@param arg integer
---@return boolean
function Cmd.IS_CAR_ARMED_WITH_ANY_BOMB(arg) end

-- APPLY_BRAKES_TO_PLAYERS_CAR
---@param arg integer
---@param a2 integer
function Cmd.APPLY_BRAKES_TO_PLAYERS_CAR(arg, a2) end

-- SET_PLAYER_HEALTH
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_HEALTH(arg, a2) end

-- SET_CHAR_HEALTH
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_HEALTH(arg, a2) end

-- SET_CAR_HEALTH
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_HEALTH(arg, a2) end

-- GET_PLAYER_HEALTH
---@param arg integer
---@return integer
function Cmd.GET_PLAYER_HEALTH(arg) end

-- GET_CHAR_HEALTH
---@param arg integer
---@return integer
function Cmd.GET_CHAR_HEALTH(arg) end

-- GET_CAR_HEALTH
---@param arg integer
---@return integer
function Cmd.GET_CAR_HEALTH(arg) end

-- IS_CAR_ARMED_WITH_BOMB
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CAR_ARMED_WITH_BOMB(arg, a2) end

-- CHANGE_CAR_COLOUR
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.CHANGE_CAR_COLOUR(arg, a2, a3) end

-- SWITCH_PED_ROADS_ON
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.SWITCH_PED_ROADS_ON(arg, a2, a3, a4, a5, a6) end

-- SWITCH_PED_ROADS_OFF
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.SWITCH_PED_ROADS_OFF(arg, a2, a3, a4, a5, a6) end

-- CHAR_LOOK_AT_CHAR_ALWAYS
---@param arg integer
---@param a2 integer
function Cmd.CHAR_LOOK_AT_CHAR_ALWAYS(arg, a2) end

-- CHAR_LOOK_AT_PLAYER_ALWAYS
---@param arg integer
---@param a2 integer
function Cmd.CHAR_LOOK_AT_PLAYER_ALWAYS(arg, a2) end

-- PLAYER_LOOK_AT_CHAR_ALWAYS
---@param arg integer
---@param a2 integer
function Cmd.PLAYER_LOOK_AT_CHAR_ALWAYS(arg, a2) end

-- STOP_CHAR_LOOKING
---@param arg integer
function Cmd.STOP_CHAR_LOOKING(arg) end

-- STOP_PLAYER_LOOKING
---@param arg integer
function Cmd.STOP_PLAYER_LOOKING(arg) end

-- SWITCH_HELICOPTER
---@param arg integer
function Cmd.SWITCH_HELICOPTER(arg) end

-- SET_GANG_ATTITUDE
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
function Cmd.SET_GANG_ATTITUDE(arg, a2, a3, a4, a5, a6, a7, a8) end

-- SET_GANG_GANG_ATTITUDE
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_GANG_GANG_ATTITUDE(arg, a2, a3) end

-- SET_GANG_PLAYER_ATTITUDE
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_GANG_PLAYER_ATTITUDE(arg, a2, a3) end

-- SET_GANG_PED_MODELS
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_GANG_PED_MODELS(arg, a2, a3) end

-- SET_GANG_CAR_MODEL
---@param arg integer
---@param a2 integer
function Cmd.SET_GANG_CAR_MODEL(arg, a2) end

-- SET_GANG_WEAPONS
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_GANG_WEAPONS(arg, a2, a3) end

-- SET_CHAR_OBJ_RUN_TO_AREA
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.SET_CHAR_OBJ_RUN_TO_AREA(arg, a2, a3, a4, a5) end

-- SET_CHAR_OBJ_RUN_TO_COORD
---@param arg integer
---@param a2 number
---@param a3 number
function Cmd.SET_CHAR_OBJ_RUN_TO_COORD(arg, a2, a3) end

-- IS_PLAYER_TOUCHING_OBJECT_ON_FOOT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_TOUCHING_OBJECT_ON_FOOT(arg, a2) end

-- IS_CHAR_TOUCHING_OBJECT_ON_FOOT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_TOUCHING_OBJECT_ON_FOOT(arg, a2) end

-- LOAD_SPECIAL_CHARACTER
---@param arg integer
---@param a2 string
function Cmd.LOAD_SPECIAL_CHARACTER(arg, a2) end

-- HAS_SPECIAL_CHARACTER_LOADED
---@param arg integer
---@return boolean
function Cmd.HAS_SPECIAL_CHARACTER_LOADED(arg) end

-- FLASH_CAR
---@param arg integer
---@param a2 integer
function Cmd.FLASH_CAR(arg, a2) end

-- FLASH_CHAR
---@param arg integer
---@param a2 integer
function Cmd.FLASH_CHAR(arg, a2) end

-- FLASH_OBJECT
---@param arg integer
---@param a2 integer
function Cmd.FLASH_OBJECT(arg, a2) end

-- IS_PLAYER_IN_REMOTE_MODE
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_IN_REMOTE_MODE(arg) end

-- ARM_CAR_WITH_BOMB
---@param arg integer
---@param a2 integer
function Cmd.ARM_CAR_WITH_BOMB(arg, a2) end

-- SET_CHAR_PERSONALITY
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_PERSONALITY(arg, a2) end

-- SET_CUTSCENE_OFFSET
---@param arg number
---@param a2 number
---@param a3 number
function Cmd.SET_CUTSCENE_OFFSET(arg, a2, a3) end

-- SET_ANIM_GROUP_FOR_CHAR
---@param arg integer
---@param a2 integer
function Cmd.SET_ANIM_GROUP_FOR_CHAR(arg, a2) end

-- SET_ANIM_GROUP_FOR_PLAYER
---@param arg integer
---@param a2 integer
function Cmd.SET_ANIM_GROUP_FOR_PLAYER(arg, a2) end

-- REQUEST_MODEL
---@param arg integer
function Cmd.REQUEST_MODEL(arg) end

-- HAS_MODEL_LOADED
---@param arg integer
---@return boolean
function Cmd.HAS_MODEL_LOADED(arg) end

-- MARK_MODEL_AS_NO_LONGER_NEEDED
---@param arg integer
function Cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(arg) end

-- GRAB_PHONE
---@param arg number
---@param a2 number
---@return integer
function Cmd.GRAB_PHONE(arg, a2) end

-- SET_REPEATED_PHONE_MESSAGE
---@param arg integer
---@param a2 string
function Cmd.SET_REPEATED_PHONE_MESSAGE(arg, a2) end

-- SET_PHONE_MESSAGE
---@param arg integer
---@param a2 string
function Cmd.SET_PHONE_MESSAGE(arg, a2) end

-- HAS_PHONE_DISPLAYED_MESSAGE
---@param arg integer
---@return boolean
function Cmd.HAS_PHONE_DISPLAYED_MESSAGE(arg) end

-- TURN_PHONE_OFF
---@param arg integer
function Cmd.TURN_PHONE_OFF(arg) end

-- DRAW_CORONA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.DRAW_CORONA(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- DRAW_LIGHT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.DRAW_LIGHT(arg, a2, a3, a4, a5, a6) end

-- STORE_WEATHER
function Cmd.STORE_WEATHER() end

-- RESTORE_WEATHER
function Cmd.RESTORE_WEATHER() end

-- STORE_CLOCK
function Cmd.STORE_CLOCK() end

-- RESTORE_CLOCK
function Cmd.RESTORE_CLOCK() end

-- RESTART_CRITICAL_MISSION
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.RESTART_CRITICAL_MISSION(arg, a2, a3, a4) end

-- IS_PLAYER_PLAYING
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_PLAYING(arg) end

-- SET_COLL_OBJ_NO_OBJ
---@param arg integer
function Cmd.SET_COLL_OBJ_NO_OBJ(arg) end

-- SET_COLL_OBJ_WAIT_ON_FOOT
---@param arg integer
function Cmd.SET_COLL_OBJ_WAIT_ON_FOOT(arg) end

-- SET_COLL_OBJ_FLEE_ON_FOOT_TILL_SAFE
---@param arg integer
function Cmd.SET_COLL_OBJ_FLEE_ON_FOOT_TILL_SAFE(arg) end

-- SET_COLL_OBJ_GUARD_SPOT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_COLL_OBJ_GUARD_SPOT(arg, a2, a3, a4) end

-- SET_COLL_OBJ_GUARD_AREA
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.SET_COLL_OBJ_GUARD_AREA(arg, a2, a3, a4, a5) end

-- SET_COLL_OBJ_WAIT_IN_CAR
---@param arg integer
function Cmd.SET_COLL_OBJ_WAIT_IN_CAR(arg) end

-- SET_COLL_OBJ_KILL_CHAR_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_KILL_CHAR_ON_FOOT(arg, a2) end

-- SET_COLL_OBJ_KILL_PLAYER_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_KILL_PLAYER_ON_FOOT(arg, a2) end

-- SET_COLL_OBJ_KILL_CHAR_ANY_MEANS
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_KILL_CHAR_ANY_MEANS(arg, a2) end

-- SET_COLL_OBJ_KILL_PLAYER_ANY_MEANS
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_KILL_PLAYER_ANY_MEANS(arg, a2) end

-- SET_COLL_OBJ_FLEE_CHAR_ON_FOOT_TILL_SAFE
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_FLEE_CHAR_ON_FOOT_TILL_SAFE(arg, a2) end

-- SET_COLL_OBJ_FLEE_PLAYER_ON_FOOT_TILL_SAFE
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_FLEE_PLAYER_ON_FOOT_TILL_SAFE(arg, a2) end

-- SET_COLL_OBJ_FLEE_CHAR_ON_FOOT_ALWAYS
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_FLEE_CHAR_ON_FOOT_ALWAYS(arg, a2) end

-- SET_COLL_OBJ_FLEE_PLAYER_ON_FOOT_ALWAYS
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_FLEE_PLAYER_ON_FOOT_ALWAYS(arg, a2) end

-- SET_COLL_OBJ_GOTO_CHAR_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_GOTO_CHAR_ON_FOOT(arg, a2) end

-- SET_COLL_OBJ_GOTO_PLAYER_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_GOTO_PLAYER_ON_FOOT(arg, a2) end

-- SET_COLL_OBJ_LEAVE_CAR
---@param arg integer
function Cmd.SET_COLL_OBJ_LEAVE_CAR(arg) end

-- SET_COLL_OBJ_ENTER_CAR_AS_PASSENGER
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_ENTER_CAR_AS_PASSENGER(arg, a2) end

-- SET_COLL_OBJ_ENTER_CAR_AS_DRIVER
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_ENTER_CAR_AS_DRIVER(arg, a2) end

-- SET_COLL_OBJ_FOLLOW_CAR_IN_CAR
---@param arg integer
function Cmd.SET_COLL_OBJ_FOLLOW_CAR_IN_CAR(arg) end

-- SET_COLL_OBJ_FIRE_AT_OBJECT_FROM_VEHICLE
---@param arg integer
function Cmd.SET_COLL_OBJ_FIRE_AT_OBJECT_FROM_VEHICLE(arg) end

-- SET_COLL_OBJ_DESTROY_OBJECT
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_DESTROY_OBJECT(arg, a2) end

-- SET_COLL_OBJ_DESTROY_CAR
---@param arg integer
---@param a2 integer
function Cmd.SET_COLL_OBJ_DESTROY_CAR(arg, a2) end

-- SET_COLL_OBJ_GOTO_AREA_ON_FOOT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.SET_COLL_OBJ_GOTO_AREA_ON_FOOT(arg, a2, a3, a4, a5) end

-- SET_COLL_OBJ_GOTO_AREA_IN_CAR
---@param arg integer
function Cmd.SET_COLL_OBJ_GOTO_AREA_IN_CAR(arg) end

-- SET_COLL_OBJ_FOLLOW_CAR_ON_FOOT_WITH_OFFSET
---@param arg integer
function Cmd.SET_COLL_OBJ_FOLLOW_CAR_ON_FOOT_WITH_OFFSET(arg) end

-- SET_COLL_OBJ_GUARD_ATTACK
---@param arg integer
function Cmd.SET_COLL_OBJ_GUARD_ATTACK(arg) end

-- SET_COLL_OBJ_FOLLOW_ROUTE
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_COLL_OBJ_FOLLOW_ROUTE(arg, a2, a3) end

-- SET_COLL_OBJ_GOTO_COORD_ON_FOOT
---@param arg integer
---@param a2 number
---@param a3 number
function Cmd.SET_COLL_OBJ_GOTO_COORD_ON_FOOT(arg, a2, a3) end

-- SET_COLL_OBJ_GOTO_COORD_IN_CAR
---@param arg integer
function Cmd.SET_COLL_OBJ_GOTO_COORD_IN_CAR(arg) end

-- SET_COLL_OBJ_RUN_TO_AREA
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.SET_COLL_OBJ_RUN_TO_AREA(arg, a2, a3, a4, a5) end

-- SET_COLL_OBJ_RUN_TO_COORD
---@param arg integer
---@param a2 number
---@param a3 number
function Cmd.SET_COLL_OBJ_RUN_TO_COORD(arg, a2, a3) end

-- ADD_PEDS_IN_AREA_TO_COLL
---@param arg number
---@param a2 number
---@param a3 number
---@return integer
function Cmd.ADD_PEDS_IN_AREA_TO_COLL(arg, a2, a3) end

-- ADD_PEDS_IN_VEHICLE_TO_COLL
---@param arg integer
---@return integer
function Cmd.ADD_PEDS_IN_VEHICLE_TO_COLL(arg) end

-- CLEAR_COLL
---@param arg integer
function Cmd.CLEAR_COLL(arg) end

-- IS_COLL_IN_CARS
---@param arg integer
---@return boolean
function Cmd.IS_COLL_IN_CARS(arg) end

-- LOCATE_COLL_ANY_MEANS_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_COLL_ANY_MEANS_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_COLL_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_COLL_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_COLL_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_COLL_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_COLL_ANY_MEANS_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_COLL_ANY_MEANS_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_COLL_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_COLL_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_STOPPED_COLL_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_STOPPED_COLL_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_COLL_ANY_MEANS_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_ANY_MEANS_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_COLL_ON_FOOT_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_ON_FOOT_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_COLL_IN_CAR_CHAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_IN_CAR_CHAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_COLL_ANY_MEANS_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_ANY_MEANS_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_COLL_ON_FOOT_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_ON_FOOT_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_COLL_IN_CAR_CAR_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_IN_CAR_CAR_2D(arg, a2, a3, a4, a5) end

-- LOCATE_COLL_ANY_MEANS_PLAYER_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_ANY_MEANS_PLAYER_2D(arg, a2, a3, a4, a5) end

-- LOCATE_COLL_ON_FOOT_PLAYER_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_ON_FOOT_PLAYER_2D(arg, a2, a3, a4, a5) end

-- LOCATE_COLL_IN_CAR_PLAYER_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_COLL_IN_CAR_PLAYER_2D(arg, a2, a3, a4, a5) end

-- IS_COLL_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_COLL_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_COLL_IN_AREA_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_COLL_IN_AREA_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- IS_COLL_IN_AREA_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_COLL_IN_AREA_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- IS_COLL_STOPPED_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_COLL_STOPPED_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_COLL_STOPPED_IN_AREA_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_COLL_STOPPED_IN_AREA_ON_FOOT_2D(arg, a2, a3, a4, a5, a6) end

-- IS_COLL_STOPPED_IN_AREA_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_COLL_STOPPED_IN_AREA_IN_CAR_2D(arg, a2, a3, a4, a5, a6) end

-- GET_NUMBER_OF_PEDS_IN_COLL
---@param arg integer
---@return integer
function Cmd.GET_NUMBER_OF_PEDS_IN_COLL(arg) end

-- SET_CHAR_HEED_THREATS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_HEED_THREATS(arg, a2) end

-- SET_PLAYER_HEED_THREATS
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_HEED_THREATS(arg, a2) end

-- GET_CONTROLLER_MODE
---@return integer
function Cmd.GET_CONTROLLER_MODE() end

-- SET_CAN_RESPRAY_CAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CAN_RESPRAY_CAR(arg, a2) end

-- IS_TAXI
---@param arg integer
---@return boolean
function Cmd.IS_TAXI(arg) end

-- UNLOAD_SPECIAL_CHARACTER
---@param arg integer
function Cmd.UNLOAD_SPECIAL_CHARACTER(arg) end

-- RESET_NUM_OF_MODELS_KILLED_BY_PLAYER
function Cmd.RESET_NUM_OF_MODELS_KILLED_BY_PLAYER() end

-- GET_NUM_OF_MODELS_KILLED_BY_PLAYER
---@param arg integer
---@return integer
function Cmd.GET_NUM_OF_MODELS_KILLED_BY_PLAYER(arg) end

-- ACTIVATE_GARAGE
---@param arg integer
function Cmd.ACTIVATE_GARAGE(arg) end

-- SWITCH_TAXI_TIMER
---@param arg integer
function Cmd.SWITCH_TAXI_TIMER(arg) end

-- CREATE_OBJECT_NO_OFFSET
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@return integer
function Cmd.CREATE_OBJECT_NO_OFFSET(arg, a2, a3, a4) end

-- IS_BOAT
---@param arg integer
---@return boolean
function Cmd.IS_BOAT(arg) end

-- SET_CHAR_OBJ_GOTO_AREA_ANY_MEANS
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.SET_CHAR_OBJ_GOTO_AREA_ANY_MEANS(arg, a2, a3, a4, a5) end

-- SET_COLL_OBJ_GOTO_AREA_ANY_MEANS
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.SET_COLL_OBJ_GOTO_AREA_ANY_MEANS(arg, a2, a3, a4, a5) end

-- IS_PLAYER_STOPPED
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED(arg) end

-- IS_CHAR_STOPPED
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_STOPPED(arg) end

-- MESSAGE_WAIT
---@param arg integer
---@param a2 integer
function Cmd.MESSAGE_WAIT(arg, a2) end

-- ADD_PARTICLE_EFFECT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
function Cmd.ADD_PARTICLE_EFFECT(arg, a2, a3, a4, a5) end

-- SWITCH_WIDESCREEN
---@param arg integer
function Cmd.SWITCH_WIDESCREEN(arg) end

-- ADD_SPRITE_BLIP_FOR_CAR
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.ADD_SPRITE_BLIP_FOR_CAR(arg, a2) end

-- ADD_SPRITE_BLIP_FOR_CHAR
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.ADD_SPRITE_BLIP_FOR_CHAR(arg, a2) end

-- ADD_SPRITE_BLIP_FOR_OBJECT
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.ADD_SPRITE_BLIP_FOR_OBJECT(arg, a2) end

-- ADD_SPRITE_BLIP_FOR_CONTACT_POINT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return integer
function Cmd.ADD_SPRITE_BLIP_FOR_CONTACT_POINT(arg, a2, a3, a4) end

-- ADD_SPRITE_BLIP_FOR_COORD
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return integer
function Cmd.ADD_SPRITE_BLIP_FOR_COORD(arg, a2, a3, a4) end

-- SET_CHAR_ONLY_DAMAGED_BY_PLAYER
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_ONLY_DAMAGED_BY_PLAYER(arg, a2) end

-- SET_CAR_ONLY_DAMAGED_BY_PLAYER
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_ONLY_DAMAGED_BY_PLAYER(arg, a2) end

-- SET_CHAR_PROOFS
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.SET_CHAR_PROOFS(arg, a2, a3, a4, a5, a6) end

-- SET_CAR_PROOFS
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.SET_CAR_PROOFS(arg, a2, a3, a4, a5, a6) end

-- IS_PLAYER_IN_ANGLED_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANGLED_AREA_2D(arg, a2, a3, a4, a5, a6, a7) end

-- IS_PLAYER_IN_ANGLED_AREA_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANGLED_AREA_ON_FOOT_2D(arg, a2, a3, a4, a5, a6, a7) end

-- IS_PLAYER_IN_ANGLED_AREA_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANGLED_AREA_IN_CAR_2D(arg, a2, a3, a4, a5, a6, a7) end

-- IS_PLAYER_STOPPED_IN_ANGLED_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_ANGLED_AREA_2D(arg, a2, a3, a4, a5, a6, a7) end

-- IS_PLAYER_STOPPED_IN_ANGLED_AREA_ON_FOOT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_ANGLED_AREA_ON_FOOT_2D(arg, a2, a3, a4, a5, a6, a7) end

-- IS_PLAYER_STOPPED_IN_ANGLED_AREA_IN_CAR_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_ANGLED_AREA_IN_CAR_2D(arg, a2, a3, a4, a5, a6, a7) end

-- IS_PLAYER_IN_ANGLED_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANGLED_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- IS_PLAYER_IN_ANGLED_AREA_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANGLED_AREA_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- IS_PLAYER_IN_ANGLED_AREA_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANGLED_AREA_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- IS_PLAYER_STOPPED_IN_ANGLED_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_ANGLED_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- IS_PLAYER_STOPPED_IN_ANGLED_AREA_ON_FOOT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_ANGLED_AREA_ON_FOOT_3D(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- IS_PLAYER_STOPPED_IN_ANGLED_AREA_IN_CAR_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@return boolean
function Cmd.IS_PLAYER_STOPPED_IN_ANGLED_AREA_IN_CAR_3D(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- DEACTIVATE_GARAGE
---@param arg integer
function Cmd.DEACTIVATE_GARAGE(arg) end

-- GET_NUMBER_OF_CARS_COLLECTED_BY_GARAGE
---@param arg integer
---@return integer
function Cmd.GET_NUMBER_OF_CARS_COLLECTED_BY_GARAGE(arg) end

-- HAS_CAR_BEEN_TAKEN_TO_GARAGE
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CAR_BEEN_TAKEN_TO_GARAGE(arg, a2) end

-- SET_SWAT_REQUIRED
---@param arg integer
function Cmd.SET_SWAT_REQUIRED(arg) end

-- SET_FBI_REQUIRED
---@param arg integer
function Cmd.SET_FBI_REQUIRED(arg) end

-- SET_ARMY_REQUIRED
---@param arg integer
function Cmd.SET_ARMY_REQUIRED(arg) end

-- IS_CAR_IN_WATER
---@param arg integer
---@return boolean
function Cmd.IS_CAR_IN_WATER(arg) end

-- GET_CLOSEST_CHAR_NODE
---@param arg number
---@param a2 number
---@param a3 number
---@return number
---@return number
---@return number
function Cmd.GET_CLOSEST_CHAR_NODE(arg, a2, a3) end

-- GET_CLOSEST_CAR_NODE
---@param arg number
---@param a2 number
---@param a3 number
---@return number
---@return number
---@return number
function Cmd.GET_CLOSEST_CAR_NODE(arg, a2, a3) end

-- CAR_GOTO_COORDINATES_ACCURATE
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.CAR_GOTO_COORDINATES_ACCURATE(arg, a2, a3, a4) end

-- START_PACMAN_RACE
---@param arg integer
function Cmd.START_PACMAN_RACE(arg) end

-- START_PACMAN_RECORD
function Cmd.START_PACMAN_RECORD() end

-- GET_NUMBER_OF_POWER_PILLS_EATEN
---@return integer
function Cmd.GET_NUMBER_OF_POWER_PILLS_EATEN() end

-- CLEAR_PACMAN
function Cmd.CLEAR_PACMAN() end

-- START_PACMAN_SCRAMBLE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
function Cmd.START_PACMAN_SCRAMBLE(arg, a2, a3, a4, a5) end

-- GET_NUMBER_OF_POWER_PILLS_CARRIED
---@return integer
function Cmd.GET_NUMBER_OF_POWER_PILLS_CARRIED() end

-- CLEAR_NUMBER_OF_POWER_PILLS_CARRIED
function Cmd.CLEAR_NUMBER_OF_POWER_PILLS_CARRIED() end

-- IS_CAR_ON_SCREEN
---@param arg integer
---@return boolean
function Cmd.IS_CAR_ON_SCREEN(arg) end

-- IS_CHAR_ON_SCREEN
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_ON_SCREEN(arg) end

-- IS_OBJECT_ON_SCREEN
---@param arg integer
---@return boolean
function Cmd.IS_OBJECT_ON_SCREEN(arg) end

-- GOSUB_FILE
function Cmd.GOSUB_FILE() end

-- GET_GROUND_Z_FOR_3D_COORD
---@param arg number
---@param a2 number
---@param a3 number
---@return number
function Cmd.GET_GROUND_Z_FOR_3D_COORD(arg, a2, a3) end

-- START_SCRIPT_FIRE
---@param arg number
---@param a2 number
---@param a3 number
---@return integer
function Cmd.START_SCRIPT_FIRE(arg, a2, a3) end

-- IS_SCRIPT_FIRE_EXTINGUISHED
---@param arg integer
---@return boolean
function Cmd.IS_SCRIPT_FIRE_EXTINGUISHED(arg) end

-- REMOVE_SCRIPT_FIRE
---@param arg integer
function Cmd.REMOVE_SCRIPT_FIRE(arg) end

-- SET_COMEDY_CONTROLS
---@param arg integer
---@param a2 integer
function Cmd.SET_COMEDY_CONTROLS(arg, a2) end

-- BOAT_GOTO_COORDS
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.BOAT_GOTO_COORDS(arg, a2, a3, a4) end

-- BOAT_STOP
---@param arg integer
function Cmd.BOAT_STOP(arg) end

-- IS_PLAYER_SHOOTING_IN_AREA
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_PLAYER_SHOOTING_IN_AREA(arg, a2, a3, a4, a5, a6) end

-- IS_CHAR_SHOOTING_IN_AREA
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_CHAR_SHOOTING_IN_AREA(arg, a2, a3, a4, a5, a6) end

-- IS_CURRENT_PLAYER_WEAPON
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CURRENT_PLAYER_WEAPON(arg, a2) end

-- IS_CURRENT_CHAR_WEAPON
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CURRENT_CHAR_WEAPON(arg, a2) end

-- CLEAR_NUMBER_OF_POWER_PILLS_EATEN
function Cmd.CLEAR_NUMBER_OF_POWER_PILLS_EATEN() end

-- ADD_POWER_PILL
---@param arg number
---@param a2 number
---@param a3 number
function Cmd.ADD_POWER_PILL(arg, a2, a3) end

-- SET_BOAT_CRUISE_SPEED
---@param arg integer
---@param a2 number
function Cmd.SET_BOAT_CRUISE_SPEED(arg, a2) end

-- GET_RANDOM_CHAR_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@return integer
function Cmd.GET_RANDOM_CHAR_IN_AREA(arg, a2, a3, a4, a5, a6, a7) end

-- GET_RANDOM_CHAR_IN_ZONE
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@return integer
function Cmd.GET_RANDOM_CHAR_IN_ZONE(arg, a2, a3, a4) end

-- IS_PLAYER_IN_TAXI
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_IN_TAXI(arg) end

-- IS_PLAYER_SHOOTING
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_SHOOTING(arg) end

-- IS_CHAR_SHOOTING
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_SHOOTING(arg) end

-- CREATE_MONEY_PICKUP
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return integer
function Cmd.CREATE_MONEY_PICKUP(arg, a2, a3, a4) end

-- SET_CHAR_ACCURACY
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_ACCURACY(arg, a2) end

-- GET_CAR_SPEED
---@param arg integer
---@return number
function Cmd.GET_CAR_SPEED(arg) end

-- LOAD_CUTSCENE
---@param arg string
function Cmd.LOAD_CUTSCENE(arg) end

-- CREATE_CUTSCENE_OBJECT
---@param arg integer
---@return integer
function Cmd.CREATE_CUTSCENE_OBJECT(arg) end

-- SET_CUTSCENE_ANIM
---@param arg integer
---@param a2 string
function Cmd.SET_CUTSCENE_ANIM(arg, a2) end

-- START_CUTSCENE
function Cmd.START_CUTSCENE() end

-- GET_CUTSCENE_TIME
---@return integer
function Cmd.GET_CUTSCENE_TIME() end

-- HAS_CUTSCENE_FINISHED
function Cmd.HAS_CUTSCENE_FINISHED() end

-- CLEAR_CUTSCENE
function Cmd.CLEAR_CUTSCENE() end

-- RESTORE_CAMERA_JUMPCUT
function Cmd.RESTORE_CAMERA_JUMPCUT() end

-- CREATE_COLLECTABLE1
---@param arg number
---@param a2 number
---@param a3 number
function Cmd.CREATE_COLLECTABLE1(arg, a2, a3) end

-- SET_COLLECTABLE1_TOTAL
---@param arg integer
function Cmd.SET_COLLECTABLE1_TOTAL(arg) end

-- IS_PROJECTILE_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@return boolean
function Cmd.IS_PROJECTILE_IN_AREA(arg, a2, a3, a4, a5, a6) end

-- DESTROY_PROJECTILES_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.DESTROY_PROJECTILES_IN_AREA(arg, a2, a3, a4, a5, a6) end

-- DROP_MINE
---@param arg number
---@param a2 number
---@param a3 number
function Cmd.DROP_MINE(arg, a2, a3) end

-- DROP_NAUTICAL_MINE
---@param arg number
---@param a2 number
---@param a3 number
function Cmd.DROP_NAUTICAL_MINE(arg, a2, a3) end

-- IS_CHAR_MODEL
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_MODEL(arg, a2) end

-- LOAD_SPECIAL_MODEL
---@param arg integer
---@param a2 string
function Cmd.LOAD_SPECIAL_MODEL(arg, a2) end

-- CREATE_CUTSCENE_HEAD
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.CREATE_CUTSCENE_HEAD(arg, a2) end

-- SET_CUTSCENE_HEAD_ANIM
---@param arg integer
---@param a2 string
function Cmd.SET_CUTSCENE_HEAD_ANIM(arg, a2) end

-- SIN
---@param arg number
---@return number
function Cmd.SIN(arg) end

-- COS
---@param arg number
---@return number
function Cmd.COS(arg) end

-- GET_CAR_FORWARD_X
---@param arg integer
---@return number
function Cmd.GET_CAR_FORWARD_X(arg) end

-- GET_CAR_FORWARD_Y
---@param arg integer
---@return number
function Cmd.GET_CAR_FORWARD_Y(arg) end

-- CHANGE_GARAGE_TYPE
---@param arg integer
---@param a2 integer
function Cmd.CHANGE_GARAGE_TYPE(arg, a2) end

-- ACTIVATE_CRUSHER_CRANE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 number
---@param a10 number
function Cmd.ACTIVATE_CRUSHER_CRANE(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10) end

-- PRINT_WITH_2_NUMBERS
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
function Cmd.PRINT_WITH_2_NUMBERS(arg, a2, a3, a4, a5) end

-- PRINT_WITH_2_NUMBERS_NOW
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
function Cmd.PRINT_WITH_2_NUMBERS_NOW(arg, a2, a3, a4, a5) end

-- PRINT_WITH_2_NUMBERS_SOON
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
function Cmd.PRINT_WITH_2_NUMBERS_SOON(arg, a2, a3, a4, a5) end

-- PRINT_WITH_3_NUMBERS
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.PRINT_WITH_3_NUMBERS(arg, a2, a3, a4, a5, a6) end

-- PRINT_WITH_3_NUMBERS_NOW
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.PRINT_WITH_3_NUMBERS_NOW(arg, a2, a3, a4, a5, a6) end

-- PRINT_WITH_3_NUMBERS_SOON
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.PRINT_WITH_3_NUMBERS_SOON(arg, a2, a3, a4, a5, a6) end

-- PRINT_WITH_4_NUMBERS
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
function Cmd.PRINT_WITH_4_NUMBERS(arg, a2, a3, a4, a5, a6, a7) end

-- PRINT_WITH_4_NUMBERS_NOW
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
function Cmd.PRINT_WITH_4_NUMBERS_NOW(arg, a2, a3, a4, a5, a6, a7) end

-- PRINT_WITH_4_NUMBERS_SOON
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
function Cmd.PRINT_WITH_4_NUMBERS_SOON(arg, a2, a3, a4, a5, a6, a7) end

-- PRINT_WITH_5_NUMBERS
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
function Cmd.PRINT_WITH_5_NUMBERS(arg, a2, a3, a4, a5, a6, a7, a8) end

-- PRINT_WITH_5_NUMBERS_NOW
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
function Cmd.PRINT_WITH_5_NUMBERS_NOW(arg, a2, a3, a4, a5, a6, a7, a8) end

-- PRINT_WITH_5_NUMBERS_SOON
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
function Cmd.PRINT_WITH_5_NUMBERS_SOON(arg, a2, a3, a4, a5, a6, a7, a8) end

-- PRINT_WITH_6_NUMBERS
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.PRINT_WITH_6_NUMBERS(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- PRINT_WITH_6_NUMBERS_NOW
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.PRINT_WITH_6_NUMBERS_NOW(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- PRINT_WITH_6_NUMBERS_SOON
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.PRINT_WITH_6_NUMBERS_SOON(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- SET_CHAR_OBJ_FOLLOW_CHAR_IN_FORMATION
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHAR_OBJ_FOLLOW_CHAR_IN_FORMATION(arg, a2, a3) end

-- PLAYER_MADE_PROGRESS
---@param arg integer
function Cmd.PLAYER_MADE_PROGRESS(arg) end

-- SET_PROGRESS_TOTAL
---@param arg integer
function Cmd.SET_PROGRESS_TOTAL(arg) end

-- REGISTER_JUMP_DISTANCE
---@param arg number
function Cmd.REGISTER_JUMP_DISTANCE(arg) end

-- REGISTER_JUMP_HEIGHT
---@param arg number
function Cmd.REGISTER_JUMP_HEIGHT(arg) end

-- REGISTER_JUMP_FLIPS
---@param arg integer
function Cmd.REGISTER_JUMP_FLIPS(arg) end

-- REGISTER_JUMP_SPINS
---@param arg integer
function Cmd.REGISTER_JUMP_SPINS(arg) end

-- REGISTER_JUMP_STUNT
---@param arg integer
function Cmd.REGISTER_JUMP_STUNT(arg) end

-- REGISTER_UNIQUE_JUMP_FOUND
function Cmd.REGISTER_UNIQUE_JUMP_FOUND() end

-- SET_UNIQUE_JUMPS_TOTAL
---@param arg integer
function Cmd.SET_UNIQUE_JUMPS_TOTAL(arg) end

-- REGISTER_PASSENGER_DROPPED_OFF_TAXI
function Cmd.REGISTER_PASSENGER_DROPPED_OFF_TAXI() end

-- REGISTER_MONEY_MADE_TAXI
---@param arg integer
function Cmd.REGISTER_MONEY_MADE_TAXI(arg) end

-- REGISTER_MISSION_GIVEN
function Cmd.REGISTER_MISSION_GIVEN() end

-- REGISTER_MISSION_PASSED
---@param arg string
function Cmd.REGISTER_MISSION_PASSED(arg) end

-- SET_CHAR_RUNNING
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_RUNNING(arg, a2) end

-- REMOVE_ALL_SCRIPT_FIRES
function Cmd.REMOVE_ALL_SCRIPT_FIRES() end

-- IS_FIRST_CAR_COLOUR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_FIRST_CAR_COLOUR(arg, a2) end

-- IS_SECOND_CAR_COLOUR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_SECOND_CAR_COLOUR(arg, a2) end

-- HAS_CHAR_BEEN_DAMAGED_BY_WEAPON
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CHAR_BEEN_DAMAGED_BY_WEAPON(arg, a2) end

-- HAS_CAR_BEEN_DAMAGED_BY_WEAPON
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CAR_BEEN_DAMAGED_BY_WEAPON(arg, a2) end

-- IS_CHAR_IN_CHARS_GROUP
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_IN_CHARS_GROUP(arg, a2) end

-- IS_CHAR_IN_PLAYERS_GROUP
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_IN_PLAYERS_GROUP(arg, a2) end

-- EXPLODE_CHAR_HEAD
---@param arg integer
function Cmd.EXPLODE_CHAR_HEAD(arg) end

-- EXPLODE_PLAYER_HEAD
---@param arg integer
function Cmd.EXPLODE_PLAYER_HEAD(arg) end

-- ANCHOR_BOAT
---@param arg integer
---@param a2 integer
function Cmd.ANCHOR_BOAT(arg, a2) end

-- SET_ZONE_GROUP
---@param arg string
---@param a2 integer
---@param a3 integer
function Cmd.SET_ZONE_GROUP(arg, a2, a3) end

-- START_CAR_FIRE
---@param arg integer
---@return integer
function Cmd.START_CAR_FIRE(arg) end

-- START_CHAR_FIRE
---@param arg integer
---@return integer
function Cmd.START_CHAR_FIRE(arg) end

-- GET_RANDOM_CAR_OF_TYPE_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@return integer
function Cmd.GET_RANDOM_CAR_OF_TYPE_IN_AREA(arg, a2, a3, a4, a5) end

-- GET_RANDOM_CAR_OF_TYPE_IN_ZONE
---@param arg string
---@param a2 integer
---@return integer
function Cmd.GET_RANDOM_CAR_OF_TYPE_IN_ZONE(arg, a2) end

-- HAS_RESPRAY_HAPPENED
---@param arg integer
function Cmd.HAS_RESPRAY_HAPPENED(arg) end

-- SET_CAMERA_ZOOM
---@param arg integer
function Cmd.SET_CAMERA_ZOOM(arg) end

-- CREATE_PICKUP_WITH_AMMO
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 number
---@param a5 number
---@param a6 number
---@return integer
function Cmd.CREATE_PICKUP_WITH_AMMO(arg, a2, a3, a4, a5, a6) end

-- SET_CAR_RAM_CAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_RAM_CAR(arg, a2) end

-- SET_CAR_BLOCK_CAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_BLOCK_CAR(arg, a2) end

-- SET_CHAR_OBJ_CATCH_TRAIN
---@param arg integer
function Cmd.SET_CHAR_OBJ_CATCH_TRAIN(arg) end

-- SET_COLL_OBJ_CATCH_TRAIN
---@param arg integer
function Cmd.SET_COLL_OBJ_CATCH_TRAIN(arg) end

-- SET_PLAYER_NEVER_GETS_TIRED
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_NEVER_GETS_TIRED(arg, a2) end

-- SET_PLAYER_FAST_RELOAD
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_FAST_RELOAD(arg, a2) end

-- SET_CHAR_BLEEDING
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_BLEEDING(arg, a2) end

-- SET_CAR_FUNNY_SUSPENSION
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_FUNNY_SUSPENSION(arg, a2) end

-- SET_CAR_BIG_WHEELS
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_BIG_WHEELS(arg, a2) end

-- SET_FREE_RESPRAYS
---@param arg integer
function Cmd.SET_FREE_RESPRAYS(arg) end

-- SET_PLAYER_VISIBLE
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_VISIBLE(arg, a2) end

-- SET_CHAR_VISIBLE
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_VISIBLE(arg, a2) end

-- SET_CAR_VISIBLE
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_VISIBLE(arg, a2) end

-- IS_AREA_OCCUPIED
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@param a8 integer
---@param a9 integer
---@param a10 integer
---@param a11 integer
---@return boolean
function Cmd.IS_AREA_OCCUPIED(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11) end

-- START_DRUG_RUN
function Cmd.START_DRUG_RUN() end

-- HAS_DRUG_RUN_BEEN_COMPLETED
---@return boolean
function Cmd.HAS_DRUG_RUN_BEEN_COMPLETED() end

-- HAS_DRUG_PLANE_BEEN_SHOT_DOWN
---@return boolean
function Cmd.HAS_DRUG_PLANE_BEEN_SHOT_DOWN() end

-- SAVE_PLAYER_FROM_FIRES
---@param arg integer
function Cmd.SAVE_PLAYER_FROM_FIRES(arg) end

-- DISPLAY_TEXT
---@param arg number
---@param a2 number
---@param a3 string
function Cmd.DISPLAY_TEXT(arg, a2, a3) end

-- SET_TEXT_SCALE
---@param arg number
---@param a2 number
function Cmd.SET_TEXT_SCALE(arg, a2) end

-- SET_TEXT_COLOUR
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 integer
function Cmd.SET_TEXT_COLOUR(arg, a2, a3, a4) end

-- SET_TEXT_JUSTIFY
---@param arg integer
function Cmd.SET_TEXT_JUSTIFY(arg) end

-- SET_TEXT_CENTRE
---@param arg integer
function Cmd.SET_TEXT_CENTRE(arg) end

-- SET_TEXT_WRAPX
---@param arg number
function Cmd.SET_TEXT_WRAPX(arg) end

-- SET_TEXT_CENTRE_SIZE
---@param arg number
function Cmd.SET_TEXT_CENTRE_SIZE(arg) end

-- SET_TEXT_BACKGROUND
---@param arg integer
function Cmd.SET_TEXT_BACKGROUND(arg) end

-- SET_TEXT_BACKGROUND_COLOUR
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 integer
function Cmd.SET_TEXT_BACKGROUND_COLOUR(arg, a2, a3, a4) end

-- SET_TEXT_BACKGROUND_ONLY_TEXT
---@param arg integer
function Cmd.SET_TEXT_BACKGROUND_ONLY_TEXT(arg) end

-- SET_TEXT_PROPORTIONAL
---@param arg integer
function Cmd.SET_TEXT_PROPORTIONAL(arg) end

-- SET_TEXT_FONT
---@param arg integer
function Cmd.SET_TEXT_FONT(arg) end

-- INDUSTRIAL_PASSED
function Cmd.INDUSTRIAL_PASSED() end

-- COMMERCIAL_PASSED
function Cmd.COMMERCIAL_PASSED() end

-- SUBURBAN_PASSED
function Cmd.SUBURBAN_PASSED() end

-- ROTATE_OBJECT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 integer
---@return boolean
function Cmd.ROTATE_OBJECT(arg, a2, a3, a4) end

-- SLIDE_OBJECT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.SLIDE_OBJECT(arg, a2, a3, a4, a5, a6, a7, a8) end

-- REMOVE_CHAR_ELEGANTLY
---@param arg integer
function Cmd.REMOVE_CHAR_ELEGANTLY(arg) end

-- SET_CHAR_STAY_IN_SAME_PLACE
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_STAY_IN_SAME_PLACE(arg, a2) end

-- IS_NASTY_GAME
---@return boolean
function Cmd.IS_NASTY_GAME() end

-- UNDRESS_CHAR
---@param arg integer
---@param a2 string
function Cmd.UNDRESS_CHAR(arg, a2) end

-- DRESS_CHAR
---@param arg integer
function Cmd.DRESS_CHAR(arg) end

-- START_CHASE_SCENE
---@param arg number
function Cmd.START_CHASE_SCENE(arg) end

-- STOP_CHASE_SCENE
function Cmd.STOP_CHASE_SCENE() end

-- IS_EXPLOSION_IN_AREA
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@return boolean
function Cmd.IS_EXPLOSION_IN_AREA(arg, a2, a3, a4, a5, a6, a7) end

-- IS_EXPLOSION_IN_ZONE
---@param arg integer
---@param a2 string
---@return boolean
function Cmd.IS_EXPLOSION_IN_ZONE(arg, a2) end

-- START_DRUG_DROP_OFF
function Cmd.START_DRUG_DROP_OFF() end

-- HAS_DROP_OFF_PLANE_BEEN_SHOT_DOWN
---@return boolean
function Cmd.HAS_DROP_OFF_PLANE_BEEN_SHOT_DOWN() end

-- FIND_DROP_OFF_PLANE_COORDINATES
---@return number
---@return number
---@return number
function Cmd.FIND_DROP_OFF_PLANE_COORDINATES() end

-- CREATE_FLOATING_PACKAGE
---@param arg number
---@param a2 number
---@param a3 number
---@return integer
function Cmd.CREATE_FLOATING_PACKAGE(arg, a2, a3) end

-- PLACE_OBJECT_RELATIVE_TO_CAR
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.PLACE_OBJECT_RELATIVE_TO_CAR(arg, a2, a3, a4, a5) end

-- MAKE_OBJECT_TARGETTABLE
---@param arg integer
function Cmd.MAKE_OBJECT_TARGETTABLE(arg) end

-- ADD_ARMOUR_TO_PLAYER
---@param arg integer
---@param a2 integer
function Cmd.ADD_ARMOUR_TO_PLAYER(arg, a2) end

-- ADD_ARMOUR_TO_CHAR
---@param arg integer
---@param a2 integer
function Cmd.ADD_ARMOUR_TO_CHAR(arg, a2) end

-- OPEN_GARAGE
---@param arg integer
function Cmd.OPEN_GARAGE(arg) end

-- CLOSE_GARAGE
---@param arg integer
function Cmd.CLOSE_GARAGE(arg) end

-- WARP_CHAR_FROM_CAR_TO_COORD
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.WARP_CHAR_FROM_CAR_TO_COORD(arg, a2, a3, a4) end

-- SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
function Cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(arg, a2, a3, a4, a5, a6) end

-- HAS_CHAR_SPOTTED_CHAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CHAR_SPOTTED_CHAR(arg, a2) end

-- SET_CHAR_OBJ_HAIL_TAXI
---@param arg integer
function Cmd.SET_CHAR_OBJ_HAIL_TAXI(arg) end

-- HAS_OBJECT_BEEN_DAMAGED
---@param arg integer
---@return boolean
function Cmd.HAS_OBJECT_BEEN_DAMAGED(arg) end

-- START_KILL_FRENZY_HEADSHOT
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.START_KILL_FRENZY_HEADSHOT(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- ACTIVATE_MILITARY_CRANE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 number
---@param a10 number
function Cmd.ACTIVATE_MILITARY_CRANE(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10) end

-- WARP_PLAYER_INTO_CAR
---@param arg integer
---@param a2 integer
function Cmd.WARP_PLAYER_INTO_CAR(arg, a2) end

-- WARP_CHAR_INTO_CAR
---@param arg integer
---@param a2 integer
function Cmd.WARP_CHAR_INTO_CAR(arg, a2) end

-- SWITCH_CAR_RADIO
---@param arg integer
function Cmd.SWITCH_CAR_RADIO(arg) end

-- SET_AUDIO_STREAM
---@param arg integer
function Cmd.SET_AUDIO_STREAM(arg) end

-- PRINT_WITH_2_NUMBERS_BIG
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
function Cmd.PRINT_WITH_2_NUMBERS_BIG(arg, a2, a3, a4, a5) end

-- PRINT_WITH_3_NUMBERS_BIG
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.PRINT_WITH_3_NUMBERS_BIG(arg, a2, a3, a4, a5, a6) end

-- PRINT_WITH_4_NUMBERS_BIG
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
function Cmd.PRINT_WITH_4_NUMBERS_BIG(arg, a2, a3, a4, a5, a6, a7) end

-- PRINT_WITH_5_NUMBERS_BIG
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
function Cmd.PRINT_WITH_5_NUMBERS_BIG(arg, a2, a3, a4, a5, a6, a7, a8) end

-- PRINT_WITH_6_NUMBERS_BIG
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.PRINT_WITH_6_NUMBERS_BIG(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- SET_CHAR_WAIT_STATE
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHAR_WAIT_STATE(arg, a2, a3) end

-- SET_CAMERA_BEHIND_PLAYER
function Cmd.SET_CAMERA_BEHIND_PLAYER() end

-- SET_MOTION_BLUR
---@param arg integer
function Cmd.SET_MOTION_BLUR(arg) end

-- PRINT_STRING_IN_STRING
---@param arg string
---@param a2 string
---@param a3 integer
---@param a4 integer
function Cmd.PRINT_STRING_IN_STRING(arg, a2, a3, a4) end

-- CREATE_RANDOM_CHAR
---@param arg number
---@param a2 number
---@param a3 number
---@return integer
function Cmd.CREATE_RANDOM_CHAR(arg, a2, a3) end

-- SET_CHAR_OBJ_STEAL_ANY_CAR
---@param arg integer
function Cmd.SET_CHAR_OBJ_STEAL_ANY_CAR(arg) end

-- SET_2_REPEATED_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
function Cmd.SET_2_REPEATED_PHONE_MESSAGES(arg, a2, a3) end

-- SET_2_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
function Cmd.SET_2_PHONE_MESSAGES(arg, a2, a3) end

-- SET_3_REPEATED_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
---@param a4 string
function Cmd.SET_3_REPEATED_PHONE_MESSAGES(arg, a2, a3, a4) end

-- SET_3_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
---@param a4 string
function Cmd.SET_3_PHONE_MESSAGES(arg, a2, a3, a4) end

-- SET_4_REPEATED_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
---@param a4 string
---@param a5 string
function Cmd.SET_4_REPEATED_PHONE_MESSAGES(arg, a2, a3, a4, a5) end

-- SET_4_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
---@param a4 string
---@param a5 string
function Cmd.SET_4_PHONE_MESSAGES(arg, a2, a3, a4, a5) end

-- IS_SNIPER_BULLET_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@return boolean
function Cmd.IS_SNIPER_BULLET_IN_AREA(arg, a2, a3, a4, a5, a6) end

-- GIVE_PLAYER_DETONATOR
function Cmd.GIVE_PLAYER_DETONATOR() end

-- SET_COLL_OBJ_STEAL_ANY_CAR
---@param arg integer
function Cmd.SET_COLL_OBJ_STEAL_ANY_CAR(arg) end

-- SET_OBJECT_VELOCITY
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_OBJECT_VELOCITY(arg, a2, a3, a4) end

-- SET_OBJECT_COLLISION
---@param arg integer
---@param a2 integer
function Cmd.SET_OBJECT_COLLISION(arg, a2) end

-- IS_ICECREAM_JINGLE_ON
---@param arg integer
---@return boolean
function Cmd.IS_ICECREAM_JINGLE_ON(arg) end

-- PRINT_STRING_IN_STRING_NOW
---@param arg string
---@param a2 string
---@param a3 integer
---@param a4 integer
function Cmd.PRINT_STRING_IN_STRING_NOW(arg, a2, a3, a4) end

-- PRINT_STRING_IN_STRING_SOON
---@param arg string
---@param a2 string
---@param a3 integer
---@param a4 integer
function Cmd.PRINT_STRING_IN_STRING_SOON(arg, a2, a3, a4) end

-- SET_5_REPEATED_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
---@param a4 string
---@param a5 string
---@param a6 string
function Cmd.SET_5_REPEATED_PHONE_MESSAGES(arg, a2, a3, a4, a5, a6) end

-- SET_5_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
---@param a4 string
---@param a5 string
---@param a6 string
function Cmd.SET_5_PHONE_MESSAGES(arg, a2, a3, a4, a5, a6) end

-- SET_6_REPEATED_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
---@param a4 string
---@param a5 string
---@param a6 string
---@param a7 string
function Cmd.SET_6_REPEATED_PHONE_MESSAGES(arg, a2, a3, a4, a5, a6, a7) end

-- SET_6_PHONE_MESSAGES
---@param arg integer
---@param a2 string
---@param a3 string
---@param a4 string
---@param a5 string
---@param a6 string
---@param a7 string
function Cmd.SET_6_PHONE_MESSAGES(arg, a2, a3, a4, a5, a6, a7) end

-- IS_POINT_OBSCURED_BY_A_MISSION_ENTITY
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@return boolean
function Cmd.IS_POINT_OBSCURED_BY_A_MISSION_ENTITY(arg, a2, a3, a4, a5, a6) end

-- LOAD_ALL_MODELS_NOW
function Cmd.LOAD_ALL_MODELS_NOW() end

-- ADD_TO_OBJECT_VELOCITY
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.ADD_TO_OBJECT_VELOCITY(arg, a2, a3, a4) end

-- DRAW_SPRITE
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.DRAW_SPRITE(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- DRAW_RECT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
function Cmd.DRAW_RECT(arg, a2, a3, a4, a5, a6, a7, a8) end

-- LOAD_SPRITE
---@param arg integer
---@param a2 string
function Cmd.LOAD_SPRITE(arg, a2) end

-- LOAD_TEXTURE_DICTIONARY
---@param arg string
function Cmd.LOAD_TEXTURE_DICTIONARY(arg) end

-- REMOVE_TEXTURE_DICTIONARY
function Cmd.REMOVE_TEXTURE_DICTIONARY() end

-- SET_OBJECT_DYNAMIC
---@param arg integer
---@param a2 integer
function Cmd.SET_OBJECT_DYNAMIC(arg, a2) end

-- SET_CHAR_ANIM_SPEED
---@param arg integer
---@param a2 number
function Cmd.SET_CHAR_ANIM_SPEED(arg, a2) end

-- PLAY_MISSION_PASSED_TUNE
---@param arg integer
function Cmd.PLAY_MISSION_PASSED_TUNE(arg) end

-- CLEAR_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
function Cmd.CLEAR_AREA(arg, a2, a3, a4, a5) end

-- FREEZE_ONSCREEN_TIMER
---@param arg integer
function Cmd.FREEZE_ONSCREEN_TIMER(arg) end

-- SWITCH_CAR_SIREN
---@param arg integer
---@param a2 integer
function Cmd.SWITCH_CAR_SIREN(arg, a2) end

-- SWITCH_PED_ROADS_ON_ANGLED
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
function Cmd.SWITCH_PED_ROADS_ON_ANGLED(arg, a2, a3, a4, a5, a6, a7) end

-- SWITCH_PED_ROADS_OFF_ANGLED
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
function Cmd.SWITCH_PED_ROADS_OFF_ANGLED(arg, a2, a3, a4, a5, a6, a7) end

-- SWITCH_ROADS_ON_ANGLED
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
function Cmd.SWITCH_ROADS_ON_ANGLED(arg, a2, a3, a4, a5, a6, a7) end

-- SWITCH_ROADS_OFF_ANGLED
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
function Cmd.SWITCH_ROADS_OFF_ANGLED(arg, a2, a3, a4, a5, a6, a7) end

-- SET_CAR_WATERTIGHT
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_WATERTIGHT(arg, a2) end

-- ADD_MOVING_PARTICLE_EFFECT
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@param a10 integer
---@param a11 integer
---@param a12 integer
function Cmd.ADD_MOVING_PARTICLE_EFFECT(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12) end

-- SET_CHAR_CANT_BE_DRAGGED_OUT
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_CANT_BE_DRAGGED_OUT(arg, a2) end

-- TURN_CAR_TO_FACE_COORD
---@param arg integer
---@param a2 number
---@param a3 number
function Cmd.TURN_CAR_TO_FACE_COORD(arg, a2, a3) end

-- IS_CRANE_LIFTING_CAR
---@param arg number
---@param a2 number
---@param a3 integer
---@return boolean
function Cmd.IS_CRANE_LIFTING_CAR(arg, a2, a3) end

-- DRAW_SPHERE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.DRAW_SPHERE(arg, a2, a3, a4) end

-- SET_CAR_STATUS
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_STATUS(arg, a2) end

-- IS_CHAR_MALE
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_MALE(arg) end

-- SCRIPT_NAME
---@param arg string
function Cmd.SCRIPT_NAME(arg) end

-- CHANGE_GARAGE_TYPE_WITH_CAR_MODEL
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.CHANGE_GARAGE_TYPE_WITH_CAR_MODEL(arg, a2, a3) end

-- FIND_DRUG_PLANE_COORDINATES
---@return number
---@return number
---@return number
function Cmd.FIND_DRUG_PLANE_COORDINATES() end

-- SAVE_INT_TO_DEBUG_FILE
---@param arg integer
function Cmd.SAVE_INT_TO_DEBUG_FILE(arg) end

-- SAVE_FLOAT_TO_DEBUG_FILE
---@param arg number
function Cmd.SAVE_FLOAT_TO_DEBUG_FILE(arg) end

-- SAVE_NEWLINE_TO_DEBUG_FILE
function Cmd.SAVE_NEWLINE_TO_DEBUG_FILE() end

-- POLICE_RADIO_MESSAGE
---@param arg number
---@param a2 number
---@param a3 number
function Cmd.POLICE_RADIO_MESSAGE(arg, a2, a3) end

-- SET_CAR_STRONG
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_STRONG(arg, a2) end

-- REMOVE_ROUTE
---@param arg integer
function Cmd.REMOVE_ROUTE(arg) end

-- SWITCH_RUBBISH
---@param arg integer
function Cmd.SWITCH_RUBBISH(arg) end

-- REMOVE_PARTICLE_EFFECTS_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.REMOVE_PARTICLE_EFFECTS_IN_AREA(arg, a2, a3, a4, a5, a6) end

-- SWITCH_STREAMING
---@param arg integer
function Cmd.SWITCH_STREAMING(arg) end

-- IS_GARAGE_OPEN
---@param arg integer
---@return boolean
function Cmd.IS_GARAGE_OPEN(arg) end

-- IS_GARAGE_CLOSED
---@param arg integer
---@return boolean
function Cmd.IS_GARAGE_CLOSED(arg) end

-- START_CATALINA_HELI
function Cmd.START_CATALINA_HELI() end

-- CATALINA_HELI_TAKE_OFF
function Cmd.CATALINA_HELI_TAKE_OFF() end

-- REMOVE_CATALINA_HELI
function Cmd.REMOVE_CATALINA_HELI() end

-- HAS_CATALINA_HELI_BEEN_SHOT_DOWN
---@return boolean
function Cmd.HAS_CATALINA_HELI_BEEN_SHOT_DOWN() end

-- SWAP_NEAREST_BUILDING_MODEL
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
function Cmd.SWAP_NEAREST_BUILDING_MODEL(arg, a2, a3, a4, a5, a6) end

-- SWITCH_WORLD_PROCESSING
---@param arg integer
function Cmd.SWITCH_WORLD_PROCESSING(arg) end

-- REMOVE_ALL_PLAYER_WEAPONS
---@param arg integer
function Cmd.REMOVE_ALL_PLAYER_WEAPONS(arg) end

-- GRAB_CATALINA_HELI
---@return integer
function Cmd.GRAB_CATALINA_HELI() end

-- CLEAR_AREA_OF_CARS
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.CLEAR_AREA_OF_CARS(arg, a2, a3, a4, a5, a6) end

-- SET_ROTATING_GARAGE_DOOR
---@param arg integer
function Cmd.SET_ROTATING_GARAGE_DOOR(arg) end

-- ADD_SPHERE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@return integer
function Cmd.ADD_SPHERE(arg, a2, a3, a4) end

-- REMOVE_SPHERE
---@param arg integer
function Cmd.REMOVE_SPHERE(arg) end

-- CATALINA_HELI_FLY_AWAY
function Cmd.CATALINA_HELI_FLY_AWAY() end

-- SET_EVERYONE_IGNORE_PLAYER
---@param arg integer
---@param a2 integer
function Cmd.SET_EVERYONE_IGNORE_PLAYER(arg, a2) end

-- STORE_CAR_CHAR_IS_IN_NO_SAVE
---@param arg integer
---@return integer
function Cmd.STORE_CAR_CHAR_IS_IN_NO_SAVE(arg) end

-- STORE_CAR_PLAYER_IS_IN_NO_SAVE
---@param arg integer
---@return integer
function Cmd.STORE_CAR_PLAYER_IS_IN_NO_SAVE(arg) end

-- IS_PHONE_DISPLAYING_MESSAGE
---@param arg integer
---@return boolean
function Cmd.IS_PHONE_DISPLAYING_MESSAGE(arg) end

-- DISPLAY_ONSCREEN_TIMER_WITH_STRING
---@param arg integer
---@param a2 integer
---@param a3 string
function Cmd.DISPLAY_ONSCREEN_TIMER_WITH_STRING(arg, a2, a3) end

-- DISPLAY_ONSCREEN_COUNTER_WITH_STRING
---@param arg integer
---@param a2 integer
---@param a3 string
function Cmd.DISPLAY_ONSCREEN_COUNTER_WITH_STRING(arg, a2, a3) end

-- CREATE_RANDOM_CAR_FOR_CAR_PARK
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.CREATE_RANDOM_CAR_FOR_CAR_PARK(arg, a2, a3, a4) end

-- IS_COLLISION_IN_MEMORY
---@param arg integer
---@return boolean
function Cmd.IS_COLLISION_IN_MEMORY(arg) end

-- SET_WANTED_MULTIPLIER
---@param arg number
function Cmd.SET_WANTED_MULTIPLIER(arg) end

-- SET_CAMERA_IN_FRONT_OF_PLAYER
function Cmd.SET_CAMERA_IN_FRONT_OF_PLAYER() end

-- IS_CAR_VISIBLY_DAMAGED
---@param arg integer
---@return boolean
function Cmd.IS_CAR_VISIBLY_DAMAGED(arg) end

-- DOES_OBJECT_EXIST
---@param arg integer
---@return boolean
function Cmd.DOES_OBJECT_EXIST(arg) end

-- LOAD_SCENE
---@param arg number
---@param a2 number
---@param a3 number
function Cmd.LOAD_SCENE(arg, a2, a3) end

-- ADD_STUCK_CAR_CHECK
---@param arg integer
---@param a2 number
---@param a3 integer
function Cmd.ADD_STUCK_CAR_CHECK(arg, a2, a3) end

-- REMOVE_STUCK_CAR_CHECK
---@param arg integer
function Cmd.REMOVE_STUCK_CAR_CHECK(arg) end

-- IS_CAR_STUCK
---@param arg integer
---@return boolean
function Cmd.IS_CAR_STUCK(arg) end

-- LOAD_MISSION_AUDIO
---@param arg integer
---@param a2 string
function Cmd.LOAD_MISSION_AUDIO(arg, a2) end

-- HAS_MISSION_AUDIO_LOADED
---@param arg integer
---@return boolean
function Cmd.HAS_MISSION_AUDIO_LOADED(arg) end

-- PLAY_MISSION_AUDIO
---@param arg integer
function Cmd.PLAY_MISSION_AUDIO(arg) end

-- HAS_MISSION_AUDIO_FINISHED
---@param arg integer
---@return boolean
function Cmd.HAS_MISSION_AUDIO_FINISHED(arg) end

-- GET_CLOSEST_CAR_NODE_WITH_HEADING
---@param arg number
---@param a2 number
---@param a3 number
---@return number
---@return number
---@return number
---@return number
function Cmd.GET_CLOSEST_CAR_NODE_WITH_HEADING(arg, a2, a3) end

-- HAS_IMPORT_GARAGE_SLOT_BEEN_FILLED
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_IMPORT_GARAGE_SLOT_BEEN_FILLED(arg, a2) end

-- CLEAR_THIS_PRINT
---@param arg string
function Cmd.CLEAR_THIS_PRINT(arg) end

-- CLEAR_THIS_BIG_PRINT
---@param arg string
function Cmd.CLEAR_THIS_BIG_PRINT(arg) end

-- SET_MISSION_AUDIO_POSITION
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_MISSION_AUDIO_POSITION(arg, a2, a3, a4) end

-- ACTIVATE_SAVE_MENU
function Cmd.ACTIVATE_SAVE_MENU() end

-- HAS_SAVE_GAME_FINISHED
---@return boolean
function Cmd.HAS_SAVE_GAME_FINISHED() end

-- NO_SPECIAL_CAMERA_FOR_THIS_GARAGE
---@param arg integer
function Cmd.NO_SPECIAL_CAMERA_FOR_THIS_GARAGE(arg) end

-- ADD_BLIP_FOR_PICKUP_OLD
---@param arg integer
---@param a2 integer
---@param a3 integer
---@return integer
function Cmd.ADD_BLIP_FOR_PICKUP_OLD(arg, a2, a3) end

-- ADD_BLIP_FOR_PICKUP
---@param arg integer
---@return integer
function Cmd.ADD_BLIP_FOR_PICKUP(arg) end

-- ADD_SPRITE_BLIP_FOR_PICKUP
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.ADD_SPRITE_BLIP_FOR_PICKUP(arg, a2) end

-- SET_PED_DENSITY_MULTIPLIER
---@param arg number
function Cmd.SET_PED_DENSITY_MULTIPLIER(arg) end

-- FORCE_RANDOM_PED_TYPE
---@param arg integer
function Cmd.FORCE_RANDOM_PED_TYPE(arg) end

-- SET_TEXT_DRAW_BEFORE_FADE
---@param arg integer
function Cmd.SET_TEXT_DRAW_BEFORE_FADE(arg) end

-- GET_COLLECTABLE1S_COLLECTED
---@return integer
function Cmd.GET_COLLECTABLE1S_COLLECTED() end

-- SET_CHAR_OBJ_LEAVE_ANY_CAR
---@param arg integer
function Cmd.SET_CHAR_OBJ_LEAVE_ANY_CAR(arg) end

-- SET_SPRITES_DRAW_BEFORE_FADE
---@param arg integer
function Cmd.SET_SPRITES_DRAW_BEFORE_FADE(arg) end

-- SET_TEXT_RIGHT_JUSTIFY
---@param arg integer
function Cmd.SET_TEXT_RIGHT_JUSTIFY(arg) end

-- PRINT_HELP
---@param arg string
function Cmd.PRINT_HELP(arg) end

-- CLEAR_HELP
function Cmd.CLEAR_HELP() end

-- FLASH_HUD_OBJECT
---@param arg integer
function Cmd.FLASH_HUD_OBJECT(arg) end

-- FLASH_RADAR_BLIP
---@param arg integer
function Cmd.FLASH_RADAR_BLIP(arg) end

-- IS_CHAR_IN_CONTROL
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_IN_CONTROL(arg) end

-- SET_GENERATE_CARS_AROUND_CAMERA
---@param arg integer
function Cmd.SET_GENERATE_CARS_AROUND_CAMERA(arg) end

-- CLEAR_SMALL_PRINTS
function Cmd.CLEAR_SMALL_PRINTS() end

-- HAS_MILITARY_CRANE_COLLECTED_ALL_CARS
---@return boolean
function Cmd.HAS_MILITARY_CRANE_COLLECTED_ALL_CARS() end

-- SET_UPSIDEDOWN_CAR_NOT_DAMAGED
---@param arg integer
---@param a2 integer
function Cmd.SET_UPSIDEDOWN_CAR_NOT_DAMAGED(arg, a2) end

-- CAN_PLAYER_START_MISSION
---@param arg integer
---@return boolean
function Cmd.CAN_PLAYER_START_MISSION(arg) end

-- MAKE_PLAYER_SAFE_FOR_CUTSCENE
---@param arg integer
function Cmd.MAKE_PLAYER_SAFE_FOR_CUTSCENE(arg) end

-- USE_TEXT_COMMANDS
---@param arg integer
function Cmd.USE_TEXT_COMMANDS(arg) end

-- SET_THREAT_FOR_PED_TYPE
---@param arg integer
---@param a2 integer
function Cmd.SET_THREAT_FOR_PED_TYPE(arg, a2) end

-- CLEAR_THREAT_FOR_PED_TYPE
---@param arg integer
---@param a2 integer
function Cmd.CLEAR_THREAT_FOR_PED_TYPE(arg, a2) end

-- GET_CAR_COLOURS
---@param arg integer
---@return integer
---@return integer
---@return boolean
function Cmd.GET_CAR_COLOURS(arg) end

-- SET_ALL_CARS_CAN_BE_DAMAGED
---@param arg integer
function Cmd.SET_ALL_CARS_CAN_BE_DAMAGED(arg) end

-- SET_CAR_CAN_BE_DAMAGED
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_CAN_BE_DAMAGED(arg, a2) end

-- MAKE_PLAYER_UNSAFE
---@param arg integer
function Cmd.MAKE_PLAYER_UNSAFE(arg) end

-- LOAD_COLLISION
---@param arg integer
function Cmd.LOAD_COLLISION(arg) end

-- GET_BODY_CAST_HEALTH
---@return integer
function Cmd.GET_BODY_CAST_HEALTH() end

-- SET_CHARS_CHATTING
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHARS_CHATTING(arg, a2, a3) end

-- MAKE_PLAYER_SAFE
---@param arg integer
function Cmd.MAKE_PLAYER_SAFE(arg) end

-- SET_CAR_STAYS_IN_CURRENT_LEVEL
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_STAYS_IN_CURRENT_LEVEL(arg, a2) end

-- SET_CHAR_STAYS_IN_CURRENT_LEVEL
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_STAYS_IN_CURRENT_LEVEL(arg, a2) end

-- SET_DRUNK_INPUT_DELAY
---@param arg integer
---@param a2 integer
function Cmd.SET_DRUNK_INPUT_DELAY(arg, a2) end

-- SET_CHAR_MONEY
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_MONEY(arg, a2) end

-- INCREASE_CHAR_MONEY
---@param arg integer
---@param a2 integer
function Cmd.INCREASE_CHAR_MONEY(arg, a2) end

-- GET_OFFSET_FROM_OBJECT_IN_WORLD_COORDS
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@return number
---@return number
---@return number
function Cmd.GET_OFFSET_FROM_OBJECT_IN_WORLD_COORDS(arg, a2, a3, a4) end

-- REGISTER_LIFE_SAVED
function Cmd.REGISTER_LIFE_SAVED() end

-- REGISTER_CRIMINAL_CAUGHT
function Cmd.REGISTER_CRIMINAL_CAUGHT() end

-- REGISTER_AMBULANCE_LEVEL
---@param arg integer
function Cmd.REGISTER_AMBULANCE_LEVEL(arg) end

-- REGISTER_FIRE_EXTINGUISHED
function Cmd.REGISTER_FIRE_EXTINGUISHED() end

-- TURN_PHONE_ON
---@param arg integer
function Cmd.TURN_PHONE_ON(arg) end

-- REGISTER_LONGEST_DODO_FLIGHT
---@param arg integer
function Cmd.REGISTER_LONGEST_DODO_FLIGHT(arg) end

-- GET_OFFSET_FROM_CAR_IN_WORLD_COORDS
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@return number
---@return number
---@return number
function Cmd.GET_OFFSET_FROM_CAR_IN_WORLD_COORDS(arg, a2, a3, a4) end

-- SET_TOTAL_NUMBER_OF_KILL_FRENZIES
---@param arg integer
function Cmd.SET_TOTAL_NUMBER_OF_KILL_FRENZIES(arg) end

-- BLOW_UP_RC_BUGGY
function Cmd.BLOW_UP_RC_BUGGY() end

-- REMOVE_CAR_FROM_CHASE
---@param arg integer
function Cmd.REMOVE_CAR_FROM_CHASE(arg) end

-- IS_FRENCH_GAME
---@return boolean
function Cmd.IS_FRENCH_GAME() end

-- IS_GERMAN_GAME
---@return boolean
function Cmd.IS_GERMAN_GAME() end

-- CLEAR_MISSION_AUDIO
---@param arg integer
function Cmd.CLEAR_MISSION_AUDIO(arg) end

-- SET_FADE_IN_AFTER_NEXT_ARREST
---@param arg integer
function Cmd.SET_FADE_IN_AFTER_NEXT_ARREST(arg) end

-- SET_FADE_IN_AFTER_NEXT_DEATH
---@param arg integer
function Cmd.SET_FADE_IN_AFTER_NEXT_DEATH(arg) end

-- SET_GANG_PED_MODEL_PREFERENCE
---@param arg integer
---@param a2 integer
function Cmd.SET_GANG_PED_MODEL_PREFERENCE(arg, a2) end

-- SET_CHAR_USE_PEDNODE_SEEK
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_USE_PEDNODE_SEEK(arg, a2) end

-- SWITCH_VEHICLE_WEAPONS
---@param arg integer
---@param a2 integer
function Cmd.SWITCH_VEHICLE_WEAPONS(arg, a2) end

-- SET_GET_OUT_OF_JAIL_FREE
---@param arg integer
---@param a2 integer
function Cmd.SET_GET_OUT_OF_JAIL_FREE(arg, a2) end

-- SET_FREE_HEALTH_CARE
---@param arg integer
---@param a2 integer
function Cmd.SET_FREE_HEALTH_CARE(arg, a2) end

-- IS_CAR_DOOR_CLOSED
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CAR_DOOR_CLOSED(arg, a2) end

-- LOAD_AND_LAUNCH_MISSION
function Cmd.LOAD_AND_LAUNCH_MISSION() end

-- LOAD_AND_LAUNCH_MISSION_INTERNAL
---@param arg integer
function Cmd.LOAD_AND_LAUNCH_MISSION_INTERNAL(arg) end

-- SET_OBJECT_DRAW_LAST
---@param arg integer
---@param a2 integer
function Cmd.SET_OBJECT_DRAW_LAST(arg, a2) end

-- GET_AMMO_IN_PLAYER_WEAPON
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.GET_AMMO_IN_PLAYER_WEAPON(arg, a2) end

-- GET_AMMO_IN_CHAR_WEAPON
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.GET_AMMO_IN_CHAR_WEAPON(arg, a2) end

-- REGISTER_KILL_FRENZY_PASSED
function Cmd.REGISTER_KILL_FRENZY_PASSED() end

-- SET_CHAR_SAY
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_SAY(arg, a2) end

-- SET_NEAR_CLIP
---@param arg number
function Cmd.SET_NEAR_CLIP(arg) end

-- SET_RADIO_CHANNEL
---@param arg integer
---@param a2 integer
function Cmd.SET_RADIO_CHANNEL(arg, a2) end

-- OVERRIDE_HOSPITAL_LEVEL
---@param arg integer
function Cmd.OVERRIDE_HOSPITAL_LEVEL(arg) end

-- OVERRIDE_POLICE_STATION_LEVEL
---@param arg integer
function Cmd.OVERRIDE_POLICE_STATION_LEVEL(arg) end

-- FORCE_RAIN
---@param arg integer
function Cmd.FORCE_RAIN(arg) end

-- DOES_GARAGE_CONTAIN_CAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.DOES_GARAGE_CONTAIN_CAR(arg, a2) end

-- SET_CAR_TRACTION
---@param arg integer
---@param a2 number
function Cmd.SET_CAR_TRACTION(arg, a2) end

-- ARE_MEASUREMENTS_IN_METRES
---@return boolean
function Cmd.ARE_MEASUREMENTS_IN_METRES() end

-- CONVERT_METRES_TO_FEET
---@param arg number
---@return number
function Cmd.CONVERT_METRES_TO_FEET(arg) end

-- MARK_ROADS_BETWEEN_LEVELS
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.MARK_ROADS_BETWEEN_LEVELS(arg, a2, a3, a4, a5, a6) end

-- MARK_PED_ROADS_BETWEEN_LEVELS
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.MARK_PED_ROADS_BETWEEN_LEVELS(arg, a2, a3, a4, a5, a6) end

-- SET_CAR_AVOID_LEVEL_TRANSITIONS
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_AVOID_LEVEL_TRANSITIONS(arg, a2) end

-- SET_CHAR_AVOID_LEVEL_TRANSITIONS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_AVOID_LEVEL_TRANSITIONS(arg, a2) end

-- IS_THREAT_FOR_PED_TYPE
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_THREAT_FOR_PED_TYPE(arg, a2) end

-- CLEAR_AREA_OF_CHARS
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.CLEAR_AREA_OF_CHARS(arg, a2, a3, a4, a5, a6) end

-- SET_TOTAL_NUMBER_OF_MISSIONS
---@param arg integer
function Cmd.SET_TOTAL_NUMBER_OF_MISSIONS(arg) end

-- CONVERT_METRES_TO_FEET_INT
---@param arg integer
---@return integer
function Cmd.CONVERT_METRES_TO_FEET_INT(arg) end

-- REGISTER_FASTEST_TIME
---@param arg integer
---@param a2 integer
function Cmd.REGISTER_FASTEST_TIME(arg, a2) end

-- REGISTER_HIGHEST_SCORE
---@param arg integer
---@param a2 integer
function Cmd.REGISTER_HIGHEST_SCORE(arg, a2) end

-- WARP_CHAR_INTO_CAR_AS_PASSENGER
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.WARP_CHAR_INTO_CAR_AS_PASSENGER(arg, a2, a3) end

-- IS_CAR_PASSENGER_SEAT_FREE
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CAR_PASSENGER_SEAT_FREE(arg, a2) end

-- GET_CHAR_IN_CAR_PASSENGER_SEAT
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.GET_CHAR_IN_CAR_PASSENGER_SEAT(arg, a2) end

-- SET_CHAR_IS_CHRIS_CRIMINAL
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_IS_CHRIS_CRIMINAL(arg, a2) end

-- START_CREDITS
function Cmd.START_CREDITS() end

-- STOP_CREDITS
function Cmd.STOP_CREDITS() end

-- ARE_CREDITS_FINISHED
---@return boolean
function Cmd.ARE_CREDITS_FINISHED() end

-- CREATE_SINGLE_PARTICLE
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
function Cmd.CREATE_SINGLE_PARTICLE(arg, a2, a3, a4, a5, a6, a7, a8) end

-- SET_CHAR_IGNORE_LEVEL_TRANSITIONS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_IGNORE_LEVEL_TRANSITIONS(arg, a2) end

-- GET_CHASE_CAR
---@param arg integer
---@return integer
function Cmd.GET_CHASE_CAR(arg) end

-- START_BOAT_FOAM_ANIMATION
function Cmd.START_BOAT_FOAM_ANIMATION() end

-- UPDATE_BOAT_FOAM_ANIMATION
---@param arg integer
function Cmd.UPDATE_BOAT_FOAM_ANIMATION(arg) end

-- SET_MUSIC_DOES_FADE
---@param arg integer
function Cmd.SET_MUSIC_DOES_FADE(arg) end

-- SET_INTRO_IS_PLAYING
---@param arg integer
function Cmd.SET_INTRO_IS_PLAYING(arg) end

-- SET_PLAYER_HOOKER
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_HOOKER(arg, a2) end

-- PLAY_END_OF_GAME_TUNE
function Cmd.PLAY_END_OF_GAME_TUNE() end

-- STOP_END_OF_GAME_TUNE
function Cmd.STOP_END_OF_GAME_TUNE() end

-- GET_CAR_MODEL
---@param arg integer
---@return integer
function Cmd.GET_CAR_MODEL(arg) end

-- IS_PLAYER_SITTING_IN_CAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_SITTING_IN_CAR(arg, a2) end

-- IS_PLAYER_SITTING_IN_ANY_CAR
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_SITTING_IN_ANY_CAR(arg) end

-- SET_SCRIPT_FIRE_AUDIO
---@param arg integer
---@param a2 integer
function Cmd.SET_SCRIPT_FIRE_AUDIO(arg, a2) end

-- ARE_ANY_CAR_CHEATS_ACTIVATED
---@return boolean
function Cmd.ARE_ANY_CAR_CHEATS_ACTIVATED() end

-- SET_CHAR_SUFFERS_CRITICAL_HITS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_SUFFERS_CRITICAL_HITS(arg, a2) end

-- IS_PLAYER_LIFTING_A_PHONE
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_LIFTING_A_PHONE(arg) end

-- IS_CHAR_SITTING_IN_CAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_SITTING_IN_CAR(arg, a2) end

-- IS_CHAR_SITTING_IN_ANY_CAR
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_SITTING_IN_ANY_CAR(arg) end

-- IS_PLAYER_ON_FOOT
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_ON_FOOT(arg) end

-- IS_CHAR_ON_FOOT
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_ON_FOOT(arg) end

-- LOAD_COLLISION_WITH_SCREEN
---@param arg integer
function Cmd.LOAD_COLLISION_WITH_SCREEN(arg) end

-- LOAD_SPLASH_SCREEN
---@param arg string
function Cmd.LOAD_SPLASH_SCREEN(arg) end

-- SET_CAR_IGNORE_LEVEL_TRANSITIONS
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_IGNORE_LEVEL_TRANSITIONS(arg, a2) end

-- MAKE_CRAIGS_CAR_A_BIT_STRONGER
---@param arg integer
---@param a2 integer
function Cmd.MAKE_CRAIGS_CAR_A_BIT_STRONGER(arg, a2) end

-- SET_JAMES_CAR_ON_PATH_TO_PLAYER
---@param arg integer
function Cmd.SET_JAMES_CAR_ON_PATH_TO_PLAYER(arg) end

-- LOAD_END_OF_GAME_TUNE
function Cmd.LOAD_END_OF_GAME_TUNE() end

-- ENABLE_PLAYER_CONTROL_CAMERA
function Cmd.ENABLE_PLAYER_CONTROL_CAMERA() end

-- SET_OBJECT_ROTATION
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_OBJECT_ROTATION(arg, a2, a3, a4) end

-- GET_DEBUG_CAMERA_COORDINATES
---@return number
---@return number
---@return number
function Cmd.GET_DEBUG_CAMERA_COORDINATES() end

-- GET_DEBUG_CAMERA_FRONT_VECTOR
---@return number
---@return number
---@return number
function Cmd.GET_DEBUG_CAMERA_FRONT_VECTOR() end

-- IS_PLAYER_TARGETTING_ANY_CHAR
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_TARGETTING_ANY_CHAR(arg) end

-- IS_PLAYER_TARGETTING_CHAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_TARGETTING_CHAR(arg, a2) end

-- IS_PLAYER_TARGETTING_OBJECT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_TARGETTING_OBJECT(arg, a2) end

-- TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME
---@param arg string
function Cmd.TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME(arg) end

-- DISPLAY_TEXT_WITH_NUMBER
---@param arg number
---@param a2 number
---@param a3 string
---@param a4 integer
function Cmd.DISPLAY_TEXT_WITH_NUMBER(arg, a2, a3, a4) end

-- DISPLAY_TEXT_WITH_2_NUMBERS
---@param arg number
---@param a2 number
---@param a3 string
---@param a4 integer
---@param a5 integer
function Cmd.DISPLAY_TEXT_WITH_2_NUMBERS(arg, a2, a3, a4, a5) end

-- FAIL_CURRENT_MISSION
function Cmd.FAIL_CURRENT_MISSION() end

-- GET_CLOSEST_OBJECT_OF_TYPE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@return integer
function Cmd.GET_CLOSEST_OBJECT_OF_TYPE(arg, a2, a3, a4, a5) end

-- PLACE_OBJECT_RELATIVE_TO_OBJECT
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
function Cmd.PLACE_OBJECT_RELATIVE_TO_OBJECT(arg, a2, a3, a4, a5) end

-- SET_ALL_OCCUPANTS_OF_CAR_LEAVE_CAR
---@param arg integer
function Cmd.SET_ALL_OCCUPANTS_OF_CAR_LEAVE_CAR(arg) end

-- SET_INTERPOLATION_PARAMETERS
---@param arg number
---@param a2 integer
function Cmd.SET_INTERPOLATION_PARAMETERS(arg, a2) end

-- GET_CLOSEST_CAR_NODE_WITH_HEADING_TOWARDS_POINT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@return number
---@return number
---@return number
---@return number
function Cmd.GET_CLOSEST_CAR_NODE_WITH_HEADING_TOWARDS_POINT(arg, a2, a3, a4, a5) end

-- GET_CLOSEST_CAR_NODE_WITH_HEADING_AWAY_POINT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@return number
---@return number
---@return number
---@return number
function Cmd.GET_CLOSEST_CAR_NODE_WITH_HEADING_AWAY_POINT(arg, a2, a3, a4, a5) end

-- GET_DEBUG_CAMERA_POINT_AT
---@return number
---@return number
---@return number
function Cmd.GET_DEBUG_CAMERA_POINT_AT() end

-- ATTACH_CHAR_TO_CAR
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@param a7 number
---@param a8 integer
function Cmd.ATTACH_CHAR_TO_CAR(arg, a2, a3, a4, a5, a6, a7, a8) end

-- DETACH_CHAR_FROM_CAR
---@param arg integer
function Cmd.DETACH_CHAR_FROM_CAR(arg) end

-- SET_CAR_CHANGE_LANE
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_CHANGE_LANE(arg, a2) end

-- CLEAR_CHAR_LAST_WEAPON_DAMAGE
---@param arg integer
function Cmd.CLEAR_CHAR_LAST_WEAPON_DAMAGE(arg) end

-- CLEAR_CAR_LAST_WEAPON_DAMAGE
---@param arg integer
function Cmd.CLEAR_CAR_LAST_WEAPON_DAMAGE(arg) end

-- GET_RANDOM_COP_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
---@return integer
function Cmd.GET_RANDOM_COP_IN_AREA(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- GET_RANDOM_COP_IN_ZONE
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@return integer
function Cmd.GET_RANDOM_COP_IN_ZONE(arg, a2, a3, a4, a5, a6) end

-- SET_CHAR_OBJ_FLEE_CAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_FLEE_CAR(arg, a2) end

-- GET_DRIVER_OF_CAR
---@param arg integer
---@return integer
function Cmd.GET_DRIVER_OF_CAR(arg) end

-- GET_NUMBER_OF_FOLLOWERS
---@param arg integer
---@return integer
function Cmd.GET_NUMBER_OF_FOLLOWERS(arg) end

-- GIVE_REMOTE_CONTROLLED_MODEL_TO_PLAYER
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
function Cmd.GIVE_REMOTE_CONTROLLED_MODEL_TO_PLAYER(arg, a2, a3, a4, a5, a6) end

-- GET_CURRENT_PLAYER_WEAPON
---@param arg integer
---@return integer
function Cmd.GET_CURRENT_PLAYER_WEAPON(arg) end

-- GET_CURRENT_CHAR_WEAPON
---@param arg integer
---@return integer
function Cmd.GET_CURRENT_CHAR_WEAPON(arg) end

-- LOCATE_CHAR_ANY_MEANS_OBJECT_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_ANY_MEANS_OBJECT_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_ON_FOOT_OBJECT_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_ON_FOOT_OBJECT_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_IN_CAR_OBJECT_2D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_CHAR_IN_CAR_OBJECT_2D(arg, a2, a3, a4, a5) end

-- LOCATE_CHAR_ANY_MEANS_OBJECT_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_ANY_MEANS_OBJECT_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_ON_FOOT_OBJECT_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_ON_FOOT_OBJECT_3D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_CHAR_IN_CAR_OBJECT_3D
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_CHAR_IN_CAR_OBJECT_3D(arg, a2, a3, a4, a5, a6) end

-- SET_CAR_TEMP_ACTION
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CAR_TEMP_ACTION(arg, a2, a3) end

-- SET_CAR_HANDBRAKE_TURN_RIGHT
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_HANDBRAKE_TURN_RIGHT(arg, a2) end

-- SET_CAR_HANDBRAKE_STOP
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_HANDBRAKE_STOP(arg, a2) end

-- IS_CHAR_ON_ANY_BIKE
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_ON_ANY_BIKE(arg) end

-- LOCATE_SNIPER_BULLET_2D
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@return boolean
function Cmd.LOCATE_SNIPER_BULLET_2D(arg, a2, a3, a4, a5) end

-- LOCATE_SNIPER_BULLET_3D
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@return boolean
function Cmd.LOCATE_SNIPER_BULLET_3D(arg, a2, a3, a4, a5, a6, a7) end

-- GET_NUMBER_OF_SEATS_IN_MODEL
---@param arg integer
---@return integer
function Cmd.GET_NUMBER_OF_SEATS_IN_MODEL(arg) end

-- IS_PLAYER_ON_ANY_BIKE
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_ON_ANY_BIKE(arg) end

-- IS_CHAR_LYING_DOWN
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_LYING_DOWN(arg) end

-- CAN_CHAR_SEE_DEAD_CHAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.CAN_CHAR_SEE_DEAD_CHAR(arg, a2) end

-- SET_ENTER_CAR_RANGE_MULTIPLIER
---@param arg number
function Cmd.SET_ENTER_CAR_RANGE_MULTIPLIER(arg) end

-- SET_THREAT_REACTION_RANGE_MULTIPLIER
---@param arg number
function Cmd.SET_THREAT_REACTION_RANGE_MULTIPLIER(arg) end

-- SET_CHAR_CEASE_ATTACK_TIMER
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_CEASE_ATTACK_TIMER(arg, a2) end

-- GET_REMOTE_CONTROLLED_CAR
---@param arg integer
---@return integer
function Cmd.GET_REMOTE_CONTROLLED_CAR(arg) end

-- IS_PC_VERSION
---@return boolean
function Cmd.IS_PC_VERSION() end

-- REPLAY
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
function Cmd.REPLAY(arg, a2, a3, a4, a5, a6) end

-- IS_REPLAY_PLAYING
---@return boolean
function Cmd.IS_REPLAY_PLAYING() end

-- IS_MODEL_AVAILABLE
---@param arg integer
---@return boolean
function Cmd.IS_MODEL_AVAILABLE(arg) end

-- SHUT_CHAR_UP
---@param arg integer
---@param a2 integer
function Cmd.SHUT_CHAR_UP(arg, a2) end

-- SET_ENABLE_RC_DETONATE
---@param arg integer
function Cmd.SET_ENABLE_RC_DETONATE(arg) end

-- SET_CAR_RANDOM_ROUTE_SEED
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_RANDOM_ROUTE_SEED(arg, a2) end

-- IS_ANY_PICKUP_AT_COORDS
---@param arg number
---@param a2 number
---@param a3 number
---@return boolean
function Cmd.IS_ANY_PICKUP_AT_COORDS(arg, a2, a3) end

-- GET_FIRST_PICKUP_COORDS
---@return number
---@return number
---@return number
function Cmd.GET_FIRST_PICKUP_COORDS() end

-- GET_NEXT_PICKUP_COORDS
---@return number
---@return number
---@return number
function Cmd.GET_NEXT_PICKUP_COORDS() end

-- REMOVE_ALL_CHAR_WEAPONS
---@param arg integer
function Cmd.REMOVE_ALL_CHAR_WEAPONS(arg) end

-- HAS_PLAYER_GOT_WEAPON
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_PLAYER_GOT_WEAPON(arg, a2) end

-- HAS_CHAR_GOT_WEAPON
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CHAR_GOT_WEAPON(arg, a2) end

-- IS_PLAYER_FACING_CHAR
---@param arg integer
---@param a2 integer
---@param a3 number
---@return boolean
function Cmd.IS_PLAYER_FACING_CHAR(arg, a2, a3) end

-- SET_TANK_DETONATE_CARS
---@param arg integer
---@param a2 integer
function Cmd.SET_TANK_DETONATE_CARS(arg, a2) end

-- GET_POSITION_OF_ANALOGUE_STICKS
---@param arg integer
---@return integer
---@return integer
---@return integer
---@return integer
function Cmd.GET_POSITION_OF_ANALOGUE_STICKS(arg) end

-- IS_CAR_ON_FIRE
---@param arg integer
---@return boolean
function Cmd.IS_CAR_ON_FIRE(arg) end

-- IS_CAR_TYRE_BURST
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CAR_TYRE_BURST(arg, a2) end

-- SET_CAR_DRIVE_STRAIGHT_AHEAD
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_DRIVE_STRAIGHT_AHEAD(arg, a2) end

-- SET_CAR_WAIT
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_WAIT(arg, a2) end

-- IS_PLAYER_STANDING_ON_A_VEHICLE
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_STANDING_ON_A_VEHICLE(arg) end

-- IS_PLAYER_FOOT_DOWN
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_FOOT_DOWN(arg) end

-- IS_CHAR_FOOT_DOWN
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_FOOT_DOWN(arg) end

-- INITIALISE_OBJECT_PATH
---@param arg integer
---@param a2 number
---@return integer
function Cmd.INITIALISE_OBJECT_PATH(arg, a2) end

-- START_OBJECT_ON_PATH
---@param arg integer
---@param a2 integer
function Cmd.START_OBJECT_ON_PATH(arg, a2) end

-- SET_OBJECT_PATH_SPEED
---@param arg integer
---@param a2 number
function Cmd.SET_OBJECT_PATH_SPEED(arg, a2) end

-- SET_OBJECT_PATH_POSITION
---@param arg integer
---@param a2 number
function Cmd.SET_OBJECT_PATH_POSITION(arg, a2) end

-- GET_OBJECT_DISTANCE_ALONG_PATH
---@param arg integer
---@return number
function Cmd.GET_OBJECT_DISTANCE_ALONG_PATH(arg) end

-- CLEAR_OBJECT_PATH
---@param arg integer
function Cmd.CLEAR_OBJECT_PATH(arg) end

-- HELI_GOTO_COORDS
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
function Cmd.HELI_GOTO_COORDS(arg, a2, a3, a4, a5) end

-- IS_INT_VAR_EQUAL_TO_CONSTANT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_EQUAL_TO_CONSTANT(arg, a2) end

-- IS_INT_LVAR_EQUAL_TO_CONSTANT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_EQUAL_TO_CONSTANT(arg, a2) end

-- GET_DEAD_CHAR_PICKUP_COORDS
---@param arg integer
---@return number
---@return number
---@return number
function Cmd.GET_DEAD_CHAR_PICKUP_COORDS(arg) end

-- CREATE_PROTECTION_PICKUP
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@param a5 integer
---@return integer
function Cmd.CREATE_PROTECTION_PICKUP(arg, a2, a3, a4, a5) end

-- IS_CHAR_IN_ANY_BOAT
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_IN_ANY_BOAT(arg) end

-- IS_PLAYER_IN_ANY_BOAT
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANY_BOAT(arg) end

-- IS_CHAR_IN_ANY_HELI
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_IN_ANY_HELI(arg) end

-- IS_PLAYER_IN_ANY_HELI
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANY_HELI(arg) end

-- IS_CHAR_IN_ANY_PLANE
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_IN_ANY_PLANE(arg) end

-- IS_PLAYER_IN_ANY_PLANE
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_IN_ANY_PLANE(arg) end

-- IS_CHAR_IN_WATER
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_IN_WATER(arg) end

-- SET_VAR_INT_TO_CONSTANT
---@param arg integer
---@param a2 integer
function Cmd.SET_VAR_INT_TO_CONSTANT(arg, a2) end

-- SET_LVAR_INT_TO_CONSTANT
---@param arg integer
---@param a2 integer
function Cmd.SET_LVAR_INT_TO_CONSTANT(arg, a2) end

-- IS_INT_VAR_GREATER_THAN_CONSTANT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_GREATER_THAN_CONSTANT(arg, a2) end

-- IS_INT_LVAR_GREATER_THAN_CONSTANT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_GREATER_THAN_CONSTANT(arg, a2) end

-- IS_CONSTANT_GREATER_THAN_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CONSTANT_GREATER_THAN_INT_VAR(arg, a2) end

-- IS_CONSTANT_GREATER_THAN_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CONSTANT_GREATER_THAN_INT_LVAR(arg, a2) end

-- IS_INT_VAR_GREATER_OR_EQUAL_TO_CONSTANT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_VAR_GREATER_OR_EQUAL_TO_CONSTANT(arg, a2) end

-- IS_INT_LVAR_GREATER_OR_EQUAL_TO_CONSTANT
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_INT_LVAR_GREATER_OR_EQUAL_TO_CONSTANT(arg, a2) end

-- IS_CONSTANT_GREATER_OR_EQUAL_TO_INT_VAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CONSTANT_GREATER_OR_EQUAL_TO_INT_VAR(arg, a2) end

-- IS_CONSTANT_GREATER_OR_EQUAL_TO_INT_LVAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CONSTANT_GREATER_OR_EQUAL_TO_INT_LVAR(arg, a2) end

-- GET_CHAR_WEAPON_IN_SLOT
---@param arg integer
---@param a2 integer
---@return integer
---@return integer
---@return integer
function Cmd.GET_CHAR_WEAPON_IN_SLOT(arg, a2) end

-- GET_CLOSEST_STRAIGHT_ROAD
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@return number
---@return number
---@return number
---@return number
---@return number
---@return number
---@return number
function Cmd.GET_CLOSEST_STRAIGHT_ROAD(arg, a2, a3, a4, a5) end

-- SET_CAR_FORWARD_SPEED
---@param arg integer
---@param a2 number
function Cmd.SET_CAR_FORWARD_SPEED(arg, a2) end

-- SET_AREA_VISIBLE
---@param arg integer
function Cmd.SET_AREA_VISIBLE(arg) end

-- SET_CUTSCENE_ANIM_TO_LOOP
---@param arg string
function Cmd.SET_CUTSCENE_ANIM_TO_LOOP(arg) end

-- MARK_CAR_AS_CONVOY_CAR
---@param arg integer
---@param a2 integer
function Cmd.MARK_CAR_AS_CONVOY_CAR(arg, a2) end

-- RESET_HAVOC_CAUSED_BY_PLAYER
---@param arg integer
function Cmd.RESET_HAVOC_CAUSED_BY_PLAYER(arg) end

-- GET_HAVOC_CAUSED_BY_PLAYER
---@param arg integer
---@return integer
function Cmd.GET_HAVOC_CAUSED_BY_PLAYER(arg) end

-- CREATE_SCRIPT_ROADBLOCK
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.CREATE_SCRIPT_ROADBLOCK(arg, a2, a3, a4, a5, a6) end

-- CLEAR_ALL_SCRIPT_ROADBLOCKS
function Cmd.CLEAR_ALL_SCRIPT_ROADBLOCKS() end

-- SET_CHAR_OBJ_WALK_TO_CHAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_WALK_TO_CHAR(arg, a2) end

-- IS_PICKUP_IN_ZONE
---@param arg integer
---@param a2 string
---@return boolean
function Cmd.IS_PICKUP_IN_ZONE(arg, a2) end

-- GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@return number
---@return number
---@return number
function Cmd.GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS(arg, a2, a3, a4) end

-- HAS_CHAR_BEEN_PHOTOGRAPHED
---@param arg integer
---@return boolean
function Cmd.HAS_CHAR_BEEN_PHOTOGRAPHED(arg) end

-- SET_CHAR_OBJ_AIM_GUN_AT_CHAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_AIM_GUN_AT_CHAR(arg, a2) end

-- SWITCH_SECURITY_CAMERA
---@param arg integer
function Cmd.SWITCH_SECURITY_CAMERA(arg) end

-- IS_CHAR_IN_FLYING_VEHICLE
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_IN_FLYING_VEHICLE(arg) end

-- IS_PLAYER_IN_FLYING_VEHICLE
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_IN_FLYING_VEHICLE(arg) end

-- HAS_SONY_CD_BEEN_READ
---@param arg integer
---@return boolean
function Cmd.HAS_SONY_CD_BEEN_READ(arg) end

-- GET_NUMBER_OF_SONY_CDS_READ
---@return integer
function Cmd.GET_NUMBER_OF_SONY_CDS_READ() end

-- ADD_SHORT_RANGE_BLIP_FOR_COORD_OLD
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@param a5 integer
---@return integer
function Cmd.ADD_SHORT_RANGE_BLIP_FOR_COORD_OLD(arg, a2, a3, a4, a5) end

-- ADD_SHORT_RANGE_BLIP_FOR_COORD
---@param arg number
---@param a2 number
---@param a3 number
---@return integer
function Cmd.ADD_SHORT_RANGE_BLIP_FOR_COORD(arg, a2, a3) end

-- ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return integer
function Cmd.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD(arg, a2, a3, a4) end

-- ADD_MONEY_SPENT_ON_CLOTHES
---@param arg integer
function Cmd.ADD_MONEY_SPENT_ON_CLOTHES(arg) end

-- SET_HELI_ORIENTATION
---@param arg integer
---@param a2 number
function Cmd.SET_HELI_ORIENTATION(arg, a2) end

-- CLEAR_HELI_ORIENTATION
---@param arg integer
function Cmd.CLEAR_HELI_ORIENTATION(arg) end

-- PLANE_GOTO_COORDS
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
function Cmd.PLANE_GOTO_COORDS(arg, a2, a3, a4, a5) end

-- GET_NTH_CLOSEST_CAR_NODE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return number
---@return number
---@return number
function Cmd.GET_NTH_CLOSEST_CAR_NODE(arg, a2, a3, a4) end

-- GET_NTH_CLOSEST_CHAR_NODE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return number
---@return number
---@return number
function Cmd.GET_NTH_CLOSEST_CHAR_NODE(arg, a2, a3, a4) end

-- DRAW_WEAPONSHOP_CORONA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
function Cmd.DRAW_WEAPONSHOP_CORONA(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- SET_ENABLE_RC_DETONATE_ON_CONTACT
---@param arg integer
---@return boolean
function Cmd.SET_ENABLE_RC_DETONATE_ON_CONTACT(arg) end

-- FREEZE_CHAR_POSITION
---@param arg integer
---@param a2 integer
function Cmd.FREEZE_CHAR_POSITION(arg, a2) end

-- SET_CHAR_DROWNS_IN_WATER
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_DROWNS_IN_WATER(arg, a2) end

-- SET_OBJECT_RECORDS_COLLISIONS
---@param arg integer
---@param a2 integer
function Cmd.SET_OBJECT_RECORDS_COLLISIONS(arg, a2) end

-- HAS_OBJECT_COLLIDED_WITH_ANYTHING
---@param arg integer
---@return boolean
function Cmd.HAS_OBJECT_COLLIDED_WITH_ANYTHING(arg) end

-- REMOVE_RC_BUGGY
function Cmd.REMOVE_RC_BUGGY() end

-- HAS_PHOTOGRAPH_BEEN_TAKEN
---@return boolean
function Cmd.HAS_PHOTOGRAPH_BEEN_TAKEN() end

-- GET_CHAR_ARMOUR
---@param arg integer
---@return integer
function Cmd.GET_CHAR_ARMOUR(arg) end

-- SET_CHAR_ARMOUR
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_ARMOUR(arg, a2) end

-- SET_HELI_STABILISER
---@param arg integer
---@param a2 integer
function Cmd.SET_HELI_STABILISER(arg, a2) end

-- SET_CAR_STRAIGHT_LINE_DISTANCE
---@param arg integer
---@param a2 integer
function Cmd.SET_CAR_STRAIGHT_LINE_DISTANCE(arg, a2) end

-- POP_CAR_BOOT
---@param arg integer
function Cmd.POP_CAR_BOOT(arg) end

-- SHUT_PLAYER_UP
---@param arg integer
---@param a2 integer
function Cmd.SHUT_PLAYER_UP(arg, a2) end

-- SET_PLAYER_MOOD
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_PLAYER_MOOD(arg, a2, a3) end

-- REQUEST_COLLISION
---@param arg number
---@param a2 number
function Cmd.REQUEST_COLLISION(arg, a2) end

-- LOCATE_OBJECT_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.LOCATE_OBJECT_2D(arg, a2, a3, a4, a5, a6) end

-- LOCATE_OBJECT_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.LOCATE_OBJECT_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- IS_OBJECT_IN_WATER
---@param arg integer
---@return boolean
function Cmd.IS_OBJECT_IN_WATER(arg) end

-- SET_CHAR_OBJ_STEAL_ANY_CAR_EVEN_MISSION_CAR
---@param arg integer
function Cmd.SET_CHAR_OBJ_STEAL_ANY_CAR_EVEN_MISSION_CAR(arg) end

-- IS_OBJECT_IN_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@return boolean
function Cmd.IS_OBJECT_IN_AREA_2D(arg, a2, a3, a4, a5, a6) end

-- IS_OBJECT_IN_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 integer
---@return boolean
function Cmd.IS_OBJECT_IN_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8) end

-- SET_CHAR_CROUCH
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHAR_CROUCH(arg, a2, a3) end

-- SET_ZONE_CIVILIAN_CAR_INFO
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@param a8 integer
---@param a9 integer
---@param a10 integer
---@param a11 integer
---@param a12 integer
---@param a13 integer
function Cmd.SET_ZONE_CIVILIAN_CAR_INFO(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13) end

-- REQUEST_ANIMATION
---@param arg string
function Cmd.REQUEST_ANIMATION(arg) end

-- HAS_ANIMATION_LOADED
---@param arg string
---@return boolean
function Cmd.HAS_ANIMATION_LOADED(arg) end

-- REMOVE_ANIMATION
---@param arg string
function Cmd.REMOVE_ANIMATION(arg) end

-- IS_CHAR_WAITING_FOR_WORLD_COLLISION
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_WAITING_FOR_WORLD_COLLISION(arg) end

-- IS_CAR_WAITING_FOR_WORLD_COLLISION
---@param arg integer
---@return boolean
function Cmd.IS_CAR_WAITING_FOR_WORLD_COLLISION(arg) end

-- IS_OBJECT_WAITING_FOR_WORLD_COLLISION
---@param arg integer
---@return boolean
function Cmd.IS_OBJECT_WAITING_FOR_WORLD_COLLISION(arg) end

-- SET_CHAR_SHUFFLE_INTO_DRIVERS_SEAT
---@param arg integer
function Cmd.SET_CHAR_SHUFFLE_INTO_DRIVERS_SEAT(arg) end

-- ATTACH_CHAR_TO_OBJECT
---@param arg integer
---@param a2 integer
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 integer
---@param a7 number
---@param a8 integer
function Cmd.ATTACH_CHAR_TO_OBJECT(arg, a2, a3, a4, a5, a6, a7, a8) end

-- SET_CHAR_AS_PLAYER_FRIEND
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHAR_AS_PLAYER_FRIEND(arg, a2, a3) end

-- DISPLAY_NTH_ONSCREEN_COUNTER
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.DISPLAY_NTH_ONSCREEN_COUNTER(arg, a2, a3) end

-- DISPLAY_NTH_ONSCREEN_COUNTER_WITH_STRING
---@param arg integer
---@param a2 integer
---@param a3 integer
---@param a4 string
function Cmd.DISPLAY_NTH_ONSCREEN_COUNTER_WITH_STRING(arg, a2, a3, a4) end

-- ADD_SET_PIECE
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 number
---@param a10 number
---@param a11 number
---@param a12 number
---@param a13 number
function Cmd.ADD_SET_PIECE(arg, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13) end

-- SET_EXTRA_COLOURS
---@param arg integer
---@param a2 integer
function Cmd.SET_EXTRA_COLOURS(arg, a2) end

-- CLEAR_EXTRA_COLOURS
---@param arg integer
function Cmd.CLEAR_EXTRA_COLOURS(arg) end

-- CLOSE_CAR_BOOT
---@param arg integer
function Cmd.CLOSE_CAR_BOOT(arg) end

-- GET_WHEELIE_STATS
---@param arg integer
---@return integer
---@return number
---@return integer
---@return number
---@return integer
---@return number
function Cmd.GET_WHEELIE_STATS(arg) end

-- DISARM_CHAR
---@param arg integer
function Cmd.DISARM_CHAR(arg) end

-- BURST_CAR_TYRE
---@param arg integer
---@param a2 integer
function Cmd.BURST_CAR_TYRE(arg, a2) end

-- IS_CHAR_OBJ_NO_OBJ
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_OBJ_NO_OBJ(arg) end

-- IS_PLAYER_WEARING
---@param arg integer
---@param a2 string
---@return boolean
function Cmd.IS_PLAYER_WEARING(arg, a2) end

-- SET_PLAYER_CAN_DO_DRIVE_BY
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_CAN_DO_DRIVE_BY(arg, a2) end

-- SET_CHAR_OBJ_SPRINT_TO_COORD
---@param arg integer
---@param a2 number
---@param a3 number
function Cmd.SET_CHAR_OBJ_SPRINT_TO_COORD(arg, a2, a3) end

-- CREATE_SWAT_ROPE
---@param arg number
---@param a2 number
---@param a3 number
function Cmd.CREATE_SWAT_ROPE(arg, a2, a3) end

-- SET_FIRST_PERSON_CONTROL_CAMERA
function Cmd.SET_FIRST_PERSON_CONTROL_CAMERA() end

-- GET_NEAREST_TYRE_TO_POINT
---@param arg integer
---@param a2 number
---@param a3 number
---@return integer
function Cmd.GET_NEAREST_TYRE_TO_POINT(arg, a2, a3) end

-- SET_CAR_MODEL_COMPONENTS
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CAR_MODEL_COMPONENTS(arg, a2, a3) end

-- SWITCH_LIFT_CAMERA
---@param arg integer
function Cmd.SWITCH_LIFT_CAMERA(arg) end

-- CLOSE_ALL_CAR_DOORS
---@param arg integer
function Cmd.CLOSE_ALL_CAR_DOORS(arg) end

-- GET_DISTANCE_BETWEEN_COORDS_2D
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@return number
function Cmd.GET_DISTANCE_BETWEEN_COORDS_2D(arg, a2, a3, a4) end

-- GET_DISTANCE_BETWEEN_COORDS_3D
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@return number
function Cmd.GET_DISTANCE_BETWEEN_COORDS_3D(arg, a2, a3, a4, a5, a6) end

-- POP_CAR_BOOT_USING_PHYSICS
---@param arg integer
function Cmd.POP_CAR_BOOT_USING_PHYSICS(arg) end

-- SET_FIRST_PERSON_WEAPON_CAMERA
function Cmd.SET_FIRST_PERSON_WEAPON_CAMERA() end

-- IS_CHAR_LEAVING_VEHICLE_TO_DIE
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_LEAVING_VEHICLE_TO_DIE(arg) end

-- SORT_OUT_OBJECT_COLLISION_WITH_CAR
---@param arg integer
---@param a2 integer
function Cmd.SORT_OUT_OBJECT_COLLISION_WITH_CAR(arg, a2) end

-- GET_MAX_WANTED_LEVEL
---@return integer
function Cmd.GET_MAX_WANTED_LEVEL() end

-- IS_CHAR_WANDER_PATH_CLEAR
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@return boolean
function Cmd.IS_CHAR_WANDER_PATH_CLEAR(arg, a2, a3, a4, a5) end

-- PRINT_HELP_WITH_NUMBER
---@param arg string
---@param a2 integer
function Cmd.PRINT_HELP_WITH_NUMBER(arg, a2) end

-- PRINT_HELP_FOREVER
---@param arg string
function Cmd.PRINT_HELP_FOREVER(arg) end

-- PRINT_HELP_FOREVER_WITH_NUMBER
---@param arg string
---@param a2 integer
function Cmd.PRINT_HELP_FOREVER_WITH_NUMBER(arg, a2) end

-- SET_CHAR_CAN_BE_DAMAGED_BY_MEMBERS_OF_GANG
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.SET_CHAR_CAN_BE_DAMAGED_BY_MEMBERS_OF_GANG(arg, a2, a3) end

-- LOAD_AND_LAUNCH_MISSION_EXCLUSIVE
function Cmd.LOAD_AND_LAUNCH_MISSION_EXCLUSIVE() end

-- IS_MISSION_AUDIO_PLAYING
---@param arg integer
---@return boolean
function Cmd.IS_MISSION_AUDIO_PLAYING(arg) end

-- CREATE_LOCKED_PROPERTY_PICKUP
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 string
---@return integer
function Cmd.CREATE_LOCKED_PROPERTY_PICKUP(arg, a2, a3, a4) end

-- CREATE_FORSALE_PROPERTY_PICKUP
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@param a5 string
---@return integer
function Cmd.CREATE_FORSALE_PROPERTY_PICKUP(arg, a2, a3, a4, a5) end

-- FREEZE_CAR_POSITION
---@param arg integer
---@param a2 integer
function Cmd.FREEZE_CAR_POSITION(arg, a2) end

-- HAS_CHAR_BEEN_DAMAGED_BY_CHAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CHAR_BEEN_DAMAGED_BY_CHAR(arg, a2) end

-- HAS_CHAR_BEEN_DAMAGED_BY_CAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CHAR_BEEN_DAMAGED_BY_CAR(arg, a2) end

-- HAS_CAR_BEEN_DAMAGED_BY_CHAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CAR_BEEN_DAMAGED_BY_CHAR(arg, a2) end

-- HAS_CAR_BEEN_DAMAGED_BY_CAR
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.HAS_CAR_BEEN_DAMAGED_BY_CAR(arg, a2) end

-- GET_RADIO_CHANNEL
---@return integer
function Cmd.GET_RADIO_CHANNEL() end

-- DISPLAY_TEXT_WITH_3_NUMBERS
---@param arg number
---@param a2 number
---@param a3 string
---@param a4 integer
---@param a5 integer
---@param a6 integer
function Cmd.DISPLAY_TEXT_WITH_3_NUMBERS(arg, a2, a3, a4, a5, a6) end

-- IS_CAR_DROWNING_IN_WATER
---@param arg integer
---@return boolean
function Cmd.IS_CAR_DROWNING_IN_WATER(arg) end

-- IS_CHAR_DROWNING_IN_WATER
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_DROWNING_IN_WATER(arg) end

-- DISABLE_CUTSCENE_SHADOWS
function Cmd.DISABLE_CUTSCENE_SHADOWS() end

-- HAS_GLASS_BEEN_SHATTERED_NEARBY
---@param arg number
---@param a2 number
---@param a3 number
---@return boolean
function Cmd.HAS_GLASS_BEEN_SHATTERED_NEARBY(arg, a2, a3) end

-- ATTACH_CUTSCENE_OBJECT_TO_BONE
---@param arg integer
---@param a2 integer
---@param a3 integer
function Cmd.ATTACH_CUTSCENE_OBJECT_TO_BONE(arg, a2, a3) end

-- ATTACH_CUTSCENE_OBJECT_TO_COMPONENT
---@param arg integer
---@param a2 integer
---@param a3 string
function Cmd.ATTACH_CUTSCENE_OBJECT_TO_COMPONENT(arg, a2, a3) end

-- SET_CHAR_STAY_IN_CAR_WHEN_JACKED
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_STAY_IN_CAR_WHEN_JACKED(arg, a2) end

-- IS_MISSION_AUDIO_LOADING
---@param arg integer
---@return boolean
function Cmd.IS_MISSION_AUDIO_LOADING(arg) end

-- ADD_MONEY_SPENT_ON_WEAPONS
---@param arg integer
function Cmd.ADD_MONEY_SPENT_ON_WEAPONS(arg) end

-- ADD_MONEY_SPENT_ON_PROPERTY
---@param arg integer
function Cmd.ADD_MONEY_SPENT_ON_PROPERTY(arg) end

-- ADD_MONEY_SPENT_ON_AUTO_PAINTING
---@param arg integer
function Cmd.ADD_MONEY_SPENT_ON_AUTO_PAINTING(arg) end

-- SET_CHAR_ANSWERING_MOBILE
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_ANSWERING_MOBILE(arg, a2) end

-- SET_PLAYER_DRUNKENNESS
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_DRUNKENNESS(arg, a2) end

-- GET_PLAYER_DRUNKENNESS
---@param arg integer
---@return integer
function Cmd.GET_PLAYER_DRUNKENNESS(arg) end

-- SET_PLAYER_DRUG_LEVEL
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_DRUG_LEVEL(arg, a2) end

-- GET_PLAYER_DRUG_LEVEL
---@param arg integer
---@return integer
function Cmd.GET_PLAYER_DRUG_LEVEL(arg) end

-- ADD_LOAN_SHARK_VISITS
---@param arg integer
function Cmd.ADD_LOAN_SHARK_VISITS(arg) end

-- ADD_STORES_KNOCKED_OFF
---@param arg integer
function Cmd.ADD_STORES_KNOCKED_OFF(arg) end

-- ADD_MOVIE_STUNTS
---@param arg integer
function Cmd.ADD_MOVIE_STUNTS(arg) end

-- ADD_NUMBER_OF_ASSASSINATIONS
---@param arg integer
function Cmd.ADD_NUMBER_OF_ASSASSINATIONS(arg) end

-- ADD_PIZZAS_DELIVERED
---@param arg integer
function Cmd.ADD_PIZZAS_DELIVERED(arg) end

-- ADD_GARBAGE_PICKUPS
---@param arg integer
function Cmd.ADD_GARBAGE_PICKUPS(arg) end

-- ADD_ICE_CREAMS_SOLD
---@param arg integer
function Cmd.ADD_ICE_CREAMS_SOLD(arg) end

-- SET_TOP_SHOOTING_RANGE_SCORE
---@param arg integer
function Cmd.SET_TOP_SHOOTING_RANGE_SCORE(arg) end

-- ADD_SHOOTING_RANGE_RANK
---@param arg integer
function Cmd.ADD_SHOOTING_RANGE_RANK(arg) end

-- ADD_MONEY_SPENT_ON_GAMBLING
---@param arg integer
function Cmd.ADD_MONEY_SPENT_ON_GAMBLING(arg) end

-- ADD_MONEY_WON_ON_GAMBLING
---@param arg integer
function Cmd.ADD_MONEY_WON_ON_GAMBLING(arg) end

-- SET_LARGEST_GAMBLING_WIN
---@param arg integer
function Cmd.SET_LARGEST_GAMBLING_WIN(arg) end

-- SET_CHAR_IN_PLAYERS_GROUP_CAN_FIGHT
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_IN_PLAYERS_GROUP_CAN_FIGHT(arg, a2) end

-- CLEAR_CHAR_WAIT_STATE
---@param arg integer
function Cmd.CLEAR_CHAR_WAIT_STATE(arg) end

-- GET_RANDOM_CAR_OF_TYPE_IN_AREA_NO_SAVE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@return integer
function Cmd.GET_RANDOM_CAR_OF_TYPE_IN_AREA_NO_SAVE(arg, a2, a3, a4, a5) end

-- SET_CAN_BURST_CAR_TYRES
---@param arg integer
---@param a2 integer
function Cmd.SET_CAN_BURST_CAR_TYRES(arg, a2) end

-- SET_PLAYER_AUTO_AIM
---@param arg integer
---@param a2 integer
function Cmd.SET_PLAYER_AUTO_AIM(arg, a2) end

-- FIRE_HUNTER_GUN
---@param arg integer
function Cmd.FIRE_HUNTER_GUN(arg) end

-- SET_PROPERTY_AS_OWNED
---@param arg integer
function Cmd.SET_PROPERTY_AS_OWNED(arg) end

-- ADD_BLOOD_RING_KILLS
---@param arg integer
function Cmd.ADD_BLOOD_RING_KILLS(arg) end

-- SET_LONGEST_TIME_IN_BLOOD_RING
---@param arg integer
function Cmd.SET_LONGEST_TIME_IN_BLOOD_RING(arg) end

-- REMOVE_EVERYTHING_FOR_HUGE_CUTSCENE
function Cmd.REMOVE_EVERYTHING_FOR_HUGE_CUTSCENE() end

-- IS_PLAYER_TOUCHING_VEHICLE
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_PLAYER_TOUCHING_VEHICLE(arg, a2) end

-- IS_CHAR_TOUCHING_VEHICLE
---@param arg integer
---@param a2 integer
---@return boolean
function Cmd.IS_CHAR_TOUCHING_VEHICLE(arg, a2) end

-- CHECK_FOR_PED_MODEL_AROUND_PLAYER
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
---@return boolean
function Cmd.CHECK_FOR_PED_MODEL_AROUND_PLAYER(arg, a2, a3, a4, a5, a6) end

-- CLEAR_CHAR_FOLLOW_PATH
---@param arg integer
function Cmd.CLEAR_CHAR_FOLLOW_PATH(arg) end

-- SET_CHAR_CAN_BE_SHOT_IN_VEHICLE
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_CAN_BE_SHOT_IN_VEHICLE(arg, a2) end

-- ATTACH_CUTSCENE_OBJECT_TO_VEHICLE
---@param arg integer
---@param a2 integer
function Cmd.ATTACH_CUTSCENE_OBJECT_TO_VEHICLE(arg, a2) end

-- LOAD_MISSION_TEXT
---@param arg string
function Cmd.LOAD_MISSION_TEXT(arg) end

-- SET_TONIGHTS_EVENT
---@param arg integer
function Cmd.SET_TONIGHTS_EVENT(arg) end

-- CLEAR_CHAR_LAST_DAMAGE_ENTITY
---@param arg integer
function Cmd.CLEAR_CHAR_LAST_DAMAGE_ENTITY(arg) end

-- CLEAR_CAR_LAST_DAMAGE_ENTITY
---@param arg integer
function Cmd.CLEAR_CAR_LAST_DAMAGE_ENTITY(arg) end

-- FREEZE_OBJECT_POSITION
---@param arg integer
---@param a2 integer
function Cmd.FREEZE_OBJECT_POSITION(arg, a2) end

-- SET_PLAYER_HAS_MET_DEBBIE_HARRY
---@param arg integer
function Cmd.SET_PLAYER_HAS_MET_DEBBIE_HARRY(arg) end

-- SET_RIOT_INTENSITY
---@param arg integer
function Cmd.SET_RIOT_INTENSITY(arg) end

-- IS_CAR_IN_ANGLED_AREA_2D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 integer
---@return boolean
function Cmd.IS_CAR_IN_ANGLED_AREA_2D(arg, a2, a3, a4, a5, a6, a7) end

-- IS_CAR_IN_ANGLED_AREA_3D
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@param a9 integer
---@return boolean
function Cmd.IS_CAR_IN_ANGLED_AREA_3D(arg, a2, a3, a4, a5, a6, a7, a8, a9) end

-- REMOVE_WEAPON_FROM_CHAR
---@param arg integer
---@param a2 integer
function Cmd.REMOVE_WEAPON_FROM_CHAR(arg, a2) end

-- SET_UP_TAXI_SHORTCUT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
function Cmd.SET_UP_TAXI_SHORTCUT(arg, a2, a3, a4, a5, a6, a7, a8) end

-- CLEAR_TAXI_SHORTCUT
function Cmd.CLEAR_TAXI_SHORTCUT() end

-- SET_CHAR_OBJ_GOTO_CAR_ON_FOOT
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_OBJ_GOTO_CAR_ON_FOOT(arg, a2) end

-- GET_CLOSEST_WATER_NODE
---@param arg number
---@param a2 number
---@param a3 number
---@return number
---@return number
---@return number
function Cmd.GET_CLOSEST_WATER_NODE(arg, a2, a3) end

-- ADD_PORN_LEAFLET_TO_RUBBISH
---@param arg integer
function Cmd.ADD_PORN_LEAFLET_TO_RUBBISH(arg) end

-- CREATE_CLOTHES_PICKUP
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return integer
function Cmd.CREATE_CLOTHES_PICKUP(arg, a2, a3, a4) end

-- CHANGE_BLIP_THRESHOLD
---@param arg integer
---@param a2 number
---@param a3 number
function Cmd.CHANGE_BLIP_THRESHOLD(arg, a2, a3) end

-- MAKE_PLAYER_FIRE_PROOF
---@param arg integer
---@param a2 integer
function Cmd.MAKE_PLAYER_FIRE_PROOF(arg, a2) end

-- INCREASE_PLAYER_MAX_HEALTH
---@param arg integer
---@param a2 integer
function Cmd.INCREASE_PLAYER_MAX_HEALTH(arg, a2) end

-- INCREASE_PLAYER_MAX_ARMOUR
---@param arg integer
---@param a2 integer
function Cmd.INCREASE_PLAYER_MAX_ARMOUR(arg, a2) end

-- CREATE_RANDOM_CHAR_AS_DRIVER
---@param arg integer
---@return integer
function Cmd.CREATE_RANDOM_CHAR_AS_DRIVER(arg) end

-- CREATE_RANDOM_CHAR_AS_PASSENGER
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.CREATE_RANDOM_CHAR_AS_PASSENGER(arg, a2) end

-- SET_CHAR_IGNORE_THREATS_BEHIND_OBJECTS
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_IGNORE_THREATS_BEHIND_OBJECTS(arg, a2) end

-- ENSURE_PLAYER_HAS_DRIVE_BY_WEAPON
---@param arg integer
---@param a2 integer
function Cmd.ENSURE_PLAYER_HAS_DRIVE_BY_WEAPON(arg, a2) end

-- MAKE_HELI_COME_CRASHING_DOWN
---@param arg integer
function Cmd.MAKE_HELI_COME_CRASHING_DOWN(arg) end

-- ADD_EXPLOSION_NO_SOUND
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
function Cmd.ADD_EXPLOSION_NO_SOUND(arg, a2, a3, a4) end

-- SET_OBJECT_AREA_VISIBLE
---@param arg integer
---@param a2 integer
function Cmd.SET_OBJECT_AREA_VISIBLE(arg, a2) end

-- WAS_VEHICLE_EVER_POLICE
---@param arg integer
---@return boolean
function Cmd.WAS_VEHICLE_EVER_POLICE(arg) end

-- SET_CHAR_NEVER_TARGETTED
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_NEVER_TARGETTED(arg, a2) end

-- LOAD_UNCOMPRESSED_ANIM
---@param arg string
function Cmd.LOAD_UNCOMPRESSED_ANIM(arg) end

-- WAS_CUTSCENE_SKIPPED
---@return boolean
function Cmd.WAS_CUTSCENE_SKIPPED() end

-- SET_CHAR_CROUCH_WHEN_THREATENED
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_CROUCH_WHEN_THREATENED(arg, a2) end

-- IS_CHAR_IN_ANY_POLICE_VEHICLE
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_IN_ANY_POLICE_VEHICLE(arg) end

-- DOES_CHAR_EXIST
---@param arg integer
---@return boolean
function Cmd.DOES_CHAR_EXIST(arg) end

-- DOES_VEHICLE_EXIST
---@param arg integer
---@return boolean
function Cmd.DOES_VEHICLE_EXIST(arg) end

-- ADD_SHORT_RANGE_BLIP_FOR_CONTACT_POINT
---@param arg number
---@param a2 number
---@param a3 number
---@return integer
function Cmd.ADD_SHORT_RANGE_BLIP_FOR_CONTACT_POINT(arg, a2, a3) end

-- ADD_SHORT_RANGE_SPRITE_BLIP_FOR_CONTACT_POINT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 integer
---@return integer
function Cmd.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_CONTACT_POINT(arg, a2, a3, a4) end

-- IS_CHAR_STUCK
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_STUCK(arg) end

-- SET_ALL_TAXIS_HAVE_NITRO
---@param arg integer
function Cmd.SET_ALL_TAXIS_HAVE_NITRO(arg) end

-- SET_CHAR_STOP_SHOOT_DONT_SEEK_ENTITY
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_STOP_SHOOT_DONT_SEEK_ENTITY(arg, a2) end

-- FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION
---@param arg integer
---@param a2 integer
function Cmd.FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION(arg, a2) end

-- FREEZE_CHAR_POSITION_AND_DONT_LOAD_COLLISION
---@param arg integer
---@param a2 integer
function Cmd.FREEZE_CHAR_POSITION_AND_DONT_LOAD_COLLISION(arg, a2) end

-- FREEZE_OBJECT_POSITION_AND_DONT_LOAD_COLLISION
---@param arg integer
---@param a2 integer
function Cmd.FREEZE_OBJECT_POSITION_AND_DONT_LOAD_COLLISION(arg, a2) end

-- SET_FADE_AND_JUMPCUT_AFTER_RC_EXPLOSION
---@param arg integer
function Cmd.SET_FADE_AND_JUMPCUT_AFTER_RC_EXPLOSION(arg) end

-- REGISTER_VIGILANTE_LEVEL
---@param arg integer
function Cmd.REGISTER_VIGILANTE_LEVEL(arg) end

-- CLEAR_ALL_CHAR_ANIMS
---@param arg integer
function Cmd.CLEAR_ALL_CHAR_ANIMS(arg) end

-- SET_MAXIMUM_NUMBER_OF_CARS_IN_GARAGE
---@param arg integer
---@param a2 integer
function Cmd.SET_MAXIMUM_NUMBER_OF_CARS_IN_GARAGE(arg, a2) end

-- WANTED_STARS_ARE_FLASHING
---@return boolean
function Cmd.WANTED_STARS_ARE_FLASHING() end

-- SET_ALLOW_HURRICANES
---@param arg integer
function Cmd.SET_ALLOW_HURRICANES(arg) end

-- PLAY_ANNOUNCEMENT
---@param arg integer
function Cmd.PLAY_ANNOUNCEMENT(arg) end

-- SET_PLAYER_IS_IN_STADIUM
---@param arg integer
function Cmd.SET_PLAYER_IS_IN_STADIUM(arg) end

-- GET_BUS_FARES_COLLECTED_BY_PLAYER
---@param arg integer
---@return integer
function Cmd.GET_BUS_FARES_COLLECTED_BY_PLAYER(arg) end

-- SET_CHAR_OBJ_BUY_ICE_CREAM
---@param arg integer
---@param a2 integer
---@return integer
function Cmd.SET_CHAR_OBJ_BUY_ICE_CREAM(arg, a2) end

-- DISPLAY_RADAR
---@param arg integer
function Cmd.DISPLAY_RADAR(arg) end

-- REGISTER_BEST_POSITION
---@param arg integer
---@param a2 integer
function Cmd.REGISTER_BEST_POSITION(arg, a2) end

-- IS_PLAYER_IN_INFO_ZONE
---@param arg integer
---@param a2 string
---@return boolean
function Cmd.IS_PLAYER_IN_INFO_ZONE(arg, a2) end

-- CLEAR_CHAR_ICE_CREAM_PURCHASE
---@param arg integer
function Cmd.CLEAR_CHAR_ICE_CREAM_PURCHASE(arg) end

-- IS_IN_CAR_FIRE_BUTTON_PRESSED
---@return boolean
function Cmd.IS_IN_CAR_FIRE_BUTTON_PRESSED() end

-- HAS_CHAR_ATTEMPTED_ATTRACTOR
---@param arg integer
---@return boolean
function Cmd.HAS_CHAR_ATTEMPTED_ATTRACTOR(arg) end

-- SET_LOAD_COLLISION_FOR_CAR_FLAG
---@param arg integer
---@param a2 integer
function Cmd.SET_LOAD_COLLISION_FOR_CAR_FLAG(arg, a2) end

-- SET_LOAD_COLLISION_FOR_CHAR_FLAG
---@param arg integer
---@param a2 integer
function Cmd.SET_LOAD_COLLISION_FOR_CHAR_FLAG(arg, a2) end

-- SET_LOAD_COLLISION_FOR_OBJECT_FLAG
---@param arg integer
---@param a2 integer
function Cmd.SET_LOAD_COLLISION_FOR_OBJECT_FLAG(arg, a2) end

-- ADD_BIG_GUN_FLASH
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
function Cmd.ADD_BIG_GUN_FLASH(arg, a2, a3, a4, a5, a6) end

-- HAS_CHAR_BOUGHT_ICE_CREAM
---@param arg integer
---@return boolean
function Cmd.HAS_CHAR_BOUGHT_ICE_CREAM(arg) end

-- GET_PROGRESS_PERCENTAGE
---@return number
function Cmd.GET_PROGRESS_PERCENTAGE() end

-- SET_SHORTCUT_PICKUP_POINT
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_SHORTCUT_PICKUP_POINT(arg, a2, a3, a4) end

-- SET_SHORTCUT_DROPOFF_POINT_FOR_MISSION
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_SHORTCUT_DROPOFF_POINT_FOR_MISSION(arg, a2, a3, a4) end

-- GET_RANDOM_ICE_CREAM_CUSTOMER_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 integer
---@param a6 integer
---@param a7 integer
---@return integer
function Cmd.GET_RANDOM_ICE_CREAM_CUSTOMER_IN_AREA(arg, a2, a3, a4, a5, a6, a7) end

-- GET_RANDOM_ICE_CREAM_CUSTOMER_IN_ZONE
---@param arg string
---@param a2 integer
---@param a3 integer
---@param a4 integer
---@return integer
function Cmd.GET_RANDOM_ICE_CREAM_CUSTOMER_IN_ZONE(arg, a2, a3, a4) end

-- UNLOCK_ALL_CAR_DOORS_IN_AREA
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.UNLOCK_ALL_CAR_DOORS_IN_AREA(arg, a2, a3, a4) end

-- SET_GANG_ATTACK_PLAYER_WITH_COPS
---@param arg integer
---@param a2 integer
function Cmd.SET_GANG_ATTACK_PLAYER_WITH_COPS(arg, a2) end

-- SET_CHAR_FRIGHTENED_IN_JACKED_CAR
---@param arg integer
---@param a2 integer
function Cmd.SET_CHAR_FRIGHTENED_IN_JACKED_CAR(arg, a2) end

-- SET_VEHICLE_TO_FADE_IN
---@param arg integer
---@param a2 integer
function Cmd.SET_VEHICLE_TO_FADE_IN(arg, a2) end

-- REGISTER_ODDJOB_MISSION_PASSED
function Cmd.REGISTER_ODDJOB_MISSION_PASSED() end

-- IS_PLAYER_IN_SHORTCUT_TAXI
---@param arg integer
---@return boolean
function Cmd.IS_PLAYER_IN_SHORTCUT_TAXI(arg) end

-- IS_CHAR_DUCKING
---@param arg integer
---@return boolean
function Cmd.IS_CHAR_DUCKING(arg) end

-- CREATE_DUST_EFFECT_FOR_CUTSCENE_HELI
---@param arg integer
---@param a2 number
---@param a3 integer
function Cmd.CREATE_DUST_EFFECT_FOR_CUTSCENE_HELI(arg, a2, a3) end

-- REGISTER_FIRE_LEVEL
---@param arg integer
function Cmd.REGISTER_FIRE_LEVEL(arg) end

-- IS_AUSTRALIAN_GAME
---@return boolean
function Cmd.IS_AUSTRALIAN_GAME() end

-- DISARM_CAR_BOMB
---@param arg integer
function Cmd.DISARM_CAR_BOMB(arg) end

-- IS_JAPANESE_GAME
---@return boolean
function Cmd.IS_JAPANESE_GAME() end

-- SHUFFLE_CARD_DECKS
---@param arg integer
function Cmd.SHUFFLE_CARD_DECKS(arg) end

-- FETCH_NEXT_CARD
---@return integer
function Cmd.FETCH_NEXT_CARD() end

-- GET_OBJECT_VELOCITY
---@param arg integer
---@return number
---@return number
---@return number
function Cmd.GET_OBJECT_VELOCITY(arg) end

-- IS_DEBUG_CAMERA_ON
---@return boolean
function Cmd.IS_DEBUG_CAMERA_ON() end

-- ADD_TO_OBJECT_ROTATION_VELOCITY
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.ADD_TO_OBJECT_ROTATION_VELOCITY(arg, a2, a3, a4) end

-- SET_OBJECT_ROTATION_VELOCITY
---@param arg integer
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.SET_OBJECT_ROTATION_VELOCITY(arg, a2, a3, a4) end

-- IS_OBJECT_STATIC
---@param arg integer
---@return boolean
function Cmd.IS_OBJECT_STATIC(arg) end

-- GET_ANGLE_BETWEEN_2D_VECTORS
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@return number
function Cmd.GET_ANGLE_BETWEEN_2D_VECTORS(arg, a2, a3, a4) end

-- DO_2D_RECTANGLES_COLLIDE
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
---@param a5 number
---@param a6 number
---@param a7 number
---@param a8 number
---@return boolean
function Cmd.DO_2D_RECTANGLES_COLLIDE(arg, a2, a3, a4, a5, a6, a7, a8) end

-- GET_OBJECT_ROTATION_VELOCITY
---@param arg integer
---@return number
---@return number
---@return number
function Cmd.GET_OBJECT_ROTATION_VELOCITY(arg) end

-- ADD_VELOCITY_RELATIVE_TO_OBJECT_VELOCITY
---@param arg number
---@param a2 number
---@param a3 number
---@param a4 number
function Cmd.ADD_VELOCITY_RELATIVE_TO_OBJECT_VELOCITY(arg, a2, a3, a4) end

-- GET_OBJECT_SPEED
---@param arg integer
---@return number
function Cmd.GET_OBJECT_SPEED(arg) end

-- MARK_CUTSCENE_START
function Cmd.MARK_CUTSCENE_START() end

-- MARK_CUTSCENE_END
function Cmd.MARK_CUTSCENE_END() end

-- CUTSCENE_SCROLL
function Cmd.CUTSCENE_SCROLL() end

-- IS_MISSION_SKIP
---@return integer
function Cmd.IS_MISSION_SKIP() end

-- SET_IN_AMMUNATION
---@param arg integer
function Cmd.SET_IN_AMMUNATION(arg) end

-- DO_SAVE_GAME
---@param arg integer
function Cmd.DO_SAVE_GAME(arg) end

-- IS_RETRY
---@return integer
function Cmd.IS_RETRY() end

-- DUMMY
function Cmd.DUMMY() end

