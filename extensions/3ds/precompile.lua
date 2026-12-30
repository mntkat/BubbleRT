-- Run by build_3ds.py in this system's BubbleRT: compiles an app, whose packages are unpacked into a
-- folder each ("app" for app://), and writes what the compiler made and which files it asked for.
--
--   precompile.lua <fizzle.lua> <folder> <entry url> <output>
local compiler, folder, entry, output = arg[1], arg[2], arg[3], arg[4]

local function read(path)
	local f = io.open(path, "rb")
	if not f then return nil end
	local data = f:read("*a")
	f:close()
	return data
end

local fizzle = assert(loadstring(read(compiler), "@fizzle.lua"))("fizzle")
fizzle.onwarning = nil -- They were shown when the app was packed.
local files, seen = {}, {}
fizzle.setreader(function(path)
	if not seen[path] then
		seen[path] = true
		files[#files + 1] = path
	end
	return read(folder .. "/" .. (string.gsub(path, "://", "/")))
end)
local modules = assert(fizzle.compilefile(entry))

local out = {}
local function put(text) out[#out + 1] = #text .. "\n" .. text end
put(tostring(#files))
for _, path in ipairs(files) do put(path) end
put(fizzle.runtimesource)
for _, m in ipairs(modules) do
	put(m.name)
	put(m.source)
	put(m.lua)
end
local f = assert(io.open(output, "wb"))
f:write(table.concat(out))
f:close()
