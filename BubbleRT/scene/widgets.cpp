#include "widgets.h"

#include "ranges.h"

// TextureRect

Vector2 TextureRect::_get_minimum_size() const {
	return texture.is_valid() && expand_mode == 0 ? texture->get_size() : Vector2();
}

void TextureRect::_draw() {
	if (texture.is_null()) {
		return;
	}
	Vector2 size = get_size(), own = texture->get_size();
	Rect2 to(Vector2(), size), from(Vector2(), own);
	if (own.x <= 0 || own.y <= 0 || !to.has_area()) {
		return;
	}
	float fit = fz_min(size.x / own.x, size.y / own.y), cover = fz_max(size.x / own.x, size.y / own.y);
	switch (stretch_mode) {
		case 1: // Tile
			call("draw_texture_rect", texture, to, true);
			return;
		case 2: // Keep
			to.size = own;
			break;
		case 3: // KeepCentered
			to = Rect2(((size - own) / 2).floor(), own);
			break;
		case 4: // KeepAspect
			to.size = own * fit;
			break;
		case 5: // KeepAspectCentered
			to = Rect2((size - own * fit) / 2, own * fit);
			break;
		case 6: // KeepAspectCovered
			from.size = size / cover;
			from.position = (own - from.size) / 2;
			break;
	}
	Canvas::draw_texture(texture.ptr(), to, from, Color(1, 1, 1, 1));
}

void TextureRect::_bind_methods() {
	UI_BIND_RES(TextureRect, texture, "Texture2D");
	UI_BIND_ENUM(TextureRect, expand_mode, "KeepSize,IgnoreSize");
	UI_BIND_ENUM(TextureRect, stretch_mode, "Scale,Tile,Keep,KeepCentered,KeepAspect,KeepAspectCentered,KeepAspectCovered");
}

void ColorRect::_bind_methods() {
	UI_BIND(ColorRect, Variant::COLOR, color);
}

Vector2 Separator::_get_minimum_size() const {
	float thick = (float)fz_max(get_theme_constant("separation"), 1);
	Vector2 min = get_theme_stylebox("separator")->get_minimum_size();
	return Object::cast_to<HSeparator>(this) ? Vector2(min.x, fz_max(min.y, thick)) : Vector2(fz_max(min.x, thick), min.y);
}

// Label

Label::Label() :
		horizontal_alignment(0), vertical_alignment(0), autowrap_mode(0), text_overrun_behavior(0), clip_text(false),
		uppercase(false), lines_width(-1), lines_font_size(0), lines_valid(false) {
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_size_flags_vertical(SIZE_SHRINK_CENTER);
}

void Label::_text_changed() {
	lines_valid = false;
	update_minimum_size();
}

void Label::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		lines_valid = false;
	}
}

void Label::_update_lines() {
	float limit = get_theme_stylebox("normal")->get_inner_rect(Rect2(Vector2(), get_size())).size.x;
	int size = get_theme_font_size();
	if (lines_valid && size == lines_font_size && (!autowrap_mode || limit == lines_width)) {
		return;
	}
	lines_valid = true;
	lines_width = limit;
	lines_font_size = size;
	lines.clear();
	Ref<Font> font = get_theme_font();
	String shown = text;
	for (size_t i = 0; uppercase && i < shown.size(); i++) {
		shown[i] = shown[i] >= 'a' && shown[i] <= 'z' ? shown[i] - 'a' + 'A' : shown[i];
	}
	std::vector<String> paragraphs = str_split(str_replace(shown, "\r", ""), "\n");
	for (size_t p = 0; p < paragraphs.size(); p++) {
		const String &s = paragraphs[p];
		if (!autowrap_mode || limit <= 0) {
			lines.push_back(s);
			continue;
		}
		size_t from = 0, space = String::npos;
		float width = 0;
		for (size_t i = 0; i < s.size();) {
			size_t at = i;
			uint32_t c = utf8_next(s, i);
			width += font->get_char_advance((int)c, size);
			if (c == ' ') {
				space = at;
				continue; // A space may hang over the end.
			}
			if (width <= limit || at == from) {
				continue;
			}
			// Mode 1 breaks anywhere; the others between words, and long words where they must.
			bool word = autowrap_mode != 1 && space != String::npos && space >= from;
			if (!word && autowrap_mode == 2) {
				continue;
			}
			size_t end = word ? space : at;
			lines.push_back(s.substr(from, end - from));
			from = word ? space + 1 : at;
			i = from;
			width = 0;
			space = String::npos;
		}
		lines.push_back(s.substr(from));
	}
}

void Label::_resized() {
	if (autowrap_mode) {
		update_minimum_size(); // The height depends on the width.
	}
}

Vector2 Label::_get_minimum_size() const {
	const_cast<Label *>(this)->_update_lines();
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size(), count = (int)lines.size();
	Vector2 min(0, (float)(count * font->get_height(size) + (count - 1) * get_theme_constant("line_spacing")));
	if (autowrap_mode) {
		min.x = 1;
	} else if (!clip_text && !text_overrun_behavior) {
		for (int i = 0; i < count; i++) {
			min.x = fz_max(min.x, (float)font->get_string_width(lines[i], size));
		}
	}
	if (autowrap_mode && clip_text) {
		min.y = (float)font->get_height(size);
	}
	return min + get_theme_stylebox("normal")->get_minimum_size();
}

// Cuts a line to a width, ending in "..." when p_ellipsis.
static String trim_line(const String &p_line, const Ref<Font> &p_font, int p_size, float p_width, bool p_ellipsis) {
	if (p_font->get_string_width(p_line, p_size) <= p_width) {
		return p_line;
	}
	float room = p_width - (p_ellipsis ? p_font->get_string_width("...", p_size) : 0), used = 0;
	size_t end = 0;
	for (size_t i = 0; i < p_line.size(); end = i) {
		used += p_font->get_char_advance((int)utf8_next(p_line, i), p_size);
		if (used > room) {
			break;
		}
	}
	return p_line.substr(0, end) + (p_ellipsis ? "..." : "");
}

