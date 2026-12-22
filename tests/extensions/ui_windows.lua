-- Several UI windows on every backend, open but not shown.
local function r(method, ...) return NativeObject.callStatic("Renderer", method, { ... }):asAny() end
local function get(o, name) return o:get(name):asAny() end
local function call(o, name, ...) return o:call(name, { ... }):asAny() end
local function child(o, name) return o:call("find_child", { name }):asObject() end

local function check(backend)
	local tree = NativeReference.new("SceneTree")
	local root = tree:get("root"):asObject()
	root:set("hidden", true) root:set("size", Vector2i.new(300, 200)) root:set("rendering_backend", backend)
	local w = NativeObject.new("Widget")
	assert(call(w, "parse_markup", [[<bxml fullscreen="true"><body>
		<ColorRect fullRect="true" color="#ff0000"/>
		<Window name="tool" title="Tool" size="240, 150" position="50, 70">
			<ColorRect name="fill" fullRect="true" color="#00ff00"/>
			<Window name="ask" title="Ask" size="200, 110" exclusive="true" visible="false">
				<ColorRect fullRect="true" color="#0000ff"/>
			</Window>
		</Window>
	</body></bxml>]]), call(w, "get_error"))
	root:call("add_child", { w })
	local tool, ask = child(w, "tool"), child(w, "ask")
	-- The color in the window's last pixel, each time it is drawn.
	local seen = {}
	for name, window in pairs({ root = root, tool = tool, ask = ask }) do
		window:connect("frame_drawn", function()
			seen[name] = r("get_pixel", r("get_width") - 1, r("get_height") - 1)
		end)
	end
	local function frame() seen = {} tree:call("process", { 0.016 }) end
	frame()
	assert(call(root, "is_open") and call(tool, "is_open") and not call(ask, "is_open"), "open")
	assert(seen.root == 0xff0000 and seen.tool == 0x00ff00 and not seen.ask, "colors")
	assert(get(tool, "position").x == 50 and get(tool, "position").y == 70, "position")
	local main = r("get_window")

	tool:set("size", Vector2i.new(280, 160))
	call(ask, "show")
	frame()
	assert(seen.tool == 0x00ff00 and seen.ask == 0x0000ff and get(child(w, "fill"), "size").x == 280, "resized")
	assert(call(tool, "is_blocked") and not call(root, "is_blocked"), "blocked")
	assert(r("get_window") == main, "the main window is selected between frames")

	-- An exclusive window is only open while the one it is in is, and both come back.
	call(tool, "hide")
	assert(not call(tool, "is_open") and not call(ask, "is_open") and get(ask, "visible"), "hidden")
	frame()
	assert(not seen.tool and not seen.ask and not call(ask, "is_open"), "still hidden")
	tool:set("position", Vector2i.new(90, 95))
	call(tool, "show") frame()
	assert(seen.tool == 0x00ff00 and seen.ask == 0x0000ff and get(tool, "position").y == 95, "back")

	-- Freed while it is drawn, then with the rest of the tree.
	local freed = false
	ask:connect("frame_drawn", function() if not freed then freed = true ask:free() end end)
	child(w, "fill"):set("color", Color.new(1, 1, 0)) frame() frame()
	assert(freed and call(tool, "get_child_count") == 1 and not call(tool, "is_blocked"), "freed")
	root:call("close", {})
	assert(not r("is_open") and not call(tool, "is_open"), "all closed")
	child(w, "fill"):set("color", Color.new(0, 1, 1)) frame()
	assert(call(root, "is_open") and seen.tool == 0x00ffff, "all open again")
	tree, root = nil, nil
end

local ran = 0
for _, name in ipairs(r("get_backends")) do
	if r("open_window", 64, 64, "probe", name, 1) then
		r("close_window")
		check(name)
		collectgarbage("collect")
		assert(not r("is_open"), name .. ": still open")
		print("ok   UI windows " .. name)
		ran = ran + 1
	end
end
assert(ran > 0, "no renderer backend could start")
