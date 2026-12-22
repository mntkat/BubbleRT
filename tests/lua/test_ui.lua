-- Nodes, layout, input and BXML, in a window that is never opened.
local function eq(got, want, what)
	if got ~= want then
		error((what or "value") .. ": got " .. tostring(got) .. ", want " .. tostring(want), 2)
	end
end

local tree = NativeReference.new("SceneTree")
local root = tree:get("root"):asObject()
root:set("headless", true)
root:set("size", Vector2i.new(400, 300))

local function frame() tree:call("process", { 0.016 }) end
local function get(o, name) return o:get(name):asAny() end
local function call(o, name, ...) return o:call(name, { ... }):asAny() end
local function child(o, name)
	local n = o:call("find_child", { name })
	assert(not n:isNull(), "no node " .. name)
	return n:asObject()
end
local function rect(o)
	local p, s = o:get("position"):asVector2(), o:get("size"):asVector2()
	return p.x .. "," .. p.y .. "," .. s.x .. "," .. s.y
end
local function button_event(x, y, down, index)
	local e = NativeReference.new("InputEventMouseButton")
	e:set("position", Vector2.new(x, y))
	e:set("button_index", index or 1)
	e:set("pressed", down)
	root:call("push_input", { e })
end
local function motion(x, y)
	local e = NativeReference.new("InputEventMouseMotion")
	e:set("position", Vector2.new(x, y))
	root:call("push_input", { e })
end
local function center(o)
	local r = o:call("get_global_rect", {}):asRect2()
	return r.position.x + r.size.x / 2, r.position.y + r.size.y / 2
end
local function click(o)
	local x, y = center(o)
	motion(x, y) button_event(x, y, true) button_event(x, y, false)
end
local LEFT, RIGHT, HOME, BACK, TAB, ENTER, ESCAPE, DOWN, SPACE
local function press(code, mods)
	for _, down in ipairs({ true, false }) do
		local e = NativeReference.new("InputEventKey")
		e:set("keycode", code)
		e:set("pressed", down)
		for m in (mods or ""):gmatch("%a+") do e:set(m .. "_pressed", true) end
		root:call("push_input", { e })
	end
end
local function type_text(text)
	for c in text:gmatch(".") do
		local e = NativeReference.new("InputEventKey")
		e:set("unicode", c:byte())
		e:set("pressed", true)
		root:call("push_input", { e })
	end
end
-- Godot's key codes.
ESCAPE, TAB, BACK, ENTER, HOME, LEFT, RIGHT, DOWN, SPACE = 4194305, 4194306, 4194308, 4194309, 4194317, 4194319, 4194321, 4194322, 32

local function show(markup)
	local w = NativeObject.new("Widget")
	assert(call(w, "parse_markup", markup), call(w, "get_error"))
	root:call("add_child", { w })
	frame()
	return w
end
local function drop(w) w:call("queue_free", {}) frame() end

-- Containers
local w = show([[<bxml fullscreen="true"><body>
	<HBoxContainer name="box" fullRect="true" separation="10">
		<Control name="a" customMinimumSize="50, 20"/>
		<Control name="b" sizeFlagsHorizontal="expandFill"/>
		<Control name="c" sizeFlagsHorizontal="3" sizeFlagsStretchRatio="2" sizeFlagsVertical="shrinkCenter" customMinimumSize="0, 100"/>
	</HBoxContainer>
	<Control name="corner" layoutPreset="bottomRight" offsetLeft="-30" offsetTop="-20"/>
	<GridContainer name="grid" columns="2" hSeparation="4" vSeparation="6">
		<Control name="g1" customMinimumSize="10, 10"/><Control name="g2" customMinimumSize="30, 20"/>
		<Control name="g3" customMinimumSize="20, 5"/><Control name="g4"/>
	</GridContainer>
	<MarginContainer name="m" position="100, 100" margin="1, 2, 3, 4"><Control name="mc" customMinimumSize="10, 10"/></MarginContainer>
</body></bxml>]])
eq(rect(w), "0,0,400,300", "widget")
eq(rect(child(w, "a")), "0,0,50,300", "a")
eq(rect(child(w, "b")), "60,0,110,300", "b")
eq(rect(child(w, "c")), "180,100,220,100", "c")
eq(rect(child(w, "corner")), "370,280,30,20", "corner")
eq(rect(child(w, "g4")), "24,26,30,5", "g4")
eq(rect(child(w, "mc")), "1,2,10,10", "margin")
eq(rect(child(w, "m")), "100,100,14,16", "margin container")
root:set("size", Vector2i.new(460, 300)) frame()
eq(rect(child(w, "b")), "60,0,130,300", "b after resizing")
root:set("size", Vector2i.new(400, 300)) frame()
child(w, "a"):set("visible", false) frame()
eq(child(w, "b"):get("position"):asVector2().x, 0, "b without a")
drop(w)

