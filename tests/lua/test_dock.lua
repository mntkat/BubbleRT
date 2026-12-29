-- Dockable tool windows, in a window that is never opened.
local function eq(got, want, what)
	if got ~= want then
		error((what or "value") .. ": got " .. tostring(got) .. ", want " .. tostring(want), 2)
	end
end

local tree = NativeReference.new("SceneTree")
local root = tree:get("root"):asObject()
root:set("headless", true)
root:set("size", Vector2i.new(800, 600))

local function frame() tree:call("process", { 0.016 }) end
local function get(o, name) return o:get(name):asAny() end
local function call(o, name, ...) return o:call(name, { ... }):asAny() end
local function child(o, name)
	local n = o:call("find_child", { name })
	assert(not n:isNull(), "no node " .. name)
	return n:asObject()
end
local function rect(o) return o:call("get_global_rect", {}):asRect2() end
local function button_event(x, y, down, index, window)
	local e = NativeReference.new("InputEventMouseButton")
	e:set("position", Vector2.new(x, y))
	e:set("button_index", index or 1)
	e:set("pressed", down);
	(window or root):call("push_input", { e })
end
local function motion(x, y, window)
	local e = NativeReference.new("InputEventMouseMotion")
	e:set("position", Vector2.new(x, y));
	(window or root):call("push_input", { e })
end
local function click(x, y, index) motion(x, y) button_event(x, y, true, index) button_event(x, y, false, index) frame() end
local function click_on(o) local r = rect(o) click(r.position.x + r.size.x / 2, r.position.y + r.size.y / 2) end
local function drag(x, y, to_x, to_y, window)
	motion(x, y, window) button_event(x, y, true, 1, window)
	motion((x + to_x) / 2, (y + to_y) / 2, window) motion(to_x, to_y, window)
	button_event(to_x, to_y, false, 1, window) frame()
end
local function press(code, mods)
	for _, down in ipairs({ true, false }) do
		local e = NativeReference.new("InputEventKey")
		e:set("keycode", code)
		e:set("pressed", down)
		for m in (mods or ""):gmatch("%a+") do e:set(m .. "_pressed", true) end
		root:call("push_input", { e })
	end
	frame()
end
local ESCAPE, F12 = 4194305, 4194343
local LEFT, TOP, RIGHT, BOTTOM = 0, 1, 2, 3
local PINNED, UNPINNED, UNDOCK, FLOAT, WINDOW = 0, 1, 2, 3, 4

local MARKUP = [[<bxml fullscreen="true"><body>
	<DockContainer name="dock" fullRect="true" leftSize="200" rightSize="150" bottomSize="120">
		<LineEdit name="editor" sizeFlagsVertical="fill"/>
		<ToolWindow name="project" title="Project" shortcut="1"><Button name="p" text="p"/></ToolWindow>
		<ToolWindow name="structure" dockSide="left" split="true" visible="false"/>
		<ToolWindow name="favorites" dockSide="left"/>
		<ToolWindow name="run" dockSide="bottom"><LineEdit name="input"/></ToolWindow>
		<ToolWindow name="database" dockSide="right" viewMode="undock" visible="false"><Button name="d" text="d"/></ToolWindow>
	</DockContainer>
</body></bxml>]]
local function show()
	local w = NativeObject.new("Widget")
	assert(call(w, "parse_markup", MARKUP), call(w, "get_error"))
	root:call("add_child", { w })
	frame()
	return w
end
local w = show()
local dock, editor = child(w, "dock"), child(w, "editor")
local project, structure, favorites = child(w, "project"), child(w, "structure"), child(w, "favorites")
local run, database = child(w, "run"), child(w, "database")
local function visible(o) return get(o, "visible") end

