#include "syntax_highlighter.h"

#include "canvas.h"

typedef std::vector<uint32_t> Text;

bool is_symbol(uint32_t c) {
	return c != '_' && ((c >= '!' && c <= '/') || (c >= ':' && c <= '@') || (c >= '[' && c <= '`') || (c >= '{' && c <= '~') ||
			c == '\t' || c == ' ');
}

bool text_has(const Text &p_text, int p_at, int p_to, const Text &p_key) {
	if (p_key.empty() || p_at < 0 || p_at + (int)p_key.size() > p_to) {
		return false;
	}
	for (size_t i = 0; i < p_key.size(); i++) {
		if (p_text[p_at + i] != p_key[i]) {
			return false;
		}
	}
	return true;
}

int text_find_end(const Text &p_text, int p_at, int p_to, const Text &p_key) {
	for (int i = p_at; i < p_to; i++) {
		if (p_text[i] == '\\') {
			i++;
		} else if (text_has(p_text, i, p_to, p_key)) {
			return i + (int)p_key.size();
		}
	}
	return -1;
}

void split_region_keys(const String &p_keys, String &r_start, String &r_end) {
	size_t space = p_keys.find(' ');
	r_start = p_keys.substr(0, space);
	r_end = space == String::npos ? String() : str_strip_edges(p_keys.substr(space + 1));
}

// CodeHighlighter

CodeHighlighter::CodeHighlighter() :
		number_color(0, 0, 0, 0), symbol_color(0, 0, 0, 0), function_color(0, 0, 0, 0), member_variable_color(0, 0, 0, 0) {}

static bool is_digit(uint32_t c) {
	return c >= '0' && c <= '9';
}

static void paint(std::vector<Color> &r_colors, int p_from, int p_to, const Color &p_color) {
	for (int i = p_from; i < p_to && i < (int)r_colors.size(); i++) {
		r_colors[i] = p_color;
	}
}

int CodeHighlighter::highlight(const Text &p_text, int p_from, int p_to, int p_state, const Color &p_plain,
		std::vector<Color> *r_colors) const {
	const Color number = number_color.a > 0 ? number_color : p_plain, symbol = symbol_color.a > 0 ? symbol_color : p_plain;
	int region = p_state < (int)regions.size() ? p_state : -1;
	for (int i = p_from; i < p_to || region >= 0;) {
		int start = i;
		if (region < 0 && is_symbol(p_text[i])) {
			for (size_t r = 0; r < regions.size() && region < 0; r++) {
				if (text_has(p_text, i, p_to, regions[r].start)) {
					region = (int)r;
					i += (int)regions[r].start.size();
				}
			}
		}
		if (region >= 0) {
			const Region &r = regions[region];
			int end = r.line_only ? p_to : text_find_end(p_text, i, p_to, r.end);
			if (r_colors) {
				paint(*r_colors, start - p_from, (end < 0 ? p_to : end) - p_from, r.color);
				if (r.start_key == "\"" || r.start_key == "'") {
					for (int c = i; c < (end < 0 ? p_to : end); c++) {
						if (p_text[c] == '\\') {
							paint(*r_colors, c - p_from, c + 2 - p_from, symbol);
							c++;
						}
					}
				}
			}
			if (end < 0) {
				return region;
			}
			region = -1;
			i = end;
			continue;
		}
		uint32_t c = p_text[i];
		if (is_symbol(c)) {
			// A backslash keeps the next character from starting a region.
			i += c == '\\' && i + 1 < p_to ? 2 : 1;
			if (r_colors && c != ' ' && c != '\t') {
				paint(*r_colors, start - p_from, i - p_from, symbol);
			}
			continue;
		}
		if (is_digit(c)) {
			while (i < p_to && (!is_symbol(p_text[i]) || (p_text[i] == '.' && i + 1 < p_to && is_digit(p_text[i + 1])))) {
				i++;
			}
			if (r_colors) {
				paint(*r_colors, start - p_from, i - p_from, number);
			}
			continue;
		}
		while (i < p_to && !is_symbol(p_text[i])) {
			i++;
		}
		if (!r_colors) {
			continue;
		}
		String word = utf8_encode(p_text, start, i);
		int before = start - 1, after = i;
		while (before >= p_from && (p_text[before] == ' ' || p_text[before] == '\t')) {
			before--;
		}
		while (after < p_to && (p_text[after] == ' ' || p_text[after] == '\t')) {
			after++;
		}
		const Color *keyword = keywords.getptr(word);
		if (!keyword && !(before >= p_from && p_text[before] == '.')) {
			keyword = member_keywords.getptr(word);
		}
		Color color = keyword ? *keyword
				: after < p_to && p_text[after] == '('           ? function_color
				: start > p_from && p_text[start - 1] == '.' ? member_variable_color
															 : p_plain;
		paint(*r_colors, start - p_from, i - p_from, color.a > 0 ? color : p_plain);
	}
	return -1;
}

