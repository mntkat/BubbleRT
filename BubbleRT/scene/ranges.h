// ranges.h - controls with a number: scroll bars, sliders, progress bars and spin boxes.
#ifndef FZ_RANGES_H
#define FZ_RANGES_H

#include "control.h"

class LineEdit;

class Range : public Control {
	FZCLASS(Range, Control)
	double value, min, max, step, page;
	bool rounded, allow_greater, allow_lesser;

	double _limit(double p_value) const;

protected:
	static void _bind_methods();
	virtual void _value_changed() {}

public:
	Range() :
			value(0), min(0), max(100), step(0.01), page(0), rounded(false), allow_greater(false), allow_lesser(false) {}
	void set_value(double p_value);
	void set_value_no_signal(double p_value);
	double get_value() const { return value; }
	void set_min(double p_min);
	double get_min() const { return min; }
	void set_max(double p_max);
	double get_max() const { return max; }
	void set_step(double p_step);
	double get_step() const { return step; }
	void set_page(double p_page);
	double get_page() const { return page; }
	// From 0 to 1 between min and max.
	void set_as_ratio(double p_ratio) { set_value(min + (max - page - min) * p_ratio); }
	double get_as_ratio() const;
	UI_FIELD_BOOL(rounded, set_value(value))
	UI_FIELD_BOOL(allow_greater, set_value(value))
	UI_FIELD_BOOL(allow_lesser, set_value(value))
};

class ScrollBar : public Range {
	FZCLASS(ScrollBar, Range)
	bool vertical, dragging, over_grabber;
	float drag_at;
	double drag_value;

	Rect2 _get_grabber() const;

protected:
	void _notification(int p_what);
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	ScrollBar(bool p_vertical = false);
};

class HScrollBar : public ScrollBar {
	FZCLASS(HScrollBar, ScrollBar)
public:
	HScrollBar() :
			ScrollBar(false) {}
};

class VScrollBar : public ScrollBar {
	FZCLASS(VScrollBar, ScrollBar)
public:
	VScrollBar() :
			ScrollBar(true) {}
};

class Slider : public Range {
	FZCLASS(Slider, Range)
	bool vertical, dragging, hovering, editable;
	double drag_value;

	Ref<Texture2D> _get_grabber() const;
	void _drag_to(const Vector2 &p_position);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();
	virtual void _gui_input(const Ref<InputEvent> &p_event);

public:
	Slider(bool p_vertical = false);
	UI_FIELD_BOOL(editable, queue_redraw())
};

class HSlider : public Slider {
	FZCLASS(HSlider, Slider)
public:
	HSlider() :
			Slider(false) {}
};

class VSlider : public Slider {
	FZCLASS(VSlider, Slider)
public:
	VSlider() :
			Slider(true) {}
};

class ProgressBar : public Range {
	FZCLASS(ProgressBar, Range)
	bool show_percentage;

protected:
	static void _bind_methods();
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw();

public:
	ProgressBar() :
			show_percentage(true) { set_mouse_filter(MOUSE_FILTER_PASS); }
	UI_FIELD_BOOL(show_percentage, update_minimum_size())
};

class SpinBox : public Range {
	FZCLASS(SpinBox, Range)
	LineEdit *edit;
	String prefix, suffix;
	bool dragging;
	float drag_y;
	double drag_value;

	void _update_text();
	void _text_submitted(const String &p_text);
	void _focus_exited();
	void _focus_entered();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual Vector2 _get_minimum_size() const;
	virtual void _resized();
	virtual void _draw();
	virtual void _gui_input(const Ref<InputEvent> &p_event);
	virtual void _value_changed() { _update_text(); }

public:
	SpinBox();
	UI_FIELD(String, prefix, _update_text())
	UI_FIELD(String, suffix, _update_text())
	void set_editable(bool p_editable);
	bool is_editable() const;
	LineEdit *get_line_edit() const { return edit; }
};

#endif
