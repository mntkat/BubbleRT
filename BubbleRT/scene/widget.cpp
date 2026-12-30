#include "widget.h"

#include "../core/string_utils.h"
#include "widgets.h"

#include <stdlib.h>
#include <string.h>

// Reading the markup

struct BxmlElement {
	String name, text;
	std::vector<std::pair<String, String> > attributes;
	std::vector<BxmlElement *> children;
	int line;

	BxmlElement() :
			line(0) {}
	~BxmlElement() {
		for (size_t i = 0; i < children.size(); i++) {
			delete children[i];
		}
	}
	const String *find(const char *p_name) const {
		for (size_t i = 0; i < attributes.size(); i++) {
			if (attributes[i].first == p_name) {
				return &attributes[i].second;
			}
		}
		return NULL;
	}

private:
	BxmlElement(const BxmlElement &);
	void operator=(const BxmlElement &);
};

static const int MAX_DEPTH = 200;

class BxmlReader {
	const String &s;
	size_t at;
	String &error;

	int _line(size_t p_at) const {
		int line = 1;
		for (size_t i = 0; i < p_at && i < s.size(); i++) {
			line += s[i] == '\n';
		}
		return line;
	}

	bool _fail(const String &p_message, size_t p_at) {
		if (error.empty()) {
			error = "line " + itos(_line(p_at)) + ": " + p_message;
		}
		return false;
	}

	bool _is(const char *p_text) const { return s.compare(at, strlen(p_text), p_text) == 0; }

	bool _skip_past(const char *p_end, size_t p_from) {
		size_t end = s.find(p_end, p_from);
		if (end == String::npos) {
			return _fail(String("missing ") + p_end, at);
		}
		at = end + strlen(p_end);
		return true;
	}

	void _space() {
		while (at < s.size() && strchr(" \t\r\n", s[at])) {
			at++;
		}
	}

	String _name() {
		size_t from = at;
		while (at < s.size() && !strchr(" \t\r\n=/<>\"'", s[at])) {
			at++;
		}
		return s.substr(from, at - from);
	}

	bool _decode(size_t p_from, size_t p_to, String &r_out) {
		for (size_t i = p_from; i < p_to; i++) {
			if (s[i] != '&') {
				r_out += s[i];
				continue;
			}
			size_t end = s.find(';', i);
			if (end == String::npos || end >= p_to) {
				return _fail("'&' must be written as &amp;", i);
			}
			String name = s.substr(i + 1, end - i - 1);
			if (name == "amp") {
				r_out += '&';
			} else if (name == "lt") {
				r_out += '<';
			} else if (name == "gt") {
				r_out += '>';
			} else if (name == "quot") {
				r_out += '"';
			} else if (name == "apos") {
				r_out += '\'';
			} else {
				bool hex = name.size() > 1 && name[1] == 'x';
				char *rest = NULL;
				const char *digits = name.c_str() + (hex ? 2 : 1);
				unsigned long code = name.size() > 1 && name[0] == '#' ? strtoul(digits, &rest, hex ? 16 : 10) : 0;
				if (!code || code > 0x10FFFF || !rest || *rest) {
					return _fail("unknown entity &" + name + ";", i);
				}
				utf8_append(r_out, (uint32_t)code);
			}
			i = end;
		}
		return true;
	}

