#include "code_edit.h"

#include "../core/scene_tree.h"
#include "ranges.h"

#include <algorithm>
#include <iterator>

typedef std::vector<uint32_t> Text;

static const double HOVER_MSEC = 500;
static const char *const HINT_MARK = "\xEF\xBF\xBF"; // U+FFFF, around the current argument in a hint.

static Text decode(const String &p_text) {
	Text out;
	utf8_decode(p_text, out);
	return out;
}

static void append(Text &r_text, const Text &p_more) {
	r_text.insert(r_text.end(), p_more.begin(), p_more.end());
}

static bool is_space(uint32_t p_char) {
	return p_char == ' ' || p_char == '\t';
}

static uint32_t to_lower(uint32_t p_char) {
	return p_char >= 'A' && p_char <= 'Z' ? p_char + 32 : p_char;
}

static bool contains(const Text &p_set, uint32_t p_char) {
	return std::find(p_set.begin(), p_set.end(), p_char) != p_set.end();
}

static int count_lines(const Text &p_text) {
	return (int)std::count(p_text.begin(), p_text.end(), (uint32_t)'\n');
}

// The first characters of a list of strings, and back.
static Text first_characters(const Array &p_strings) {
	Text out;
	for (int i = 0; i < p_strings.size(); i++) {
		Text one = decode(p_strings.get(i).as_string());
		if (!one.empty()) {
			out.push_back(one[0]);
		}
	}
	return out;
}

static Array to_strings(const Text &p_characters) {
	Array out;
	for (int i = 0; i < (int)p_characters.size(); i++) {
		out.push_back(utf8_encode(p_characters, i, i + 1));
	}
	return out;
}

CodeEdit::CodeEdit() :
		flags(1, 0),
		draw_breakpoints(false),
		draw_bookmarks(false),
		draw_executing(false),
		draw_line_numbers(false),
		zero_pad_line_numbers(false),
		draw_fold_gutter(false),
		line_numbers_min_digits(3),
		indent_size(4),
		indent_use_spaces(false),
		indent_automatic(false),
		indent_prefixes(decode(":{[(")),
		auto_brace_completion_enabled(false),
		highlight_matching(false),
		marks_valid(false),
		region_start_tag("region"),
		region_end_tag("endregion"),
		line_folding(false),
		completion_enabled(false),
		completion_active(false),
		completion_forced(false),
		completion_dragging(false),
		swallow_space(false),
		completion_selected(0),
		completion_first(0),
		completion_caret(0),
		completion_base(0),
		completion_width(0),
		code_hint_draw_below(true),
		symbol_lookup_on_click(false),
		symbol_tooltip_on_hover(false),
		ctrl_held(false),
		lookup_from(-1),
		lookup_to(-1),
		lookup_new_from(-1),
		lookup_new_to(-1),
		hover_at(-1),
		hover_since(0) {
	add_string_delimiter("\"", "\"", false);
	add_string_delimiter("'", "'", false);
	add_auto_brace_completion_pair("(", ")");
	add_auto_brace_completion_pair("{", "}");
	add_auto_brace_completion_pair("[", "]");
	add_auto_brace_completion_pair("\"", "\"");
	add_auto_brace_completion_pair("'", "'");
}

void CodeEdit::_notification(int p_what) {
	if (p_what == NOTIFICATION_FOCUS_EXIT) {
		cancel_code_completion();
		ctrl_held = false;
		_update_lookup(Vector2(), false);
	} else if (p_what == NOTIFICATION_MOUSE_EXIT) {
		_update_lookup(Vector2(), false);
		hover_at = -1;
	} else if (p_what == NOTIFICATION_PROCESS && symbol_tooltip_on_hover) {
		if (hover_at < 0) {
			set_process(false);
		} else if (SceneTree::get_ticks_msec() >= hover_since + HOVER_MSEC) {
			set_process(false);
			int from, to, line = _line_at(hover_at);
			if (hover_at < (int)text.size() && _get_symbol_at(hover_at, from, to)) {
				emit_signal("symbol_hovered", utf8_encode(text, from, to), line, hover_at - _line_from(line));
			}
		}
	}
}

// What follows from a change of the text

void CodeEdit::_text_edited(int p_at, const Text *p_removed, const Text *p_inserted) {
	int line = p_removed ? _line_at(p_at) : 0;
	bool at_start = p_at == _line_from(line);
	TextEdit::_text_edited(p_at, p_removed, p_inserted);
	marks_valid = false;
	lookup_from = lookup_new_from = hover_at = -1;
	if ((int)delimiter_states.size() > line) {
		delimiter_states.resize(line);
	}
	if (!p_removed) {
		flags.assign(lines.size(), 0);
		return;
	}
	int out = count_lines(*p_removed), in = count_lines(*p_inserted);
	if (out == in) {
		return;
	}
	// The marks of a line stay with its text. A fold opens when lines come or go in it.
	if (!at_start || out || _is_line_hidden(line)) {
		_unfold(line);
	}
	if (out && (_is_line_hidden(line + out) || (!at_start && in))) {
		_unfold(line + out);
	}
	if (out) {
		uint8_t last = flags[line + out];
		flags.erase(flags.begin() + line + 1, flags.begin() + line + out + 1);
		flags[line] = at_start ? last : flags[line] | last;
	}
	flags.insert(flags.begin() + (at_start ? line : line + 1), in, 0);
}

void CodeEdit::_text_updated(bool p_by_user) {
	cancel_code_completion();
	TextEdit::_text_updated(p_by_user);
	_sync_breakpoints();
}

void CodeEdit::_caret_moved() {
	marks_valid = false;
	if (completion_active && caret != completion_caret) {
		cancel_code_completion();
	}
	bool caret_shown = _is_line_hidden(_line_at(caret)) && _unfold(_line_at(caret));
	bool anchor_shown = _is_line_hidden(_line_at(anchor)) && _unfold(_line_at(anchor));
	if (caret_shown || anchor_shown) {
		_update_scroll();
	}
	TextEdit::_caret_moved();
}

int CodeEdit::_visible_position(int p_at, int p_direction) const {
	int at = fz_clamp(p_at, 0, (int)text.size()), line = _line_at(at);
	if (!_is_line_hidden(line)) {
		return at;
	}
	int next = line, before = line;
	while (next < (int)lines.size() && _is_line_hidden(next)) {
		next++;
	}
	while (before > 0 && _is_line_hidden(before)) {
		before--;
	}
	return p_direction > 0 && next < (int)lines.size() ? _line_from(next) : _line_to(before);
}

float CodeEdit::_tab_stop() const {
	return (float)(indent_size * get_theme_font()->get_char_advance(' ', get_theme_font_size()));
}

// Strings and comments

int CodeEdit::_scan_line(int p_line, int p_state, std::vector<Span> *r_spans) const {
	int from = _line_from(p_line), to = _line_to(p_line), open = p_state, start = -1;
	for (int i = from; i < to || open >= 0;) {
		if (open < 0) {
			if (text[i] == '\\') {
				i += 2;
				continue;
			}
			for (size_t d = 0; d < delimiters.size() && open < 0 && is_symbol(text[i]); d++) {
				if (text_has(text, i, to, delimiters[d].start)) {
					open = (int)d;
				}
			}
			if (open < 0) {
				i++;
				continue;
			}
			start = i - from;
			i += (int)delimiters[open].start.size();
		}
		const Delimiter &d = delimiters[open];
		int end = d.line_only ? -1 : text_find_end(text, i, to, d.end);
		if (r_spans) {
			Span s = { start, end < 0 ? to - from + 1 : end - from, open, end >= 0 || d.line_only };
			r_spans->push_back(s);
		}
		if (end < 0) {
			return d.line_only ? -1 : open;
		}
		open = -1;
		i = end;
	}
	return -1;
}

int CodeEdit::_column_state(int p_line) const {
	while ((int)delimiter_states.size() < p_line) {
		int line = (int)delimiter_states.size();
		delimiter_states.push_back(_scan_line(line, line ? delimiter_states[line - 1] : -1, NULL));
	}
	return p_line ? delimiter_states[p_line - 1] : -1;
}

bool CodeEdit::_find_span(int p_line, int p_column, Span &r_span) const {
	std::vector<Span> spans;
	_scan_line(p_line, _column_state(p_line), &spans);
	for (size_t i = 0; i < spans.size(); i++) {
		if (spans[i].from < p_column && p_column < spans[i].to) {
			r_span = spans[i];
			return true;
		}
	}
	return false;
}

int CodeEdit::_is_in(int p_line, int p_column, DelimiterType p_type) const {
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), -1);
	if (p_column >= 0) {
		Span s;
		return _find_span(p_line, p_column, s) && delimiters[s.delimiter].type == p_type ? s.delimiter : -1;
	}
	// The whole line, but for the spaces around it.
	std::vector<Span> spans;
	_scan_line(p_line, _column_state(p_line), &spans);
	if (spans.empty() || delimiters[spans[0].delimiter].type != p_type) {
		return -1;
	}
	int first = _get_indent_end(p_line), last = _line_to(p_line), from = _line_from(p_line);
	while (last > first && is_space(text[last - 1])) {
		last--;
	}
	return first == last || (spans[0].from <= first - from && spans[0].to >= last - from) ? spans[0].delimiter : -1;
}

void CodeEdit::_delimiters_changed() {
	delimiter_states.clear();
	marks_valid = false;
	queue_redraw();
}

void CodeEdit::_add_delimiter(const String &p_start, const String &p_end, bool p_line_only, DelimiterType p_type) {
	Delimiter d;
	d.type = p_type;
	d.start_key = p_start;
	d.end_key = p_end;
	d.start = decode(p_start);
	d.end = decode(p_end);
	d.line_only = p_line_only || p_end.empty();
	ERR_FAIL_COND_MSG(d.start.empty() || !is_symbol(d.start[0]), "A delimiter must start with a symbol");
	size_t at = 0;
	for (size_t i = 0; i < delimiters.size(); i++) {
		ERR_FAIL_COND_MSG(delimiters[i].start_key == p_start, "There is a delimiter with the start key '" + p_start + "' already");
		at += delimiters[i].start.size() > d.start.size();
	}
	delimiters.insert(delimiters.begin() + at, d);
	_delimiters_changed();
}

void CodeEdit::_remove_delimiter(const String &p_start, DelimiterType p_type) {
	for (size_t i = 0; i < delimiters.size(); i++) {
		if (delimiters[i].start_key == p_start && delimiters[i].type == p_type) {
			delimiters.erase(delimiters.begin() + i);
			_delimiters_changed();
			return;
		}
	}
}

bool CodeEdit::_has_delimiter(const String &p_start, DelimiterType p_type) const {
	for (size_t i = 0; i < delimiters.size(); i++) {
		if (delimiters[i].start_key == p_start) {
			return delimiters[i].type == p_type;
		}
	}
	return false;
}

void CodeEdit::_clear_delimiters(DelimiterType p_type) {
	for (size_t i = delimiters.size(); i-- > 0;) {
		if (delimiters[i].type == p_type) {
			delimiters.erase(delimiters.begin() + i);
		}
	}
	_delimiters_changed();
}

