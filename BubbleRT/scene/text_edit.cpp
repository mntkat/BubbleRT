#include "text_edit.h"

#include "../core/scene_tree.h"
#include "ranges.h"

#include <algorithm>

static const double BLINK_MSEC = 530;

typedef std::vector<uint32_t> Text;

// TextField

TextField::TextField() :
		caret(0), anchor(0), editable(true), selecting(false), keep_selection(false), caret_time(0) {
	set_focus_mode(FOCUS_ALL);
	set_mouse_default_cursor_shape(CURSOR_IBEAM);
	set_clip_contents(true);
}

void TextField::_notification(int p_what) {
	if (p_what == NOTIFICATION_FOCUS_ENTER) {
		caret_time = SceneTree::get_ticks_msec();
	} else if (p_what == NOTIFICATION_FOCUS_EXIT) {
		selecting = false;
	}
}

void TextField::_apply(const Edit &p_edit, bool p_undo) {
	const Text &out = p_undo ? p_edit.inserted : p_edit.removed, &in = p_undo ? p_edit.removed : p_edit.inserted;
	text.erase(text.begin() + p_edit.at, text.begin() + p_edit.at + out.size());
	text.insert(text.begin() + p_edit.at, in.begin(), in.end());
	caret = p_undo ? p_edit.caret_before : p_edit.caret_after;
	anchor = p_undo ? p_edit.anchor_before : p_edit.anchor_after;
	caret_time = SceneTree::get_ticks_msec();
	_text_edited(p_edit.at, &out, &in);
	_text_updated(true);
	_caret_moved();
}

bool TextField::_replace(int p_from, int p_to, const Text &p_with, bool p_typed, int p_caret, int p_anchor) {
	Edit e;
	e.at = p_from;
	e.removed.assign(text.begin() + p_from, text.begin() + p_to);
	for (size_t i = 0; i < p_with.size(); i++) {
		uint32_t c = p_with[i];
		if (c == '\r') {
			continue;
		}
		if (c == '\n' && !_is_multiline()) {
			c = ' ';
		}
		if (c >= 32 || c == '\n' || c == '\t') {
			e.inserted.push_back(c);
		}
	}
	int limit = _max_length();
	if (limit > 0) {
		int room = fz_max(0, limit - ((int)text.size() - (p_to - p_from)));
		if ((int)e.inserted.size() > room) {
			emit_signal("text_change_rejected", utf8_encode(e.inserted, room, (int)e.inserted.size()));
			e.inserted.resize(room);
		}
	}
	if (e.removed.empty() && e.inserted.empty()) {
		return false;
	}
	e.caret_before = caret;
	e.anchor_before = anchor;
	int size = (int)(text.size() - e.removed.size() + e.inserted.size());
	e.caret_after = p_caret < 0 ? p_from + (int)e.inserted.size() : fz_min(p_caret, size);
	e.anchor_after = p_anchor < 0 ? e.caret_after : fz_min(p_anchor, size);
	e.typed = p_typed && e.removed.empty() && e.inserted.size() == 1;
	redo_stack.clear();
	Edit *last = undo_stack.empty() ? NULL : &undo_stack.back();
	// A run of typing is undone together, a word at a time.
	if (last && e.typed && last->typed && last->at + (int)last->inserted.size() == e.at && last->inserted.back() > ' ') {
		last->inserted.push_back(e.inserted[0]);
		last->caret_after = e.caret_after;
		last->anchor_after = e.anchor_after;
	} else {
		undo_stack.push_back(e);
		if (undo_stack.size() > 1000) {
			undo_stack.erase(undo_stack.begin(), undo_stack.begin() + 200);
		}
	}
	_apply(e, false);
	return true;
}

void TextField::_set_text(const String &p_text) {
	text.clear();
	Text decoded;
	utf8_decode(p_text, decoded);
	for (size_t i = 0; i < decoded.size(); i++) {
		if (decoded[i] != '\r') {
			text.push_back(decoded[i] == '\n' && !_is_multiline() ? ' ' : decoded[i]);
		}
	}
	undo_stack.clear();
	redo_stack.clear();
	caret = fz_min(caret, (int)text.size());
	anchor = caret;
	_text_edited(0, NULL, NULL);
	_text_updated(false);
	_caret_moved();
}

void TextField::_type(uint32_t p_char) {
	_replace(get_selection_from(), get_selection_to(), Text(1, p_char), true);
}

void TextField::clear() {
	_set_text(String());
}

void TextField::set_editable(bool p_editable) {
	editable = p_editable;
	queue_redraw();
}

void TextField::_move_caret(int p_to, bool p_select) {
	caret = fz_clamp(p_to, 0, (int)text.size());
	if (!p_select) {
		anchor = caret;
	}
	caret_time = SceneTree::get_ticks_msec();
	_caret_moved();
}

