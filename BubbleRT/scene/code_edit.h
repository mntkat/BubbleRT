// code_edit.h - CodeEdit, a TextEdit for source code, as Godot's: gutters with line numbers,
// breakpoints and bookmarks, folding, indenting, closing of braces, completion and symbol lookup.
//
// Columns of delimiters are Godot's: a position is in a string when it is after the first
// character of its start key and before the end of its end key.
#ifndef FZ_CODE_EDIT_H
#define FZ_CODE_EDIT_H

#include "text_edit.h"

class CodeEdit : public TextEdit {
	FZCLASS(CodeEdit, TextEdit)
	typedef std::vector<uint32_t> Text;

public:
	enum CodeCompletionKind {
		KIND_CLASS,
		KIND_FUNCTION,
		KIND_SIGNAL,
		KIND_VARIABLE,
		KIND_MEMBER,
		KIND_ENUM,
		KIND_CONSTANT,
		KIND_NODE_PATH,
		KIND_FILE_PATH,
		KIND_PLAIN_TEXT,
		KIND_KEYWORD
	};
	enum CodeCompletionLocation {
		LOCATION_LOCAL = 0,
		LOCATION_PARENT_MASK = 1 << 8,
		LOCATION_OTHER_USER_CODE = 1 << 9,
		LOCATION_OTHER = 1 << 10
	};

private:
	enum LineFlags {
		LINE_BREAKPOINT = 1,
		LINE_BOOKMARK = 2,
		LINE_EXECUTING = 4,
		LINE_HIDDEN = 8 // In a fold, whose first line is the last one before it that is not hidden.
	};
	std::vector<uint8_t> flags; // Of each line.
	std::vector<int> breakpoints; // The lines breakpoint_toggled has told of.

	// Gutters
	bool draw_breakpoints, draw_bookmarks, draw_executing, draw_line_numbers, zero_pad_line_numbers, draw_fold_gutter;
	int line_numbers_min_digits;
	Array line_length_guidelines;

	// Indenting
	int indent_size;
	bool indent_use_spaces, indent_automatic;
	std::vector<uint32_t> indent_prefixes;

	// Braces
	struct Pair {
		Text open, close;
	};
	struct Mark { // A brace to underline.
		int at, length;
		bool mismatch;
	};
	std::vector<Pair> pairs; // Longer open keys first.
	bool auto_brace_completion_enabled, highlight_matching;
	mutable std::vector<Mark> marks;
	mutable bool marks_valid;

	// Strings and comments
	enum DelimiterType {
		TYPE_STRING,
		TYPE_COMMENT
	};
	struct Delimiter {
		DelimiterType type;
		String start_key, end_key;
		Text start, end;
		bool line_only;
	};
	struct Span { // A delimiter's part of a line. Columns from < c < to are in it.
		int from, to; // from is -1 when it goes on from the line before.
		int delimiter;
		bool ends; // Not on a later line.
	};
	std::vector<Delimiter> delimiters; // Longer start keys first.
	mutable std::vector<int> delimiter_states; // What is open at the end of each line, for as many as are known.
	String region_start_tag, region_end_tag;

	// Folding
	bool line_folding;

	// Completion
	struct Option {
		int kind, location;
		String display, insert_text;
		Color color;
		Ref<Texture2D> icon;
		Variant value;
		std::vector<int> matches; // The characters of display that were typed.
		int rank[5]; // Lower is better, the first ones count most.
		bool operator<(const Option &p_other) const;
	};
	bool completion_enabled, completion_active, completion_forced, completion_dragging, swallow_space;
	std::vector<uint32_t> completion_prefixes;
	std::vector<Option> submitted, sources, options;
	int completion_selected, completion_first; // completion_first is the first one in sight.
	int completion_caret; // Where the caret was for these options.
	int completion_base; // How many characters before it are typed already.
	float completion_width;
	String code_hint;
	bool code_hint_draw_below;

	// Symbols
	bool symbol_lookup_on_click, symbol_tooltip_on_hover, ctrl_held;
	int lookup_from, lookup_to, lookup_new_from, lookup_new_to; // From is -1 without a word.
	int hover_at;
	double hover_since;

