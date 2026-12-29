#include "window.h"

#include "../core/os_sync.h"
#include "../core/scene_tree.h"

#include <algorithm>
#include <math.h>

static const double DOUBLE_CLICK_MSEC = 400;
static const double NO_CLICK = -1e9; // Long ago, even for a clock that counts from when the program started.
static const double TOOLTIP_MSEC = 500;

Window::Window() :
		title("BubbleRT"), size(1024, 640), resizable(true), hidden(false), headless(false), transparent_bg(false),
		auto_accept_quit(true), opened(false), we_opened(false), tooltip_shown(false), handled(false),
		visible(true), transient(false), exclusive(false), position_set(false), main(false), focused(false),
		show_pending(false), os_id(0), owner_id(0), mouse_source(0), embed_popups(false), dirty(true), redraw_at(0),
		rendering_backend("auto"), theme_generation(-1), cursor(0), button_mask(0), last_button(0), mouse(-1, -1),
		hover_since(0), last_click_time(NO_CLICK), mouse_inside(false) {}

Window::~Window() {
	_close_os_window();
}

// The windows of a tree

Window *Window::_get_root_window() const {
	return get_tree() ? Object::cast_to<Window>(get_tree()->get_root()) : NULL;
}

Window *Window::get_parent_window() const {
	for (Node *n = get_parent(); n; n = n->get_parent()) {
		if (Window *window = Object::cast_to<Window>(n)) {
			return window;
		}
	}
	return NULL;
}

// The root's: itself and the others. IDs, as handlers may free some.
std::vector<ObjectID> Window::_get_windows() const {
	std::vector<ObjectID> out(1, get_instance_id());
	out.insert(out.end(), subwindows.begin(), subwindows.end());
	return out;
}

// On the screen, or as if it were in a headless tree.
bool Window::_is_active() const {
	Window *root = _get_root_window();
	return opened || (root && root->headless && visible);
}

bool Window::is_blocked() const {
	Window *root = _get_root_window();
	for (size_t i = 0; root && i < root->subwindows.size(); i++) {
		Window *w = ObjectDB::get_instance<Window>(root->subwindows[i]);
		if (w && w->exclusive && w->get_parent_window() == this && w->_is_active()) {
			return true;
		}
	}
	return false;
}

void Window::_update_blocked() {
	_render("enable_window", !is_blocked());
}

void Window::_exclusive_changed() {
	if (opened && get_parent_window()) {
		get_parent_window()->_update_blocked();
	}
}

void Window::queue_redraw_at(double p_msec) {
	if (p_msec != 0 && (redraw_at == 0 || p_msec < redraw_at)) {
		redraw_at = p_msec;
	}
}

// Calls a Renderer method about this window.
Variant Window::_render(const char *p_method, const Variant *p_args, int p_argcount) {
	if (!opened || !Render::is_available()) {
		return Variant();
	}
	int selected = Render::call("get_window").as_int32();
	if (selected != os_id && !Render::call("select_window", os_id).as_bool()) {
		return Variant();
	}
	Variant out = Render::call(p_method, p_args, p_argcount);
	if (selected != os_id) {
		Render::call("select_window", selected);
	}
	return out;
}

// The OS window

bool Window::_open() {
	if (!Render::is_available()) {
		ERR_PRINT("The UI needs the Renderer extension, which is not installed.");
		return false;
	}
	if (Render::call("is_embedded").as_bool()) {
		embed_popups = true; // There are no other windows, as in a web page.
	}
	if (Render::call("is_open").as_bool()) {
		// The app's own window: the UI is drawn in it.
		opened = main = true;
		os_id = Render::call("get_window").as_int32();
		_resized(Render::call("get_width").as_int32(), Render::call("get_height").as_int32());
		return true;
	}
	Variant args[5] = { size.x, size.y, title, rendering_backend, 1 | (hidden ? 0 : 2) | (resizable ? 4 : 0) };
	if (!Render::call("open_window", args, 5).as_bool()) {
		ERR_PRINT("Cannot open the window: " + Render::get_error());
		return false;
	}
	opened = we_opened = main = true;
	os_id = Render::call("get_window").as_int32();
	show_pending = visible && !hidden; // Once there is something to see.
	if (position_set) {
		_place();
	}
	_resized(Render::call("get_width").as_int32(), Render::call("get_height").as_int32()); // A web page has its own idea.
	return true;
}

void Window::_place() {
	if (position_set) {
		Variant args[2] = { position.x, position.y };
		_render("move_window", args, 2);
	} else {
		Window *parent = get_parent_window();
		_render("center_window", parent && parent->opened ? parent->os_id : 0);
	}
}

void Window::_open_subwindow() {
	Window *parent = get_parent_window(), *root = _get_root_window();
	owner_id = transient || exclusive ? parent->os_id : 0;
	Variant args[5] = { size.x, size.y, title, 1 | (resizable ? 4 : 0), owner_id };
	int id = Render::call("create_window", args, 5).as_int32();
	if (!id) {
		ERR_PRINT("Cannot open the window: " + Render::get_error());
		set_visible(false);
		return;
	}
	opened = true;
	os_id = id;
	cursor = -1;
	show_pending = !hidden && !root->hidden;
	_place();
	_exclusive_changed();
	queue_redraw();
	_resized(_render("get_width").as_int32(), _render("get_height").as_int32());
}

void Window::_close_os_window() {
	if (!opened) {
		return;
	}
	// Those it owns would go with it.
	Window *root = _get_root_window();
	std::vector<ObjectID> others = root ? root->subwindows : std::vector<ObjectID>();
	for (size_t i = 0; i < others.size(); i++) {
		Window *w = ObjectDB::get_instance<Window>(others[i]);
		if (w && w != this && (main || w->owner_id == os_id)) {
			w->_close_os_window();
		}
	}
	if (!main) {
		position = get_position(); // Where it opens again.
		position_set = true;
	}
	while (!surfaces.empty()) {
		_close_surface(surfaces.size() - 1);
	}
	opened = focused = show_pending = mouse_inside = false;
	button_mask = 0;
	captured = ObjectID();
	if (Render::is_available()) {
		// The window it blocked first, or another program's would come to the front.
		if (!main && get_parent_window()) {
			get_parent_window()->_update_blocked();
		}
		if (!main) {
			Render::call("destroy_window", os_id);
		} else if (we_opened) {
			Render::call("close_window");
		}
	}
	we_opened = main = false;
	os_id = owner_id = 0;
}

