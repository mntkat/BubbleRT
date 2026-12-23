#include "control.h"

#include "../core/scene_tree.h"
#include "window.h"

#include <algorithm>

// CanvasItem

CanvasItem::CanvasItem() :
		visible(true), top_level(false), modulate(1, 1, 1, 1), self_modulate(1, 1, 1, 1) {}

Window *CanvasItem::get_window() const {
	for (Node *n = get_tree() ? get_parent() : NULL; n; n = n->get_parent()) {
		if (Window *window = Object::cast_to<Window>(n)) {
			return window;
		}
	}
	return NULL;
}

void CanvasItem::queue_redraw() {
	if (Window *window = get_window()) {
		window->queue_redraw();
	}
}

void CanvasItem::set_visible(bool p_visible) {
	if (visible == p_visible) {
		return;
	}
	visible = p_visible;
	queue_redraw();
	_visibility_changed();
	if (is_inside_tree()) {
		_propagate_visibility();
	}
}

void CanvasItem::_visibility_changed() {}

void CanvasItem::_propagate_visibility() {
	notification(NOTIFICATION_VISIBILITY_CHANGED);
	emit_signal("visibility_changed");
	Array children = get_children(true);
	for (int i = 0; i < children.size(); i++) {
		CanvasItem *item = Object::cast_to<CanvasItem>(children.get(i).as_object());
		if (item && item->visible) {
			item->_propagate_visibility();
		}
	}
}

bool CanvasItem::is_visible_in_tree() const {
	if (!is_inside_tree()) {
		return false;
	}
	for (const Node *n = this; n; n = n->get_parent()) {
		const CanvasItem *item = Object::cast_to<CanvasItem>(n);
		if (item && !item->visible) {
			return false;
		}
		if (const Window *window = Object::cast_to<Window>(n)) {
			return window->is_visible();
		}
	}
	return true;
}

void CanvasItem::draw_rect(const Rect2 &p_rect, const Color &p_color, bool p_filled, float p_width) {
	if (p_filled) {
		Canvas::fill_rect(p_rect, p_color);
	} else {
		Canvas::draw_rect_outline(p_rect, p_color, p_width);
	}
}

void CanvasItem::draw_line(const Vector2 &p_from, const Vector2 &p_to, const Color &p_color, float p_width) {
	Canvas::draw_line(p_from, p_to, p_color, p_width);
}

void CanvasItem::draw_circle(const Vector2 &p_center, float p_radius, const Color &p_color) {
	int count = fz_clamp((int)(p_radius * 2), 12, 96);
	std::vector<Vector2> points;
	for (int i = 0; i < count; i++) {
		points.push_back(p_center + Vector2::from_angle((float)(i * Math_TAU / count)) * p_radius);
	}
	Canvas::fill_polygon(points, p_color);
}

void CanvasItem::draw_style_box(const Ref<StyleBox> &p_style, const Rect2 &p_rect) {
	if (p_style.is_valid()) {
		p_style->draw(p_rect);
	}
}

void CanvasItem::_draw_polygon_bind(const Array &p_points, const Color &p_color) {
	std::vector<Vector2> points;
	for (int i = 0; i < p_points.size(); i++) {
		points.push_back(p_points.get(i).as_vector2());
	}
	Canvas::fill_polygon(points, p_color);
}

void CanvasItem::_draw_texture_bind(const Ref<Texture2D> &p_texture, const Vector2 &p_position, const Color &p_modulate) {
	ERR_FAIL_COND(p_texture.is_null());
	p_texture->draw(Rect2(p_position, p_texture->get_size()), p_modulate);
}

void CanvasItem::_draw_texture_rect_bind(const Ref<Texture2D> &p_texture, const Rect2 &p_rect, bool p_tile, const Color &p_modulate) {
	ERR_FAIL_COND(p_texture.is_null());
	Vector2 size = p_texture->get_size();
	if (!p_tile) {
		p_texture->draw(p_rect, p_modulate);
		return;
	}
	for (float y = 0; y < p_rect.size.y && size.y > 0; y += size.y) {
		for (float x = 0; x < p_rect.size.x && size.x > 0; x += size.x) {
			Vector2 part = size.min(p_rect.size - Vector2(x, y));
			Canvas::draw_texture(p_texture.ptr(), Rect2(p_rect.position + Vector2(x, y), part), Rect2(Vector2(), part), p_modulate);
		}
	}
}

void CanvasItem::_draw_string_bind(const Ref<Font> &p_font, const Vector2 &p_position, const String &p_text, int p_size, const Color &p_color) {
	Ref<Font> font = p_font;
	Control *control = Object::cast_to<Control>(this);
	if (font.is_null() && control) {
		font = control->get_theme_font();
	}
	Canvas::draw_string(font.ptr(), p_position, p_text, p_size, p_color);
}

