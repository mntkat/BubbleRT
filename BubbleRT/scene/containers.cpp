#include "containers.h"

#include "ranges.h"
#include "window.h"

typedef std::vector<Control *> Children;

static float axis(const Vector2 &p_v, bool p_vertical) {
	return p_vertical ? p_v.y : p_v.x;
}

static Vector2 on_axes(float p_along, float p_across, bool p_vertical) {
	return p_vertical ? Vector2(p_across, p_along) : Vector2(p_along, p_across);
}

static Vector2 largest_minimum(const Children &p_children) {
	Vector2 min;
	for (size_t i = 0; i < p_children.size(); i++) {
		min = min.max(p_children[i]->get_combined_minimum_size());
	}
	return min;
}

// Gives p_space to the items: each at least its minimum, the expanding ones sharing the rest
// by their ratios. Results are whole pixels.
struct Stretch {
	float minimum, ratio, size;
	bool expand;
};

static bool distribute(std::vector<Stretch> &r_items, float p_space) {
	float space = p_space, ratios = 0;
	bool any = false;
	for (size_t i = 0; i < r_items.size(); i++) {
		r_items[i].size = r_items[i].minimum;
		if (r_items[i].expand) {
			any = true;
			ratios += r_items[i].ratio;
		} else {
			space -= r_items[i].minimum;
		}
	}
	// An item whose share is less than its minimum keeps the minimum, and the rest share again.
	std::vector<bool> fixed(r_items.size(), false);
	for (bool again = any; again;) {
		again = false;
		for (size_t i = 0; i < r_items.size(); i++) {
			if (r_items[i].expand && !fixed[i] && (ratios <= 0 || space * r_items[i].ratio / ratios < r_items[i].minimum)) {
				fixed[i] = true;
				space -= r_items[i].minimum;
				ratios -= r_items[i].ratio;
				again = true;
				break;
			}
		}
	}
	float error = 0;
	for (size_t i = 0; i < r_items.size(); i++) {
		if (r_items[i].expand && !fixed[i]) {
			float share = space * r_items[i].ratio / ratios + error;
			r_items[i].size = floorf(share + 0.001f);
			error = share - r_items[i].size;
		}
	}
	return any;
}

// BoxContainer

Vector2 BoxContainer::_get_minimum_size() const {
	Children children;
	_get_sortable(children);
	float along = 0, across = 0;
	for (size_t i = 0; i < children.size(); i++) {
		Vector2 min = children[i]->get_combined_minimum_size();
		along += axis(min, vertical) + (i ? get_theme_constant("separation") : 0);
		across = fz_max(across, axis(min, !vertical));
	}
	return on_axes(along, across, vertical);
}

void BoxContainer::_sort_children() {
	Children children;
	_get_sortable(children);
	if (children.empty()) {
		return;
	}
	int separation = get_theme_constant("separation");
	float space = axis(get_size(), vertical) - separation * (float)(children.size() - 1);
	std::vector<Stretch> items(children.size());
	for (size_t i = 0; i < children.size(); i++) {
		Control *c = children[i];
		items[i].minimum = axis(c->get_combined_minimum_size(), vertical);
		items[i].ratio = c->get_size_flags_stretch_ratio();
		items[i].expand = ((vertical ? c->get_size_flags_vertical() : c->get_size_flags_horizontal()) & SIZE_EXPAND) != 0;
	}
	bool filled = distribute(items, space);
	float at = 0;
	if (!filled && alignment) {
		float used = 0;
		for (size_t i = 0; i < items.size(); i++) {
			used += items[i].size;
		}
		at = alignment == 1 ? floorf((space - used) / 2) : space - used;
	}
	for (size_t i = 0; i < children.size(); i++) {
		fit_child_in_rect(children[i], Rect2(on_axes(at, 0, vertical), on_axes(items[i].size, axis(get_size(), !vertical), vertical)));
		at += items[i].size + separation;
	}
}

void BoxContainer::_bind_methods() {
	UI_BIND_ENUM(BoxContainer, alignment, "Begin,Center,End");
	UI_BIND_BOOL(BoxContainer, vertical);
}

// GridContainer

void GridContainer::set_columns(int p_columns) {
	ERR_FAIL_COND(p_columns < 1);
	columns = p_columns;
	_child_layout_changed();
}

void GridContainer::_measure(Children &r_children, std::vector<float> &r_widths, std::vector<float> &r_heights) const {
	_get_sortable(r_children);
	r_widths.assign(fz_min(columns, (int)r_children.size()), 0.0f);
	r_heights.assign((r_children.size() + columns - 1) / columns, 0.0f);
	for (size_t i = 0; i < r_children.size(); i++) {
		Vector2 min = r_children[i]->get_combined_minimum_size();
		r_widths[i % columns] = fz_max(r_widths[i % columns], min.x);
		r_heights[i / columns] = fz_max(r_heights[i / columns], min.y);
	}
}