// Opens or closes the OS window as its visibility and place in the tree ask.
void Window::_sync_subwindow() {
	Window *root = _get_root_window(), *parent = get_parent_window();
	bool wanted = visible && root && root->opened && parent && (parent->opened || !(transient || exclusive));
	if (wanted && !opened) {
		_open_subwindow();
	} else if (!wanted) {
		_close_os_window();
	}
}

void Window::close() {
	if (_get_root_window() == this || !is_inside_tree()) {
		_close_os_window();
	} else {
		set_visible(false);
	}
}

void Window::set_visible(bool p_visible) {
	if (visible == p_visible) {
		return;
	}
	visible = p_visible;
	NodeLock lock(this);
	if (main) {
		show_pending = false;
		if (we_opened && !hidden) {
			_render("show_window", visible);
		}
	} else if (!visible) {
		_close_os_window(); // It opens at the end of a frame.
	}
	if (!visible) {
		_hide_popups();
		_set_hovered(NULL);
	}
	emit_signal("visibility_changed");
}

void Window::popup_centered(const Vector2i &p_size) {
	ERR_FAIL_COND_MSG(!is_inside_tree(), "The window must be inside the tree.");
	if (p_size.x > 0 && p_size.y > 0) {
		set_size(p_size);
	}
	position_set = false;
	if (opened) {
		_place();
		grab_focus();
	}
	set_visible(true);
}

void Window::grab_focus() {
	if (opened && visible && !hidden && !_get_root_window()->hidden && !show_pending) {
		_render("show_window", true);
	}
}

void Window::set_position(const Vector2i &p_position) {
	position = p_position;
	position_set = true;
	if (opened) {
		_place();
	}
}

Vector2i Window::get_position() const {
	Array at = const_cast<Window *>(this)->_render("get_window_position").as_array();
	return at.size() == 2 ? Vector2i(at.get(0).as_int32(), at.get(1).as_int32()) : position;
}

void Window::set_title(const String &p_title) {
	title = p_title;
	if (opened) {
		_render("set_title", title);
	}
}

void Window::set_size(const Vector2i &p_size) {
	ERR_FAIL_COND_MSG(p_size.x <= 0 || p_size.y <= 0, "The size must be positive.");
	if (opened) {
		Variant args[2] = { p_size.x, p_size.y };
		_render("resize_window", args, 2);
		// The system limits it.
		_resized(_render("get_width").as_int32(), _render("get_height").as_int32());
	} else {
		_resized(p_size.x, p_size.y);
	}
}

void Window::_resized(int p_width, int p_height) {
	if (p_width <= 0 || p_height <= 0 || (size.x == p_width && size.y == p_height)) {
		return;
	}
	size = Vector2i(p_width, p_height);
	queue_redraw();
	std::vector<Node *> stack(1, this);
	while (!stack.empty()) {
		Node *n = stack.back();
		stack.pop_back();
		for (int i = 0; i < n->get_child_count(true); i++) {
			Node *child = n->get_child(i, true);
			if (Object::cast_to<Window>(child)) {
				continue;
			}
			Control *c = Object::cast_to<Control>(child);
			if (c && (!c->get_parent_control() || c->is_top_level())) {
				c->_size_changed();
			}
			stack.push_back(child);
		}
	}
	emit_signal("size_changed");
}

void Window::wait_events(int p_msec) {
	if (opened) {
		Render::call("wait_events", p_msec);
	} else {
		os_sleep_msec(p_msec);
	}
}

void Window::_notification(int p_what) {
	Window *root = _get_root_window();
	if (p_what == NOTIFICATION_FRAME_BEGIN) {
		NodeLock lock(this);
		_frame_begin();
	} else if (p_what == NOTIFICATION_FRAME_END) {
		NodeLock lock(this);
		_frame_end();
	} else if (p_what == NOTIFICATION_ENTER_TREE && root && root != this) {
		root->subwindows.push_back(get_instance_id());
	} else if (p_what == NOTIFICATION_EXIT_TREE && root && root != this) {
		_close_os_window();
		root->subwindows.erase(std::remove(root->subwindows.begin(), root->subwindows.end(), get_instance_id()),
				root->subwindows.end());
	}
}

// Events

static int key_from_name(const String &p_name) {
	static const struct {
		const char *name;
		int key;
	} keys[] = { { "escape", KEY_ESCAPE }, { "space", KEY_SPACE }, { "return", KEY_ENTER }, { "enter", KEY_ENTER },
		{ "backspace", KEY_BACKSPACE }, { "tab", KEY_TAB }, { "left", KEY_LEFT }, { "right", KEY_RIGHT }, { "up", KEY_UP },
		{ "down", KEY_DOWN }, { "shift", KEY_SHIFT }, { "ctrl", KEY_CTRL }, { "alt", KEY_ALT }, { "pause", KEY_PAUSE },
		{ "caps lock", KEY_CAPSLOCK }, { "page up", KEY_PAGEUP }, { "page down", KEY_PAGEDOWN }, { "end", KEY_END },
		{ "home", KEY_HOME }, { "insert", KEY_INSERT }, { "delete", KEY_DELETE }, { "[*]", KEY_KP_MULTIPLY },
		{ "[+]", KEY_KP_ADD }, { "[-]", KEY_KP_SUBTRACT }, { "[.]", KEY_KP_PERIOD }, { "[/]", KEY_KP_DIVIDE } };
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		if (p_name == keys[i].name) {
			return keys[i].key;
		}
	}
	if (p_name.size() == 1) {
		char c = p_name[0];
		return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : (unsigned char)c;
	}
	if (p_name.size() >= 2 && p_name[0] == 'f') {
		return KEY_F1 + (int)str_to_int(p_name.substr(1)) - 1;
	}
	return p_name.size() == 3 && p_name[0] == '[' ? KEY_KP_0 + p_name[1] - '0' : 0;
}

static float number(const Dictionary &p_event, const char *p_key) {
	return (float)p_event.get(p_key).as_float();
}

