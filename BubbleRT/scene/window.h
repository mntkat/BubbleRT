// window.h - Window, an OS window and the controls in it.
//
// The root of a SceneTree is one: it opens at the tree's first frame through the Renderer
// extension, hands input to the controls and draws them. A Window anywhere below it is another
// OS window on the same device, open while it is visible; closing the root's closes them all.
// Popups and tooltips have a small OS window each, so they can go past the edge of the window they
// are for. That is only for show: to the controls they are in their window's coordinates, and the
// mouse and keyboard work as if they were drawn in it, which is what embed_popups does.
#ifndef FZ_WINDOW_H
#define FZ_WINDOW_H

#include "control.h"

class Popup;

class Window : public Node {
	FZCLASS(Window, Node)
	String title;
	Vector2i size, position;
	bool resizable, hidden, headless, transparent_bg, auto_accept_quit, opened, we_opened, tooltip_shown, handled;
	bool visible, transient, exclusive;
	bool position_set; // Else it opens over the window it is in.
	bool main; // Opened as the tree's root.
	bool focused, show_pending;
	int os_id, owner_id; // The Renderer's.
	String rendering_backend;
	std::vector<ObjectID> subwindows; // Of the root: every other window in the tree, parents first.
	// The OS window of an open popup, or of the tooltip.
	struct Surface {
		ObjectID popup; // Null for the tooltip.
		int id; // The Renderer's.
		Rect2 rect; // In this window's coordinates.
		String text;
		bool dirty, shaped, shown;
	};
	std::vector<Surface> surfaces;
	int mouse_source; // The Renderer window the mouse was last in.
	bool embed_popups, dirty;
	double redraw_at;
	int theme_generation, cursor, button_mask, last_button;
	ObjectID focus, hovered, captured, last_click;
	std::vector<ObjectID> popups;
	Vector2 mouse, last_click_at;
	double hover_since, last_click_time;
	bool mouse_inside;

	bool _open();
	void _open_subwindow();
	void _close_os_window();
	void _sync_subwindow();
	Window *_get_root_window() const;
	std::vector<ObjectID> _get_windows() const;
	bool _is_active() const;
	void _update_blocked();
	void _exclusive_changed();
	void _release_buttons();
	Variant _render(const char *p_method, const Variant *p_args = NULL, int p_argcount = 0);
	Variant _render(const char *p_method, const Variant &p_arg) { return _render(p_method, &p_arg, 1); }
	void _place();
	void _draw_window();
	void _frame_begin();
	void _frame_end();
	void _resized(int p_width, int p_height);
	void _draw_node(Node *p_node, bool p_as_popup);
	bool _layout_tooltip(Rect2 &r_rect, String &r_text) const;
	void _draw_tooltip(const Rect2 &p_rect, const String &p_text);
	bool _has_surfaces() const { return opened && !embed_popups; }
	void _hide_popups();
	void _sync_surfaces();
	bool _sync_surface(size_t p_index, ObjectID p_popup, const Rect2 &p_rect, const String &p_text);
	void _close_surface(size_t p_index);
	void _draw_surface(size_t p_index);
	void _paint_surface(const Surface &p_surface, int p_background);
	int _get_background() const;
	Control *_find_in(Node *p_node, const Vector2 &p_point, const Vector2 &p_origin, bool p_as_popup) const;
	void _set_hovered(Control *p_control);
	void _update_hover();
	void _send_mouse(Control *p_control, const Ref<InputEventMouse> &p_event);
	void _deliver(Control *p_control, const Ref<InputEvent> &p_event);
	void _key_input(const Ref<InputEventKey> &p_event);
	void _collect_focusable(Node *p_node, std::vector<Control *> &r_list) const;
	void _theme_changed(Node *p_node);
	void _handle_event(const Dictionary &p_event, const Vector2 &p_offset);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	Window();
	virtual ~Window();

	void set_title(const String &p_title);
	String get_title() const { return title; }
	// Of the controls' area. Before the window opens this is the size it will have.
	void set_size(const Vector2i &p_size);
	Vector2i get_size() const { return size; }
	// Of the top-left corner of the controls' area, on the screen.
	void set_position(const Vector2i &p_position);
	Vector2i get_position() const;
	void set_visible(bool p_visible);
	bool is_visible() const { return visible; }
	void show() { set_visible(true); }
	void hide() { set_visible(false); }
	// Shows it in the middle of the window it is in, with a new size if one is given.
	void popup_centered(const Vector2i &p_size);
	void grab_focus();
	bool has_focus() const { return focused; }
	Window *get_parent_window() const;
	// These count when the window opens.
	UI_FIELD_BOOL(resizable, )
	UI_FIELD_BOOL(transient, ) // Stays above the window it is in, and is only open while that is.
	UI_FIELD_BOOL(exclusive, _exclusive_changed()) // Transient, and the window it is in gets no input.
	bool is_blocked() const; // By an exclusive window.
	UI_FIELD_BOOL(hidden, ) // Open, but not shown: for tests and screenshots.
	UI_FIELD_BOOL(headless, ) // Never opened; layout and push_input() work.
	UI_FIELD_BOOL(transparent_bg, ) // Not cleared; draw in the draw_background signal.
	UI_FIELD_BOOL(auto_accept_quit, )
	UI_FIELD_BOOL(embed_popups, queue_redraw()) // Draws popups and tooltips in the window itself.
	UI_FIELD(String, rendering_backend, )
	bool is_open() const { return opened; }
	// Hides a window; the root's opens again at the next frame.
	void close();
	void wait_events(int p_msec);

	// Drawn again at the next frame, or at a time (SceneTree::get_ticks_msec()).
	void queue_redraw() { dirty = true; }
	void queue_redraw_at(double p_msec);
	// Where popups may be, in this window's coordinates: the screen, or the window for embedded ones.
	Rect2 get_popup_area(const Vector2 &p_near) const;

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
// is its content's. Unlike Godot's it is a Control, though it may go past the window's edge.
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
	// At a rectangle in the window's coordinates; its size is at least the content's.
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
