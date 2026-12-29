// dock.h - tool windows docked around the main content, as in classic IntelliJ.
//
// A DockContainer has a stripe of buttons along each edge, one for each ToolWindow in it. A click on
// one shows or hides its tool window. Each side has two places, the second one (split) at the far
// end of the stripe, and each place shows one tool window at a time. What is in the container and is
// not a ToolWindow is the center.
//
// A tool window that floats is in a Window of its own, which is a child of the DockContainer.
#ifndef FZ_DOCK_H
#define FZ_DOCK_H

#include "control.h"

class DockContainer;
class PopupMenu;

// A panel with a title, for a DockContainer. It is open while it is visible.
class ToolWindow : public Container {
	FZCLASS(ToolWindow, Container)
	friend class DockContainer;

	ObjectID dock, frame, last_focus;
	String title;
	Ref<Texture2D> icon;
	int dock_side, view_mode, shortcut;
	bool split, available;
	Vector2i float_size, float_position;
	bool float_placed; // Has a float_position.
	int grip; // The side of it that resizes it when it lies over the center, or -1.
	int header_hover, header_pressed;
	PopupMenu *menu;

	enum HeaderPart {
		HEADER_NONE,
		HEADER_TITLE,
		HEADER_OPTIONS,
		HEADER_HIDE
	};

	float _get_header_height() const;
	Rect2 _get_panel_rect() const;
	Rect2 _get_button_rect(int p_part) const;
	int _get_header_part(const Vector2 &p_point) const;
	bool _on_grip(const Vector2 &p_point) const;
	void _changed();
	void _menu_pressed(int p_id);
	void _close_requested();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _visibility_changed();
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	enum ViewMode {
		VIEW_DOCK_PINNED, // Next to the center.
		VIEW_DOCK_UNPINNED, // The same, and hides when something else is used.
		VIEW_UNDOCK, // Over the center, and hides too.
		VIEW_FLOAT, // In a window above the main one.
		VIEW_WINDOW // In a window like any other.
	};

	ToolWindow();
	void set_title(const String &p_title);
	String get_title() const { return title.empty() ? get_name() : title; }
	void set_icon(const Ref<Texture2D> &p_icon);
	Ref<Texture2D> get_icon() const { return icon; }
	void set_dock_side(int p_side);
	int get_dock_side() const { return dock_side; }
	void set_split(bool p_split);
	bool is_split() const { return split; }
	void set_view_mode(int p_mode);
	int get_view_mode() const { return view_mode; }
	// Alt and this digit (Command on macOS) shows and hides it. -1 is none.
	void set_shortcut(int p_digit);
	int get_shortcut() const { return shortcut; }
	// Whether it has a button; without one it is hidden too.
	void set_available(bool p_available);
	bool is_available() const { return available; }
	// Of its window, when it floats.
	void set_float_size(const Vector2i &p_size);
	Vector2i get_float_size() const;
	void set_float_position(const Vector2i &p_position);
	Vector2i get_float_position() const;

	DockContainer *get_dock() const;
	bool is_floating() const { return !frame.is_null(); }
	bool is_active() const; // Has the focus.
	// Shows it and gives it the focus.
	void activate();

	virtual int get_cursor_shape(const Vector2 &p_position) const;
	virtual String get_tooltip(const Vector2 &p_position) const;
};

class DockContainer : public Container {
	FZCLASS(DockContainer, Container)
	friend class ToolWindow;

	std::vector<ObjectID> tools; // In the order of their buttons.
	int side_size[4];
	float side_split[4];
	bool stripes_visible;
	bool busy; // Moving tool windows around by itself.
	std::vector<ObjectID> hidden_tools; // By toggle_tool_windows().
	ObjectID center_focus;
	Control *overlay;
	PopupMenu *menu;
	ObjectID menu_tool;

	// As of the last sort.
	struct StripeButton {
		ObjectID tool;
		Rect2 rect;
	};
	struct Handle {
		int side;
		bool split; // Between the two tool windows of a side.
		Rect2 rect;
	};
	std::vector<StripeButton> buttons;
	std::vector<Handle> handles;
	Rect2 inner; // Inside the stripes.
	Rect2 between; // Between the top and bottom ones, where the left and right ones are.
	Rect2 side_rects[4]; // Of the two places of each side together.

