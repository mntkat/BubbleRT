-- A lua app: requires lib/util.lua from inside the package, and uses Sunaba's IoInterface
-- system through __ioManager (app://, the hellolib:// library and user://).
local util = require("lib.util")
local list = ArrayList.new({ 1, 2, 3 })
assert(util.sum(list) == 6)
print("hello from " .. util.name)

local io = __ioManager
assert(io:getClass() == "IoManager")
assert(__appName == "hello_lua" and __appType == "executable")
assert(_LUAPATH == "app://main.lua")

local function call(method, ...)
	return io:call(method, ArrayList.new({ ... }))
end

-- app:// is the package
assert(call("FileExists", "app://main.lua"):asBool())
assert(call("LoadText", "app://lib/util.lua"):asString():find("M.sum", 1, true))
assert(call("LoadBytes", "app://level.vscn.dat"):asString():byte(1) == 0x82, "msgpack map")
local files = call("GetFileList", "app://", ".lua", true):asArrayList()
assert(files:size() == 2 and files:get(0):asString() == "app://lib/util.lua")
assert(call("IsVirtualPath", "app://main.lua"):asBool())
assert(call("DirectoryExists", "app://lib"):asBool())

-- a library mounted at its own rootUrl
local greet = assert(loadstring(call("LoadText", "hellolib://greet.lua"):asString()))()
assert(greet("lua") == "hello lua from hello_lib")
local urls = call("GetPathUrls"):asArrayList()
local mounted = {}
for i = 0, urls:size() - 1 do mounted[urls:get(i):asString()] = true end
-- plus the installed libraries (bubblert://)
assert(mounted["app://"] and mounted["hellolib://"] and mounted["user://"], "app://, hellolib:// and user://")

-- user:// is the app's data folder on disk
call("SaveText", "user://save.txt", "saved")
assert(call("LoadText", "user://save.txt"):asString() == "saved")
local made = call("CreateDirectory", "user://slots"):asInt()
assert(made == 0 or made == 2)
assert(call("GetFullPath", "user://save.txt"):asString():find("hello_lua/save.txt", 1, true))
call("DeleteFile", "user://save.txt")
assert(not call("FileExists", "user://save.txt"):asBool())

-- an IoInterface made from a script
local fsio = NativeReference.new("FileSystemIo")
fsio:call("Open", ArrayList.new({ call("GetFullPath", "user://slots"):asString(), "slots://" }))
io:call("Register", ArrayList.new({ fsio }))
call("SaveText", "slots://1.txt", "one")
assert(fsio:call("LoadText", ArrayList.new({ "slots://1.txt" })):asString() == "one")
io:call("Unregister", ArrayList.new({ fsio }))
assert(not call("FileExists", "slots://1.txt"):asBool())

result = "ok"
