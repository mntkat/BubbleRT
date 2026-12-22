// widgets.h - panels, labels, pictures, buttons, menus and lists.
#ifndef FZ_WIDGETS_H
#define FZ_WIDGETS_H

#include "control.h"
#include "window.h"

class VScrollBar;

class Panel : public Control {
	FZCLASS(Panel, Control)
protected:
	virtual void _draw() { get_theme_stylebox("panel")->draw(Rect2(Vector2(), get_size())); }

public:
	Panel() {}
};

class ColorRect : public Control {
	FZCLASS(ColorRect, Control)
	Color color;

protected:
	static void _bind_methods();
	virtual void _draw() { Canvas::fill_rect(Rect2(Vector2(), get_size()), color); }

public:
	ColorRect() :
			color(1, 1, 1, 1) {}
	UI_FIELD(Color, color, queue_redraw())
};

class TextureRect : public Control {
	FZCLASS(TextureRect, Control)
	Ref<Texture2D> texture;
	int expand_mode, stretch_mode;

protected:
	static void _bind_methods();
	virtual void _draw();
	virtual Vector2 _get_minimum_size() const;

public:
	TextureRect() :
			expand_mode(0), stretch_mode(0) { set_mouse_filter(MOUSE_FILTER_PASS); }
	UI_FIELD(Ref<Texture2D>, texture, update_minimum_size())
	UI_FIELD(int, expand_mode, update_minimum_size())
	UI_FIELD(int, stretch_mode, queue_redraw())
};

class Label : public Control {
	FZCLASS(Label, Control)
	String text;
	int horizontal_alignment, vertical_alignment, autowrap_mode, text_overrun_behavior;
	bool clip_text, uppercase;
	std::vector<String> lines;
	float lines_width;
	int lines_font_size;
	bool lines_valid;

	void _update_lines();
	void _text_changed();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _draw();
	virtual Vector2 _get_minimum_size() const;
	virtual void _resized();

public:
	Label();
	UI_FIELD(String, text, _text_changed())
	UI_FIELD(int, horizontal_alignment, queue_redraw())
	UI_FIELD(int, vertical_alignment, queue_redraw())
	UI_FIELD(int, autowrap_mode, _text_changed())
	UI_FIELD(int, text_overrun_behavior, _text_changed())
	UI_FIELD_BOOL(clip_text, _text_changed())
	UI_FIELD_BOOL(uppercase, _text_changed())
	int get_line_count() const { return (int)lines.size(); }
};

class Separator : public Control {
	FZCLASS(Separator, Control)
protected:
	virtual void _draw() { get_theme_stylebox("separator")->draw(Rect2(Vector2(), get_size())); }
	virtual Vector2 _get_minimum_size() const;

public:
	Separator() { set_mouse_filter(MOUSE_FILTER_PASS); }
};
class HSeparator : public Separator {
	FZCLASS(HSeparator, Separator)
public:
	HSeparator() {}
};
class VSeparator : public Separator {
	FZCLASS(VSeparator, Separator)
public:
	VSeparator() {}
};

class BaseButton;

// Toggle buttons of which one at a time is pressed.
class ButtonGroup : public Resource {
	FZCLASS(ButtonGroup, Resource)
	friend class BaseButton;
	std::vector<ObjectID> buttons;
	bool allow_unpress;

protected:
	static void _bind_methods();

public:
	ButtonGroup() :
			allow_unpress(false) {}
	UI_FIELD_BOOL(allow_unpress, )
	BaseButton *get_pressed_button() const;
	Array get_buttons() const;
};

class BaseButton : public Control {
	FZCLASS(BaseButton, Control)
	bool disabled, toggle_mode, button_pressed;
	bool pressing, inside; // A press going on, and whether the mouse is still over the button.
	int action_mode;
	Ref<ButtonGroup> button_group;

	void _activate();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _gui_input(const Ref<InputEvent> &p_event);
	// For subclasses to act on a click before the pressed signal.
	virtual void _pressed() {}

public:
	enum DrawMode {
		DRAW_NORMAL,
		DRAW_PRESSED,
		DRAW_HOVER,
		DRAW_DISABLED,
		DRAW_HOVER_PRESSED
	};
	BaseButton();
	virtual ~BaseButton();
	void set_disabled(bool p_disabled);
	bool is_disabled() const { return disabled; }
	UI_FIELD_BOOL(toggle_mode, queue_redraw())
	void set_button_pressed(bool p_pressed);
	void set_pressed_no_signal(bool p_pressed);
	bool is_button_pressed() const { return button_pressed; }
	UI_FIELD(int, action_mode, )
	void set_button_group(const Ref<ButtonGroup> &p_group);
	Ref<ButtonGroup> get_button_group() const { return button_group; }
	int get_draw_mode() const;
	virtual bool can_focus() const { return !disabled; }
};