Dictionary CodeHighlighter::_to_dictionary(const Colors &p_colors) {
	Dictionary out;
	for (int i = p_colors.first(); i != -1; i = p_colors.next(i)) {
		out.set(p_colors.key_at(i), p_colors.value_at(i));
	}
	return out;
}

void CodeHighlighter::_from_dictionary(Colors &r_colors, const Dictionary &p_from) {
	r_colors.clear();
	for (int i = 0; i < p_from.size(); i++) {
		r_colors.insert(p_from.get_key_at_index(i).as_string(), p_from.get_value_at_index(i).as_color());
	}
	emit_changed();
}

void CodeHighlighter::add_color_region(const String &p_start_key, const String &p_end_key, const Color &p_color, bool p_line_only) {
	Region r;
	utf8_decode(p_start_key, r.start);
	utf8_decode(p_end_key, r.end);
	ERR_FAIL_COND_MSG(r.start.empty() || !is_symbol(r.start[0]), "A color region must start with a symbol");
	ERR_FAIL_COND_MSG(has_color_region(p_start_key), "There is a color region with the start key '" + p_start_key + "' already");
	r.start_key = p_start_key;
	r.end_key = p_end_key;
	r.color = p_color;
	r.line_only = p_line_only || p_end_key.empty();
	size_t at = 0;
	while (at < regions.size() && regions[at].start.size() > r.start.size()) {
		at++;
	}
	regions.insert(regions.begin() + at, r);
	emit_changed();
}

void CodeHighlighter::remove_color_region(const String &p_start_key) {
	for (size_t i = 0; i < regions.size(); i++) {
		if (regions[i].start_key == p_start_key) {
			regions.erase(regions.begin() + i);
			emit_changed();
			return;
		}
	}
}

bool CodeHighlighter::has_color_region(const String &p_start_key) const {
	for (size_t i = 0; i < regions.size(); i++) {
		if (regions[i].start_key == p_start_key) {
			return true;
		}
	}
	return false;
}

void CodeHighlighter::clear_color_regions() {
	regions.clear();
	emit_changed();
}

void CodeHighlighter::set_color_regions(const Dictionary &p_regions) {
	regions.clear();
	for (int i = 0; i < p_regions.size(); i++) {
		String start, end;
		split_region_keys(p_regions.get_key_at_index(i).as_string(), start, end);
		add_color_region(start, end, p_regions.get_value_at_index(i).as_color(), false);
	}
	emit_changed();
}

Dictionary CodeHighlighter::get_color_regions() const {
	Dictionary out;
	for (size_t i = 0; i < regions.size(); i++) {
		out.set(regions[i].start_key + (regions[i].end_key.empty() ? "" : " ") + regions[i].end_key, regions[i].color);
	}
	return out;
}

#define BIND_KEYWORDS(m_name)                                                                                          \
	ClassDB::bind_method(D_METHOD("add_" #m_name "_color", #m_name, "color"), &CodeHighlighter::add_##m_name##_color); \
	ClassDB::bind_method(D_METHOD("remove_" #m_name "_color", #m_name), &CodeHighlighter::remove_##m_name##_color);    \
	ClassDB::bind_method(D_METHOD("has_" #m_name "_color", #m_name), &CodeHighlighter::has_##m_name##_color);          \
	ClassDB::bind_method(D_METHOD("get_" #m_name "_color", #m_name), &CodeHighlighter::get_##m_name##_color);          \
	ClassDB::bind_method(D_METHOD("clear_" #m_name "_colors"), &CodeHighlighter::clear_##m_name##_colors);             \
	UI_BIND(CodeHighlighter, Variant::DICTIONARY, m_name##_colors)

void CodeHighlighter::_bind_methods() {
	BIND_KEYWORDS(keyword);
	BIND_KEYWORDS(member_keyword);
	UI_BIND(CodeHighlighter, Variant::COLOR, number_color);
	UI_BIND(CodeHighlighter, Variant::COLOR, symbol_color);
	UI_BIND(CodeHighlighter, Variant::COLOR, function_color);
	UI_BIND(CodeHighlighter, Variant::COLOR, member_variable_color);
	UI_BIND(CodeHighlighter, Variant::DICTIONARY, color_regions);
	ClassDB::bind_method(D_METHOD("add_color_region", "start_key", "end_key", "color", "line_only"),
			&CodeHighlighter::add_color_region, false);
	ClassDB::bind_method(D_METHOD("remove_color_region", "start_key"), &CodeHighlighter::remove_color_region);
	ClassDB::bind_method(D_METHOD("has_color_region", "start_key"), &CodeHighlighter::has_color_region);
	ClassDB::bind_method(D_METHOD("clear_color_regions"), &CodeHighlighter::clear_color_regions);
}
