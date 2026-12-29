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
	-- A change is drawn in its own window only.
	frame() frame()
	child(w, "fill"):set("color", Color.new(1, 1, 0)) frame()
	assert(seen.tool == 0xffff00 and not seen.root and not seen.ask and not freed, "one window drawn")
	call(ask, "queue_redraw") frame() frame()
	assert(freed and call(tool, "get_child_count") == 1 and not call(tool, "is_blocked"), "freed")
	root:call("close", {})
	assert(not r("is_open") and not call(tool, "is_open"), "all closed")
	child(w, "fill"):set("color", Color.new(0, 1, 1)) frame()
	assert(call(root, "is_open") and seen.tool == 0x00ffff, "all open again")
	tree, root = nil, nil
end

-- Popups have small windows of their own, so they are whole past the edge of the window.
local function check_popups(backend)
	local tree = NativeReference.new("SceneTree")
	local root = tree:get("root"):asObject()
	root:set("hidden", true) root:set("size", Vector2i.new(220, 100)) root:set("rendering_backend", backend)
	root:set("position", Vector2i.new(200, 200))
	local w = NativeObject.new("Widget")
	assert(call(w, "parse_markup", [[<bxml fullscreen="true"><body>
		<ColorRect fullRect="true" color="#ff0000"/>
		<OptionButton name="option" position="10, 60">
			<menuItem label="One"/><menuItem label="Two"/><menuItem label="Three"/><menuItem label="Four"/><menuItem label="Five"/>
		</OptionButton>
		<PopupPanel name="popup">
			<Control customMinimumSize="260, 180">
				<ColorRect fullRect="true" color="#00ff00"/>
				<Button name="b" position="200, 140" text="Go"/>
				<Control name="last"/>
			</Control>
		</PopupPanel>
	</body></bxml>]]), call(w, "get_error"))
	root:call("add_child", { w })
	local function frame() tree:call("process", { 0.016 }) end
	local function mouse(x, y, down)
		local e = NativeReference.new("InputEventMouseButton")
		e:set("position", Vector2.new(x, y)) e:set("button_index", 1) e:set("pressed", down)
		root:call("push_input", { e })
	end
	local function click(x, y) mouse(x, y, true) mouse(x, y, false) end
	frame()
	local popup, main, option = child(w, "popup"), r("get_window"), child(w, "option")
	local pressed, seen, id, width = 0
	child(w, "b"):connect("pressed", function() pressed = pressed + 1 end)
	child(w, "last"):connect("draw", function()
		id, width = r("get_window"), r("get_width")
		seen = width > 250 and r("get_height") > 170 and r("get_pixel", 240, 170)
	end)
	popup:call("popup", { Rect2.new(100, 50, 0, 0) })
	frame()
	assert(id ~= main and width >= 260 and seen == 0x00ff00, backend .. " popup past the edge: " .. tostring(seen))
	assert(get(popup, "position").x == 100 and get(popup, "position").y == 50, "popup position")
	-- It goes along with its window.
	local function place(window)
		assert(r("select_window", window))
		local p = r("get_window_position")
		assert(r("select_window", main))
		return p[1], p[2]
	end
	local x, y = place(id)
	assert(x == 300 and y == 250, "popup at " .. x .. "," .. y)
	root:set("position", Vector2i.new(230, 210))
	x, y = place(id)
	assert(x == 330 and y == 260, "popup moved to " .. x .. "," .. y)
	-- Clicks past the window's edge, then outside the popup.
	local at = child(w, "b"):call("get_global_rect", {}):asRect2()
	click(at.position.x + 5, at.position.y + 5)
	assert(pressed == 1 and get(popup, "visible"), "a click past the edge")
	click(5, 5) frame()
	assert(not get(popup, "visible") and not r("select_window", id), "popup closed")

	-- A menu opens below its button although the window ends there.
	click(20, 70) frame()
	local menu = call(option, "get_popup")
	assert(get(menu, "position").y >= 60 and get(menu, "position").y + get(menu, "size").y > 100, "menu below the edge")
	-- At the bottom of the screen it opens above.
	menu:call("hide", {})
	local screen = r("get_screen_rect", 0, 0)
	root:set("position", Vector2i.new(screen[1] + 100, screen[2] + screen[4] - 100))
	click(20, 70) frame()
	assert(get(menu, "position").y < 0, "menu above the button")
	menu:call("hide", {})

	-- Embedded ones are drawn in the window and stay in it.
	root:set("embed_popups", true)
	click(20, 70) frame()
	assert(get(menu, "position").y >= 0, "embedded menu")
	menu:call("hide", {})
	popup:call("popup", { Rect2.new(100, 50, 0, 0) }) frame()
	assert(id == main and width == 220, "embedded popup")
	root:set("embed_popups", false) frame()
	assert(id ~= main, "a window again")

	-- So does a tooltip, wider than the window here.
	popup:call("hide", {})
	option:set("tooltip_text", "A tooltip that is a good deal wider than this narrow window is")
	local function find_wide()
		local found
		for i = main + 1, main + 100 do
			if r("select_window", i) and r("get_width") > 220 then found = i end
		end
		assert(r("select_window", main))
		return found
	end
	frame()
	assert(not find_wide(), "no tooltip yet")
	local move = NativeReference.new("InputEventMouseMotion")
	move:set("position", Vector2.new(20, 70))
	root:call("push_input", { move })
	frame() r("delay", 550) frame()
	local tip = find_wide()
	assert(tip, "tooltip")
	frame()
	assert(find_wide() == tip, "the tooltip stays")
	click(20, 70) frame()
	assert(find_wide() ~= tip, "a click ends the tooltip")

	popup:call("popup", { Rect2.new(100, 50, 0, 0) }) frame()
	call(root, "close")
	assert(not r("is_open"), "closed with a popup open")
