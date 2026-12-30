#include "dock.h"

#include "widgets.h"
#include "window.h"

#include <algorithm>
#include <math.h>

static const float DRAG_DISTANCE = 6; // How far the mouse moves before a press is a drag.
static const float FLOAT_DISTANCE = 24; // How far outside a dropped tool window floats.
static const int SMALLEST_SIDE = 40;

enum MenuCommand {
	MENU_VIEW_MODE = 0, // And the four after it.
	MENU_SPLIT = 5,
	MENU_SIDE = 10, // And the three after it.
	MENU_HIDE = 20
};

static bool is_sideways(int p_side) {
	return p_side == SIDE_LEFT || p_side == SIDE_RIGHT;
}

// Along a side: down the left and right ones, and across the others.
static float along(const Vector2 &p_v, int p_side) {
	return is_sideways(p_side) ? p_v.y : p_v.x;
}

static float inward(const Vector2 &p_v, int p_side) {
	return is_sideways(p_side) ? p_v.x : p_v.y;
}

// The part of a rectangle at one of its sides.
static Rect2 cut(const Rect2 &p_rect, int p_side, float p_size) {
	Rect2 r = p_rect;
	if (is_sideways(p_side)) {
		r.size.x = p_size;
		r.position.x += p_side == SIDE_RIGHT ? p_rect.size.x - p_size : 0;
	} else {
		r.size.y = p_size;
		r.position.y += p_side == SIDE_BOTTOM ? p_rect.size.y - p_size : 0;
	}
	return r;
}

static Rect2 shrink(const Rect2 &p_rect, int p_side, float p_size) {
	return p_rect.grow_individual(p_side == SIDE_LEFT ? -p_size : 0, p_side == SIDE_TOP ? -p_size : 0,
			p_side == SIDE_RIGHT ? -p_size : 0, p_side == SIDE_BOTTOM ? -p_size : 0);
}

// From p_from to p_to along a side.
static Rect2 slice(const Rect2 &p_rect, int p_side, float p_from, float p_to) {
	Rect2 r = p_rect;
	if (is_sideways(p_side)) {
		r.position.y += p_from;
		r.size.y = p_to - p_from;
	} else {
		r.position.x += p_from;
		r.size.x = p_to - p_from;
	}
	return r;
}

// A web page and a browser plugin have one window.
static bool can_float() {
	return !Render::is_available() || !Render::call("is_embedded").as_bool();
}

static Control *find_focusable(Control *p_control) {
	if (!p_control->is_visible() || p_control->is_top_level()) {
		return NULL;
	}
	if (p_control->get_focus_mode() == Control::FOCUS_ALL && p_control->can_focus()) {
		return p_control;
	}
	for (int i = 0; i < p_control->get_child_count(true); i++) {
		Control *child = Object::cast_to<Control>(p_control->get_child(i, true));
		Control *found = child ? find_focusable(child) : NULL;
		if (found) {
			return found;
		}
	}
	return NULL;
}

// Large icons are drawn as high as the text.
static Vector2 get_icon_size(const Ref<Texture2D> &p_icon, float p_limit) {
	Vector2 size = p_icon.is_valid() ? p_icon->get_size() : Vector2();
	float largest = fz_max(size.x, size.y);
	p_limit = fz_max(p_limit, 16.0f);
	return largest > p_limit ? (size * (p_limit / largest)).round() : size;
}

static void draw_icon(const Ref<Texture2D> &p_icon, const Vector2 &p_center, float p_limit = 16) {
	if (p_icon.is_valid()) {
		Vector2 size = get_icon_size(p_icon, p_limit);
		p_icon->draw(Rect2((p_center - size / 2).floor(), size));
	}
}

// ToolWindow

ToolWindow::ToolWindow() :
		dock_side(SIDE_LEFT), view_mode(VIEW_DOCK_PINNED), shortcut(-1), split(false), available(true), float_size(320, 260),
		float_placed(false), grip(-1), header_hover(HEADER_NONE), header_pressed(HEADER_NONE) {
	set_mouse_filter(MOUSE_FILTER_STOP);
	set_focus_mode(FOCUS_CLICK);
	set_clip_contents(true);
	menu = memnew(PopupMenu);
	menu->set_name("_menu");
	add_child(menu, false, INTERNAL_MODE_BACK);
	menu->connect("id_pressed", Callable(this, "_menu_pressed"));
}

DockContainer *ToolWindow::get_dock() const {
	return ObjectDB::get_instance<DockContainer>(dock);
}

void ToolWindow::_changed() {
	update_minimum_size();
	if (get_dock()) {
		get_dock()->_tool_changed(this);
	}
}

void ToolWindow::set_title(const String &p_title) {
	if (title != p_title) {
		title = p_title;
		_changed();
	}
}

void ToolWindow::set_icon(const Ref<Texture2D> &p_icon) {
	icon = p_icon;
	_changed();
}

void ToolWindow::set_dock_side(int p_side) {
	ERR_FAIL_INDEX(p_side, 4);
	if (dock_side != p_side) {
		dock_side = p_side;
		_changed();
	}
}

void ToolWindow::set_split(bool p_split) {
	if (split != p_split) {
		split = p_split;
		_changed();
	}
}

void ToolWindow::set_view_mode(int p_mode) {
	ERR_FAIL_INDEX(p_mode, 5);
	if (view_mode != p_mode) {
		view_mode = p_mode;
		_changed();
	}
}

void ToolWindow::set_shortcut(int p_digit) {
	ERR_FAIL_COND_MSG(p_digit < -1 || p_digit > 9, "The shortcut must be a digit, or -1 for none.");
	if (shortcut != p_digit) {
		shortcut = p_digit;
		_changed();
	}
}

void ToolWindow::set_available(bool p_available) {
	if (available != p_available) {
		available = p_available;
		if (!available) {
			hide();
		}
		_changed();
	}
}

void ToolWindow::set_float_size(const Vector2i &p_size) {
	ERR_FAIL_COND_MSG(p_size.x <= 0 || p_size.y <= 0, "The size must be positive.");
	float_size = p_size;
	if (Window *window = ObjectDB::get_instance<Window>(frame)) {
		window->set_size(p_size);
	}
}

Vector2i ToolWindow::get_float_size() const {
	Window *window = ObjectDB::get_instance<Window>(frame);
	return window ? window->get_size() : float_size;
}

void ToolWindow::set_float_position(const Vector2i &p_position) {
	float_position = p_position;
	float_placed = true;
	if (Window *window = ObjectDB::get_instance<Window>(frame)) {
		window->set_position(p_position);
	}
}

Vector2i ToolWindow::get_float_position() const {
	Window *window = ObjectDB::get_instance<Window>(frame);
	return window && window->is_open() ? window->get_position() : float_position;
}

bool ToolWindow::is_active() const {
	Control *focus = get_window() ? get_window()->gui_get_focus_owner() : NULL;
	return focus && (focus == this || is_ancestor_of(focus));
}

void ToolWindow::activate() {
	set_available(true);
	show();
	Window *window = get_window();
	if (!window || !is_visible_in_tree()) {
		return;
	}
	if (is_floating()) {
		window->grab_focus();
	} else if (get_dock() && get_dock()->_get_mode(this) == VIEW_UNDOCK && get_parent() == get_dock()) {
		get_dock()->move_child(this, -1); // Over the others.
	}
	if (is_active()) {
		return;
	}
	Control *control = ObjectDB::get_instance<Control>(last_focus);
	if (!control || !is_ancestor_of(control) || !control->is_visible_in_tree() || !control->can_focus()) {
		control = NULL;
		for (int i = 0; i < get_child_count() && !control; i++) {
			Control *child = Object::cast_to<Control>(get_child(i));
			control = child ? find_focusable(child) : NULL;
		}
	}
	(control ? control : this)->grab_focus();
}

void ToolWindow::_visibility_changed() {
	bool had_focus = !is_visible() && is_active();
	Container::_visibility_changed();
	if (get_dock()) {
		get_dock()->_tool_changed(this);
	}
	if (had_focus && get_dock()) {
		get_dock()->_focus_center();
	}
}