static int char_class(uint32_t p_char) {
	if (p_char == ' ' || p_char == '\t') {
		return 0;
	}
	if (p_char == '\n') {
		return 1;
	}
	bool word = p_char > 127 || p_char == '_' || (p_char >= '0' && p_char <= '9') || (p_char >= 'a' && p_char <= 'z') ||
			(p_char >= 'A' && p_char <= 'Z');
	return word ? 2 : 3;
}

int TextField::_word_edge(int p_from, int p_direction) const {
	int at = p_from, size = (int)text.size();
	if (p_direction < 0) {
		while (at > 0 && char_class(text[at - 1]) == 0) {
			at--;
		}
		for (int kind = at > 0 ? char_class(text[at - 1]) : 0; at > 0 && char_class(text[at - 1]) == kind; at--) {
		}
	} else {
		for (int kind = at < size ? char_class(text[at]) : 0; at < size && kind && char_class(text[at]) == kind; at++) {
		}
		while (at < size && char_class(text[at]) == 0) {
			at++;
		}
	}
	return at;
}

void TextField::_select_word(int p_at) {
	int from = p_at, to = p_at, size = (int)text.size();
	int kind = to < size ? char_class(text[to]) : from > 0 ? char_class(text[from - 1]) : 0;
	while (from > 0 && char_class(text[from - 1]) == kind) {
		from--;
	}
	while (to < size && char_class(text[to]) == kind) {
		to++;
	}
	select(from, to);
}

void TextField::select(int p_from, int p_to) {
	int size = (int)text.size();
	anchor = fz_clamp(p_from, 0, size);
	caret = p_to < 0 ? size : fz_clamp(p_to, 0, size);
	_caret_moved();
}

void TextField::deselect() {
	anchor = caret;
	queue_redraw();
}

void TextField::insert_text_at_caret(const String &p_text) {
	Text decoded;
	utf8_decode(p_text, decoded);
	_replace(get_selection_from(), get_selection_to(), decoded, false);
}

void TextField::copy() const {
	if (has_selection() && !_is_secret() && Render::is_available()) {
		Render::call("set_clipboard", get_selected_text());
	}
}

void TextField::cut() {
	copy();
	if (editable && !_is_secret()) {
		_replace(get_selection_from(), get_selection_to(), Text(), false);
	}
}

void TextField::paste() {
	if (editable && Render::is_available()) {
		insert_text_at_caret(Render::call("get_clipboard").as_string());
	}
}

void TextField::undo() {
	if (!undo_stack.empty()) {
		Edit e = undo_stack.back();
		undo_stack.pop_back();
		redo_stack.push_back(e);
		_apply(e, true);
	}
}

void TextField::redo() {
	if (!redo_stack.empty()) {
		Edit e = redo_stack.back();
		redo_stack.pop_back();
		undo_stack.push_back(e);
		_apply(e, false);
	}
}

bool TextField::_caret_shown() const {
	if (!has_focus()) {
		return false;
	}
	double now = SceneTree::get_ticks_msec(), phase = (now - caret_time) / BLINK_MSEC;
	Canvas::queue_redraw_at(caret_time + (floor(phase) + 1) * BLINK_MSEC);
	return ((int64_t)phase & 1) == 0;
}

float TextField::_advance_of(uint32_t p_char, const Font *p_font, int p_size, float p_stop, float p_x) {
	if (p_char == '\t' && p_stop > 0) {
		return (floorf(p_x / p_stop) + 1) * p_stop - p_x;
	}
	return (float)p_font->get_char_advance((int)p_char, p_size);
}

float TextField::_advance(int p_index, float p_x) const {
	uint32_t c = _is_secret() ? 0x2022 : text[p_index];
	return _advance_of(c, get_theme_font().ptr(), get_theme_font_size(), _tab_stop(), p_x);
}

float TextField::_width(int p_from, int p_to, float p_x) const {
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	float width = 0, stop = _tab_stop();
	for (int i = p_from; i < p_to; i++) {
		width += _advance_of(_is_secret() ? 0x2022 : text[i], font.ptr(), size, stop, p_x + width);
	}
	return width;
}

void TextField::_draw_run(int p_from, int p_to, const Vector2 &p_at, bool p_newline, const Color *p_colors) const {
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	int from = fz_clamp(get_selection_from(), p_from, p_to), to = fz_clamp(get_selection_to(), p_from, p_to);
	bool tail = p_newline && get_selection_from() <= p_to && get_selection_to() > p_to; // The newline is selected too.
	float x = p_at.x;
	if (from < to || tail) {
		float before = _width(p_from, from);
		Vector2 at(x + before, p_at.y - font->get_ascent(size));
		if (!has_selection()) {
			tail = false;
		}
		Canvas::fill_rect(Rect2(at, Vector2(_width(from, to, before) + (tail ? size / 3 : 0), (float)font->get_height(size))),
				get_theme_color("selection_color"));
	}
	Color plain = _font_color(), selected = get_theme_color("font_selected_color"), color = plain;
	float stop = _tab_stop(), run_x = x;
	String run;
	for (int i = p_from; i < p_to; i++) {
		uint32_t c = _is_secret() ? 0x2022 : text[i];
		Color wanted = i >= from && i < to ? selected : p_colors ? p_colors[i - p_from] : plain;
		// Tabs are gaps, so what is between them is drawn on its own.
		if (c == '\t' || wanted != color) {
			Canvas::draw_string(font.ptr(), Vector2(run_x, p_at.y), run, size, color);
			run.clear();
			color = wanted;
			run_x = x;
		}
		x += _advance_of(c, font.ptr(), size, stop, x - p_at.x);
		if (c == '\t') {
			run_x = x;
		} else {
			utf8_append(run, c);
		}
	}
	Canvas::draw_string(font.ptr(), Vector2(run_x, p_at.y), run, size, color);
}