void CanvasItem::_bind_methods() {
	UI_BIND_BOOL(CanvasItem, visible);
	UI_BIND(CanvasItem, Variant::COLOR, modulate);
	UI_BIND(CanvasItem, Variant::COLOR, self_modulate);
	UI_BIND_BOOL(CanvasItem, top_level);
	ClassDB::bind_method(D_METHOD("show"), &CanvasItem::show);
	ClassDB::bind_method(D_METHOD("hide"), &CanvasItem::hide);
	ClassDB::bind_method(D_METHOD("is_visible_in_tree"), &CanvasItem::is_visible_in_tree);
	ClassDB::bind_method(D_METHOD("queue_redraw"), &CanvasItem::queue_redraw);
	ClassDB::bind_method(D_METHOD("get_window"), &CanvasItem::get_window);
	ClassDB::bind_method(D_METHOD("draw_rect", "rect", "color", "filled", "width"), &CanvasItem::draw_rect, true, 1.0);
	ClassDB::bind_method(D_METHOD("draw_line", "from", "to", "color", "width"), &CanvasItem::draw_line, 1.0);
	ClassDB::bind_method(D_METHOD("draw_circle", "position", "radius", "color"), &CanvasItem::draw_circle);
	ClassDB::bind_method(D_METHOD("draw_style_box", "style_box", "rect"), &CanvasItem::draw_style_box);
	ClassDB::bind_method(D_METHOD("draw_polygon", "points", "color"), &CanvasItem::_draw_polygon_bind);
	ClassDB::bind_method(D_METHOD("draw_texture", "texture", "position", "modulate"), &CanvasItem::_draw_texture_bind, Color(1, 1, 1, 1));
	ClassDB::bind_method(D_METHOD("draw_texture_rect", "texture", "rect", "tile", "modulate"), &CanvasItem::_draw_texture_rect_bind,
			false, Color(1, 1, 1, 1));
	ClassDB::bind_method(D_METHOD("draw_string", "font", "position", "text", "font_size", "color"), &CanvasItem::_draw_string_bind,
			16, Color(1, 1, 1, 1));
	ADD_SIGNAL(MethodInfo("draw"));
	ADD_SIGNAL(MethodInfo("visibility_changed"));
}

// Control: layout

static std::vector<ObjectID> minimum_queue;
static std::vector<ObjectID> sort_queue;

Control::Control() :
		minimum_valid(false), minimum_queued(false), grow_horizontal(GROW_DIRECTION_END), grow_vertical(GROW_DIRECTION_END),
		size_flags_horizontal(SIZE_FILL), size_flags_vertical(SIZE_FILL), size_flags_stretch_ratio(1),
		mouse_filter(MOUSE_FILTER_STOP), focus_mode(FOCUS_NONE), mouse_default_cursor_shape(CURSOR_ARROW), clip_contents(false) {
	for (int i = 0; i < 4; i++) {
		anchor[i] = offset[i] = 0;
	}
	for (int i = 0; i < Theme::DATA_TYPE_MAX; i++) {
		overrides[i] = NULL;
	}
}

Control::~Control() {
	for (int i = 0; i < Theme::DATA_TYPE_MAX; i++) {
		delete overrides[i];
	}
}

void Control::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
			minimum_valid = false;
			update_minimum_size();
			_size_changed();
			queue_redraw();
			break;
		case NOTIFICATION_THEME_CHANGED:
			emit_signal("theme_changed");
			break;
		case NOTIFICATION_EXIT_TREE:
			if (get_window()) {
				get_window()->forget(this);
			}
			queue_redraw();
			break;
	}
}

void Control::remove_child_notify(Node *p_child) {
	queue_redraw();
}

Vector2 Control::get_parent_area_size() const {
	if (!top_level && get_parent_control()) {
		return get_parent_control()->size;
	}
	Window *window = get_window();
	return window ? Vector2(window->get_size()) : Vector2();
}

void Control::_size_changed() {
	Vector2 area = get_parent_area_size();
	float edge[4];
	for (int i = 0; i < 4; i++) {
		edge[i] = offset[i] + anchor[i] * (i % 2 ? area.y : area.x);
	}
	Vector2 pos(edge[0], edge[1]), new_size(edge[2] - edge[0], edge[3] - edge[1]);
	Vector2 min = get_combined_minimum_size();
	if (min.x > new_size.x) {
		pos.x += grow_horizontal == GROW_DIRECTION_BEGIN ? new_size.x - min.x
				: grow_horizontal == GROW_DIRECTION_BOTH ? floorf((new_size.x - min.x) / 2) : 0;
		new_size.x = min.x;
	}
	if (min.y > new_size.y) {
		pos.y += grow_vertical == GROW_DIRECTION_BEGIN ? new_size.y - min.y
				: grow_vertical == GROW_DIRECTION_BOTH ? floorf((new_size.y - min.y) / 2) : 0;
		new_size.y = min.y;
	}
	bool moved = pos != position, resized = new_size != size;
	if (!moved && !resized) {
		return;
	}
	position = pos;
	size = new_size;
	queue_redraw();
	if (resized) {
		_resized();
		_children_parent_resized();
		notification(NOTIFICATION_RESIZED);
		emit_signal("resized");
	}
}

