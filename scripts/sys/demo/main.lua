-- the entry point of the demo folder
local helper = require("sys.demo.helper")   -- scripts/sys/demo/helper.lua
local util = require("lib.util")            -- scripts/lib/util.lua
print("demo loaded", helper.value, util.version, helper.greet("world"))