class Button : public BaseButton {
	FZCLASS(Button, BaseButton)
	String text;
	Ref<Texture2D> icon;
	int alignment;
	bool flat, clip_text;

protected:
	static void _bind_methods();
	virtual void _draw();
	virtual Vector2 _get_minimum_size() const;
	Ref<StyleBox> _get_style() const;
	Color _get_font_color() const;
	// Room for a check box or an arrow, before and after the text.
	virtual float _get_left_room() const { return 0; }
	virtual float _get_right_room() const { return 0; }
	virtual float _get_extra_height() const { return 0; }

public:
	Button() :
			alignment(1), flat(false), clip_text(false) {}
	UI_FIELD(String, text, update_minimum_size())
	UI_FIELD(Ref<Texture2D>, icon, update_minimum_size())
	UI_FIELD(int, alignment, queue_redraw())
	UI_FIELD_BOOL(flat, queue_redraw())
	UI_FIELD_BOOL(clip_text, update_minimum_size())
};

// A tick box; round when it is in a ButtonGroup.
class CheckBox : public Button {
	FZCLASS(CheckBox, Button)
	Ref<Texture2D> _get_box(bool p_on) const;

protected:
	virtual void _draw();
	virtual float _get_left_room() const;
	virtual float _get_extra_height() const;

public:
	CheckBox();
};

// An on and off switch.
class CheckButton : public Button {
	FZCLASS(CheckButton, Button)
	Ref<Texture2D> _get_switch(bool p_on) const;

protected:
	virtual void _draw();
	virtual float _get_right_room() const;
	virtual float _get_extra_height() const;

public:
	CheckButton();
};

class PopupMenu : public Popup {
	FZCLASS(PopupMenu, Popup)
	struct Item {
		String text, tooltip;
		Ref<Texture2D> icon;
		Variant metadata;
		int id, check; // 0 none, 1 a check box, 2 a radio button.
		bool checked, disabled, separator;
	};
	std::vector<Item> items;
	int hover;

	float _get_row_height() const;
	float _get_left_room() const;
	int _add(const String &p_text, int p_id);
	void _activate(int p_index);
	int _get_item_at(const Vector2 &p_point) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _draw();
	virtual Vector2 _get_minimum_size() const;
	virtual void _sort_children() {}
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	PopupMenu() :
			hover(-1) {}
	void add_item(const String &p_label, int p_id) { _add(p_label, p_id); }
	void add_icon_item(const Ref<Texture2D> &p_icon, const String &p_label, int p_id);
	void add_check_item(const String &p_label, int p_id);
	void add_radio_check_item(const String &p_label, int p_id);
	void add_separator(const String &p_label, int p_id);
	void remove_item(int p_index);
	void clear();
	int get_item_count() const { return (int)items.size(); }
	int get_item_index(int p_id) const;
	void set_hovered_item(int p_index);
#define POPUP_ITEM(m_type, m_name, m_field, m_getter)          \
	void set_item_##m_name(int p_index, const m_type &p_value) { \
		ERR_FAIL_INDEX(p_index, (int)items.size());              \
		items[p_index].m_field = p_value;                        \
		update_minimum_size();                                   \
	}                                                            \
	m_type m_getter(int p_index) const {                         \
		ERR_FAIL_INDEX_V(p_index, (int)items.size(), m_type());  \
		return items[p_index].m_field;                           \
	}
	POPUP_ITEM(String, text, text, get_item_text)
	POPUP_ITEM(String, tooltip, tooltip, get_item_tooltip)
	POPUP_ITEM(Ref<Texture2D>, icon, icon, get_item_icon)
	POPUP_ITEM(Variant, metadata, metadata, get_item_metadata)
	POPUP_ITEM(int, id, id, get_item_id)
	POPUP_ITEM(bool, checked, checked, is_item_checked)
	POPUP_ITEM(bool, disabled, disabled, is_item_disabled)