void ToolWindow::_notification(int p_what) {
	if (p_what == NOTIFICATION_MOUSE_EXIT) {
		header_hover = HEADER_NONE;
		queue_redraw();
	}
}

// Its own look

float ToolWindow::_get_header_height() const {
	float text = (float)get_theme_font()->get_height(get_theme_font_size());
	return fz_max(text, get_icon_size(icon, text).y) + get_theme_stylebox("title")->get_minimum_size().y;
}

Rect2 ToolWindow::_get_panel_rect() const {
	Rect2 r(Vector2(), get_size());
	DockContainer *d = get_dock();
	return grip < 0 || !d ? r : shrink(r, grip, d->_get_gap());
}

Rect2 ToolWindow::_get_button_rect(int p_part) const {
	Rect2 panel = _get_panel_rect();
	float height = _get_header_height(), size = fz_max(height - 4, 1.0f);
	return Rect2(panel.get_end().x - (size + 2) * (p_part == HEADER_OPTIONS ? 2 : 1), panel.position.y + 2, size, size);
}

int ToolWindow::_get_header_part(const Vector2 &p_point) const {
	Rect2 header = _get_panel_rect();
	header.size.y = _get_header_height();
	if (!header.has_point(p_point)) {
		return HEADER_NONE;
	}
	return _get_button_rect(HEADER_OPTIONS).has_point(p_point) ? HEADER_OPTIONS
			: _get_button_rect(HEADER_HIDE).has_point(p_point) ? HEADER_HIDE : HEADER_TITLE;
}

bool ToolWindow::_on_grip(const Vector2 &p_point) const {
	return grip >= 0 && Rect2(Vector2(), get_size()).has_point(p_point) && !_get_panel_rect().has_point(p_point);
}

Vector2 ToolWindow::_get_minimum_size() const {
	std::vector<Control *> children;
	_get_sortable(children);
	float header = _get_header_height();
	Vector2 min(header * 3, 0);
	for (size_t i = 0; i < children.size(); i++) {
		min = min.max(children[i]->get_combined_minimum_size());
	}
	min.y += header;
	if (grip >= 0 && get_dock()) {
		(is_sideways(grip) ? min.x : min.y) += get_dock()->_get_gap();
	}
	return min + get_theme_stylebox("panel")->get_minimum_size();
}

void ToolWindow::_sort_children() {
	std::vector<Control *> children;
	_get_sortable(children);
	Rect2 r = get_theme_stylebox("panel")->get_inner_rect(shrink(_get_panel_rect(), SIDE_TOP, _get_header_height()));
	for (size_t i = 0; i < children.size(); i++) {
		fit_child_in_rect(children[i], r);
	}
}

void ToolWindow::_draw() {
	Rect2 panel = _get_panel_rect(), header = panel;
	header.size.y = _get_header_height();
	// Opaque, as it may lie over the center.
	Canvas::fill_rect(Rect2(Vector2(), get_size()), get_theme_color("background_color", "Window"));
	get_theme_stylebox("panel")->draw(shrink(panel, SIDE_TOP, header.size.y));
	Ref<StyleBox> style = get_theme_stylebox("title");
	style->draw(header);
	if (is_active()) {
		Color accent = get_theme_accent();
		accent.a = 0.35f;
		Canvas::fill_rect(header, accent);
	}
	Rect2 room = style->get_inner_rect(header);
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	if (icon.is_valid()) {
		float limit = (float)font->get_height(size), width = get_icon_size(icon, limit).x;
		draw_icon(icon, Vector2(room.position.x + width / 2, room.get_center().y), limit);
		room.position.x += width + 4;
	}
	CanvasState saved = Canvas::get_state();
	Rect2 clip(Vector2(), Vector2(_get_button_rect(HEADER_OPTIONS).position.x - 2, header.get_end().y));
	Canvas::get_state().clip = saved.clip.intersection(Rect2(saved.origin + clip.position, clip.size));
	float baseline = floorf(header.get_center().y - font->get_height(size) / 2.0f) + font->get_ascent(size);
	Canvas::draw_string(font.ptr(), Vector2(room.position.x, baseline), get_title(), size, get_theme_color("font_color"));
	Canvas::set_state(saved);
	for (int part = HEADER_OPTIONS; part <= HEADER_HIDE; part++) {
		Rect2 r = _get_button_rect(part);
		if (header_hover == part) {
			get_theme_stylebox(header_pressed == part ? "button_pressed" : "button_hover")->draw(r);
		}
		draw_icon(get_theme_icon(part == HEADER_OPTIONS ? "tool_options" : "tool_hide"), r.get_center());
	}
	if (grip >= 0) {
		draw_rect(Rect2(Vector2(), get_size()), get_theme_color("line_color"), false, 1);
	}
}

int ToolWindow::get_cursor_shape(const Vector2 &p_position) const {
	DockContainer *d = get_dock();
	if (d && d->drag == DockContainer::DRAG_TOOL) {
		return CURSOR_DRAG;
	}
	if (_on_grip(p_position) || (d && d->drag == DockContainer::DRAG_SIZE)) {
		return grip >= 0 && is_sideways(grip) ? CURSOR_HSPLIT : CURSOR_VSPLIT;
	}
	return Container::get_cursor_shape(p_position);
}

String ToolWindow::get_tooltip(const Vector2 &p_position) const {
	int part = _get_header_part(p_position);
	return part == HEADER_OPTIONS ? "Options" : part == HEADER_HIDE ? "Hide" : part ? String() : Container::get_tooltip(p_position);
}

void ToolWindow::_gui_input(const Ref<InputEvent> &p_event) {
	DockContainer *d = get_dock();
	if (!d) {
		return;
	}
	Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null()) {
		// Keys that what has the focus in it did not take.
		if (p_event->is_action_pressed("ui_cancel")) {
			accept_event();
			if (d->drag != DockContainer::DRAG_NONE) {
				d->_end_drag(false);
			} else if (p_event->is_shift_pressed()) {
				hide();
			} else {
				if (is_floating() && d->get_window()) {
					d->get_window()->grab_focus();
				}
				d->_focus_center();
			}
		}
		return;
	}
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	Vector2 at = mouse->get_position();
	// In the DockContainer, which may be in another window.
	Vector2 dock_at = mouse->get_global_position() - d->get_global_position();
	if (is_floating() && get_window() && d->get_window()) {
		dock_at += Vector2(get_window()->get_position()) - Vector2(d->get_window()->get_position());
	}
	int part = _get_header_part(at);
	if (part != header_hover) {
		header_hover = part;
		queue_redraw();
	}
	if (button && button->is_pressed()) {
		if (button->get_button_index() == MOUSE_BUTTON_LEFT) {
			header_pressed = part;
			if (_on_grip(at)) {
				d->_start_resize(dock_side, false, dock_at);
			} else if (part == HEADER_TITLE) {
				d->_start_press(this, dock_at, false);
			}
			queue_redraw();
		} else if (button->get_button_index() == MOUSE_BUTTON_RIGHT && part != HEADER_NONE) {
			DockContainer::_fill_menu(menu, this);
			menu->popup(Rect2(mouse->get_global_position(), Vector2()));
		} else {
			return;
		}
		accept_event();
		return;
	}
	if (d->_drag_event(mouse, dock_at)) {
		header_pressed = button ? (int)HEADER_NONE : header_pressed;
		accept_event();
		return;
	}
	if (button && button->get_button_index() == MOUSE_BUTTON_LEFT) {
		bool clicked = part == header_pressed;
		header_pressed = HEADER_NONE;
		queue_redraw();
		if (clicked && part == HEADER_OPTIONS) {
			accept_event();
			DockContainer::_fill_menu(menu, this);
			Rect2 r = _get_button_rect(part);
			menu->popup(Rect2(get_global_position() + Vector2(r.position.x, r.get_end().y), Vector2()));
		} else if (clicked && part == HEADER_HIDE) {
			accept_event();
			hide();
		}
	}
}

