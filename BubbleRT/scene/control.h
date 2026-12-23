// control.h - CanvasItem, a node that is drawn, and Control, the base of the UI, as in Godot.
//
// A Control's rectangle comes from its anchors (fractions of its parent's size) and offsets
// (pixels from them), or from the Container it is in. It is never smaller than its minimum
// size. Layout is done once a frame, before drawing: see Control::flush_layout().
#ifndef FZ_CONTROL_H
#define FZ_CONTROL_H

#include "../core/node.h"
#include "canvas.h"
#include "input_event.h"
#include "resources.h"

class Window;

class CanvasItem : public Node {
	FZCLASS(CanvasItem, Node)
	friend class Window;
	friend class Control;
	bool visible;
	bool top_level; // Drawn over the rest, at a position in the window.
	Color modulate, self_modulate;

protected:
	static void _bind_methods();
	void _draw_polygon_bind(const Array &p_points, const Color &p_color);
	void _draw_texture_bind(const Ref<Texture2D> &p_texture, const Vector2 &p_position, const Color &p_modulate);
	void _draw_texture_rect_bind(const Ref<Texture2D> &p_texture, const Rect2 &p_rect, bool p_tile, const Color &p_modulate);
	void _draw_string_bind(const Ref<Font> &p_font, const Vector2 &p_position, const String &p_text, int p_size, const Color &p_color);
	virtual void _visibility_changed();
	void _propagate_visibility();
	// The item's own look, in its coordinates.
	virtual void _draw() {}

public:
	enum {
		NOTIFICATION_DRAW = 30,
		NOTIFICATION_VISIBILITY_CHANGED = 31
	};

	CanvasItem();
	void set_visible(bool p_visible);
	bool is_visible() const { return visible; }
	void show() { set_visible(true); }
	void hide() { set_visible(false); }
	bool is_visible_in_tree() const;
	UI_FIELD(Color, modulate, queue_redraw())
	UI_FIELD(Color, self_modulate, queue_redraw())
	UI_FIELD_BOOL(top_level, queue_redraw())
	void queue_redraw(); // Draws its window again at the next frame.
	Window *get_window() const; // The nearest one above it in the tree, or null.

	// For use while drawing: in the draw signal or NOTIFICATION_DRAW.
	void draw_rect(const Rect2 &p_rect, const Color &p_color, bool p_filled, float p_width);
	void draw_line(const Vector2 &p_from, const Vector2 &p_to, const Color &p_color, float p_width);
	void draw_circle(const Vector2 &p_center, float p_radius, const Color &p_color);
	void draw_style_box(const Ref<StyleBox> &p_style, const Rect2 &p_rect);
};

class Control : public CanvasItem {
	FZCLASS(Control, CanvasItem)
	friend class Window;
	friend class Container;

public:
	enum {
		NOTIFICATION_RESIZED = 40,
		NOTIFICATION_MOUSE_ENTER = 41,
		NOTIFICATION_MOUSE_EXIT = 42,
		NOTIFICATION_FOCUS_ENTER = 43,
		NOTIFICATION_FOCUS_EXIT = 44,
		NOTIFICATION_THEME_CHANGED = 45
	};
	enum LayoutPreset {
		PRESET_TOP_LEFT,
		PRESET_TOP_RIGHT,
		PRESET_BOTTOM_LEFT,
		PRESET_BOTTOM_RIGHT,
		PRESET_CENTER_LEFT,
		PRESET_CENTER_TOP,
		PRESET_CENTER_RIGHT,
		PRESET_CENTER_BOTTOM,
		PRESET_CENTER,
		PRESET_LEFT_WIDE,
		PRESET_TOP_WIDE,
		PRESET_RIGHT_WIDE,
		PRESET_BOTTOM_WIDE,
		PRESET_VCENTER_WIDE,
		PRESET_HCENTER_WIDE,
		PRESET_FULL_RECT
	};
	enum LayoutPresetMode {
		PRESET_MODE_MINSIZE,
		PRESET_MODE_KEEP_WIDTH,
		PRESET_MODE_KEEP_HEIGHT,
		PRESET_MODE_KEEP_SIZE
	};
	enum SizeFlags {
		SIZE_SHRINK_BEGIN = 0,
		SIZE_FILL = 1,
		SIZE_EXPAND = 2,
		SIZE_EXPAND_FILL = 3,
		SIZE_SHRINK_CENTER = 4,
		SIZE_SHRINK_END = 8
	};
	enum MouseFilter {
		MOUSE_FILTER_STOP,
		MOUSE_FILTER_PASS,
		MOUSE_FILTER_IGNORE
	};
	enum FocusMode {
		FOCUS_NONE,
		FOCUS_CLICK,
		FOCUS_ALL
	};
	enum GrowDirection {
		GROW_DIRECTION_BEGIN,
		GROW_DIRECTION_END,
		GROW_DIRECTION_BOTH
	};
	enum CursorShape {
		CURSOR_ARROW,
		CURSOR_IBEAM,
		CURSOR_POINTING_HAND,
		CURSOR_CROSS,
		CURSOR_WAIT,
		CURSOR_BUSY,
		CURSOR_DRAG,
		CURSOR_CAN_DROP,
		CURSOR_FORBIDDEN,
		CURSOR_VSIZE,
		CURSOR_HSIZE,
		CURSOR_BDIAGSIZE,
		CURSOR_FDIAGSIZE,
		CURSOR_MOVE,
		CURSOR_VSPLIT,
		CURSOR_HSPLIT,
		CURSOR_HELP
	};

private:
	float anchor[4], offset[4];
	Vector2 position, size;
	Vector2 custom_minimum_size, minimum_cache, last_minimum;
	bool minimum_valid, minimum_queued;
	int grow_horizontal, grow_vertical;
	int size_flags_horizontal, size_flags_vertical;
	float size_flags_stretch_ratio;
	int mouse_filter, focus_mode, mouse_default_cursor_shape;
	bool clip_contents;
	String tooltip_text;
	Ref<Theme> theme;
	StringName theme_type_variation;
	OrderedHashMap<StringName, Variant> *overrides[Theme::DATA_TYPE_MAX];