end

-- Tool windows: in a window of their own and back, and the turned text on their buttons.
local function check_dock(backend)
	local tree = NativeReference.new("SceneTree")
	local root = tree:get("root"):asObject()
	root:set("hidden", true) root:set("size", Vector2i.new(400, 300)) root:set("rendering_backend", backend)
	root:set("position", Vector2i.new(200, 200))
	local w = NativeObject.new("Widget")
	assert(call(w, "parse_markup", [[<bxml fullscreen="true"><body>
		<DockContainer name="dock" fullRect="true" stripesVisible="true">
			<ToolWindow name="left" title="HHHH"><ColorRect name="fill" color="#00ff00"/></ToolWindow>
			<ToolWindow name="right" title="HHHH" dockSide="right" visible="false"/>
		</DockContainer>
	</body></bxml>]]), call(w, "get_error"))
	root:call("add_child", { w })
	local left, main = child(w, "left")
	local pixels, id, width
	root:connect("frame_drawn", function() pixels = r("read_pixels", 0, 0, 400, 300) end)
	child(w, "fill"):connect("draw", function() id, width = r("get_window"), r("get_width") end)
	local function frame() root:call("queue_redraw", {}) tree:call("process", { 0.016 }) end
	frame()
	main = r("get_window")
	assert(id == main, "docked")
	-- How many rows and columns of a part of the window are not all one color.
	local function spread(x, y, w_, h)
		local function at(px, py) local i = (py * 400 + px) * 3 return pixels:sub(i + 1, i + 3) end
		local first, x0, x1, y0, y1 = at(x, y), 1e9, -1, 1e9, -1
		for py = y, y + h - 1 do for px = x, x + w_ - 1 do
			if at(px, py) ~= first then
				x0, x1, y0, y1 = math.min(x0, px), math.max(x1, px), math.min(y0, py), math.max(y1, py)
			end
		end end
		return x1 - x0, y1 - y0
	end
	left:set("visible", false) frame()
	for _, x in ipairs({ 2, 386 }) do
		local across, down = spread(x, 1, 12, 100)
		assert(down > 20 and across < down / 2, backend .. ": text along the side at " .. x .. ": " .. across .. "x" .. down)
	end
	left:set("view_mode", 3) left:set("float_position", Vector2i.new(260, 240)) call(left, "activate") frame() frame()
	assert(id ~= main and width == 320 and call(left, "is_floating"), "floating")
	local window = call(left, "get_window")
	assert(call(window, "is_open") and get(window, "position").x == 260, "its window")
	local floating = id
	left:set("view_mode", 4) frame()
	assert(call(window, "is_open") and id ~= main and get(window, "position").x == 260, "a window like others")
	left:set("view_mode", 0) frame()
	assert(id == main and not call(left, "is_floating") and get(left, "visible"), "docked again")
	assert(not r("select_window", floating) and get(left, "float_position").x == 260, "its window closed")
	left:set("view_mode", 3) frame()
	assert(id ~= main, "floating again")
	call(root, "close")
	assert(not r("is_open"), "closed with one floating")
end

-- An app in a web page has one window: popups are drawn in it, and others do not open.
local function check_embedded(backend)
	local tree = NativeReference.new("SceneTree")
	local root = tree:get("root"):asObject()
	root:set("hidden", true) root:set("resizable", false) root:set("size", Vector2i.new(220, 100)) root:set("rendering_backend", backend)
	local w = NativeObject.new("Widget")
	assert(call(w, "parse_markup", [[<bxml fullscreen="true"><body>
		<ColorRect fullRect="true" color="#ff0000"/>
		<Window name="tool" title="Tool" size="240, 150" visible="false"/>
		<PopupPanel name="popup">
			<Control customMinimumSize="60, 40">
				<ColorRect fullRect="true" color="#00ff00"/>
				<Control name="last"/>
			</Control>
		</PopupPanel>
	</body></bxml>]]), call(w, "get_error"))
	root:call("add_child", { w })
	local function frame() tree:call("process", { 0.016 }) end
	frame()
	local popup, tool, main = child(w, "popup"), child(w, "tool"), r("get_window")
	local id, width, seen
	child(w, "last"):connect("draw", function()
		id, width, seen = r("get_window"), r("get_width"), r("get_pixel", 130, 50)
	end)
	popup:call("popup", { Rect2.new(100, 30, 0, 0) }) frame()
	assert(id == main and width == 220 and seen == 0x00ff00, "embedded popup")
	popup:call("hide", {})
	print("     (the next error is expected)")
	call(tool, "show") frame()
	assert(not call(tool, "is_open") and call(root, "is_open"), "a second window")
	call(root, "close")
	assert(not r("is_open"), "closed")
end

local ran = 0
for _, name in ipairs(r("get_backends")) do
	if r("open_window", 64, 64, "probe", name, 1) then
		r("close_window")
		if r("is_embedded") then
			check_embedded(name)
		else
			check(name)
			collectgarbage("collect")
			check_popups(name)
			collectgarbage("collect")
			check_dock(name)
		end
		collectgarbage("collect")
		assert(not r("is_open"), name .. ": still open")
		print("ok   UI windows " .. name)
		ran = ran + 1
	end
end
assert(ran > 0, "no renderer backend could start")