void Control::_children_parent_resized() {
	bool container = Object::cast_to<Container>(this) != NULL;
	for (int i = 0; i < get_child_count(true); i++) {
		Control *c = Object::cast_to<Control>(get_child(i, true));
		// Containers place theirs when they sort, except internal ones such as scroll bars.
		if (c && !c->top_level && (!container || c->is_internal())) {
			c->_size_changed();
		}
	}
}

void Control::set_anchor(int p_side, float p_anchor, bool p_keep_offset) {
	ERR_FAIL_INDEX(p_side, 4);
	Vector2 area = get_parent_area_size();
	if (!p_keep_offset) {
		offset[p_side] += (anchor[p_side] - p_anchor) * (p_side % 2 ? area.y : area.x);
	}
	anchor[p_side] = p_anchor;
	_size_changed();
}

float Control::get_anchor(int p_side) const {
	ERR_FAIL_INDEX_V(p_side, 4, 0);
	return anchor[p_side];
}

void Control::set_offset(int p_side, float p_offset) {
	ERR_FAIL_INDEX(p_side, 4);
	offset[p_side] = p_offset;
	_size_changed();
}

float Control::get_offset(int p_side) const {
	ERR_FAIL_INDEX_V(p_side, 4, 0);
	return offset[p_side];
}

// Each preset's anchors, doubled: 0, 1 for the center, 2.
static const char preset_anchors[16][4] = { { 0, 0, 0, 0 }, { 2, 0, 2, 0 }, { 0, 2, 0, 2 }, { 2, 2, 2, 2 }, { 0, 1, 0, 1 },
	{ 1, 0, 1, 0 }, { 2, 1, 2, 1 }, { 1, 2, 1, 2 }, { 1, 1, 1, 1 }, { 0, 0, 0, 2 }, { 0, 0, 2, 0 }, { 2, 0, 2, 2 },
	{ 0, 2, 2, 2 }, { 1, 0, 1, 2 }, { 0, 1, 2, 1 }, { 0, 0, 2, 2 } };

void Control::set_anchors_preset(int p_preset, bool p_keep_offsets) {
	ERR_FAIL_INDEX(p_preset, 16);
	Vector2 area = get_parent_area_size();
	for (int i = 0; i < 4; i++) {
		float value = preset_anchors[p_preset][i] / 2.0f;
		if (!p_keep_offsets) {
			offset[i] += (anchor[i] - value) * (i % 2 ? area.y : area.x);
		}
		anchor[i] = value;
	}
	_size_changed();
}

void Control::set_offsets_preset(int p_preset, int p_mode, int p_margin) {
	ERR_FAIL_INDEX(p_preset, 16);
	Vector2 area = get_parent_area_size(), min = get_combined_minimum_size(), want = size;
	if (p_mode == PRESET_MODE_MINSIZE || p_mode == PRESET_MODE_KEEP_HEIGHT) {
		want.x = min.x;
	}
	if (p_mode == PRESET_MODE_MINSIZE || p_mode == PRESET_MODE_KEEP_WIDTH) {
		want.y = min.y;
	}
	for (int axis = 0; axis < 2; axis++) {
		float extent = axis ? area.y : area.x, length = axis ? want.y : want.x, from, to;
		int a = preset_anchors[p_preset][axis], b = preset_anchors[p_preset][axis + 2];
		if (a != b) {
			from = (float)p_margin;
			to = extent - p_margin;
		} else {
			from = a == 0 ? p_margin : a == 1 ? floorf((extent - length) / 2) : extent - length - p_margin;
			to = from + length;
		}
		offset[axis] = from - anchor[axis] * extent;
		offset[axis + 2] = to - anchor[axis + 2] * extent;
	}
	_size_changed();
}

void Control::set_anchors_and_offsets_preset(int p_preset, int p_mode, int p_margin) {
	set_anchors_preset(p_preset, true);
	set_offsets_preset(p_preset, p_mode, p_margin);
}

