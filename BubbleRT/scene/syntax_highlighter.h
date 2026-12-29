// syntax_highlighter.h - colors for the text of a TextEdit: SyntaxHighlighter, and CodeHighlighter,
// which knows keywords, numbers, functions and regions such as strings and comments.
//
// Unlike Godot's, a highlighter keeps nothing about the text, so editors can share one.
#ifndef FZ_SYNTAX_HIGHLIGHTER_H
#define FZ_SYNTAX_HIGHLIGHTER_H

#include "resources.h"

// What Godot calls a symbol: ASCII punctuation but the underscore, spaces and tabs.
bool is_symbol(uint32_t p_char);
// Whether p_key is in the text at p_at, all of it before p_to.
bool text_has(const std::vector<uint32_t> &p_text, int p_at, int p_to, const std::vector<uint32_t> &p_key);
// The position after the first p_key from p_at on, or -1. A backslash skips the character after it.
int text_find_end(const std::vector<uint32_t> &p_text, int p_at, int p_to, const std::vector<uint32_t> &p_key);
// "/* */" as its two keys. The second is empty when there is one.
void split_region_keys(const String &p_keys, String &r_start, String &r_end);

class SyntaxHighlighter : public Resource {
	FZCLASS(SyntaxHighlighter, Resource)

protected:
	static void _bind_methods() {}

public:
	SyntaxHighlighter() {}
	// Colors a line, the text from p_from to p_to, in r_colors unless that is null; they are p_plain
	// already. p_state is what the line before gave, and -1 for the first; the result is for the next.
	virtual int highlight(const std::vector<uint32_t> &p_text, int p_from, int p_to, int p_state, const Color &p_plain,
			std::vector<Color> *r_colors) const = 0;
};

class CodeHighlighter : public SyntaxHighlighter {
	FZCLASS(CodeHighlighter, SyntaxHighlighter)
	struct Region {
		String start_key, end_key;
		std::vector<uint32_t> start, end;
		Color color;
		bool line_only;
	};
	std::vector<Region> regions; // Longer start keys first.
	typedef OrderedHashMap<String, Color> Colors;
	Colors keywords, member_keywords;
	Color number_color, symbol_color, function_color, member_variable_color; // The plain color when transparent.

	static Dictionary _to_dictionary(const Colors &p_colors);
	void _from_dictionary(Colors &r_colors, const Dictionary &p_from);

protected:
	static void _bind_methods();

public:
	CodeHighlighter();
	virtual int highlight(const std::vector<uint32_t> &p_text, int p_from, int p_to, int p_state, const Color &p_plain,
			std::vector<Color> *r_colors) const;

#define KEYWORD_COLORS(m_name, m_map)                                        \
	void add_##m_name##_color(const String &p_keyword, const Color &p_color) { \
		m_map.insert(p_keyword, p_color);                                      \
		emit_changed();                                                        \
	}                                                                          \
	void remove_##m_name##_color(const String &p_keyword) {                    \
		m_map.erase(p_keyword);                                                \
		emit_changed();                                                        \
	}                                                                          \
	bool has_##m_name##_color(const String &p_keyword) const { return m_map.getptr(p_keyword) != NULL; } \
	Color get_##m_name##_color(const String &p_keyword) const {                \
		const Color *color = m_map.getptr(p_keyword);                          \
		return color ? *color : Color();                                       \
	}                                                                          \
	void clear_##m_name##_colors() {                                           \
		m_map.clear();                                                         \
		emit_changed();                                                        \
	}                                                                          \
	void set_##m_name##_colors(const Dictionary &p_colors) { _from_dictionary(m_map, p_colors); } \
	Dictionary get_##m_name##_colors() const { return _to_dictionary(m_map); }
	KEYWORD_COLORS(keyword, keywords)
	KEYWORD_COLORS(member_keyword, member_keywords)
#undef KEYWORD_COLORS

	// Without an end key, or with p_line_only, a region ends with its line.
	void add_color_region(const String &p_start_key, const String &p_end_key, const Color &p_color, bool p_line_only);
	void remove_color_region(const String &p_start_key);
	bool has_color_region(const String &p_start_key) const;
	void clear_color_regions();
	void set_color_regions(const Dictionary &p_regions); // { "/* */": color, "//": color }
	Dictionary get_color_regions() const;

	UI_FIELD(Color, number_color, emit_changed())
	UI_FIELD(Color, symbol_color, emit_changed())
	UI_FIELD(Color, function_color, emit_changed())
	UI_FIELD(Color, member_variable_color, emit_changed())
};

#endif
