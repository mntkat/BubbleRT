-- CodeEdit and CodeHighlighter, in a window that is never opened.
local function eq(got, want, what)
	if got ~= want then
		error((what or "value") .. ": got " .. tostring(got) .. ", want " .. tostring(want), 2)
	end
end

local tree = NativeReference.new("SceneTree")
local root = tree:get("root"):asObject()
root:set("headless", true)
root:set("size", Vector2i.new(500, 400))

local function frame() tree:call("process", { 0.016 }) end
local code
local function get(name) return code:get(name):asAny() end
local function call(name, ...) return code:call(name, { ... }):asAny() end
local function on(name, value) code:set(name, value == nil and true or value) end
local function button_event(x, y, down, mods, double)
	local e = NativeReference.new("InputEventMouseButton")
	e:set("position", Vector2.new(x, y))
	e:set("button_index", 1)
	e:set("pressed", down)
	if double then e:set("double_click", true) end
	for m in (mods or ""):gmatch("%a+") do e:set(m .. "_pressed", true) end
	root:call("push_input", { e })
end
local function motion(x, y)
	local e = NativeReference.new("InputEventMouseMotion")
	e:set("position", Vector2.new(x, y))
	root:call("push_input", { e })
end
local function click(x, y, mods, double) motion(x, y) button_event(x, y, true, mods, double) button_event(x, y, false, mods) end
local function key(code_, down, mods)
	local e = NativeReference.new("InputEventKey")
	e:set("keycode", code_)
	e:set("pressed", down)
	for m in (mods or ""):gmatch("%a+") do e:set(m .. "_pressed", true) end
	root:call("push_input", { e })
end
local function press(code_, mods) key(code_, true, mods) key(code_, false, mods) end
local function type_text(text)
	for c in text:gmatch(".") do
		local e = NativeReference.new("InputEventKey")
		e:set("unicode", c:byte())
		e:set("pressed", true)
		root:call("push_input", { e })
	end
end
local ESCAPE, TAB, BACK, ENTER, END = 4194305, 4194306, 4194308, 4194309, 4194318
local LEFT, UP, RIGHT, DOWN, CTRL, SPACE, Z = 4194319, 4194320, 4194321, 4194322, 4194326, 32, 90