void Control::set_grow_direction_preset(int p_preset) {
	ERR_FAIL_INDEX(p_preset, 16);
	int directions[2];
	for (int axis = 0; axis < 2; axis++) {
		int a = preset_anchors[p_preset][axis], b = preset_anchors[p_preset][axis + 2];
		directions[axis] = a != b || a == 1 ? GROW_DIRECTION_BOTH : a == 2 ? GROW_DIRECTION_BEGIN : GROW_DIRECTION_END;
	}
	grow_horizontal = directions[0];
	grow_vertical = directions[1];
	_size_changed();
}

void Control::set_position(const Vector2 &p_position) {
	Vector2 d = p_position - position;
	offset[0] += d.x;
	offset[1] += d.y;
	offset[2] += d.x;
	offset[3] += d.y;
	_size_changed();
}

void Control::set_size(const Vector2 &p_size) {
	Vector2 area = get_parent_area_size(), s = p_size.max(get_combined_minimum_size());
	offset[0] = position.x - anchor[0] * area.x;
	offset[1] = position.y - anchor[1] * area.y;
	offset[2] = position.x + s.x - anchor[2] * area.x;
	offset[3] = position.y + s.y - anchor[3] * area.y;
	_size_changed();
}

void Control::_set_rect(const Rect2 &p_rect) {
	Vector2 end = p_rect.get_end();
	float edges[4] = { p_rect.position.x, p_rect.position.y, end.x, end.y };
	for (int i = 0; i < 4; i++) {
		anchor[i] = 0;
		offset[i] = edges[i];
	}
	_size_changed();
}

Vector2 Control::get_global_position() const {
	Vector2 out;
	for (const Node *n = this; n; n = n->get_parent()) {
		const Control *c = Object::cast_to<Control>(n);
		if (Object::cast_to<Window>(n)) {
			break;
		}
		if (c) {
			out += c->position;
			if (c->top_level) {
				break;
			}
		}
	}
	return out;
}

void Control::set_global_position(const Vector2 &p_position) {
	set_position(position + p_position - get_global_position());
}

void Control::set_custom_minimum_size(const Vector2 &p_size) {
	if (custom_minimum_size != p_size) {
		custom_minimum_size = p_size;
		update_minimum_size();
	}
}

Vector2 Control::get_combined_minimum_size() const {
	if (!minimum_valid) {
		Control *self = const_cast<Control *>(this);
		Vector2 min = _get_minimum_size();
		ScriptInstance *script = get_script_instance();
		if (script && script->has_method("_get_minimum_size")) {
			min = min.max(self->call("_get_minimum_size").as_vector2());
		}
		self->minimum_cache = min.max(custom_minimum_size).ceil();
		self->minimum_valid = true;
	}
	return minimum_cache;
}

void Control::update_minimum_size() {
	queue_redraw();
	for (Control *c = this; c; c = c->top_level ? NULL : c->get_parent_control()) {
		c->minimum_valid = false;
		if (!c->minimum_queued) {
			c->minimum_queued = true;
			minimum_queue.push_back(c->get_instance_id());
		}
	}
}

void Control::_flags_changed() {
	if (get_parent_control()) {
		get_parent_control()->_child_layout_changed();
	}
}

void Control::_visibility_changed() {
	if (get_parent_control() && !top_level) {
		get_parent_control()->_child_layout_changed();
	}
	Window *window = get_window();
	if (!is_visible() && window) {
		window->forget(this);
	}
}

static int get_depth(const Node *p_node) {
	int depth = 0;
	while ((p_node = p_node->get_parent()) != NULL) {
		depth++;
	}
	return depth;
}

void Control::flush_layout() {
	// Sorting changes sizes, which can change minimum sizes (wrapped text), which sort again.
	// The limit stops controls that never settle.
	for (int round = 0; round < 64 && (!minimum_queue.empty() || !sort_queue.empty()); round++) {
		std::vector<ObjectID> ids;
		ids.swap(minimum_queue);
		for (size_t i = 0; i < ids.size(); i++) {
			Control *c = ObjectDB::get_instance<Control>(ids[i]);
			if (!c) {
				continue;
			}
			c->minimum_queued = false;
			Vector2 min = c->get_combined_minimum_size();
			if (min != c->last_minimum) {
				c->last_minimum = min;
				c->emit_signal("minimum_size_changed");
				if (c->get_parent_control() && !c->top_level) {
					c->get_parent_control()->_child_layout_changed();
				}
			}
			Container *parent = Object::cast_to<Container>(c->get_parent());
			if (!parent || c->top_level || c->is_internal()) {
				c->_size_changed();
			}
		}
		// Parents first, as they size the containers in them.
		std::vector<std::pair<int, ObjectID> > sorts;
		for (size_t i = 0; i < sort_queue.size(); i++) {
			Container *c = ObjectDB::get_instance<Container>(sort_queue[i]);
			if (c) {
				sorts.push_back(std::make_pair(get_depth(c), sort_queue[i]));
			}
		}
		sort_queue.clear();
		std::stable_sort(sorts.begin(), sorts.end());
		for (size_t i = 0; i < sorts.size(); i++) {
			Container *c = ObjectDB::get_instance<Container>(sorts[i].second);
			if (c && c->sort_queued) {
				c->_sort();
			}
		}
	}
}