void CodeEdit::_set_delimiters(const Array &p_delimiters, DelimiterType p_type) {
	_clear_delimiters(p_type);
	for (int i = 0; i < p_delimiters.size(); i++) {
		String start, end;
		split_region_keys(p_delimiters.get(i).as_string(), start, end);
		if (!start.empty()) {
			_add_delimiter(start, end, false, p_type);
		}
	}
}

Array CodeEdit::_get_delimiters(DelimiterType p_type) const {
	Array out;
	for (size_t i = 0; i < delimiters.size(); i++) {
		if (delimiters[i].type == p_type) {
			out.push_back(delimiters[i].start_key + (delimiters[i].end_key.empty() ? "" : " ") + delimiters[i].end_key);
		}
	}
	return out;
}

String CodeEdit::get_delimiter_start_key(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, (int)delimiters.size(), String());
	return delimiters[p_index].start_key;
}

String CodeEdit::get_delimiter_end_key(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, (int)delimiters.size(), String());
	return delimiters[p_index].end_key;
}

Vector2 CodeEdit::get_delimiter_start_position(int p_line, int p_column) const {
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), Vector2(-1, -1));
	Span s;
	if (!_find_span(p_line, p_column, s)) {
		return Vector2(-1, -1);
	}
	int line = p_line;
	while (s.from < 0 && line > 0) {
		line--;
		std::vector<Span> spans;
		_scan_line(line, _column_state(line), &spans);
		s = spans.back();
	}
	return Vector2((float)s.from + 1, (float)line);
}

Vector2 CodeEdit::get_delimiter_end_position(int p_line, int p_column) const {
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), Vector2(-1, -1));
	Span s;
	if (!_find_span(p_line, p_column, s)) {
		return Vector2(-1, -1);
	}
	for (int line = p_line; !s.ends;) {
		if (++line >= (int)lines.size()) {
			return Vector2(-1, -1);
		}
		std::vector<Span> spans;
		_scan_line(line, _column_state(line), &spans);
		s = spans.front();
		p_line = line;
	}
	return Vector2((float)s.to, (float)p_line);
}

// Indenting

void CodeEdit::set_indent_size(int p_size) {
	ERR_FAIL_COND_MSG(p_size <= 0, "The indent size must be more than 0");
	indent_size = p_size;
	_update_scroll();
	queue_redraw();
}

void CodeEdit::set_indent_automatic_prefixes(const Array &p_prefixes) {
	indent_prefixes = first_characters(p_prefixes);
}

Array CodeEdit::get_indent_automatic_prefixes() const {
	return to_strings(indent_prefixes);
}

int CodeEdit::_get_indent_end(int p_line) const {
	int at = _line_from(p_line), end = _line_to(p_line);
	while (at < end && is_space(text[at])) {
		at++;
	}
	return at;
}

bool CodeEdit::_is_blank(int p_line) const {
	return _get_indent_end(p_line) == _line_to(p_line);
}

int CodeEdit::get_first_non_whitespace_column(int p_line) const {
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), 0);
	return _get_indent_end(p_line) - _line_from(p_line);
}

int CodeEdit::get_indent_level(int p_line) const {
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), 0);
	int level = 0;
	for (int i = _line_from(p_line), end = _get_indent_end(p_line); i < end; i++) {
		level += text[i] == '\t' ? indent_size : 1;
	}
	return level;
}

Text CodeEdit::_get_indent_unit() const {
	return indent_use_spaces ? Text(indent_size, ' ') : Text(1, '\t');
}

void CodeEdit::_get_selected_lines(int &r_first, int &r_last) const {
	r_first = _line_at(get_selection_from());
	r_last = _line_at(get_selection_to());
	if (r_last > r_first && get_selection_to() == _line_from(r_last)) {
		r_last--; // Only its start is selected.
	}
}

void CodeEdit::_set_indents(int p_first, const std::vector<Text> &p_indents) {
	int last = p_first + (int)p_indents.size() - 1, start = _line_from(p_first);
	int from[2] = { caret, anchor }, to[2] = { caret, anchor };
	Text out;
	for (int line = p_first; line <= last; line++) {
		const Text &indent = p_indents[line - p_first];
		int at = _line_from(line), end = _line_to(line), after = _get_indent_end(line), now = start + (int)out.size();
		int change = (int)indent.size() - (after - at);
		for (int i = 0; i < 2; i++) {
			if (from[i] >= at && from[i] <= end) {
				// A selection from the start of a line stays there.
				to[i] = from[i] == at && has_selection() ? now : now + fz_max(0, from[i] - at + change);
			} else if (from[i] > end) {
				to[i] = from[i] + now - at + change;
			}
		}
		append(out, indent);
		append(out, _slice(after, end));
		if (line < last) {
			out.push_back('\n');
		}
	}
	if (out != _slice(start, _line_to(last))) {
		_replace(start, _line_to(last), out, false, to[0], to[1]);
	}
}

void CodeEdit::_shift_lines(bool p_right) {
	if (!editable) {
		return;
	}
	int first, last;
	_get_selected_lines(first, last);
	std::vector<Text> indents;
	for (int line = first; line <= last; line++) {
		Text indent = _slice(_line_from(line), _get_indent_end(line));
		int column = (int)indent.size();
		if (p_right && _line_from(line) != _line_to(line)) {
			Text more = indent_use_spaces ? Text(indent_size - column % indent_size, ' ') : _get_indent_unit();
			indent.insert(indent.begin(), more.begin(), more.end());
		} else if (!p_right && column) {
			int less = indent[0] == '\t' ? 1 : 0;
			for (int most = column % indent_size ? column % indent_size : indent_size; less < most && indent[0] == ' ' && indent[less] == ' ';) {
				if (++less >= column) {
					break;
				}
			}
			indent.erase(indent.begin(), indent.begin() + less);
		}
		indents.push_back(indent);
	}
	_set_indents(first, indents);
}

void CodeEdit::indent_lines() {
	_shift_lines(true);
}

void CodeEdit::unindent_lines() {
	_shift_lines(false);
}

void CodeEdit::do_indent() {
	if (!editable) {
		return;
	}
	if (has_selection()) {
		indent_lines();
		return;
	}
	Text more = _get_indent_unit();
	if (indent_use_spaces) {
		more.resize(indent_size - get_caret_column() % indent_size);
	}
	_replace(caret, caret, more, false);
}

void CodeEdit::convert_indent(int p_from_line, int p_to_line) {
	int first = fz_max(p_from_line, 0), last = p_to_line < 0 ? (int)lines.size() - 1 : p_to_line;
	ERR_FAIL_COND(last >= (int)lines.size() || last < first);
	if (!editable) {
		return;
	}
	std::vector<Text> indents;
	for (int line = first; line <= last; line++) {
		Text old = _slice(_line_from(line), _get_indent_end(line)), indent;
		if (is_in_string(line) != -1) {
			indents.push_back(old);
			continue;
		}
		int spaces = 0;
		for (size_t i = 0; i < old.size(); i++) {
			if (indent_use_spaces) {
				append(indent, old[i] == '\t' ? _get_indent_unit() : Text(1, ' '));
				continue;
			}
			indent.push_back(old[i]);
			spaces = old[i] == ' ' ? spaces + 1 : 0;
			if (spaces == indent_size) {
				indent.resize(indent.size() - spaces);
				indent.push_back('\t');
				spaces = 0;
			}
		}
		indents.push_back(indent);
	}
	_set_indents(first, indents);
}

void CodeEdit::_new_line(bool p_split, bool p_above) {
	int from = p_split ? get_selection_from() : caret, line = _line_at(from), start = _line_from(line);
	int to = p_split ? get_selection_to() : _line_to(line);
	if (!p_split) {
		from = to;
	}
	Text indent = _slice(start, p_split ? fz_min(from, _get_indent_end(line)) : _get_indent_end(line)), out;
	if (p_above) {
		out = indent;
		out.push_back('\n');
		_replace(start, start, out, false, start + (int)indent.size());
		return;
	}
	out.push_back('\n');
	append(out, indent);
	int caret_to = -1;
	if (indent_automatic && is_in_comment(line) == -1) {
		// Whether the last character is one to indent after, apart from spaces and comments.
		uint32_t prefix = 0;
		for (int i = start; i < from; i++) {
			if (contains(indent_prefixes, text[i]) && is_in_comment(line, i - start) == -1) {
				prefix = text[i];
			} else if (prefix && !is_space(text[i]) && is_in_comment(line, i - start + 1) == -1) {
				prefix = 0;
			}
		}
		if (prefix) {
			append(out, _get_indent_unit());
			Text close = decode(get_auto_brace_completion_close_key(utf8_encode(Text(1, prefix), 0, 1)));
			if (p_split && text_has(text, to, (int)text.size(), close)) {
				caret_to = from + (int)out.size();
				out.push_back('\n');
				append(out, indent);
			}
		}
	}
	_replace(from, to, out, false, caret_to);
}

// Braces

void CodeEdit::set_auto_brace_completion_highlight_matching(bool p_enabled) {
	highlight_matching = p_enabled;
	marks_valid = false;
	queue_redraw();
}

void CodeEdit::add_auto_brace_completion_pair(const String &p_open, const String &p_close) {
	Pair pair;
	pair.open = decode(p_open);
	pair.close = decode(p_close);
	ERR_FAIL_COND_MSG(pair.open.empty() || pair.close.empty(), "The keys of a brace pair cannot be empty");
	ERR_FAIL_COND_MSG(!is_symbol(pair.open[0]) || !is_symbol(pair.close[0]), "The keys of a brace pair must be symbols");
	ERR_FAIL_COND_MSG(has_auto_brace_completion_open_key(p_open), "There is a brace pair with the open key '" + p_open + "' already");
	size_t at = 0;
	while (at < pairs.size() && pairs[at].open.size() >= pair.open.size()) {
		at++;
	}
	pairs.insert(pairs.begin() + at, pair);
	marks_valid = false;
	queue_redraw();
}

void CodeEdit::set_auto_brace_completion_pairs(const Dictionary &p_pairs) {
	pairs.clear();
	for (int i = 0; i < p_pairs.size(); i++) {
		add_auto_brace_completion_pair(p_pairs.get_key_at_index(i).as_string(), p_pairs.get_value_at_index(i).as_string());
	}
	marks_valid = false;
	queue_redraw();
}

Dictionary CodeEdit::get_auto_brace_completion_pairs() const {
	Dictionary out;
	for (size_t i = 0; i < pairs.size(); i++) {
		out.set(utf8_encode(pairs[i].open, 0, (int)pairs[i].open.size()), utf8_encode(pairs[i].close, 0, (int)pairs[i].close.size()));
	}
	return out;
}

bool CodeEdit::has_auto_brace_completion_open_key(const String &p_open) const {
	return !get_auto_brace_completion_close_key(p_open).empty();
}

bool CodeEdit::has_auto_brace_completion_close_key(const String &p_close) const {
	Text close = decode(p_close);
	for (size_t i = 0; i < pairs.size(); i++) {
		if (pairs[i].close == close) {
			return true;
		}
	}
	return false;
}

String CodeEdit::get_auto_brace_completion_close_key(const String &p_open) const {
	Text open = decode(p_open);
	for (size_t i = 0; i < pairs.size(); i++) {
		if (pairs[i].open == open) {
			return utf8_encode(pairs[i].close, 0, (int)pairs[i].close.size());
		}
	}
	return String();
}

