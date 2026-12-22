// containers.h - the containers of Godot's UI: boxes, grids, margins, scrolling, tabs, splits.
#ifndef FZ_CONTAINERS_H
#define FZ_CONTAINERS_H

#include "control.h"

class HScrollBar;
class VScrollBar;

// Children in a row, or a column. Space left over goes to those with SIZE_EXPAND.
class BoxContainer : public Container {
	FZCLASS(BoxContainer, Container)
	int alignment;
	bool vertical;

protected:
	static void _bind_methods();
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;

public:
	BoxContainer(bool p_vertical = false) :
			alignment(0), vertical(p_vertical) {}
	UI_FIELD(int, alignment, queue_sort())
	UI_FIELD_BOOL(vertical, _child_layout_changed())
};

class HBoxContainer : public BoxContainer {
	FZCLASS(HBoxContainer, BoxContainer)
public:
	HBoxContainer() :
			BoxContainer(false) {}
};

class VBoxContainer : public BoxContainer {
	FZCLASS(VBoxContainer, BoxContainer)
public:
	VBoxContainer() :
			BoxContainer(true) {}
};

class GridContainer : public Container {
	FZCLASS(GridContainer, Container)
	int columns;

	void _measure(std::vector<Control *> &r_children, std::vector<float> &r_widths, std::vector<float> &r_heights) const;

protected:
	static void _bind_methods();
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;

public:
	GridContainer() :
			columns(1) {}
	void set_columns(int p_columns);
	int get_columns() const { return columns; }
};

// Room around its children: the margin_left, margin_top, ... theme constants.
class MarginContainer : public Container {
	FZCLASS(MarginContainer, Container)
	void _get_margins(float r_margins[4]) const;

protected:
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;

public:
	MarginContainer() {}
};

class CenterContainer : public Container {
	FZCLASS(CenterContainer, Container)
protected:
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;

public:
	CenterContainer() {}
};

class PanelContainer : public Container {
	FZCLASS(PanelContainer, Container)
protected:
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();

public:
	PanelContainer() { set_mouse_filter(MOUSE_FILTER_STOP); }
};

// Children in rows (or columns) that wrap.
class FlowContainer : public Container {
	FZCLASS(FlowContainer, Container)
	bool vertical;
	float laid_out; // The extent across the lines at the last sort.

protected:
	static void _bind_methods();
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;

public:
	FlowContainer(bool p_vertical = false) :
			vertical(p_vertical), laid_out(0) {}
	UI_FIELD_BOOL(vertical, _child_layout_changed())
};

class HFlowContainer : public FlowContainer {
	FZCLASS(HFlowContainer, FlowContainer)
public:
	HFlowContainer() :
			FlowContainer(false) {}
};

class VFlowContainer : public FlowContainer {
	FZCLASS(VFlowContainer, FlowContainer)
public:
	VFlowContainer() :
			FlowContainer(true) {}
};

// Two children with a bar between them that can be dragged.
class SplitContainer : public Container {
	FZCLASS(SplitContainer, Container)
	bool vertical, collapsed, dragging, hovering;
	int split_offset, dragger_visibility;
	float drag_from, middle;
	int drag_offset;

	bool _get_pair(Control *&r_first, Control *&r_second) const;
	float _get_separation() const;
	bool _on_dragger(const Vector2 &p_point) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	SplitContainer(bool p_vertical = false);
	UI_FIELD(int, split_offset, queue_sort())
	UI_FIELD_BOOL(collapsed, queue_sort())
	UI_FIELD(int, dragger_visibility, _child_layout_changed())
	UI_FIELD_BOOL(vertical, _child_layout_changed())
	virtual int get_cursor_shape(const Vector2 &p_position) const;
};

class HSplitContainer : public SplitContainer {
	FZCLASS(HSplitContainer, SplitContainer)
public:
	HSplitContainer() :
			SplitContainer(false) {}
};

class VSplitContainer : public SplitContainer {
	FZCLASS(VSplitContainer, SplitContainer)
public:
	VSplitContainer() :
			SplitContainer(true) {}
};