void Label::_draw() {
	_update_lines();
	Ref<StyleBox> style = get_theme_stylebox("normal");
	Rect2 all(Vector2(), get_size()), inner = style->get_inner_rect(all);
	style->draw(all);
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size(), height = font->get_height(size), spacing = get_theme_constant("line_spacing");
	float total = (float)((int)lines.size() * (height + spacing) - spacing), room = inner.size.y - total;
	float y = inner.position.y + (vertical_alignment == 1 ? floorf(room / 2) : vertical_alignment == 2 ? room : 0);
	Color color = get_theme_color("font_color"), shadow = get_theme_color("font_shadow_color");
	Vector2 offset((float)get_theme_constant("shadow_offset_x"), (float)get_theme_constant("shadow_offset_y"));
	CanvasState saved = Canvas::get_state();
	if (clip_text) {
		CanvasState &now = Canvas::get_state();
		now.clip = now.clip.intersection(Rect2(now.origin.round(), all.size));
	}
	for (size_t i = 0; i < lines.size(); i++) {
		String line = text_overrun_behavior ? trim_line(lines[i], font, size, inner.size.x, text_overrun_behavior > 2) : lines[i];
		float left = inner.size.x - font->get_string_width(line, size);
		float x = inner.position.x + (horizontal_alignment == 1 ? floorf(left / 2) : horizontal_alignment == 2 ? left : 0);
		Vector2 at(x, y + font->get_ascent(size));
		if (shadow.a > 0) {
			Canvas::draw_string(font.ptr(), at + offset, line, size, shadow);
		}
		Canvas::draw_string(font.ptr(), at, line, size, color);
		y += height + spacing;
	}
	Canvas::set_state(saved);
}

void Label::_bind_methods() {
	UI_BIND(Label, Variant::STRING, text);
	UI_BIND_ENUM(Label, horizontal_alignment, "Left,Center,Right,Fill");
	UI_BIND_ENUM(Label, vertical_alignment, "Top,Center,Bottom,Fill");
	UI_BIND_ENUM(Label, autowrap_mode, "Off,Arbitrary,Word,WordSmart");
	UI_BIND_ENUM(Label, text_overrun_behavior, "None,TrimChar,TrimWord,Ellipsis,WordEllipsis");
	UI_BIND_BOOL(Label, clip_text);
	UI_BIND_BOOL(Label, uppercase);
	ClassDB::bind_method(D_METHOD("get_line_count"), &Label::get_line_count);
}

// ButtonGroup

BaseButton *ButtonGroup::get_pressed_button() const {
	for (size_t i = 0; i < buttons.size(); i++) {
		BaseButton *b = ObjectDB::get_instance<BaseButton>(buttons[i]);
		if (b && b->is_button_pressed()) {
			return b;
		}
	}
	return NULL;
}

Array ButtonGroup::get_buttons() const {
	Array out;
	for (size_t i = 0; i < buttons.size(); i++) {
		out.push_back(Variant(ObjectDB::get_instance(buttons[i])));
	}
	return out;
}

void ButtonGroup::_bind_methods() {
	UI_BIND_BOOL(ButtonGroup, allow_unpress);
	ClassDB::bind_method(D_METHOD("get_pressed_button"), &ButtonGroup::get_pressed_button);
	ClassDB::bind_method(D_METHOD("get_buttons"), &ButtonGroup::get_buttons);
	ADD_SIGNAL(MethodInfo("pressed", PropertyInfo(Variant::OBJECT, "button")));
}

// BaseButton

BaseButton::BaseButton() :
		disabled(false), toggle_mode(false), button_pressed(false), pressing(false), inside(false), action_mode(1) {
	set_focus_mode(FOCUS_ALL);
}

BaseButton::~BaseButton() {
	set_button_group(Ref<ButtonGroup>());
}

void BaseButton::set_button_group(const Ref<ButtonGroup> &p_group) {
	if (button_group.is_valid()) {
		std::vector<ObjectID> &list = button_group->buttons;
		for (size_t i = 0; i < list.size(); i++) {
			if (list[i] == get_instance_id()) {
				list.erase(list.begin() + i);
				break;
			}
		}
	}
	button_group = p_group;
	if (button_group.is_valid()) {
		button_group->buttons.push_back(get_instance_id());
	}
	queue_redraw();
}

void BaseButton::set_disabled(bool p_disabled) {
	if (disabled != p_disabled) {
		disabled = p_disabled;
		pressing = false;
		queue_redraw();
	}
}

void BaseButton::set_pressed_no_signal(bool p_pressed) {
	button_pressed = p_pressed;
	queue_redraw();
}

void BaseButton::set_button_pressed(bool p_pressed) {
	if (!toggle_mode || button_pressed == p_pressed) {
		return;
	}
	button_pressed = p_pressed;
	queue_redraw();
	if (p_pressed && button_group.is_valid()) {
		std::vector<ObjectID> others = button_group->buttons;
		for (size_t i = 0; i < others.size(); i++) {
			BaseButton *b = ObjectDB::get_instance<BaseButton>(others[i]);
			if (b && b != this) {
				b->set_button_pressed(false);
			}
		}
		button_group->emit_signal("pressed", Variant(this));
	}
	emit_signal("toggled", button_pressed);
}

int BaseButton::get_draw_mode() const {
	if (disabled) {
		return DRAW_DISABLED;
	}
	if (pressing) {
		return inside != button_pressed ? DRAW_PRESSED : DRAW_NORMAL;
	}
	if (is_hovered_by_mouse()) {
		return button_pressed ? DRAW_HOVER_PRESSED : DRAW_HOVER;
	}
	return button_pressed ? DRAW_PRESSED : DRAW_NORMAL;
}