void ToolWindow::_menu_pressed(int p_id) {
	menu->hide();
	if (get_dock()) {
		get_dock()->_menu_command(this, p_id);
	}
}

void ToolWindow::_close_requested() {
	hide();
}

void ToolWindow::_bind_methods() {
	UI_BIND(ToolWindow, Variant::STRING, title);
	UI_BIND_RES(ToolWindow, icon, "Texture2D");
	UI_BIND_ENUM(ToolWindow, dock_side, "Left,Top,Right,Bottom");
	UI_BIND_BOOL(ToolWindow, split);
	UI_BIND_ENUM(ToolWindow, view_mode, "DockPinned,DockUnpinned,Undock,Float,Window");
	UI_BIND(ToolWindow, Variant::INT, shortcut);
	UI_BIND_BOOL(ToolWindow, available);
	UI_BIND(ToolWindow, Variant::VECTOR2I, float_size);
	UI_BIND(ToolWindow, Variant::VECTOR2I, float_position);
	ClassDB::bind_method(D_METHOD("is_floating"), &ToolWindow::is_floating);
	ClassDB::bind_method(D_METHOD("is_active"), &ToolWindow::is_active);
	ClassDB::bind_method(D_METHOD("activate"), &ToolWindow::activate);
	ClassDB::bind_method(D_METHOD("_menu_pressed", "id"), &ToolWindow::_menu_pressed);
	ClassDB::bind_method(D_METHOD("_close_requested"), &ToolWindow::_close_requested);

	BIND_ENUM_CONSTANT(ViewMode, VIEW_DOCK_PINNED);
	BIND_ENUM_CONSTANT(ViewMode, VIEW_DOCK_UNPINNED);
	BIND_ENUM_CONSTANT(ViewMode, VIEW_UNDOCK);
	BIND_ENUM_CONSTANT(ViewMode, VIEW_FLOAT);
	BIND_ENUM_CONSTANT(ViewMode, VIEW_WINDOW);
}

// DockContainer

DockContainer::DockContainer() :
		stripes_visible(true), busy(false), drag(DRAG_NONE), drag_side(0), drag_button(false), drag_size(0) {
	for (int i = 0; i < 4; i++) {
		side_size[i] = is_sideways(i) ? 240 : 180;
		side_split[i] = 0.5f;
	}
	overlay = memnew(Control); // What is drawn over everything while dragging.
	overlay->set_name("_overlay");
	overlay->set_mouse_filter(MOUSE_FILTER_IGNORE);
	overlay->set_anchors_preset(PRESET_FULL_RECT);
	add_child(overlay, false, INTERNAL_MODE_BACK);
	overlay->connect("draw", Callable(this, "_draw_overlay"));
	menu = memnew(PopupMenu);
	menu->set_name("_menu");
	add_child(menu, false, INTERNAL_MODE_BACK);
	menu->connect("id_pressed", Callable(this, "_menu_pressed"));
}

// The tool windows

bool DockContainer::_has(const ToolWindow *p_tool) const {
	return std::find(tools.begin(), tools.end(), p_tool->get_instance_id()) != tools.end();
}

std::vector<ToolWindow *> DockContainer::_get_tools() const {
	std::vector<ToolWindow *> out;
	for (size_t i = 0; i < tools.size(); i++) {
		ToolWindow *t = ObjectDB::get_instance<ToolWindow>(tools[i]);
		if (t && t->get_dock() == this && !t->is_queued_for_deletion() &&
				(t->get_parent() == this || (t->get_parent() && t->get_parent()->get_parent() == this))) {
			out.push_back(t);
		}
	}
	return out;
}

// Its view mode, or the nearest one there is here.
int DockContainer::_get_mode(const ToolWindow *p_tool) const {
	return p_tool->view_mode >= ToolWindow::VIEW_FLOAT && !can_float() ? (int)ToolWindow::VIEW_UNDOCK : p_tool->view_mode;
}

ToolWindow *DockContainer::_get_open(int p_side, bool p_split) const {
	std::vector<ToolWindow *> all = _get_tools();
	for (size_t i = 0; i < all.size(); i++) {
		ToolWindow *t = all[i];
		if (t->is_visible() && t->dock_side == p_side && t->split == p_split && _get_mode(t) < ToolWindow::VIEW_FLOAT) {
			return t;
		}
	}
	return NULL;
}

ToolWindow *DockContainer::get_open_tool_window(int p_side, bool p_split) const {
	ERR_FAIL_INDEX_V(p_side, 4, NULL);
	return _get_open(p_side, p_split);
}

Array DockContainer::get_tool_windows() const {
	Array out;
	std::vector<ToolWindow *> all = _get_tools();
	for (size_t i = 0; i < all.size(); i++) {
		out.push_back(Variant(all[i]));
	}
	return out;
}

void DockContainer::_add_tool(ToolWindow *p_tool) {
	p_tool->dock = get_instance_id();
	tools.push_back(p_tool->get_instance_id());
	// It does not push away what is open.
	bool floating = _get_mode(p_tool) >= ToolWindow::VIEW_FLOAT;
	std::vector<ToolWindow *> all = _get_tools();
	for (size_t i = 0; i < all.size(); i++) {
		ToolWindow *t = all[i];
		if (!floating && t != p_tool && t->is_visible() && t->dock_side == p_tool->dock_side && t->split == p_tool->split &&
				_get_mode(t) < ToolWindow::VIEW_FLOAT) {
			p_tool->hide();
		}
	}
	if (!p_tool->available) {
		p_tool->hide();
	}
	if (floating) {
		call_deferredv("_sync_frames", Array()); // It is still being added here.
	}
}

void DockContainer::add_child_notify(Node *p_child) {
	ToolWindow *tool = Object::cast_to<ToolWindow>(p_child);
	if (tool && !_has(tool)) {
		_add_tool(tool);
	}
	Container::add_child_notify(p_child);
}

void DockContainer::remove_child_notify(Node *p_child) {
	ToolWindow *tool = Object::cast_to<ToolWindow>(p_child);
	if (tool && !busy) {
		tools.erase(std::remove(tools.begin(), tools.end(), tool->get_instance_id()), tools.end());
		tool->dock = ObjectID();
		tool->grip = -1;
	}
	Container::remove_child_notify(p_child);
}

// Something about it changed: whether it is open, its place, its mode or its look.
void DockContainer::_tool_changed(ToolWindow *p_tool) {
	if (!_has(p_tool)) {
		return;
	}
	bool was_busy = busy;
	busy = true;
	if (p_tool->is_visible() && !p_tool->available) {
		p_tool->hide();
	}
	if (p_tool->is_visible() && _get_mode(p_tool) < ToolWindow::VIEW_FLOAT) {
		std::vector<ToolWindow *> all = _get_tools();
		for (size_t i = 0; i < all.size(); i++) {
			ToolWindow *t = all[i];
			if (t != p_tool && t->is_visible() && t->dock_side == p_tool->dock_side && t->split == p_tool->split &&
					_get_mode(t) < ToolWindow::VIEW_FLOAT) {
				t->hide();
			}
		}
	}
	_sync_frame(p_tool);
	busy = was_busy;
	_child_layout_changed();
	_layout_edited();
}

void DockContainer::_layout_edited() {
	if (!busy && is_inside_tree()) {
		emit_signal("layout_changed");
	}
}