// p_offset is where the OS window it is from is in this one: for a popup's, its position.
void Window::_handle_event(const Dictionary &p_event, const Vector2 &p_offset) {
	String type = p_event.get("type").as_string();
	int mod = p_event.get("mod").as_int32();
	if (type == "window_close") {
		emit_signal("close_requested");
		if (auto_accept_quit) {
			set_visible(false);
		}
	} else if (type == "quit") {
		emit_signal("close_requested");
		if (auto_accept_quit && get_tree()) {
			get_tree()->quit();
		}
	} else if (type == "resize") {
		_resized(p_event.get("width").as_int32(), p_event.get("height").as_int32());
	} else if (type == "expose") {
		queue_redraw();
	} else if (type == "focus_gained") {
		focused = true;
		emit_signal("focus_entered");
	} else if (type == "focus_lost") {
		focused = false;
		_release_buttons();
		_hide_popups(); // As menus do when another window is clicked.
		emit_signal("focus_exited");
	} else if (type == "mouse_leave") {
		mouse_inside = false;
		if (captured.is_null()) {
			_set_hovered(NULL);
		}
	} else if (type == "key_down" || type == "key_up") {
		Ref<InputEventKey> e = memnew(InputEventKey);
		e->set_keycode(key_from_name(p_event.get("key").as_string()));
		e->set_pressed(type == "key_down");
		e->set_echo(p_event.get("repeat").as_bool());
		e->set_modifiers(mod);
		push_input(e);
	} else if (type == "text") {
		std::vector<uint32_t> text;
		utf8_decode(p_event.get("text").as_string(), text);
		for (size_t i = 0; i < text.size(); i++) {
			Ref<InputEventKey> e = memnew(InputEventKey);
			e->set_unicode((int)text[i]);
			e->set_pressed(true);
			push_input(e);
		}
	} else if (type == "mouse_motion") {
		Ref<InputEventMouseMotion> e = memnew(InputEventMouseMotion);
		e->set_position(Vector2(number(p_event, "x"), number(p_event, "y")) + p_offset);
		e->set_relative(Vector2(number(p_event, "dx"), number(p_event, "dy")));
		push_input(e);
	} else if (type == "mouse_down" || type == "mouse_up" || type == "mouse_wheel") {
		Ref<InputEventMouseButton> e = memnew(InputEventMouseButton);
		e->set_position(Vector2(number(p_event, "x"), number(p_event, "y")) + p_offset);
		e->set_modifiers(mod);
		if (type == "mouse_wheel") {
			float dy = number(p_event, "dy");
			e->set_button_index(dy > 0 ? MOUSE_BUTTON_WHEEL_UP : MOUSE_BUTTON_WHEEL_DOWN);
			e->set_factor(fabsf(dy));
			e->set_pressed(true);
		} else {
			int button = p_event.get("button").as_int32();
			e->set_button_index(button == 2 ? MOUSE_BUTTON_MIDDLE : button == 3 ? MOUSE_BUTTON_RIGHT : button);
			e->set_pressed(type == "mouse_down");
		}
		push_input(e);
	}
}

void Window::_frame_begin() {
	if (!opened && !headless) {
		if (!_open()) {
			headless = true;
			if (get_tree()) {
				get_tree()->quit(1);
			}
			return;
		}
	}
	for (int i = 0; opened && i < 1000; i++) {
		Variant e = Render::call("poll_event");
		if (e.get_type() != Variant::DICTIONARY || e.as_dictionary().is_empty()) {
			break;
		}
		Dictionary event = e.as_dictionary();
		int id = event.get("window").as_int32();
		std::vector<ObjectID> windows = _get_windows();
		for (size_t w = 0; w < windows.size(); w++) {
			Window *window = ObjectDB::get_instance<Window>(windows[w]);
			if (!window || !window->opened) {
				continue;
			}
			bool own = window->os_id == id;
			Vector2 offset;
			for (size_t s = 0; !own && s < window->surfaces.size(); s++) {
				if (window->surfaces[s].id == id) {
					own = true;
					offset = window->surfaces[s].rect.position;
				}
			}
			if (!own) {
				continue;
			}
			String type = event.get("type").as_string();
			if (type == "mouse_leave") {
				// Going from the window to its popup, this may come after the popup's first event.
				own = window->mouse_source == id;
			} else if (str_begins_with(type, "mouse_")) {
				window->mouse_source = id;
			} else if (type == "expose") {
				window->queue_redraw();
				own = false;
			} else {
				own = window->os_id == id; // A popup's size is its own doing.
			}
			if (own) {
				NodeLock lock(window);
				window->_handle_event(event, offset);
			}
			break;
		}
	}
}

// The window does not hear of buttons let go of in another one.
void Window::_release_buttons() {
	for (int index = 1; button_mask && index <= 16; index++) {
		if (button_mask & 1 << (index - 1)) {
			Ref<InputEventMouseButton> e = memnew(InputEventMouseButton);
			e->set_position(Vector2(-1e6f, -1e6f));
			e->set_button_index(index);
			push_input(e);
		}
	}
	mouse_inside = false;
	_set_hovered(NULL);
}

Control *Window::_find_in(Node *p_node, const Vector2 &p_point, const Vector2 &p_origin, bool p_as_popup) const {
	CanvasItem *item = Object::cast_to<CanvasItem>(p_node);
	if (item && (!item->visible || (item->top_level && !p_as_popup))) {
		return NULL;
	}
	Control *control = Object::cast_to<Control>(p_node);
	Vector2 origin = control ? p_origin + control->position : p_origin;
	bool inside = control && control->has_point(p_point - origin);
	if (control && control->clip_contents && !inside) {
		return NULL;
	}
	for (int i = p_node->get_child_count(true) - 1; i >= 0; i--) {
		if (Object::cast_to<Window>(p_node->get_child(i, true))) {
			continue;
		}
		Control *found = _find_in(p_node->get_child(i, true), p_point, origin, false);
		if (found) {
			return found;
		}
	}
	return inside && control->mouse_filter != Control::MOUSE_FILTER_IGNORE ? control : NULL;
}

Control *Window::get_control_at(const Vector2 &p_point) const {
	for (size_t i = popups.size(); i-- > 0;) {
		Control *popup = ObjectDB::get_instance<Control>(popups[i]);
		if (popup) {
			Control *found = _find_in(popup, p_point, Vector2(), true);
			if (found) {
				return found;
			}
		}
	}
	return popups.empty() ? _find_in(const_cast<Window *>(this), p_point, Vector2(), false) : NULL;
}

void Window::_set_hovered(Control *p_control) {
	Control *old = get_hovered();
	if (old == p_control) {
		return;
	}
	hovered = p_control ? p_control->get_instance_id() : ObjectID();
	hover_since = SceneTree::get_ticks_msec();
	tooltip_shown = false;
	queue_redraw();
	if (old) {
		old->notification(Control::NOTIFICATION_MOUSE_EXIT);
		old->emit_signal("mouse_exited");
	}
	p_control = get_hovered();
	if (p_control) {
		p_control->notification(Control::NOTIFICATION_MOUSE_ENTER);
		p_control->emit_signal("mouse_entered");
	}
}

