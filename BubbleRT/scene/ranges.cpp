#include "ranges.h"

#include "text_edit.h"

// Range

double Range::_limit(double p_value) const {
	double v = p_value;
	if (step > 0) {
		v = Math::round((v - min) / step) * step + min;
	}
	if (rounded) {
		v = Math::round(v);
	}
	if (!allow_greater && v > max - page) {
		v = max - page;
	}
	if (!allow_lesser && v < min) {
		v = min;
	}
	return v;
}

void Range::set_value_no_signal(double p_value) {
	if (Math::is_finite(p_value)) {
		value = _limit(p_value);
	}
}

void Range::set_value(double p_value) {
	double old = value;
	set_value_no_signal(p_value);
	if (value != old) {
		_value_changed();
		queue_redraw();
		emit_signal("value_changed", value);
	}
}

void Range::set_min(double p_min) {
	if (min != p_min) {
		min = p_min;
		max = fz_max(max, min);
		page = fz_clamp(page, 0.0, max - min);
		set_value(value);
		queue_redraw();
		emit_signal("changed");
	}
}

void Range::set_max(double p_max) {
	double limit = fz_max(p_max, min);
	if (max != limit) {
		max = limit;
		page = fz_clamp(page, 0.0, max - min);
		set_value(value);
		queue_redraw();
		emit_signal("changed");
	}
}

void Range::set_step(double p_step) {
	if (step != p_step) {
		step = p_step;
		set_value(value);
		emit_signal("changed");
	}
}

void Range::set_page(double p_page) {
	double limit = fz_clamp(p_page, 0.0, max - min);
	if (page != limit) {
		page = limit;
		set_value(value);
		queue_redraw();
		emit_signal("changed");
	}
}

double Range::get_as_ratio() const {
	double extent = max - page - min;
	return extent > 0 ? fz_clamp((value - min) / extent, 0.0, 1.0) : 0;
}

void Range::_bind_methods() {
	// The names Godot's properties have, set in an order that keeps the value.
#define BIND_RANGE(m_method, m_property)                                                          \
	ClassDB::bind_method(D_METHOD("set_" #m_method, #m_method), &Range::set_##m_method);          \
	ClassDB::bind_method(D_METHOD("get_" #m_method), &Range::get_##m_method);                     \
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, m_property), "set_" #m_method, "get_" #m_method)
	BIND_RANGE(min, "min_value");
	BIND_RANGE(max, "max_value");
	BIND_RANGE(step, "step");
	BIND_RANGE(page, "page");
	BIND_RANGE(value, "value");
	BIND_RANGE(as_ratio, "ratio");
#undef BIND_RANGE
	UI_BIND_BOOL(Range, rounded);
	UI_BIND_BOOL(Range, allow_greater);
	UI_BIND_BOOL(Range, allow_lesser);
	ClassDB::bind_method(D_METHOD("set_value_no_signal", "value"), &Range::set_value_no_signal);
	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::FLOAT, "value")));
	ADD_SIGNAL(MethodInfo("changed"));
}

// ScrollBar

ScrollBar::ScrollBar(bool p_vertical) :
		vertical(p_vertical), dragging(false), over_grabber(false), drag_at(0), drag_value(0) {
	set_step(0);
}

Vector2 ScrollBar::_get_minimum_size() const {
	Vector2 min = get_theme_stylebox("scroll")->get_minimum_size().max(get_theme_stylebox("grabber")->get_minimum_size());
	return vertical ? Vector2(fz_max(min.x, 8.0f), min.y + 16) : Vector2(min.x + 16, fz_max(min.y, 8.0f));
}

Rect2 ScrollBar::_get_grabber() const {
	float length = vertical ? get_size().y : get_size().x;
	double extent = get_max() - get_min();
	float grabber = extent > 0 ? fz_clamp((float)(length * get_page() / extent), fz_min(16.0f, length), length) : length;
	float at = floorf((float)((length - grabber) * get_as_ratio()));
	return vertical ? Rect2(0, at, get_size().x, floorf(grabber)) : Rect2(at, 0, floorf(grabber), get_size().y);
}

