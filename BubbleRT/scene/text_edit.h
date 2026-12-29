// text_edit.h - LineEdit and TextEdit, over what they share: a caret, a selection, undo, the
// clipboard and the keys that go with them.
#ifndef FZ_TEXT_EDIT_H
#define FZ_TEXT_EDIT_H

#include "control.h"
#include "syntax_highlighter.h"

class HScrollBar;
class VScrollBar;

// The base class of both; it cannot be created.
class TextField : public Control {
	FZCLASS(TextField, Control)

	struct Edit {
		int at;
		std::vector<uint32_t> removed, inserted;
		int caret_before, anchor_before, caret_after, anchor_after;
		bool typed; // Joined with typing that follows it.
	};
	std::vector<Edit> undo_stack, redo_stack;

	void _apply(const Edit &p_edit, bool p_undo);

protected:
	std::vector<uint32_t> text;
	int caret, anchor; // Positions in the text; the selection is between them.
	bool editable, selecting;
	bool keep_selection; // The click that gives focus leaves what focusing selected.
	String placeholder_text;
	double caret_time; // When the caret last moved: it blinks from then.

	static void _bind_methods();
	void _notification(int p_what);

	// The one way text changes by the user's hand: replaces a range and moves the caret.
	// Without p_caret, it goes after what was put in; without p_anchor, nothing is selected.
	bool _replace(int p_from, int p_to, const std::vector<uint32_t> &p_with, bool p_typed, int p_caret = -1, int p_anchor = -1);
	virtual void _type(uint32_t p_char); // A character from the keyboard.
	// After p_removed at p_at became p_inserted, before _text_updated(). Both are null for a whole new text.
	virtual void _text_edited(int p_at, const std::vector<uint32_t> *p_removed, const std::vector<uint32_t> *p_inserted) {}
	// Where the caret stops when it goes to p_at in a direction, for text that is not shown.
	virtual int _visible_position(int p_at, int p_direction) const { return p_at; }
	void _set_text(const String &p_text);
	void _move_caret(int p_to, bool p_select);
	int _word_edge(int p_from, int p_direction) const;
	void _select_word(int p_at);
	bool _caret_shown() const;
	virtual bool _is_multiline() const { return false; }
	virtual bool _is_secret() const { return false; }
	virtual int _max_length() const { return 0; }
	virtual void _text_updated(bool p_by_user) {}
	virtual void _caret_moved() { queue_redraw(); }
	virtual int _position_at(const Vector2 &p_point) const { return 0; }
	virtual int _line_start(int p_at) const { return 0; }
	virtual int _line_end(int p_at) const { return (int)text.size(); }
	virtual bool _extra_key(const InputEventKey *p_key) { return false; }
	virtual void _gui_input(const Ref<InputEvent> &p_event);
	virtual Color _font_color() const = 0;
	// The distance between tab stops, or 0 when a tab is as wide as four spaces anywhere.
	virtual float _tab_stop() const { return 0; }
	// Draws p_from to p_to with the selected part highlighted, the baseline starting at p_at.
	// p_colors has a color for each character, or is null.
	void _draw_run(int p_from, int p_to, const Vector2 &p_at, bool p_newline, const Color *p_colors = NULL) const;
	// p_x is how far the characters are from the start of their row, which tab stops count from.
	float _advance(int p_index, float p_x) const;
	float _width(int p_from, int p_to, float p_x = 0) const;
	static float _advance_of(uint32_t p_char, const Font *p_font, int p_size, float p_stop, float p_x);

public:
	TextField();
	String get_text() const { return utf8_encode(text, 0, (int)text.size()); }
	void clear();
	void set_editable(bool p_editable);
	bool is_editable() const { return editable; }
	UI_FIELD(String, placeholder_text, queue_redraw())
	bool has_selection() const { return caret != anchor; }
	int get_selection_from() const { return fz_min(caret, anchor); }
	int get_selection_to() const { return fz_max(caret, anchor); }
	String get_selected_text() const { return utf8_encode(text, get_selection_from(), get_selection_to()); }
	void select(int p_from, int p_to);
	void select_all() { select(0, -1); }
	void select_all_on_enter() {
		select_all();
		keep_selection = true;
	}
	void deselect();
	void insert_text_at_caret(const String &p_text);
	void copy() const;
	void cut();
	void paste();
	void undo();
	void redo();
	bool has_undo() const { return !undo_stack.empty(); }
	bool has_redo() const { return !redo_stack.empty(); }
};

class LineEdit : public TextField {
	FZCLASS(LineEdit, TextField)
	int alignment, max_length;
	bool secret, clear_button_enabled, expand_to_text_length, select_all_on_focus;
	float scroll;