// Puts a tool window in a window of its own, or back, as its mode asks.
void DockContainer::_sync_frame(ToolWindow *p_tool) {
	bool floating = _get_mode(p_tool) >= ToolWindow::VIEW_FLOAT;
	Window *window = ObjectDB::get_instance<Window>(p_tool->frame);
	bool was_busy = busy;
	busy = true;
	if (floating && !window) {
		window = memnew(Window);
		window->set_name(p_tool->get_name() + "Window");
		window->set_auto_accept_quit(false);
		window->set_visible(false);
		window->set_size(p_tool->float_size);
		if (p_tool->float_placed) {
			window->set_position(p_tool->float_position);
		}
		window->connect("close_requested", Callable(p_tool, "_close_requested"));
		window->connect("window_input", Callable(this, "_window_input"));
		window->connect("child_order_changed", Callable(this, "_frames_changed"));
		p_tool->grip = -1;
		p_tool->frame = window->get_instance_id();
		remove_child(p_tool);
		window->add_child(p_tool);
		p_tool->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
		add_child(window);
	} else if (!floating && window) {
		p_tool->float_size = window->get_size();
		if (window->is_open()) {
			p_tool->float_position = window->get_position();
			p_tool->float_placed = true;
		}
		window->hide();
		p_tool->frame = ObjectID();
		window->remove_child(p_tool);
		add_child(p_tool);
		window->queue_free(); // It may be handling an event.
		window = NULL;
	}
	if (window) {
		bool above = p_tool->view_mode == ToolWindow::VIEW_FLOAT;
		window->set_title(p_tool->get_title());
		if (window->is_transient() != above) {
			// That counts when it opens.
			if (window->is_open()) {
				p_tool->set_float_position(window->get_position());
			}
			window->hide();
			window->set_transient(above);
		}
		window->set_visible(p_tool->is_visible());
	}
	busy = was_busy;
}

void DockContainer::_sync_frames() {
	std::vector<ToolWindow *> all = _get_tools();
	for (size_t i = 0; i < all.size(); i++) {
		_sync_frame(all[i]);
	}
}

void DockContainer::_frames_changed() {
	if (!busy) {
		call_deferredv("_clean_frames", Array()); // Its tool window may be going away right now.
	}
}

// Removes the windows whose tool windows were freed or taken out.
void DockContainer::_clean_frames() {
	std::vector<ObjectID> kept;
	for (size_t i = 0; i < tools.size(); i++) {
		ToolWindow *t = ObjectDB::get_instance<ToolWindow>(tools[i]);
		Node *parent = t ? t->get_parent() : NULL;
		if (parent && (parent == this || parent->get_parent() == this)) {
			kept.push_back(tools[i]);
		} else if (t && t->get_dock() == this) {
			t->dock = t->frame = ObjectID();
		}
	}
	tools = kept;
	for (int i = get_child_count() - 1; i >= 0; i--) {
		Window *window = Object::cast_to<Window>(get_child(i));
		if (window && window->get_child_count() == 0 && window->is_connected("child_order_changed", Callable(this, "_frames_changed"))) {
			window->hide();
			window->queue_free();
		}
	}
	_child_layout_changed();
}

void DockContainer::_move(ToolWindow *p_tool, int p_side, bool p_split, int p_index) {
	ObjectID id = p_tool->get_instance_id();
	tools.erase(std::remove(tools.begin(), tools.end(), id), tools.end());
	size_t at = tools.size();
	for (size_t i = 0; i < tools.size() && p_index >= 0; i++) {
		ToolWindow *t = ObjectDB::get_instance<ToolWindow>(tools[i]);
		if (t && t->dock_side == p_side && t->split == p_split && t->available && p_index-- == 0) {
			at = i;
		}
	}
	tools.insert(tools.begin() + at, id);
	p_tool->dock_side = p_side;
	p_tool->split = p_split;
	_tool_changed(p_tool);
}

void DockContainer::move_tool_window(ToolWindow *p_tool, int p_side, bool p_split, int p_index) {
	ERR_FAIL_COND_MSG(!p_tool || !_has(p_tool), "The ToolWindow must be in this DockContainer.");
	ERR_FAIL_INDEX(p_side, 4);
	_move(p_tool, p_side, p_split, p_index);
}

void DockContainer::toggle_tool_windows() {
	std::vector<ToolWindow *> all = _get_tools();
	std::vector<ObjectID> open;
	for (size_t i = 0; i < all.size(); i++) {
		if (all[i]->is_visible() && _get_mode(all[i]) < ToolWindow::VIEW_FLOAT) {
			open.push_back(all[i]->get_instance_id());
		}
	}
	bool show = open.empty();
	if (show) {
		open.swap(hidden_tools);
	} else {
		hidden_tools = open;
	}
	for (size_t i = 0; i < open.size(); i++) {
		ToolWindow *t = ObjectDB::get_instance<ToolWindow>(open[i]);
		if (t && t->get_dock() == this && t->available) {
			t->set_visible(show);
		}
	}
}

void DockContainer::set_side_size(int p_side, int p_size) {
	ERR_FAIL_INDEX(p_side, 4);
	side_size[p_side] = fz_max(p_size, 0);
	queue_sort();
}

void DockContainer::set_side_split(int p_side, float p_ratio) {
	ERR_FAIL_INDEX(p_side, 4);
	side_split[p_side] = fz_clamp(p_ratio, 0.0f, 1.0f);
	queue_sort();
}

// Saving

static const char *const SIDES[4] = { "left", "top", "right", "bottom" };

Dictionary DockContainer::save_layout() const {
	Dictionary out;
	for (int i = 0; i < 4; i++) {
		out.set(String(SIDES[i]) + "_size", side_size[i]);
		out.set(String(SIDES[i]) + "_split", side_split[i]);
	}
	Array list;
	std::vector<ToolWindow *> all = _get_tools();
	for (size_t i = 0; i < all.size(); i++) {
		const ToolWindow *t = all[i];
		Dictionary d;
		d.set("name", t->get_name());
		d.set("side", t->dock_side);
		d.set("split", t->split);
		d.set("mode", t->view_mode);
		d.set("visible", t->is_visible());
		d.set("width", t->get_float_size().x);
		d.set("height", t->get_float_size().y);
		if (t->float_placed || t->is_floating()) {
			d.set("x", t->get_float_position().x);
			d.set("y", t->get_float_position().y);
		}
		list.push_back(d);
	}
	out.set("tools", list);
	return out;
}

void DockContainer::load_layout(const Dictionary &p_layout) {
	for (int i = 0; i < 4; i++) {
		set_side_size(i, p_layout.get(String(SIDES[i]) + "_size", side_size[i]).as_int32());
		set_side_split(i, (float)p_layout.get(String(SIDES[i]) + "_split", side_split[i]).as_float());
	}
	bool was_busy = busy;
	busy = true; // One layout_changed, and no moving of the focus.
	Array list = p_layout.get("tools", Array()).as_array();
	std::vector<ObjectID> order, open;
	for (int i = 0; i < list.size(); i++) {
		Dictionary d = list.get(i).as_dictionary();
		std::vector<ToolWindow *> all = _get_tools();
		ToolWindow *t = NULL;
		for (size_t n = 0; n < all.size(); n++) {
			if (all[n]->get_name() == d.get("name").as_string()) {
				t = all[n];
			}
		}
		if (!t || std::find(order.begin(), order.end(), t->get_instance_id()) != order.end()) {
			continue; // The app does not have it any more.
		}
		order.push_back(t->get_instance_id());
		if (d.get("visible").as_bool()) {
			open.push_back(t->get_instance_id());
		}
		t->hide();
		Vector2i size(d.get("width").as_int32(), d.get("height").as_int32());
		if (size.x > 0 && size.y > 0) {
			t->set_float_size(size);
		}
		if (d.has("x") && d.has("y")) {
			t->set_float_position(Vector2i(d.get("x").as_int32(), d.get("y").as_int32()));
		}
		t->set_dock_side(fz_clamp<int32_t>(d.get("side", t->dock_side).as_int32(), 0, 3));
		t->set_split(d.get("split", t->split).as_bool());
		t->set_view_mode(fz_clamp<int32_t>(d.get("mode", t->view_mode).as_int32(), 0, 4));
	}
	// Those it does not know go after the others.
	for (size_t i = 0; i < tools.size(); i++) {
		if (std::find(order.begin(), order.end(), tools[i]) == order.end()) {
			order.push_back(tools[i]);
		}
	}
	tools = order;
	for (size_t i = 0; i < open.size(); i++) {
		if (ToolWindow *t = ObjectDB::get_instance<ToolWindow>(open[i])) {
			t->show();
		}
	}
	busy = was_busy;
	_child_layout_changed();
	_layout_edited();
}