-- Buttons, focus and toggles
w = show([[<bxml fullscreen="true"><body><VBoxContainer name="v" customMinimumSize="200, 0">
	<Button name="one">One</Button><Button name="two" text="Two" disabled="true"/>
	<CheckBox name="r1" buttonGroup="g" buttonPressed="true" text="r1"/><CheckBox name="r2" buttonGroup="g" text="r2"/>
	<LineEdit name="edit" maxLength="8"/>
	<HSlider name="slider" maxValue="10"/>
	<SpinBox name="spin" minValue="1" maxValue="20" value="5" suffix="px"/>
</VBoxContainer></body></bxml>]])
local one, two = child(w, "one"), child(w, "two")
local presses = 0
one:connect("pressed", function() presses = presses + 1 end)
two:connect("pressed", function() presses = presses + 100 end)
click(one) click(two)
eq(presses, 1, "clicks")
local x, y = center(one)
button_event(x, y, true) motion(x, y + 200) button_event(x, y + 200, false)
eq(presses, 1, "a click that leaves the button")
click(one)
press(SPACE) press(ENTER)
eq(presses, 4, "keys on a button")
eq(call(one, "has_focus"), true)
press(TAB)
eq(call(child(w, "r1"), "has_focus"), true, "tab skips the disabled button; focus")
click(child(w, "r2"))
eq(get(child(w, "r1"), "button_pressed"), false, "group") eq(get(child(w, "r2"), "button_pressed"), true, "group")
click(child(w, "r2"))
eq(get(child(w, "r2"), "button_pressed"), true, "a group keeps one pressed")

-- Editing text
local edit = child(w, "edit")
local changed, submitted = 0, nil
edit:connect("text_changed", function() changed = changed + 1 end)
edit:connect("text_submitted", function(t) submitted = t end)
click(edit)
type_text("ab cd")
eq(get(edit, "text"), "ab cd") eq(changed, 5)
press(BACK) press(LEFT) type_text("X")
eq(get(edit, "text"), "ab Xc")
press(LEFT, "ctrl") press(RIGHT, "ctrl shift")
eq(call(edit, "get_selected_text"), "Xc")
type_text("yz")
eq(get(edit, "text"), "ab yz")
press(90, "ctrl") press(90, "ctrl")
eq(get(edit, "text"), "ab Xc", "undo")
press(89, "ctrl")
eq(get(edit, "text"), "ab y", "redo")
edit:set("text", "") type_text("0123456789")
eq(get(edit, "text"), "01234567", "max length")
press(65, "ctrl") press(BACK)
eq(get(edit, "text"), "")
type_text("done") press(ENTER)
eq(submitted, "done")

-- Ranges
local slider = child(w, "slider")
click(slider) eq(get(slider, "value"), 5, "slider")
press(RIGHT) press(RIGHT) eq(get(slider, "value"), 7) press(HOME) eq(get(slider, "value"), 0)
slider:set("value", 99) eq(get(slider, "value"), 10)
local spin = child(w, "spin")
local field = spin:call("get_line_edit", {}):asObject()
eq(get(field, "text"), "5 px")
click(field) type_text("12") press(ENTER) eq(get(spin, "value"), 12, "spin box")
type_text("nope") press(TAB) eq(get(spin, "value"), 12) eq(get(field, "text"), "12 px")
drop(w)