void Window::_update_hover() {
	Control *over = mouse_inside ? get_control_at(mouse) : NULL;
	Control *capture = ObjectDB::get_instance<Control>(captured);
	if (capture) {
		over = over == capture ? capture : NULL;
	}
	_set_hovered(over);
	Control *shape = capture ? capture : over;
	int wanted = shape ? shape->get_cursor_shape(mouse - shape->get_global_position()) : 0;
	if (wanted != cursor) {
		cursor = wanted;
		if (opened) {
			_render("set_cursor", cursor);
			int selected = Render::call("get_window").as_int32();
			for (size_t i = 0; i < surfaces.size(); i++) {
				if (Render::call("select_window", surfaces[i].id).as_bool()) {
					Render::call("set_cursor", cursor);
				}
			}
			Render::call("select_window", selected);
		}
	}
}

void Window::_deliver(Control *p_control, const Ref<InputEvent> &p_event) {
	ObjectID id = p_control->get_instance_id();
	p_control->emit_signal("gui_input", p_event);
	if (handled || !ObjectDB::get_instance(id)) {
		return;
	}
	ScriptInstance *script = p_control->get_script_instance();
	if (script && script->has_method("_gui_input")) {
		p_control->call("_gui_input", p_event);
		if (handled || !ObjectDB::get_instance(id)) {
			return;
		}
	}
	p_control->_gui_input(p_event);
}

void Window::_send_mouse(Control *p_control, const Ref<InputEventMouse> &p_event) {
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	bool wheel = button && button->get_button_index() >= MOUSE_BUTTON_WHEEL_UP;
	// The parents it goes on to, in case a handler changes them.
	std::vector<ObjectID> chain;
	for (Node *n = p_control; n && n != this; n = n->get_parent()) {
		Control *c = Object::cast_to<Control>(n);
		if (!c) {
			continue;
		}
		if (c->mouse_filter != Control::MOUSE_FILTER_IGNORE) {
			chain.push_back(c->get_instance_id());
		}
		// The wheel goes up to whatever scrolls.
		if (c->is_top_level() || (c->mouse_filter == Control::MOUSE_FILTER_STOP && !wheel)) {
			break;
		}
	}
	for (size_t i = 0; i < chain.size() && !handled; i++) {
		Control *c = ObjectDB::get_instance<Control>(chain[i]);
		if (c && c->is_inside_tree()) {
			_deliver(c, p_event->localized(c->get_global_position()));
		}
	}
}

void Window::push_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());
	NodeLock lock(this);
	handled = false;
	if (is_blocked()) {
		// A button that was down when the other window opened is still let go of.
		const InputEventMouseButton *b = Object::cast_to<InputEventMouseButton>(p_event.ptr());
		if (!b || b->is_pressed() || !button_mask) {
			return;
		}
	}
	Ref<InputEventKey> key = p_event;
	if (key.is_valid()) {
		_key_input(key);
		return;
	}
	Ref<InputEventMouse> event = p_event;
	if (event.is_null()) {
		return;
	}
	event->set_global_position(event->get_position());
	mouse = event->get_position();
	mouse_inside = true;
	InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(event.ptr());
	if (!button) {
		event->set_button_mask(button_mask);
		_update_hover();
		if (tooltip_shown || get_hovered()) {
			hover_since = tooltip_shown ? hover_since : SceneTree::get_ticks_msec();
			queue_redraw_at(SceneTree::get_ticks_msec() + TOOLTIP_MSEC);
		}
		Control *target = ObjectDB::get_instance<Control>(captured);
		if (!target) {
			target = get_hovered();
		}
		if (target) {
			_send_mouse(target, event);
		}
		if (!handled) {
			emit_signal("window_input", event);
		}
		return;
	}

	int index = button->get_button_index();
	tooltip_shown = false;
	hover_since = SceneTree::get_ticks_msec() + 1e9; // No tooltip until the mouse moves.
	if (index >= MOUSE_BUTTON_WHEEL_UP) {
		last_click_time = NO_CLICK; // What is under the mouse changes.
		Control *target = get_control_at(mouse);
		if (target) {
			_send_mouse(target, event);
		}
		_update_hover();
		if (!handled) {
			emit_signal("window_input", event);
		}
		return;
	}
	int bit = index > 0 ? 1 << (index - 1) : 0;
	if (button->is_pressed()) {
		button_mask |= bit;
		event->set_button_mask(button_mask);
		Control *target = get_control_at(mouse);
		if (!target && !popups.empty()) {
			// A click outside closes the popup, and does nothing else.
			CanvasItem *popup = ObjectDB::get_instance<CanvasItem>(popups.back());
			if (popup) {
				popup->hide();
			}
			_update_hover();
			return;
		}
		double now = SceneTree::get_ticks_msec();
		ObjectID id = target ? target->get_instance_id() : ObjectID();
		if (!button->is_double_click() && last_button == index && last_click == id && now - last_click_time < DOUBLE_CLICK_MSEC &&
				last_click_at.distance_to(mouse) < 5) {
			button->set_double_click(true);
			last_click_time = NO_CLICK;
		} else {
			last_click_time = now;
		}
		last_button = index;
		last_click = id;
		last_click_at = mouse;
		if (target) {
			captured = id;
			// Focus goes to the control or the nearest parent that takes it.
			Control *focusable = target;
			while (focusable && (focusable->focus_mode == Control::FOCUS_NONE || !focusable->can_focus())) {
				focusable = focusable->top_level || focusable->mouse_filter == Control::MOUSE_FILTER_STOP ? NULL
						: focusable->get_parent_control();
			}
			if (focusable) {
				gui_set_focus(focusable);
			} else if (popups.empty()) {
				gui_release_focus();
			}
			emit_signal("gui_mouse_pressed", Variant(ObjectDB::get_instance(id)));
			target = ObjectDB::get_instance<Control>(id);
			if (target) {
				_send_mouse(target, event);
			}
		} else {
			gui_release_focus();
			emit_signal("gui_mouse_pressed", Variant());
		}
	} else {
		button_mask &= ~bit;
		event->set_button_mask(button_mask);
		Control *target = ObjectDB::get_instance<Control>(captured);
		if (!target) {
			target = get_control_at(mouse);
		}
		if (!button_mask) {
			captured = ObjectID();
		}
		if (target) {
			_send_mouse(target, event);
		}
	}
	_update_hover();
	if (!handled) {
		emit_signal("window_input", event);
	}
}