Vector2 GridContainer::_get_minimum_size() const {
	Children children;
	std::vector<float> widths, heights;
	_measure(children, widths, heights);
	Vector2 out;
	for (size_t i = 0; i < widths.size(); i++) {
		out.x += widths[i] + (i ? get_theme_constant("h_separation") : 0);
	}
	for (size_t i = 0; i < heights.size(); i++) {
		out.y += heights[i] + (i ? get_theme_constant("v_separation") : 0);
	}
	return out;
}

void GridContainer::_sort_children() {
	Children children;
	std::vector<float> lengths[2];
	_measure(children, lengths[0], lengths[1]);
	if (children.empty()) {
		return;
	}
	int separation[2] = { get_theme_constant("h_separation"), get_theme_constant("v_separation") };
	std::vector<Stretch> tracks[2];
	for (int a = 0; a < 2; a++) {
		tracks[a].resize(lengths[a].size());
		for (size_t i = 0; i < lengths[a].size(); i++) {
			tracks[a][i].minimum = lengths[a][i];
			tracks[a][i].ratio = 1;
			tracks[a][i].expand = false;
		}
	}
	for (size_t i = 0; i < children.size(); i++) {
		tracks[0][i % columns].expand |= (children[i]->get_size_flags_horizontal() & SIZE_EXPAND) != 0;
		tracks[1][i / columns].expand |= (children[i]->get_size_flags_vertical() & SIZE_EXPAND) != 0;
	}
	for (int a = 0; a < 2; a++) {
		distribute(tracks[a], axis(get_size(), a != 0) - separation[a] * (float)(tracks[a].size() - 1));
	}
	Vector2 at;
	for (size_t i = 0; i < children.size(); i++) {
		size_t column = i % columns, row = i / columns;
		if (!column) {
			at.x = 0;
			at.y += row ? tracks[1][row - 1].size + separation[1] : 0;
		}
		fit_child_in_rect(children[i], Rect2(at, Vector2(tracks[0][column].size, tracks[1][row].size)));
		at.x += tracks[0][column].size + separation[0];
	}
}

void GridContainer::_bind_methods() {
	UI_BIND(GridContainer, Variant::INT, columns);
}

// MarginContainer, CenterContainer, PanelContainer

void MarginContainer::_get_margins(float r_margins[4]) const {
	r_margins[0] = (float)get_theme_constant("margin_left");
	r_margins[1] = (float)get_theme_constant("margin_top");
	r_margins[2] = (float)get_theme_constant("margin_right");
	r_margins[3] = (float)get_theme_constant("margin_bottom");
}

Vector2 MarginContainer::_get_minimum_size() const {
	Children children;
	_get_sortable(children);
	float m[4];
	_get_margins(m);
	return largest_minimum(children) + Vector2(m[0] + m[2], m[1] + m[3]);
}

void MarginContainer::_sort_children() {
	Children children;
	_get_sortable(children);
	float m[4];
	_get_margins(m);
	for (size_t i = 0; i < children.size(); i++) {
		fit_child_in_rect(children[i], Rect2(m[0], m[1], get_size().x - m[0] - m[2], get_size().y - m[1] - m[3]));
	}
}

Vector2 CenterContainer::_get_minimum_size() const {
	Children children;
	_get_sortable(children);
	return largest_minimum(children);
}

void CenterContainer::_sort_children() {
	Children children;
	_get_sortable(children);
	for (size_t i = 0; i < children.size(); i++) {
		Vector2 min = children[i]->get_combined_minimum_size();
		fit_child_in_rect(children[i], Rect2(((get_size() - min) / 2).floor(), min));
	}
}

Vector2 PanelContainer::_get_minimum_size() const {
	Children children;
	_get_sortable(children);
	return largest_minimum(children) + get_theme_stylebox("panel")->get_minimum_size();
}

void PanelContainer::_sort_children() {
	Children children;
	_get_sortable(children);
	Rect2 inner = get_theme_stylebox("panel")->get_inner_rect(Rect2(Vector2(), get_size()));
	for (size_t i = 0; i < children.size(); i++) {
		fit_child_in_rect(children[i], inner);
	}
}

void PanelContainer::_draw() {
	get_theme_stylebox("panel")->draw(Rect2(Vector2(), get_size()));
}

// FlowContainer

Vector2 FlowContainer::_get_minimum_size() const {
	Children children;
	_get_sortable(children);
	Vector2 min = largest_minimum(children);
	return on_axes(axis(min, vertical), fz_max(axis(min, !vertical), laid_out), vertical);
}