	void _size_changed();
	void _children_parent_resized();
	void _theme_changed();
	void _set_theme_bind(const Ref<Theme> &p_theme);
	void _flags_changed();
	bool _get_theme_item(int p_data_type, const StringName &p_name, const StringName &p_type, Variant &r_value) const;
	bool _is_light() const;

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _visibility_changed();
	virtual void remove_child_notify(Node *p_child);
	virtual void move_child_notify(Node *p_child) { queue_redraw(); }
	// The size the content needs, without custom_minimum_size.
	virtual Vector2 _get_minimum_size() const { return Vector2(); }
	virtual void _gui_input(const Ref<InputEvent> &p_event) {}
	virtual void _resized() {}
	// A child's minimum size, flags or visibility changed.
	virtual void _child_layout_changed() {}
	// Sets the rectangle, dropping the anchors, for containers.
	void _set_rect(const Rect2 &p_rect);

public:
	Control();
	virtual ~Control();

	// Layout
	void set_anchor(int p_side, float p_anchor, bool p_keep_offset = false);
	float get_anchor(int p_side) const;
	void set_offset(int p_side, float p_offset);
	float get_offset(int p_side) const;
#define CONTROL_SIDE(m_name, m_side)                                                  \
	void set_anchor_##m_name(float p_anchor) { set_anchor(m_side, p_anchor, true); } \
	float get_anchor_##m_name() const { return anchor[m_side]; }                      \
	void set_offset_##m_name(float p_offset) { set_offset(m_side, p_offset); }        \
	float get_offset_##m_name() const { return offset[m_side]; }
	CONTROL_SIDE(left, SIDE_LEFT)
	CONTROL_SIDE(top, SIDE_TOP)
	CONTROL_SIDE(right, SIDE_RIGHT)
	CONTROL_SIDE(bottom, SIDE_BOTTOM)
#undef CONTROL_SIDE
	void set_anchors_preset(int p_preset, bool p_keep_offsets = false);
	void set_offsets_preset(int p_preset, int p_mode = PRESET_MODE_MINSIZE, int p_margin = 0);
	void set_anchors_and_offsets_preset(int p_preset, int p_mode = PRESET_MODE_MINSIZE, int p_margin = 0);
	void set_grow_direction_preset(int p_preset);

	void set_position(const Vector2 &p_position);
	Vector2 get_position() const { return position; }
	void set_size(const Vector2 &p_size);
	Vector2 get_size() const { return size; }
	void reset_size() { set_size(Vector2()); }
	Vector2 get_global_position() const;
	void set_global_position(const Vector2 &p_position);
	Rect2 get_rect() const { return Rect2(position, size); }
	Rect2 get_global_rect() const { return Rect2(get_global_position(), size); }
	Vector2 get_parent_area_size() const;
	Control *get_parent_control() const { return Object::cast_to<Control>(get_parent()); }

	void set_custom_minimum_size(const Vector2 &p_size);
	Vector2 get_custom_minimum_size() const { return custom_minimum_size; }
	Vector2 get_minimum_size() const { return _get_minimum_size(); }
	Vector2 get_combined_minimum_size() const;
	void update_minimum_size();

	UI_FIELD(int, grow_horizontal, _size_changed())
	UI_FIELD(int, grow_vertical, _size_changed())
	UI_FIELD(int, size_flags_horizontal, _flags_changed())
	UI_FIELD(int, size_flags_vertical, _flags_changed())
	UI_FIELD(float, size_flags_stretch_ratio, _flags_changed())
	UI_FIELD(int, mouse_filter, )
	UI_FIELD(int, focus_mode, )
	UI_FIELD(int, mouse_default_cursor_shape, )
	UI_FIELD_BOOL(clip_contents, queue_redraw())
	UI_FIELD(String, tooltip_text, )