void Window::_key_input(const Ref<InputEventKey> &p_event) {
	std::vector<ObjectID> chain;
	Node *start = gui_get_focus_owner();
	Node *popup = popups.empty() ? NULL : ObjectDB::get_instance<Node>(popups.back());
	if (popup && (!start || !popup->is_ancestor_of(start))) {
		start = popup;
	}
	for (Node *n = start; n && n != this; n = n->get_parent()) {
		Control *c = Object::cast_to<Control>(n);
		if (c) {
			chain.push_back(c->get_instance_id());
			if (c->is_top_level()) {
				break;
			}
		}
	}
	for (size_t i = 0; i < chain.size() && !handled; i++) {
		Control *c = ObjectDB::get_instance<Control>(chain[i]);
		if (c && c->is_inside_tree()) {
			_deliver(c, p_event);
		}
	}
	if (handled) {
		return;
	}
	if (!popups.empty() && p_event->is_action_pressed("ui_cancel")) {
		if (popup) {
			static_cast<Popup *>(popup)->hide();
		}
		handled = true;
		return;
	}
	Control *owner = gui_get_focus_owner();
	Control *next = NULL;
	if (p_event->is_action_pressed("ui_focus_next")) {
		next = find_focus(owner, true);
	} else if (p_event->is_action_pressed("ui_focus_prev")) {
		next = find_focus(owner, false);
	} else if (owner) {
		static const char *const actions[4] = { "ui_left", "ui_up", "ui_right", "ui_down" };
		for (int side = 0; side < 4; side++) {
			if (!p_event->is_action_pressed(actions[side])) {
				continue;
			}
			// The nearest control in that direction, minding sideways distance more.
			std::vector<Control *> list;
			_collect_focusable(popups.empty() ? this : ObjectDB::get_instance<Node>(popups.back()), list);
			Vector2 from = owner->get_global_rect().get_center();
			float best = 1e9f;
			for (size_t i = 0; i < list.size(); i++) {
				Vector2 d = list[i]->get_global_rect().get_center() - from;
				float along = side == 0 ? -d.x : side == 1 ? -d.y : side == 2 ? d.x : d.y;
				float across = fabsf(side % 2 ? d.x : d.y);
				if (list[i] != owner && along > 1 && along + across * 2 < best) {
					best = along + across * 2;
					next = list[i];
				}
			}
		}
	}
	if (next) {
		gui_set_focus(next);
		handled = true;
	} else {
		emit_signal("window_input", p_event);
	}
}

// Focus

void Window::_collect_focusable(Node *p_node, std::vector<Control *> &r_list) const {
	if (!p_node) {
		return;
	}
	CanvasItem *item = Object::cast_to<CanvasItem>(p_node);
	bool popup = !popups.empty() && popups.back() == p_node->get_instance_id();
	if ((item && (!item->visible || (item->top_level && !popup))) || (p_node != this && Object::cast_to<Window>(p_node))) {
		return;
	}
	Control *control = Object::cast_to<Control>(p_node);
	if (control && control->focus_mode == Control::FOCUS_ALL && control->can_focus()) {
		r_list.push_back(control);
	}
	for (int i = 0; i < p_node->get_child_count(true); i++) {
		_collect_focusable(p_node->get_child(i, true), r_list);
	}
}

Control *Window::find_focus(Control *p_from, bool p_next) const {
	std::vector<Control *> list;
	_collect_focusable(popups.empty() ? const_cast<Window *>(this) : ObjectDB::get_instance<Node>(popups.back()), list);
	int count = (int)list.size(), at = p_next ? -1 : count;
	for (int i = 0; i < count; i++) {
		if (list[i] == p_from) {
			at = i;
		}
	}
	return count ? list[(at + (p_next ? 1 : -1) + count) % count] : NULL;
}

Control *Window::gui_get_focus_owner() const {
	return ObjectDB::get_instance<Control>(focus);
}

void Window::gui_set_focus(Control *p_control) {
	Control *old = gui_get_focus_owner();
	if (old == p_control) {
		return;
	}
	focus = p_control ? p_control->get_instance_id() : ObjectID();
	queue_redraw();
	if (old) {
		old->notification(Control::NOTIFICATION_FOCUS_EXIT);
		old->emit_signal("focus_exited");
	}
	p_control = gui_get_focus_owner();
	if (p_control) {
		p_control->notification(Control::NOTIFICATION_FOCUS_ENTER);
		p_control->emit_signal("focus_entered");
		emit_signal("gui_focus_changed", Variant(p_control));
	}
}

void Window::forget(Control *p_control) {
	Control *f = gui_get_focus_owner(), *h = get_hovered(), *c = ObjectDB::get_instance<Control>(captured);
	if (f && (f == p_control || p_control->is_ancestor_of(f))) {
		gui_set_focus(NULL);
	}
	if (h && (h == p_control || p_control->is_ancestor_of(h))) {
		_set_hovered(NULL);
	}
	if (c && (c == p_control || p_control->is_ancestor_of(c))) {
		captured = ObjectID();
	}
	for (size_t i = popups.size(); i-- > 0;) {
		Control *popup = ObjectDB::get_instance<Control>(popups[i]);
		if (!popup || popup == p_control) {
			popups.erase(popups.begin() + i);
		} else if (p_control->is_ancestor_of(popup) && i < popups.size()) {
			popup->hide();
		}
	}
}

void Window::_popup_opened(Popup *p_popup) {
	_popup_closed(p_popup);
	popups.push_back(p_popup->get_instance_id());
	captured = ObjectID();
}

void Window::_popup_closed(Popup *p_popup) {
	for (size_t i = 0; i < popups.size(); i++) {
		if (popups[i] == p_popup->get_instance_id()) {
			popups.erase(popups.begin() + i);
			return;
		}
	}
}

// Drawing

void Window::_theme_changed(Node *p_node) {
	Control *control = Object::cast_to<Control>(p_node);
	if (control) {
		control->minimum_valid = false;
		control->update_minimum_size();
		control->_child_layout_changed();
		control->notification(Control::NOTIFICATION_THEME_CHANGED);
	}
	for (int i = 0; i < p_node->get_child_count(true); i++) {
		if (!Object::cast_to<Window>(p_node->get_child(i, true))) { // It does its own.
			_theme_changed(p_node->get_child(i, true));
		}
	}
}

void Window::update_layout() {
	for (int i = 0; i < 4 && theme_generation != ThemeDB::get_generation(); i++) {
		theme_generation = ThemeDB::get_generation();
		for (size_t s = 0; s < surfaces.size(); s++) {
			surfaces[s].shaped = false;
		}
		_theme_changed(this);
	}
	Control::flush_layout();
}