	int _column_state(int p_line) const; // The delimiter open at the start of a line, or -1.
	int _scan_line(int p_line, int p_state, std::vector<Span> *r_spans) const;
	bool _find_span(int p_line, int p_column, Span &r_span) const;
	int _is_in(int p_line, int p_column, DelimiterType p_type) const;
	void _add_delimiter(const String &p_start, const String &p_end, bool p_line_only, DelimiterType p_type);
	void _remove_delimiter(const String &p_start, DelimiterType p_type);
	bool _has_delimiter(const String &p_start, DelimiterType p_type) const;
	void _set_delimiters(const Array &p_delimiters, DelimiterType p_type);
	void _clear_delimiters(DelimiterType p_type);
	Array _get_delimiters(DelimiterType p_type) const;
	void _delimiters_changed();

	Text _slice(int p_from, int p_to) const { return Text(text.begin() + p_from, text.begin() + p_to); }
	Text _get_line_text(int p_line) const { return _slice(_line_from(p_line), _line_to(p_line)); }
	bool _is_blank(int p_line) const;
	int _get_indent_end(int p_line) const; // The position of the first character that is not a space or tab.
	void _get_selected_lines(int &r_first, int &r_last) const;
	Text _get_indent_unit() const;
	// Gives the lines from p_first on these spaces and tabs at their start.
	void _set_indents(int p_first, const std::vector<Text> &p_indents);
	void _shift_lines(bool p_right);
	void _new_line(bool p_split, bool p_above);
	void _backspace();
	int _open_pair_before(int p_at) const; // The pair whose open key ends at a position, or -1.
	int _close_pair_at(int p_at) const;
	void _update_marks() const;

	bool _set_flag(int p_line, int p_flag, bool p_on); // Whether that changed it.
	bool _has_flag(int p_line, int p_flag) const;
	Array _get_flagged(int p_flag) const;
	void _clear_flagged(int p_flag);
	void _sync_breakpoints();
	bool _code_region_tag(int p_line, const String &p_tag) const;
	String _get_region_comment() const; // What code region tags start with, or nothing.
	// The last line that folding it hides, or -1 if it cannot be. With p_check, any line for one that can be.
	int _get_fold_end(int p_line, bool p_check) const;
	bool _fold(int p_line);
	bool _unfold(int p_line);
	void _folds_changed();

	float _main_gutter_width() const;
	float _number_gutter_width() const;
	float _fold_gutter_width() const;
	int _gutter_line_at(const Vector2 &p_point) const; // Or -1.
	Rect2 _get_fold_mark(int p_line) const; // The dots after a folded line.
	void _click_gutter(int p_line, float p_x, bool p_shift);
	void _move_lines(bool p_down);
	void _draw_icon(const char *p_name, const Rect2 &p_area, const Color &p_color) const;

	Dictionary _option_info(const Option &p_option) const;
	static bool _match(const Text &p_typed, Option &r_option);
	void _filter_options();
	void _select_option(int p_index);
	int _get_first_option(int p_lines) const;
	void _completion_layout(Rect2 &r_list, float &r_scroll_width) const;
	Rect2 _get_hint_rect() const;
	void _draw_completion() const;
	void _draw_hint() const;
	bool _completion_mouse(const InputEventMouse *p_mouse);
	bool _code_key(const InputEventKey *p_key);
	bool _get_symbol_at(int p_at, int &r_from, int &r_to) const;
	void _update_lookup(const Vector2 &p_point, bool p_ctrl);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _type(uint32_t p_char);
	virtual void _text_edited(int p_at, const Text *p_removed, const Text *p_inserted);
	virtual int _visible_position(int p_at, int p_direction) const;
	virtual float _tab_stop() const;
	virtual void _text_updated(bool p_by_user);
	virtual void _caret_moved();
	virtual bool _is_line_hidden(int p_line) const { return (flags[p_line] & LINE_HIDDEN) != 0; }
	virtual float _get_gutter_width() const;
	virtual void _gui_input(const Ref<InputEvent> &p_event);
	virtual Vector2 _get_minimum_size() const;
	virtual void _draw_under(const Rect2 &p_view, const Vector2 &p_origin);
	virtual void _draw_over(const Rect2 &p_view, const Vector2 &p_origin);

public:
	CodeEdit();
	virtual int get_cursor_shape(const Vector2 &p_position) const;