// Layout

float DockContainer::_get_gap() const {
	return (float)fz_max(get_theme_constant("separation"), 1);
}

// The open tool windows by side and place: those next to the center, or those over it.
void DockContainer::_get_layer(bool p_docked, ToolWindow *r_tools[4][2]) const {
	for (int side = 0; side < 4; side++) {
		for (int split = 0; split < 2; split++) {
			ToolWindow *t = _get_open(side, split != 0);
			r_tools[side][split] = t && t->get_parent() == this && (_get_mode(t) != ToolWindow::VIEW_UNDOCK) == p_docked ? t : NULL;
		}
	}
}

Vector2 DockContainer::_get_center_minimum() const {
	std::vector<Control *> children;
	_get_sortable(children);
	Vector2 min;
	for (size_t i = 0; i < children.size(); i++) {
		if (!Object::cast_to<ToolWindow>(children[i])) {
			min = min.max(children[i]->get_combined_minimum_size());
		}
	}
	return min;
}

float DockContainer::_get_stripe_thickness(int p_side) const {
	std::vector<ToolWindow *> all = _get_tools();
	float out = 0, text = (float)get_theme_font()->get_height(get_theme_font_size());
	for (size_t i = 0; stripes_visible && i < all.size(); i++) {
		if (all[i]->available && all[i]->dock_side == p_side) {
			out = fz_max(out, fz_max(inward(get_icon_size(all[i]->icon, text), p_side), text));
		}
	}
	return out > 0 ? ceilf(out + get_theme_stylebox("button_normal")->get_minimum_size().y) : 0;
}

static String get_label(const ToolWindow *p_tool) {
	return p_tool->get_shortcut() < 0 ? p_tool->get_title() : itos(p_tool->get_shortcut()) + ": " + p_tool->get_title();
}

float DockContainer::_get_button_length(const ToolWindow *p_tool) const {
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	float icon = p_tool->icon.is_valid() ? along(get_icon_size(p_tool->icon, (float)font->get_height(size)), p_tool->dock_side) + 4 : 0;
	return ceilf(get_theme_stylebox("button_normal")->get_minimum_size().x + icon + font->get_string_width(get_label(p_tool), size));
}

// The buttons, and what is left inside of them.
void DockContainer::_place_buttons() {
	Rect2 all(Vector2(), get_size());
	float thick[4];
	inner = all;
	buttons.clear();
	for (int side = 0; side < 4; side++) {
		thick[side] = _get_stripe_thickness(side);
		inner = shrink(inner, side, thick[side]);
	}
	inner.size = inner.size.max(Vector2());
	std::vector<ToolWindow *> list = _get_tools();
	for (int side = 0; side < 4; side++) {
		// The corners are empty.
		Rect2 stripe = cut(all, side, thick[side]);
		int before = is_sideways(side) ? SIDE_TOP : SIDE_LEFT, after = is_sideways(side) ? SIDE_BOTTOM : SIDE_RIGHT;
		stripe = shrink(shrink(stripe, before, thick[before]), after, thick[after]);
		float at = 0, length = 0;
		for (size_t i = 0; i < list.size(); i++) {
			length += list[i]->available && list[i]->dock_side == side && list[i]->split ? _get_button_length(list[i]) : 0;
		}
		for (int split = 0; split < 2; split++) {
			if (split) {
				at = fz_max(at, along(stripe.size, side) - length);
			}
			for (size_t i = 0; i < list.size() && thick[side] > 0; i++) {
				if (!list[i]->available || list[i]->dock_side != side || list[i]->split != (split != 0)) {
					continue;
				}
				StripeButton b;
				float end = at + _get_button_length(list[i]);
				b.tool = list[i]->get_instance_id();
				b.rect = slice(stripe, side, at, end);
				buttons.push_back(b);
				at = end;
			}
		}
	}
}

static float get_pair_minimum(ToolWindow *const p_pair[2], int p_side) {
	float min = 0;
	for (int i = 0; i < 2; i++) {
		if (p_pair[i]) {
			min = fz_max(min, inward(p_pair[i]->get_combined_minimum_size(), p_side));
		}
	}
	return min;
}

Vector2 DockContainer::_get_minimum_size() const {
	ToolWindow *docked[4][2];
	_get_layer(true, docked);
	Vector2 min = _get_center_minimum();
	float gap = _get_gap();
	for (int pass = 0; pass < 2; pass++) { // The left and right ones are between the others.
		for (int side = pass ? SIDE_TOP : SIDE_LEFT; side < 4; side += 2) {
			ToolWindow *const *pair = docked[side];
			if (!pair[0] && !pair[1]) {
				continue;
			}
			float length = pair[0] && pair[1] ? gap : 0;
			for (int i = 0; i < 2; i++) {
				length += pair[i] ? along(pair[i]->get_combined_minimum_size(), side) : 0;
			}
			float thick = get_pair_minimum(pair, side) + gap;
			if (is_sideways(side)) {
				min = Vector2(min.x + thick, fz_max(min.y, length));
			} else {
				min = Vector2(fz_max(min.x, length), min.y + thick);
			}
		}
	}
	return min + Vector2(_get_stripe_thickness(SIDE_LEFT) + _get_stripe_thickness(SIDE_RIGHT),
						 _get_stripe_thickness(SIDE_TOP) + _get_stripe_thickness(SIDE_BOTTOM));
}

// The one or two tool windows of a side.
void DockContainer::_place_side(const Rect2 &p_rect, int p_side, ToolWindow *const p_pair[2], bool p_docked) {
	float length = along(p_rect.size, p_side), middle = length, gap = p_docked ? _get_gap() : 0;
	side_rects[p_side] = p_rect;
	if (p_pair[0] && p_pair[1]) {
		float first = along(p_pair[0]->get_combined_minimum_size(), p_side);
		float second = along(p_pair[1]->get_combined_minimum_size(), p_side);
		middle = floorf(fz_max(first, fz_min((length - gap) * side_split[p_side], length - gap - second)));
		if (p_docked) {
			Handle h = { p_side, true, slice(p_rect, p_side, middle, middle + gap) };
			handles.push_back(h);
		}
	}
	for (int i = 0; i < 2; i++) {
		ToolWindow *t = p_pair[i];
		if (t) {
			int grip = p_docked ? -1 : (p_side + 2) % 4;
			if (t->grip != grip) {
				t->grip = grip;
				t->update_minimum_size();
				t->queue_sort();
			}
			t->_set_rect_internal(!p_pair[0] || !p_pair[1] ? p_rect : i == 0 ? slice(p_rect, p_side, 0, middle)
							: slice(p_rect, p_side, middle + gap, length));
		}
	}
}