	// Does the pending layout of every control. Windows call it each frame before drawing.
	static void flush_layout();
	// For a control that places its own internal children.
	void _set_rect_internal(const Rect2 &p_rect) { _set_rect(p_rect); }

	// Input
	virtual bool has_point(const Vector2 &p_point) const { return Rect2(Vector2(), size).has_point(p_point); }
	virtual int get_cursor_shape(const Vector2 &p_position) const { return mouse_default_cursor_shape; }
	virtual String get_tooltip(const Vector2 &p_position) const { return tooltip_text; }
	void accept_event();
	// Whether Tab and clicks can focus it, besides its focus_mode.
	virtual bool can_focus() const { return true; }
	void grab_focus();
	void release_focus();
	bool has_focus() const;
	bool is_hovered_by_mouse() const;
	Control *find_next_valid_focus() const;
	Control *find_prev_valid_focus() const;
	Vector2 get_local_mouse_position() const;

	// Theme: overrides, then the themes of this control and its ancestors, then the default.
	// p_type is the class (or theme_type_variation) when empty.
	Ref<Theme> get_theme() const { return theme; }
	void set_theme(const Ref<Theme> &p_theme) { _set_theme_bind(p_theme); }
	UI_FIELD(StringName, theme_type_variation, _theme_changed())
	Color get_theme_color(const StringName &p_name, const StringName &p_type = StringName()) const;
	int get_theme_constant(const StringName &p_name, const StringName &p_type = StringName()) const;
	Ref<Font> get_theme_font(const StringName &p_name = "font", const StringName &p_type = StringName()) const;
	int get_theme_font_size(const StringName &p_name = "font_size", const StringName &p_type = StringName()) const;
	Ref<Texture2D> get_theme_icon(const StringName &p_name, const StringName &p_type = StringName()) const;
	Ref<StyleBox> get_theme_stylebox(const StringName &p_name, const StringName &p_type = StringName()) const;
	// The color of selections and checked boxes.
	Color get_theme_accent() const { return get_theme_color("selection_color", "LineEdit"); }

	void set_theme_override(int p_data_type, const StringName &p_name, const Variant &p_value);
	bool has_theme_override(int p_data_type, const StringName &p_name) const;
	void add_theme_color_override(const StringName &p_name, const Color &p_value) { set_theme_override(Theme::DATA_TYPE_COLOR, p_name, p_value); }
	void add_theme_constant_override(const StringName &p_name, int p_value) { set_theme_override(Theme::DATA_TYPE_CONSTANT, p_name, p_value); }
	void add_theme_font_override(const StringName &p_name, const Ref<Font> &p_value) { set_theme_override(Theme::DATA_TYPE_FONT, p_name, p_value); }
	void add_theme_font_size_override(const StringName &p_name, int p_value) { set_theme_override(Theme::DATA_TYPE_FONT_SIZE, p_name, p_value); }
	void add_theme_icon_override(const StringName &p_name, const Ref<Texture2D> &p_value) { set_theme_override(Theme::DATA_TYPE_ICON, p_name, p_value); }
	void add_theme_stylebox_override(const StringName &p_name, const Ref<StyleBox> &p_value) { set_theme_override(Theme::DATA_TYPE_STYLEBOX, p_name, p_value); }
	void remove_theme_color_override(const StringName &p_name) { set_theme_override(Theme::DATA_TYPE_COLOR, p_name, Variant()); }
	void remove_theme_constant_override(const StringName &p_name) { set_theme_override(Theme::DATA_TYPE_CONSTANT, p_name, Variant()); }
	void remove_theme_font_override(const StringName &p_name) { set_theme_override(Theme::DATA_TYPE_FONT, p_name, Variant()); }
	void remove_theme_font_size_override(const StringName &p_name) { set_theme_override(Theme::DATA_TYPE_FONT_SIZE, p_name, Variant()); }
	void remove_theme_icon_override(const StringName &p_name) { set_theme_override(Theme::DATA_TYPE_ICON, p_name, Variant()); }
	void remove_theme_stylebox_override(const StringName &p_name) { set_theme_override(Theme::DATA_TYPE_STYLEBOX, p_name, Variant()); }
};

// A control that places its children. Subclasses do it in _sort_children().
class Container : public Control {
	FZCLASS(Container, Control)
	friend class Control;
	bool sort_queued;

	void _sort();

protected:
	static void _bind_methods();
	virtual void add_child_notify(Node *p_child);
	virtual void remove_child_notify(Node *p_child);
	virtual void move_child_notify(Node *p_child);
	virtual void _child_layout_changed();
	virtual void _resized() { queue_sort(); }
	virtual void _sort_children() {}
	// The children it places: visible controls that are not top level or internal.
	void _get_sortable(std::vector<Control *> &r_children) const;

public:
	enum {
		NOTIFICATION_PRE_SORT_CHILDREN = 50,
		NOTIFICATION_SORT_CHILDREN = 51
	};

	Container();
	void queue_sort();
	void fit_child_in_rect(Control *p_child, const Rect2 &p_rect);
};

#endif