	bool _element(BxmlElement *p_element, int p_depth) {
		size_t start = at++;
		p_element->line = _line(start);
		p_element->name = _name();
		if (p_element->name.empty()) {
			return _fail("expected an element's name after '<'", start);
		}
		if (p_depth > MAX_DEPTH) {
			return _fail("elements are nested too deeply", start);
		}
		while (true) {
			_space();
			if (at >= s.size()) {
				return _fail("<" + p_element->name + "> is not finished", start);
			}
			if (_is("/>")) {
				at += 2;
				return true;
			}
			if (s[at] == '>') {
				at++;
				break;
			}
			size_t from = at;
			String name = _name();
			_space();
			if (name.empty() || at >= s.size() || s[at] != '=') {
				return _fail("expected an attribute (name=\"value\") in <" + p_element->name + ">", from);
			}
			at++;
			_space();
			char quote = at < s.size() ? s[at] : 0;
			size_t end = quote == '"' || quote == '\'' ? s.find(quote, at + 1) : String::npos;
			if (end == String::npos) {
				return _fail("the value of " + name + " must be in quotes", from);
			}
			if (p_element->find(name.c_str())) {
				return _fail(name + " is given twice", from);
			}
			String value;
			if (!_decode(at + 1, end, value)) {
				return false;
			}
			p_element->attributes.push_back(std::make_pair(name, value));
			at = end + 1;
		}
		while (true) {
			size_t from = at;
			at = s.find('<', at);
			if (at == String::npos) {
				at = s.size();
				return _fail("</" + p_element->name + "> is missing", start);
			}
			if (!_decode(from, at, p_element->text)) {
				return false;
			}
			if (_is("</")) {
				size_t close = at;
				at += 2;
				String name = _name();
				_space();
				if (name != p_element->name || at >= s.size() || s[at] != '>') {
					return _fail("expected </" + p_element->name + ">, not </" + name + ">", close);
				}
				at++;
				return true;
			}
			if (_is("<!--")) {
				if (!_skip_past("-->", at + 4)) {
					return false;
				}
			} else if (_is("<![CDATA[")) {
				size_t text = at + 9;
				if (!_skip_past("]]>", text)) {
					return false;
				}
				p_element->text += s.substr(text, at - 3 - text);
			} else {
				BxmlElement *child = new BxmlElement;
				p_element->children.push_back(child);
				if (!_element(child, p_depth + 1)) {
					return false;
				}
			}
		}
	}

	// Comments, the <?xml?> line and a DOCTYPE, outside the root.
	bool _misc() {
		while (true) {
			_space();
			if (_is("<?")) {
				if (!_skip_past("?>", at)) {
					return false;
				}
			} else if (_is("<!--")) {
				if (!_skip_past("-->", at + 4)) {
					return false;
				}
			} else if (_is("<!")) {
				if (!_skip_past(">", at)) {
					return false;
				}
			} else {
				return true;
			}
		}
	}

public:
	BxmlReader(const String &p_text, String &r_error) :
			s(p_text), at(0), error(r_error) {}

	bool read(BxmlElement *p_root) {
		if (_is("\xEF\xBB\xBF")) {
			at = 3;
		}
		if (!_misc()) {
			return false;
		}
		if (at >= s.size() || s[at] != '<') {
			return _fail("expected <bxml>", at);
		}
		if (!_element(p_root, 0) || !_misc()) {
			return false;
		}
		return at >= s.size() || _fail("there is something after </" + p_root->name + ">", at);
	}
};

// Making the nodes

// "sizeFlagsVertical" -> "size_flags_vertical".
static String to_snake_case(const String &p_name) {
	String out;
	for (size_t i = 0; i < p_name.size(); i++) {
		char c = p_name[i];
		if (c >= 'A' && c <= 'Z') {
			if (i) {
				out += '_';
			}
			c = c - 'A' + 'a';
		}
		out += c;
	}
	return out;
}

// For comparing names of enum values: "KEEP_ASPECT", "keepAspect" and "Keep Aspect" are one.
static String loose_name(const String &p_name) {
	String out = str_replace(str_replace(str_to_lower(p_name), "_", ""), " ", "");
	return str_replace(out, "-", "");
}

static bool parse_numbers(const String &p_text, double *r_out, int p_count) {
	std::vector<String> parts = str_split(p_text, ",");
	if ((int)parts.size() != p_count) {
		return false;
	}
	for (int i = 0; i < p_count; i++) {
		String part = str_strip_edges(parts[i]);
		char *end = NULL;
		r_out[i] = strtod(part.c_str(), &end);
		if (part.empty() || *end || !Math::is_finite(r_out[i])) {
			return false;
		}
	}
	return true;
}

static bool parse_enum(const String &p_text, const String &p_values, int &r_value) {
	size_t dot = p_text.rfind('.');
	String wanted = loose_name(dot == String::npos ? p_text : p_text.substr(dot + 1));
	std::vector<String> values = str_split(p_values, ",");
	for (size_t i = 0; i < values.size(); i++) {
		size_t colon = values[i].find(':');
		if (loose_name(values[i].substr(0, colon)) == wanted) {
			r_value = colon == String::npos ? (int)i : (int)str_to_int(values[i].substr(colon + 1));
			return true;
		}
	}
	return false;
}

