// theme.cpp - Theme and ThemeDB (see resources.h).

#include "canvas.h"
#include "resources.h"

#include <math.h>

// Theme

static const char *const data_type_names[Theme::DATA_TYPE_MAX] = { "colors", "constants", "fonts", "font_sizes", "icons",
	"styles" };

void Theme::theme_changed() {
	ThemeDB::bump_generation();
	emit_changed();
}

void Theme::set_item(int p_data_type, const StringName &p_name, const StringName &p_theme_type, const Variant &p_value) {
	ERR_FAIL_INDEX(p_data_type, DATA_TYPE_MAX);
	items[p_data_type][p_theme_type].insert(p_name, p_value);
	theme_changed();
}

const Variant *Theme::find_item(int p_data_type, const StringName &p_name, const StringName &p_theme_type) const {
	ERR_FAIL_INDEX_V(p_data_type, DATA_TYPE_MAX, NULL);
	const Items *type = items[p_data_type].getptr(p_theme_type);
	return type ? type->getptr(p_name) : NULL;
}

void Theme::clear_item(int p_data_type, const StringName &p_name, const StringName &p_theme_type) {
	ERR_FAIL_INDEX(p_data_type, DATA_TYPE_MAX);
	Items *type = items[p_data_type].getptr(p_theme_type);
	if (type && type->erase(p_name)) {
		theme_changed();
	}
}

static bool split_item_path(const String &p_path, StringName &r_type, int &r_data_type, StringName &r_name) {
	std::vector<String> parts = str_split(p_path, "/");
	if (parts.size() != 3) {
		return false;
	}
	for (int i = 0; i < Theme::DATA_TYPE_MAX; i++) {
		if (parts[1] == data_type_names[i]) {
			r_type = parts[0];
			r_data_type = i;
			r_name = parts[2];
			return true;
		}
	}
	return false;
}

bool Theme::_set(const StringName &p_name, const Variant &p_value) {
	StringName type, name;
	int data_type;
	if (!split_item_path(p_name.str(), type, data_type, name)) {
		std::vector<String> parts = str_split(p_name.str(), "/");
		if (parts.size() == 2 && parts[1] == "base_type") {
			set_type_variation(parts[0], p_value.as_string_name());
			return true;
		}
		return false;
	}
	if (data_type == DATA_TYPE_STYLEBOX && !p_value.as_object()) {
		// No style: nothing is drawn, rather than what a parent class has.
		Ref<StyleBoxEmpty> none = memnew(StyleBoxEmpty);
		none->set_content_margin_all(4);
		set_item(data_type, name, type, none);
		return true;
	}
	if (data_type == DATA_TYPE_COLOR && type == "TextEdit" && name == "code_folding_color") {
		return true; // Left from Godot 3, and as dark as the background in the dark themes. CodeEdit has its own.
	}
	if (data_type >= DATA_TYPE_FONT && data_type != DATA_TYPE_FONT_SIZE && !p_value.as_object()) {
		return true;
	}
	set_item(data_type, name, type, p_value);
	return true;
}

bool Theme::_get(const StringName &p_name, Variant &r_ret) const {
	StringName type, name;
	int data_type;
	if (!split_item_path(p_name.str(), type, data_type, name)) {
		return false;
	}
	const Variant *v = find_item(data_type, name, type);
	if (v) {
		r_ret = *v;
	}
	return v != NULL;
}

void Theme::set_type_variation(const StringName &p_type, const StringName &p_base) {
	variations.insert(p_type, p_base);
	theme_changed();
}

StringName Theme::get_type_variation_base(const StringName &p_type) const {
	const StringName *base = variations.getptr(p_type);
	return base ? *base : StringName();
}