void DockContainer::_sort_children() {
	ToolWindow *docked[4][2], *over[4][2];
	_get_layer(true, docked);
	_get_layer(false, over);
	// Those over the center are drawn after it.
	int last_center = -1;
	for (int i = 0; i < get_child_count(); i++) {
		if (!Object::cast_to<ToolWindow>(get_child(i))) {
			last_center = i;
		}
	}
	for (int side = 0; side < 4; side++) {
		for (int i = 0; i < 2; i++) {
			if (over[side][i] && over[side][i]->get_index() < last_center) {
				move_child(over[side][i], -1);
			}
		}
	}

	handles.clear();
	_place_buttons();
	float gap = _get_gap();
	Vector2 center = _get_center_minimum();
	Rect2 rest = inner;
	for (int axis = 1; axis >= 0; axis--) { // The top and bottom ones have the whole width.
		between = rest;
		int sides[2] = { axis ? SIDE_TOP : SIDE_LEFT, axis ? SIDE_BOTTOM : SIDE_RIGHT };
		float size[2] = { 0, 0 }, min[2] = { 0, 0 };
		float room = (axis ? rest.size.y : rest.size.x) - (axis ? center.y : center.x);
		for (int i = 0; i < 2; i++) {
			ToolWindow *const *pair = docked[sides[i]];
			if (pair[0] || pair[1]) {
				min[i] = get_pair_minimum(pair, sides[i]);
				size[i] = fz_max((float)side_size[sides[i]], min[i]);
				room -= gap + size[i];
			}
		}
		for (int i = 1; i >= 0 && room < 0; i--) {
			float less = fz_min(-room, size[i] - min[i]);
			size[i] -= less;
			room += less;
		}
		for (int i = 0; i < 2; i++) {
			int side = sides[i];
			ToolWindow *const *pair = docked[side];
			side_rects[side] = cut(rest, side, 0);
			if (!pair[0] && !pair[1]) {
				continue;
			}
			_place_side(cut(rest, side, size[i]), side, pair, true);
			rest = shrink(rest, side, size[i]);
			Handle h = { side, false, cut(rest, side, gap) };
			handles.push_back(h);
			rest = shrink(rest, side, gap);
			if (drag == DRAG_SIZE && drag_side == side) {
				side_size[side] = (int)size[i];
			}
		}
	}
	rest.size = rest.size.max(Vector2());
	std::vector<Control *> children;
	_get_sortable(children);
	for (size_t i = 0; i < children.size(); i++) {
		if (!Object::cast_to<ToolWindow>(children[i])) {
			fit_child_in_rect(children[i], rest);
		}
	}
	for (int side = 0; side < 4; side++) {
		if (over[side][0] || over[side][1]) {
			float min = get_pair_minimum(over[side], side);
			float size = fz_max(min, fz_min((float)side_size[side], inward(inner.size, side)));
			_place_side(cut(inner, side, size), side, over[side], false);
		}
	}
	queue_redraw();
}

// Drawing

void DockContainer::_draw_button(const StripeButton &p_button, bool p_hover) {
	ToolWindow *t = ObjectDB::get_instance<ToolWindow>(p_button.tool);
	if (!t) {
		return;
	}
	const Rect2 &r = p_button.rect;
	Ref<StyleBox> style = get_theme_stylebox(t->is_visible() ? "button_pressed" : p_hover ? "button_hover" : "button_normal");
	style->draw(r);
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	String label = get_label(t);
	Color color = get_theme_color("font_color");
	// Up the left side, down the right one.
	int turn = t->dock_side == SIDE_LEFT ? -1 : t->dock_side == SIDE_RIGHT ? 1 : 0;
	float across = floorf((inward(r.size, t->dock_side) - font->get_height(size)) / 2) + font->get_ascent(size);
	float start = get_theme_stylebox("button_normal")->get_minimum_size().x / 2;
	if (t->icon.is_valid()) {
		float limit = (float)font->get_height(size), length = along(get_icon_size(t->icon, limit), t->dock_side);
		Vector2 center = r.get_center();
		(turn ? center.y : center.x) = turn < 0 ? r.get_end().y - start - length / 2
				: turn ? r.position.y + start + length / 2 : r.position.x + start + length / 2;
		draw_icon(t->icon, center, limit);
		start += length + 4;
	}
	Vector2 at = turn < 0 ? Vector2(r.position.x + across, r.get_end().y - start)
			: turn ? Vector2(r.get_end().x - across, r.position.y + start) : r.position + Vector2(start, across);
	Canvas::draw_string(font.ptr(), at, label, size, color, turn);
	if (t->shortcut >= 0) {
		float width = (float)font->get_char_advance(label[0], size);
		Canvas::fill_rect(turn < 0 ? Rect2(at.x + 1, at.y - width, 1, width) : turn ? Rect2(at.x - 2, at.y, 1, width)
						: Rect2(at.x, at.y + 1, width, 1), color);
	}
}

void DockContainer::_draw() {
	Rect2 all(Vector2(), get_size());
	Color line = get_theme_color("line_color");
	for (int side = 0; side < 4; side++) {
		float thick = _get_stripe_thickness(side);
		if (thick > 0) {
			Rect2 stripe = cut(all, side, thick);
			if (is_sideways(side)) {
				stripe = shrink(shrink(stripe, SIDE_TOP, inner.position.y), SIDE_BOTTOM, all.size.y - inner.get_end().y);
			}
			get_theme_stylebox("stripe")->draw(stripe);
			Canvas::fill_rect(cut(stripe, (side + 2) % 4, 1), line);
		}
	}
	for (size_t i = 0; i < buttons.size(); i++) {
		_draw_button(buttons[i], buttons[i].tool == hovered_button);
	}
}

// Where a dragged tool window would go.
void DockContainer::_draw_overlay() {
	ToolWindow *tool = drag == DRAG_TOOL ? ObjectDB::get_instance<ToolWindow>(drag_tool) : NULL;
	Drop drop;
	if (!tool) {
		return;
	}
	Color accent = get_theme_accent(), fill = accent;
	accent.a = 1;
	fill.a = 0.25f;
	if (_find_drop(drag_at, drop) && !drop.floating) {
		int side = drop.side;
		const Rect2 &room = is_sideways(side) && _get_mode(tool) != ToolWindow::VIEW_UNDOCK ? between : inner;
		float size = fz_min((float)side_size[side], inward(room.size, side) / 2), length = along(room.size, side);
		ToolWindow *other = _get_open(side, !drop.split);
		Rect2 r = cut(room, side, size);
		if (other && other != tool) {
			float middle = floorf(length * side_split[side]);
			r = slice(r, side, drop.split ? middle : 0, drop.split ? length : middle);
		}
		Canvas::fill_rect(r, fill);
		Canvas::draw_rect_outline(r, accent, 2);
		// Between which buttons.
		float thick = fz_max(_get_stripe_thickness(side), 4.0f), at = drop.split ? along(get_size(), side) - 2 : 0;
		int index = 0;
		for (size_t i = 0; i < buttons.size(); i++) {
			ToolWindow *t = ObjectDB::get_instance<ToolWindow>(buttons[i].tool);
			if (!t || t == tool || t->dock_side != side || t->split != drop.split) {
				continue;
			}
			if (index == drop.index) {
				at = along(buttons[i].rect.position, side);
			} else if (index < drop.index) {
				at = along(buttons[i].rect.get_end(), side);
			}
			index++;
		}
		Canvas::fill_rect(slice(cut(Rect2(Vector2(), get_size()), side, thick), side, at, at + 2), accent);
	}
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	Ref<StyleBox> style = get_theme_stylebox("panel", "TooltipPanel");
	Rect2 tag(drag_at + Vector2(12, 12), font->get_string_size(tool->get_title(), size) + style->get_minimum_size());
	tag.position = tag.position.min(get_size() - tag.size).max(Vector2());
	style->draw(tag);
	Canvas::draw_string(font.ptr(), tag.position + style->get_offset() + Vector2(0, (float)font->get_ascent(size)), tool->get_title(),
			size, get_theme_color("font_color", "TooltipLabel"));
}

// The mouse

ToolWindow *DockContainer::_get_button_at(const Vector2 &p_point) const {
	for (size_t i = 0; i < buttons.size(); i++) {
		if (buttons[i].rect.has_point(p_point)) {
			return ObjectDB::get_instance<ToolWindow>(buttons[i].tool);
		}
	}
	return NULL;
}

const DockContainer::Handle *DockContainer::_get_handle_at(const Vector2 &p_point) const {
	for (size_t i = 0; i < handles.size(); i++) {
		if (handles[i].rect.has_point(p_point)) {
			return &handles[i];
		}
	}
	return NULL;
}

int DockContainer::get_cursor_shape(const Vector2 &p_position) const {
	if (drag == DRAG_TOOL) {
		return CURSOR_DRAG;
	}
	const Handle *h = _get_handle_at(p_position);
	bool resizing = drag == DRAG_SIZE || drag == DRAG_SPLIT;
	if (!h && !resizing) {
		return Container::get_cursor_shape(p_position);
	}
	int side = resizing ? drag_side : h->side;
	bool split = resizing ? drag == DRAG_SPLIT : h->split;
	return is_sideways(side) != split ? CURSOR_HSPLIT : CURSOR_VSPLIT;
}