	// Indenting
	void set_indent_size(int p_size);
	int get_indent_size() const { return indent_size; }
	UI_FIELD_BOOL(indent_use_spaces, )
	UI_FIELD_BOOL(indent_automatic, )
	void set_indent_automatic_prefixes(const Array &p_prefixes);
	Array get_indent_automatic_prefixes() const;
	int get_indent_level(int p_line) const;
	int get_first_non_whitespace_column(int p_line) const;
	void do_indent();
	void indent_lines();
	void unindent_lines();
	void convert_indent(int p_from_line, int p_to_line);

	// Braces
	UI_FIELD_BOOL(auto_brace_completion_enabled, )
	void set_auto_brace_completion_highlight_matching(bool p_enabled);
	bool is_auto_brace_completion_highlight_matching() const { return highlight_matching; }
	void add_auto_brace_completion_pair(const String &p_open, const String &p_close);
	void set_auto_brace_completion_pairs(const Dictionary &p_pairs);
	Dictionary get_auto_brace_completion_pairs() const;
	bool has_auto_brace_completion_open_key(const String &p_open) const;
	bool has_auto_brace_completion_close_key(const String &p_close) const;
	String get_auto_brace_completion_close_key(const String &p_open) const;

	// Gutters
#define CODE_EDIT_GUTTER(m_name, m_field)          \
	void set_gutters_##m_name(bool p_draw) {        \
		if (m_field != p_draw) {                    \
			m_field = p_draw;                       \
			_update_scroll();                       \
			queue_redraw();                         \
		}                                           \
	}                                               \
	bool is_gutters_##m_name() const { return m_field; }
	CODE_EDIT_GUTTER(draw_breakpoints_gutter, draw_breakpoints)
	CODE_EDIT_GUTTER(draw_bookmarks, draw_bookmarks)
	CODE_EDIT_GUTTER(draw_executing_lines, draw_executing)
	CODE_EDIT_GUTTER(draw_line_numbers, draw_line_numbers)
	CODE_EDIT_GUTTER(zero_pad_line_numbers, zero_pad_line_numbers)
	CODE_EDIT_GUTTER(draw_fold_gutter, draw_fold_gutter)