-- Places
eq(#call(dock, "get_tool_windows"), 5)
eq(visible(project), true) eq(visible(favorites), false, "a place shows one; favorites")
eq(rect(project).size.x, 200, "left size") eq(rect(run).size.y, 120, "bottom size")
local stripe = rect(project).position.x
assert(stripe > 10, "a stripe on the left")
eq(rect(run).position.x, stripe, "the bottom starts after the stripe")
eq(rect(editor).position.x, stripe + 205) eq(rect(editor).position.y, 0)
assert(rect(editor).position.y + rect(editor).size.y < rect(run).position.y, "the editor is above run")
eq(rect(child(w, "p")).position.y > rect(project).position.y, true, "a header")
favorites:set("visible", true) frame()
eq(visible(project), false, "favorites replaced project") eq(rect(favorites).size.x, 200)
project:set("visible", true) frame() eq(visible(favorites), false)
structure:set("visible", true) frame()
eq(visible(project), true, "a split place is another one")
assert(rect(structure).position.y > rect(project).position.y + rect(project).size.y, "structure is below")
eq(rect(structure).size.x, 200)

-- Buttons on the stripes, which are in the order the tool windows came
local x = stripe / 2
click(x, 10) eq(visible(project), false, "a click hides")
eq(call(structure, "is_visible_in_tree"), true)
eq(rect(structure).position.y, 0, "alone, it has the whole side")
click(x, 10) eq(visible(project), true, "and shows") eq(call(child(w, "p"), "has_focus"), true, "with the focus")
local r = rect(run)
local bottom = 600 - rect(dock).size.y + (r.position.y + r.size.y + 600) / 2
click(stripe + 10, bottom) eq(visible(run), false) click(stripe + 10, bottom) eq(visible(run), true)
-- Of two in one place
click(x, 10) eq(visible(project), false)
favorites:set("visible", true) frame() click(x, 10)
eq(visible(project), true) eq(visible(favorites), false)

-- The header: hide, and keys
r = rect(project)
click(r.position.x + r.size.x - 10, r.position.y + 10) eq(visible(project), false, "the hide button")
click(x, 10) click_on(editor) eq(call(editor, "has_focus"), true)
call(project, "activate") eq(call(project, "is_active"), true)
press(ESCAPE) eq(call(editor, "has_focus"), true, "Escape goes back") eq(visible(project), true)
call(project, "activate") press(ESCAPE, "shift") eq(visible(project), false, "Shift+Escape hides")
eq(call(editor, "has_focus"), true)
local modifier = "alt"
press(49, modifier)
if not visible(project) then modifier = "ctrl" press(49, modifier) end
eq(visible(project), true, "the shortcut shows") eq(call(project, "is_active"), true)
press(49, modifier) eq(visible(project), false, "and hides")
press(49, modifier) click_on(editor) press(49, modifier)
eq(visible(project), true, "it only focuses an open one") eq(call(project, "is_active"), true)

-- Sizes
r = rect(project)
drag(r.position.x + 202, 300, r.position.x + 252, 300) eq(rect(project).size.x, 250, "dragged") eq(get(dock, "left_size"), 250)
drag(r.position.x + 252, 300, 2000, 300)
assert(rect(editor).size.x >= 0 and rect(editor).position.x + rect(editor).size.x <= 800, "the editor stays inside")
eq(get(dock, "left_size"), rect(project).size.x, "no larger than there is room")
dock:set("left_size", 200) frame()
local gap = rect(project).position.y + rect(project).size.y + 2
drag(100, gap, 100, gap - 60) eq(rect(project).size.y, gap - 62, "the split")

-- Modes that hide when something else is used
project:set("view_mode", UNPINNED) frame()
call(project, "activate") click_on(child(w, "input")) eq(visible(project), false, "unpinned")
local width = rect(editor).size.x
call(database, "activate") frame()
eq(rect(editor).size.x, width, "undocked is over the editor")
r = rect(database)
eq(call(root, "get_control_at", Vector2.new(r.position.x + 40, 200)):call("get_instance_id", {}):asInt(),
	child(w, "d"):call("get_instance_id", {}):asInt(), "and above it")
drag(r.position.x + 2, 300, r.position.x - 48, 300) eq(visible(database), true) eq(get(dock, "right_size"), 200, "dragged by its edge")
click_on(child(w, "d")) eq(visible(database), true, "used")
click(r.position.x - 100, 100) eq(visible(database), false, "the editor used")
eq(call(editor, "has_focus"), true)

-- Dragging a button or a header to another side
project:set("view_mode", PINNED) call(project, "activate") frame()
drag(x, 10, 797, 100) eq(get(project, "dock_side"), RIGHT, "dragged") eq(get(project, "split"), false) eq(visible(project), true)
r = rect(project) assert(r.position.x > 400, "on the right")
drag(r.position.x + 20, r.position.y + 10, 3, 560) eq(get(project, "dock_side"), LEFT, "by its header") eq(get(project, "split"), true)
eq(visible(structure), false, "it took that place")
drag(rect(project).position.x + 20, rect(project).position.y + 10, 400, 250) eq(get(project, "dock_side"), LEFT, "dropped on the editor")
r = rect(project)
motion(r.position.x + 20, r.position.y + 10) button_event(r.position.x + 20, r.position.y + 10, true) motion(797, 100)
press(ESCAPE) button_event(797, 100, false) frame() eq(get(project, "dock_side"), LEFT, "Escape stops it")
call(dock, "move_tool_window", project, LEFT, false, 1)
frame() click(x, 10) eq(visible(favorites), true, "favorites is the first button now")

-- Windows of their own
local frames = 0
project:set("view_mode", FLOAT) call(project, "activate") frame()
eq(call(project, "is_floating"), true) eq(visible(favorites), true, "a floating one is in no place")
local window = call(project, "get_window")
eq(get(window, "title"), "Project") eq(get(window, "transient"), true) eq(rect(project).size.x, 320) eq(rect(project).position.x, 0)
eq(call(child(w, "p"), "is_visible_in_tree"), true)
project:set("visible", false) eq(get(window, "visible"), false) project:set("visible", true) eq(get(window, "visible"), true)
call(window, "emit_signal", "close_requested") eq(visible(project), false, "closed")
project:set("visible", true) project:set("view_mode", WINDOW) eq(get(window, "transient"), false) eq(get(window, "visible"), true)
-- Its header dragged onto a side; the windows are both at 0, 0.
drag(20, 10, 3, 300, window) eq(call(project, "is_floating"), false, "docked again") eq(get(project, "view_mode"), PINNED)
eq(get(project, "dock_side"), LEFT) eq(call(dock, "find_child", "projectWindow") == nil or
	dock:call("find_child", { "projectWindow" }):isNull(), true, "its window is gone")
r = rect(project)
drag(r.position.x + 20, r.position.y + 10, 900, 300) eq(call(project, "is_floating"), true, "dropped outside")
eq(get(project, "float_position").x, 880)

-- Menus
click(x, 10, 2)
local menu = child(root, "dock"):call("get_children", { true }):asArrayList()
local popup
for i = 0, menu:size() - 1 do
	local o = menu:get(i):asObject()
	if o:call("is_class", { "PopupMenu" }):asBool() then popup = o end
end
eq(visible(popup), true, "a right click on a button")
popup:call("emit_signal", { "id_pressed", 10 + RIGHT }) frame()
eq(visible(popup), false) eq(get(favorites, "dock_side"), RIGHT, "moved by the menu")
eq(visible(favorites), false, "moving does not show it") favorites:set("visible", true) frame()

-- Saving
local changes = 0
dock:connect("layout_changed", function() changes = changes + 1 end)
local saved = dock:call("save_layout", {})
local before = rect(editor)
call(dock, "move_tool_window", run, TOP) project:set("view_mode", UNDOCK) favorites:set("visible", false)
dock:set("left_size", 90) frame()
assert(changes >= 3, "layout_changed")
changes = 0
dock:call("load_layout", { saved }) frame() eq(changes, 1, "one signal")
eq(call(project, "is_floating"), true) eq(get(run, "dock_side"), BOTTOM) eq(visible(favorites), true) eq(get(dock, "left_size"), 200)
eq(rect(editor).size.x, before.size.x) eq(rect(editor).size.y, before.size.y)

-- All at once
press(F12, "ctrl shift") eq(visible(run), false) eq(visible(favorites), false) eq(visible(project), true, "floating ones stay")
press(F12, "ctrl shift") eq(visible(run), true) eq(visible(favorites), true)
run:set("available", false) frame() eq(visible(run), false)
eq(rect(editor).position.y + rect(editor).size.y, 600, "without a button there is no stripe")

-- Freed, in the dock and floating
favorites:call("queue_free", {}) frame() eq(#call(dock, "get_tool_windows"), 4)
project:call("queue_free", {}) frame() frame() eq(#call(dock, "get_tool_windows"), 3)
eq(dock:call("find_child", { "projectWindow" }):isNull(), true, "no empty window")
structure:set("view_mode", FLOAT) structure:set("visible", true) frame()
w:call("queue_free", {}) frame() frame()
eq(call(root, "get_child_count"), 0)

-- One that floats from the start
w = NativeObject.new("Widget")
assert(call(w, "parse_markup", [[<bxml fullscreen="true"><body><DockContainer name="dock" fullRect="true">
	<ToolWindow name="t" viewMode="float" floatSize="200, 100"/></DockContainer></body></bxml>]]), call(w, "get_error"))
root:call("add_child", { w }) frame() frame()
eq(call(child(w, "t"), "is_floating"), true) eq(rect(child(w, "t")).size.x, 200)
w:call("queue_free", {}) frame() frame()
eq(call(root, "get_child_count"), 0)