void FlowContainer::_sort_children() {
	Children children;
	_get_sortable(children);
	float limit = axis(get_size(), vertical), at = 0, cross = 0;
	float along = (float)get_theme_constant(vertical ? "v_separation" : "h_separation");
	float across = (float)get_theme_constant(vertical ? "h_separation" : "v_separation");
	size_t first = 0;
	while (first < children.size()) {
		// As many as fit in a line.
		size_t end = first;
		float used = 0, thick = 0;
		while (end < children.size()) {
			Vector2 min = children[end]->get_combined_minimum_size();
			float next = used + (end > first ? along : 0) + axis(min, vertical);
			if (end > first && next > limit) {
				break;
			}
			used = next;
			thick = fz_max(thick, axis(min, !vertical));
			end++;
		}
		std::vector<Stretch> items(end - first);
		for (size_t i = first; i < end; i++) {
			Stretch &s = items[i - first];
			s.minimum = axis(children[i]->get_combined_minimum_size(), vertical);
			s.ratio = children[i]->get_size_flags_stretch_ratio();
			s.expand = ((vertical ? children[i]->get_size_flags_vertical() : children[i]->get_size_flags_horizontal()) & SIZE_EXPAND) != 0;
		}
		distribute(items, limit - along * (float)(items.size() - 1));
		cross += first ? across : 0;
		at = 0;
		for (size_t i = first; i < end; i++) {
			fit_child_in_rect(children[i], Rect2(on_axes(at, cross, vertical), on_axes(items[i - first].size, thick, vertical)));
			at += items[i - first].size + along;
		}
		cross += thick;
		first = end;
	}
	if (cross != laid_out) {
		laid_out = cross;
		update_minimum_size();
	}
}

void FlowContainer::_bind_methods() {
	UI_BIND_BOOL(FlowContainer, vertical);
}

// SplitContainer

SplitContainer::SplitContainer(bool p_vertical) :
		vertical(p_vertical), collapsed(false), dragging(false), hovering(false), split_offset(0), dragger_visibility(0),
		drag_from(0), middle(0), drag_offset(0) {
	set_mouse_filter(MOUSE_FILTER_STOP);
}

bool SplitContainer::_get_pair(Control *&r_first, Control *&r_second) const {
	Children children;
	_get_sortable(children);
	r_first = children.size() > 0 ? children[0] : NULL;
	r_second = children.size() > 1 ? children[1] : NULL;
	return r_second != NULL;
}

float SplitContainer::_get_separation() const {
	if (dragger_visibility == 2) {
		return 0;
	}
	Ref<Texture2D> grabber = get_theme_icon(vertical ? "v_grabber" : "h_grabber");
	float thick = grabber.is_valid() && dragger_visibility == 0 ? axis(grabber->get_size(), vertical) : 0;
	return fz_max((float)get_theme_constant("separation"), thick);
}

Vector2 SplitContainer::_get_minimum_size() const {
	Control *a, *b;
	bool pair = _get_pair(a, b);
	Vector2 first = a ? a->get_combined_minimum_size() : Vector2(), second = b ? b->get_combined_minimum_size() : Vector2();
	return on_axes(axis(first, vertical) + axis(second, vertical) + (pair ? _get_separation() : 0),
			fz_max(axis(first, !vertical), axis(second, !vertical)), vertical);
}

void SplitContainer::_sort_children() {
	Control *a, *b;
	Vector2 size = get_size();
	if (!_get_pair(a, b)) {
		if (a) {
			fit_child_in_rect(a, Rect2(Vector2(), size));
		}
		return;
	}
	float extent = axis(size, vertical), separation = _get_separation();
	float min_a = axis(a->get_combined_minimum_size(), vertical), min_b = axis(b->get_combined_minimum_size(), vertical);
	int flags_a = vertical ? a->get_size_flags_vertical() : a->get_size_flags_horizontal();
	int flags_b = vertical ? b->get_size_flags_vertical() : b->get_size_flags_horizontal();
	// Without an offset: by the ratios if both expand, else one is at its minimum.
	float natural = min_a;
	if ((flags_a & SIZE_EXPAND) && (flags_b & SIZE_EXPAND)) {
		float ra = a->get_size_flags_stretch_ratio(), rb = b->get_size_flags_stretch_ratio();
		natural = floorf(extent * ra / fz_max(ra + rb, 0.001f) - separation / 2);
	} else if (flags_a & SIZE_EXPAND) {
		natural = extent - min_b - separation;
	}
	middle = fz_max(min_a, fz_min(natural + (collapsed ? 0 : split_offset), extent - min_b - separation));
	if (dragging) {
		split_offset = (int)(middle - natural);
	}
	float across = axis(size, !vertical);
	fit_child_in_rect(a, Rect2(Vector2(), on_axes(middle, across, vertical)));
	fit_child_in_rect(b, Rect2(on_axes(middle + separation, 0, vertical), on_axes(extent - middle - separation, across, vertical)));
}

bool SplitContainer::_on_dragger(const Vector2 &p_point) const {
	Control *a, *b;
	float at = axis(p_point, vertical), separation = _get_separation();
	return _get_pair(a, b) && !collapsed && dragger_visibility == 0 && at >= middle && at < middle + separation;
}

int SplitContainer::get_cursor_shape(const Vector2 &p_position) const {
	return dragging || _on_dragger(p_position) ? (vertical ? CURSOR_VSPLIT : CURSOR_HSPLIT) : Control::get_cursor_shape(p_position);
}