int CodeEdit::_open_pair_before(int p_at) const {
	int start = _line_from(_line_at(p_at));
	for (size_t i = 0; i < pairs.size(); i++) {
		int from = p_at - (int)pairs[i].open.size();
		if (from >= start && text_has(text, from, p_at, pairs[i].open)) {
			return (int)i;
		}
	}
	return -1;
}

int CodeEdit::_close_pair_at(int p_at) const {
	for (size_t i = 0; i < pairs.size(); i++) {
		if (text_has(text, p_at, (int)text.size(), pairs[i].close)) {
			return (int)i;
		}
	}
	return -1;
}

void CodeEdit::_type(uint32_t p_char) {
	Text typed(1, p_char);
	if (!auto_brace_completion_enabled) {
		TextEdit::_type(p_char);
		return;
	}
	String key = utf8_encode(typed, 0, 1);
	if (has_selection()) {
		// Around the selection.
		Text close = decode(get_auto_brace_completion_close_key(key));
		int from = get_selection_from(), to = get_selection_to();
		if (close.empty()) {
			TextEdit::_type(p_char);
			return;
		}
		append(typed, _slice(from, to));
		append(typed, close);
		_replace(from, to, typed, false, to + 1);
		return;
	}
	int line = _line_at(caret), column = caret - _line_from(line), end = _line_to(line), closing = _close_pair_at(caret);
	bool quote = has_string_delimiter(key);
	bool plain = (quote && column > 0 && !is_symbol(text[caret - 1]) && closing < 0) || (caret < end && !is_symbol(text[caret]));
	if (!plain && closing >= 0 && pairs[closing].close[0] == p_char) {
		_move_caret(caret + (int)pairs[closing].close.size(), false); // Over the one that is there.
		return;
	}
	if (plain || is_in_comment(line, column) != -1 || (quote && is_in_string(line, column) != -1)) {
		TextEdit::_type(p_char);
		return;
	}
	for (size_t i = 0; i < pairs.size(); i++) {
		const Text &open = pairs[i].open;
		int before = (int)open.size() - 1;
		if (open[before] == p_char && before <= column &&
				(before == 0 || text_has(text, caret - before, caret, Text(open.begin(), open.end() - 1)))) {
			append(typed, pairs[i].close);
			_replace(caret, caret, typed, false, caret + 1);
			return;
		}
	}
	TextEdit::_type(p_char);
}

void CodeEdit::_backspace() {
	int from = get_selection_from(), to = get_selection_to();
	if (from == to) {
		if (from == 0) {
			return;
		}
		int line = _line_at(caret), column = caret - _line_from(line);
		int pair = auto_brace_completion_enabled ? _open_pair_before(caret) : -1;
		from--;
		if (pair >= 0) {
			from = caret - (int)pairs[pair].open.size();
			if (_close_pair_at(caret) == pair) {
				to += (int)pairs[pair].close.size();
			}
		} else if (indent_use_spaces && column > 0 && _get_indent_end(line) >= caret && text[from] == ' ') {
			int stop = caret - (column % indent_size ? column % indent_size : indent_size);
			while (from > stop && text[from - 1] == ' ') {
				from--;
			}
		}
	}
	_replace(from, to, Text(), false);
}

// Finds the partners of the braces at the caret.
void CodeEdit::_update_marks() const {
	marks_valid = true;
	marks.clear();
	for (int before = 0; before < 2; before++) {
		int pair = -1, at = 0;
		for (size_t i = 0; i < pairs.size() && pair < 0; i++) {
			const Pair &p = pairs[i];
			at = before ? caret - (int)p.close.size() : caret;
			if (p.open != p.close && at >= 0 && text_has(text, at, (int)text.size(), before ? p.close : p.open)) {
				pair = (int)i;
			}
		}
		if (pair < 0) {
			continue;
		}
		int line = _line_at(at);
		Span span;
		// Only braces outside of strings and comments, or in the same line's one.
		bool in_span = _find_span(line, at - _line_from(line) + 1, span);
		Mark own = { at, (int)(before ? pairs[pair].close : pairs[pair].open).size(), true }, other = { -1, 0, false };
		std::vector<int> open(1, pair);
		for (int l = line; !open.empty() && l >= 0 && l < (int)lines.size() && (l == line || !in_span); l += before ? -1 : 1) {
			std::vector<Span> spans;
			_scan_line(l, _column_state(l), &spans);
			int from = _line_from(l), to = _line_to(l), i = l == line ? (before ? at - 1 : at + own.length) : (before ? to - 1 : from);
			for (; !open.empty() && i >= from && i < to; i += before ? -1 : 1) {
				int column = i - from + 1;
				bool skip = in_span && !(span.from < column && column < span.to);
				for (size_t s = 0; s < spans.size() && !skip && !in_span; s++) {
					skip = spans[s].from < column && column < spans[s].to;
				}
				for (size_t p = 0; p < pairs.size() && !skip; p++) {
					if (pairs[p].open == pairs[p].close) {
						continue;
					}
					const Text &more = before ? pairs[p].close : pairs[p].open, &less = before ? pairs[p].open : pairs[p].close;
					if (text_has(text, i, to, more)) {
						open.push_back((int)p);
						break;
					}
					if (text_has(text, i, to, less)) {
						other.at = i;
						other.length = (int)less.size();
						own.mismatch = open.back() != (int)p;
						open.pop_back();
						if (own.mismatch) {
							open.clear();
						}
						break;
					}
				}
			}
		}
		if (!open.empty()) { // Never closed.
			own.mismatch = true;
			other.at = -1;
		}
		marks.push_back(own);
		if (other.at >= 0) {
			other.mismatch = own.mismatch;
			marks.push_back(other);
		}
	}
}

// Marks of lines

bool CodeEdit::_set_flag(int p_line, int p_flag, bool p_on) {
	ERR_FAIL_INDEX_V(p_line, (int)flags.size(), false);
	uint8_t before = flags[p_line];
	flags[p_line] = (uint8_t)(p_on ? before | p_flag : before & ~p_flag);
	queue_redraw();
	return flags[p_line] != before;
}

bool CodeEdit::_has_flag(int p_line, int p_flag) const {
	ERR_FAIL_INDEX_V(p_line, (int)flags.size(), false);
	return (flags[p_line] & p_flag) != 0;
}

Array CodeEdit::_get_flagged(int p_flag) const {
	Array out;
	for (size_t i = 0; i < flags.size(); i++) {
		if (flags[i] & p_flag) {
			out.push_back((int)i);
		}
	}
	return out;
}

void CodeEdit::_clear_flagged(int p_flag) {
	for (size_t i = 0; i < flags.size(); i++) {
		flags[i] = (uint8_t)(flags[i] & ~p_flag);
	}
	queue_redraw();
}

// Tells of the breakpoints that came and went.
void CodeEdit::_sync_breakpoints() {
	std::vector<int> now, changed;
	for (size_t i = 0; i < flags.size(); i++) {
		if (flags[i] & LINE_BREAKPOINT) {
			now.push_back((int)i);
		}
	}
	std::set_symmetric_difference(breakpoints.begin(), breakpoints.end(), now.begin(), now.end(), std::back_inserter(changed));
	breakpoints.swap(now);
	for (size_t i = 0; i < changed.size(); i++) {
		emit_signal("breakpoint_toggled", changed[i]);
	}
}

void CodeEdit::set_line_as_breakpoint(int p_line, bool p_on) {
	if (_set_flag(p_line, LINE_BREAKPOINT, p_on)) {
		_sync_breakpoints();
	}
}

void CodeEdit::clear_breakpointed_lines() {
	_clear_flagged(LINE_BREAKPOINT);
	_sync_breakpoints();
}

// Folding

String CodeEdit::_get_region_comment() const {
	for (size_t i = 0; i < delimiters.size(); i++) {
		if (delimiters[i].type == TYPE_COMMENT && delimiters[i].line_only) {
			return delimiters[i].start_key;
		}
	}
	return String();
}

void CodeEdit::set_code_region_tags(const String &p_start, const String &p_end) {
	ERR_FAIL_COND_MSG(p_start.empty() || p_end.empty() || p_start == p_end, "The tags of code regions must be two different words");
	region_start_tag = p_start;
	region_end_tag = p_end;
	queue_redraw();
}

bool CodeEdit::_code_region_tag(int p_line, const String &p_tag) const {
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), false);
	String comment = _get_region_comment();
	if (comment.empty()) {
		return false;
	}
	Text tag = decode(comment + p_tag);
	int at = _get_indent_end(p_line), end = _line_to(p_line), after = at + (int)tag.size();
	return text_has(text, at, end, tag) && (after == end || is_space(text[after])) && is_in_string(p_line) == -1;
}

int CodeEdit::_get_fold_end(int p_line, bool p_check) const {
	int count = (int)lines.size();
	if (!line_folding || p_line + 1 >= count || _is_blank(p_line) || _is_line_hidden(p_line) || is_line_folded(p_line) ||
			is_line_code_region_end(p_line)) {
		return -1;
	}
	if (is_line_code_region_start(p_line)) {
		for (int i = p_line + 1, level = 1; i < count; i++) {
			level += is_line_code_region_start(i) ? 1 : is_line_code_region_end(i) ? -1 : 0;
			if (!level) {
				return i;
			}
		}
		return -1;
	}
	bool comment = is_in_comment(p_line) != -1;
	if (comment || is_in_string(p_line) != -1) {
		DelimiterType type = comment ? TYPE_COMMENT : TYPE_STRING;
		int length = _line_to(p_line) - _line_from(p_line);
		if ((int)get_delimiter_start_position(p_line, length).y != p_line) {
			return -1;
		}
		int end = (int)get_delimiter_end_position(p_line, length).y;
		if (end == -1) {
			return count - 1;
		}
		if (end != p_line) {
			return _is_in(end, -1, type) != -1 ? end : -1;
		}
		// Comments of one line each, which fold from the first.
		if (p_line > 0 && _is_in(p_line - 1, -1, type) != -1 && !is_line_code_region_start(p_line - 1) &&
				!is_line_code_region_end(p_line - 1)) {
			return -1;
		}
		int last = p_line;
		while (last + 1 < count && _is_in(last + 1, -1, type) != -1 && !is_line_code_region_start(last + 1) &&
				!is_line_code_region_end(last + 1)) {
			last++;
			if (p_check) {
				break;
			}
		}
		return last > p_line ? last : -1;
	}
	// The lines that are indented further.
	int level = get_indent_level(p_line), last = -1;
	bool code = false;
	for (int i = p_line + 1; i < count && !(p_check && code); i++) {
		if (_is_blank(i)) {
			continue;
		}
		bool counts = is_in_comment(i) == -1 && is_in_string(i) == -1;
		if (get_indent_level(i) > level) {
			code = code || counts;
			last = i;
		} else if (counts) {
			break;
		}
	}
	return code ? last : -1;
}

bool CodeEdit::_fold(int p_line) {
	int end = _get_fold_end(p_line, false);
	for (int i = p_line + 1; i <= end; i++) {
		flags[i] |= LINE_HIDDEN;
	}
	return end >= 0;
}