// Shows a part of a child larger than itself.
class ScrollContainer : public Container {
	FZCLASS(ScrollContainer, Container)
	HScrollBar *h_scroll;
	VScrollBar *v_scroll;
	int horizontal_scroll_mode, vertical_scroll_mode;
	bool follow_focus;

	Control *_get_content() const;
	void _scrolled(double p_value);
	void _place_content();
	void _focus_changed(Object *p_control);
	void _update_scroll_connection(bool p_connect);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	enum ScrollMode {
		SCROLL_MODE_DISABLED,
		SCROLL_MODE_AUTO,
		SCROLL_MODE_SHOW_ALWAYS,
		SCROLL_MODE_SHOW_NEVER
	};
	ScrollContainer();
	UI_FIELD(int, horizontal_scroll_mode, _child_layout_changed())
	UI_FIELD(int, vertical_scroll_mode, _child_layout_changed())
	UI_FIELD_BOOL(follow_focus, )
	void set_scroll_horizontal(int p_scroll);
	int get_scroll_horizontal() const;
	void set_scroll_vertical(int p_scroll);
	int get_scroll_vertical() const;
	HScrollBar *get_h_scroll_bar() const { return h_scroll; }
	VScrollBar *get_v_scroll_bar() const { return v_scroll; }
	void ensure_control_visible(Control *p_control);
};

// A row of tabs.
class TabBar : public Control {
	FZCLASS(TabBar, Control)
	struct Tab {
		String title;
		Ref<Texture2D> icon;
		bool disabled, hidden;
		float x, width;
	};
	std::vector<Tab> tabs;
	int current_tab, hover;
	StringName theme_type;

	Ref<StyleBox> _get_style(int p_tab) const;
	void _layout();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _draw();
	virtual Vector2 _get_minimum_size() const;
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	TabBar();
	void set_theme_type(const StringName &p_type) { theme_type = p_type; }
	void add_tab(const String &p_title, const Ref<Texture2D> &p_icon);
	void remove_tab(int p_tab);
	void clear_tabs();
	int get_tab_count() const { return (int)tabs.size(); }
	void set_tab_count(int p_count);
	void set_current_tab(int p_tab);
	int get_current_tab() const { return current_tab; }
	void set_tab_title(int p_tab, const String &p_title);
	String get_tab_title(int p_tab) const;
	void set_tab_icon(int p_tab, const Ref<Texture2D> &p_icon);
	void set_tab_disabled(int p_tab, bool p_disabled);
	bool is_tab_disabled(int p_tab) const;
	void set_tab_hidden(int p_tab, bool p_hidden);
	int get_tab_at(const Vector2 &p_point) const;
};

// Shows one child at a time, with a tab for each named after it.
class TabContainer : public Container {
	FZCLASS(TabContainer, Container)
	TabBar *bar;
	bool tabs_visible, updating;

	void _update_tabs();
	void _tab_changed(int p_tab);
	void _child_renamed();
	Control *_get_page(int p_tab) const;

protected:
	static void _bind_methods();
	virtual void add_child_notify(Node *p_child);
	virtual void remove_child_notify(Node *p_child);
	virtual void move_child_notify(Node *p_child);
	virtual void _child_layout_changed();
	virtual void _sort_children();
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();

public:
	TabContainer();
	void set_current_tab(int p_tab);
	int get_current_tab() const { return bar->get_current_tab(); }
	int get_tab_count() const { return bar->get_tab_count(); }
	Control *get_current_tab_control() const { return _get_page(get_current_tab()); }
	Control *get_tab_control(int p_tab) const { return _get_page(p_tab); }
	void set_tab_title(int p_tab, const String &p_title);
	String get_tab_title(int p_tab) const { return bar->get_tab_title(p_tab); }
	void set_tab_icon(int p_tab, const Ref<Texture2D> &p_icon) { bar->set_tab_icon(p_tab, p_icon); }
	void set_tab_disabled(int p_tab, bool p_disabled) { bar->set_tab_disabled(p_tab, p_disabled); }
	TabBar *get_tab_bar() const { return bar; }
	UI_FIELD_BOOL(tabs_visible, _child_layout_changed())
};

#endif