-- Popups, menus and lists
w = show([[<bxml fullscreen="true"><body>
	<VBoxContainer customMinimumSize="150, 0">
		<OptionButton name="option"><menuItem label="First"/><menuItem separator="true"/><menuItem label="Third" id="7"/></OptionButton>
		<Button name="under" text="Under"/><Button name="under2" text="Under"/><Button name="under3" text="Under"/>
	</VBoxContainer>
	<ItemList name="list" layoutPreset="bottomWide" offsetTop="-100"/>
	<PopupPanel name="popup"><Label text="Hi"/></PopupPanel>
</body></bxml>]])
local option, menu = child(w, "option"), nil
menu = option:call("get_popup", {}):asObject()
local chosen
option:connect("item_selected", function(i) chosen = i end)
eq(get(option, "selected"), 0) eq(get(option, "text"), "First")
click(option) frame()
eq(get(menu, "visible"), true, "menu") eq(get(option, "button_pressed"), true)
press(DOWN) press(ENTER) frame()
eq(get(menu, "visible"), false) eq(chosen, 2) eq(get(option, "text"), "Third") eq(call(option, "get_selected_id"), 7)
click(option) frame() press(ESCAPE) eq(get(menu, "visible"), false, "escape")
click(option) frame()
local mr = menu:call("get_global_rect", {}):asRect2()
motion(mr.position.x + 20, mr.position.y + 12) button_event(mr.position.x + 20, mr.position.y + 12, true)
button_event(mr.position.x + 20, mr.position.y + 12, false)
eq(chosen, 0, "clicking an item") eq(get(menu, "visible"), false)
local popup = child(w, "popup")
popup:call("popup_centered", { Vector2.new(100, 50) }) frame()
eq(rect(popup), "150,125,100,50", "popup")
button_event(5, 295, true) button_event(5, 295, false)
eq(get(popup, "visible"), false, "a click outside closes it")
local list = child(w, "list")
for i = 1, 50 do list:call("add_item", { "Item " .. i }) end
local picked
list:connect("item_selected", function(i) picked = i end)
frame()
button_event(20, 212, true) button_event(20, 212, false)
eq(picked, 0, "list") press(DOWN) press(DOWN) eq(picked, 2)
button_event(20, 212, true, 5) button_event(20, 212, true) button_event(20, 212, false)
eq(picked > 2, true, "after scrolling")
drop(w)

-- Scrolling and tabs
w = show([[<bxml fullscreen="true"><body>
	<ScrollContainer name="scroll" customMinimumSize="100, 100"><Control name="tall" customMinimumSize="50, 400" sizeFlagsHorizontal="expandFill"/></ScrollContainer>
	<TabContainer name="tabs" position="150, 0" size="200, 200"><Control name="A"/><Control name="B" tabTitle="Second"/></TabContainer>
	<TextEdit name="text" position="0, 210" size="200, 60">one
two

four</TextEdit>
</body></bxml>]])
local scroll = child(w, "scroll")
motion(20, 20) button_event(20, 20, true, 5)
eq(get(scroll, "scroll_vertical") > 0, true, "wheel")
scroll:set("scroll_vertical", 9999) frame()
eq(get(scroll, "scroll_vertical"), 300) eq(child(w, "tall"):get("position"):asVector2().y, -300)
local tabs = child(w, "tabs")
eq(get(child(w, "A"), "visible"), true) eq(get(child(w, "B"), "visible"), false)
eq(call(tabs, "get_tab_title", 1), "Second")
tabs:set("current_tab", 1) frame()
eq(get(child(w, "A"), "visible"), false) eq(get(child(w, "B"), "visible"), true)
local text = child(w, "text")
eq(call(text, "get_line_count"), 4) eq(call(text, "get_line", 3), "four")
text:call("grab_focus", {}) text:call("set_caret", { 1, 1 })
press(DOWN) press(DOWN) type_text("!") eq(call(text, "get_line", 3), "f!our", "the column is kept over an empty line")
press(ENTER) eq(call(text, "get_line_count"), 5) press(BACK) eq(call(text, "get_line", 3), "f!our")
drop(w)