void TextField::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	bool kept = keep_selection;
	keep_selection = false;
	if (button) {
		if (kept && button->is_pressed()) {
			accept_event();
			return;
		}
		if (button->get_button_index() != MOUSE_BUTTON_LEFT) {
			return;
		}
		accept_event();
		if (button->is_pressed()) {
			int at = _position_at(button->get_position());
			if (button->is_double_click()) {
				_select_word(at);
			} else {
				_move_caret(at, button->is_shift_pressed());
				selecting = true;
			}
		} else {
			selecting = false;
		}
		return;
	}
	if (mouse) {
		if (selecting) {
			_move_caret(_position_at(mouse->get_position()), true);
			accept_event();
		}
		return;
	}
	const InputEventKey *key = Object::cast_to<InputEventKey>(p_event.ptr());
	if (!key || !key->is_pressed()) {
		return;
	}
	if (!key->get_keycode()) {
		// Typed text. Ctrl with Alt is AltGr, which types on many keyboards.
		if (editable && key->get_unicode() >= 32 && key->get_unicode() != 127) {
			_type((uint32_t)key->get_unicode());
			accept_event();
		}
		return;
	}
	bool ctrl = key->is_ctrl_pressed() && !key->is_alt_pressed(), shift = key->is_shift_pressed();
	bool done = true;
	switch (key->get_keycode()) {
		case KEY_LEFT:
			_move_caret(has_selection() && !shift && !ctrl ? get_selection_from()
							: _visible_position(ctrl ? _word_edge(caret, -1) : caret - 1, -1), shift);
			break;
		case KEY_RIGHT:
			_move_caret(has_selection() && !shift && !ctrl ? get_selection_to()
							: _visible_position(ctrl ? _word_edge(caret, 1) : caret + 1, 1), shift);
			break;
		case KEY_HOME:
			_move_caret(ctrl ? 0 : _line_start(caret), shift);
			break;
		case KEY_END:
			_move_caret(ctrl ? (int)text.size() : _line_end(caret), shift);
			break;
		case KEY_BACKSPACE:
		case KEY_DELETE:
			if (editable) {
				bool back = key->get_keycode() == KEY_BACKSPACE;
				int from = get_selection_from(), to = get_selection_to();
				if (from == to) {
					int edge = ctrl ? _word_edge(caret, back ? -1 : 1) : caret + (back ? -1 : 1);
					from = fz_max(0, fz_min(from, edge));
					to = fz_min((int)text.size(), fz_max(to, edge));
				}
				_replace(from, to, Text(), false);
			}
			break;
		default:
			done = false;
	}
	if (!done && ctrl) {
		done = true;
		switch (key->get_keycode()) {
			case KEY_A:
				select_all();
				break;
			case KEY_C:
			case KEY_INSERT:
				copy();
				break;
			case KEY_X:
				cut();
				break;
			case KEY_V:
				paste();
				break;
			case KEY_Z:
				if (editable) {
					if (shift) {
						redo();
					} else {
						undo();
					}
				}
				break;
			case KEY_Y:
				if (editable) {
					redo();
				}
				break;
			default:
				done = false;
		}
	}
	if (done || _extra_key(key)) {
		accept_event();
	}
}

void TextField::_bind_methods() {
	UI_BIND_BOOL(TextField, editable);
	UI_BIND(TextField, Variant::STRING, placeholder_text);
	ClassDB::bind_method(D_METHOD("clear"), &TextField::clear);
	ClassDB::bind_method(D_METHOD("has_selection"), &TextField::has_selection);
	ClassDB::bind_method(D_METHOD("get_selected_text"), &TextField::get_selected_text);
	ClassDB::bind_method(D_METHOD("select", "from", "to"), &TextField::select, 0, -1);
	ClassDB::bind_method(D_METHOD("select_all"), &TextField::select_all);
	ClassDB::bind_method(D_METHOD("deselect"), &TextField::deselect);
	ClassDB::bind_method(D_METHOD("insert_text_at_caret", "text"), &TextField::insert_text_at_caret);
	ClassDB::bind_method(D_METHOD("copy"), &TextField::copy);
	ClassDB::bind_method(D_METHOD("cut"), &TextField::cut);
	ClassDB::bind_method(D_METHOD("paste"), &TextField::paste);
	ClassDB::bind_method(D_METHOD("undo"), &TextField::undo);
	ClassDB::bind_method(D_METHOD("redo"), &TextField::redo);
	ClassDB::bind_method(D_METHOD("has_undo"), &TextField::has_undo);
	ClassDB::bind_method(D_METHOD("has_redo"), &TextField::has_redo);
	ADD_SIGNAL(MethodInfo("text_change_rejected", PropertyInfo(Variant::STRING, "rejected_substring")));
}

