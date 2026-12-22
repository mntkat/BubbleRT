// window.h - Window, the root of a SceneTree: the OS window its controls are in.
//
// It opens at the tree's first frame through the Renderer extension, hands input to the
// controls and draws them. There is one window; popups and tooltips are drawn inside it.
#ifndef FZ_WINDOW_H
#define FZ_WINDOW_H

#include "control.h"

class Popup;

class Window : public Node {
	FZCLASS(Window, Node)
	String title;
	Vector2i size;
	bool resizable, hidden, headless, transparent_bg, auto_accept_quit, opened, we_opened, tooltip_shown, handled;
	String rendering_backend;
	int theme_generation, cursor, button_mask, last_button;
	ObjectID focus, hovered, captured, last_click;
	std::vector<ObjectID> popups;
	Vector2 mouse, last_click_at;
	double hover_since, last_click_time;
	bool mouse_inside;

	bool _open();
	void _frame_begin();
	void _frame_end();
	void _resized(int p_width, int p_height);
	void _draw_node(Node *p_node, bool p_as_popup);
	void _draw_tooltip();
	Control *_find_in(Node *p_node, const Vector2 &p_point, const Vector2 &p_origin, bool p_as_popup) const;
	void _set_hovered(Control *p_control);
	void _update_hover();
	void _send_mouse(Control *p_control, const Ref<InputEventMouse> &p_event);
	void _deliver(Control *p_control, const Ref<InputEvent> &p_event);
	void _key_input(const Ref<InputEventKey> &p_event);
	void _collect_focusable(Node *p_node, std::vector<Control *> &r_list) const;
	void _theme_changed(Node *p_node);
	void _handle_event(const Dictionary &p_event);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	Window();
	virtual ~Window();

	void set_title(const String &p_title);
	String get_title() const { return title; }
	// Before the window opens this is the size it will have.
	void set_size(const Vector2i &p_size);
	Vector2i get_size() const { return size; }
	UI_FIELD_BOOL(resizable, )
	UI_FIELD_BOOL(hidden, ) // Open, but not shown: for tests and screenshots.
	UI_FIELD_BOOL(headless, ) // Never opened; layout and push_input() work.
	UI_FIELD_BOOL(transparent_bg, ) // Not cleared; draw in the draw_background signal.
	UI_FIELD_BOOL(auto_accept_quit, )
	UI_FIELD(String, rendering_backend, )
	bool is_open() const { return opened; }
	void close();
	void wait_events(int p_msec);

	// Sends an event through the controls, with its position in the window.
	void push_input(const Ref<InputEvent> &p_event);
	void set_input_as_handled() { handled = true; }
	bool is_input_handled() const { return handled; }
	// Does the pending layout now rather than before the next drawing.
	void update_layout();
	Control *get_control_at(const Vector2 &p_point) const;
	Control *gui_get_focus_owner() const;
	void gui_set_focus(Control *p_control);
	void gui_release_focus() { gui_set_focus(NULL); }
	Control *find_focus(Control *p_from, bool p_next) const;
	Control *get_hovered() const { return ObjectDB::get_instance<Control>(hovered); }
	Vector2 get_mouse_position() const { return mouse; }
	// Takes a control that is going away out of everything that remembers it.
	void forget(Control *p_control);

	void _popup_opened(Popup *p_popup);
	void _popup_closed(Popup *p_popup);
};

// A panel over the rest of the window that closes when something else is clicked. Its size
// is its content's. Unlike Godot's it is a Control, not a window of its own.
class Popup : public Container {
	FZCLASS(Popup, Container)

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _visibility_changed();
	virtual void _draw();
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;

public:
	Popup();
	// At a rectangle in the window; its size is at least the content's.
	void popup(const Rect2 &p_rect);
	void popup_centered(const Vector2 &p_minimum_size);
	void _keep_in_window();
};

// A Popup with a panel, for any content.
class PopupPanel : public Popup {
	FZCLASS(PopupPanel, Popup)
public:
	PopupPanel() {}
};

#endif
