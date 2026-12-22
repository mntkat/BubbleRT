-- A lua app with its sources in src (scriptdir) and its other files in assets.
local util = require("lib.util")
local data = bubblert.readfile("data.txt")
result = util.check(data and data:find("from assets", 1, true))