void SplitContainer::_notification(int p_what) {
	if (p_what == NOTIFICATION_MOUSE_EXIT) {
		hovering = false;
		queue_redraw();
	}
}

void SplitContainer::_draw() {
	Control *a, *b;
	Ref<Texture2D> grabber = get_theme_icon(vertical ? "v_grabber" : "h_grabber");
	if (!_get_pair(a, b) || dragger_visibility != 0 || collapsed || grabber.is_null()) {
		return;
	}
	Vector2 center = on_axes(middle + _get_separation() / 2, axis(get_size(), !vertical) / 2, vertical);
	grabber->draw(Rect2((center - grabber->get_size() / 2).floor(), grabber->get_size()), Color(1, 1, 1, hovering || dragging ? 1.0f : 0.6f));
}

void SplitContainer::_gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null()) {
		return;
	}
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (button && button->get_button_index() == MOUSE_BUTTON_LEFT) {
		if (button->is_pressed() && _on_dragger(mouse->get_position())) {
			dragging = true;
			drag_from = axis(mouse->get_position(), vertical);
			drag_offset = split_offset;
			accept_event();
		} else if (!button->is_pressed()) {
			dragging = false;
			queue_redraw();
		}
	} else if (!button) {
		bool over = _on_dragger(mouse->get_position());
		if (over != hovering) {
			hovering = over;
			queue_redraw();
		}
		if (dragging) {
			split_offset = drag_offset + (int)(axis(mouse->get_position(), vertical) - drag_from);
			queue_sort();
			emit_signal("dragged", split_offset);
			accept_event();
		}
	}
}

void SplitContainer::_bind_methods() {
	UI_BIND(SplitContainer, Variant::INT, split_offset);
	UI_BIND_BOOL(SplitContainer, collapsed);
	UI_BIND_ENUM(SplitContainer, dragger_visibility, "Visible,Hidden,HiddenCollapsed");
	UI_BIND_BOOL(SplitContainer, vertical);
	ADD_SIGNAL(MethodInfo("dragged", PropertyInfo(Variant::INT, "offset")));
}

// ScrollContainer

ScrollContainer::ScrollContainer() :
		horizontal_scroll_mode(SCROLL_MODE_AUTO), vertical_scroll_mode(SCROLL_MODE_AUTO), follow_focus(false) {
	set_clip_contents(true);
	h_scroll = memnew(HScrollBar);
	h_scroll->set_name("_h_scroll");
	add_child(h_scroll, false, INTERNAL_MODE_BACK);
	v_scroll = memnew(VScrollBar);
	v_scroll->set_name("_v_scroll");
	add_child(v_scroll, false, INTERNAL_MODE_BACK);
	Callable scrolled(this, "_scrolled");
	h_scroll->connect("value_changed", scrolled);
	v_scroll->connect("value_changed", scrolled);
	h_scroll->set_visible(false);
	v_scroll->set_visible(false);
}

Control *ScrollContainer::_get_content() const {
	Children children;
	_get_sortable(children);
	return children.empty() ? NULL : children[0];
}

Vector2 ScrollContainer::_get_minimum_size() const {
	Control *content = _get_content();
	Vector2 min;
	if (content) {
		Vector2 inner = content->get_combined_minimum_size();
		if (horizontal_scroll_mode == SCROLL_MODE_DISABLED) {
			min.x = inner.x + (vertical_scroll_mode == SCROLL_MODE_AUTO || vertical_scroll_mode == SCROLL_MODE_SHOW_ALWAYS
										? v_scroll->get_combined_minimum_size().x : 0);
		}
		if (vertical_scroll_mode == SCROLL_MODE_DISABLED) {
			min.y = inner.y + (horizontal_scroll_mode == SCROLL_MODE_AUTO || horizontal_scroll_mode == SCROLL_MODE_SHOW_ALWAYS
										? h_scroll->get_combined_minimum_size().y : 0);
		}
	}
	return min + get_theme_stylebox("panel")->get_minimum_size();
}

void ScrollContainer::_sort_children() {
	Control *content = _get_content();
	Rect2 inner = get_theme_stylebox("panel")->get_inner_rect(Rect2(Vector2(), get_size()));
	Vector2 need = content ? content->get_combined_minimum_size() : Vector2();
	Vector2 bars(v_scroll->get_combined_minimum_size().x, h_scroll->get_combined_minimum_size().y);
	bool show_h = horizontal_scroll_mode == SCROLL_MODE_SHOW_ALWAYS, show_v = vertical_scroll_mode == SCROLL_MODE_SHOW_ALWAYS;
	// One bar takes room that can make the other necessary.
	for (int i = 0; i < 2; i++) {
		show_h |= horizontal_scroll_mode == SCROLL_MODE_AUTO && need.x > inner.size.x - (show_v ? bars.x : 0);
		show_v |= vertical_scroll_mode == SCROLL_MODE_AUTO && need.y > inner.size.y - (show_h ? bars.y : 0);
	}
	Vector2 view = inner.size - Vector2(show_v ? bars.x : 0, show_h ? bars.y : 0);
	h_scroll->set_visible(show_h);
	v_scroll->set_visible(show_v);
	h_scroll->_set_rect_internal(Rect2(inner.position.x, inner.position.y + view.y, view.x, bars.y));
	v_scroll->_set_rect_internal(Rect2(inner.position.x + view.x, inner.position.y, bars.x, view.y));
	Vector2 total = need.max(view);
	h_scroll->set_max(total.x);
	h_scroll->set_page(view.x);
	v_scroll->set_max(total.y);
	v_scroll->set_page(view.y);
	_place_content();
}