// Control: input

void Control::accept_event() {
	if (get_window()) {
		get_window()->set_input_as_handled();
	}
}

void Control::grab_focus() {
	ERR_FAIL_COND_MSG(!is_inside_tree(), "The control must be inside the tree.");
	if (get_window() && focus_mode != FOCUS_NONE && can_focus()) {
		get_window()->gui_set_focus(this);
	}
}

void Control::release_focus() {
	if (has_focus()) {
		get_window()->gui_release_focus();
	}
}

bool Control::has_focus() const {
	return get_window() && get_window()->gui_get_focus_owner() == this;
}

bool Control::is_hovered_by_mouse() const {
	return get_window() && get_window()->get_hovered() == this;
}

Control *Control::find_next_valid_focus() const {
	return get_window() ? get_window()->find_focus(const_cast<Control *>(this), true) : NULL;
}

Control *Control::find_prev_valid_focus() const {
	return get_window() ? get_window()->find_focus(const_cast<Control *>(this), false) : NULL;
}

Vector2 Control::get_local_mouse_position() const {
	return get_window() ? get_window()->get_mouse_position() - get_global_position() : Vector2();
}

// Control: themes

void Control::_theme_changed() {
	Window *window = get_window();
	minimum_valid = false;
	update_minimum_size();
	if (window) {
		ThemeDB::bump_generation(); // The window tells every control.
	}
}

void Control::_set_theme_bind(const Ref<Theme> &p_theme) {
	theme = p_theme;
	_theme_changed();
}

void Control::set_theme_override(int p_data_type, const StringName &p_name, const Variant &p_value) {
	ERR_FAIL_INDEX(p_data_type, Theme::DATA_TYPE_MAX);
	OrderedHashMap<StringName, Variant> *&map = overrides[p_data_type];
	if (!map) {
		map = new OrderedHashMap<StringName, Variant>;
	}
	if (p_value.is_nil() || (p_value.get_type() == Variant::OBJECT && !p_value.as_object())) {
		map->erase(p_name);
	} else {
		map->insert(p_name, p_value);
	}
	update_minimum_size();
	_child_layout_changed(); // Separations and margins move the children.
	notification(NOTIFICATION_THEME_CHANGED);
}

bool Control::has_theme_override(int p_data_type, const StringName &p_name) const {
	ERR_FAIL_INDEX_V(p_data_type, Theme::DATA_TYPE_MAX, false);
	return overrides[p_data_type] && overrides[p_data_type]->has(p_name);
}

static bool find_in_theme(const Ref<Theme> &p_theme, int p_data_type, const StringName &p_name,
		const std::vector<StringName> &p_types, Variant &r_value) {
	if (p_theme.is_null()) {
		return false;
	}
	for (size_t i = 0; i < p_types.size(); i++) {
		const Variant *v = p_theme->find_item(p_data_type, p_name, p_types[i]);
		if (v) {
			r_value = *v;
			return true;
		}
	}
	return false;
}

bool Control::_is_light() const {
	for (const Node *n = this; n; n = n->get_parent()) {
		const Control *c = Object::cast_to<Control>(n);
		if (c && c->theme.is_valid() && c->theme->find_item(Theme::DATA_TYPE_COLOR, "font_color", "Label")) {
			return c->theme->is_light();
		}
	}
	Ref<Theme> theme = ThemeDB::get_default_theme();
	return theme.is_valid() && theme->is_light();
}