// Opens the fold that a line starts or is in. Goes by the flags only, for use during edits.
bool CodeEdit::_unfold(int p_line) {
	int line = p_line, count = (int)flags.size();
	while (line > 0 && _is_line_hidden(line)) {
		line--;
	}
	bool opened = false;
	for (int i = line + 1; i < count && _is_line_hidden(i); i++) {
		flags[i] &= ~LINE_HIDDEN;
		opened = true;
	}
	return opened;
}

void CodeEdit::_folds_changed() {
	_update_scroll();
	queue_redraw();
	int line = _line_at(caret);
	if (_is_line_hidden(line) || _is_line_hidden(_line_at(anchor))) {
		// The caret goes to the end of the line that is still there.
		while (line > 0 && _is_line_hidden(line)) {
			line--;
		}
		_move_caret(_is_line_hidden(_line_at(caret)) ? _line_to(line) : caret, false);
	}
}

void CodeEdit::set_line_folding(bool p_enabled) {
	line_folding = p_enabled;
	if (!p_enabled) {
		unfold_all_lines();
	}
	queue_redraw();
}

bool CodeEdit::can_fold_line(int p_line) const {
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), false);
	return _get_fold_end(p_line, true) >= 0;
}

bool CodeEdit::is_line_folded(int p_line) const {
	ERR_FAIL_INDEX_V(p_line, (int)flags.size(), false);
	return p_line + 1 < (int)flags.size() && !_is_line_hidden(p_line) && _is_line_hidden(p_line + 1);
}

Array CodeEdit::get_folded_lines() const {
	Array out;
	for (int i = 0; i < (int)flags.size(); i++) {
		if (is_line_folded(i)) {
			out.push_back(i);
		}
	}
	return out;
}

void CodeEdit::fold_line(int p_line) {
	ERR_FAIL_INDEX(p_line, (int)lines.size());
	if (_fold(p_line)) {
		_folds_changed();
	}
}

void CodeEdit::unfold_line(int p_line) {
	ERR_FAIL_INDEX(p_line, (int)lines.size());
	if (_unfold(p_line)) {
		_folds_changed();
	}
}

void CodeEdit::fold_all_lines() {
	for (int i = 0; i < (int)lines.size(); i++) {
		_fold(i);
	}
	_folds_changed();
}

void CodeEdit::unfold_all_lines() {
	_clear_flagged(LINE_HIDDEN);
	_folds_changed();
}

void CodeEdit::toggle_foldable_line(int p_line) {
	ERR_FAIL_INDEX(p_line, (int)lines.size());
	if (is_line_folded(p_line)) {
		unfold_line(p_line);
	} else {
		fold_line(p_line);
	}
}

void CodeEdit::create_code_region() {
	String comment = _get_region_comment();
	if (!has_selection() || !editable) {
		return;
	}
	ERR_FAIL_COND_MSG(comment.empty(), "A code region needs a delimiter for comments of one line");
	int first, last;
	_get_selected_lines(first, last);
	int from = _line_from(first), to = _line_to(last);
	Text out = decode(comment + region_start_tag + " "), name = decode("New Code Region");
	int start = from + (int)out.size();
	append(out, name);
	out.push_back('\n');
	append(out, _slice(from, to));
	append(out, decode("\n" + comment + region_end_tag));
	_replace(from, to, out, false, start + (int)name.size(), start);
	fold_line(first);
}

// Lines

void CodeEdit::_move_lines(bool p_down) {
	int first, last;
	_get_selected_lines(first, last);
	if (!editable || (p_down ? last + 1 >= (int)lines.size() : first == 0)) {
		return;
	}
	// The line next to them goes to their other side.
	int other = p_down ? last + 1 : first - 1, from = fz_min(first, other), to = fz_max(last, other);
	for (int i = from; i <= to; i++) {
		_unfold(i);
	}
	Text moved = _slice(_line_from(first), _line_to(last)), passed = _get_line_text(other), out = p_down ? passed : moved;
	out.push_back('\n');
	append(out, p_down ? moved : passed);
	if (p_down) {
		std::rotate(flags.begin() + from, flags.begin() + to, flags.begin() + to + 1);
	} else {
		std::rotate(flags.begin() + from, flags.begin() + from + 1, flags.begin() + to + 1);
	}
	int by = ((int)passed.size() + 1) * (p_down ? 1 : -1);
	if (!_replace(_line_from(from), _line_to(to), out, false, caret + by, anchor + by)) {
		_folds_changed();
	}
}

void CodeEdit::delete_lines() {
	if (!editable) {
		return;
	}
	int first, last, count = (int)lines.size(), column = get_caret_column();
	_get_selected_lines(first, last);
	for (int i = first; i <= last; i++) {
		_unfold(i);
		flags[i] = 0;
	}
	int from = _line_from(first), to = (int)text.size(), to_caret = 0;
	if (last + 1 < count) {
		to = _line_from(last + 1);
		to_caret = from + fz_min(column, _line_to(last + 1) - to);
	} else if (first > 0) {
		to_caret = fz_min(_line_from(first - 1) + column, _line_to(first - 1));
		from--;
	}
	if (!_replace(from, to, Text(), false, to_caret)) {
		_sync_breakpoints();
	}
}

void CodeEdit::join_lines(const String &p_ending) {
	ERR_FAIL_COND_MSG(p_ending.find('\n') != String::npos, "Lines cannot be joined with a new line");
	int first, last;
	_get_selected_lines(first, last);
	last = fz_min(last + 1, (int)lines.size() - 1);
	if (!editable || first == last) {
		return;
	}
	Text out = _get_line_text(first), ending = decode(p_ending);
	int start = _line_from(first), column = caret <= _line_to(first) ? caret - start : 0;
	for (int line = first + 1; line <= last; line++) {
		while (!out.empty() && is_space(out.back())) {
			out.pop_back();
		}
		int from = _get_indent_end(line), to = _line_to(line);
		if (from < to && !out.empty()) {
			append(out, ending);
		}
		if (caret >= _line_from(line) && caret <= to) {
			column = (int)out.size() + fz_max(0, caret - from);
		}
		append(out, _slice(from, to));
	}
	_replace(start, _line_to(last), out, false, start + fz_min(column, (int)out.size()));
}

void CodeEdit::duplicate_lines() {
	if (!editable) {
		return;
	}
	int first, last;
	_get_selected_lines(first, last);
	for (int i = first; i <= last; i++) {
		_unfold(i);
	}
	int from = _line_from(first);
	Text out = _slice(from, _line_to(last));
	out.push_back('\n');
	_replace(from, from, out, false, caret + (int)out.size(), anchor + (int)out.size());
}

void CodeEdit::duplicate_selection() {
	if (!has_selection()) {
		duplicate_lines();
	} else if (editable) {
		int from = get_selection_from(), size = get_selection_to() - from;
		_replace(from, from, _slice(from, from + size), false, caret + size, anchor + size);
	}
}

// Completion

bool CodeEdit::Option::operator<(const Option &p_other) const {
	for (int i = 0; i < 5; i++) {
		if (rank[i] != p_other.rank[i]) {
			return rank[i] < p_other.rank[i];
		}
	}
	String a = str_to_lower(display), b = str_to_lower(p_other.display);
	return a != b ? a < b : display < p_other.display;
}

// Finds what is typed among the characters of an option, in order but not always together: in the
// fewest pieces, then with the fewest letters in the wrong case.
bool CodeEdit::_match(const Text &p_typed, Option &r_option) {
	Text display = decode(r_option.display);
	int n = (int)p_typed.size(), m = (int)display.size();
	r_option.matches.clear();
	int rank[5] = { 0, 0, 0, r_option.location, 0 };
	if (n) {
		if (n > m) {
			return false;
		}
		// The cost of the characters from i on, with the first one at j: 1000 for a new piece, and 1
		// for a wrong case. From the last character back.
		const int NONE = FZ_INT32_MAX / 2;
		std::vector<int> cost(n * m, NONE), next(n * m, -1);
		for (int i = n - 1; i >= 0; i--) {
			int best = -1; // Of the next character after j + 1.
			for (int j = m - 1; j >= 0; j--) {
				if (i + 1 < n && j + 2 < m && cost[(i + 1) * m + j + 2] < NONE &&
						(best < 0 || cost[(i + 1) * m + j + 2] <= cost[(i + 1) * m + best])) {
					best = j + 2;
				}
				if (to_lower(display[j]) != to_lower(p_typed[i])) {
					continue;
				}
				int after = 0, to = -1;
				if (i + 1 < n) {
					after = best < 0 ? NONE : cost[(i + 1) * m + best] + 1000;
					to = best;
					if (j + 1 < m && cost[(i + 1) * m + j + 1] <= after) {
						after = cost[(i + 1) * m + j + 1];
						to = j + 1;
					}
				}
				if (after < NONE) {
					cost[i * m + j] = after + (display[j] != p_typed[i]);
					next[i * m + j] = to;
				}
			}
		}
		int first = -1;
		for (int j = 0; j < m; j++) {
			// Of as many pieces, one from the start is better whatever the case.
			if (cost[j] < NONE && (first < 0 || cost[j] / 1000 < cost[first] / 1000 || (first > 0 && cost[j] < cost[first]))) {
				first = j;
			}
		}
		if (first < 0) {
			return false;
		}
		rank[0] = cost[first] / 1000;
		rank[1] = first != 0;
		rank[2] = cost[first] % 1000;
		rank[4] = first;
		for (int i = 0, j = first; i < n; i++) {
			r_option.matches.push_back(j);
			j = next[i * m + j];
		}
	}
	std::copy(rank, rank + 5, r_option.rank);
	return true;
}

static String unquoted(const String &p_text) {
	size_t size = p_text.size();
	bool quoted = size >= 2 && p_text[0] == p_text[size - 1] && (p_text[0] == '"' || p_text[0] == '\'');
	return quoted ? p_text.substr(1, size - 2) : p_text;
}