-- The text with the caret as "|". A text given to start() has one too.
local function start(text)
	if code then code:call("queue_free", {}) end
	code = NativeObject.new("CodeEdit")
	code:set("size", Vector2.new(480, 380))
	root:call("add_child", { code })
	frame()
	code:call("grab_focus", {})
	text = text or "|"
	local at = text:find("|", 1, true) or 1
	code:set("text", (text:gsub("|", "", 1)))
	local _, line = text:sub(1, at - 1):gsub("\n", "")
	call("set_caret", line, #text:sub(1, at - 1):match("[^\n]*$"))
end
local function shown()
	local out = {}
	for i = 0, call("get_line_count") - 1 do
		local l = call("get_line", i)
		if i == call("get_caret_line") then
			local c = call("get_caret_column")
			l = l:sub(1, c) .. "|" .. l:sub(c + 1)
		end
		out[#out + 1] = l
	end
	return table.concat(out, "\n")
end
local function list(array)
	local out = {}
	for i = 1, #array do out[i] = tostring(array[i]) end
	return table.concat(out, " ")
end
local function array(...) return ArrayList.new({ ... }) end
local function undo() press(Z, "ctrl") end
-- Selects from a line and column to others, with the caret at the end.
local function select_from(line, column, to_line, to_column)
	local function at(l, c)
		local n = c
		for i = 0, l - 1 do n = n + #call("get_line", i) + 1 end
		return n
	end
	call("select", at(line, column), at(to_line, to_column))
end

-- Braces
start("|") on("auto_brace_completion_enabled")
type_text("f(") eq(shown(), "f(|)") type_text("[") eq(shown(), "f([|])") type_text("])") eq(shown(), "f([])|", "typed over")
press(LEFT) press(LEFT) press(BACK) eq(shown(), "f(|)", "both go") press(BACK) eq(shown(), "f|")
type_text(' "') eq(shown(), 'f "|"') type_text("(") eq(shown(), 'f "(|)"') type_text(')"') eq(shown(), 'f "()"|')
start("|word") on("auto_brace_completion_enabled") type_text("(") eq(shown(), "(|word", "not before a word")
start("don|") on("auto_brace_completion_enabled") type_text("'t") eq(shown(), "don't|")
start("a word") on("auto_brace_completion_enabled") select_from(0, 2, 0, 6) type_text("(") eq(shown(), "a (word|)", "around the selection")
undo() eq(call("get_line", 0), "a word")
start("|") type_text("(") eq(shown(), "(|", "off at first")
eq(call("get_auto_brace_completion_close_key", "{"), "}") eq(call("has_auto_brace_completion_close_key", "]"), true)
eq(call("has_auto_brace_completion_open_key", "<"), false)
on("auto_brace_completion_enabled") call("add_auto_brace_completion_pair", "/*", "*/") type_text("/*") eq(shown(), "(/*|*/")

-- Indenting
start("|") on("indent_automatic") on("auto_brace_completion_enabled")
type_text("if {") press(ENTER) eq(shown(), "if {\n\t|\n}") type_text("a:") press(ENTER) eq(shown(), "if {\n\ta:\n\t\t|\n}")
press(ENTER) eq(shown(), "if {\n\ta:\n\t\t\n\t\t|\n}", "the same indent")
start("a: // b|") on("indent_automatic") call("add_comment_delimiter", "//", "", true) press(ENTER) eq(shown(), "a: // b\n\t|", "a comment after it")
start("a: b|") on("indent_automatic") press(ENTER) eq(shown(), "a: b\n|")
start("\ta|b") press(ENTER, "ctrl") eq(shown(), "\tab\n\t|") press(ENTER, "ctrl shift") eq(shown(), "\tab\n\t|\n\t")
start("a|") press(TAB) eq(shown(), "a\t|") undo() eq(shown(), "a|")
on("indent_use_spaces") press(TAB) eq(shown(), "a   |", "to the next stop")
start("|  a") on("indent_use_spaces") press(TAB, "shift") eq(call("get_line", 0), "a")
start("        |a") on("indent_use_spaces") press(BACK) eq(shown(), "    |a", "a whole indent")
start("a\n\nb\nc") select_from(0, 0, 3, 0) press(TAB)
eq(get("text"), "\ta\n\n\tb\nc", "whole lines") eq(call("get_selected_text"), "\ta\n\n\tb\n")
press(TAB, "shift") eq(get("text"), "a\n\nb\nc") undo() undo() eq(get("text"), "a\n\nb\nc")
start("\ta\n      b|") on("indent_use_spaces") call("convert_indent") eq(shown(), "    a\n      b|")
on("indent_use_spaces", false) call("convert_indent") eq(shown(), "\ta\n\t  b|")
eq(call("get_indent_level", 1), 6) eq(call("get_first_non_whitespace_column", 1), 3)

-- Strings and comments
start('a "b" // c\n/* d\ne */ f')
call("add_comment_delimiter", "//", "", true) call("add_comment_delimiter", "/*", "*/")
eq(call("is_in_string", 0, 2), -1) assert(call("is_in_string", 0, 3) ~= -1) eq(call("is_in_string", 0, 5), -1)
local comment = call("is_in_comment", 0, 9)
eq(call("get_delimiter_start_key", comment), "//")
assert(call("is_in_comment", 1) ~= -1, "a whole line") eq(call("is_in_comment", 2), -1)
assert(call("is_in_comment", 2, 1) ~= -1) eq(call("is_in_comment", 2, 5), -1)
local at = code:call("get_delimiter_start_position", { 2, 1 }):asVector2() eq(at.x .. "," .. at.y, "1,1")
at = code:call("get_delimiter_end_position", { 1, 3 }):asVector2() eq(at.x .. "," .. at.y, "4,2")
at = code:call("get_delimiter_end_position", { 2, 5 }):asVector2() eq(at.x .. "," .. at.y, "-1,-1")
call("remove_comment_delimiter", "/*") eq(call("is_in_comment", 1, 3), -1) eq(call("has_comment_delimiter", "//"), true)
call("clear_string_delimiters") eq(call("is_in_string", 0, 3), -1)

-- Breakpoints and bookmarks stay with their lines
local toggled = {}
start("a\nb\n|c\nd")
code:connect("breakpoint_toggled", function(line) toggled[#toggled + 1] = tostring(line) end)
call("set_line_as_breakpoint", 2, true) call("set_line_as_bookmarked", 3, true) call("set_line_as_executing", 0, true)
eq(table.concat(toggled, " "), "2")
press(ENTER) eq(list(call("get_breakpointed_lines")), "3") eq(list(call("get_bookmarked_lines")), "4") eq(list(call("get_executing_lines")), "0")
press(BACK) eq(list(call("get_breakpointed_lines")), "2") eq(table.concat(toggled, " "), "2 2 3 2 3")
press(END) press(ENTER) eq(list(call("get_breakpointed_lines")), "2", "after it") undo()
call("move_lines_up") eq(shown(), "a\nc|\nb\nd") eq(list(call("get_breakpointed_lines")), "1")
call("move_lines_down") call("move_lines_down") eq(shown(), "a\nb\nd\nc|") eq(list(call("get_breakpointed_lines")), "3") eq(list(call("get_bookmarked_lines")), "2")
call("move_lines_down") eq(shown(), "a\nb\nd\nc|")
call("clear_breakpointed_lines") eq(#call("get_breakpointed_lines"), 0)
code:set("text", "x") eq(#call("get_bookmarked_lines"), 0)

-- Lines
start("a\nb|b\nc") call("duplicate_lines") eq(shown(), "a\nbb\nb|b\nc") call("delete_lines") eq(shown(), "a\nbb\nc|", "the next line comes up")
call("delete_lines") eq(shown(), "a\nb|b") undo() eq(get("text"), "a\nbb\nc")
start("a |\n\t b\nc") call("join_lines") eq(call("get_line", 0), "a b") call("join_lines", ", ") eq(get("text"), "a b, c")
start("abc") select_from(0, 0, 0, 2) call("duplicate_selection") eq(get("text"), "ababc") eq(call("get_selected_text"), "ab")

-- Folding
local SOURCE = "a:\n\tb:\n\t\tc\n\n\td\ne\n//region R\nf\n//endregion\n// g\n// h\ni"
start(SOURCE) call("add_comment_delimiter", "//", "", true)
eq(call("can_fold_line", 0), false, "off at first") on("line_folding")
local can = {}
for i = 0, call("get_line_count") - 1 do if call("can_fold_line", i) then can[#can + 1] = i end end
eq(table.concat(can, " "), "0 1 6 9")
call("set_caret", 2, 1) call("fold_line", 0) eq(call("is_line_folded", 0), true)
eq(call("get_caret_line"), 0, "the caret leaves") eq(call("get_caret_column"), 2)
press(RIGHT) eq(call("get_caret_line"), 5) press(LEFT) eq(call("get_caret_line"), 0) eq(call("get_caret_column"), 2)
press(DOWN) eq(call("get_caret_line"), 5)
call("set_caret", 2, 0) eq(call("is_line_folded", 0), false, "going there opens it")
call("fold_all_lines") eq(list(call("get_folded_lines")), "0 6 9") call("unfold_all_lines") eq(#call("get_folded_lines"), 0)
call("fold_line", 0) call("set_caret", 0, 0) press(ENTER) eq(call("is_line_folded", 1), true, "it moves with its line")
undo() eq(call("is_line_folded", 0), true)
call("set_caret", 0, 2) press(ENTER) eq(#call("get_folded_lines"), 0, "a new line in it opens it") undo()
call("fold_line", 0) call("delete_lines") eq(call("get_line", 0), "\tb:", "the fold opens") eq(#call("get_folded_lines"), 0)
start("a\nb") call("add_comment_delimiter", "//", "", true) on("line_folding") select_from(0, 0, 1, 1)
call("create_code_region") eq(get("text"), "//region New Code Region\na\nb\n//endregion") eq(call("get_selected_text"), "New Code Region")
eq(call("is_line_code_region_start", 0), true) eq(call("is_line_code_region_end", 3), true) eq(call("is_line_folded", 0), true)

-- Completion
local asked = 0
local function offer(force)
	for _, o in ipairs({ "position", "print", "Point", "queue", "get_position", "jump(" }) do
		call("add_code_completion_option", 1, o, o)
	end
	call("update_code_completion_options", force or false)
end
local function options()
	local out = {}
	local all = call("get_code_completion_options")
	for i = 1, #all do out[i] = all[i].display_text end
	return table.concat(out, " ")
end
start("|") on("code_completion_enabled") code:set("code_completion_prefixes", array("."))
code:connect("code_completion_requested", function() asked = asked + 1 end)
press(SPACE, "ctrl") eq(asked, 1) type_text(" ") eq(shown(), "|", "Ctrl+Space types nothing")
offer(true) eq(options(), "get_position jump( Point position print queue")
eq(call("get_code_completion_selected_index"), 0) press(UP) eq(call("get_code_completion_selected_index"), 5) press(DOWN) eq(call("get_code_completion_selected_index"), 0)
type_text("p") eq(options(), "position print Point jump( get_position") type_text("o") eq(options(), "position Point get_position")
type_text("s") eq(options(), "position get_position") press(BACK) eq(options(), "position Point get_position")
press(DOWN) press(ENTER) eq(shown(), "Point|") eq(call("get_code_completion_selected_index"), -1) undo() eq(shown(), "po|", "one step")
offer() press(ESCAPE) eq(options(), "") offer() press(TAB) eq(shown(), "position|")
start("a.|osition") on("code_completion_enabled") code:set("code_completion_prefixes", array(".")) offer() eq(#call("get_code_completion_options"), 6, "after a prefix")
type_text("p") press(TAB) eq(shown(), "a.position|", "the rest is replaced")
start("12|") offer() eq(options(), "", "a number") start("position|") offer() eq(options(), "position get_position")
start("a |") offer() eq(#call("get_code_completion_options"), 6) start("a(|") offer() eq(options(), "") offer(true) eq(#call("get_code_completion_options"), 6)
start("ju|") on("auto_brace_completion_enabled") offer() press(ENTER) eq(shown(), "jump(|)")
start('"po|"') offer() eq(options(), '"position" "Point" "get_position"') press(TAB) eq(shown(), '"position"|')
start("po|") offer() local option = call("get_code_completion_option", 0)
eq(option.kind, 1) eq(option.insert_text, "position") eq(option.location, 1024)
code:set("editable", false) call("confirm_code_completion") eq(shown(), "po|", "read only") code:set("editable", true)
call("set_caret", 0, 0) eq(options(), "", "the caret went elsewhere")
eq(call("get_text_for_code_completion"), "\239\191\191po")
-- With the mouse: the second row of the list, which is under the caret
start("po\n|")
local pos = code:call("get_caret_draw_pos", {}):asVector2() call("set_caret", 0, 2)
local height = pos.y - code:call("get_caret_draw_pos", {}):asVector2().y
offer() local second = pos.y + height * 1.6
click(pos.x + 5, second) eq(call("get_code_completion_selected_index"), 1, "a click selects")
click(pos.x + 5, second, nil, true) eq(call("get_line", 0), "Point", "a double click confirms")
offer() click(pos.x + 300, second) eq(options(), "", "a click elsewhere closes it")

-- Asked for with each change, as an app does it
start("|") on("code_completion_enabled")
code:connect("text_changed", function() call("request_code_completion") end)
code:connect("code_completion_requested", function() offer() end)
type_text("p") eq(options(), "position print Point jump( get_position") type_text("r") eq(options(), "print")
press(ENTER) eq(shown(), "print|") eq(options(), "", "closed after it") type_text(" ") eq(options(), "") type_text("q") eq(options(), "queue")

-- Symbols
local events = {}
start('call(name) "a/b"')
code:connect("symbol_validate", function(s) events[#events + 1] = "validate " .. tostring(s) call("set_symbol_lookup_word_as_valid", true) end)
code:connect("symbol_lookup", function(s, line, column) events[#events + 1] = "lookup " .. tostring(s) .. " " .. tostring(line) .. " " .. tostring(column) end)
on("symbol_lookup_on_click")
call("set_caret", 0, 6) local p = code:call("get_caret_draw_pos", {}):asVector2()
motion(p.x + 2, p.y + 5) eq(#events, 0) key(CTRL, true) eq(events[1], "validate name") motion(p.x + 3, p.y + 5) eq(#events, 1)
click(p.x + 3, p.y + 5, "ctrl") eq(events[2], "lookup name 0 6")
call("set_caret", 0, 13) p = code:call("get_caret_draw_pos", {}):asVector2() motion(p.x + 2, p.y + 5) eq(events[3], "validate a/b") key(CTRL, false)

-- Gutters
start("a:\n\tb\nc|") on("line_folding")
local function line_y(line) call("set_caret", line, 0) return code:call("get_caret_draw_pos", {}):asVector2().y + 5 end
local x = code:call("get_caret_draw_pos", {}):asVector2().x
for _, g in ipairs({ "breakpoints_gutter", "bookmarks", "executing_lines", "line_numbers", "fold_gutter" }) do on("gutters_draw_" .. g) end
call("set_caret", 2, 0)
local text_x, y = code:call("get_caret_draw_pos", {}):asVector2().x, line_y(0)
assert(text_x > x + 30, "room for the gutters")
click(x + 5, y) eq(list(call("get_breakpointed_lines")), "0") click(x + 5, y) eq(#call("get_breakpointed_lines"), 0)
click(x + 5, y, "shift") eq(list(call("get_bookmarked_lines")), "0")
click(text_x - 5, y) eq(call("is_line_folded", 0), true) click(text_x - 5, y) eq(call("is_line_folded", 0), false)
click(text_x - 28, y) eq(call("get_selected_text"), "a:\n", "a line number selects")
call("set_code_hint", "f(\239\191\191a\239\191\191, b)") on("line_length_guidelines", array(80, 100)) on("auto_brace_completion_highlight_matching") frame()

-- Colors
local red, green, blue = Color.new(1, 0, 0, 1), Color.new(0, 1, 0, 1), Color.new(0, 0, 1, 1)
local h = NativeReference.new("CodeHighlighter")
h:call("add_keyword_color", { "if", red }) h:call("add_color_region", { "/*", "*/", green }) h:set("number_color", blue)
start("if x 12 /* a\nif */ if")
code:set("syntax_highlighter", h)
local function colors(line)
	local out, all = {}, call("get_line_syntax_highlighting", line)
	for c = 0, 40 do
		if all[c] then
			local v = all[c].color
			out[#out + 1] = c .. (v == red and "r" or v == green and "g" or v == blue and "b" or "-")
		end
	end
	return table.concat(out, " ")
end
eq(colors(0), "0r 2- 5b 7- 8g") eq(colors(1), "0g 5- 6r")
call("set_caret", 0, 8) press(TAB) type_text("x") eq(colors(1), "0g 5- 6r") press(4194312) eq(get("text"), "if x 12 \tx* a\nif */ if", "delete")
assert(colors(1):find("^0r"), "the region is gone")

-- Markup
local w = NativeObject.new("Widget")
assert(w:call("parse_markup", { [[<bxml><body><CodeEdit name="c" lineLengthGuidelines="80, 100" delimiterComments="//, /* */" guttersDrawLineNumbers="true"/></body></bxml>]] }):asAny(), w:call("get_error", {}):asAny())
root:call("add_child", { w }) frame()
code = w:call("find_child", { "c" }):asObject()
eq(list(get("line_length_guidelines")), "80 100") eq(call("has_comment_delimiter", "/*"), true) eq(call("has_comment_delimiter", "//"), true)