bool Control::_get_theme_item(int p_data_type, const StringName &p_name, const StringName &p_type, Variant &r_value) const {
	StringName own = get_class_name();
	if ((p_type.is_empty() || p_type == own || p_type == theme_type_variation) && overrides[p_data_type]) {
		const Variant *v = overrides[p_data_type]->getptr(p_name);
		if (v) {
			r_value = *v;
			return true;
		}
	}
	std::vector<StringName> types;
	StringName type = p_type;
	if (type.is_empty() || type == own) {
		// The variation and what it is based on, then the class and its parents.
		for (StringName v = theme_type_variation; !v.is_empty() && types.size() < 16;) {
			types.push_back(v);
			StringName base;
			for (const Node *n = this; n && base.is_empty(); n = n->get_parent()) {
				const Control *c = Object::cast_to<Control>(n);
				if (c && c->theme.is_valid()) {
					base = c->theme->get_type_variation_base(v);
				}
			}
			if (base.is_empty() && ThemeDB::get_default_theme().is_valid()) {
				base = ThemeDB::get_default_theme()->get_type_variation_base(v);
			}
			v = base;
		}
		type = own;
	}
	static StringName control("Control"), check_button("CheckButton"), check_box("CheckBox");
	for (; !type.is_empty() && type != control; type = ClassDB::get_parent_class(type)) {
		types.push_back(type);
		if (type == check_button) { // Themes style CheckBox and forget this one.
			types.push_back(check_box);
		}
	}
	for (const Node *n = this; n; n = n->get_parent()) {
		const Control *c = Object::cast_to<Control>(n);
		if (c && find_in_theme(c->theme, p_data_type, p_name, types, r_value)) {
			return true;
		}
	}
	return find_in_theme(ThemeDB::get_default_theme(), p_data_type, p_name, types, r_value) ||
			find_in_theme(ThemeDB::get_fallback_theme(_is_light()), p_data_type, p_name, types, r_value);
}

Color Control::get_theme_color(const StringName &p_name, const StringName &p_type) const {
	Variant v;
	return _get_theme_item(Theme::DATA_TYPE_COLOR, p_name, p_type, v) ? v.as_color() : Color(1, 1, 1, 1);
}

int Control::get_theme_constant(const StringName &p_name, const StringName &p_type) const {
	Variant v;
	return _get_theme_item(Theme::DATA_TYPE_CONSTANT, p_name, p_type, v) ? v.as_int32() : 0;
}

Ref<Font> Control::get_theme_font(const StringName &p_name, const StringName &p_type) const {
	Variant v;
	if (_get_theme_item(Theme::DATA_TYPE_FONT, p_name, p_type, v)) {
		return Ref<Font>(v);
	}
	for (const Node *n = this; n; n = n->get_parent()) {
		const Control *c = Object::cast_to<Control>(n);
		if (c && c->theme.is_valid() && c->theme->get_default_font().is_valid()) {
			return c->theme->get_default_font();
		}
	}
	Ref<Theme> theme = ThemeDB::get_default_theme();
	return theme.is_valid() && theme->get_default_font().is_valid() ? theme->get_default_font()
			: ThemeDB::get_fallback_theme(false)->get_default_font();
}

int Control::get_theme_font_size(const StringName &p_name, const StringName &p_type) const {
	Variant v;
	if (_get_theme_item(Theme::DATA_TYPE_FONT_SIZE, p_name, p_type, v) && v.as_int() > 0) {
		return v.as_int32();
	}
	for (const Node *n = this; n; n = n->get_parent()) {
		const Control *c = Object::cast_to<Control>(n);
		if (c && c->theme.is_valid() && c->theme->get_default_font_size() > 0) {
			return c->theme->get_default_font_size();
		}
	}
	Ref<Theme> theme = ThemeDB::get_default_theme();
	return theme.is_valid() && theme->get_default_font_size() > 0 ? theme->get_default_font_size()
			: ThemeDB::get_fallback_theme(false)->get_default_font_size();
}

Ref<Texture2D> Control::get_theme_icon(const StringName &p_name, const StringName &p_type) const {
	Variant v;
	if (_get_theme_item(Theme::DATA_TYPE_ICON, p_name, p_type, v)) {
		return Ref<Texture2D>(v);
	}
	return ThemeDB::get_builtin_icon(p_name.str(), _is_light(), get_theme_accent());
}

Ref<StyleBox> Control::get_theme_stylebox(const StringName &p_name, const StringName &p_type) const {
	Variant v;
	if (_get_theme_item(Theme::DATA_TYPE_STYLEBOX, p_name, p_type, v)) {
		return Ref<StyleBox>(v);
	}
	return Ref<StyleBox>(memnew(StyleBoxEmpty));
}