void CodeEdit::_filter_options() {
	int line = _line_at(caret), start = _line_from(line), column = caret - start;
	cancel_code_completion();
	if (column > 0 && text[caret - 1] == '(' && !completion_forced) {
		return;
	}
	int from = caret;
	bool after_word = false;
	Span string;
	bool in_string = _find_span(line, column, string) && delimiters[string.delimiter].type == TYPE_STRING;
	if (in_string && string.from >= 0) {
		from = start + string.from;
	} else if (!in_string && column > 0 && is_in_string(line, column - 1) != -1) {
		return; // Just after a string.
	} else if (column > 0 && text[caret - 1] == ' ') {
		// The word before may be a keyword that something goes with.
		int at = caret - 1;
		while (at > start && text[at] == ' ') {
			at--;
		}
		after_word = !is_symbol(text[at]);
	} else {
		while (from > start && text[from - 1] > 32 && (text[from - 1] == '/' || !is_symbol(text[from - 1]))) {
			from--;
		}
	}
	Text typed = _slice(from, caret);
	bool after_prefix = from > start && (contains(completion_prefixes, text[from - 1]) ||
												(text[from - 1] == ' ' && from - 1 > start && contains(completion_prefixes, text[from - 2])));
	if (typed.empty() && !after_word && !after_prefix && !(completion_forced && from == caret)) {
		return;
	}
	bool number = !typed.empty();
	for (size_t i = 0; i < typed.size(); i++) {
		number = number && typed[i] >= '0' && typed[i] <= '9';
	}
	if (number) {
		return;
	}
	std::vector<Option> found;
	for (size_t i = 0; i < sources.size(); i++) {
		Option option = sources[i];
		if (in_string) {
			const Delimiter &d = delimiters[string.delimiter];
			option.display = d.start_key + unquoted(option.display) + d.end_key;
			option.insert_text = d.start_key + unquoted(option.insert_text) + d.end_key;
		}
		if (!option.display.empty() && _match(typed, option)) {
			found.push_back(option);
		}
	}
	if (found.empty() || (found.size() == 1 && decode(found[0].display) == typed)) {
		return;
	}
	std::stable_sort(found.begin(), found.end());
	// The selection stays when nothing up to it changed.
	bool same = completion_selected < (int)found.size() && completion_selected < (int)options.size();
	for (int i = 0; same && i <= completion_selected; i++) {
		same = found[i].display == options[i].display;
	}
	if (!same) {
		completion_selected = completion_first = 0;
	}
	options.swap(found);
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	completion_width = 0;
	for (size_t i = 0; i < options.size(); i++) {
		float width = (float)font->get_string_width(options[i].display, size) + (options[i].value.get_type() == Variant::COLOR ? _row_height() : 0);
		completion_width = fz_max(completion_width, width);
	}
	completion_width = fz_min(completion_width, (float)(get_theme_constant("completion_max_width") * size));
	completion_width += _row_height() + 4; // The icon.
	completion_base = (int)typed.size();
	completion_caret = caret;
	completion_active = true;
	queue_redraw();
}

void CodeEdit::set_code_completion_prefixes(const Array &p_prefixes) {
	completion_prefixes = first_characters(p_prefixes);
}

Array CodeEdit::get_code_completion_prefixes() const {
	return to_strings(completion_prefixes);
}

String CodeEdit::get_text_with_cursor_char(int p_line, int p_column) const {
	ERR_FAIL_INDEX_V(p_line, (int)lines.size(), String());
	int at = fz_clamp(_line_from(p_line) + p_column, _line_from(p_line), _line_to(p_line));
	return utf8_encode(text, 0, at) + HINT_MARK + utf8_encode(text, at, (int)text.size());
}

String CodeEdit::get_text_for_code_completion() const {
	return get_text_with_cursor_char(get_caret_line(), get_caret_column());
}

void CodeEdit::request_code_completion(bool p_force) {
	// Paths and signals are not asked for again while they are being typed.
	bool keep = completion_active;
	for (size_t i = 0; keep && i < options.size(); i++) {
		int kind = options[i].kind;
		keep = kind == options[0].kind && (kind == KIND_FILE_PATH || kind == KIND_NODE_PATH || kind == KIND_SIGNAL);
	}
	if (keep) {
		return;
	}
	int line = _line_at(caret), column = caret - _line_from(line);
	if (p_force ||
			(column > 0 && (is_in_string(line, column) != -1 || !is_symbol(text[caret - 1]) || contains(completion_prefixes, text[caret - 1]))) ||
			(column > 1 && text[caret - 1] == ' ' && contains(completion_prefixes, text[caret - 2]))) {
		emit_signal("code_completion_requested");
	}
}

void CodeEdit::add_code_completion_option(int p_kind, const String &p_display, const String &p_insert, const Color &p_color,
		const Ref<Texture2D> &p_icon, const Variant &p_value, int p_location) {
	Option o;
	o.kind = p_kind;
	o.location = p_location;
	o.display = p_display;
	o.insert_text = p_insert;
	o.color = p_color;
	o.icon = p_icon;
	o.value = p_value;
	submitted.push_back(o);
}

void CodeEdit::update_code_completion_options(bool p_force) {
	sources.swap(submitted);
	submitted.clear();
	completion_forced = p_force;
	_filter_options();
}

Dictionary CodeEdit::_option_info(const Option &p_option) const {
	Dictionary out;
	out.set("kind", p_option.kind);
	out.set("display_text", p_option.display);
	out.set("insert_text", p_option.insert_text);
	out.set("font_color", p_option.color);
	out.set("icon", p_option.icon);
	out.set("location", p_option.location);
	out.set("default_value", p_option.value);
	return out;
}

Array CodeEdit::get_code_completion_options() const {
	Array out;
	for (size_t i = 0; completion_active && i < options.size(); i++) {
		out.push_back(_option_info(options[i]));
	}
	return out;
}

Dictionary CodeEdit::get_code_completion_option(int p_index) const {
	if (!completion_active) {
		return Dictionary();
	}
	ERR_FAIL_INDEX_V(p_index, (int)options.size(), Dictionary());
	return _option_info(options[p_index]);
}

void CodeEdit::set_code_completion_selected_index(int p_index) {
	if (completion_active) {
		ERR_FAIL_INDEX(p_index, (int)options.size());
		_select_option(p_index);
	}
}

void CodeEdit::_select_option(int p_index) {
	completion_selected = fz_clamp(p_index, 0, (int)options.size() - 1);
	Rect2 list;
	float scroll;
	_completion_layout(list, scroll);
	completion_first = _get_first_option((int)(list.size.y / _row_height() + 0.5f));
	queue_redraw();
}

int CodeEdit::_get_first_option(int p_lines) const {
	int first = fz_clamp(completion_first, completion_selected - p_lines + 1, completion_selected);
	return fz_clamp(first, 0, fz_max(0, (int)options.size() - p_lines));
}

void CodeEdit::confirm_code_completion(bool p_replace) {
	if (!editable || !completion_active) {
		return;
	}
	Text insert = decode(options[completion_selected].insert_text);
	int from = caret - completion_base, to = caret, line = _line_at(caret), end = _line_to(line);
	cancel_code_completion();
	options.clear(); // The next list starts at its best option.
	uint32_t last = insert.empty() ? 0 : insert.back();
	bool merged = false; // The last character is in the text already.
	if (p_replace) {
		// Up to the end of the string or word.
		Span s;
		if (_find_span(line, caret - _line_from(line), s) && delimiters[s.delimiter].type == TYPE_STRING && s.ends) {
			to = _line_from(line) + s.to;
			merged = true;
		} else {
			while (to < end && !is_symbol(text[to])) {
				to++;
			}
		}
	} else {
		int at = completion_base;
		while (to < end && at < (int)insert.size() && text[to] == insert[at]) {
			to++;
			at++;
		}
		merged = at == (int)insert.size() && to > caret;
	}
	int caret_to = from + (int)insert.size();
	if (!merged && last && is_symbol(last) && !is_space(last) && to < end) {
		if (text[to] == last) {
			to++;
		} else {
			// "call()" before "(": only one pair of brackets.
			for (size_t i = 0; i < pairs.size(); i++) {
				Text both = pairs[i].open;
				append(both, pairs[i].close);
				int size = (int)insert.size(), start = size - (int)both.size();
				if (pairs[i].open != pairs[i].close && start >= 0 && text_has(insert, start, size, both) && text_has(text, to, end, pairs[i].open)) {
					insert.resize(start);
					caret_to = from + start + (int)pairs[i].open.size();
					if (text_has(text, to, end, both)) {
						caret_to += (int)pairs[i].close.size();
					}
					break;
				}
			}
		}
	}
	if (auto_brace_completion_enabled && !merged && caret_to == from + (int)insert.size()) {
		for (size_t i = 0; i < pairs.size(); i++) {
			// An open bracket gets its other half, unless that is there.
			int size = (int)insert.size(), start = size - (int)pairs[i].open.size();
			if (pairs[i].open != pairs[i].close && start >= 0 && text_has(insert, start, size, pairs[i].open)) {
				if (!text_has(text, to, end, pairs[i].close)) {
					append(insert, pairs[i].close);
				}
				break;
			}
		}
	}
	_replace(from, to, insert, false, caret_to);
	cancel_code_completion(); // A handler of text_changed may have asked for more.
	if (contains(completion_prefixes, last)) {
		request_code_completion(false);
	}
}

void CodeEdit::cancel_code_completion() {
	if (completion_active) {
		completion_active = completion_dragging = false;
		queue_redraw();
	}
}

void CodeEdit::set_code_hint(const String &p_hint) {
	if (code_hint != p_hint) {
		code_hint = p_hint;
		queue_redraw();
	}
}

void CodeEdit::set_code_hint_draw_below(bool p_below) {
	code_hint_draw_below = p_below;
	queue_redraw();
}

Rect2 CodeEdit::_get_hint_rect() const {
	if (code_hint.empty()) {
		return Rect2();
	}
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	Ref<StyleBox> panel = get_theme_stylebox("panel", "TooltipPanel");
	std::vector<String> parts = str_split(code_hint, "\n");
	Vector2 content(0, (float)(font->get_height(size) * parts.size()));
	for (size_t i = 0; i < parts.size(); i++) {
		content.x = fz_max(content.x, (float)font->get_string_width(str_replace(parts[i], HINT_MARK, ""), size));
	}
	Rect2 r(_get_position_of(caret), content + panel->get_minimum_size());
	size_t mark = parts[0].find(HINT_MARK);
	r.position.x -= panel->get_offset().x + (mark == String::npos ? 0 : font->get_string_width(parts[0].substr(0, mark), size));
	r.position.x = fz_max(0.0f, fz_min(r.position.x, _get_view().get_end().x - r.size.x));
	r.position.y += code_hint_draw_below ? _row_height() : -r.size.y;
	return r;
}

void CodeEdit::_completion_layout(Rect2 &r_list, float &r_scroll_width) const {
	float height = _row_height();
	Ref<StyleBox> panel = get_theme_stylebox("completion");
	Vector2 margins = panel->get_minimum_size(), offset = panel->get_offset();
	int most = fz_max(1, get_theme_constant("completion_lines")), shown = fz_min(most, (int)options.size());
	r_scroll_width = (int)options.size() > most ? (float)get_theme_constant("completion_scroll_width") : 0;
	Vector2 at = _get_position_of(caret - completion_base), end = _get_view().get_end();
	float hint = _get_hint_rect().size.y;
	float above = at.y - (code_hint_draw_below ? 0 : hint), below = at.y + height + (code_hint_draw_below ? hint : 0);
	bool under = below + shown * height + margins.y <= end.y || end.y - below >= above;
	shown = fz_clamp((int)(((under ? end.y - below : above) - margins.y) / height), 1, shown);
	r_list.size = Vector2(completion_width, shown * height);
	r_list.position.x = fz_max(offset.x, fz_min(at.x, end.x - r_list.size.x - r_scroll_width - margins.x + offset.x));
	r_list.position.y = under ? below + offset.y : above - r_list.size.y - margins.y + offset.y;
}

void CodeEdit::_draw_hint() const {
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	Ref<StyleBox> panel = get_theme_stylebox("panel", "TooltipPanel");
	Color color = get_theme_color("font_color", "TooltipLabel");
	Rect2 r = _get_hint_rect();
	panel->draw(r);
	Vector2 at = r.position + panel->get_offset();
	std::vector<String> parts = str_split(code_hint, "\n");
	for (size_t i = 0; i < parts.size(); i++, at.y += font->get_height(size)) {
		std::vector<String> runs = str_split(parts[i], HINT_MARK);
		float x = at.x;
		for (size_t run = 0; run < runs.size(); run++) {
			float width = (float)font->get_string_width(runs[run], size);
			Canvas::draw_string(font.ptr(), Vector2(x, at.y + font->get_ascent(size)), runs[run], size, color);
			if (run % 2) {
				Canvas::fill_rect(Rect2(x, at.y + font->get_height(size) - 1, width, 1), color);
			}
			x += width;
		}
	}
}

