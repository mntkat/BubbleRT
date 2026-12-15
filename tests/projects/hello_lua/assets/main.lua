-- A lua app: main.lua requires lib/util.lua from inside the package.
local util = require("lib.util")
local list = ArrayList.new({ 1, 2, 3 })
assert(util.sum(list) == 6)
local level = fizzlert.readfile("level.vscn.dat")
assert(level ~= nil and #level > 0, "resource converted to msgpack")
print("hello from " .. util.name)
result = "ok"