String DockContainer::get_tooltip(const Vector2 &p_position) const {
	ToolWindow *t = _get_button_at(p_position);
	return t ? t->get_tooltip_text() : Container::get_tooltip(p_position);
}

void DockContainer::_start_press(ToolWindow *p_tool, const Vector2 &p_at, bool p_button) {
	drag = DRAG_PRESS;
	drag_tool = p_tool->get_instance_id();
	drag_button = p_button;
	drag_from = drag_at = p_at;
}

void DockContainer::_start_resize(int p_side, bool p_split, const Vector2 &p_at) {
	drag = p_split ? DRAG_SPLIT : DRAG_SIZE;
	drag_side = p_side;
	drag_from = drag_at = p_at;
	drag_size = inward(side_rects[p_side].size, p_side);
	const Handle *h = p_split ? _get_handle_at(p_at) : NULL;
	if (h) {
		drag_size = along(p_at - h->rect.position, p_side); // Where on the bar the mouse has it.
	}
}

// The mouse moved or let go, with whatever control has it. Returns whether that was for a drag.
bool DockContainer::_drag_event(const Ref<InputEventMouse> &p_event, const Vector2 &p_at) {
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (drag == DRAG_NONE || (button && button->get_button_index() != MOUSE_BUTTON_LEFT)) {
		return false;
	}
	if (!button && !(p_event->get_button_mask() & 1)) {
		_end_drag(false); // It was let go of where nobody saw it.
		return false;
	}
	if (button) {
		// A window that loses the focus lets go far away.
		_end_drag(p_at.x > -1e5f);
		return true;
	}
	drag_at = p_at;
	if (drag == DRAG_PRESS && drag_from.distance_to(p_at) > DRAG_DISTANCE) {
		drag = DRAG_TOOL;
	} else if (drag == DRAG_SIZE) {
		float moved = inward(p_at, drag_side) - inward(drag_from, drag_side);
		float size = drag_size + (drag_side == SIDE_LEFT || drag_side == SIDE_TOP ? moved : -moved);
		side_size[drag_side] = (int)fz_max((float)SMALLEST_SIDE, fz_min(size, inward(inner.size, drag_side)));
		queue_sort();
	} else if (drag == DRAG_SPLIT) {
		const Rect2 &r = side_rects[drag_side];
		float length = along(r.size, drag_side) - _get_gap();
		if (length > 0) {
			set_side_split(drag_side, (along(p_at - r.position, drag_side) - drag_size + 0.5f) / length);
		}
	}
	queue_redraw();
	return true;
}

void DockContainer::_end_drag(bool p_drop) {
	int kind = drag;
	if (kind == DRAG_SIZE) {
		flush_layout(); // Which limits the size to the room there is.
	}
	ToolWindow *tool = ObjectDB::get_instance<ToolWindow>(drag_tool);
	drag = DRAG_NONE;
	drag_tool = ObjectID();
	queue_redraw();
	if (kind == DRAG_SIZE || kind == DRAG_SPLIT) {
		_layout_edited();
		return;
	}
	if (!p_drop || !tool || !_has(tool)) {
		return;
	}
	if (kind == DRAG_PRESS) {
		if (drag_button && tool->is_visible()) {
			tool->hide();
		} else if (drag_button) {
			tool->activate();
		}
		return;
	}
	Drop drop;
	if (!_find_drop(drag_at, drop)) {
		return;
	}
	if (drop.floating) {
		Vector2 at = drag_at + get_global_position() - Vector2(20, 10);
		Vector2i window = get_window() ? get_window()->get_position() : Vector2i();
		tool->set_float_position(Vector2i(window.x + (int)at.x, window.y + (int)at.y));
		if (!tool->is_floating()) {
			tool->set_view_mode(ToolWindow::VIEW_FLOAT);
		}
		tool->activate();
		return;
	}
	bool was_floating = tool->is_floating();
	if (was_floating) {
		tool->view_mode = ToolWindow::VIEW_DOCK_PINNED;
	}
	_move(tool, drop.side, drop.split, drop.index);
	if (was_floating && tool->is_visible()) {
		tool->activate();
	}
}

// The nearest side, if it is near enough. Outside is a window of its own.
bool DockContainer::_find_drop(const Vector2 &p_at, Drop &r_drop) const {
	Vector2 size = get_size();
	r_drop.floating = false;
	if (!Rect2(Vector2(), size).grow(FLOAT_DISTANCE).has_point(p_at)) {
		r_drop.floating = true;
		return can_float();
	}
	float distance[4] = { p_at.x, p_at.y, size.x - p_at.x, size.y - p_at.y };
	r_drop.side = 0;
	for (int i = 1; i < 4; i++) {
		if (distance[i] < distance[r_drop.side]) {
			r_drop.side = i;
		}
	}
	float zone = fz_max(_get_stripe_thickness(r_drop.side) + 8, fz_min(inward(size, r_drop.side) / 5, 120.0f));
	if (distance[r_drop.side] > zone) {
		return false;
	}
	float at = along(p_at, r_drop.side);
	r_drop.split = at > along(size, r_drop.side) / 2;
	r_drop.index = 0;
	for (size_t i = 0; i < buttons.size(); i++) {
		ToolWindow *t = ObjectDB::get_instance<ToolWindow>(buttons[i].tool);
		if (t && t->get_instance_id() != drag_tool && t->dock_side == r_drop.side && t->split == r_drop.split &&
				along(buttons[i].rect.get_center(), r_drop.side) < at) {
			r_drop.index++;
		}
	}
	return true;
}

void DockContainer::_gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null()) {
		return;
	}
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	Vector2 at = mouse->get_position();
	ToolWindow *over = _get_button_at(at);
	ObjectID over_id = over ? over->get_instance_id() : ObjectID();
	if (hovered_button != over_id) {
		hovered_button = over_id;
		queue_redraw();
	}
	if (!button || !button->is_pressed()) {
		if (_drag_event(mouse, at)) {
			accept_event();
		}
		return;
	}
	const Handle *h = _get_handle_at(at);
	if (button->get_button_index() == MOUSE_BUTTON_LEFT && (over || h)) {
		accept_event();
		if (over) {
			_start_press(over, at, true);
		} else {
			_start_resize(h->side, h->split, at);
		}
	} else if (button->get_button_index() == MOUSE_BUTTON_RIGHT && over) {
		accept_event();
		menu_tool = over_id;
		_fill_menu(menu, over);
		menu->popup(Rect2(mouse->get_global_position(), Vector2()));
	}
}

// The menu of a button or a title

void DockContainer::_fill_menu(PopupMenu *p_menu, const ToolWindow *p_tool) {
	static const char *const modes[5] = { "Dock Pinned", "Dock Unpinned", "Undock", "Float", "Window" };
	static const char *const sides[4] = { "Move to Left", "Move to Top", "Move to Right", "Move to Bottom" };
	p_menu->clear();
	for (int i = 0; i < 5; i++) {
		p_menu->add_radio_check_item(modes[i], MENU_VIEW_MODE + i);
		p_menu->set_item_checked(i, p_tool->view_mode == i);
		p_menu->set_item_disabled(i, i >= ToolWindow::VIEW_FLOAT && !can_float());
	}
	p_menu->add_separator("", -1);
	p_menu->add_check_item("Split Mode", MENU_SPLIT);
	p_menu->set_item_checked(p_menu->get_item_count() - 1, p_tool->split);
	p_menu->add_separator("", -1);
	for (int i = 0; i < 4; i++) {
		p_menu->add_item(sides[i], MENU_SIDE + i);
		p_menu->set_item_disabled(p_menu->get_item_count() - 1, p_tool->dock_side == i);
	}
	p_menu->add_separator("", -1);
	p_menu->add_item(p_tool->is_visible() ? "Hide" : "Show", MENU_HIDE);
}

