-- Run by build.bat test. Each backend draws into a hidden window and the test reads the
-- pixels back. A backend that cannot start here (no Direct3D 9, no ES 2.0 driver or ANGLE)
-- is skipped, but at least one must run.
local function r(method, ...)
	return NativeObject.callStatic("Renderer", method, { ... }):asAny()
end

local HIDDEN = 1
local BLEND_ADD = 2
local CULL_BACK, CULL_FRONT = 1, 2

local function near(got, want, tolerance, what)
	tolerance = tolerance or 4
	assert(got and got >= 0, what .. ": no pixel (" .. tostring(r("get_error")) .. ")")
	for shift = 0, 16, 8 do
		local a = math.floor(got / 2 ^ shift) % 256
		local b = math.floor(want / 2 ^ shift) % 256
		if math.abs(a - b) > tolerance then
			error(string.format("%s: got %06x, expected %06x", what, got, want), 2)
		end
	end
end

-- Arguments are checked before there is a window.
assert(r("is_open") == false)
assert(r("fill_rect", 0, 0, 1, 1, 0) == false and #r("get_error") > 0)
assert(r("open_window", 32, 32, "x", "nonsense", HIDDEN) == false)
assert(r("get_error"):find("nonsense"), r("get_error"))
assert(r("open_window", 0, 32, "x") == false)
local backends = r("get_backends")
assert(#backends == 4, "four backends")

-- Textures and meshes can be made before a window opens.
local function rgba(...)
	local out = {}
	for i, c in ipairs({ ... }) do
		out[i] = string.char(math.floor(c / 65536) % 256, math.floor(c / 256) % 256, c % 256, 255)
	end
	return table.concat(out)
end
local checker = assert(r("create_texture", 2, 2, rgba(0xff0000, 0x00ff00, 0x0000ff, 0xffffff)), r("get_error"))
local strip = assert(r("create_texture", 3, 1, rgba(0xff0000, 0x00ff00, 0x0000ff)))
assert(r("texture_width", strip) == 3 and r("texture_height", strip) == 1)
assert(r("create_texture", 2, 2, "short") == nil)
local white = assert(r("create_texture", 4, 4))
-- A 2x1 24-bit BMP, magenta and green, with a magenta color key.
local function le32(n)
	return string.char(n % 256, math.floor(n / 256) % 256, math.floor(n / 65536) % 256, math.floor(n / 16777216) % 256)
end
local bmp = "BM" .. le32(62) .. le32(0) .. le32(54) .. le32(40) .. le32(2) .. le32(1) ..
	string.char(1, 0, 24, 0) .. le32(0) .. le32(8) .. string.rep("\0", 16) ..
	string.char(255, 0, 255, 0, 255, 0, 0, 0)
local keyed = assert(r("load_bmp", bmp, 0xff00ff), r("get_error"))
assert(r("load_bmp", "not a bmp") == nil)
local cube = assert(r("mesh_cube", 1, 0x00ff00))
local white_cube = assert(r("mesh_cube"))
assert(r("mesh_vertex_count", cube) == 24)
assert(r("mesh_sphere", 0.5, 12, 8) and r("mesh_plane", 2, 2, 4))
local triangle = assert(r("create_mesh", ArrayList.new({
	-1, -1, 0, 0, 0, 1, 0, 0, 0xffff00,
	1, -1, 0, 0, 0, 1, 1, 0, 0xffff00,
	0, 1, 0, 0, 0, 1, 0.5, 1, 0xffff00,
}), ArrayList.new({ 0, 1, 2 })), r("get_error"))
assert(r("create_mesh", ArrayList.new({ 1, 2, 3 })) == nil)
assert(r("create_mesh", ArrayList.new({ 0, 0, 0, 0, 0, 1, 0, 0, 0 }), ArrayList.new({ 0, 5, 0 })) == nil)

local W, H = 64, 48
local BG = 0x102030

local function check_backend(name)
	assert(r("open_window", W, H, "renderer test", name, HIDDEN), r("get_error"))
	assert(r("get_backend") == name)
	local info = r("get_info")
	assert(info.backend == name and info.max_texture_size >= 64)
	assert(r("get_width") == W and r("get_height") == H)

	-- 2D: clear, exact rectangle edges, alpha blending.
	assert(r("clear", BG))
	near(r("get_pixel", 0, 0), BG, 4, name .. " clear")
	assert(r("fill_rect", 10, 10, 20, 20, 0xff0000))
	near(r("get_pixel", 10, 10), 0xff0000, 4, name .. " rect top-left")
	near(r("get_pixel", 29, 29), 0xff0000, 4, name .. " rect bottom-right")
	near(r("get_pixel", 30, 20), BG, 4, name .. " right of rect")
	near(r("get_pixel", 20, 9), BG, 4, name .. " above rect")
	assert(r("fill_rect", 40, 0, 10, 10, 0x0000ff, 0.5))
	near(r("get_pixel", 45, 5), 0x081097, 4, name .. " alpha blend")
	assert(r("fill_rect", 40, 0, 10, 10, 0x0000ff, 2) == false)
	assert(r("fill_rect", 0, 0, 1, 1, 0x1000000) == false)

	-- Textures: v = 0 is the top row, nearest filtering, color keys, tints, any size.
	assert(r("draw_texture", checker, 0, 30, 8, 8))
	near(r("get_pixel", 1, 31), 0xff0000, 4, name .. " texel top-left")
	near(r("get_pixel", 6, 31), 0x00ff00, 4, name .. " texel top-right")
	near(r("get_pixel", 1, 36), 0x0000ff, 4, name .. " texel bottom-left")
	near(r("get_pixel", 6, 36), 0xffffff, 4, name .. " texel bottom-right")
	assert(r("draw_texture", strip, 10, 40, 6, 2))
	near(r("get_pixel", 11, 40), 0xff0000, 4, name .. " npot left")
	near(r("get_pixel", 15, 41), 0x0000ff, 4, name .. " npot right")
	assert(r("draw_texture", keyed, 20, 40, 4, 2))
	near(r("get_pixel", 20, 40), BG, 4, name .. " color key")
	near(r("get_pixel", 23, 41), 0x00ff00, 4, name .. " keyed texture")
	assert(r("draw_texture", white, 30, 40, 4, 4, 0x808000))
	near(r("get_pixel", 31, 41), 0x808000, 4, name .. " tinted texture")
	assert(r("draw_texture_region", checker, 1, 1, 1, 1, 36, 40, 4, 4))
	near(r("get_pixel", 37, 41), 0xffffff, 4, name .. " texture region")
	assert(r("draw_texture", NativeReference.new("RefCounted"), 0, 0) == false)

	-- The transform stack: rotating by 90 degrees turns +x toward +y (down in 2D).
	assert(r("push_transform"))
	r("translate", 55, 30)
	r("rotate", 90)
	assert(r("fill_rect", 0, 0, 10, 2, 0xffff00))
	assert(r("pop_transform"))
	near(r("get_pixel", 54, 35), 0xffff00, 4, name .. " rotated rect")
	near(r("get_pixel", 58, 31), BG, 4, name .. " rotated rect is not horizontal")
	assert(r("pop_transform") == false)
	assert(r("set_blend_mode", BLEND_ADD))
	assert(r("fill_rect", 60, 44, 4, 4, 0x404040))
	near(r("get_pixel", 61, 45), 0x506070, 4, name .. " additive blend")
	assert(r("set_blend_mode", 1))
	assert(r("present"))

	-- 3D: a cube in front of the camera, depth testing, lighting and culling.
	local function frame()
		assert(r("begin_3d", 60, 0.1, 100))
		assert(r("look_at", 0, 0, 3, 0, 0, 0))
		assert(r("clear", 0))
	end
	local cx, cy = W / 2, H / 2
	frame()
	r("set_lighting", false)
	assert(r("draw_mesh", cube))
	near(r("get_pixel", cx, cy), 0x00ff00, 4, name .. " unlit cube")
	near(r("get_pixel", 1, 1), 0x000000, 4, name .. " around the cube")
	r("push_transform")
	r("translate", 0, 0, -2)
	assert(r("draw_mesh", cube, nil, 0xff0000))
	r("pop_transform")
	near(r("get_pixel", cx, cy), 0x00ff00, 4, name .. " depth test")
	frame()
	assert(r("draw_mesh", white_cube, false, 0xff8000))
	near(r("get_pixel", cx, cy), 0xff8000, 4, name .. " tinted mesh")
	frame()
	assert(r("draw_mesh", white_cube, checker))
	local textured = r("get_pixel", cx - 4, cy - 4)
	near(textured, 0xff0000, 4, name .. " textured cube")

	r("set_lighting", true)
	assert(r("set_ambient", 0))
	assert(r("set_light", 0, 0, -1, 0xffffff))
	frame()
	assert(r("draw_mesh", cube))
	near(r("get_pixel", cx, cy), 0x00ff00, 6, name .. " lit front face")
	assert(r("set_light", 0, 0, 1))
	frame()
	assert(r("draw_mesh", cube))
	near(r("get_pixel", cx, cy), 0x000000, 6, name .. " front face away from the light")
	assert(r("set_ambient", 0x808080))
	frame()
	assert(r("draw_mesh", cube))
	near(r("get_pixel", cx, cy), 0x008000, 6, name .. " ambient light")
	assert(r("set_light", 0, 0, 0) == false)

	-- Front faces are counter-clockwise: culling the back shows the lit front, culling the
	-- front shows the inside of the back face, which faces away from the light.
	assert(r("set_ambient", 0))
	assert(r("set_light", 0, 0, -1))
	frame()
	assert(r("set_cull_mode", CULL_BACK))
	assert(r("draw_mesh", cube))
	near(r("get_pixel", cx, cy), 0x00ff00, 6, name .. " cull back faces")
	frame()
	assert(r("set_cull_mode", CULL_FRONT))
	assert(r("draw_mesh", cube))
	near(r("get_pixel", cx, cy), 0x000000, 6, name .. " cull front faces")
	assert(r("set_cull_mode", 0))
	r("set_lighting", false)

	frame()
	assert(r("draw_mesh", triangle))
	near(r("get_pixel", cx, cy), 0xffff00, 4, name .. " custom mesh")
	assert(r("draw_line_3d", -2, -0.5, 0.5, 2, -0.5, 0.5, 0xff00ff))
	assert(r("begin_2d"))
	assert(r("draw_line", 0, 2.5, 64, 2.5, 0x00ffff))
	near(r("get_pixel", 32, 2), 0x00ffff, 4, name .. " 2D line")
	assert(r("fill_triangle", 0, 40, 8, 40, 0, 47, 0xff00ff))
	near(r("get_pixel", 1, 41), 0xff00ff, 4, name .. " triangle")
	-- A rectangle at once is the same as pixel by pixel.
	local pixels = r("read_pixels", 0, 40, 3, 2)
	assert(#pixels == 18, name .. " read_pixels")
	for i = 0, 5 do
		local a, b, c = pixels:byte(i * 3 + 1, i * 3 + 3)
		near(r("get_pixel", i % 3, 40 + math.floor(i / 3)), a * 65536 + b * 256 + c, 0, name .. " read_pixels " .. i)
	end
	assert(r("read_pixels", 60, 0, 10, 1) == "")

	-- Text.
	local font = assert(r("load_font", "Tahoma", 16), r("get_error"))
	assert(r("font_ascent", font) > 8 and r("font_descent", font) > 0)
	assert(r("text_width", font, "ii") * 2 < r("text_width", font, "MMM") and r("text_width", font, "") == 0)
	assert(r("clear", 0) and r("draw_text", font, "H", 2, 20, 0x00ff00), r("get_error"))
	local lit, red = 0, 0
	for i, g in r("read_pixels", 0, 0, 20, 24):gmatch("(.)(.).") do
		lit = lit + (g:byte() > 128 and 1 or 0)
		red = red + i:byte()
	end
	assert(lit > 15 and lit < 120 and red == 0, name .. " text: " .. lit .. " pixels")
	assert(r("clear", 0) and r("draw_text", font, "H", 2, 20, 0x00ff00, 1, 30, 0, 10, 10))
	assert(not r("read_pixels", 0, 0, 20, 24):find("[^%z]"), name .. " clipped text")
	assert(r("load_font", "Tahoma", 0) == nil)

	assert(r("present"))

	-- Events and timing.
	local event = r("poll_event")
	while event do
		assert(type(event.type) == "string")
		event = r("poll_event")
	end
	assert(r("set_title", "renamed"))
	local ticks = r("get_ticks")
	assert(r("delay", 20))
	assert(r("get_ticks") >= ticks + 15)

	-- Resources survive closing the window and are uploaded again.
	r("close_window")
	assert(r("is_open") == false and r("clear", 0) == false)
	assert(r("open_window", W, H, "reopened", name, HIDDEN), r("get_error"))
	assert(r("clear", BG))
	assert(r("draw_texture", checker, 0, 0, 8, 8))
	near(r("get_pixel", 1, 1), 0xff0000, 4, name .. " texture after reopening")
	r("close_window")
	return info
end

local ran = 0
for _, name in ipairs(backends) do
	if r("open_window", W, H, "probe", name, HIDDEN) then
		r("close_window")
		local info = check_backend(name)
		print(string.format("ok   Renderer %-5s %s | %s", name, info.renderer, info.version))
		ran = ran + 1
	else
		print(string.format("skip Renderer %-5s %s", name, r("get_error")))
	end
end
assert(ran > 0, "no renderer backend could start")

-- Freed while drawn on a device, and with a window left open for unloading to close.
assert(r("open_window", 16, 16, "left open", "auto", HIDDEN), r("get_error"))
assert(r("draw_texture", strip, 0, 0))
strip = nil
collectgarbage("collect")
assert(r("present"))
print("ok   Renderer extension")
