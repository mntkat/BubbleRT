-- Run by build.bat test with SDL's dummy video and audio drivers.
local function sdl(method, ...)
	return NativeObject.callStatic("SDL12", method, { ... }):asAny()
end

-- A 2x1 RGB BMP. The BGR pixels are magenta and green, followed by row padding.
local function le32(n)
	return string.char(n % 256, math.floor(n / 256) % 256, math.floor(n / 65536) % 256, math.floor(n / 16777216) % 256)
end
local bmp = "BM" .. le32(62) .. le32(0) .. le32(54) .. le32(40) .. le32(2) .. le32(1) ..
	string.char(1, 0, 24, 0) .. le32(0) .. le32(8) .. string.rep("\0", 16) ..
	string.char(255, 0, 255, 0, 255, 0, 0, 0)
local sprite = assert(sdl("load_bmp", bmp, 0xff00ff), sdl("get_error"))
local opaque = assert(sdl("load_bmp", bmp))
-- A top-down 1-bit V4 bitmap with a two-entry palette and a gap before the pixels.
local indexed = "BM" .. le32(138) .. le32(0) .. le32(134) .. le32(108) .. le32(2) .. le32(4294967295) ..
	string.char(1, 0, 1, 0) .. string.rep("\0", 92) .. string.char(0, 0, 0, 0, 255, 255, 255, 0) ..
	string.rep("\0", 4) .. string.char(128, 0, 0, 0)