void ScrollBar::_draw() {
	get_theme_stylebox("scroll")->draw(Rect2(Vector2(), get_size()));
	get_theme_stylebox(dragging ? "grabber_pressed" : over_grabber ? "grabber_highlight" : "grabber")->draw(_get_grabber());
}

void ScrollBar::_notification(int p_what) {
	if (p_what == NOTIFICATION_MOUSE_EXIT) {
		over_grabber = false;
		queue_redraw();
	}
}

void ScrollBar::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (!mouse) {
		return;
	}
	float at = vertical ? mouse->get_position().y : mouse->get_position().x;
	Rect2 grabber = _get_grabber();
	float length = vertical ? get_size().y - grabber.size.y : get_size().x - grabber.size.x;
	if (button && button->is_pressed()) {
		if (button->get_button_index() >= MOUSE_BUTTON_WHEEL_UP) {
			double by = fz_max(get_page() / 8, get_step()) * button->get_factor();
			set_value(get_value() + (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? -by : by));
			accept_event();
		} else if (button->get_button_index() == MOUSE_BUTTON_LEFT) {
			accept_event();
			if (!grabber.has_point(mouse->get_position())) {
				// A page towards the click.
				float start = vertical ? grabber.position.y : grabber.position.x;
				set_value(get_value() + (at < start ? -get_page() : get_page()));
				return;
			}
			dragging = true;
			drag_at = at;
			drag_value = get_value();
			queue_redraw();
		}
	} else if (button && button->get_button_index() == MOUSE_BUTTON_LEFT) {
		dragging = false;
		queue_redraw();
	} else if (dragging) {
		if (length > 0) {
			set_value(drag_value + (at - drag_at) / length * (get_max() - get_page() - get_min()));
		}
	} else if (over_grabber != grabber.has_point(mouse->get_position())) {
		over_grabber = !over_grabber;
		queue_redraw();
	}
}

// Slider

Slider::Slider(bool p_vertical) :
		vertical(p_vertical), dragging(false), hovering(false), editable(true), drag_value(0) {
	set_focus_mode(FOCUS_ALL);
	set_step(1);
}

Ref<Texture2D> Slider::_get_grabber() const {
	return get_theme_icon(!editable ? "grabber_disabled" : hovering || dragging || has_focus() ? "grabber_highlight" : "grabber");
}

Vector2 Slider::_get_minimum_size() const {
	Vector2 track = get_theme_stylebox("slider")->get_minimum_size();
	Vector2 grabber = get_theme_icon("grabber")->get_size();
	return vertical ? Vector2(fz_max(track.x, grabber.x), grabber.y + 16) : Vector2(grabber.x + 16, fz_max(track.y, grabber.y));
}

void Slider::_draw() {
	Ref<StyleBox> track = get_theme_stylebox("slider");
	Ref<StyleBox> area = get_theme_stylebox(hovering ? "grabber_area_highlight" : "grabber_area");
	Ref<Texture2D> grabber = _get_grabber();
	Vector2 size = get_size(), g = grabber->get_size();
	float ratio = (float)get_as_ratio();
	if (vertical) {
		float width = fz_max(track->get_minimum_size().x, 6.0f), x = floorf((size.x - width) / 2);
		float at = floorf((1 - ratio) * (size.y - g.y));
		track->draw(Rect2(x, 0, width, size.y));
		area->draw(Rect2(x, at + floorf(g.y / 2), width, size.y - at - floorf(g.y / 2)));
		grabber->draw(Rect2(Vector2(floorf((size.x - g.x) / 2), at), g));
	} else {
		float height = fz_max(track->get_minimum_size().y, 6.0f), y = floorf((size.y - height) / 2);
		float at = floorf(ratio * (size.x - g.x));
		track->draw(Rect2(0, y, size.x, height));
		area->draw(Rect2(0, y, at + floorf(g.x / 2), height));
		grabber->draw(Rect2(Vector2(at, floorf((size.y - g.y) / 2)), g));
	}
}

void Slider::_drag_to(const Vector2 &p_position) {
	Vector2 g = _get_grabber()->get_size();
	float length = vertical ? get_size().y - g.y : get_size().x - g.x;
	if (length > 0) {
		float at = vertical ? length - (p_position.y - g.y / 2) : p_position.x - g.x / 2;
		set_as_ratio(fz_clamp(at / length, 0.0f, 1.0f));
	}
}