void ScrollContainer::_place_content() {
	Control *content = _get_content();
	if (!content) {
		return;
	}
	Vector2 offset = get_theme_stylebox("panel")->get_offset() - Vector2((float)get_scroll_horizontal(), (float)get_scroll_vertical());
	Vector2 view((float)h_scroll->get_page(), (float)v_scroll->get_page());
	Vector2 size = content->get_combined_minimum_size();
	if (content->get_size_flags_horizontal() & SIZE_EXPAND) {
		size.x = fz_max(size.x, view.x);
	}
	if (content->get_size_flags_vertical() & SIZE_EXPAND) {
		size.y = fz_max(size.y, view.y);
	}
	fit_child_in_rect(content, Rect2(offset, size));
}

void ScrollContainer::_scrolled(double p_value) {
	_place_content();
	queue_redraw();
}

void ScrollContainer::_update_scroll_connection(bool p_connect) {
	Callable changed(this, "_focus_changed");
	if (get_window()) {
		if (p_connect) {
			get_window()->connect("gui_focus_changed", changed);
		} else {
			get_window()->disconnect("gui_focus_changed", changed);
		}
	}
}

void ScrollContainer::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		_update_scroll_connection(true);
	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		_update_scroll_connection(false);
	}
}

void ScrollContainer::_focus_changed(Object *p_control) {
	Control *control = Object::cast_to<Control>(p_control);
	if (follow_focus && control && is_ancestor_of(control)) {
		ensure_control_visible(control);
	}
}

void ScrollContainer::ensure_control_visible(Control *p_control) {
	ERR_FAIL_COND_MSG(!p_control || !is_ancestor_of(p_control), "The control must be inside the ScrollContainer.");
	Vector2 at = p_control->get_global_position() - get_global_position(), end = at + p_control->get_size();
	Vector2 view((float)h_scroll->get_page(), (float)v_scroll->get_page());
	Vector2 move = at.min(Vector2()) + (end - view).max(Vector2()).min(at.max(Vector2()));
	set_scroll_horizontal(get_scroll_horizontal() + (int)move.x);
	set_scroll_vertical(get_scroll_vertical() + (int)move.y);
}

void ScrollContainer::_draw() {
	get_theme_stylebox("panel")->draw(Rect2(Vector2(), get_size()));
}

void ScrollContainer::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (!button || !button->is_pressed() || button->get_button_index() < MOUSE_BUTTON_WHEEL_UP) {
		return;
	}
	int before_h = get_scroll_horizontal(), before_v = get_scroll_vertical();
	bool sideways = button->is_shift_pressed() || !v_scroll->is_visible();
	int step = (int)((sideways ? h_scroll->get_page() : v_scroll->get_page()) / 8 * button->get_factor());
	step = button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? -step : step;
	if (sideways) {
		set_scroll_horizontal(before_h + step);
	} else {
		set_scroll_vertical(before_v + step);
	}
	if (get_scroll_horizontal() != before_h || get_scroll_vertical() != before_v) {
		accept_event();
	}
}

void ScrollContainer::set_scroll_horizontal(int p_scroll) {
	h_scroll->set_value(p_scroll);
}

int ScrollContainer::get_scroll_horizontal() const {
	return (int)h_scroll->get_value();
}

void ScrollContainer::set_scroll_vertical(int p_scroll) {
	v_scroll->set_value(p_scroll);
}

int ScrollContainer::get_scroll_vertical() const {
	return (int)v_scroll->get_value();
}

void ScrollContainer::_bind_methods() {
	UI_BIND_ENUM(ScrollContainer, horizontal_scroll_mode, "Disabled,Auto,ShowAlways,ShowNever");
	UI_BIND_ENUM(ScrollContainer, vertical_scroll_mode, "Disabled,Auto,ShowAlways,ShowNever");
	UI_BIND_BOOL(ScrollContainer, follow_focus);
	UI_BIND(ScrollContainer, Variant::INT, scroll_horizontal);
	UI_BIND(ScrollContainer, Variant::INT, scroll_vertical);
	ClassDB::bind_method(D_METHOD("get_h_scroll_bar"), &ScrollContainer::get_h_scroll_bar);
	ClassDB::bind_method(D_METHOD("get_v_scroll_bar"), &ScrollContainer::get_v_scroll_bar);
	ClassDB::bind_method(D_METHOD("ensure_control_visible", "control"), &ScrollContainer::ensure_control_visible);
	ClassDB::bind_method(D_METHOD("_scrolled", "value"), &ScrollContainer::_scrolled);
	ClassDB::bind_method(D_METHOD("_focus_changed", "control"), &ScrollContainer::_focus_changed);
}