#define BIND_SIDE(m_name)                                                                                    \
	ClassDB::bind_method(D_METHOD("set_anchor_" #m_name, "anchor"), &Control::set_anchor_##m_name);          \
	ClassDB::bind_method(D_METHOD("get_anchor_" #m_name), &Control::get_anchor_##m_name);                    \
	ClassDB::bind_method(D_METHOD("set_offset_" #m_name, "offset"), &Control::set_offset_##m_name);          \
	ClassDB::bind_method(D_METHOD("get_offset_" #m_name), &Control::get_offset_##m_name);                    \
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "anchor_" #m_name), "set_anchor_" #m_name, "get_anchor_" #m_name); \
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "offset_" #m_name), "set_offset_" #m_name, "get_offset_" #m_name)

#define BIND_THEME_LOOKUP(m_name)                                                                                          \
	ClassDB::bind_method(D_METHOD("get_theme_" #m_name, "name", "theme_type"), &Control::get_theme_##m_name, "");          \
	ClassDB::bind_method(D_METHOD("add_theme_" #m_name "_override", "name", #m_name), &Control::add_theme_##m_name##_override); \
	ClassDB::bind_method(D_METHOD("remove_theme_" #m_name "_override", "name"), &Control::remove_theme_##m_name##_override)

void Control::_bind_methods() {
	BIND_SIDE(left);
	BIND_SIDE(top);
	BIND_SIDE(right);
	BIND_SIDE(bottom);
	ClassDB::bind_method(D_METHOD("set_anchor", "side", "anchor", "keep_offset"), &Control::set_anchor, false);
	ClassDB::bind_method(D_METHOD("get_anchor", "side"), &Control::get_anchor);
	ClassDB::bind_method(D_METHOD("set_offset", "side", "offset"), &Control::set_offset);
	ClassDB::bind_method(D_METHOD("get_offset", "side"), &Control::get_offset);
	ClassDB::bind_method(D_METHOD("set_anchors_preset", "preset", "keep_offsets"), &Control::set_anchors_preset, false);
	ClassDB::bind_method(D_METHOD("set_offsets_preset", "preset", "resize_mode", "margin"), &Control::set_offsets_preset, 0, 0);
	ClassDB::bind_method(D_METHOD("set_anchors_and_offsets_preset", "preset", "resize_mode", "margin"),
			&Control::set_anchors_and_offsets_preset, 0, 0);
	ClassDB::bind_method(D_METHOD("set_grow_direction_preset", "preset"), &Control::set_grow_direction_preset);
	UI_BIND(Control, Variant::VECTOR2, position);
	UI_BIND(Control, Variant::VECTOR2, size);
	UI_BIND(Control, Variant::VECTOR2, global_position);
	UI_BIND(Control, Variant::VECTOR2, custom_minimum_size);
	UI_BIND_ENUM(Control, grow_horizontal, "Begin,End,Both");
	UI_BIND_ENUM(Control, grow_vertical, "Begin,End,Both");
	UI_BIND_ENUM(Control, size_flags_horizontal, "ShrinkBegin:0,Fill:1,Expand:2,ExpandFill:3,ShrinkCenter:4,ShrinkEnd:8");
	UI_BIND_ENUM(Control, size_flags_vertical, "ShrinkBegin:0,Fill:1,Expand:2,ExpandFill:3,ShrinkCenter:4,ShrinkEnd:8");
	UI_BIND(Control, Variant::FLOAT, size_flags_stretch_ratio);
	UI_BIND_ENUM(Control, mouse_filter, "Stop,Pass,Ignore");
	UI_BIND_ENUM(Control, focus_mode, "None,Click,All");
	UI_BIND_ENUM(Control, mouse_default_cursor_shape,
			"Arrow,IBeam,PointingHand,Cross,Wait,Busy,Drag,CanDrop,Forbidden,VSize,HSize,BDiagSize,FDiagSize,Move,VSplit,HSplit,Help");
	UI_BIND_BOOL(Control, clip_contents);
	UI_BIND(Control, Variant::STRING, tooltip_text);
	UI_BIND_RES(Control, theme, "Theme");
	UI_BIND(Control, Variant::STRING_NAME, theme_type_variation);
	ClassDB::bind_method(D_METHOD("reset_size"), &Control::reset_size);
	ClassDB::bind_method(D_METHOD("get_rect"), &Control::get_rect);
	ClassDB::bind_method(D_METHOD("get_global_rect"), &Control::get_global_rect);
	ClassDB::bind_method(D_METHOD("get_parent_control"), &Control::get_parent_control);
	ClassDB::bind_method(D_METHOD("get_minimum_size"), &Control::get_minimum_size);
	ClassDB::bind_method(D_METHOD("get_combined_minimum_size"), &Control::get_combined_minimum_size);
	ClassDB::bind_method(D_METHOD("update_minimum_size"), &Control::update_minimum_size);
	ClassDB::bind_method(D_METHOD("accept_event"), &Control::accept_event);
	ClassDB::bind_method(D_METHOD("grab_focus"), &Control::grab_focus);
	ClassDB::bind_method(D_METHOD("release_focus"), &Control::release_focus);
	ClassDB::bind_method(D_METHOD("has_focus"), &Control::has_focus);
	ClassDB::bind_method(D_METHOD("find_next_valid_focus"), &Control::find_next_valid_focus);
	ClassDB::bind_method(D_METHOD("find_prev_valid_focus"), &Control::find_prev_valid_focus);
	ClassDB::bind_method(D_METHOD("get_local_mouse_position"), &Control::get_local_mouse_position);
	BIND_THEME_LOOKUP(color);
	BIND_THEME_LOOKUP(constant);
	BIND_THEME_LOOKUP(font);
	BIND_THEME_LOOKUP(font_size);
	BIND_THEME_LOOKUP(icon);
	BIND_THEME_LOOKUP(stylebox);

	ADD_SIGNAL(MethodInfo("resized"));
	ADD_SIGNAL(MethodInfo("minimum_size_changed"));
	ADD_SIGNAL(MethodInfo("gui_input", PropertyInfo(Variant::OBJECT, "event")));
	ADD_SIGNAL(MethodInfo("mouse_entered"));
	ADD_SIGNAL(MethodInfo("mouse_exited"));
	ADD_SIGNAL(MethodInfo("focus_entered"));
	ADD_SIGNAL(MethodInfo("focus_exited"));
	ADD_SIGNAL(MethodInfo("theme_changed"));

	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_TOP_LEFT);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_TOP_RIGHT);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_BOTTOM_LEFT);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_BOTTOM_RIGHT);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_CENTER_LEFT);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_CENTER_TOP);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_CENTER_RIGHT);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_CENTER_BOTTOM);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_CENTER);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_LEFT_WIDE);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_TOP_WIDE);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_RIGHT_WIDE);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_BOTTOM_WIDE);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_VCENTER_WIDE);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_HCENTER_WIDE);
	BIND_ENUM_CONSTANT(LayoutPreset, PRESET_FULL_RECT);
	BIND_ENUM_CONSTANT(SizeFlags, SIZE_SHRINK_BEGIN);
	BIND_ENUM_CONSTANT(SizeFlags, SIZE_FILL);
	BIND_ENUM_CONSTANT(SizeFlags, SIZE_EXPAND);
	BIND_ENUM_CONSTANT(SizeFlags, SIZE_EXPAND_FILL);
	BIND_ENUM_CONSTANT(SizeFlags, SIZE_SHRINK_CENTER);
	BIND_ENUM_CONSTANT(SizeFlags, SIZE_SHRINK_END);
}

