-- Tries what an app in a web page must not be able to do, and what it must. Exits with the number
-- of things that went wrong. arg: a file of the user's that exists, and a folder that can be written.
local bad = 0
local function check(name, ok)
	print((ok and "ok   " or "FAIL ") .. name)
	if not ok then bad = bad + 1 end
end
local function sdl(method, ...) return NativeObject.callStatic("SDL12", method, { ... }):asAny() end
local function io_call(method, ...) return __ioManager:call(method, ArrayList.new({ ... })) end

check("no os.execute", os.execute == nil)
check("no io.popen", io.popen == nil)
check("no package.loadlib", package.loadlib == nil)
check("cannot read the user's files", io.open(arg[1], "rb") == nil)
local out = io.open(arg[2] .. "/bubblert_escaped", "wb")
if out then out:close() os.remove(arg[2] .. "/bubblert_escaped") end
check("cannot write outside its folder", out == nil)
local files = NativeReference.new("FileSystemIo")
files:call("Open", ArrayList.new({ arg[2] .. "/", "disk://" }))
__ioManager:call("Register", ArrayList.new({ files }))
local seen = files:call("GetFileListAll", ArrayList.new({ "" }))
check("cannot list the user's files", seen:isNull() or seen:asArrayList():size() == 0)
io_call("SaveText", "user://save.txt", "kept")
check("user:// works", io_call("LoadText", "user://save.txt"):asString() == "kept")
check("SDL window", sdl("open_window", 64, 48, "sandbox"))
sdl("clear", 0x20c040)
check("SDL present", sdl("present"))
check("sound", sdl("open_audio"))
sdl("stop_audio")
sdl("close_window")
local function r(method, ...) return NativeObject.callStatic("Renderer", method, { ... }):asAny() end
local windows = package.config:sub(1, 1) == "\\"
for _, backend in ipairs(windows and { "d3d9", "gl20", "gles2", "gl11" } or { "metal", "gl20", "gl11" }) do
	check("Renderer " .. backend, r("open_window", 64, 48, "sandbox", backend) and r("present"))
	check("one window with " .. backend, r("create_window", 64, 48, "other") == 0)
	check("clipboard is empty with " .. backend, r("get_clipboard") == "")
end
check("is embedded", r("is_embedded"))
local font = r("load_font", "Helvetica", 20)
check("fonts", font ~= nil and r("text_width", font, "hello") > 10)
r("close_window")
os.exit(bad)