void BaseButton::_activate() {
	if (toggle_mode && !(button_pressed && button_group.is_valid() && !button_group->is_allow_unpress())) {
		set_button_pressed(!button_pressed);
	}
	ObjectID id = get_instance_id();
	_pressed();
	if (ObjectDB::get_instance(id)) {
		emit_signal("pressed");
	}
}

void BaseButton::_notification(int p_what) {
	if (p_what == NOTIFICATION_EXIT_TREE || p_what == NOTIFICATION_VISIBILITY_CHANGED) {
		pressing = false;
	}
}

void BaseButton::_gui_input(const Ref<InputEvent> &p_event) {
	if (disabled) {
		return;
	}
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	bool act = false;
	if (button) {
		if (button->get_button_index() != MOUSE_BUTTON_LEFT) {
			return;
		}
		accept_event();
		if (button->is_pressed()) {
			pressing = inside = true;
			emit_signal("button_down");
			act = action_mode == 0;
		} else if (pressing) {
			pressing = false;
			emit_signal("button_up");
			act = action_mode == 1 && has_point(button->get_position());
		}
	} else if (mouse) {
		if (pressing) {
			inside = has_point(mouse->get_position());
			queue_redraw();
		}
		return;
	} else if (p_event->is_action("ui_accept")) {
		accept_event();
		if (p_event->is_pressed() && !p_event->is_echo()) {
			pressing = inside = true;
			emit_signal("button_down");
			act = action_mode == 0;
		} else if (!p_event->is_pressed() && pressing) {
			pressing = false;
			emit_signal("button_up");
			act = action_mode == 1;
		}
	}
	queue_redraw();
	if (act) {
		_activate();
	}
}

void BaseButton::_bind_methods() {
	UI_BIND_BOOL(BaseButton, disabled);
	UI_BIND_BOOL(BaseButton, toggle_mode);
	UI_BIND_BOOL(BaseButton, button_pressed);
	UI_BIND_ENUM(BaseButton, action_mode, "Press,Release");
	UI_BIND_RES(BaseButton, button_group, "ButtonGroup");
	ClassDB::bind_method(D_METHOD("set_pressed_no_signal", "pressed"), &BaseButton::set_pressed_no_signal);
	ClassDB::bind_method(D_METHOD("get_draw_mode"), &BaseButton::get_draw_mode);
	ADD_SIGNAL(MethodInfo("pressed"));
	ADD_SIGNAL(MethodInfo("button_down"));
	ADD_SIGNAL(MethodInfo("button_up"));
	ADD_SIGNAL(MethodInfo("toggled", PropertyInfo(Variant::BOOL, "toggled_on")));
}

// Button

Ref<StyleBox> Button::_get_style() const {
	static const char *const styles[] = { "normal", "pressed", "hover", "disabled", "hover_pressed" };
	return get_theme_stylebox(styles[get_draw_mode()]);
}

Color Button::_get_font_color() const {
	static const char *const colors[] = { "font_color", "font_pressed_color", "font_hover_color", "font_disabled_color",
		"font_hover_pressed_color" };
	int mode = get_draw_mode();
	return get_theme_color(mode == DRAW_NORMAL && has_focus() ? "font_focus_color" : colors[mode]);
}

Vector2 Button::_get_minimum_size() const {
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size(), gap = get_theme_constant("h_separation");
	Vector2 content(0, fz_max(_get_extra_height(), text.empty() && icon.is_valid() ? 0 : (float)font->get_height(size)));
	if (!clip_text) {
		content.x = (float)font->get_string_width(text, size);
	}
	if (icon.is_valid()) {
		content.x += icon->get_width() + (text.empty() ? 0 : gap);
		content.y = fz_max(content.y, (float)icon->get_height());
	}
	content.x += _get_left_room() + _get_right_room();
	return content + get_theme_stylebox("normal")->get_minimum_size();
}

void Button::_draw() {
	Rect2 all(Vector2(), get_size());
	Ref<StyleBox> style = _get_style();
	int mode = get_draw_mode();
	if (!flat || mode != DRAW_NORMAL) {
		style->draw(all);
	}
	if (has_focus()) {
		get_theme_stylebox("focus")->draw(all);
	}
	Rect2 inner = style->get_inner_rect(all);
	inner.position.x += _get_left_room();
	inner.size.x -= _get_left_room() + _get_right_room();
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size(), gap = get_theme_constant("h_separation");
	float icon_room = icon.is_valid() ? icon->get_width() + (text.empty() ? 0.0f : (float)gap) : 0;
	String shown = clip_text ? trim_line(text, font, size, inner.size.x - icon_room, false) : text;
	float width = icon_room + font->get_string_width(shown, size), room = inner.size.x - width;
	float x = inner.position.x + (alignment == 1 ? floorf(room / 2) : alignment == 2 ? room : 0);
	if (icon.is_valid()) {
		Vector2 s = icon->get_size();
		icon->draw(Rect2(Vector2(x, floorf(inner.get_center().y - s.y / 2)), s), Color(1, 1, 1, mode == DRAW_DISABLED ? 0.5f : 1.0f));
		x += icon_room;
	}
	float y = floorf(inner.position.y + (inner.size.y - font->get_height(size)) / 2) + font->get_ascent(size);
	Canvas::draw_string(font.ptr(), Vector2(x, y), shown, size, _get_font_color());
}

void Button::_bind_methods() {
	UI_BIND(Button, Variant::STRING, text);
	UI_BIND_RES(Button, icon, "Texture2D");
	UI_BIND_ENUM(Button, alignment, "Left,Center,Right");
	UI_BIND_BOOL(Button, flat);
	UI_BIND_BOOL(Button, clip_text);
}

// CheckBox and CheckButton

CheckBox::CheckBox() {
	set_toggle_mode(true);
	set_alignment(0);
}

Ref<Texture2D> CheckBox::_get_box(bool p_on) const {
	if (get_button_group().is_valid()) {
		return get_theme_icon(p_on ? "radio_checked" : "radio_unchecked");
	}
	return get_theme_icon(p_on ? "checked" : "unchecked");
}