// TabBar

TabBar::TabBar() :
		current_tab(-1), hover(-1), theme_type("TabBar") {
	set_focus_mode(FOCUS_ALL);
}

Ref<StyleBox> TabBar::_get_style(int p_tab) const {
	return get_theme_stylebox(tabs[p_tab].disabled ? "tab_disabled" : p_tab == current_tab ? "tab_selected"
					: p_tab == hover ? "tab_hovered" : "tab_unselected", theme_type);
}

void TabBar::_layout() {
	Ref<Font> font = get_theme_font("font", theme_type);
	int size = get_theme_font_size("font_size", theme_type);
	float x = 0;
	for (size_t i = 0; i < tabs.size(); i++) {
		Tab &t = tabs[i];
		t.x = x;
		t.width = 0;
		if (!t.hidden) {
			t.width = _get_style((int)i)->get_minimum_size().x + font->get_string_width(t.title, size) +
					(t.icon.is_valid() ? t.icon->get_width() + 4 : 0);
		}
		x += t.width;
	}
}

Vector2 TabBar::_get_minimum_size() const {
	const_cast<TabBar *>(this)->_layout();
	Ref<Font> font = get_theme_font("font", theme_type);
	int text = font->get_height(get_theme_font_size("font_size", theme_type));
	Vector2 min;
	for (size_t i = 0; i < tabs.size(); i++) {
		int icon = tabs[i].icon.is_valid() ? tabs[i].icon->get_height() : 0;
		min.y = fz_max(min.y, _get_style((int)i)->get_minimum_size().y + fz_max(text, icon));
		min.x += tabs[i].width;
	}
	return min;
}

void TabBar::_draw() {
	_layout();
	Ref<Font> font = get_theme_font("font", theme_type);
	int size = get_theme_font_size("font_size", theme_type);
	for (size_t i = 0; i < tabs.size(); i++) {
		const Tab &t = tabs[i];
		if (t.hidden) {
			continue;
		}
		Rect2 r(t.x, 0, t.width, get_size().y);
		Ref<StyleBox> style = _get_style((int)i);
		style->draw(r);
		if ((int)i == current_tab && has_focus()) {
			get_theme_stylebox("tab_focus", theme_type)->draw(r);
		}
		Rect2 inner = style->get_inner_rect(r);
		if (t.icon.is_valid()) {
			Vector2 s = t.icon->get_size();
			t.icon->draw(Rect2(Vector2(inner.position.x, floorf(inner.get_center().y - s.y / 2)), s));
			inner.position.x += s.x + 4;
		}
		Color color = get_theme_color(t.disabled ? "font_disabled_color" : (int)i == current_tab ? "font_selected_color"
						: (int)i == hover ? "font_hovered_color" : "font_unselected_color", theme_type);
		float y = floorf(inner.position.y + (inner.size.y - font->get_height(size)) / 2) + font->get_ascent(size);
		Canvas::draw_string(font.ptr(), Vector2(inner.position.x, y), t.title, size, color);
	}
}

int TabBar::get_tab_at(const Vector2 &p_point) const {
	for (size_t i = 0; i < tabs.size(); i++) {
		if (p_point.y >= 0 && p_point.y < get_size().y && p_point.x >= tabs[i].x && p_point.x < tabs[i].x + tabs[i].width) {
			return (int)i;
		}
	}
	return -1;
}

void TabBar::_notification(int p_what) {
	if (p_what == NOTIFICATION_MOUSE_EXIT) {
		hover = -1;
		update_minimum_size();
	}
}

void TabBar::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
	if (button) {
		int tab = get_tab_at(button->get_position());
		if (button->is_pressed() && button->get_button_index() == MOUSE_BUTTON_LEFT && tab >= 0 && !tabs[tab].disabled) {
			accept_event();
			emit_signal("tab_clicked", tab);
			set_current_tab(tab);
		}
	} else if (mouse) {
		int over = get_tab_at(mouse->get_position());
		if (over != hover) {
			hover = over;
			update_minimum_size();
		}
	} else {
		int step = p_event->is_action_pressed("ui_left") ? -1 : p_event->is_action_pressed("ui_right") ? 1 : 0;
		for (int i = current_tab + step; step && i >= 0 && i < (int)tabs.size(); i += step) {
			if (!tabs[i].disabled && !tabs[i].hidden) {
				accept_event();
				set_current_tab(i);
				break;
			}
		}
	}
}