// LineEdit

LineEdit::LineEdit() :
		alignment(0), max_length(0), secret(false), clear_button_enabled(false), expand_to_text_length(false),
		select_all_on_focus(false), scroll(0) {}

void LineEdit::set_text(const String &p_text) {
	if (p_text != get_text()) {
		_set_text(p_text);
	}
}

void LineEdit::_text_updated(bool p_by_user) {
	if (expand_to_text_length) {
		update_minimum_size();
	}
	queue_redraw();
	if (p_by_user) {
		emit_signal("text_changed", get_text());
	}
}

Rect2 LineEdit::_get_clear_rect() const {
	if (!clear_button_enabled || text.empty() || !editable) {
		return Rect2();
	}
	Rect2 inner = get_theme_stylebox("normal")->get_inner_rect(Rect2(Vector2(), get_size()));
	Vector2 s = get_theme_icon("clear")->get_size();
	return Rect2(Vector2(inner.get_end().x - s.x, inner.get_center().y - s.y / 2).floor(), s);
}

Rect2 LineEdit::_get_text_rect() const {
	Rect2 inner = get_theme_stylebox("normal")->get_inner_rect(Rect2(Vector2(), get_size()));
	Rect2 clear = _get_clear_rect();
	if (clear.has_area()) {
		inner.size.x = fz_max(0.0f, inner.size.x - clear.size.x - 4);
	}
	return inner;
}

float LineEdit::_get_start() const {
	Rect2 r = _get_text_rect();
	float width = _width(0, (int)text.size()), room = r.size.x - width;
	return r.position.x + (room > 0 ? (alignment == 1 ? floorf(room / 2) : alignment == 2 ? room : 0) : -scroll);
}

void LineEdit::_caret_moved() {
	// Scrolls so the caret is in sight, and no further than the text needs.
	float at = _width(0, caret), view = _get_text_rect().size.x, total = _width(0, (int)text.size());
	scroll = fz_min(scroll, at);
	scroll = fz_max(scroll, at - view + 2);
	scroll = fz_max(0.0f, fz_min(scroll, total - view + 2));
	queue_redraw();
}

int LineEdit::_position_at(const Vector2 &p_point) const {
	float x = _get_start();
	for (int i = 0; i < (int)text.size(); i++) {
		float w = _advance(i, 0);
		if (p_point.x < x + w / 2) {
			return i;
		}
		x += w;
	}
	return (int)text.size();
}

bool LineEdit::_extra_key(const InputEventKey *p_key) {
	if (p_key->get_keycode() == KEY_ENTER && !p_key->is_echo()) {
		emit_signal("text_submitted", get_text());
		return true;
	}
	// Space comes again as text; it is not for a parent.
	return p_key->get_keycode() == KEY_SPACE && !p_key->is_ctrl_pressed();
}

int LineEdit::get_cursor_shape(const Vector2 &p_position) const {
	return _get_clear_rect().has_point(p_position) ? CURSOR_ARROW : Control::get_cursor_shape(p_position);
}

void LineEdit::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (button && button->is_pressed() && button->get_button_index() == MOUSE_BUTTON_LEFT &&
			_get_clear_rect().has_point(button->get_position())) {
		_replace(0, (int)text.size(), Text(), false);
		accept_event();
		return;
	}
	TextField::_gui_input(p_event);
}

void LineEdit::_notification(int p_what) {
	if (p_what == NOTIFICATION_FOCUS_ENTER && select_all_on_focus) {
		select_all_on_enter();
	}
}

Color LineEdit::_font_color() const {
	return get_theme_color(editable ? "font_color" : "font_uneditable_color");
}

Vector2 LineEdit::_get_minimum_size() const {
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	Vector2 content((float)(get_theme_constant("minimum_character_width") * font->get_char_advance('M', size)), (float)font->get_height(size));
	if (expand_to_text_length) {
		content.x = fz_max(content.x, _width(0, (int)text.size()) + 2);
	}
	return content + get_theme_stylebox("normal")->get_minimum_size();
}