float CheckBox::_get_left_room() const {
	return (float)_get_box(false)->get_width() + (get_text().empty() ? 0 : get_theme_constant("h_separation"));
}

float CheckBox::_get_extra_height() const {
	return (float)_get_box(false)->get_height();
}

void CheckBox::_draw() {
	Button::_draw();
	Ref<Texture2D> box = _get_box(is_button_pressed());
	Rect2 inner = _get_style()->get_inner_rect(Rect2(Vector2(), get_size()));
	Vector2 s = box->get_size();
	box->draw(Rect2(Vector2(inner.position.x, floorf(inner.get_center().y - s.y / 2)), s), Color(1, 1, 1, is_disabled() ? 0.5f : 1.0f));
}

CheckButton::CheckButton() {
	set_toggle_mode(true);
	set_alignment(0);
}

Ref<Texture2D> CheckButton::_get_switch(bool p_on) const {
	return get_theme_icon(p_on ? "switch_checked" : "switch_unchecked");
}

float CheckButton::_get_right_room() const {
	return (float)_get_switch(false)->get_width() + (get_text().empty() ? 0 : get_theme_constant("h_separation"));
}

float CheckButton::_get_extra_height() const {
	return (float)_get_switch(false)->get_height();
}

void CheckButton::_draw() {
	Button::_draw();
	Ref<Texture2D> icon = _get_switch(is_button_pressed());
	Rect2 inner = _get_style()->get_inner_rect(Rect2(Vector2(), get_size()));
	Vector2 s = icon->get_size();
	icon->draw(Rect2(Vector2(inner.get_end().x - s.x, floorf(inner.get_center().y - s.y / 2)), s),
			Color(1, 1, 1, is_disabled() ? 0.5f : 1.0f));
}

// PopupMenu

int PopupMenu::_add(const String &p_text, int p_id) {
	Item item;
	item.text = p_text;
	item.id = p_id < 0 ? (int)items.size() : p_id;
	item.check = 0;
	item.checked = item.disabled = item.separator = false;
	items.push_back(item);
	update_minimum_size();
	return (int)items.size() - 1;
}

void PopupMenu::add_icon_item(const Ref<Texture2D> &p_icon, const String &p_label, int p_id) {
	int i = _add(p_label, p_id);
	items[i].icon = p_icon;
}

void PopupMenu::add_check_item(const String &p_label, int p_id) {
	int i = _add(p_label, p_id);
	items[i].check = 1;
}

void PopupMenu::add_radio_check_item(const String &p_label, int p_id) {
	int i = _add(p_label, p_id);
	items[i].check = 2;
}

void PopupMenu::add_separator(const String &p_label, int p_id) {
	int i = _add(p_label, p_id);
	items[i].separator = true;
}

void PopupMenu::remove_item(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)items.size());
	items.erase(items.begin() + p_index);
	hover = -1;
	update_minimum_size();
}

void PopupMenu::clear() {
	items.clear();
	hover = -1;
	update_minimum_size();
	if (is_visible()) {
		reset_size();
	}
}

int PopupMenu::get_item_index(int p_id) const {
	for (size_t i = 0; i < items.size(); i++) {
		if (items[i].id == p_id) {
			return (int)i;
		}
	}
	return -1;
}

bool PopupMenu::is_item_separator(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, (int)items.size(), false);
	return items[p_index].separator;
}

float PopupMenu::_get_row_height() const {
	float height = (float)get_theme_font()->get_height(get_theme_font_size());
	for (size_t i = 0; i < items.size(); i++) {
		if (items[i].icon.is_valid()) {
			height = fz_max(height, (float)items[i].icon->get_height());
		}
	}
	return height + get_theme_constant("v_separation");
}

// The width of the check boxes and icons, the same for every item.
float PopupMenu::_get_left_room() const {
	float check = 0, icon = 0;
	int gap = get_theme_constant("h_separation");
	for (size_t i = 0; i < items.size(); i++) {
		if (items[i].check) {
			check = (float)get_theme_icon("checked", "CheckBox")->get_width() + gap;
		}
		if (items[i].icon.is_valid()) {
			icon = fz_max(icon, (float)items[i].icon->get_width() + gap);
		}
	}
	return check + icon;
}

Vector2 PopupMenu::_get_minimum_size() const {
	Vector2 out(0, _get_row_height() * items.size());
	for (size_t i = 0; i < items.size(); i++) {
		out.x = fz_max(out.x, (float)get_theme_font()->get_string_width(items[i].text, get_theme_font_size()));
	}
	out.x += _get_left_room() + get_theme_constant("item_start_padding") + get_theme_constant("item_end_padding");
	return out + get_theme_stylebox("panel")->get_minimum_size();
}