void TabBar::add_tab(const String &p_title, const Ref<Texture2D> &p_icon) {
	Tab t;
	t.title = p_title;
	t.icon = p_icon;
	t.disabled = t.hidden = false;
	t.x = t.width = 0;
	tabs.push_back(t);
	update_minimum_size();
	if (current_tab < 0) {
		set_current_tab(0);
	}
}

void TabBar::remove_tab(int p_tab) {
	ERR_FAIL_INDEX(p_tab, (int)tabs.size());
	tabs.erase(tabs.begin() + p_tab);
	update_minimum_size();
	if (current_tab > p_tab || current_tab >= (int)tabs.size()) {
		current_tab--;
		emit_signal("tab_changed", current_tab);
	}
}

void TabBar::set_tab_count(int p_count) {
	while (get_tab_count() > p_count) {
		remove_tab(get_tab_count() - 1);
	}
	while (get_tab_count() < p_count) {
		add_tab(String(), Ref<Texture2D>());
	}
}

void TabBar::clear_tabs() {
	tabs.clear();
	current_tab = -1;
	update_minimum_size();
}

void TabBar::set_current_tab(int p_tab) {
	ERR_FAIL_INDEX(p_tab, (int)tabs.size());
	bool changed = p_tab != current_tab;
	current_tab = p_tab;
	update_minimum_size();
	emit_signal("tab_selected", p_tab);
	if (changed) {
		emit_signal("tab_changed", p_tab);
	}
}

void TabBar::set_tab_title(int p_tab, const String &p_title) {
	ERR_FAIL_INDEX(p_tab, (int)tabs.size());
	tabs[p_tab].title = p_title;
	update_minimum_size();
}

String TabBar::get_tab_title(int p_tab) const {
	ERR_FAIL_INDEX_V(p_tab, (int)tabs.size(), String());
	return tabs[p_tab].title;
}

void TabBar::set_tab_icon(int p_tab, const Ref<Texture2D> &p_icon) {
	ERR_FAIL_INDEX(p_tab, (int)tabs.size());
	tabs[p_tab].icon = p_icon;
	update_minimum_size();
}

void TabBar::set_tab_disabled(int p_tab, bool p_disabled) {
	ERR_FAIL_INDEX(p_tab, (int)tabs.size());
	tabs[p_tab].disabled = p_disabled;
	update_minimum_size();
}

bool TabBar::is_tab_disabled(int p_tab) const {
	ERR_FAIL_INDEX_V(p_tab, (int)tabs.size(), false);
	return tabs[p_tab].disabled;
}

void TabBar::set_tab_hidden(int p_tab, bool p_hidden) {
	ERR_FAIL_INDEX(p_tab, (int)tabs.size());
	tabs[p_tab].hidden = p_hidden;
	update_minimum_size();
}

void TabBar::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_tab", "title", "icon"), &TabBar::add_tab, "", Variant());
	ClassDB::bind_method(D_METHOD("remove_tab", "tab"), &TabBar::remove_tab);
	ClassDB::bind_method(D_METHOD("clear_tabs"), &TabBar::clear_tabs);
	ClassDB::bind_method(D_METHOD("get_tab_count"), &TabBar::get_tab_count);
	ClassDB::bind_method(D_METHOD("set_tab_title", "tab", "title"), &TabBar::set_tab_title);
	ClassDB::bind_method(D_METHOD("get_tab_title", "tab"), &TabBar::get_tab_title);
	ClassDB::bind_method(D_METHOD("set_tab_icon", "tab", "icon"), &TabBar::set_tab_icon);
	ClassDB::bind_method(D_METHOD("set_tab_disabled", "tab", "disabled"), &TabBar::set_tab_disabled);
	ClassDB::bind_method(D_METHOD("is_tab_disabled", "tab"), &TabBar::is_tab_disabled);
	ClassDB::bind_method(D_METHOD("set_tab_hidden", "tab", "hidden"), &TabBar::set_tab_hidden);
	UI_BIND(TabBar, Variant::INT, current_tab);
	ADD_SIGNAL(MethodInfo("tab_changed", PropertyInfo(Variant::INT, "tab")));
	ADD_SIGNAL(MethodInfo("tab_selected", PropertyInfo(Variant::INT, "tab")));
	ADD_SIGNAL(MethodInfo("tab_clicked", PropertyInfo(Variant::INT, "tab")));
}

// TabContainer

TabContainer::TabContainer() :
		tabs_visible(true), updating(false) {
	bar = memnew(TabBar);
	bar->set_name("_tab_bar");
	bar->set_theme_type("TabContainer");
	add_child(bar, false, INTERNAL_MODE_FRONT);
	bar->connect("tab_selected", Callable(this, "_tab_changed"));
}

// Every child control is a page, visible or not.
Control *TabContainer::_get_page(int p_tab) const {
	for (int i = 0; i < get_child_count(); i++) {
		Control *c = Object::cast_to<Control>(get_child(i));
		if (c && !c->is_top_level() && p_tab-- == 0) {
			return c;
		}
	}
	return NULL;
}