void LineEdit::_draw() {
	Rect2 all(Vector2(), get_size());
	get_theme_stylebox(editable ? "normal" : "read_only")->draw(all);
	if (has_focus()) {
		get_theme_stylebox("focus")->draw(all);
	}
	Rect2 clear = _get_clear_rect();
	if (clear.has_area()) {
		get_theme_icon("clear")->draw(clear, get_theme_color("clear_button_color"));
	}
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	Rect2 r = _get_text_rect();
	float top = floorf(r.position.y + (r.size.y - font->get_height(size)) / 2);
	float baseline = top + font->get_ascent(size), start = _get_start();
	CanvasState saved = Canvas::get_state();
	CanvasState &now = Canvas::get_state();
	now.clip = now.clip.intersection(Rect2((now.origin + Vector2(r.position.x, 0)).round(), Vector2(r.size.x + 1, all.size.y)));
	if (text.empty() && !placeholder_text.empty()) {
		float room = r.size.x - font->get_string_width(placeholder_text, size);
		float x = r.position.x + (room > 0 ? (alignment == 1 ? floorf(room / 2) : alignment == 2 ? room : 0) : 0);
		Canvas::draw_string(font.ptr(), Vector2(x, baseline), placeholder_text, size, get_theme_color("font_placeholder_color"));
	}
	_draw_run(0, (int)text.size(), Vector2(start, baseline), false);
	if (editable && _caret_shown()) {
		float x = start + _width(0, caret);
		Canvas::fill_rect(Rect2(fz_min(x, r.get_end().x - 1), top, (float)fz_max(1, get_theme_constant("caret_width")),
								  (float)font->get_height(size)),
				get_theme_color("caret_color"));
	}
	Canvas::set_state(saved);
}

void LineEdit::_bind_methods() {
	UI_BIND(LineEdit, Variant::STRING, text);
	UI_BIND_ENUM(LineEdit, alignment, "Left,Center,Right,Fill");
	UI_BIND(LineEdit, Variant::INT, max_length);
	UI_BIND_BOOL(LineEdit, secret);
	UI_BIND_BOOL(LineEdit, clear_button_enabled);
	UI_BIND_BOOL(LineEdit, expand_to_text_length);
	UI_BIND_BOOL(LineEdit, select_all_on_focus);
	UI_BIND(LineEdit, Variant::INT, caret_column);
	ADD_SIGNAL(MethodInfo("text_changed", PropertyInfo(Variant::STRING, "new_text")));
	ADD_SIGNAL(MethodInfo("text_submitted", PropertyInfo(Variant::STRING, "new_text")));
}

// TextEdit

TextEdit::TextEdit() :
		rows_valid(false), widest(0), wanted_x(-1), wrap_mode(0), highlight_current_line(false), lines(1, 0) {
	h_scroll = memnew(HScrollBar);
	h_scroll->set_name("_h_scroll");
	add_child(h_scroll, false, INTERNAL_MODE_BACK);
	v_scroll = memnew(VScrollBar);
	v_scroll->set_name("_v_scroll");
	add_child(v_scroll, false, INTERNAL_MODE_BACK);
	h_scroll->connect("value_changed", Callable(this, "_scrolled"));
	v_scroll->connect("value_changed", Callable(this, "_scrolled"));
	h_scroll->set_visible(false);
	v_scroll->set_visible(false);
	_update_rows();
}

void TextEdit::set_text(const String &p_text) {
	_set_text(p_text);
}

void TextEdit::set_wrap_mode(int p_mode) {
	wrap_mode = p_mode;
	rows_valid = false;
	_update_scroll();
	queue_redraw();
}

float TextEdit::_row_height() const {
	return (float)(get_theme_font()->get_height(get_theme_font_size()) + get_theme_constant("line_spacing"));
}

// The room for text: inside the margins and the scroll bars.
Rect2 TextEdit::_get_view() const {
	Rect2 inner = get_theme_stylebox("normal")->get_inner_rect(Rect2(Vector2(), get_size()));
	float gutter = _get_gutter_width();
	inner.position.x += gutter;
	inner.size.x -= gutter;
	if (v_scroll->is_visible()) {
		inner.size.x -= v_scroll->get_combined_minimum_size().x;
	}
	if (h_scroll->is_visible()) {
		inner.size.y -= h_scroll->get_combined_minimum_size().y;
	}
	inner.size = inner.size.max(Vector2());
	return inner;
}

void TextEdit::_update_rows() {
	rows.clear();
	widest = 0;
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	float limit = wrap_mode ? _get_view().size.x : 0, stop = _tab_stop();
	for (int line = 0; line < (int)lines.size(); line++) {
		if (_is_line_hidden(line)) {
			continue;
		}
		int from = _line_from(line), line_end = _line_to(line);
		while (true) {
			int end = from;
			float width = 0;
			int space = -1; // After the last space that fits.
			for (; end < line_end; end++) {
				float wider = width + _advance_of(text[end], font.ptr(), size, stop, width);
				if (limit > 0 && wider > limit && end > from) {
					break;
				}
				width = wider;
				if (text[end] == ' ' || text[end] == '\t') {
					space = end + 1;
				}
			}
			bool wrapped = end < line_end;
			if (wrapped && space > from) {
				end = space;
			}
			Row r = { from, end, line };
			rows.push_back(r);
			widest = wrap_mode ? 0 : fz_max(widest, width);
			if (!wrapped) {
				break;
			}
			from = end;
		}
	}
	rows_valid = true;
}