void Window::_draw_node(Node *p_node, bool p_as_popup) {
	CanvasItem *item = Object::cast_to<CanvasItem>(p_node);
	if ((item && (!item->visible || (item->top_level && !p_as_popup))) || (p_node != this && Object::cast_to<Window>(p_node))) {
		return;
	}
	CanvasState saved = Canvas::get_state();
	if (item) {
		Control *control = Object::cast_to<Control>(item);
		CanvasState &now = Canvas::get_state();
		now.modulate = now.modulate * item->modulate;
		if (control) {
			now.origin += control->position;
			if (control->clip_contents) {
				now.clip = now.clip.intersection(Rect2(now.origin.round(), control->size));
			}
		}
		if (now.clip.has_area() && now.modulate.a > 0) {
			Color children = now.modulate;
			now.modulate = children * item->self_modulate;
			item->_draw();
			item->notification(CanvasItem::NOTIFICATION_DRAW);
			ScriptInstance *script = item->get_script_instance();
			if (script && script->has_method("_draw")) {
				item->call("_draw");
			}
			item->emit_signal("draw");
			Canvas::get_state().modulate = children;
		} else {
			Canvas::set_state(saved);
			return;
		}
	}
	for (int i = 0; i < p_node->get_child_count(true); i++) {
		_draw_node(p_node->get_child(i, true), false);
	}
	Canvas::set_state(saved);
}

// Whether there is a tooltip to show now, and where.
bool Window::_layout_tooltip(Rect2 &r_rect, String &r_text) const {
	Control *control = get_hovered();
	if (!control || button_mask) {
		return false;
	}
	r_text = control->get_tooltip(mouse - control->get_global_position());
	if (r_text.empty() || SceneTree::get_ticks_msec() < hover_since + TOOLTIP_MSEC) {
		return false;
	}
	Ref<StyleBox> panel = control->get_theme_stylebox("panel", "TooltipPanel");
	Ref<Font> font = control->get_theme_font("font", "TooltipLabel");
	int font_size = control->get_theme_font_size("font_size", "TooltipLabel");
	std::vector<String> lines = str_split(r_text, "\n");
	Vector2 content(0, (float)(lines.size() * font->get_height(font_size)));
	for (size_t i = 0; i < lines.size(); i++) {
		content.x = fz_max(content.x, (float)font->get_string_width(lines[i], font_size));
	}
	Rect2 r(mouse + Vector2(12, 20), (content + panel->get_minimum_size()).ceil());
	Rect2 area = get_popup_area(mouse);
	Vector2 limit = area.get_end() - r.size;
	if (r.position.y > limit.y) {
		r.position.y = mouse.y - r.size.y - 4;
	}
	r.position = r.position.min(limit).max(area.position);
	r_rect = r;
	return true;
}

void Window::_draw_tooltip(const Rect2 &p_rect, const String &p_text) {
	Control *control = get_hovered();
	if (!control) {
		return;
	}
	Ref<StyleBox> panel = control->get_theme_stylebox("panel", "TooltipPanel");
	Ref<Font> font = control->get_theme_font("font", "TooltipLabel");
	int font_size = control->get_theme_font_size("font_size", "TooltipLabel");
	std::vector<String> lines = str_split(p_text, "\n");
	panel->draw(p_rect);
	Vector2 at = p_rect.position + panel->get_offset() + Vector2(0, (float)font->get_ascent(font_size));
	for (size_t i = 0; i < lines.size(); i++) {
		Canvas::draw_string(font.ptr(), at, lines[i], font_size, control->get_theme_color("font_color", "TooltipLabel"));
		at.y += font->get_height(font_size);
	}
}

// Popups' own OS windows

Rect2 Window::get_popup_area(const Vector2 &p_near) const {
	if (_has_surfaces()) {
		Vector2i at = get_position();
		Variant args[2] = { at.x + (int)p_near.x, at.y + (int)p_near.y };
		Array r = Render::call("get_screen_rect", args, 2).as_array();
		if (r.size() == 4) {
			return Rect2((float)(r.get(0).as_int32() - at.x), (float)(r.get(1).as_int32() - at.y), (float)r.get(2).as_int32(),
					(float)r.get(3).as_int32());
		}
	}
	return Rect2(Vector2(), Vector2(size));
}

void Window::_hide_popups() {
	while (!popups.empty()) {
		Popup *popup = ObjectDB::get_instance<Popup>(popups.back());
		popups.pop_back();
		if (popup) {
			popup->hide();
		}
	}
}

void Window::_close_surface(size_t p_index) {
	int id = surfaces[p_index].id;
	surfaces.erase(surfaces.begin() + p_index);
	if (mouse_source == id) {
		mouse_source = 0;
		mouse_inside = false;
		if (button_mask) { // Nobody will say when it is let go of.
			button_mask = 0;
			captured = ObjectID();
		}
	}
	if (Render::is_available()) {
		Render::call("destroy_window", id);
	}
}

// Makes surface p_index the one of a popup (or the tooltip), at p_rect.
bool Window::_sync_surface(size_t p_index, ObjectID p_popup, const Rect2 &p_rect, const String &p_text) {
	// Those of popups that closed are in between.
	size_t found = p_index;
	while (found < surfaces.size() && surfaces[found].popup != p_popup) {
		found++;
	}
	if (found < surfaces.size()) {
		while (found-- > p_index) {
			_close_surface(p_index);
		}
	} else {
		bool tooltip = p_popup.is_null();
		Surface s;
		s.popup = p_popup;
		Variant args[5] = { (int)p_rect.size.x, (int)p_rect.size.y, tooltip ? "tooltip" : "popup", 1 | 8 | (tooltip ? 16 : 0), os_id };
		s.id = Render::call("create_window", args, 5).as_int32();
		if (!s.id) {
			ERR_PRINT("Cannot open a window for a popup, so it is drawn inside: " + Render::get_error());
			embed_popups = true;
			queue_redraw();
			return false;
		}
		s.shaped = s.shown = false;
		surfaces.insert(surfaces.begin() + p_index, s);
		cursor = -1; // Sets the new one's.
	}
	Surface &s = surfaces[p_index];
	if (s.rect == p_rect && s.text == p_text) {
		return true;
	}
	Vector2i at = get_position();
	if (Render::call("select_window", s.id).as_bool()) {
		if (s.rect.size != p_rect.size) {
			Variant args[2] = { (int)p_rect.size.x, (int)p_rect.size.y };
			Render::call("resize_window", args, 2);
			s.shaped = false;
		}
		Variant args[2] = { at.x + (int)p_rect.position.x, at.y + (int)p_rect.position.y };
		Render::call("move_window", args, 2);
	}
	s.rect = p_rect;
	s.text = p_text;
	s.dirty = true;
	return true;
}

