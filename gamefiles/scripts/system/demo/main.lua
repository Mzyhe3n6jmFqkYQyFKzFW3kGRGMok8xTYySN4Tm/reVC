-- the entry point of the demo folder
local helper = require("system.demo.helper")  -- scripts/system/demo/helper.lua
local util = require("core.util")            -- scripts/core/util.lua
print("demo loaded", helper.value, util.version, helper.greet("world"))