void TextEdit::_update_scroll() {
	for (int i = 0; i < 3; i++) {
		if (i == 0 || wrap_mode) {
			_update_rows();
		}
		Rect2 inner = get_theme_stylebox("normal")->get_inner_rect(Rect2(Vector2(), get_size()));
		Rect2 view = _get_view();
		float height = rows.size() * _row_height();
		bool show_v = height > view.size.y + 0.5f, show_h = widest > view.size.x + 0.5f;
		bool same = show_v == v_scroll->is_visible() && show_h == h_scroll->is_visible();
		if (i < 2) { // Not back and forth.
			v_scroll->set_visible(show_v);
			h_scroll->set_visible(show_h);
			view = _get_view();
		}
		Vector2 bars(v_scroll->get_combined_minimum_size().x, h_scroll->get_combined_minimum_size().y);
		v_scroll->_set_rect_internal(Rect2(inner.get_end().x - bars.x, inner.position.y, bars.x, view.size.y));
		h_scroll->_set_rect_internal(Rect2(view.position.x, inner.get_end().y - bars.y, view.size.x, bars.y));
		v_scroll->set_max(fz_max(height, view.size.y));
		v_scroll->set_page(view.size.y);
		h_scroll->set_max(fz_max(widest + 2, view.size.x));
		h_scroll->set_page(view.size.x);
		if (same) {
			break;
		}
	}
}

void TextEdit::_text_edited(int p_at, const Text *p_removed, const Text *p_inserted) {
	// The lines up to the edit stay.
	int line = p_removed ? _line_at(p_at) : 0;
	lines.resize(line + 1);
	for (int i = lines[line]; i < (int)text.size(); i++) {
		if (text[i] == '\n') {
			lines.push_back(i + 1);
		}
	}
	if ((int)highlight_states.size() > line) {
		highlight_states.resize(line);
	}
}

void TextEdit::_text_updated(bool p_by_user) {
	_update_scroll();
	queue_redraw();
	if (p_by_user) {
		emit_signal("text_changed");
	}
}

void TextEdit::_resized() {
	_update_scroll();
}

void TextEdit::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED || p_what == NOTIFICATION_ENTER_TREE) {
		_update_scroll();
	}
}

int TextEdit::_row_of(int p_at) const {
	int low = 0, high = (int)rows.size() - 1;
	while (low < high) {
		int mid = (low + high + 1) / 2;
		if (rows[mid].from <= p_at) {
			low = mid;
		} else {
			high = mid - 1;
		}
	}
	return low;
}

void TextEdit::_show_caret() {
	int row = _row_of(caret);
	float height = _row_height(), y = row * height, x = _width(rows[row].from, caret);
	Rect2 view = _get_view();
	if (y < v_scroll->get_value()) {
		v_scroll->set_value(y);
	} else if (y + height > v_scroll->get_value() + view.size.y) {
		v_scroll->set_value(y + height - view.size.y);
	}
	if (x < h_scroll->get_value()) {
		h_scroll->set_value(x);
	} else if (x + 2 > h_scroll->get_value() + view.size.x) {
		h_scroll->set_value(x + 2 - view.size.x);
	}
}

void TextEdit::_caret_moved() {
	wanted_x = -1;
	_show_caret();
	queue_redraw();
	emit_signal("caret_changed");
}

int TextEdit::_position_at(const Vector2 &p_point) const {
	Rect2 view = _get_view();
	int row = fz_clamp((int)floorf((p_point.y - view.position.y + (float)v_scroll->get_value()) / _row_height()), 0, (int)rows.size() - 1);
	float x = view.position.x - (float)h_scroll->get_value();
	const Row &r = rows[row];
	float start = x, stop = _tab_stop();
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	for (int i = r.from; i < r.to; i++) {
		float w = _advance_of(text[i], font.ptr(), size, stop, x - start);
		if (p_point.x < x + w / 2) {
			return i;
		}
		x += w;
	}
	// The end of a wrapped row is the start of the next one, so stay before it.
	bool wrapped = row + 1 < (int)rows.size() && rows[row + 1].from == r.to;
	return wrapped ? fz_max(r.from, r.to - 1) : r.to;
}

int TextEdit::_line_start(int p_at) const {
	return rows[_row_of(p_at)].from;
}

int TextEdit::_line_end(int p_at) const {
	int row = _row_of(p_at);
	bool wrapped = row + 1 < (int)rows.size() && rows[row + 1].from == rows[row].to;
	return wrapped ? fz_max(rows[row].from, rows[row].to - 1) : rows[row].to;
}