static bool parse_color(const String &p_text, Color &r_color) {
	bool valid = false;
	r_color = Color::html(p_text, &valid);
	double v[4] = { 0, 0, 0, 1 };
	if (!valid && (parse_numbers(p_text, v, 4) || parse_numbers(p_text, v, 3))) {
		r_color = Color((float)v[0], (float)v[1], (float)v[2], (float)v[3]);
		valid = true;
	}
	return valid;
}

static const char *const PRESETS = "topLeft,topRight,bottomLeft,bottomRight,centerLeft,centerTop,centerRight,centerBottom,"
								   "center,leftWide,topWide,rightWide,bottomWide,vcenterWide,hcenterWide,fullRect";

class BxmlBuilder {
	String path;
	String &error;
	OrderedHashMap<StringName, Ref<ButtonGroup> > groups;

	bool _fail(const BxmlElement *p_element, const String &p_message) {
		if (error.empty()) {
			error = "line " + itos(p_element->line) + ": <" + p_element->name + ">: " + p_message;
		}
		return false;
	}

	// A path in the markup, which may be relative to the file it is in.
	String _resolve(const String &p_path) const {
		size_t scheme = path.find("://");
		if (p_path.find("://") != String::npos || path.empty()) {
			return p_path;
		}
		size_t root = scheme == String::npos ? 0 : scheme + 3, slash = path.rfind('/');
		String dir = slash == String::npos || slash < root ? String() : path.substr(root, slash + 1 - root);
		return path.substr(0, root) + path_simplify(dir + p_path);
	}

	bool _bool(const BxmlElement *p_element, const String &p_name, const String &p_text, bool &r_value) {
		r_value = p_text == "true";
		return r_value || p_text == "false" || _fail(p_element, p_name + " must be true or false, not \"" + p_text + "\"");
	}

	bool _convert(const BxmlElement *p_element, const PropertyInfo &p_info, const String &p_name, const String &p_text, Variant &r_value) {
		String bad = p_name + " cannot be \"" + p_text + "\"";
		double v[4];
		switch (p_info.type) {
			case Variant::BOOL: {
				bool on;
				if (!_bool(p_element, p_name, p_text, on)) {
					return false;
				}
				r_value = on;
				return true;
			}
			case Variant::INT: {
				int value;
				if (str_is_valid_int(p_text)) {
					r_value = str_to_int(p_text);
				} else if (p_info.hint == PROPERTY_HINT_ENUM && parse_enum(p_text, p_info.hint_string, value)) {
					r_value = value;
				} else if (parse_numbers(p_text, v, 1) && p_info.hint != PROPERTY_HINT_ENUM) {
					r_value = (int64_t)v[0];
				} else {
					return _fail(p_element, bad + (p_info.hint == PROPERTY_HINT_ENUM ? "; it takes " + p_info.hint_string : String()));
				}
				return true;
			}
			case Variant::FLOAT:
				if (!parse_numbers(p_text, v, 1)) {
					return _fail(p_element, bad + "; it takes a number");
				}
				r_value = v[0];
				return true;
			case Variant::STRING:
				r_value = p_text;
				return true;
			case Variant::STRING_NAME:
				r_value = StringName(p_text);
				return true;
			case Variant::VECTOR2:
			case Variant::VECTOR2I:
				if (!parse_numbers(p_text, v, 2)) {
					return _fail(p_element, bad + "; it takes \"x, y\"");
				}
				r_value = p_info.type == Variant::VECTOR2 ? Variant(Vector2((float)v[0], (float)v[1])) : Variant(Vector2i((int)v[0], (int)v[1]));
				return true;
			case Variant::RECT2:
				if (!parse_numbers(p_text, v, 4)) {
					return _fail(p_element, bad + "; it takes \"x, y, width, height\"");
				}
				r_value = Rect2((float)v[0], (float)v[1], (float)v[2], (float)v[3]);
				return true;
			case Variant::COLOR: {
				Color color;
				if (!parse_color(p_text, color)) {
					return _fail(p_element, bad + "; it takes a color such as #ff8000");
				}
				r_value = color;
				return true;
			}
			case Variant::ARRAY: { // "80, 100" or "//, /* */"
				std::vector<String> parts = str_split(p_text, ",");
				Array list;
				for (size_t i = 0; i < parts.size(); i++) {
					String part = str_strip_edges(parts[i]);
					if (!part.empty()) {
						list.push_back(str_is_valid_int(part) ? Variant(str_to_int(part)) : Variant(part));
					}
				}
				r_value = list;
				return true;
			}
			case Variant::OBJECT: {
				if (p_info.hint_string == "ButtonGroup") {
					Ref<ButtonGroup> *group = groups.getptr(p_text);
					if (!group) {
						groups.insert(p_text, Ref<ButtonGroup>(memnew(ButtonGroup)));
						group = groups.getptr(p_text);
					}
					r_value = *group;
					return true;
				}
				Ref<Resource> resource;
				if (p_info.hint_string == "Theme" && p_text.find('.') == String::npos) {
					resource = ThemeDB::load_named(p_text);
				} else {
					resource = ResourceLoader::load_resource(_resolve(p_text), true);
				}
				if (resource.is_null() || !ClassDB::is_parent_class(resource->get_class_name(), p_info.hint_string)) {
					return _fail(p_element, p_name + ": cannot load the " + p_info.hint_string + " \"" + p_text + "\"");
				}
				r_value = resource;
				return true;
			}
			default:
				return _fail(p_element, p_name + " cannot be set in markup");
		}
	}