void CodeEdit::_draw_completion() const {
	Rect2 list;
	float scroll, height = _row_height();
	_completion_layout(list, scroll);
	Ref<StyleBox> panel = get_theme_stylebox("completion");
	Rect2 all(list.position, list.size + Vector2(scroll, 0));
	panel->draw(Rect2(all.position - panel->get_offset(), all.size + panel->get_minimum_size()));
	Canvas::fill_rect(all, get_theme_color("completion_background_color"));
	int shown = (int)(list.size.y / height + 0.5f), first = _get_first_option(shown), size = get_theme_font_size();
	Ref<Font> font = get_theme_font();
	Color plain = get_theme_color("font_color"), typed = get_theme_color("completion_existing_color");
	CanvasState saved = Canvas::get_state();
	CanvasState &now = Canvas::get_state();
	now.clip = now.clip.intersection(Rect2((now.origin + list.position).round(), list.size));
	for (int i = 0; i < shown && first + i < (int)options.size(); i++) {
		const Option &o = options[first + i];
		Rect2 row(list.position + Vector2(0, i * height), Vector2(list.size.x, height));
		if (first + i == completion_selected) {
			Canvas::fill_rect(row, get_theme_color("completion_selected_color"));
		}
		if (o.icon.is_valid()) {
			Vector2 icon = o.icon->get_size();
			icon = icon * fz_min(1.0f, height * 0.8f / fz_max(1.0f, fz_max(icon.x, icon.y)));
			o.icon->draw(Rect2(row.position + ((Vector2(height, height) - icon) / 2).floor(), icon));
		}
		Text display = decode(o.display);
		Vector2 at = row.position + Vector2(height + 4, 0);
		float x = at.x;
		for (int c = 0; c < (int)display.size(); c++) {
			float width = (float)font->get_char_advance((int)display[c], size);
			if (std::binary_search(o.matches.begin(), o.matches.end(), c)) {
				Canvas::fill_rect(Rect2(x, at.y, width, height), typed);
			}
			x += width;
		}
		Canvas::draw_string(font.ptr(), at + Vector2(0, floorf((height - font->get_height(size)) / 2) + font->get_ascent(size)), o.display,
				size, o.color.a > 0 ? o.color : plain);
		if (o.value.get_type() == Variant::COLOR) {
			Canvas::fill_rect(Rect2(row.get_end() - Vector2(height, height) + Vector2(3, 3), Vector2(height - 6, height - 6)), o.value.as_color());
		}
	}
	Canvas::set_state(saved);
	if (scroll > 0) {
		float part = list.size.y / options.size();
		Canvas::fill_rect(Rect2(list.get_end().x, list.position.y + first * part, scroll, shown * part),
				get_theme_color(completion_dragging ? "completion_scroll_hovered_color" : "completion_scroll_color"));
	}
}

// Symbols

// The word at a character, or what is in the string there, which may be a path.
bool CodeEdit::_get_symbol_at(int p_at, int &r_from, int &r_to) const {
	int line = _line_at(p_at), start = _line_from(line), end = _line_to(line);
	Span s;
	if (_find_span(line, p_at - start, s) && delimiters[s.delimiter].type == TYPE_STRING && s.from >= 0 && s.ends) {
		r_from = start + s.from + (int)delimiters[s.delimiter].start.size();
		r_to = start + s.to - (int)(delimiters[s.delimiter].line_only ? 1 : delimiters[s.delimiter].end.size());
		return r_from < r_to;
	}
	r_from = r_to = p_at;
	while (r_from > start && !is_symbol(text[r_from - 1])) {
		r_from--;
	}
	while (r_to < end && !is_symbol(text[r_to])) {
		r_to++;
	}
	return r_from <= p_at && p_at < r_to;
}

void CodeEdit::_update_lookup(const Vector2 &p_point, bool p_ctrl) {
	int from = -1, to = -1, at = symbol_lookup_on_click && p_ctrl ? _character_at(p_point) : -1;
	if (at < 0 || !_get_symbol_at(at, from, to)) {
		from = to = -1;
	}
	if (from == lookup_new_from && to == lookup_new_to) {
		return;
	}
	lookup_from = lookup_to = -1;
	lookup_new_from = from;
	lookup_new_to = to;
	queue_redraw();
	if (from >= 0) {
		emit_signal("symbol_validate", utf8_encode(text, from, to));
	}
}

void CodeEdit::set_symbol_lookup_word_as_valid(bool p_valid) {
	lookup_from = p_valid ? lookup_new_from : -1;
	lookup_to = p_valid ? lookup_new_to : -1;
	queue_redraw();
}

void CodeEdit::set_symbol_lookup_on_click(bool p_enabled) {
	symbol_lookup_on_click = p_enabled;
	_update_lookup(Vector2(), false);
}

void CodeEdit::set_symbol_tooltip_on_hover(bool p_enabled) {
	symbol_tooltip_on_hover = p_enabled;
	hover_at = -1;
}

String CodeEdit::get_text_for_symbol_lookup() const {
	Vector2i at = get_line_column_at_pos(get_local_mouse_position());
	return at.y < 0 ? String() : get_text_with_cursor_char(at.y, at.x);
}

// Gutters

float CodeEdit::_main_gutter_width() const {
	return draw_breakpoints || draw_bookmarks || draw_executing ? _row_height() : 0;
}

float CodeEdit::_number_gutter_width() const {
	if (!draw_line_numbers) {
		return 0;
	}
	int digits = fz_max(line_numbers_min_digits, (int)itos((int64_t)lines.size()).size());
	return (float)((digits + (draw_fold_gutter ? 0 : 1)) * get_theme_font()->get_char_advance('0', get_theme_font_size()));
}

float CodeEdit::_fold_gutter_width() const {
	return draw_fold_gutter ? floorf(_row_height() / 1.2f) : 0;
}

float CodeEdit::_get_gutter_width() const {
	return _main_gutter_width() + _number_gutter_width() + _fold_gutter_width();
}

Vector2 CodeEdit::_get_minimum_size() const {
	return TextEdit::_get_minimum_size() + Vector2(_get_gutter_width(), 0);
}

void CodeEdit::set_gutters_line_numbers_min_digits(int p_digits) {
	line_numbers_min_digits = p_digits;
	_update_scroll();
	queue_redraw();
}

void CodeEdit::set_line_length_guidelines(const Array &p_columns) {
	line_length_guidelines = p_columns.duplicate();
	queue_redraw();
}

int CodeEdit::_gutter_line_at(const Vector2 &p_point) const {
	Rect2 view = _get_view();
	int row = (int)floorf((p_point.y - view.position.y + (float)v_scroll->get_value()) / _row_height());
	bool inside = p_point.x < view.position.x && p_point.y >= view.position.y && p_point.y < view.get_end().y;
	return inside && row >= 0 && row < (int)rows.size() ? rows[row].line : -1;
}

void CodeEdit::_click_gutter(int p_line, float p_x, bool p_shift) {
	float main = _main_gutter_width();
	if (p_x < main) {
		if (draw_bookmarks && (p_shift || !draw_breakpoints)) {
			set_line_as_bookmarked(p_line, !is_line_bookmarked(p_line));
		} else if (draw_breakpoints && !p_shift) {
			set_line_as_breakpoint(p_line, !is_line_breakpointed(p_line));
		}
	} else if (p_x < main + _number_gutter_width()) {
		bool next = p_line + 1 < (int)lines.size() && !_is_line_hidden(p_line + 1);
		select(_line_from(p_line), next ? _line_from(p_line + 1) : _line_to(p_line));
	} else {
		toggle_foldable_line(p_line);
	}
}

Rect2 CodeEdit::_get_fold_mark(int p_line) const {
	if (!is_line_folded(p_line)) {
		return Rect2();
	}
	return Rect2(_get_position_of(_line_to(p_line)) + Vector2(4, 0), Vector2(18, _row_height()));
}

void CodeEdit::_draw_icon(const char *p_name, const Rect2 &p_area, const Color &p_color) const {
	Ref<Texture2D> icon = get_theme_icon(p_name);
	if (icon.is_valid() && icon->get_width() && icon->get_height()) {
		Vector2 size = icon->get_size();
		size = size * fz_min(1.0f, fz_min(p_area.size.x / size.x, p_area.size.y / size.y));
		icon->draw(Rect2((p_area.position + (p_area.size - size) / 2).floor(), size), p_color);
	}
}

// Drawing

void CodeEdit::_draw_under(const Rect2 &p_view, const Vector2 &p_origin) {
	float height = _row_height();
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size();
	int first = fz_max(0, (int)(v_scroll->get_value() / height)), last = fz_min((int)rows.size(), first + (int)(p_view.size.y / height) + 2);
	for (int i = first; i < last; i++) {
		int line = rows[i].line;
		if (is_line_folded(line)) {
			if (is_line_code_region_start(line)) {
				Canvas::fill_rect(Rect2(p_view.position.x, p_origin.y + floorf(i * height), p_view.size.x, height),
						get_theme_color("folded_code_region_color"));
			}
			if (rows[i].to == _line_to(line)) {
				_draw_icon("folded_eol_icon", _get_fold_mark(line), get_theme_color("code_folding_color"));
			}
		}
	}
	Color guide = get_theme_color("line_length_guideline_color");
	for (int i = 0; i < line_length_guidelines.size(); i++) {
		float x = p_origin.x + line_length_guidelines.get(i).as_int32() * font->get_char_advance('0', size);
		Canvas::fill_rect(Rect2(x, p_view.position.y, 1, p_view.size.y), i ? Color(guide.r, guide.g, guide.b, guide.a * 0.6f) : guide);
	}
	if (highlight_matching) {
		if (!marks_valid) {
			_update_marks();
		}
		for (size_t i = 0; i < marks.size(); i++) {
			if (!_is_line_hidden(_line_at(marks[i].at))) {
				Vector2 at = _get_position_of(marks[i].at) + Vector2(0, (float)font->get_height(size) - 1);
				Canvas::fill_rect(Rect2(at, Vector2(_width(marks[i].at, marks[i].at + marks[i].length), 2)),
						marks[i].mismatch ? get_theme_color("brace_mismatch_color") : _font_color());
			}
		}
	}
	if (lookup_from >= 0 && !_is_line_hidden(_line_at(lookup_from))) {
		Vector2 at = _get_position_of(lookup_from);
		Canvas::fill_rect(Rect2(at + Vector2(0, (float)font->get_ascent(size) + 1), Vector2(_width(lookup_from, lookup_to), 1)), _font_color());
	}
}