#undef POPUP_ITEM
	bool is_item_separator(int p_index) const;
	virtual String get_tooltip(const Vector2 &p_position) const;
};

// A button that opens a menu under it.
class MenuButton : public Button {
	FZCLASS(MenuButton, Button)
	PopupMenu *menu;

	void _menu_closed();

protected:
	static void _bind_methods();
	virtual void _pressed() { show_popup(); }

public:
	MenuButton();
	PopupMenu *get_popup() const { return menu; }
	void show_popup();
};

// A button that shows one of its items and opens the list of them.
class OptionButton : public Button {
	FZCLASS(OptionButton, Button)
	PopupMenu *menu;
	int selected;

	void _menu_closed();
	void _index_pressed(int p_index);

protected:
	static void _bind_methods();
	virtual void _pressed();
	virtual void _draw();
	virtual Vector2 _get_minimum_size() const;
	virtual float _get_right_room() const;

public:
	OptionButton();
	PopupMenu *get_popup() const { return menu; }
	void add_item(const String &p_label, int p_id);
	void add_icon_item(const Ref<Texture2D> &p_icon, const String &p_label, int p_id);
	void add_separator(const String &p_text) { menu->add_separator(p_text, -1); }
	void remove_item(int p_index);
	void clear();
	int get_item_count() const { return menu->get_item_count(); }
	void select(int p_index);
	void set_selected(int p_index) { select(p_index); }
	int get_selected() const { return selected; }
	int get_selected_id() const { return selected < 0 ? -1 : menu->get_item_id(selected); }
	Variant get_selected_metadata() const { return selected < 0 ? Variant() : menu->get_item_metadata(selected); }
	void set_item_text(int p_index, const String &p_text);
	String get_item_text(int p_index) const { return menu->get_item_text(p_index); }
	void set_item_metadata(int p_index, const Variant &p_value) { menu->set_item_metadata(p_index, p_value); }
	Variant get_item_metadata(int p_index) const { return menu->get_item_metadata(p_index); }
	void set_item_disabled(int p_index, bool p_disabled) { menu->set_item_disabled(p_index, p_disabled); }
	// Called when BXML has filled the menu.
	void _items_added();
};

class ItemList : public Control {
	FZCLASS(ItemList, Control)
	struct Item {
		String text, tooltip;
		Ref<Texture2D> icon;
		Variant metadata;
		bool selected, disabled;
	};
	std::vector<Item> items;
	int select_mode, hover, current;
	VScrollBar *v_scroll;

	float _get_row_height() const;
	void _update_scroll();
	void _click(int p_index, bool p_ctrl, bool p_shift);
	void _scrolled(double p_value) { queue_redraw(); }

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _draw();
	virtual Vector2 _get_minimum_size() const;
	virtual void _resized() { _update_scroll(); }
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	enum SelectMode {
		SELECT_SINGLE,
		SELECT_MULTI
	};
	ItemList();
	int add_item(const String &p_text, const Ref<Texture2D> &p_icon);
	void remove_item(int p_index);
	void clear();
	int get_item_count() const { return (int)items.size(); }
	UI_FIELD(int, select_mode, )
	void select(int p_index, bool p_single = true);
	void deselect(int p_index);
	void deselect_all();
	bool is_selected(int p_index) const;
	Array get_selected_items() const;
	int get_item_at_position(const Vector2 &p_position) const;
	void ensure_current_is_visible();
#define LIST_ITEM(m_type, m_name, m_getter)                      \
	void set_item_##m_name(int p_index, const m_type &p_value) { \
		ERR_FAIL_INDEX(p_index, (int)items.size());              \
		items[p_index].m_name = p_value;                         \
		_update_scroll();                                        \
		queue_redraw();                                          \
	}                                                            \
	m_type m_getter(int p_index) const {                         \
		ERR_FAIL_INDEX_V(p_index, (int)items.size(), m_type());  \
		return items[p_index].m_name;                            \
	}
	LIST_ITEM(String, text, get_item_text)
	LIST_ITEM(String, tooltip, get_item_tooltip)
	LIST_ITEM(Ref<Texture2D>, icon, get_item_icon)
	LIST_ITEM(Variant, metadata, get_item_metadata)
	LIST_ITEM(bool, disabled, is_item_disabled)
#undef LIST_ITEM
	virtual String get_tooltip(const Vector2 &p_position) const;
};

#endif