local monochrome = assert(sdl("load_bmp", indexed), sdl("get_error"))
assert(sprite:isClass("SDL12Sprite") and sprite:isClass("RefCounted"))
assert(sdl("load_bmp", "not a BMP") == nil and #sdl("get_error") > 0)
assert(sdl("load_bmp", bmp:sub(1, -2)) == nil)
assert(sdl("load_bmp", bmp, 0x1000000) == nil)
assert(sdl("draw_sprite", sprite, 0, 0) == false)
assert(sdl("present") == false)
assert(#sdl("get_error") > 0)
assert(sdl("open_window", 65536, 32, "invalid width") == false)
assert(sdl("open_window", 48, 32, "BubbleRT"), sdl("get_error"))
assert(sdl("clear", 0x102030))
assert(sdl("fill_rect", -2, 5, 12, 8, 0xff8040))
assert(sdl("draw_sprite", sprite, -1, 0))
assert(sdl("draw_sprite", opaque, 47, 31))
assert(sdl("draw_sprite", monochrome, 1, 1))
assert(sdl("draw_sprite", sprite, 65536, 0) == false)
assert(sdl("draw_sprite", NativeReference.new("RefCounted"), 0, 0) == false)
opaque = nil
collectgarbage("collect")
assert(sdl("fill_rect", 0, 0, -1, 8, 0) == false)
assert(sdl("present"))
local event = sdl("poll_event")
while event do
	assert(type(event.type) == "string")
	event = sdl("poll_event")
end
sdl("close_window")
sdl("close_window")
assert(sdl("clear", 0) == false)
assert(sdl("open_window", 16, 16, "reopened"))
assert(sdl("draw_sprite", sprite, 2, 4))

-- A mono 8-bit PCM WAV with four samples and embedded zero bytes.
local wav = "RIFF" .. string.char(40, 0, 0, 0) .. "WAVEfmt " ..
	string.char(16, 0, 0, 0, 1, 0, 1, 0, 64, 31, 0, 0, 64, 31, 0, 0, 1, 0, 8, 0) ..
	"data" .. string.char(4, 0, 0, 0, 0, 128, 255, 128)
assert(sdl("play_wav", wav:sub(1, -2)) == false)
assert(sdl("play_wav", wav), sdl("get_error"))
sdl("stop_audio")
assert(sdl("play_wav", wav))
assert(sdl("delay", 1))

-- Titles, images as drawing targets, alpha blending, pixels and BMP saving.
assert(sdl("set_title", "renamed"))
local image = assert(sdl("create_image", 6, 4), sdl("get_error"))
assert(image:isClass("SDL12Sprite"))
assert(sdl("sprite_width", image) == 6 and sdl("sprite_height", image) == 4)
assert(sdl("create_image", 0, 4) == nil)
assert(sdl("draw_to", NativeReference.new("RefCounted")) == false)
assert(sdl("draw_to", image))
assert(sdl("get_pixel", 0, 0) == 0, "a new image is black")
assert(sdl("clear", 0xffffff))
assert(sdl("fill_rect", 0, 0, 2, 4, 0xff0000))
assert(sdl("blend_rect", 4, 0, 9, 9, 0x000000, 0.5))
assert(sdl("blend_rect", 0, 0, 1, 1, 0x00ff00, 0))
assert(sdl("blend_rect", 0, 0, 1, 1, 0x000000, 2) == false)
assert(sdl("get_pixel", 0, 0) == 0xff0000, "blend with alpha 0 leaves the pixel")
assert(sdl("get_pixel", 3, 3) == 0xffffff)
local half = sdl("get_pixel", 5, 3)
assert(half >= 0x7e7e7e and half <= 0x808080, string.format("blended %06x", half))
assert(sdl("get_pixel", 6, 0) == -1)
assert(sdl("draw_sprite", image, 0, 0) == false, "an image cannot be drawn onto itself")
local bytes = assert(sdl("save_bmp", image), sdl("get_error"))
assert(bytes:sub(1, 2) == "BM")
local copy = assert(sdl("load_bmp", bytes), sdl("get_error"))
assert(sdl("draw_to", copy))
assert(sdl("get_pixel", 1, 2) == 0xff0000 and sdl("get_pixel", 3, 0) == 0xffffff, "saved BMP")
sdl("draw_to_screen")
assert(sdl("clear", 0x000000))
assert(sdl("draw_sprite", image, 2, 2))
assert(sdl("get_pixel", 2, 2) == 0xff0000, "an image drawn on the screen")
assert(sdl("draw_to", image))
image = nil
collectgarbage("collect")
assert(sdl("get_pixel", 0, 0) == 0, "freeing the target draws on the screen again")
local ticks = sdl("get_ticks")
assert(sdl("delay", 20))
assert(sdl("get_ticks") >= ticks + 15, "get_ticks")

-- The mixer: sounds decoded once and played on several channels.
local sound = assert(sdl("load_sound", wav), sdl("get_error"))
assert(sound:isClass("SDL12Sound"))
assert(sdl("load_sound", "not a WAV") == nil)
local long = "RIFF" .. le32(36 + 8000) .. "WAVEfmt " .. string.char(16, 0, 0, 0, 1, 0, 1, 0) ..
	le32(8000) .. le32(8000) .. string.char(1, 0, 8, 0) .. "data" .. le32(8000) .. string.rep(string.char(160, 96), 4000)
local second = assert(sdl("load_sound", long))
assert(math.abs(sdl("sound_length", second) - 1) < 0.01, "sound_length")
assert(sdl("open_audio"), sdl("get_error"))
local a = sdl("play_sound", second, 0.5)
local b = sdl("play_sound", second, 1, true)
assert(a >= 0 and b >= 0 and a ~= b, "two channels")
assert(sdl("is_playing", a) and sdl("is_playing", b))
assert(sdl("play_sound", NativeReference.new("RefCounted")) == -1)
sdl("stop_channel", a)
assert(not sdl("is_playing", a) and sdl("is_playing", b))
second = nil
collectgarbage("collect")
assert(sdl("is_playing", b), "a channel keeps its sound alive")
sdl("set_volume", 0.25)
assert(math.abs(sdl("get_volume") - 0.25) < 0.01)
assert(sdl("play_wav", wav))
assert(sdl("is_playing", b), "play_wav does not stop other sounds")
sdl("stop_sounds")
assert(not sdl("is_playing", b))
local short = sdl("play_sound", sound)
assert(sdl("delay", 300))
assert(not sdl("is_playing", short), "a short sound ends by itself")
sdl("set_volume", 1)
sdl("stop_audio")
assert(sdl("play_sound", sound) >= 0, "playing reopens the device")
sdl("stop_audio")
assert(sdl("play_wav", wav))

-- Unloading the extension closes this window and the active playback device.
print("ok   SDL 1.2 extension")