void CodeEdit::_draw_over(const Rect2 &p_view, const Vector2 &p_origin) {
	float main = _main_gutter_width(), numbers = _number_gutter_width(), folds = _fold_gutter_width(), height = _row_height();
	Ref<Font> font = get_theme_font();
	int size = get_theme_font_size(), digit = font->get_char_advance('0', size);
	if (main + numbers + folds > 0) {
		CanvasState saved = Canvas::get_state();
		CanvasState &now = Canvas::get_state();
		float left = p_view.position.x - main - numbers - folds;
		now.clip = now.clip.intersection(Rect2((now.origin + Vector2(left, p_view.position.y)).round(), Vector2(main + numbers + folds, p_view.size.y)));
		int first = fz_max(0, (int)(v_scroll->get_value() / height)), last = fz_min((int)rows.size(), first + (int)(p_view.size.y / height) + 2);
		Color number_color = get_theme_color("line_number_color"), fold_color = get_theme_color("code_folding_color");
		for (int i = first; i < last; i++) {
			int line = rows[i].line;
			if (rows[i].from != _line_from(line)) {
				continue; // The rest of a wrapped line.
			}
			float y = p_origin.y + floorf(i * height);
			Rect2 mark(left, y, main, height);
			if (draw_breakpoints && is_line_breakpointed(line)) {
				_draw_icon("breakpoint", mark, get_theme_color("breakpoint_color"));
			}
			if (draw_bookmarks && is_line_bookmarked(line)) {
				_draw_icon("bookmark", mark, get_theme_color("bookmark_color"));
			}
			if (draw_executing && is_line_executing(line)) {
				_draw_icon("executing_line", mark, get_theme_color("executing_line_color"));
			}
			if (draw_line_numbers) {
				String number = itos(line + 1);
				int count = (int)(numbers / digit) - (draw_fold_gutter ? 0 : 1);
				if (zero_pad_line_numbers && (int)number.size() < count) {
					number = String(count - number.size(), '0') + number;
				}
				float x = left + main + count * digit - font->get_string_width(number, size);
				Canvas::draw_string(font.ptr(), Vector2(x, y + font->get_ascent(size)), number, size, number_color);
			}
			if (draw_fold_gutter) {
				bool folded = is_line_folded(line);
				if (folded || can_fold_line(line)) {
					bool region = is_line_code_region_start(line);
					Color color = region ? get_theme_color("folded_code_region_color") : fold_color;
					color.a = region ? fz_max(color.a, 0.8f) : color.a;
					_draw_icon(region ? (folded ? "folded_code_region" : "can_fold_code_region") : folded ? "folded" : "can_fold",
							Rect2(left + main + numbers, y, folds, height), color);
				}
			}
		}
		Canvas::set_state(saved);
	}
	if (!code_hint.empty()) {
		_draw_hint();
	}
	if (completion_active) {
		_draw_completion();
	}
}

// Input

int CodeEdit::get_cursor_shape(const Vector2 &p_position) const {
	if (completion_active) {
		Rect2 list;
		float scroll;
		_completion_layout(list, scroll);
		if (Rect2(list.position, list.size + Vector2(scroll, 0)).has_point(p_position)) {
			return CURSOR_ARROW;
		}
	}
	if (selecting) {
		return CURSOR_IBEAM;
	}
	if (p_position.x < _get_view().position.x && _get_gutter_width() > 0) {
		return CURSOR_ARROW;
	}
	if (lookup_from >= 0 || _get_fold_mark(_line_at(_position_at(p_position))).has_point(p_position)) {
		return CURSOR_POINTING_HAND;
	}
	return TextEdit::get_cursor_shape(p_position);
}

bool CodeEdit::_completion_mouse(const InputEventMouse *p_mouse) {
	if (!completion_active) {
		return false;
	}
	const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_mouse);
	Vector2 at = p_mouse->get_position();
	Rect2 list;
	float scroll;
	_completion_layout(list, scroll);
	bool in_list = list.has_point(at), in_bar = Rect2(list.get_end().x, list.position.y, scroll, list.size.y).has_point(at);
	bool pressed = button && button->is_pressed() && button->get_button_index() == MOUSE_BUTTON_LEFT;
	if (completion_dragging || (in_bar && pressed)) {
		completion_dragging = !button || pressed;
		_select_option((int)((at.y - list.position.y) / list.size.y * options.size()));
	} else if (!in_list && !in_bar) {
		if (button && button->is_pressed()) {
			cancel_code_completion();
		}
		return false;
	} else if (pressed) {
		_select_option(_get_first_option((int)(list.size.y / _row_height() + 0.5f)) + (int)((at.y - list.position.y) / _row_height()));
		if (button->is_double_click()) {
			confirm_code_completion(false);
		}
	} else if (button && button->is_pressed() && button->get_button_index() >= MOUSE_BUTTON_WHEEL_UP) {
		_select_option(completion_selected + (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? -1 : 1));
	}
	return true;
}

bool CodeEdit::_code_key(const InputEventKey *p_key) {
	int code = p_key->get_keycode();
	bool shift = p_key->is_shift_pressed(), ctrl = p_key->is_ctrl_pressed(), alt = p_key->is_alt_pressed();
	if (completion_enabled && editable && code == KEY_SPACE && ctrl && !alt) {
		swallow_space = true; // Some systems type it too.
		request_code_completion(true);
		return true;
	}
	if (completion_active && !ctrl && !alt) {
		int count = (int)options.size(), page = fz_max(1, get_theme_constant("completion_lines"));
		switch (code) {
			case KEY_UP:
				_select_option(completion_selected ? completion_selected - 1 : count - 1);
				return true;
			case KEY_DOWN:
				_select_option((completion_selected + 1) % count);
				return true;
			case KEY_PAGEUP:
				_select_option(completion_selected - page);
				return true;
			case KEY_PAGEDOWN:
				_select_option(completion_selected + page);
				return true;
			case KEY_ENTER:
			case KEY_TAB:
				if (!shift) {
					confirm_code_completion(code == KEY_TAB);
					return true;
				}
				break;
			case KEY_ESCAPE:
				cancel_code_completion();
				options.clear();
				return true;
			case KEY_END:
				cancel_code_completion();
				break;
			case KEY_BACKSPACE:
				_backspace();
				_filter_options();
				return true;
		}
	}
	if (!code_hint.empty() && code == KEY_ESCAPE) {
		set_code_hint(String());
		return true;
	}
	if (code == KEY_UP || code == KEY_DOWN || code == KEY_HOME || code == KEY_END || code == KEY_PAGEUP || code == KEY_PAGEDOWN) {
		set_code_hint(String());
	}
	if (!editable || alt) {
		return false;
	}
	if (code == KEY_TAB && !ctrl) {
		if (shift) {
			unindent_lines();
		} else {
			do_indent();
		}
	} else if (code == KEY_ENTER) {
		_new_line(!ctrl, ctrl && shift);
	} else if (code == KEY_BACKSPACE && !ctrl) {
		_backspace();
	} else {
		return false;
	}
	return true;
}

void CodeEdit::_gui_input(const Ref<InputEvent> &p_event) {
	const InputEventMouse *mouse = Object::cast_to<InputEventMouse>(p_event.ptr());
	if (mouse) {
		const InputEventMouseButton *button = Object::cast_to<InputEventMouseButton>(p_event.ptr());
		Vector2 at = mouse->get_position();
		if (_completion_mouse(mouse)) {
			accept_event();
			return;
		}
		if (button && button->get_button_index() == MOUSE_BUTTON_LEFT) {
			if (button->is_pressed()) {
				set_code_hint(String());
				float gutter = _get_gutter_width(), left = _get_view().position.x - gutter;
				if (gutter > 0 && at.x < left + gutter) {
					int line = _gutter_line_at(at);
					if (line >= 0) {
						_click_gutter(line, at.x - left, button->is_shift_pressed());
					}
					accept_event();
					return;
				}
				int line = _line_at(_position_at(at));
				if (_get_fold_mark(line).has_point(at)) {
					unfold_line(line);
					accept_event();
					return;
				}
			} else if (lookup_from >= 0 && (ctrl_held || button->is_ctrl_pressed())) {
				int pressed = _character_at(at);
				if (pressed >= lookup_from && pressed < lookup_to) {
					int line = _line_at(pressed);
					selecting = false;
					accept_event();
					emit_signal("symbol_lookup", utf8_encode(text, lookup_from, lookup_to), line, pressed - _line_from(line));
					return;
				}
			}
		} else if (!button) {
			_update_lookup(at, (ctrl_held || mouse->is_ctrl_pressed()) && !mouse->get_button_mask());
			int over = symbol_tooltip_on_hover && !mouse->get_button_mask() ? _character_at(at) : -1;
			if (over != hover_at) {
				hover_at = over;
				hover_since = SceneTree::get_ticks_msec();
				if (over >= 0) {
					set_process(true);
				}
			}
		}
		TextEdit::_gui_input(p_event);
		return;
	}
	const InputEventKey *key = Object::cast_to<InputEventKey>(p_event.ptr());
	if (!key) {
		return;
	}
	int code = key->get_keycode(), unicode = key->get_unicode();
	bool typed = !code && unicode;
	if (!typed) {
		// Mouse movements do not say whether Ctrl is held.
		bool held = code == KEY_CTRL ? key->is_pressed() : key->is_ctrl_pressed();
		if (held != ctrl_held) {
			ctrl_held = held;
			_update_lookup(get_local_mouse_position(), held);
		}
	}
	if (!key->is_pressed()) {
		return;
	}
	bool swallow = swallow_space && typed && unicode == ' ';
	swallow_space = false;
	if (swallow || (code && _code_key(key))) {
		accept_event();
		return;
	}
	if (typed && unicode == ')') {
		set_code_hint(String());
	}
	bool completing = completion_active && (typed || code == KEY_LEFT || code == KEY_RIGHT);
	TextEdit::_gui_input(p_event);
	if (completing) {
		_filter_options();
	}
}