	enum DragKind {
		DRAG_NONE,
		DRAG_PRESS, // On a button or a title, not moved yet.
		DRAG_TOOL,
		DRAG_SIZE,
		DRAG_SPLIT
	};
	int drag, drag_side;
	bool drag_button; // It started on a stripe.
	ObjectID drag_tool;
	Vector2 drag_from, drag_at;
	float drag_size; // Of the side when the drag started; for a split, where on the bar it did.
	ObjectID hovered_button;

	struct Drop {
		int side, index;
		bool split, floating;
	};

	std::vector<ToolWindow *> _get_tools() const;
	bool _has(const ToolWindow *p_tool) const;
	int _get_mode(const ToolWindow *p_tool) const;
	ToolWindow *_get_open(int p_side, bool p_split) const;
	void _get_layer(bool p_docked, ToolWindow *r_tools[4][2]) const;
	Vector2 _get_center_minimum() const;
	float _get_gap() const;
	float _get_stripe_thickness(int p_side) const;
	float _get_button_length(const ToolWindow *p_tool) const;
	void _place_buttons();
	void _place_side(const Rect2 &p_rect, int p_side, ToolWindow *const p_pair[2], bool p_docked);
	void _draw_button(const StripeButton &p_button, bool p_hover);
	void _draw_overlay();

	void _add_tool(ToolWindow *p_tool);
	void _tool_changed(ToolWindow *p_tool);
	void _sync_frame(ToolWindow *p_tool);
	void _sync_frames();
	void _frames_changed();
	void _clean_frames();
	void _layout_edited();

	void _connect_window(bool p_connect);
	void _focus_changed(Object *p_control);
	void _mouse_pressed(Object *p_control);
	void _window_input(const Ref<InputEvent> &p_event);
	void _hide_left(const Control *p_for);
	void _focus_center();
	bool _is_own(const Control *p_control) const;

	ToolWindow *_get_button_at(const Vector2 &p_point) const;
	const Handle *_get_handle_at(const Vector2 &p_point) const;
	void _start_press(ToolWindow *p_tool, const Vector2 &p_at, bool p_button);
	void _start_resize(int p_side, bool p_split, const Vector2 &p_at);
	bool _drag_event(const Ref<InputEventMouse> &p_event, const Vector2 &p_at);
	void _end_drag(bool p_drop);
	bool _find_drop(const Vector2 &p_at, Drop &r_drop) const;
	void _move(ToolWindow *p_tool, int p_side, bool p_split, int p_index);

	static void _fill_menu(PopupMenu *p_menu, const ToolWindow *p_tool);
	void _menu_command(ToolWindow *p_tool, int p_id);
	void _menu_pressed(int p_id);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void add_child_notify(Node *p_child);
	virtual void remove_child_notify(Node *p_child);
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	DockContainer();

#define DOCK_SIDE(m_name, m_side)                                                    \
	void set_##m_name##_size(int p_size) { set_side_size(m_side, p_size); }          \
	int get_##m_name##_size() const { return side_size[m_side]; }                    \
	void set_##m_name##_split(float p_ratio) { set_side_split(m_side, p_ratio); }    \
	float get_##m_name##_split() const { return side_split[m_side]; }
	DOCK_SIDE(left, SIDE_LEFT)
	DOCK_SIDE(top, SIDE_TOP)
	DOCK_SIDE(right, SIDE_RIGHT)
	DOCK_SIDE(bottom, SIDE_BOTTOM)
#undef DOCK_SIDE
	// How far the tool windows of a side go in, and the first one's share of it.
	void set_side_size(int p_side, int p_size);
	void set_side_split(int p_side, float p_ratio);
	UI_FIELD_BOOL(stripes_visible, _child_layout_changed())

	Array get_tool_windows() const;
	// The one that is open in a place, or null.
	ToolWindow *get_open_tool_window(int p_side, bool p_split) const;
	// p_index is among those with the same side and split; -1 is the end.
	void move_tool_window(ToolWindow *p_tool, int p_side, bool p_split, int p_index);
	// Hides those that are docked, or shows the ones it hid.
	void toggle_tool_windows();
	// Where everything is, by the names of the tool windows. It can be written as JSON.
	Dictionary save_layout() const;
	void load_layout(const Dictionary &p_layout);

	virtual int get_cursor_shape(const Vector2 &p_position) const;
	virtual String get_tooltip(const Vector2 &p_position) const;
};

#endif