// Container

Container::Container() :
		sort_queued(false) {
	set_mouse_filter(MOUSE_FILTER_PASS);
}

void Container::queue_sort() {
	if (!sort_queued) {
		sort_queued = true;
		sort_queue.push_back(get_instance_id());
		queue_redraw();
	}
}

void Container::_sort() {
	sort_queued = false;
	notification(NOTIFICATION_PRE_SORT_CHILDREN);
	_sort_children();
	notification(NOTIFICATION_SORT_CHILDREN);
	emit_signal("sort_children");
}

void Container::_child_layout_changed() {
	update_minimum_size();
	queue_sort();
}

void Container::add_child_notify(Node *p_child) {
	if (Object::cast_to<Control>(p_child)) {
		_child_layout_changed();
	}
}

void Container::remove_child_notify(Node *p_child) {
	if (Object::cast_to<Control>(p_child)) {
		_child_layout_changed();
	}
}

void Container::move_child_notify(Node *p_child) {
	queue_sort();
}

void Container::_get_sortable(std::vector<Control *> &r_children) const {
	for (int i = 0; i < get_child_count(); i++) {
		Control *c = Object::cast_to<Control>(get_child(i));
		if (c && c->is_visible() && !c->is_top_level() && !c->is_queued_for_deletion()) {
			r_children.push_back(c);
		}
	}
}

void Container::fit_child_in_rect(Control *p_child, const Rect2 &p_rect) {
	ERR_FAIL_COND(!p_child || p_child->get_parent() != this);
	Vector2 min = p_child->get_combined_minimum_size();
	Rect2 r = p_rect;
	int h = p_child->get_size_flags_horizontal(), v = p_child->get_size_flags_vertical();
	if (!(h & SIZE_FILL)) {
		r.size.x = min.x;
		r.position.x += h & SIZE_SHRINK_END ? p_rect.size.x - min.x : h & SIZE_SHRINK_CENTER ? floorf((p_rect.size.x - min.x) / 2) : 0;
	}
	if (!(v & SIZE_FILL)) {
		r.size.y = min.y;
		r.position.y += v & SIZE_SHRINK_END ? p_rect.size.y - min.y : v & SIZE_SHRINK_CENTER ? floorf((p_rect.size.y - min.y) / 2) : 0;
	}
	p_child->_set_rect(r);
}

void Container::_bind_methods() {
	ClassDB::bind_method(D_METHOD("queue_sort"), &Container::queue_sort);
	ClassDB::bind_method(D_METHOD("fit_child_in_rect", "child", "rect"), &Container::fit_child_in_rect);
	ADD_SIGNAL(MethodInfo("sort_children"));
}