void CodeEdit::_bind_methods() {
	UI_BIND_BOOL(CodeEdit, symbol_lookup_on_click);
	UI_BIND_BOOL(CodeEdit, symbol_tooltip_on_hover);
	UI_BIND_BOOL(CodeEdit, line_folding);
	UI_BIND(CodeEdit, Variant::ARRAY, line_length_guidelines);
	UI_BIND_BOOL(CodeEdit, gutters_draw_breakpoints_gutter);
	UI_BIND_BOOL(CodeEdit, gutters_draw_bookmarks);
	UI_BIND_BOOL(CodeEdit, gutters_draw_executing_lines);
	UI_BIND_BOOL(CodeEdit, gutters_draw_line_numbers);
	UI_BIND_BOOL(CodeEdit, gutters_zero_pad_line_numbers);
	UI_BIND(CodeEdit, Variant::INT, gutters_line_numbers_min_digits);
	UI_BIND_BOOL(CodeEdit, gutters_draw_fold_gutter);
	UI_BIND(CodeEdit, Variant::ARRAY, delimiter_strings);
	UI_BIND(CodeEdit, Variant::ARRAY, delimiter_comments);
	UI_BIND_BOOL(CodeEdit, code_completion_enabled);
	UI_BIND(CodeEdit, Variant::ARRAY, code_completion_prefixes);
	UI_BIND(CodeEdit, Variant::INT, indent_size);
	UI_BIND_BOOL(CodeEdit, indent_use_spaces);
	UI_BIND_BOOL(CodeEdit, indent_automatic);
	UI_BIND(CodeEdit, Variant::ARRAY, indent_automatic_prefixes);
	UI_BIND_BOOL(CodeEdit, auto_brace_completion_enabled);
	UI_BIND_BOOL(CodeEdit, auto_brace_completion_highlight_matching);
	UI_BIND(CodeEdit, Variant::DICTIONARY, auto_brace_completion_pairs);

	ClassDB::bind_method(D_METHOD("get_indent_level", "line"), &CodeEdit::get_indent_level);
	ClassDB::bind_method(D_METHOD("get_first_non_whitespace_column", "line"), &CodeEdit::get_first_non_whitespace_column);
	ClassDB::bind_method(D_METHOD("do_indent"), &CodeEdit::do_indent);
	ClassDB::bind_method(D_METHOD("indent_lines"), &CodeEdit::indent_lines);
	ClassDB::bind_method(D_METHOD("unindent_lines"), &CodeEdit::unindent_lines);
	ClassDB::bind_method(D_METHOD("convert_indent", "from_line", "to_line"), &CodeEdit::convert_indent, -1, -1);

	ClassDB::bind_method(D_METHOD("add_auto_brace_completion_pair", "start_key", "end_key"), &CodeEdit::add_auto_brace_completion_pair);
	ClassDB::bind_method(D_METHOD("has_auto_brace_completion_open_key", "open_key"), &CodeEdit::has_auto_brace_completion_open_key);
	ClassDB::bind_method(D_METHOD("has_auto_brace_completion_close_key", "close_key"), &CodeEdit::has_auto_brace_completion_close_key);
	ClassDB::bind_method(D_METHOD("get_auto_brace_completion_close_key", "open_key"), &CodeEdit::get_auto_brace_completion_close_key);

	ClassDB::bind_method(D_METHOD("set_line_as_breakpoint", "line", "breakpointed"), &CodeEdit::set_line_as_breakpoint);
	ClassDB::bind_method(D_METHOD("is_line_breakpointed", "line"), &CodeEdit::is_line_breakpointed);
	ClassDB::bind_method(D_METHOD("clear_breakpointed_lines"), &CodeEdit::clear_breakpointed_lines);
	ClassDB::bind_method(D_METHOD("get_breakpointed_lines"), &CodeEdit::get_breakpointed_lines);
	ClassDB::bind_method(D_METHOD("set_line_as_bookmarked", "line", "bookmarked"), &CodeEdit::set_line_as_bookmarked);
	ClassDB::bind_method(D_METHOD("is_line_bookmarked", "line"), &CodeEdit::is_line_bookmarked);
	ClassDB::bind_method(D_METHOD("clear_bookmarked_lines"), &CodeEdit::clear_bookmarked_lines);
	ClassDB::bind_method(D_METHOD("get_bookmarked_lines"), &CodeEdit::get_bookmarked_lines);
	ClassDB::bind_method(D_METHOD("set_line_as_executing", "line", "executing"), &CodeEdit::set_line_as_executing);
	ClassDB::bind_method(D_METHOD("is_line_executing", "line"), &CodeEdit::is_line_executing);
	ClassDB::bind_method(D_METHOD("clear_executing_lines"), &CodeEdit::clear_executing_lines);
	ClassDB::bind_method(D_METHOD("get_executing_lines"), &CodeEdit::get_executing_lines);

	ClassDB::bind_method(D_METHOD("can_fold_line", "line"), &CodeEdit::can_fold_line);
	ClassDB::bind_method(D_METHOD("fold_line", "line"), &CodeEdit::fold_line);
	ClassDB::bind_method(D_METHOD("unfold_line", "line"), &CodeEdit::unfold_line);
	ClassDB::bind_method(D_METHOD("fold_all_lines"), &CodeEdit::fold_all_lines);
	ClassDB::bind_method(D_METHOD("unfold_all_lines"), &CodeEdit::unfold_all_lines);
	ClassDB::bind_method(D_METHOD("toggle_foldable_line", "line"), &CodeEdit::toggle_foldable_line);
	ClassDB::bind_method(D_METHOD("toggle_foldable_lines_at_carets"), &CodeEdit::toggle_foldable_lines_at_carets);
	ClassDB::bind_method(D_METHOD("is_line_folded", "line"), &CodeEdit::is_line_folded);
	ClassDB::bind_method(D_METHOD("get_folded_lines"), &CodeEdit::get_folded_lines);
	ClassDB::bind_method(D_METHOD("create_code_region"), &CodeEdit::create_code_region);
	ClassDB::bind_method(D_METHOD("get_code_region_start_tag"), &CodeEdit::get_code_region_start_tag);
	ClassDB::bind_method(D_METHOD("get_code_region_end_tag"), &CodeEdit::get_code_region_end_tag);
	ClassDB::bind_method(D_METHOD("set_code_region_tags", "start", "end"), &CodeEdit::set_code_region_tags, "region", "endregion");
	ClassDB::bind_method(D_METHOD("is_line_code_region_start", "line"), &CodeEdit::is_line_code_region_start);
	ClassDB::bind_method(D_METHOD("is_line_code_region_end", "line"), &CodeEdit::is_line_code_region_end);

	ClassDB::bind_method(D_METHOD("add_string_delimiter", "start_key", "end_key", "line_only"), &CodeEdit::add_string_delimiter, false);
	ClassDB::bind_method(D_METHOD("remove_string_delimiter", "start_key"), &CodeEdit::remove_string_delimiter);
	ClassDB::bind_method(D_METHOD("has_string_delimiter", "start_key"), &CodeEdit::has_string_delimiter);
	ClassDB::bind_method(D_METHOD("clear_string_delimiters"), &CodeEdit::clear_string_delimiters);
	ClassDB::bind_method(D_METHOD("is_in_string", "line", "column"), &CodeEdit::is_in_string, -1);
	ClassDB::bind_method(D_METHOD("add_comment_delimiter", "start_key", "end_key", "line_only"), &CodeEdit::add_comment_delimiter, false);
	ClassDB::bind_method(D_METHOD("remove_comment_delimiter", "start_key"), &CodeEdit::remove_comment_delimiter);
	ClassDB::bind_method(D_METHOD("has_comment_delimiter", "start_key"), &CodeEdit::has_comment_delimiter);
	ClassDB::bind_method(D_METHOD("clear_comment_delimiters"), &CodeEdit::clear_comment_delimiters);
	ClassDB::bind_method(D_METHOD("is_in_comment", "line", "column"), &CodeEdit::is_in_comment, -1);
	ClassDB::bind_method(D_METHOD("get_delimiter_start_key", "delimiter_index"), &CodeEdit::get_delimiter_start_key);
	ClassDB::bind_method(D_METHOD("get_delimiter_end_key", "delimiter_index"), &CodeEdit::get_delimiter_end_key);
	ClassDB::bind_method(D_METHOD("get_delimiter_start_position", "line", "column"), &CodeEdit::get_delimiter_start_position);
	ClassDB::bind_method(D_METHOD("get_delimiter_end_position", "line", "column"), &CodeEdit::get_delimiter_end_position);

	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_CLASS);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_FUNCTION);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_SIGNAL);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_VARIABLE);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_MEMBER);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_ENUM);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_CONSTANT);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_NODE_PATH);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_FILE_PATH);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_PLAIN_TEXT);
	BIND_ENUM_CONSTANT(CodeCompletionKind, KIND_KEYWORD);
	BIND_ENUM_CONSTANT(CodeCompletionLocation, LOCATION_LOCAL);
	BIND_ENUM_CONSTANT(CodeCompletionLocation, LOCATION_PARENT_MASK);
	BIND_ENUM_CONSTANT(CodeCompletionLocation, LOCATION_OTHER_USER_CODE);
	BIND_ENUM_CONSTANT(CodeCompletionLocation, LOCATION_OTHER);
	ClassDB::bind_method(D_METHOD("set_code_hint", "code_hint"), &CodeEdit::set_code_hint);
	ClassDB::bind_method(D_METHOD("set_code_hint_draw_below", "draw_below"), &CodeEdit::set_code_hint_draw_below);
	ClassDB::bind_method(D_METHOD("get_text_for_code_completion"), &CodeEdit::get_text_for_code_completion);
	ClassDB::bind_method(D_METHOD("request_code_completion", "force"), &CodeEdit::request_code_completion, false);
	ClassDB::bind_method(D_METHOD("add_code_completion_option", "type", "display_text", "insert_text", "text_color", "icon", "value", "location"),
			&CodeEdit::add_code_completion_option, Color(0, 0, 0, 0), Variant(), Variant(), (int)LOCATION_OTHER);
	ClassDB::bind_method(D_METHOD("update_code_completion_options", "force"), &CodeEdit::update_code_completion_options);
	ClassDB::bind_method(D_METHOD("get_code_completion_options"), &CodeEdit::get_code_completion_options);
	ClassDB::bind_method(D_METHOD("get_code_completion_option", "index"), &CodeEdit::get_code_completion_option);
	ClassDB::bind_method(D_METHOD("get_code_completion_selected_index"), &CodeEdit::get_code_completion_selected_index);
	ClassDB::bind_method(D_METHOD("set_code_completion_selected_index", "index"), &CodeEdit::set_code_completion_selected_index);
	ClassDB::bind_method(D_METHOD("confirm_code_completion", "replace"), &CodeEdit::confirm_code_completion, false);
	ClassDB::bind_method(D_METHOD("cancel_code_completion"), &CodeEdit::cancel_code_completion);

	ClassDB::bind_method(D_METHOD("set_symbol_lookup_word_as_valid", "valid"), &CodeEdit::set_symbol_lookup_word_as_valid);
	ClassDB::bind_method(D_METHOD("get_text_for_symbol_lookup"), &CodeEdit::get_text_for_symbol_lookup);
	ClassDB::bind_method(D_METHOD("get_text_with_cursor_char", "line", "column"), &CodeEdit::get_text_with_cursor_char);

	ClassDB::bind_method(D_METHOD("move_lines_up"), &CodeEdit::move_lines_up);
	ClassDB::bind_method(D_METHOD("move_lines_down"), &CodeEdit::move_lines_down);
	ClassDB::bind_method(D_METHOD("delete_lines"), &CodeEdit::delete_lines);
	ClassDB::bind_method(D_METHOD("join_lines", "line_ending"), &CodeEdit::join_lines, " ");
	ClassDB::bind_method(D_METHOD("duplicate_selection"), &CodeEdit::duplicate_selection);
	ClassDB::bind_method(D_METHOD("duplicate_lines"), &CodeEdit::duplicate_lines);

	ADD_SIGNAL(MethodInfo("breakpoint_toggled", PropertyInfo(Variant::INT, "line")));
	ADD_SIGNAL(MethodInfo("code_completion_requested"));
	ADD_SIGNAL(MethodInfo("symbol_lookup", PropertyInfo(Variant::STRING, "symbol"), PropertyInfo(Variant::INT, "line"),
			PropertyInfo(Variant::INT, "column")));
	ADD_SIGNAL(MethodInfo("symbol_hovered", PropertyInfo(Variant::STRING, "symbol"), PropertyInfo(Variant::INT, "line"),
			PropertyInfo(Variant::INT, "column")));
	ADD_SIGNAL(MethodInfo("symbol_validate", PropertyInfo(Variant::STRING, "symbol")));
}