	bool _number(const BxmlElement *p_element, const String &p_name, const String &p_text, int &r_value) {
		double v;
		if (!parse_numbers(p_text, &v, 1)) {
			return _fail(p_element, p_name + " must be a number, not \"" + p_text + "\"");
		}
		r_value = (int)v;
		return true;
	}

	// Attributes that are not properties. r_done is whether it was one.
	bool _special(const BxmlElement *p_element, Control *p_control, const String &p_name, const String &p_text, bool &r_done) {
		r_done = true;
		int number;
		if (p_name == "fullRect" || p_name == "layoutPreset") {
			int preset = Control::PRESET_FULL_RECT;
			if (p_name == "fullRect") {
				bool on;
				if (!_bool(p_element, p_name, p_text, on)) {
					return false;
				}
				if (!on) {
					return true;
				}
			} else if (!parse_enum(p_text, PRESETS, preset)) {
				return _fail(p_element, "layoutPreset takes one of " + String(PRESETS));
			}
			p_control->set_anchors_preset(preset);
			p_control->set_grow_direction_preset(preset);
			return true;
		}
		if (p_name == "fontSize") {
			if (!_number(p_element, p_name, p_text, number)) {
				return false;
			}
			p_control->add_theme_font_size_override("font_size", number);
			return true;
		}
		if (p_name == "fontColor") {
			Color color;
			if (!parse_color(p_text, color)) {
				return _fail(p_element, "fontColor takes a color such as #ff8000");
			}
			static const char *const colors[] = { "font_color", "font_hover_color", "font_pressed_color", "font_focus_color",
				"font_hover_pressed_color" };
			for (int i = 0; i < 5; i++) {
				p_control->add_theme_color_override(colors[i], color);
			}
			return true;
		}
		if (p_name == "separation" || p_name == "hSeparation" || p_name == "vSeparation") {
			if (!_number(p_element, p_name, p_text, number)) {
				return false;
			}
			if (p_name == "separation") {
				p_control->add_theme_constant_override("separation", number);
			}
			if (p_name != "vSeparation") {
				p_control->add_theme_constant_override("h_separation", number);
			}
			if (p_name != "hSeparation") {
				p_control->add_theme_constant_override("v_separation", number);
			}
			return true;
		}
		static const char *const margins[] = { "margin_left", "margin_top", "margin_right", "margin_bottom" };
		if (p_name == "margin") {
			double v[4];
			if (parse_numbers(p_text, v, 1)) {
				v[1] = v[2] = v[3] = v[0];
			} else if (!parse_numbers(p_text, v, 4)) {
				return _fail(p_element, "margin takes a number, or \"left, top, right, bottom\"");
			}
			for (int i = 0; i < 4; i++) {
				p_control->add_theme_constant_override(margins[i], (int)v[i]);
			}
			return true;
		}
		for (int i = 0; i < 4; i++) {
			if (to_snake_case(p_name) == margins[i]) {
				if (!_number(p_element, p_name, p_text, number)) {
					return false;
				}
				p_control->add_theme_constant_override(margins[i], number);
				return true;
			}
		}
		if (p_name == "tabTitle") {
			p_control->set_meta("_tab_name", p_text);
			return true;
		}
		r_done = false;
		return true;
	}