void Slider::_notification(int p_what) {
	if (p_what == NOTIFICATION_MOUSE_ENTER || p_what == NOTIFICATION_MOUSE_EXIT) {
		hovering = p_what == NOTIFICATION_MOUSE_ENTER;
		queue_redraw();
	}
}

void Slider::_gui_input(const Ref<InputEvent> &p_event) {
	if (!editable) {
		return;
	}
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	double by = fz_max(get_step(), (get_max() - get_min()) / 100);
	if (button) {
		int index = button->get_button_index();
		if (index == MOUSE_BUTTON_LEFT) {
			accept_event();
			if (button->is_pressed()) {
				dragging = true;
				drag_value = get_value();
				emit_signal("drag_started");
				_drag_to(button->get_position());
			} else if (dragging) {
				dragging = false;
				emit_signal("drag_ended", drag_value != get_value());
			}
			queue_redraw();
		} else if (index >= MOUSE_BUTTON_WHEEL_UP && has_focus()) {
			set_value(get_value() + (index == MOUSE_BUTTON_WHEEL_UP ? by : -by));
			accept_event();
		}
		return;
	}
	if (mouse) {
		if (dragging) {
			_drag_to(mouse->get_position());
			accept_event();
		}
		return;
	}
	int turn = p_event->is_action_pressed(vertical ? "ui_up" : "ui_right") ? 1
			: p_event->is_action_pressed(vertical ? "ui_down" : "ui_left") ? -1 : 0;
	if (turn) {
		set_value(get_value() + by * turn);
	} else if (p_event->is_action_pressed("ui_home")) {
		set_value(get_min());
	} else if (p_event->is_action_pressed("ui_end")) {
		set_value(get_max());
	} else {
		return;
	}
	accept_event();
}

void Slider::_bind_methods() {
	UI_BIND_BOOL(Slider, editable);
	ADD_SIGNAL(MethodInfo("drag_started"));
	ADD_SIGNAL(MethodInfo("drag_ended", PropertyInfo(Variant::BOOL, "value_changed")));
}

// ProgressBar

Vector2 ProgressBar::_get_minimum_size() const {
	Vector2 min = get_theme_stylebox("background")->get_minimum_size().max(get_theme_stylebox("fill")->get_minimum_size());
	if (show_percentage) {
		min.y = fz_max(min.y, get_theme_stylebox("background")->get_minimum_size().y + get_theme_font()->get_height(get_theme_font_size()));
	}
	return min.max(Vector2(1, 1));
}

void ProgressBar::_draw() {
	Vector2 size = get_size();
	get_theme_stylebox("background")->draw(Rect2(Vector2(), size));
	Ref<StyleBox> fill = get_theme_stylebox("fill");
	float min = fill->get_minimum_size().x, width = Math::round((float)get_as_ratio() * (size.x - min));
	if (get_as_ratio() > 0) {
		fill->draw(Rect2(0, 0, width + min, size.y));
	}
	if (show_percentage) {
		String text = itos((int64_t)floor(get_as_ratio() * 100 + 0.0001)) + "%";
		Ref<Font> font = get_theme_font();
		int font_size = get_theme_font_size();
		Vector2 at((size.x - font->get_string_width(text, font_size)) / 2, (size.y - font->get_height(font_size)) / 2);
		Canvas::draw_string(font.ptr(), at.floor() + Vector2(0, (float)font->get_ascent(font_size)), text, font_size,
				get_theme_color("font_color"));
	}
}

void ProgressBar::_bind_methods() {
	UI_BIND_BOOL(ProgressBar, show_percentage);
}

// SpinBox

static const float SPIN_WIDTH = 20;

SpinBox::SpinBox() :
		dragging(false), drag_y(0), drag_value(0) {
	edit = memnew(LineEdit);
	edit->set_name("_edit");
	edit->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	edit->set_offset(SIDE_RIGHT, -SPIN_WIDTH);
	edit->set_mouse_filter(MOUSE_FILTER_PASS);
	add_child(edit, false, INTERNAL_MODE_FRONT);
	edit->connect("text_submitted", Callable(this, "_text_submitted"));
	edit->connect("focus_exited", Callable(this, "_focus_exited"));
	edit->connect("focus_entered", Callable(this, "_focus_entered"));
	set_step(1);
	_update_text();
}