void PopupMenu::_draw() {
	Popup::_draw();
	Rect2 inner = get_theme_stylebox("panel")->get_inner_rect(Rect2(Vector2(), get_size()));
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size(), gap = get_theme_constant("h_separation");
	float height = _get_row_height(), left = _get_left_room();
	for (size_t i = 0; i < items.size(); i++) {
		const Item &item = items[i];
		Rect2 row(inner.position.x, inner.position.y + i * height, inner.size.x, height);
		float baseline = floorf(row.position.y + (height - font->get_height(size)) / 2) + font->get_ascent(size);
		if (item.separator) {
			float width = (float)font->get_string_width(item.text, size);
			Ref<StyleBox> line = get_theme_stylebox("separator");
			if (item.text.empty()) {
				line->draw(row);
			} else {
				float side = floorf((row.size.x - width) / 2) - gap;
				line->draw(Rect2(row.position, Vector2(side, height)));
				line->draw(Rect2(row.get_end().x - side, row.position.y, side, height));
				Canvas::draw_string(font.ptr(), Vector2(row.position.x + side + gap, baseline), item.text, size,
						get_theme_color("font_separator_color"));
			}
			continue;
		}
		bool over = (int)i == hover && !item.disabled;
		if (over) {
			get_theme_stylebox("hover")->draw(row);
		}
		Color tint(1, 1, 1, item.disabled ? 0.5f : 1.0f);
		float x = row.position.x + get_theme_constant("item_start_padding"), text_x = x + left;
		if (item.check) {
			Ref<Texture2D> box = get_theme_icon(item.check == 2 ? (item.checked ? "radio_checked" : "radio_unchecked")
							: item.checked ? "checked" : "unchecked", "CheckBox");
			Vector2 s = box->get_size();
			box->draw(Rect2(Vector2(x, floorf(row.get_center().y - s.y / 2)), s), tint);
		}
		if (item.icon.is_valid()) {
			Vector2 s = item.icon->get_size();
			item.icon->draw(Rect2(Vector2(text_x - s.x - gap, floorf(row.get_center().y - s.y / 2)), s), tint);
		}
		Canvas::draw_string(font.ptr(), Vector2(text_x, baseline), item.text, size,
				get_theme_color(item.disabled ? "font_disabled_color" : over ? "font_hover_color" : "font_color"));
	}
}

int PopupMenu::_get_item_at(const Vector2 &p_point) const {
	Rect2 inner = get_theme_stylebox("panel")->get_inner_rect(Rect2(Vector2(), get_size()));
	if (!inner.has_point(p_point)) {
		return -1;
	}
	int i = (int)((p_point.y - inner.position.y) / _get_row_height());
	return i < (int)items.size() && !items[i].separator ? i : -1;
}

String PopupMenu::get_tooltip(const Vector2 &p_position) const {
	int i = _get_item_at(p_position);
	return i < 0 ? String() : items[i].tooltip;
}

void PopupMenu::set_hovered_item(int p_index) {
	hover = p_index;
	queue_redraw();
}

void PopupMenu::_activate(int p_index) {
	if (p_index < 0 || items[p_index].disabled || items[p_index].separator) {
		return;
	}
	int id = items[p_index].id;
	ObjectID self = get_instance_id();
	if (!items[p_index].check) {
		hide();
	}
	if (ObjectDB::get_instance(self)) {
		emit_signal("id_pressed", id);
	}
	if (ObjectDB::get_instance(self)) {
		emit_signal("index_pressed", p_index);
	}
}

void PopupMenu::_notification(int p_what) {
	if (p_what == NOTIFICATION_MOUSE_EXIT || (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible())) {
		hover = -1;
		queue_redraw();
	}
}

void PopupMenu::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (mouse) {
		int over = _get_item_at(mouse->get_position());
		if (over != hover) {
			hover = over;
			queue_redraw();
		}
		accept_event();
		if (button && !button->is_pressed() && button->get_button_index() == MOUSE_BUTTON_LEFT) {
			_activate(over);
		}
		return;
	}
	int step = p_event->is_action_pressed("ui_down") ? 1 : p_event->is_action_pressed("ui_up") ? -1 : 0;
	int count = (int)items.size();
	if (step) {
		int at = hover < 0 && step < 0 ? 0 : hover;
		for (int i = 0; i < count; i++) {
			at = (at + step + count) % count;
			if (!items[at].separator && !items[at].disabled) {
				set_hovered_item(at);
				break;
			}
		}
		accept_event();
	} else if (p_event->is_action("ui_accept")) {
		accept_event();
		// On release, so the key does not go on to the button the menu came from.
		if (!p_event->is_pressed()) {
			_activate(hover);
		}
	}
}