void DockContainer::_menu_command(ToolWindow *p_tool, int p_id) {
	if (p_id >= MENU_VIEW_MODE && p_id < MENU_VIEW_MODE + 5) {
		p_tool->set_view_mode(p_id - MENU_VIEW_MODE);
	} else if (p_id == MENU_SPLIT) {
		p_tool->set_split(!p_tool->split);
	} else if (p_id >= MENU_SIDE && p_id < MENU_SIDE + 4) {
		_move(p_tool, p_id - MENU_SIDE, p_tool->split, -1);
	} else if (p_id == MENU_HIDE && !p_tool->is_visible()) {
		p_tool->activate();
	} else if (p_id == MENU_HIDE) {
		p_tool->hide();
	}
}

void DockContainer::_menu_pressed(int p_id) {
	ToolWindow *tool = ObjectDB::get_instance<ToolWindow>(menu_tool);
	menu->hide();
	if (tool && _has(tool)) {
		_menu_command(tool, p_id);
	}
}

// The focus and the keyboard

void DockContainer::_connect_window(bool p_connect) {
	Window *window = get_window();
	static const char *const names[3][2] = { { "gui_focus_changed", "_focus_changed" }, { "gui_mouse_pressed", "_mouse_pressed" },
		{ "window_input", "_window_input" } };
	for (int i = 0; window && i < 3; i++) {
		if (p_connect) {
			window->connect(names[i][0], Callable(this, names[i][1]));
		} else {
			window->disconnect(names[i][0], Callable(this, names[i][1]));
		}
	}
}

void DockContainer::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		_connect_window(true);
	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		_connect_window(false);
		drag = DRAG_NONE;
	} else if (p_what == NOTIFICATION_MOUSE_EXIT) {
		hovered_button = ObjectID();
		queue_redraw();
	} else if (p_what == NOTIFICATION_PREDELETE) {
		busy = true; // Nothing is worth keeping up now.
	}
}

// Its menus, which are for a tool window without being in it.
bool DockContainer::_is_own(const Control *p_control) const {
	return p_control == menu || menu->is_ancestor_of(p_control);
}

// Hides the tool windows that are only there while they are used, but not the one p_for is in.
void DockContainer::_hide_left(const Control *p_for) {
	if (busy) {
		return;
	}
	std::vector<ToolWindow *> all = _get_tools();
	std::vector<ObjectID> left;
	for (size_t i = 0; i < all.size(); i++) {
		int mode = _get_mode(all[i]);
		if (all[i]->is_visible() && (mode == ToolWindow::VIEW_DOCK_UNPINNED || mode == ToolWindow::VIEW_UNDOCK) &&
				!(p_for && (all[i] == p_for || all[i]->is_ancestor_of(p_for)))) {
			left.push_back(all[i]->get_instance_id());
		}
	}
	for (size_t i = 0; i < left.size(); i++) {
		if (ToolWindow *t = ObjectDB::get_instance<ToolWindow>(left[i])) {
			t->hide();
		}
	}
}

void DockContainer::_focus_changed(Object *p_control) {
	Control *control = Object::cast_to<Control>(p_control);
	if (!control || _is_own(control)) {
		return;
	}
	std::vector<ToolWindow *> all = _get_tools();
	bool in_tool = false;
	for (size_t i = 0; i < all.size(); i++) {
		if (all[i]->is_ancestor_of(control)) {
			all[i]->last_focus = control->get_instance_id();
			in_tool = true;
		}
		in_tool = in_tool || all[i] == control;
	}
	if (!in_tool && is_ancestor_of(control)) {
		center_focus = control->get_instance_id();
	}
	_hide_left(control);
}

void DockContainer::_mouse_pressed(Object *p_control) {
	Control *control = Object::cast_to<Control>(p_control);
	if (control && _is_own(control)) {
		return;
	}
	if (control == this) {
		Vector2 at = get_local_mouse_position();
		if (_get_button_at(at) || _get_handle_at(at)) {
			return;
		}
	}
	_hide_left(control);
}

void DockContainer::_focus_center() {
	if (busy || !is_visible_in_tree() || !get_window()) {
		return;
	}
	Control *control = ObjectDB::get_instance<Control>(center_focus);
	if (!control || !is_ancestor_of(control) || !control->is_visible_in_tree() || !control->can_focus()) {
		control = NULL;
		for (int i = 0; i < get_child_count() && !control; i++) {
			Control *child = Object::cast_to<Control>(get_child(i));
			control = child && !Object::cast_to<ToolWindow>(child) ? find_focusable(child) : NULL;
		}
	}
	if (control) {
		control->grab_focus();
	} else {
		get_window()->gui_release_focus();
		_hide_left(NULL);
	}
}

// Keys that nothing with the focus took, in the main window or a tool window's.
void DockContainer::_window_input(const Ref<InputEvent> &p_event) {
	const InputEventKey *key = Object::cast_to<InputEventKey>(p_event.ptr());
	if (!key || !key->is_pressed() || key->is_echo() || !is_visible_in_tree()) {
		return;
	}
	int code = key->get_keycode();
	if (drag != DRAG_NONE && code == KEY_ESCAPE) {
		_end_drag(false);
		return;
	}
	if (code == KEY_F1 + 11 && key->is_ctrl_pressed() && key->is_shift_pressed()) {
		toggle_tool_windows();
		return;
	}
#ifdef __APPLE__
	// Option types characters, and Command is Ctrl here.
	bool modifier = key->is_ctrl_pressed() && !key->is_alt_pressed();
#else
	bool modifier = key->is_alt_pressed() && !key->is_ctrl_pressed();
#endif
	if (!modifier || key->is_shift_pressed() || code < '0' || code > '9') {
		return;
	}
	std::vector<ToolWindow *> all = _get_tools();
	for (size_t i = 0; i < all.size(); i++) {
		if (all[i]->shortcut == code - '0' && all[i]->available) {
			if (all[i]->is_visible() && all[i]->is_active()) {
				all[i]->hide();
			} else {
				all[i]->activate();
			}
			return;
		}
	}
}

#define BIND_DOCK_SIDE(m_name)                             \
	UI_BIND(DockContainer, Variant::INT, m_name##_size); \
	UI_BIND(DockContainer, Variant::FLOAT, m_name##_split)

void DockContainer::_bind_methods() {
	BIND_DOCK_SIDE(left);
	BIND_DOCK_SIDE(top);
	BIND_DOCK_SIDE(right);
	BIND_DOCK_SIDE(bottom);
	UI_BIND_BOOL(DockContainer, stripes_visible);
	ClassDB::bind_method(D_METHOD("get_tool_windows"), &DockContainer::get_tool_windows);
	ClassDB::bind_method(D_METHOD("get_open_tool_window", "side", "split"), &DockContainer::get_open_tool_window, false);
	ClassDB::bind_method(D_METHOD("move_tool_window", "tool", "side", "split", "index"), &DockContainer::move_tool_window, false, -1);
	ClassDB::bind_method(D_METHOD("toggle_tool_windows"), &DockContainer::toggle_tool_windows);
	ClassDB::bind_method(D_METHOD("save_layout"), &DockContainer::save_layout);
	ClassDB::bind_method(D_METHOD("load_layout", "layout"), &DockContainer::load_layout);
	ClassDB::bind_method(D_METHOD("_draw_overlay"), &DockContainer::_draw_overlay);
	ClassDB::bind_method(D_METHOD("_sync_frames"), &DockContainer::_sync_frames);
	ClassDB::bind_method(D_METHOD("_frames_changed"), &DockContainer::_frames_changed);
	ClassDB::bind_method(D_METHOD("_clean_frames"), &DockContainer::_clean_frames);
	ClassDB::bind_method(D_METHOD("_focus_changed", "control"), &DockContainer::_focus_changed);
	ClassDB::bind_method(D_METHOD("_mouse_pressed", "control"), &DockContainer::_mouse_pressed);
	ClassDB::bind_method(D_METHOD("_window_input", "event"), &DockContainer::_window_input);
	ClassDB::bind_method(D_METHOD("_menu_pressed", "id"), &DockContainer::_menu_pressed);
	ADD_SIGNAL(MethodInfo("layout_changed"));
}