void SpinBox::_update_text() {
	double v = get_value();
	String text = v == floor(v) && fabs(v) < 1e15 ? itos((int64_t)v) : rtos(v);
	bool editing = edit->has_focus();
	edit->set_text(editing ? text : (prefix.empty() ? "" : prefix + " ") + text + (suffix.empty() ? "" : " " + suffix));
}

void SpinBox::_text_submitted(const String &p_text) {
	String text = str_strip_edges(p_text);
	bool number = !text.empty() && text.find_first_not_of("0123456789.-+eE") == String::npos;
	if (number) {
		set_value(str_to_float(text));
	}
	_update_text();
}

void SpinBox::_focus_entered() {
	_update_text();
	edit->select_all_on_enter();
}

void SpinBox::_focus_exited() {
	_text_submitted(edit->get_text());
}

void SpinBox::set_editable(bool p_editable) {
	edit->set_editable(p_editable);
	queue_redraw();
}

bool SpinBox::is_editable() const {
	return edit->is_editable();
}

Vector2 SpinBox::_get_minimum_size() const {
	return edit->get_combined_minimum_size() + Vector2(SPIN_WIDTH, 0);
}

void SpinBox::_resized() {}

void SpinBox::_notification(int p_what) {
	if (p_what == NOTIFICATION_EXIT_TREE) {
		dragging = false;
	}
}

void SpinBox::_draw() {
	Ref<Texture2D> icon = get_theme_icon("updown");
	Vector2 s = icon->get_size();
	icon->draw(Rect2(Vector2(get_size().x - SPIN_WIDTH + (SPIN_WIDTH - s.x) / 2, (get_size().y - s.y) / 2).floor(), s),
			Color(1, 1, 1, is_editable() ? 1.0f : 0.5f));
}

void SpinBox::_gui_input(const Ref<InputEvent> &p_event) {
	if (!is_editable()) {
		return;
	}
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	double by = get_step() > 0 ? get_step() : 1;
	if (button && button->is_pressed() && button->get_button_index() >= MOUSE_BUTTON_WHEEL_UP) {
		if (edit->has_focus()) {
			set_value(get_value() + (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? by : -by));
			accept_event();
		}
	} else if (button && button->get_button_index() == MOUSE_BUTTON_LEFT) {
		if (button->is_pressed() && button->get_position().x >= get_size().x - SPIN_WIDTH) {
			_text_submitted(edit->get_text());
			set_value(get_value() + (button->get_position().y < get_size().y / 2 ? by : -by));
			dragging = true;
			drag_y = button->get_position().y;
			drag_value = get_value();
			accept_event();
		} else if (!button->is_pressed()) {
			dragging = false;
		}
	} else if (mouse && dragging) {
		// Dragging up and down turns the value, after a few pixels.
		float d = drag_y - mouse->get_position().y;
		if (fabsf(d) > 4) {
			set_value(drag_value + (int)(d / 4) * by);
		}
		accept_event();
	} else if (!mouse) {
		int turn = p_event->is_action_pressed("ui_up") ? 1 : p_event->is_action_pressed("ui_down") ? -1 : 0;
		if (turn) {
			_text_submitted(edit->get_text());
			set_value(get_value() + by * turn);
			accept_event();
		}
	}
}

void SpinBox::_bind_methods() {
	UI_BIND(SpinBox, Variant::STRING, prefix);
	UI_BIND(SpinBox, Variant::STRING, suffix);
	UI_BIND_BOOL(SpinBox, editable);
	ClassDB::bind_method(D_METHOD("get_line_edit"), &SpinBox::get_line_edit);
	ClassDB::bind_method(D_METHOD("_text_submitted", "text"), &SpinBox::_text_submitted);
	ClassDB::bind_method(D_METHOD("_focus_entered"), &SpinBox::_focus_entered);
	ClassDB::bind_method(D_METHOD("_focus_exited"), &SpinBox::_focus_exited);
}