#define BIND_ITEM(m_class, m_name, m_getter)                                                                \
	ClassDB::bind_method(D_METHOD("set_item_" #m_name, "index", #m_name), &m_class::set_item_##m_name);     \
	ClassDB::bind_method(D_METHOD(#m_getter, "index"), &m_class::m_getter)

void PopupMenu::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_item", "label", "id"), &PopupMenu::add_item, -1);
	ClassDB::bind_method(D_METHOD("add_icon_item", "texture", "label", "id"), &PopupMenu::add_icon_item, -1);
	ClassDB::bind_method(D_METHOD("add_check_item", "label", "id"), &PopupMenu::add_check_item, -1);
	ClassDB::bind_method(D_METHOD("add_radio_check_item", "label", "id"), &PopupMenu::add_radio_check_item, -1);
	ClassDB::bind_method(D_METHOD("add_separator", "label", "id"), &PopupMenu::add_separator, "", -1);
	ClassDB::bind_method(D_METHOD("remove_item", "index"), &PopupMenu::remove_item);
	ClassDB::bind_method(D_METHOD("clear"), &PopupMenu::clear);
	ClassDB::bind_method(D_METHOD("get_item_count"), &PopupMenu::get_item_count);
	ClassDB::bind_method(D_METHOD("get_item_index", "id"), &PopupMenu::get_item_index);
	ClassDB::bind_method(D_METHOD("is_item_separator", "index"), &PopupMenu::is_item_separator);
	BIND_ITEM(PopupMenu, text, get_item_text);
	BIND_ITEM(PopupMenu, tooltip, get_item_tooltip);
	BIND_ITEM(PopupMenu, icon, get_item_icon);
	BIND_ITEM(PopupMenu, metadata, get_item_metadata);
	BIND_ITEM(PopupMenu, id, get_item_id);
	BIND_ITEM(PopupMenu, checked, is_item_checked);
	BIND_ITEM(PopupMenu, disabled, is_item_disabled);
	ADD_SIGNAL(MethodInfo("id_pressed", PropertyInfo(Variant::INT, "id")));
	ADD_SIGNAL(MethodInfo("index_pressed", PropertyInfo(Variant::INT, "index")));
}

// MenuButton and OptionButton

static PopupMenu *add_menu(Button *p_button) {
	PopupMenu *menu = memnew(PopupMenu);
	menu->set_name("_menu");
	p_button->add_child(menu, false, Node::INTERNAL_MODE_BACK);
	p_button->set_toggle_mode(true); // Pressed while the menu is open.
	p_button->set_action_mode(0);
	menu->connect("popup_hide", Callable(p_button, "_menu_closed"));
	return menu;
}

static void open_menu(Button *p_button, PopupMenu *p_menu, bool p_match_width) {
	Rect2 r = p_button->get_global_rect();
	Vector2 need = p_menu->get_combined_minimum_size();
	Window *window = p_button->get_window();
	float below = r.get_end().y;
	// Above the button when there is only room there.
	Rect2 area = window ? window->get_popup_area(Vector2(r.position.x, below)) : Rect2();
	if (window && below + need.y > area.get_end().y && r.position.y - need.y >= area.position.y) {
		below = r.position.y - need.y;
	}
	p_menu->popup(Rect2(r.position.x, below, p_match_width ? r.size.x : 0, 0));
}

MenuButton::MenuButton() {
	set_flat(true);
	menu = add_menu(this);
}

void MenuButton::_menu_closed() {
	set_pressed_no_signal(false);
}

void MenuButton::show_popup() {
	emit_signal("about_to_popup");
	set_pressed_no_signal(true);
	open_menu(this, menu, false);
}

void MenuButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_popup"), &MenuButton::get_popup);
	ClassDB::bind_method(D_METHOD("show_popup"), &MenuButton::show_popup);
	ClassDB::bind_method(D_METHOD("_menu_closed"), &MenuButton::_menu_closed);
	ADD_SIGNAL(MethodInfo("about_to_popup"));
}

OptionButton::OptionButton() :
		selected(-1) {
	set_alignment(0);
	menu = add_menu(this);
	menu->connect("index_pressed", Callable(this, "_index_pressed"));
}

void OptionButton::_menu_closed() {
	set_pressed_no_signal(false);
}

void OptionButton::_index_pressed(int p_index) {
	bool changed = p_index != selected;
	select(p_index);
	if (changed) {
		emit_signal("item_selected", p_index);
	}
}

void OptionButton::_pressed() {
	set_pressed_no_signal(true);
	open_menu(this, menu, true);
	menu->set_hovered_item(selected);
}

void OptionButton::select(int p_index) {
	ERR_FAIL_COND_MSG(p_index < -1 || p_index >= get_item_count(), "There is no such item.");
	selected = p_index;
	for (int i = 0; i < get_item_count(); i++) {
		if (!menu->is_item_separator(i)) {
			menu->set_item_checked(i, i == p_index);
		}
	}
	set_text(p_index < 0 ? String() : menu->get_item_text(p_index));
	set_icon(p_index < 0 ? Ref<Texture2D>() : menu->get_item_icon(p_index));
}

void OptionButton::add_item(const String &p_label, int p_id) {
	menu->add_item(p_label, p_id);
	_items_added();
}

void OptionButton::add_icon_item(const Ref<Texture2D> &p_icon, const String &p_label, int p_id) {
	menu->add_icon_item(p_icon, p_label, p_id);
	_items_added();
}

void OptionButton::_items_added() {
	update_minimum_size();
	for (int i = 0; selected < 0 && i < get_item_count(); i++) {
		if (!menu->is_item_separator(i)) {
			select(i);
		}
	}
}

void OptionButton::remove_item(int p_index) {
	menu->remove_item(p_index);
	if (selected >= p_index) {
		select(selected == p_index ? -1 : selected - 1);
	}
	update_minimum_size();
}

void OptionButton::clear() {
	menu->clear();
	select(-1);
	update_minimum_size();
}

void OptionButton::set_item_text(int p_index, const String &p_text) {
	menu->set_item_text(p_index, p_text);
	if (p_index == selected) {
		set_text(p_text);
	}
	update_minimum_size();
}

float OptionButton::_get_right_room() const {
	return (float)get_theme_icon("arrow")->get_width() + get_theme_constant("h_separation");
}

Vector2 OptionButton::_get_minimum_size() const {
	// As wide as its widest item, so choosing one does not move things.
	Vector2 out = Button::_get_minimum_size();
	Ref<Font> font = get_theme_font();
	float rest = out.x - font->get_string_width(get_text(), get_theme_font_size());
	for (int i = 0; i < get_item_count() && !is_clip_text(); i++) {
		out.x = fz_max(out.x, rest + font->get_string_width(menu->get_item_text(i), get_theme_font_size()));
	}
	return out;
}

void OptionButton::_draw() {
	Button::_draw();
	Ref<Texture2D> arrow = get_theme_icon("arrow");
	Rect2 inner = _get_style()->get_inner_rect(Rect2(Vector2(), get_size()));
	Vector2 s = arrow->get_size();
	Color color = _get_font_color();
	arrow->draw(Rect2(Vector2(inner.get_end().x - s.x, floorf(inner.get_center().y - s.y / 2)), s), Color(1, 1, 1, color.a));
}

void OptionButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_popup"), &OptionButton::get_popup);
	ClassDB::bind_method(D_METHOD("add_item", "label", "id"), &OptionButton::add_item, -1);
	ClassDB::bind_method(D_METHOD("add_icon_item", "texture", "label", "id"), &OptionButton::add_icon_item, -1);
	ClassDB::bind_method(D_METHOD("add_separator", "text"), &OptionButton::add_separator, "");
	ClassDB::bind_method(D_METHOD("remove_item", "index"), &OptionButton::remove_item);
	ClassDB::bind_method(D_METHOD("clear"), &OptionButton::clear);
	ClassDB::bind_method(D_METHOD("get_item_count"), &OptionButton::get_item_count);
	ClassDB::bind_method(D_METHOD("select", "index"), &OptionButton::select);
	ClassDB::bind_method(D_METHOD("get_selected_id"), &OptionButton::get_selected_id);
	ClassDB::bind_method(D_METHOD("get_selected_metadata"), &OptionButton::get_selected_metadata);
	BIND_ITEM(OptionButton, text, get_item_text);
	BIND_ITEM(OptionButton, metadata, get_item_metadata);
	ClassDB::bind_method(D_METHOD("set_item_disabled", "index", "disabled"), &OptionButton::set_item_disabled);
	ClassDB::bind_method(D_METHOD("_menu_closed"), &OptionButton::_menu_closed);
	ClassDB::bind_method(D_METHOD("_index_pressed", "index"), &OptionButton::_index_pressed);
	UI_BIND(OptionButton, Variant::INT, selected);
	ADD_SIGNAL(MethodInfo("item_selected", PropertyInfo(Variant::INT, "index")));
}

// ItemList

ItemList::ItemList() :
		select_mode(SELECT_SINGLE), hover(-1), current(-1) {
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);
	v_scroll = memnew(VScrollBar);
	v_scroll->set_name("_v_scroll");
	add_child(v_scroll, false, INTERNAL_MODE_BACK);
	v_scroll->set_visible(false);
	v_scroll->connect("value_changed", Callable(this, "_scrolled"));
}