bool TextEdit::_extra_key(const InputEventKey *p_key) {
	int code = p_key->get_keycode();
	if (p_key->is_ctrl_pressed()) {
		return false;
	}
	if (code == KEY_ENTER || code == KEY_TAB) {
		if (!editable || (code == KEY_TAB && p_key->is_shift_pressed())) {
			return false;
		}
		_replace(get_selection_from(), get_selection_to(), Text(1, code == KEY_TAB ? '\t' : '\n'), false);
		return true;
	}
	int page = fz_max(1, (int)(_get_view().size.y / _row_height()) - 1);
	int by = code == KEY_UP ? -1 : code == KEY_DOWN ? 1 : code == KEY_PAGEUP ? -page : code == KEY_PAGEDOWN ? page : 0;
	if (!by) {
		return code == KEY_SPACE;
	}
	int row = _row_of(caret), target = row + by;
	float x = wanted_x >= 0 ? wanted_x : _width(rows[row].from, caret);
	int to;
	if (target < 0) {
		to = 0;
	} else if (target >= (int)rows.size()) {
		to = (int)text.size();
	} else {
		Rect2 view = _get_view();
		to = _position_at(Vector2(view.position.x - (float)h_scroll->get_value() + x,
				view.position.y - (float)v_scroll->get_value() + (target + 0.5f) * _row_height()));
	}
	_move_caret(to, p_key->is_shift_pressed());
	wanted_x = x;
	return true;
}

void TextEdit::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (button && button->is_pressed() && button->get_button_index() >= MOUSE_BUTTON_WHEEL_UP) {
		double before = v_scroll->get_value();
		float by = _row_height() * 3 * button->get_factor();
		v_scroll->set_value(before + (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? -by : by));
		if (v_scroll->get_value() != before) {
			accept_event();
		}
		return;
	}
	TextField::_gui_input(p_event);
}

Color TextEdit::_font_color() const {
	return get_theme_color(editable ? "font_color" : "font_readonly_color");
}

Vector2 TextEdit::_get_minimum_size() const {
	return get_theme_stylebox("normal")->get_minimum_size() + Vector2(16, _row_height());
}

void TextEdit::_draw() {
	Rect2 all(Vector2(), get_size());
	get_theme_stylebox(editable ? "normal" : "read_only")->draw(all);
	if (has_focus()) {
		get_theme_stylebox("focus")->draw(all);
	}
	if (!rows_valid) {
		_update_scroll();
	}
	Rect2 view = _get_view();
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	float height = _row_height(), ascent = (float)font->get_ascent(size);
	CanvasState saved = Canvas::get_state();
	CanvasState &now = Canvas::get_state();
	now.clip = now.clip.intersection(Rect2((now.origin + view.position).round(), view.size + Vector2(1, 0)));
	Vector2 origin = view.position - Vector2((float)h_scroll->get_value(), (float)v_scroll->get_value());
	if (highlight_current_line) {
		int line = _line_at(caret);
		for (int i = _row_of(_line_from(line)); i < (int)rows.size() && rows[i].line == line; i++) {
			Canvas::fill_rect(Rect2(view.position.x, origin.y + floorf(i * height), view.size.x, height), get_theme_color("current_line_color"));
		}
	}
	_draw_under(view, origin);
	if (text.empty()) {
		Canvas::draw_string(font.ptr(), origin + Vector2(0, ascent), placeholder_text, size, get_theme_color("font_placeholder_color"));
	}
	int first = fz_max(0, (int)(v_scroll->get_value() / height)), last = first + (int)(view.size.y / height) + 2;
	std::vector<Color> colors;
	for (int i = first, line = -1; i < last && i < (int)rows.size(); i++) {
		const Row &r = rows[i];
		bool newline = r.to < (int)text.size() && text[r.to] == '\n';
		if (r.line != line) {
			line = r.line;
			if (!_get_line_colors(line, colors)) {
				colors.clear();
			}
		}
		_draw_run(r.from, r.to, origin + Vector2(0, floorf(i * height) + ascent), newline,
				r.to > r.from && !colors.empty() ? &colors[r.from - _line_from(line)] : NULL);
	}
	if (editable && _caret_shown()) {
		int row = _row_of(caret);
		Canvas::fill_rect(Rect2(origin + Vector2(_width(rows[row].from, caret), floorf(row * height)),
								  Vector2((float)fz_max(1, get_theme_constant("caret_width")), (float)font->get_height(size))),
				get_theme_color("caret_color"));
	}
	Canvas::set_state(saved);
	_draw_over(view, origin);
}

String TextEdit::get_line(int p_line) const {
	return p_line >= 0 && p_line < (int)lines.size() ? utf8_encode(text, _line_from(p_line), _line_to(p_line)) : String();
}

int TextEdit::get_caret_line() const {
	return _line_at(caret);
}

int TextEdit::get_caret_column() const {
	return caret - _line_from(_line_at(caret));
}

void TextEdit::set_caret(int p_line, int p_column) {
	if (p_line >= 0 && p_line < (int)lines.size()) {
		_move_caret(fz_clamp(_line_from(p_line) + p_column, _line_from(p_line), _line_to(p_line)), false);
	} else {
		_move_caret((int)text.size(), false);
	}
}

int TextEdit::_line_at(int p_at) const {
	return (int)(std::upper_bound(lines.begin(), lines.end(), p_at) - lines.begin()) - 1;
}