#undef CODE_EDIT_GUTTER
	void set_gutters_line_numbers_min_digits(int p_digits);
	int get_gutters_line_numbers_min_digits() const { return line_numbers_min_digits; }
	void set_line_length_guidelines(const Array &p_columns);
	Array get_line_length_guidelines() const { return line_length_guidelines; }

	void set_line_as_breakpoint(int p_line, bool p_on);
	bool is_line_breakpointed(int p_line) const { return _has_flag(p_line, LINE_BREAKPOINT); }
	void clear_breakpointed_lines();
	Array get_breakpointed_lines() const { return _get_flagged(LINE_BREAKPOINT); }
	void set_line_as_bookmarked(int p_line, bool p_on) { _set_flag(p_line, LINE_BOOKMARK, p_on); }
	bool is_line_bookmarked(int p_line) const { return _has_flag(p_line, LINE_BOOKMARK); }
	void clear_bookmarked_lines() { _clear_flagged(LINE_BOOKMARK); }
	Array get_bookmarked_lines() const { return _get_flagged(LINE_BOOKMARK); }
	void set_line_as_executing(int p_line, bool p_on) { _set_flag(p_line, LINE_EXECUTING, p_on); }
	bool is_line_executing(int p_line) const { return _has_flag(p_line, LINE_EXECUTING); }
	void clear_executing_lines() { _clear_flagged(LINE_EXECUTING); }
	Array get_executing_lines() const { return _get_flagged(LINE_EXECUTING); }

	// Folding
	void set_line_folding(bool p_enabled);
	bool is_line_folding() const { return line_folding; }
	bool can_fold_line(int p_line) const;
	void fold_line(int p_line);
	void unfold_line(int p_line);
	void fold_all_lines();
	void unfold_all_lines();
	void toggle_foldable_line(int p_line);
	void toggle_foldable_lines_at_carets() { toggle_foldable_line(get_caret_line()); }
	bool is_line_folded(int p_line) const;
	Array get_folded_lines() const;
	void create_code_region();
	String get_code_region_start_tag() const { return region_start_tag; }
	String get_code_region_end_tag() const { return region_end_tag; }
	void set_code_region_tags(const String &p_start, const String &p_end);
	bool is_line_code_region_start(int p_line) const { return _code_region_tag(p_line, region_start_tag); }
	bool is_line_code_region_end(int p_line) const { return _code_region_tag(p_line, region_end_tag); }

	// Strings and comments
	void add_string_delimiter(const String &p_start, const String &p_end, bool p_line_only) {
		_add_delimiter(p_start, p_end, p_line_only, TYPE_STRING);
	}
	void remove_string_delimiter(const String &p_start) { _remove_delimiter(p_start, TYPE_STRING); }
	bool has_string_delimiter(const String &p_start) const { return _has_delimiter(p_start, TYPE_STRING); }
	void set_delimiter_strings(const Array &p_delimiters) { _set_delimiters(p_delimiters, TYPE_STRING); }
	Array get_delimiter_strings() const { return _get_delimiters(TYPE_STRING); }
	void clear_string_delimiters() { _clear_delimiters(TYPE_STRING); }
	int is_in_string(int p_line, int p_column = -1) const { return _is_in(p_line, p_column, TYPE_STRING); }
	void add_comment_delimiter(const String &p_start, const String &p_end, bool p_line_only) {
		_add_delimiter(p_start, p_end, p_line_only, TYPE_COMMENT);
	}
	void remove_comment_delimiter(const String &p_start) { _remove_delimiter(p_start, TYPE_COMMENT); }
	bool has_comment_delimiter(const String &p_start) const { return _has_delimiter(p_start, TYPE_COMMENT); }
	void set_delimiter_comments(const Array &p_delimiters) { _set_delimiters(p_delimiters, TYPE_COMMENT); }
	Array get_delimiter_comments() const { return _get_delimiters(TYPE_COMMENT); }
	void clear_comment_delimiters() { _clear_delimiters(TYPE_COMMENT); }
	int is_in_comment(int p_line, int p_column = -1) const { return _is_in(p_line, p_column, TYPE_COMMENT); }
	String get_delimiter_start_key(int p_index) const;
	String get_delimiter_end_key(int p_index) const;
	// (column, line), or (-1, -1).
	Vector2 get_delimiter_start_position(int p_line, int p_column) const;
	Vector2 get_delimiter_end_position(int p_line, int p_column) const;

	// Completion
	void set_code_completion_enabled(bool p_enabled) { completion_enabled = p_enabled; }
	bool is_code_completion_enabled() const { return completion_enabled; }
	void set_code_completion_prefixes(const Array &p_prefixes);
	Array get_code_completion_prefixes() const;
	void set_code_hint(const String &p_hint);
	void set_code_hint_draw_below(bool p_below);
	String get_text_for_code_completion() const;
	void request_code_completion(bool p_force);
	void add_code_completion_option(int p_kind, const String &p_display, const String &p_insert, const Color &p_color,
			const Ref<Texture2D> &p_icon, const Variant &p_value, int p_location);
	void update_code_completion_options(bool p_force);
	Array get_code_completion_options() const;
	Dictionary get_code_completion_option(int p_index) const;
	int get_code_completion_selected_index() const { return completion_active ? completion_selected : -1; }
	void set_code_completion_selected_index(int p_index);
	void confirm_code_completion(bool p_replace);
	void cancel_code_completion();

	// Symbols
	void set_symbol_lookup_on_click(bool p_enabled);
	bool is_symbol_lookup_on_click() const { return symbol_lookup_on_click; }
	void set_symbol_tooltip_on_hover(bool p_enabled);
	bool is_symbol_tooltip_on_hover() const { return symbol_tooltip_on_hover; }
	void set_symbol_lookup_word_as_valid(bool p_valid);
	String get_text_for_symbol_lookup() const;
	String get_text_with_cursor_char(int p_line, int p_column) const;

	// Lines
	void move_lines_up() { _move_lines(false); }
	void move_lines_down() { _move_lines(true); }
	void delete_lines();
	void join_lines(const String &p_ending);
	void duplicate_selection();
	void duplicate_lines();
};

#endif