int ItemList::add_item(const String &p_text, const Ref<Texture2D> &p_icon) {
	Item item;
	item.text = p_text;
	item.icon = p_icon;
	item.selected = item.disabled = false;
	items.push_back(item);
	_update_scroll();
	queue_redraw();
	return (int)items.size() - 1;
}

void ItemList::remove_item(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)items.size());
	items.erase(items.begin() + p_index);
	hover = -1;
	if (current >= p_index) {
		current--;
	}
	_update_scroll();
	queue_redraw();
}

void ItemList::clear() {
	items.clear();
	hover = current = -1;
	_update_scroll();
	queue_redraw();
}

float ItemList::_get_row_height() const {
	float height = (float)get_theme_font()->get_height(get_theme_font_size());
	for (size_t i = 0; i < items.size(); i++) {
		if (items[i].icon.is_valid()) {
			height = fz_max(height, (float)items[i].icon->get_height());
		}
	}
	return height + get_theme_constant("v_separation");
}

void ItemList::_update_scroll() {
	Rect2 inner = get_theme_stylebox("panel")->get_inner_rect(Rect2(Vector2(), get_size()));
	float total = _get_row_height() * items.size(), width = v_scroll->get_combined_minimum_size().x;
	v_scroll->set_visible(total > inner.size.y + 0.5f && inner.size.y > 0);
	v_scroll->_set_rect_internal(Rect2(inner.get_end().x - width, inner.position.y, width, inner.size.y));
	v_scroll->set_max(fz_max(total, inner.size.y));
	v_scroll->set_page(inner.size.y);
}

Vector2 ItemList::_get_minimum_size() const {
	return get_theme_stylebox("panel")->get_minimum_size() + Vector2(40, _get_row_height());
}

void ItemList::_draw() {
	Rect2 all(Vector2(), get_size());
	Ref<StyleBox> panel = get_theme_stylebox("panel");
	panel->draw(all);
	if (has_focus()) {
		get_theme_stylebox("focus")->draw(all);
	}
	Rect2 inner = panel->get_inner_rect(all);
	inner.size.x -= v_scroll->is_visible() ? v_scroll->get_size().x : 0;
	CanvasState saved = Canvas::get_state();
	CanvasState &now = Canvas::get_state();
	now.clip = now.clip.intersection(Rect2((now.origin + inner.position).round(), inner.size));
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size(), gap = get_theme_constant("h_separation");
	float height = _get_row_height();
	for (int i = fz_max(0, (int)(v_scroll->get_value() / height)); i < (int)items.size(); i++) {
		const Item &item = items[i];
		Rect2 row(inner.position.x, floorf(inner.position.y + i * height - (float)v_scroll->get_value()), inner.size.x, height);
		if (row.position.y > inner.get_end().y) {
			break;
		}
		if (item.selected) {
			get_theme_stylebox(has_focus() ? "selected_focus" : "selected")->draw(row);
		} else if (i == hover && !item.disabled) {
			get_theme_stylebox("hovered")->draw(row);
		}
		float x = row.position.x + gap;
		if (item.icon.is_valid()) {
			Vector2 s = item.icon->get_size();
			item.icon->draw(Rect2(Vector2(x, floorf(row.get_center().y - s.y / 2)), s), Color(1, 1, 1, item.disabled ? 0.5f : 1.0f));
			x += s.x + gap;
		}
		float y = floorf(row.position.y + (height - font->get_height(size)) / 2) + font->get_ascent(size);
		Canvas::draw_string(font.ptr(), Vector2(x, y), item.text, size, get_theme_color(item.disabled ? "font_disabled_color"
						: item.selected ? "font_selected_color" : i == hover ? "font_hovered_color" : "font_color"));
	}
	Canvas::set_state(saved);
}

int ItemList::get_item_at_position(const Vector2 &p_position) const {
	Rect2 inner = get_theme_stylebox("panel")->get_inner_rect(Rect2(Vector2(), get_size()));
	if (!inner.has_point(p_position)) {
		return -1;
	}
	int i = (int)((p_position.y - inner.position.y + v_scroll->get_value()) / _get_row_height());
	return i < (int)items.size() ? i : -1;
}

String ItemList::get_tooltip(const Vector2 &p_position) const {
	int i = get_item_at_position(p_position);
	return i >= 0 && !items[i].tooltip.empty() ? items[i].tooltip : Control::get_tooltip(p_position);
}

void ItemList::select(int p_index, bool p_single) {
	ERR_FAIL_INDEX(p_index, (int)items.size());
	if (p_single || select_mode == SELECT_SINGLE) {
		deselect_all();
	}
	items[p_index].selected = true;
	current = p_index;
	queue_redraw();
}

void ItemList::deselect(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)items.size());
	items[p_index].selected = false;
	queue_redraw();
}