-- Markup
w = show([[<bxml name="root"><body><Label name="l" fontSize="20" fontColor="#ff0000" horizontalAlignment="HorizontalAlignment.center">a &lt;&#x41;&gt;</Label></body></bxml>]])
eq(get(child(w, "l"), "text"), "a <A>") eq(get(child(w, "l"), "horizontal_alignment"), 1)
eq(call(child(w, "l"), "get_theme_font_size", "font_size"), 20) eq(get(w, "name"), "root")
local function fails(markup, why)
	eq(call(w, "parse_markup", markup), false, markup)
	assert(call(w, "get_error"):find(why, 1, true), call(w, "get_error") .. " has no " .. why)
	eq(call(w, "get_child_count"), 1, "children after an error")
end
fails("<bxml><body>\n<Nope/></body></bxml>", "line 2: <Nope>")
fails("<bxml><body><Label colour='1'/></body></bxml>", "no attribute colour")
fails("<bxml><body><Label></body></bxml>", "expected </Label>")
fails("<bxml><body><Button disabled='yes'/></body></bxml>", "true or false")
fails("<bxml><body><HSlider value='x'/></body></bxml>", "number")
fails("<bxml><body><TextureRect texture='app://none.png'/></body></bxml>", "cannot load")
fails("<suml/>", "<bxml>") fails("", "<bxml>") fails("<bxml", "not finished") fails("<bxml a='&x;'/>", "entity")
fails("<bxml>" .. ("<a>"):rep(500), "deep")
eq(call(w, "parse_markup", "<bxml><body><Button name='b'/><Button name='b'/></body></bxml>"), true)
eq(call(w, "get_child_count"), 2) eq(call(w, "get_error"), "")
drop(w)

-- Freeing a control while it handles its own signal.
w = show("<bxml><body><Button name='b' text='x'/></body></bxml>")
child(w, "b"):connect("pressed", function() child(w, "b"):free() end)
click(child(w, "b")) frame()
eq(call(w, "get_child_count"), 0)
drop(w)

-- Windows in the tree: their own size, focus, input and popups.
local main_root = root
w = show([[<bxml fullscreen="true"><body>
	<LineEdit name="outer" text="out"/>
	<VBoxContainer name="column" position="0, 100">
		<Window name="win" size="200, 100" visible="false">
			<Control name="fill" fullRect="true" mouseFilter="ignore"><Button name="b" position="20, 30" text="x"/></Control>
			<LineEdit name="inner"/>
		</Window>
	</VBoxContainer>
</body></bxml>]])
local win, outer, inner = child(w, "win"), child(w, "outer"), child(w, "inner")
eq(call(child(w, "column"), "get_combined_minimum_size").y, 0, "a window takes no room")
eq(call(child(w, "b"), "is_visible_in_tree"), false)
eq(rect(child(w, "fill")), "0,0,200,100", "fills its window")
eq(call(child(w, "b"), "get_global_position").y, 30, "positions are in the window")
eq(call(win, "get_parent_window"):call("get_instance_id", {}):asInt(), root:call("get_instance_id", {}):asInt())
win:set("size", Vector2i.new(260, 120)) frame()
eq(rect(child(w, "fill")), "0,0,260,120")
call(win, "show")
eq(call(child(w, "b"), "is_visible_in_tree"), true)
call(outer, "grab_focus") call(inner, "grab_focus")
eq(call(outer, "has_focus"), true, "each window has a focus") eq(call(inner, "has_focus"), true)
press(TAB) eq(call(outer, "has_focus"), true, "Tab stays in the window")
local pressed = 0
child(w, "b"):connect("pressed", function() pressed = pressed + 1 end)
click(child(w, "b")) eq(pressed, 0, "a click in the other window")
root = win click(child(w, "b")) eq(pressed, 1, "a click in its window") root = main_root

-- An exclusive one takes the input of the window it is in.
call(outer, "grab_focus") press(HOME)
type_text("a") eq(get(outer, "text"), "aout")
win:set("exclusive", true)
eq(call(root, "is_blocked"), true)
type_text("b") eq(get(outer, "text"), "aout", "typing in a blocked window")
call(win, "close")
eq(get(win, "visible"), false) eq(call(root, "is_blocked"), false)
type_text("c") eq(get(outer, "text"), "acout")

-- A window freed by its own button goes at the end of the frame.
call(win, "show")
child(w, "b"):connect("pressed", function() win:free() end)
root = win click(child(w, "b")) root = main_root
eq(call(child(w, "column"), "get_child_count"), 1) frame()
eq(call(child(w, "column"), "get_child_count"), 0)
drop(w)
eq(call(root, "get_child_count"), 0)
