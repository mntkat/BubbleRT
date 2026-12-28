-- Exits with 0 once it got the click and the key that test_player sends, each where and as sent.
local function r(method, ...) return NativeObject.callStatic("Renderer", method, { ... }):asAny() end
assert(r("open_window", 100, 100, "input", "auto", 2 + 4), r("get_error"))
local width, height = r("get_width"), r("get_height")
print("size " .. width .. "x" .. height)
local wanted = { focus_gained = true, mouse_down = true, mouse_up = true, key_down = true, text = true, key_up = true }
while next(wanted) do
	local e = r("poll_event")
	while e do
		local ok = true
		if e.type == "mouse_down" or e.type == "mouse_up" then
			ok = e.button == 1 and e.x == 320 and e.y == 200
		elseif e.type == "key_down" or e.type == "key_up" then
			ok = e.key == "a"
		elseif e.type == "text" then
			ok = e.text == "a"
		end
		print((ok and "ok   " or "FAIL ") .. e.type)
		if not ok then os.exit(1) end
		wanted[e.type] = nil
		e = r("poll_event")
	end
	r("clear", 0x203040)
	r("present")
end
os.exit(width == 640 and height == 400 and 0 or 1)