void TabContainer::_update_tabs() {
	int count = 0;
	while (_get_page(count)) {
		count++;
	}
	updating = true;
	bar->set_tab_count(count);
	for (int i = 0; i < count; i++) {
		Control *page = _get_page(i);
		bar->set_tab_title(i, page->has_meta("_tab_name") ? page->get_meta("_tab_name").as_string() : page->get_name());
		page->set_visible(i == get_current_tab());
	}
	updating = false;
	update_minimum_size();
	queue_sort();
}

void TabContainer::add_child_notify(Node *p_child) {
	if (Object::cast_to<Control>(p_child) && !p_child->is_internal()) {
		p_child->connect("renamed", Callable(this, "_child_renamed"));
		_update_tabs();
	}
}

void TabContainer::remove_child_notify(Node *p_child) {
	Control *control = Object::cast_to<Control>(p_child);
	if (!control || p_child->is_internal()) {
		return;
	}
	p_child->disconnect("renamed", Callable(this, "_child_renamed"));
	for (int i = 0; _get_page(i); i++) {
		if (_get_page(i) == control && i < bar->get_tab_count()) {
			updating = true;
			bar->remove_tab(i);
			updating = false;
			break;
		}
	}
	// The child is still in the list here.
	call_deferredv("_child_renamed", Array());
	Container::remove_child_notify(p_child);
}

void TabContainer::move_child_notify(Node *p_child) {
	_update_tabs();
}

void TabContainer::_child_renamed() {
	_update_tabs();
}

void TabContainer::_child_layout_changed() {
	if (!updating) {
		Container::_child_layout_changed();
	}
}

void TabContainer::_tab_changed(int p_tab) {
	if (updating) {
		return;
	}
	Control *page = _get_page(p_tab);
	bool changed = page && !page->is_visible();
	_update_tabs();
	emit_signal("tab_selected", p_tab);
	if (changed) {
		emit_signal("tab_changed", p_tab);
	}
}

void TabContainer::set_current_tab(int p_tab) {
	bar->set_current_tab(p_tab);
}

void TabContainer::set_tab_title(int p_tab, const String &p_title) {
	Control *page = _get_page(p_tab);
	ERR_FAIL_NULL(page);
	page->set_meta("_tab_name", p_title);
	_update_tabs();
}

Vector2 TabContainer::_get_minimum_size() const {
	Vector2 page;
	for (int i = 0; _get_page(i); i++) {
		page = page.max(_get_page(i)->get_combined_minimum_size());
	}
	Vector2 tabs = tabs_visible ? bar->get_combined_minimum_size() : Vector2();
	page += get_theme_stylebox("panel")->get_minimum_size();
	return Vector2(fz_max(page.x, tabs.x), page.y + tabs.y);
}

void TabContainer::_sort_children() {
	float top = tabs_visible ? bar->get_combined_minimum_size().y : 0;
	updating = true;
	bar->set_visible(tabs_visible);
	updating = false;
	bar->_set_rect_internal(Rect2(0, 0, get_size().x, top));
	Control *page = get_current_tab_control();
	if (page) {
		fit_child_in_rect(page, get_theme_stylebox("panel")->get_inner_rect(Rect2(0, top, get_size().x, get_size().y - top)));
	}
}

void TabContainer::_draw() {
	float top = tabs_visible ? bar->get_combined_minimum_size().y : 0;
	get_theme_stylebox("panel")->draw(Rect2(0, top, get_size().x, get_size().y - top));
}

void TabContainer::_bind_methods() {
	UI_BIND(TabContainer, Variant::INT, current_tab);
	UI_BIND_BOOL(TabContainer, tabs_visible);
	ClassDB::bind_method(D_METHOD("get_tab_count"), &TabContainer::get_tab_count);
	ClassDB::bind_method(D_METHOD("get_current_tab_control"), &TabContainer::get_current_tab_control);
	ClassDB::bind_method(D_METHOD("get_tab_control", "tab"), &TabContainer::get_tab_control);
	ClassDB::bind_method(D_METHOD("set_tab_title", "tab", "title"), &TabContainer::set_tab_title);
	ClassDB::bind_method(D_METHOD("get_tab_title", "tab"), &TabContainer::get_tab_title);
	ClassDB::bind_method(D_METHOD("set_tab_icon", "tab", "icon"), &TabContainer::set_tab_icon);
	ClassDB::bind_method(D_METHOD("set_tab_disabled", "tab", "disabled"), &TabContainer::set_tab_disabled);
	ClassDB::bind_method(D_METHOD("get_tab_bar"), &TabContainer::get_tab_bar);
	ClassDB::bind_method(D_METHOD("_tab_changed", "tab"), &TabContainer::_tab_changed);
	ClassDB::bind_method(D_METHOD("_child_renamed"), &TabContainer::_child_renamed);
	ADD_SIGNAL(MethodInfo("tab_changed", PropertyInfo(Variant::INT, "tab")));
	ADD_SIGNAL(MethodInfo("tab_selected", PropertyInfo(Variant::INT, "tab")));
}