Vector2 TextEdit::_get_position_of(int p_at) const {
	int row = _row_of(p_at);
	return _get_view().position + Vector2(_width(rows[row].from, p_at) - (float)h_scroll->get_value(),
			floorf(row * _row_height()) - (float)v_scroll->get_value());
}

int TextEdit::_character_at(const Vector2 &p_point) const {
	Rect2 view = _get_view();
	int row = (int)floorf((p_point.y - view.position.y + (float)v_scroll->get_value()) / _row_height());
	if (!view.has_point(p_point) || row < 0 || row >= (int)rows.size()) {
		return -1;
	}
	float x = p_point.x - view.position.x + (float)h_scroll->get_value(), at = 0;
	for (int i = rows[row].from; i < rows[row].to; i++) {
		at += _advance(i, at);
		if (x < at) {
			return i;
		}
	}
	return -1;
}

Vector2i TextEdit::get_line_column_at_pos(const Vector2 &p_position) const {
	int at = _character_at(p_position);
	if (at < 0) {
		return Vector2i(-1, -1);
	}
	int line = _line_at(at);
	return Vector2i(at - _line_from(line), line);
}

// Colors

void TextEdit::set_syntax_highlighter(const Ref<SyntaxHighlighter> &p_highlighter) {
	if (syntax_highlighter == p_highlighter) {
		return;
	}
	Callable changed(this, "_highlighter_changed");
	if (syntax_highlighter.is_valid()) {
		syntax_highlighter->disconnect("changed", changed);
	}
	syntax_highlighter = p_highlighter;
	if (syntax_highlighter.is_valid()) {
		syntax_highlighter->connect("changed", changed);
	}
	_highlighter_changed();
}

void TextEdit::_highlighter_changed() {
	highlight_states.clear();
	queue_redraw();
}

bool TextEdit::_get_line_colors(int p_line, std::vector<Color> &r_colors) const {
	if (syntax_highlighter.is_null()) {
		return false;
	}
	Color plain = _font_color();
	while ((int)highlight_states.size() < p_line) {
		int line = (int)highlight_states.size();
		highlight_states.push_back(syntax_highlighter->highlight(text, _line_from(line), _line_to(line),
				line ? highlight_states[line - 1] : -1, plain, NULL));
	}
	r_colors.assign(_line_to(p_line) - _line_from(p_line), plain);
	syntax_highlighter->highlight(text, _line_from(p_line), _line_to(p_line), p_line ? highlight_states[p_line - 1] : -1, plain, &r_colors);
	return true;
}

Dictionary TextEdit::get_line_syntax_highlighting(int p_line) const {
	Dictionary out;
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), out);
	std::vector<Color> colors;
	if (_get_line_colors(p_line, colors)) {
		for (int i = 0; i < (int)colors.size(); i++) {
			if (i == 0 || colors[i] != colors[i - 1]) {
				Dictionary info;
				info.set("color", colors[i]);
				out.set(i, info);
			}
		}
	}
	return out;
}

void TextEdit::set_scroll_vertical(double p_row) {
	v_scroll->set_value(p_row * _row_height());
}

double TextEdit::get_scroll_vertical() const {
	return v_scroll->get_value() / _row_height();
}

void TextEdit::_bind_methods() {
	UI_BIND(TextEdit, Variant::STRING, text);
	UI_BIND_ENUM(TextEdit, wrap_mode, "None,Boundary");
	UI_BIND(TextEdit, Variant::FLOAT, scroll_vertical);
	UI_BIND_BOOL(TextEdit, highlight_current_line);
	UI_BIND_RES(TextEdit, syntax_highlighter, "SyntaxHighlighter");
	ClassDB::bind_method(D_METHOD("get_line_syntax_highlighting", "line"), &TextEdit::get_line_syntax_highlighting);
	ClassDB::bind_method(D_METHOD("get_caret_draw_pos"), &TextEdit::get_caret_draw_pos);
	ClassDB::bind_method(D_METHOD("get_line_column_at_pos", "position"), &TextEdit::get_line_column_at_pos);
	ClassDB::bind_method(D_METHOD("_highlighter_changed"), &TextEdit::_highlighter_changed);
	ClassDB::bind_method(D_METHOD("get_line_count"), &TextEdit::get_line_count);
	ClassDB::bind_method(D_METHOD("get_line", "line"), &TextEdit::get_line);
	ClassDB::bind_method(D_METHOD("get_caret_line"), &TextEdit::get_caret_line);
	ClassDB::bind_method(D_METHOD("get_caret_column"), &TextEdit::get_caret_column);
	ClassDB::bind_method(D_METHOD("set_caret", "line", "column"), &TextEdit::set_caret);
	ClassDB::bind_method(D_METHOD("_scrolled", "value"), &TextEdit::_scrolled);
	ADD_SIGNAL(MethodInfo("text_changed"));
	ADD_SIGNAL(MethodInfo("caret_changed"));
}