	static PopupMenu *_get_menu(Node *p_node) {
		if (MenuButton *button = Object::cast_to<MenuButton>(p_node)) {
			return button->get_popup();
		}
		if (OptionButton *button = Object::cast_to<OptionButton>(p_node)) {
			return button->get_popup();
		}
		return Object::cast_to<PopupMenu>(p_node);
	}

	bool _menu(const BxmlElement *p_element, PopupMenu *p_menu) {
		for (size_t i = 0; i < p_element->children.size(); i++) {
			const BxmlElement *item = p_element->children[i];
			if (item->name != "menuItem") {
				return _fail(item, "only menuItem elements can be in a menu");
			}
			const String *label = item->find("label"), *id = item->find("id"), *icon = item->find("icon"), *tip = item->find("tooltip");
			bool separator = false, check = false, radio = false, checked = false, disabled = false;
			struct {
				const char *name;
				bool *value;
			} flags[] = { { "separator", &separator }, { "checkable", &check }, { "radioCheckable", &radio }, { "checked", &checked },
				{ "disabled", &disabled } };
			for (size_t a = 0; a < item->attributes.size(); a++) {
				const String &name = item->attributes[a].first;
				bool known = name == "label" || name == "id" || name == "icon" || name == "tooltip";
				for (int f = 0; f < 5; f++) {
					if (name == flags[f].name) {
						known = true;
						if (!_bool(item, name, item->attributes[a].second, *flags[f].value)) {
							return false;
						}
					}
				}
				if (!known) {
					return _fail(item, "there is no attribute " + name);
				}
			}
			int number = -1, index = p_menu->get_item_count();
			if (id && !_number(item, "id", *id, number)) {
				return false;
			}
			String text = label ? *label : str_strip_edges(item->text);
			if (separator) {
				p_menu->add_separator(text, number);
			} else if (check) {
				p_menu->add_check_item(text, number);
			} else if (radio) {
				p_menu->add_radio_check_item(text, number);
			} else {
				p_menu->add_item(text, number);
			}
			p_menu->set_item_checked(index, checked);
			p_menu->set_item_disabled(index, disabled);
			if (tip) {
				p_menu->set_item_tooltip(index, *tip);
			}
			if (icon) {
				Ref<Texture2D> texture = ResourceLoader::load_resource(_resolve(*icon), true);
				if (texture.is_null()) {
					return _fail(item, "cannot load the icon \"" + *icon + "\"");
				}
				p_menu->set_item_icon(index, texture);
			}
		}
		return true;
	}

public:
	BxmlBuilder(const String &p_path, String &r_error) :
			path(p_path), error(r_error) {}

	// Sets the attributes of an element. p_late picks those that need the children first.
	bool apply(const BxmlElement *p_element, Node *p_node, bool p_late) {
		std::vector<PropertyInfo> properties;
		ClassDB::get_property_list(p_node->get_class_name(), &properties);
		Control *control = Object::cast_to<Control>(p_node);
		for (int pass = 0; pass < 2; pass++) {
			for (size_t i = 0; i < p_element->attributes.size(); i++) {
				const String &name = p_element->attributes[i].first, &text = p_element->attributes[i].second;
				bool late = name == "value" || name == "ratio" || name == "selected" || name == "currentTab" || name == "buttonPressed" ||
						name == "caretColumn" || name == "scrollHorizontal" || name == "scrollVertical";
				bool layout = name == "fullRect" || name == "layoutPreset";
				// The layout comes first, so offsets can adjust it.
				if (late != p_late || layout != (pass == 0)) {
					continue;
				}
				if (name == "name") {
					p_node->set_name(text);
					continue;
				}
				bool done = false;
				if (control && !_special(p_element, control, name, text, done)) {
					return false;
				}
				if (done) {
					continue;
				}
				String property = to_snake_case(name);
				if (property == "min" || property == "max") {
					property += "_value";
				}
				const PropertyInfo *info = NULL;
				for (size_t p = 0; p < properties.size(); p++) {
					if (properties[p].name == StringName(property)) {
						info = &properties[p];
					}
				}
				if (!info) {
					return _fail(p_element, "there is no attribute " + name);
				}
				Variant value;
				if (!_convert(p_element, *info, name, property == "src" ? _resolve(text) : text, value)) {
					return false;
				}
				p_node->set(property, value);
				Widget *widget = property == "src" ? Object::cast_to<Widget>(p_node) : NULL;
				if (widget && !widget->get_error().empty()) {
					return _fail(p_element, widget->get_error());
				}
			}
		}
		return true;
	}