// Opens, moves and closes the popups' OS windows to match the popups.
void Window::_sync_surfaces() {
	size_t count = 0;
	for (size_t i = 0; _has_surfaces() && i < popups.size(); i++) {
		Control *popup = ObjectDB::get_instance<Control>(popups[i]);
		if (popup && popup->size.x >= 1 && popup->size.y >= 1) {
			count += _sync_surface(count, popups[i], Rect2(popup->position.round(), popup->size.ceil()), String());
		}
	}
	Rect2 rect;
	String text;
	if (_has_surfaces() && _layout_tooltip(rect, text)) {
		// It stays where it came up while the mouse moves on in the control.
		if (tooltip_shown && surfaces.size() > count && surfaces.back().popup.is_null() && surfaces.back().text == text) {
			rect = surfaces.back().rect;
		}
		rect.position = rect.position.round();
		if (_sync_surface(count, ObjectID(), rect, text)) {
			count++;
			tooltip_shown = true;
		}
	}
	while (surfaces.size() > count) {
		_close_surface(surfaces.size() - 1);
	}
}

void Window::_paint_surface(const Surface &p_surface, int p_background) {
	Render::call("clear", p_background);
	Render::call("begin_2d");
	Canvas::begin(p_surface.rect.size);
	Canvas::get_state().origin = -p_surface.rect.position;
	if (p_surface.popup.is_null()) {
		_draw_tooltip(p_surface.rect, p_surface.text);
	} else if (Control *popup = ObjectDB::get_instance<Control>(p_surface.popup)) {
		_draw_node(popup, true);
	}
	Canvas::end();
}

void Window::_draw_surface(size_t p_index) {
	Surface s = surfaces[p_index]; // Drawing may run handlers.
	if (!Render::call("select_window", s.id).as_bool()) {
		return;
	}
	if (!s.shaped) {
		// What the panel leaves clear is not part of the window.
		const int key = 0xff00ff;
		_paint_surface(s, key);
		if (Render::call("select_window", s.id).as_bool()) {
			Render::call("shape_window", key);
		}
	}
	bool show = !s.shown && !hidden && !_get_root_window()->hidden;
	// Again once it is there: some drivers forget what was drawn before.
	for (int i = 0; i < (show ? 2 : 1); i++) {
		_paint_surface(s, _get_background());
		if (!Render::call("select_window", s.id).as_bool()) {
			return;
		}
		Render::call("present");
		if (show && i == 0) {
			Render::call("show_window", true);
		}
	}
	for (size_t i = 0; i < surfaces.size(); i++) {
		if (surfaces[i].id == s.id) {
			surfaces[i].dirty = false;
			surfaces[i].shaped = surfaces[i].shown = true;
		}
	}
}

// The root's: every window's.
void Window::_frame_end() {
	std::vector<ObjectID> windows = _get_windows();
	for (int step = 0; step < 3; step++) {
		for (size_t i = 0; i < windows.size(); i++) {
			Window *w = ObjectDB::get_instance<Window>(windows[i]);
			if (!w || !w->is_inside_tree()) {
				continue;
			}
			NodeLock lock(w);
			if (step == 0 && w != this) {
				w->_sync_subwindow();
			} else if (step == 1) {
				w->update_layout();
			} else if (step == 2 && w->opened) {
				w->_sync_surfaces();
				w->_update_hover();
			}
		}
	}
	if (!opened) {
		return;
	}
	bool all = Canvas::take_dirty();
	double now = SceneTree::get_ticks_msec();
	for (size_t i = 0; i < windows.size(); i++) {
		Window *w = ObjectDB::get_instance<Window>(windows[i]);
		if (!w || !w->opened) {
			continue;
		}
		NodeLock lock(w);
		bool draw = all || w->dirty || w->transparent_bg || (w->redraw_at != 0 && now >= w->redraw_at);
		if (draw) {
			w->dirty = false;
			w->redraw_at = 0;
			if (Render::call("select_window", w->os_id).as_bool()) {
				w->_draw_window();
			}
		}
		for (size_t s = 0; s < w->surfaces.size(); s++) {
			if (draw || w->surfaces[s].dirty) {
				w->_draw_surface(s);
			}
		}
		w->queue_redraw_at(Canvas::take_redraw_at());
		if (w->show_pending && w->opened) {
			w->show_pending = false;
			w->_render("show_window", true);
		}
	}
	// The app's own drawing is in the main window.
	if (opened) {
		Render::call("select_window", os_id);
	}
}

int Window::_get_background() const {
	Ref<Theme> theme = ThemeDB::get_default_theme();
	static StringName name("background_color"), type("Window");
	// What the window is in, then a control that fills it, so a themed widget is on a fitting color.
	for (Node *n = get_parent(); n; n = n->get_parent()) {
		Control *c = Object::cast_to<Control>(n);
		if (c && c->theme.is_valid()) {
			theme = c->theme;
			break;
		}
	}
	for (int i = 0; i < get_child_count(); i++) {
		Control *c = Object::cast_to<Control>(get_child(i));
		if (c && c->theme.is_valid()) {
			theme = c->theme;
		}
	}
	const Variant *v = theme.is_valid() ? theme->find_item(Theme::DATA_TYPE_COLOR, name, type) : NULL;
	Color c = v ? v->as_color() : ThemeDB::get_fallback_theme(theme.is_valid() && theme->is_light())->get_color(name, type);
	return (int)(c.to_rgba32() >> 8);
}

void Window::_draw_window() {
	Vector2 extent(size);
	if (transparent_bg) {
		emit_signal("draw_background");
	} else {
		Render::call("clear", _get_background());
	}
	Render::call("begin_2d");
	Canvas::begin(extent);
	_draw_node(this, false);
	for (size_t i = 0; !_has_surfaces() && i < popups.size(); i++) {
		Control *popup = ObjectDB::get_instance<Control>(popups[i]);
		if (popup) {
			_draw_node(popup, true);
		}
	}
	if (!_has_surfaces()) {
		Rect2 rect;
		String text;
		tooltip_shown = _layout_tooltip(rect, text);
		if (tooltip_shown) {
			_draw_tooltip(rect, text);
		} else if (get_hovered() && !button_mask && SceneTree::get_ticks_msec() < hover_since + TOOLTIP_MSEC) {
			Canvas::queue_redraw_at(hover_since + TOOLTIP_MSEC);
		}
	}
	Canvas::end();
	emit_signal("frame_drawn"); // Before it is shown, while get_pixel() can read it.
	if (opened) {
		Render::call("present");
	}
}