void ItemList::deselect_all() {
	for (size_t i = 0; i < items.size(); i++) {
		items[i].selected = false;
	}
	queue_redraw();
}

bool ItemList::is_selected(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, (int)items.size(), false);
	return items[p_index].selected;
}

Array ItemList::get_selected_items() const {
	Array out;
	for (size_t i = 0; i < items.size(); i++) {
		if (items[i].selected) {
			out.push_back((int)i);
		}
	}
	return out;
}

void ItemList::ensure_current_is_visible() {
	if (current >= 0) {
		float height = _get_row_height(), y = current * height;
		if (y < v_scroll->get_value()) {
			v_scroll->set_value(y);
		} else if (y + height > v_scroll->get_value() + v_scroll->get_page()) {
			v_scroll->set_value(y + height - v_scroll->get_page());
		}
	}
}

void ItemList::_click(int p_index, bool p_ctrl, bool p_shift) {
	if (select_mode == SELECT_MULTI && p_ctrl) {
		bool on = !items[p_index].selected;
		if (on) {
			select(p_index, false);
		} else {
			deselect(p_index);
			current = p_index;
		}
		emit_signal("multi_selected", p_index, on);
		return;
	}
	if (select_mode == SELECT_MULTI && p_shift && current >= 0) {
		int from = current, step = p_index < from ? -1 : 1;
		deselect_all();
		for (int i = from; i != p_index + step; i += step) {
			if (!items[i].disabled) {
				items[i].selected = true;
			}
		}
		emit_signal("multi_selected", p_index, true);
		return;
	}
	bool again = items[p_index].selected && get_selected_items().size() == 1;
	select(p_index);
	ensure_current_is_visible();
	if (select_mode == SELECT_MULTI) {
		emit_signal("multi_selected", p_index, true);
	} else if (!again) {
		emit_signal("item_selected", p_index);
	}
}

void ItemList::_notification(int p_what) {
	if (p_what == NOTIFICATION_MOUSE_EXIT) {
		hover = -1;
		queue_redraw();
	} else if (p_what == NOTIFICATION_THEME_CHANGED) {
		_update_scroll();
	}
}

void ItemList::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (button) {
		int index = button->get_button_index(), at = get_item_at_position(button->get_position());
		if (!button->is_pressed()) {
			return;
		}
		if (index >= MOUSE_BUTTON_WHEEL_UP) {
			double before = v_scroll->get_value();
			float by = _get_row_height() * 3 * button->get_factor();
			v_scroll->set_value(before + (index == MOUSE_BUTTON_WHEEL_UP ? -by : by));
			if (before != v_scroll->get_value()) {
				hover = get_item_at_position(button->get_position());
				accept_event();
			}
			return;
		}
		accept_event();
		if (at < 0) {
			emit_signal("empty_clicked", button->get_position(), index);
			return;
		}
		if (index == MOUSE_BUTTON_LEFT && !items[at].disabled) {
			if (button->is_double_click()) {
				emit_signal("item_activated", at);
			} else {
				_click(at, button->is_ctrl_pressed(), button->is_shift_pressed());
			}
		}
		emit_signal("item_clicked", at, button->get_position(), index);
		return;
	}
	if (mouse) {
		int over = get_item_at_position(mouse->get_position());
		if (over != hover) {
			hover = over;
			queue_redraw();
		}
		return;
	}
	int step = p_event->is_action_pressed("ui_down") ? 1 : p_event->is_action_pressed("ui_up") ? -1 : 0;
	if (step) {
		for (int i = current + step; i >= 0 && i < (int)items.size(); i += step) {
			if (!items[i].disabled) {
				_click(i, false, false);
				break;
			}
		}
		accept_event();
	} else if (p_event->is_action_pressed("ui_accept") && current >= 0) {
		emit_signal("item_activated", current);
		accept_event();
	}
}

void ItemList::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_item", "text", "icon"), &ItemList::add_item, Variant());
	ClassDB::bind_method(D_METHOD("remove_item", "index"), &ItemList::remove_item);
	ClassDB::bind_method(D_METHOD("clear"), &ItemList::clear);
	ClassDB::bind_method(D_METHOD("get_item_count"), &ItemList::get_item_count);
	ClassDB::bind_method(D_METHOD("select", "index", "single"), &ItemList::select, true);
	ClassDB::bind_method(D_METHOD("deselect", "index"), &ItemList::deselect);
	ClassDB::bind_method(D_METHOD("deselect_all"), &ItemList::deselect_all);
	ClassDB::bind_method(D_METHOD("is_selected", "index"), &ItemList::is_selected);
	ClassDB::bind_method(D_METHOD("get_selected_items"), &ItemList::get_selected_items);
	ClassDB::bind_method(D_METHOD("get_item_at_position", "position"), &ItemList::get_item_at_position);
	ClassDB::bind_method(D_METHOD("ensure_current_is_visible"), &ItemList::ensure_current_is_visible);
	ClassDB::bind_method(D_METHOD("_scrolled", "value"), &ItemList::_scrolled);
	BIND_ITEM(ItemList, text, get_item_text);
	BIND_ITEM(ItemList, tooltip, get_item_tooltip);
	BIND_ITEM(ItemList, icon, get_item_icon);
	BIND_ITEM(ItemList, metadata, get_item_metadata);
	BIND_ITEM(ItemList, disabled, is_item_disabled);
	UI_BIND_ENUM(ItemList, select_mode, "Single,Multi");
	ADD_SIGNAL(MethodInfo("item_selected", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("multi_selected", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::BOOL, "selected")));
	ADD_SIGNAL(MethodInfo("item_activated", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("item_clicked", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::VECTOR2, "at_position"),
			PropertyInfo(Variant::INT, "mouse_button_index")));
	ADD_SIGNAL(MethodInfo("empty_clicked", PropertyInfo(Variant::VECTOR2, "at_position"), PropertyInfo(Variant::INT, "mouse_button_index")));
}