void Theme::merge_with(const Ref<Theme> &p_other) {
	ERR_FAIL_COND(p_other.is_null());
	for (int d = 0; d < DATA_TYPE_MAX; d++) {
		const OrderedHashMap<StringName, Items> &from = p_other->items[d];
		for (int t = from.first(); t != -1; t = from.next(t)) {
			const Items &list = from.value_at(t);
			for (int i = list.first(); i != -1; i = list.next(i)) {
				items[d][from.key_at(t)].insert(list.key_at(i), list.value_at(i));
			}
		}
	}
	for (int i = p_other->variations.first(); i != -1; i = p_other->variations.next(i)) {
		variations.insert(p_other->variations.key_at(i), p_other->variations.value_at(i));
	}
	if (p_other->default_font.is_valid()) {
		default_font = p_other->default_font;
	}
	if (p_other->default_font_size > 0) {
		default_font_size = p_other->default_font_size;
	}
	theme_changed();
}

bool Theme::is_light() const {
	const Variant *v = find_item(DATA_TYPE_COLOR, "font_color", "Label");
	return v && v->as_color().get_luminance() < 0.5f;
}

#define BIND_THEME_ITEM(m_name)                                                                                       \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "name", "theme_type", #m_name), &Theme::set_##m_name);              \
	ClassDB::bind_method(D_METHOD("get_" #m_name, "name", "theme_type"), &Theme::get_##m_name);                       \
	ClassDB::bind_method(D_METHOD("has_" #m_name, "name", "theme_type"), &Theme::has_##m_name);                       \
	ClassDB::bind_method(D_METHOD("clear_" #m_name, "name", "theme_type"), &Theme::clear_##m_name)

void Theme::_bind_methods() {
	BIND_THEME_ITEM(color);
	BIND_THEME_ITEM(constant);
	BIND_THEME_ITEM(font);
	BIND_THEME_ITEM(font_size);
	BIND_THEME_ITEM(icon);
	BIND_THEME_ITEM(stylebox);
	UI_BIND_RES(Theme, default_font, "Font");
	UI_BIND(Theme, Variant::INT, default_font_size);
	ClassDB::bind_method(D_METHOD("set_type_variation", "theme_type", "base_type"), &Theme::set_type_variation);
	ClassDB::bind_method(D_METHOD("get_type_variation_base", "theme_type"), &Theme::get_type_variation_base);
	ClassDB::bind_method(D_METHOD("merge_with", "other"), &Theme::merge_with);
}

// ThemeDB

namespace {

struct ThemeState {
	Ref<Theme> theme, fallback[2];
	bool loaded;
	OrderedHashMap<String, Ref<Texture2D> > icons;
	ThemeState() :
			loaded(false) {}
};

} // namespace

static ThemeState *theme_state = NULL;
static int theme_generation = 0;

static ThemeState &state() {
	if (!theme_state) {
		theme_state = new ThemeState;
	}
	return *theme_state;
}

void ThemeDB::cleanup() {
	ThemeState *old = theme_state;
	theme_state = NULL;
	delete old;
	bump_generation();
}

int ThemeDB::get_generation() {
	return theme_generation;
}

void ThemeDB::bump_generation() {
	theme_generation++;
	Canvas::queue_redraw();
}

struct Accent {
	const char *name;
	const char *file; // The ending of the theme's file name.
};
static const Accent accents[] = { { "Blue", "" }, { "Blurple", "_blurple" }, { "Cyan", "_cyan" }, { "Green", "_green" },
	{ "Grey", "_grey" }, { "Mint", "_lightgreen" }, { "Orange", "_orange" }, { "Pink", "_pink" }, { "Purple", "_purple" },
	{ "Red", "_red" }, { "Teal", "_teal" }, { "Yellow", "_yellow" } };
static const int ACCENT_COUNT = sizeof(accents) / sizeof(accents[0]);

Array ThemeDB::get_theme_names() {
	Array out;
	out.push_back("System");
	for (int light = 1; light >= 0; light--) {
		for (int i = 0; i < ACCENT_COUNT; i++) {
			out.push_back(String(light ? "Light " : "Dark ") + accents[i].name);
		}
	}
	return out;
}

Ref<Theme> ThemeDB::load_named(const String &p_name) {
	std::vector<String> parts = str_split(str_to_lower(str_strip_edges(p_name)), " ", false);
	if (parts.empty()) {
		return Ref<Theme>();
	}
	if (parts[0] == "system") {
		parts[0] = Render::is_available() && Render::call("is_dark_mode").as_bool() ? "dark" : "light";
	}
	if ((parts[0] == "light" || parts[0] == "dark") && parts.size() <= 2) {
		for (int i = 0; i < ACCENT_COUNT; i++) {
			if (parts.size() < 2 || parts[1] == str_to_lower(accents[i].name)) {
				return ResourceLoader::load_resource("bubblert://UI/Theme/" + parts[0] + accents[i].file + ".tres", true);
			}
		}
	}
	return Ref<Theme>();
}

Ref<Theme> ThemeDB::get_default_theme() {
	if (!state().loaded) {
		state().loaded = true;
		Ref<Theme> theme = load_named("System");
		state().theme = theme;
	}
	return state().theme;
}

void ThemeDB::set_default_theme(const Ref<Theme> &p_theme) {
	state().loaded = true;
	state().theme = p_theme;
	bump_generation();
}

bool ThemeDB::use_theme(const String &p_name) {
	Ref<Theme> theme = load_named(p_name);
	ERR_FAIL_COND_V_MSG(theme.is_null(), false, "There is no theme named '" + p_name + "', or the bubblert library is not installed.");
	set_default_theme(theme);
	return true;
}

static Ref<StyleBox> flat(const Color &p_color, int p_radius, float p_h, float p_v, const Color &p_border = Color(0, 0, 0, 0),
		int p_border_width = 0) {
	Ref<StyleBoxFlat> s = memnew(StyleBoxFlat);
	s->set_bg_color(p_color);
	s->set_corner_radius_all(p_radius);
	s->set_border_color(p_border);
	s->set_border_width_all(p_border_width);
	s->set_content_margin(SIDE_LEFT, p_h);
	s->set_content_margin(SIDE_RIGHT, p_h);
	s->set_content_margin(SIDE_TOP, p_v);
	s->set_content_margin(SIDE_BOTTOM, p_v);
	return s;
}

static Ref<StyleBox> empty_box(float p_h, float p_v) {
	Ref<StyleBoxEmpty> s = memnew(StyleBoxEmpty);
	s->set_content_margin(SIDE_LEFT, p_h);
	s->set_content_margin(SIDE_RIGHT, p_h);
	s->set_content_margin(SIDE_TOP, p_v);
	s->set_content_margin(SIDE_BOTTOM, p_v);
	return s;
}

Ref<Theme> ThemeDB::get_fallback_theme(bool p_light) {
	Ref<Theme> &out = state().fallback[p_light];
	if (out.is_valid()) {
		return out;
	}
	Ref<Theme> t = memnew(Theme);
	out = t;
	const Color ink = p_light ? Color(0.13f, 0.14f, 0.16f) : Color(1, 1, 1);
	const Color back = p_light ? Color(1, 1, 1) : Color(0, 0, 0);
	const Color accent(0.12f, 0.66f, 0.89f);
	const Color dim(ink.r, ink.g, ink.b, 0.5f), line(ink.r, ink.g, ink.b, 0.25f), none(0, 0, 0, 0);
	const Color panel = p_light ? Color(0.96f, 0.96f, 0.97f) : Color(0.19f, 0.2f, 0.22f);
	const Color button = p_light ? Color(0.86f, 0.87f, 0.89f) : Color(0.29f, 0.3f, 0.33f);

	Ref<Font> font = memnew(Font);
	t->set_default_font(font);
	t->set_default_font_size(14);

	t->set_color("background_color", "Window", p_light ? Color(0.91f, 0.92f, 0.93f) : Color(0.15f, 0.155f, 0.17f));

	static const char *const buttons[] = { "Button", "MenuButton", "OptionButton", "CheckBox", "CheckButton" };
	for (int i = 0; i < 5; i++) {
		StringName type(buttons[i]);
		t->set_color("font_color", type, ink);
		t->set_color("font_hover_color", type, ink);
		t->set_color("font_pressed_color", type, ink);
		t->set_color("font_hover_pressed_color", type, ink);
		t->set_color("font_focus_color", type, ink);
		t->set_color("font_disabled_color", type, dim);
		t->set_constant("h_separation", type, i < 3 ? 4 : 6);
	}
	t->set_stylebox("normal", "Button", flat(button, 4, 8, 5));
	t->set_stylebox("hover", "Button", flat(button.lerp(ink, 0.12f), 4, 8, 5));
	t->set_stylebox("pressed", "Button", flat(accent, 4, 8, 5));
	t->set_stylebox("hover_pressed", "Button", flat(accent.lerp(Color(1, 1, 1), 0.15f), 4, 8, 5));
	t->set_stylebox("disabled", "Button", flat(Color(button.r, button.g, button.b, 0.5f), 4, 8, 5));
	t->set_stylebox("focus", "Button", flat(none, 4, 8, 5, accent, 1));
	static const char *const states[] = { "normal", "hover", "pressed", "hover_pressed", "disabled", "focus" };
	for (int i = 0; i < 6; i++) {
		t->set_stylebox(states[i], "CheckBox", empty_box(4, 4));
		t->set_stylebox(states[i], "CheckButton", empty_box(4, 4));
	}
	t->set_stylebox("focus", "CheckBox", flat(none, 4, 4, 4, accent, 1));
	t->set_stylebox("focus", "CheckButton", flat(none, 4, 4, 4, accent, 1));
	t->set_constant("arrow_margin", "OptionButton", 6);

	t->set_color("font_color", "Label", ink);
	t->set_color("font_shadow_color", "Label", none);
	t->set_constant("shadow_offset_x", "Label", 1);
	t->set_constant("shadow_offset_y", "Label", 1);
	t->set_constant("line_spacing", "Label", 3);
	t->set_stylebox("normal", "Label", empty_box(0, 0));

	static const char *const edits[] = { "LineEdit", "TextEdit" };
	for (int i = 0; i < 2; i++) {
		StringName type(edits[i]);
		t->set_color("font_color", type, ink);
		t->set_color("font_selected_color", type, Color(1, 1, 1));
		t->set_color("font_uneditable_color", type, dim);
		t->set_color("font_readonly_color", type, dim);
		t->set_color("font_placeholder_color", type, dim);
		t->set_color("caret_color", type, ink);
		t->set_color("selection_color", type, accent);
		t->set_color("clear_button_color", type, ink);
		t->set_color("clear_button_color_pressed", type, accent);
		t->set_constant("minimum_character_width", type, 4);
		t->set_constant("caret_width", type, 1);
		t->set_constant("line_spacing", type, 4);
		t->set_stylebox("normal", type, flat(back.lerp(panel, p_light ? 0 : 0.6f), 4, 6, 5, line, 1));
		t->set_stylebox("read_only", type, flat(panel, 4, 6, 5, line, 1));
		t->set_stylebox("focus", type, flat(none, 4, 6, 5, accent, 1));
	}

	t->set_color("current_line_color", "TextEdit", Color(ink.r, ink.g, ink.b, 0.07f));
	t->set_color("line_number_color", "CodeEdit", Color(ink.r, ink.g, ink.b, 0.45f));
	t->set_color("line_length_guideline_color", "CodeEdit", Color(ink.r, ink.g, ink.b, 0.15f));
	t->set_color("code_folding_color", "CodeEdit", Color(ink.r, ink.g, ink.b, 0.65f));
	t->set_color("folded_code_region_color", "CodeEdit", Color(0.68f, 0.46f, 0.77f, 0.2f));
	t->set_color("breakpoint_color", "CodeEdit", Color(0.9f, 0.29f, 0.3f));
	t->set_color("bookmark_color", "CodeEdit", Color(0.35f, 0.55f, 1.0f));
	t->set_color("executing_line_color", "CodeEdit", p_light ? Color(0.85f, 0.65f, 0) : Color(0.98f, 0.89f, 0.27f));
	t->set_color("brace_mismatch_color", "CodeEdit", Color(1, 0.2f, 0.2f));
	t->set_color("completion_background_color", "CodeEdit", panel);
	t->set_color("completion_selected_color", "CodeEdit", Color(accent.r, accent.g, accent.b, 0.6f));
	t->set_color("completion_existing_color", "CodeEdit", Color(ink.r, ink.g, ink.b, 0.15f));
	t->set_color("completion_scroll_color", "CodeEdit", Color(ink.r, ink.g, ink.b, 0.3f));
	t->set_color("completion_scroll_hovered_color", "CodeEdit", Color(ink.r, ink.g, ink.b, 0.45f));
	t->set_stylebox("completion", "CodeEdit", flat(panel, 0, 1, 1, line, 1));
	t->set_constant("completion_lines", "CodeEdit", 7);
	t->set_constant("completion_max_width", "CodeEdit", 50);
	t->set_constant("completion_scroll_width", "CodeEdit", 6);

	t->set_stylebox("panel", "Panel", flat(panel, 4, 6, 6));
	t->set_stylebox("panel", "PanelContainer", flat(panel, 4, 6, 6));
	t->set_stylebox("panel", "Popup", flat(panel, 4, 6, 6, line, 1));
	t->set_stylebox("panel", "PopupMenu", flat(panel, 4, 5, 5, line, 1));
	t->set_stylebox("hover", "PopupMenu", flat(accent, 3, 0, 0));
	Ref<StyleBoxLine> rule = memnew(StyleBoxLine);
	rule->set_color(line);
	t->set_stylebox("separator", "PopupMenu", rule);
	t->set_stylebox("separator", "HSeparator", rule);
	Ref<StyleBoxLine> vertical = memnew(StyleBoxLine);
	vertical->set_color(line);
	vertical->set_vertical(true);
	t->set_stylebox("separator", "VSeparator", vertical);
	t->set_constant("separation", "HSeparator", 4);
	t->set_constant("separation", "VSeparator", 4);
	t->set_color("font_color", "PopupMenu", ink);
	t->set_color("font_hover_color", "PopupMenu", p_light ? Color(1, 1, 1) : ink);
	t->set_color("font_disabled_color", "PopupMenu", dim);
	t->set_color("font_separator_color", "PopupMenu", dim);
	t->set_constant("v_separation", "PopupMenu", 6);
	t->set_constant("h_separation", "PopupMenu", 6);
	t->set_constant("item_start_padding", "PopupMenu", 6);
	t->set_constant("item_end_padding", "PopupMenu", 6);
	t->set_stylebox("panel", "TooltipPanel", flat(p_light ? Color(1, 1, 1) : Color(0.1f, 0.1f, 0.11f), 3, 7, 4, line, 1));
	t->set_color("font_color", "TooltipLabel", ink);

	t->set_stylebox("panel", "ItemList", flat(back.lerp(panel, p_light ? 0 : 0.6f), 4, 4, 4, line, 1));
	t->set_stylebox("focus", "ItemList", flat(none, 4, 4, 4, accent, 1));
	t->set_stylebox("hovered", "ItemList", flat(Color(ink.r, ink.g, ink.b, 0.1f), 3, 0, 0));
	t->set_stylebox("selected", "ItemList", flat(accent, 3, 0, 0));
	t->set_stylebox("selected_focus", "ItemList", flat(accent, 3, 0, 0));
	t->set_color("font_color", "ItemList", ink);
	t->set_color("font_hovered_color", "ItemList", ink);
	t->set_color("font_selected_color", "ItemList", Color(1, 1, 1));
	t->set_color("font_disabled_color", "ItemList", dim);
	t->set_constant("h_separation", "ItemList", 6);
	t->set_constant("v_separation", "ItemList", 6);

	t->set_stylebox("background", "ProgressBar", flat(button, 4, 4, 3));
	t->set_stylebox("fill", "ProgressBar", flat(accent, 4, 4, 3));
	t->set_color("font_color", "ProgressBar", ink);

	static const char *const bars[] = { "HScrollBar", "VScrollBar" };
	static const char *const sliders[] = { "HSlider", "VSlider" };
	for (int i = 0; i < 2; i++) {
		StringName bar(bars[i]), slider(sliders[i]);
		t->set_stylebox("scroll", bar, flat(Color(ink.r, ink.g, ink.b, 0.06f), 4, 5, 5));
		t->set_stylebox("grabber", bar, flat(Color(ink.r, ink.g, ink.b, 0.3f), 4, 5, 5));
		t->set_stylebox("grabber_highlight", bar, flat(Color(ink.r, ink.g, ink.b, 0.45f), 4, 5, 5));
		t->set_stylebox("grabber_pressed", bar, flat(accent, 4, 5, 5));
		t->set_stylebox("slider", slider, flat(button, 3, 3, 3));
		t->set_stylebox("grabber_area", slider, flat(accent, 3, 3, 3));
		t->set_stylebox("grabber_area_highlight", slider, flat(accent, 3, 3, 3));
	}

	static const char *const tabs[] = { "TabBar", "TabContainer" };
	for (int i = 0; i < 2; i++) {
		StringName type(tabs[i]);
		t->set_stylebox("tab_selected", type, flat(panel, 4, 10, 5));
		t->set_stylebox("tab_unselected", type, empty_box(10, 5));
		t->set_stylebox("tab_hovered", type, flat(Color(ink.r, ink.g, ink.b, 0.08f), 4, 10, 5));
		t->set_stylebox("tab_disabled", type, empty_box(10, 5));
		t->set_stylebox("tab_focus", type, flat(none, 4, 10, 5, accent, 1));
		t->set_color("font_selected_color", type, ink);
		t->set_color("font_unselected_color", type, Color(ink.r, ink.g, ink.b, 0.7f));
		t->set_color("font_hovered_color", type, ink);
		t->set_color("font_disabled_color", type, dim);
	}
	t->set_stylebox("panel", "TabContainer", flat(panel, 4, 6, 6));
	t->set_stylebox("panel", "ScrollContainer", empty_box(0, 0));

	// See-through, to go with the background of any theme.
	static const char *const docks[] = { "DockContainer", "ToolWindow" };
	for (int i = 0; i < 2; i++) {
		StringName type(docks[i]);
		t->set_stylebox("button_normal", type, empty_box(9, 3));
		t->set_stylebox("button_hover", type, flat(Color(ink.r, ink.g, ink.b, 0.1f), 0, 9, 3));
		t->set_stylebox("button_pressed", type, flat(Color(ink.r, ink.g, ink.b, 0.2f), 0, 9, 3));
		t->set_color("font_color", type, ink);
		t->set_color("line_color", type, line);
	}
	t->set_stylebox("stripe", "DockContainer", flat(Color(ink.r, ink.g, ink.b, 0.04f), 0, 0, 0));
	t->set_constant("separation", "DockContainer", 5);
	t->set_stylebox("title", "ToolWindow", flat(Color(ink.r, ink.g, ink.b, 0.08f), 0, 6, 3));
	t->set_stylebox("panel", "ToolWindow", empty_box(0, 0));

	t->set_constant("separation", "BoxContainer", 4);
	t->set_constant("separation", "SplitContainer", 10);
	t->set_constant("h_separation", "GridContainer", 4);
	t->set_constant("v_separation", "GridContainer", 4);
	t->set_constant("h_separation", "FlowContainer", 4);
	t->set_constant("v_separation", "FlowContainer", 4);
	return out;
}

// Icons

static void stroke(Image &r_image, const float *p_xy, int p_count, float p_width, const Color &p_color) {
	std::vector<Vector2> points;
	for (int i = 0; i < p_count; i++) {
		points.push_back(Vector2(p_xy[i * 2], p_xy[i * 2 + 1]));
	}
	r_image.draw_polyline(&points[0], p_count, p_width, p_color);
}

Ref<Texture2D> ThemeDB::get_builtin_icon(const String &p_name, bool p_light, const Color &p_accent) {
	String key = p_name + (p_light ? "|l|" : "|d|") + p_accent.to_html();
	Ref<Texture2D> *cached = state().icons.getptr(key);
	if (cached) {
		return *cached;
	}
	const Color white(1, 1, 1), ink = p_light ? Color(0.25f, 0.26f, 0.28f) : Color(0.9f, 0.9f, 0.92f);
	const Color edge = p_light ? Color(0.62f, 0.64f, 0.67f) : Color(0.52f, 0.54f, 0.58f);
	const Color field = p_light ? Color(1, 1, 1) : Color(0.2f, 0.21f, 0.23f);
	Image img;
	bool on = p_name.find("un") == String::npos;
	if (p_name == "checked" || p_name == "unchecked") {
		img.create(16, 16);
		img.fill_rounded_rect(Rect2(0, 0, 16, 16), 4, on ? p_accent : edge);
		if (on) {
			static const float tick[] = { 4, 8.3f, 6.8f, 11.2f, 12, 5 };
			stroke(img, tick, 3, 2, white);
		} else {
			img.fill_rounded_rect(Rect2(1, 1, 14, 14), 3, field);
		}
	} else if (p_name == "radio_checked" || p_name == "radio_unchecked") {
		img.create(16, 16);
		img.fill_rounded_rect(Rect2(0, 0, 16, 16), 8, on ? p_accent : edge);
		img.fill_rounded_rect(on ? Rect2(5, 5, 6, 6) : Rect2(1, 1, 14, 14), on ? 3.0f : 7.0f, on ? white : field);
	} else if (p_name == "switch_checked" || p_name == "switch_unchecked") {
		img.create(34, 18);
		img.fill_rounded_rect(Rect2(0, 0, 34, 18), 9, on ? p_accent : edge);
		img.fill_rounded_rect(Rect2(on ? 18.0f : 2.0f, 2, 14, 14), 7, white);
	} else if (p_name == "arrow") {
		img.create(12, 12);
		static const float down[] = { 2.5f, 4.5f, 6, 8, 9.5f, 4.5f };
		stroke(img, down, 3, 1.6f, ink);
	} else if (p_name == "updown") {
		img.create(14, 18);
		const Vector2 up[3] = { Vector2(7, 3), Vector2(11, 7.5f), Vector2(3, 7.5f) };
		const Vector2 down[3] = { Vector2(7, 15), Vector2(11, 10.5f), Vector2(3, 10.5f) };
		img.fill_polygon(up, 3, ink);
		img.fill_polygon(down, 3, ink);
	} else if (p_name == "grabber" || p_name == "grabber_highlight" || p_name == "grabber_disabled") {
		img.create(18, 18);
		img.fill_rounded_rect(Rect2(0.5f, 0.5f, 17, 17), 8.5f, p_name == "grabber_highlight" ? p_accent : edge);
		img.fill_rounded_rect(Rect2(2, 2, 14, 14), 7, p_light || p_name == "grabber_highlight" ? white : Color(0.88f, 0.89f, 0.91f));
	} else if (p_name == "clear") {
		img.create(12, 12);
		static const float a[] = { 3, 3, 9, 9 }, b[] = { 9, 3, 3, 9 };
		stroke(img, a, 2, 1.6f, white);
		stroke(img, b, 2, 1.6f, white);
	} else if (p_name == "tool_options") { // A gear.
		img.create(14, 14);
		float ring[26];
		for (int i = 0; i <= 12; i++) {
			float a = (float)i * 3.14159265f / 6, x = cosf(a), y = sinf(a);
			ring[i * 2] = 7 + x * 3.2f;
			ring[i * 2 + 1] = 7 + y * 3.2f;
			if (i < 12 && i % 3 == 0) {
				const float tooth[] = { 7 + x * 3.5f, 7 + y * 3.5f, 7 + x * 6, 7 + y * 6 };
				stroke(img, tooth, 2, 2, ink);
			}
		}
		for (int i = 0; i < 4; i++) {
			float x = i % 2 ? 0.707f : -0.707f, y = i / 2 ? 0.707f : -0.707f;
			const float tooth[] = { 7 + x * 3.5f, 7 + y * 3.5f, 7 + x * 6, 7 + y * 6 };
			stroke(img, tooth, 2, 2, ink);
		}
		stroke(img, ring, 13, 1.8f, ink);
	} else if (p_name == "tool_hide") {
		img.create(14, 14);
		static const float bar[] = { 3, 7, 11, 7 };
		stroke(img, bar, 2, 1.8f, ink);
	} else if (p_name == "can_fold" || p_name == "can_fold_code_region") { // White from here on: CodeEdit colors them.
		img.create(12, 12);
		static const float down[] = { 2.5f, 4.5f, 6, 8, 9.5f, 4.5f };
		stroke(img, down, 3, 1.6f, white);
	} else if (p_name == "folded" || p_name == "folded_code_region") {
		img.create(12, 12);
		static const float right[] = { 4.5f, 2.5f, 8, 6, 4.5f, 9.5f };
		stroke(img, right, 3, 1.6f, white);
	} else if (p_name == "folded_eol_icon") {
		img.create(16, 12);
		for (int i = 0; i < 3; i++) {
			img.fill_rounded_rect(Rect2(2.0f + i * 5, 5, 2.5f, 2.5f), 1.2f, white);
		}
	} else if (p_name == "breakpoint") {
		img.create(12, 12);
		img.fill_rounded_rect(Rect2(1, 1, 10, 10), 5, white);
	} else if (p_name == "bookmark") {
		img.create(12, 12);
		const Vector2 left[4] = { Vector2(3, 1), Vector2(6, 1), Vector2(6, 8), Vector2(3, 11) };
		const Vector2 right[4] = { Vector2(6, 1), Vector2(9, 1), Vector2(9, 11), Vector2(6, 8) };
		img.fill_polygon(left, 4, white);
		img.fill_polygon(right, 4, white);
	} else if (p_name == "executing_line") {
		img.create(12, 12);
		const Vector2 arrow[3] = { Vector2(2, 1.5f), Vector2(10.5f, 6), Vector2(2, 10.5f) };
		img.fill_polygon(arrow, 3, white);
	} else if (p_name == "h_grabber" || p_name == "v_grabber") {
		bool vertical = p_name[0] == 'h'; // Between columns: dots in a column.
		img.create(vertical ? 4 : 24, vertical ? 24 : 4);
		for (int i = 0; i < 3; i++) {
			float at = 4.0f + i * 7;
			img.fill_rounded_rect(vertical ? Rect2(0.5f, at, 3, 3) : Rect2(at, 0.5f, 3, 3), 1.5f, edge);
		}
	} else {
		return Ref<Texture2D>();
	}
	Ref<Texture2D> texture = memnew(Texture2D);
	texture->init_image(img);
	state().icons.insert(key, texture);
	return texture;
}

void ThemeDB::_bind_methods() {
	ClassDB::bind_static_method("ThemeDB", D_METHOD("get_default_theme"), &ThemeDB::get_default_theme);
	ClassDB::bind_static_method("ThemeDB", D_METHOD("set_default_theme", "theme"), &ThemeDB::set_default_theme);
	ClassDB::bind_static_method("ThemeDB", D_METHOD("load_named", "name"), &ThemeDB::load_named);
	ClassDB::bind_static_method("ThemeDB", D_METHOD("use_theme", "name"), &ThemeDB::use_theme);
	ClassDB::bind_static_method("ThemeDB", D_METHOD("get_theme_names"), &ThemeDB::get_theme_names);
	ClassDB::bind_static_method("ThemeDB", D_METHOD("get_fallback_theme", "light"), &ThemeDB::get_fallback_theme);
}