	bool children(const BxmlElement *p_element, Node *p_node) {
		if (PopupMenu *menu = _get_menu(p_node)) {
			if (!_menu(p_element, menu)) {
				return false;
			}
			if (OptionButton *option = Object::cast_to<OptionButton>(p_node)) {
				option->_items_added();
			}
			return true;
		}
		for (size_t i = 0; i < p_element->children.size(); i++) {
			Node *child = build(p_element->children[i]);
			if (!child) {
				return false;
			}
			p_node->add_child(child, true);
		}
		return true;
	}

	Node *build(const BxmlElement *p_element) {
		// "sunaba.ui.Button" is "Button": markup written for libsunaba works too.
		size_t dot = p_element->name.rfind('.');
		StringName type = dot == String::npos ? p_element->name : p_element->name.substr(dot + 1);
		if (!ClassDB::class_exists(type) || !ClassDB::is_parent_class(type, "Node") || !ClassDB::can_instantiate(type)) {
			_fail(p_element, "there is no such control");
			return NULL;
		}
		Node *node = Object::cast_to<Node>(ClassDB::instantiate(type));
		node->set_name(type.str());
		String text = str_strip_edges(p_element->text);
		bool ok = apply(p_element, node, false);
		if (ok && !text.empty()) {
			ok = ClassDB::has_property(type, "text") || _fail(p_element, "it cannot have text in it");
			if (ok) {
				node->set("text", text);
			}
		}
		if (!ok || !children(p_element, node) || !apply(p_element, node, true)) {
			memdelete(node);
			return NULL;
		}
		return node;
	}
};

// Widget

bool Widget::load(const String &p_path) {
	static int depth = 0;
	String text;
	if (depth > 20) {
		error = p_path + ": widgets include each other without end";
		return false;
	}
	if (!ResourceLoader::load_bytes(p_path, text)) {
		error = "Cannot read " + p_path;
		return false;
	}
	depth++;
	bool ok = parse_markup(text, p_path);
	depth--;
	if (ok) {
		src = p_path;
	}
	return ok;
}

bool Widget::parse_markup(const String &p_markup, const String &p_path) {
	error.clear();
	String problem;
	BxmlElement root;
	Node *holder = memnew(Node); // Owns what is made until all of it is.
	bool ok = BxmlReader(p_markup, problem).read(&root);
	if (ok && root.name != "bxml") {
		problem = "the first element must be <bxml>, not <" + root.name + ">";
		ok = false;
	}
	BxmlBuilder builder(p_path, problem);
	for (size_t i = 0; ok && i < root.children.size(); i++) {
		if (root.children[i]->name == "body") {
			ok = builder.children(root.children[i], holder);
		} else if (root.children[i]->name != "head") {
			problem = "line " + itos(root.children[i]->line) + ": <bxml> takes <head> and <body>, not <" + root.children[i]->name + ">";
			ok = false;
		}
	}
	if (ok) {
		// The root's attributes are the widget's own.
		for (size_t i = 0; i < root.attributes.size(); i++) {
			if (root.attributes[i].first == "fullscreen") {
				root.attributes[i].first = "fullRect";
			}
		}
		ok = builder.apply(&root, this, false) && builder.apply(&root, this, true);
	}
	if (!ok) {
		memdelete(holder);
		error = (p_path.empty() ? String() : p_path + ": ") + problem;
		return false;
	}
	for (size_t i = 0; !keep_children && i < built.size(); i++) {
		Node *old = ObjectDB::get_instance<Node>(built[i]);
		if (old && old->get_parent() == this) {
			remove_child(old);
			old->queue_free(); // Markup may be replaced from one of its own buttons.
		}
	}
	if (!keep_children) {
		built.clear();
	}
	while (holder->get_child_count()) {
		Node *child = holder->get_child(0);
		holder->remove_child(child);
		add_child(child, true);
		built.push_back(child->get_instance_id());
	}
	memdelete(holder);
	return true;
}

void Widget::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load", "path"), &Widget::load);
	ClassDB::bind_method(D_METHOD("parse_markup", "markup", "path"), &Widget::parse_markup, "");
	ClassDB::bind_method(D_METHOD("get_error"), &Widget::get_error);
	UI_BIND_BOOL(Widget, keep_children);
	UI_BIND(Widget, Variant::STRING, src);
}