void Window::_bind_methods() {
	UI_BIND(Window, Variant::STRING, title);
	UI_BIND(Window, Variant::VECTOR2I, size);
	UI_BIND(Window, Variant::VECTOR2I, position);
	UI_BIND_BOOL(Window, visible);
	UI_BIND_BOOL(Window, resizable);
	UI_BIND_BOOL(Window, transient);
	UI_BIND_BOOL(Window, exclusive);
	UI_BIND_BOOL(Window, hidden);
	UI_BIND_BOOL(Window, headless);
	UI_BIND_BOOL(Window, transparent_bg);
	UI_BIND_BOOL(Window, auto_accept_quit);
	UI_BIND_BOOL(Window, embed_popups);
	UI_BIND(Window, Variant::STRING, rendering_backend);
	ClassDB::bind_method(D_METHOD("is_open"), &Window::is_open);
	ClassDB::bind_method(D_METHOD("close"), &Window::close);
	ClassDB::bind_method(D_METHOD("show"), &Window::show);
	ClassDB::bind_method(D_METHOD("hide"), &Window::hide);
	ClassDB::bind_method(D_METHOD("popup_centered", "size"), &Window::popup_centered, Vector2i());
	ClassDB::bind_method(D_METHOD("grab_focus"), &Window::grab_focus);
	ClassDB::bind_method(D_METHOD("has_focus"), &Window::has_focus);
	ClassDB::bind_method(D_METHOD("is_blocked"), &Window::is_blocked);
	ClassDB::bind_method(D_METHOD("get_parent_window"), &Window::get_parent_window);
	ClassDB::bind_method(D_METHOD("wait_events", "msec"), &Window::wait_events);
	ClassDB::bind_method(D_METHOD("queue_redraw"), &Window::queue_redraw);
	ClassDB::bind_method(D_METHOD("get_popup_area", "near"), &Window::get_popup_area, Vector2());
	ClassDB::bind_method(D_METHOD("push_input", "event"), &Window::push_input);
	ClassDB::bind_method(D_METHOD("set_input_as_handled"), &Window::set_input_as_handled);
	ClassDB::bind_method(D_METHOD("is_input_handled"), &Window::is_input_handled);
	ClassDB::bind_method(D_METHOD("update_layout"), &Window::update_layout);
	ClassDB::bind_method(D_METHOD("get_control_at", "point"), &Window::get_control_at);
	ClassDB::bind_method(D_METHOD("gui_get_focus_owner"), &Window::gui_get_focus_owner);
	ClassDB::bind_method(D_METHOD("gui_release_focus"), &Window::gui_release_focus);
	ClassDB::bind_method(D_METHOD("get_mouse_position"), &Window::get_mouse_position);
	ADD_SIGNAL(MethodInfo("close_requested"));
	ADD_SIGNAL(MethodInfo("size_changed"));
	ADD_SIGNAL(MethodInfo("visibility_changed"));
	ADD_SIGNAL(MethodInfo("focus_entered"));
	ADD_SIGNAL(MethodInfo("focus_exited"));
	ADD_SIGNAL(MethodInfo("draw_background"));
	ADD_SIGNAL(MethodInfo("frame_drawn"));
	ADD_SIGNAL(MethodInfo("window_input", PropertyInfo(Variant::OBJECT, "event")));
	ADD_SIGNAL(MethodInfo("gui_focus_changed", PropertyInfo(Variant::OBJECT, "node")));
	ADD_SIGNAL(MethodInfo("gui_mouse_pressed", PropertyInfo(Variant::OBJECT, "node"))); // Null outside of every control.
}

// Popup

Popup::Popup() {
	set_visible(false);
	set_top_level(true);
	set_mouse_filter(MOUSE_FILTER_STOP);
}

void Popup::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE && is_visible() && get_window()) {
		get_window()->_popup_opened(this);
	} else if (p_what == NOTIFICATION_RESIZED) {
		_keep_in_window();
	}
}

void Popup::_visibility_changed() {
	Control::_visibility_changed();
	if (!get_window()) {
		return;
	}
	if (is_visible()) {
		get_window()->_popup_opened(this);
		emit_signal("about_to_popup");
	} else {
		get_window()->_popup_closed(this);
		emit_signal("popup_hide");
	}
}

void Popup::_keep_in_window() {
	if (is_visible() && get_window()) {
		Rect2 area = get_window()->get_popup_area(get_position());
		Vector2 at = get_position().min(area.get_end() - get_size()).max(area.position);
		if (at != get_position()) {
			set_position(at);
		}
	}
}

void Popup::popup(const Rect2 &p_rect) {
	ERR_FAIL_COND_MSG(!is_inside_tree(), "The popup must be inside the tree.");
	set_visible(true);
	set_position(p_rect.position);
	set_size(p_rect.size);
	_keep_in_window();
}

void Popup::popup_centered(const Vector2 &p_minimum_size) {
	ERR_FAIL_COND_MSG(!is_inside_tree() || !get_window(), "The popup must be inside the tree.");
	Vector2 s = p_minimum_size.max(get_combined_minimum_size());
	popup(Rect2(((Vector2(get_window()->get_size()) - s) / 2).floor(), s));
}

void Popup::_draw() {
	draw_style_box(get_theme_stylebox("panel"), Rect2(Vector2(), get_size()));
}

Vector2 Popup::_get_minimum_size() const {
	std::vector<Control *> children;
	_get_sortable(children);
	Vector2 min;
	for (size_t i = 0; i < children.size(); i++) {
		min = min.max(children[i]->get_combined_minimum_size());
	}
	return min + get_theme_stylebox("panel")->get_minimum_size();
}

void Popup::_sort_children() {
	std::vector<Control *> children;
	_get_sortable(children);
	Rect2 inner = get_theme_stylebox("panel")->get_inner_rect(Rect2(Vector2(), get_size()));
	for (size_t i = 0; i < children.size(); i++) {
		fit_child_in_rect(children[i], inner);
	}
}

void Popup::_bind_methods() {
	ClassDB::bind_method(D_METHOD("popup", "rect"), &Popup::popup, Rect2());
	ClassDB::bind_method(D_METHOD("popup_centered", "minimum_size"), &Popup::popup_centered, Vector2());
	ADD_SIGNAL(MethodInfo("about_to_popup"));
	ADD_SIGNAL(MethodInfo("popup_hide"));
}