	Rect2 _get_text_rect() const;
	Rect2 _get_clear_rect() const;
	float _get_start() const; // The x of the first character.

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual bool _is_secret() const { return secret; }
	virtual int _max_length() const { return max_length; }
	virtual void _text_updated(bool p_by_user);
	virtual void _caret_moved();
	virtual int _position_at(const Vector2 &p_point) const;
	virtual bool _extra_key(const InputEventKey *p_key);
	virtual void _gui_input(const Ref<InputEvent> &p_event);
	virtual Color _font_color() const;
	virtual Vector2 _get_minimum_size() const;
	virtual void _resized() { _caret_moved(); }
	virtual void _draw();

public:
	LineEdit();
	void set_text(const String &p_text);
	UI_FIELD(int, alignment, queue_redraw())
	UI_FIELD(int, max_length, )
	UI_FIELD_BOOL(secret, _caret_moved())
	UI_FIELD_BOOL(clear_button_enabled, _caret_moved())
	UI_FIELD_BOOL(expand_to_text_length, update_minimum_size())
	UI_FIELD_BOOL(select_all_on_focus, )
	int get_caret_column() const { return caret; }
	void set_caret_column(int p_column) { _move_caret(p_column, false); }
	virtual int get_cursor_shape(const Vector2 &p_position) const;
};

class TextEdit : public TextField {
	FZCLASS(TextEdit, TextField)
	bool rows_valid;
	float widest; // Of the rows, when they are not wrapped.
	float wanted_x; // The column that moving up and down keeps to, or -1.
	int wrap_mode;
	bool highlight_current_line;
	Ref<SyntaxHighlighter> syntax_highlighter;
	// What the highlighter has left open at the end of each line, for as many as are known.
	mutable std::vector<int> highlight_states;

	void _update_rows();
	void _show_caret();
	void _scrolled(double p_value) { queue_redraw(); }
	void _highlighter_changed();

protected:
	struct Row {
		int from, to; // Without the newline.
		int line;
	};
	std::vector<Row> rows; // What is on screen lines, wrapped or not.
	std::vector<int> lines; // Where each line starts.
	HScrollBar *h_scroll;
	VScrollBar *v_scroll;

	void _update_scroll(); // Lays the rows out again.
	int _row_of(int p_at) const;
	float _row_height() const;
	Rect2 _get_view() const;
	int _line_at(int p_at) const;
	int _line_from(int p_line) const { return lines[p_line]; }
	int _line_to(int p_line) const { return p_line + 1 < (int)lines.size() ? lines[p_line + 1] - 1 : (int)text.size(); }
	// Where the top left of a character is in the control.
	Vector2 _get_position_of(int p_at) const;
	// The character at a point, or -1 where there is none.
	int _character_at(const Vector2 &p_point) const;
	bool _get_line_colors(int p_line, std::vector<Color> &r_colors) const;

	virtual bool _is_line_hidden(int p_line) const { return false; }
	virtual float _get_gutter_width() const { return 0; } // Left of the text.
	// Drawing under the text, clipped to its view, and over everything. p_origin is where the first row starts.
	virtual void _draw_under(const Rect2 &p_view, const Vector2 &p_origin) {}
	virtual void _draw_over(const Rect2 &p_view, const Vector2 &p_origin) {}

	static void _bind_methods();
	void _notification(int p_what);
	virtual bool _is_multiline() const { return true; }
	virtual void _text_edited(int p_at, const std::vector<uint32_t> *p_removed, const std::vector<uint32_t> *p_inserted);
	virtual void _text_updated(bool p_by_user);
	virtual void _caret_moved();
	virtual int _position_at(const Vector2 &p_point) const;
	virtual int _line_start(int p_at) const;
	virtual int _line_end(int p_at) const;
	virtual bool _extra_key(const InputEventKey *p_key);
	virtual void _gui_input(const Ref<InputEvent> &p_event);
	virtual Color _font_color() const;
	virtual Vector2 _get_minimum_size() const;
	virtual void _resized();
	virtual void _draw();

public:
	TextEdit();
	void set_text(const String &p_text);
	void set_wrap_mode(int p_mode);
	int get_wrap_mode() const { return wrap_mode; }
	UI_FIELD_BOOL(highlight_current_line, queue_redraw())
	void set_syntax_highlighter(const Ref<SyntaxHighlighter> &p_highlighter);
	Ref<SyntaxHighlighter> get_syntax_highlighter() const { return syntax_highlighter; }
	// { column: { "color": color } } for each column where the color changes.
	Dictionary get_line_syntax_highlighting(int p_line) const;
	int get_line_count() const { return (int)lines.size(); }
	String get_line(int p_line) const;
	int get_caret_line() const;
	int get_caret_column() const;
	void set_caret(int p_line, int p_column);
	Vector2 get_caret_draw_pos() const { return _get_position_of(caret); }
	// (column, line), or (-1, -1) where there is no text.
	Vector2i get_line_column_at_pos(const Vector2 &p_position) const;
	void set_scroll_vertical(double p_row);
	double get_scroll_vertical() const;
	virtual int get_cursor_shape(const Vector2 &p_position) const { return CURSOR_IBEAM; }
};

#endif
