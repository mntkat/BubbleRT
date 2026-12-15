#include "json.h"

#include "dictionary.h"
#include "error_macros.h"
#include "string_utils.h"

#include <stdlib.h>

// Writing

static void write_value(String &r_out, const Variant &p_value, const String &p_indent, bool p_sort_keys, int p_level);

static void write_newline(String &r_out, const String &p_indent, int p_level) {
	if (p_indent.empty()) {
		return;
	}
	r_out += "\n";
	for (int i = 0; i < p_level; i++) {
		r_out += p_indent;
	}
}

static void write_value(String &r_out, const Variant &p_value, const String &p_indent, bool p_sort_keys, int p_level) {
	if (p_level > 100) {
		ERR_PRINT("JSON: nesting too deep.");
		r_out += "null";
		return;
	}
	switch (p_value.get_type()) {
		case Variant::NIL:
			r_out += "null";
			break;
		case Variant::BOOL:
			r_out += p_value.as_bool() ? "true" : "false";
			break;
		case Variant::INT:
			r_out += itos(p_value.as_int());
			break;
		case Variant::FLOAT: {
			double f = p_value.as_float();
			if (!Math::is_finite(f)) {
				r_out += "null";
			} else if (f == floor(f) && f > -1e15 && f < 1e15) {
				r_out += itos((int64_t)f) + ".0";
			} else {
				r_out += vformat("%.17g", f);
			}
			break;
		}
		case Variant::ARRAY: {
			Array a = p_value.as_array();
			r_out += "[";
			for (int i = 0; i < a.size(); i++) {
				if (i > 0) {
					r_out += ",";
				}
				write_newline(r_out, p_indent, p_level + 1);
				write_value(r_out, a[i], p_indent, p_sort_keys, p_level + 1);
			}
			if (a.size() > 0) {
				write_newline(r_out, p_indent, p_level);
			}
			r_out += "]";
			break;
		}
		case Variant::DICTIONARY: {
			Dictionary d = p_value.as_dictionary();
			Array keys = d.keys();
			if (p_sort_keys) {
				keys.sort();
			}
			r_out += "{";
			for (int i = 0; i < keys.size(); i++) {
				if (i > 0) {
					r_out += ",";
				}
				write_newline(r_out, p_indent, p_level + 1);
				r_out += "\"" + str_c_escape(keys[i].as_string()) + "\":";
				if (!p_indent.empty()) {
					r_out += " ";
				}
				write_value(r_out, d.get(keys[i]), p_indent, p_sort_keys, p_level + 1);
			}
			if (keys.size() > 0) {
				write_newline(r_out, p_indent, p_level);
			}
			r_out += "}";
			break;
		}
		default:
			r_out += "\"" + str_c_escape(p_value.as_string()) + "\"";
			break;
	}
}

String JSON::stringify(const Variant &p_value, const String &p_indent, bool p_sort_keys) {
	String out;
	write_value(out, p_value, p_indent, p_sort_keys, 0);
	return out;
}

// Parsing

namespace {

struct Parser {
	const String &text;
	size_t pos;
	int line;
	String error;

	explicit Parser(const String &p_text) :
			text(p_text), pos(0), line(1) {}

	bool fail(const String &p_msg) {
		if (error.empty()) {
			error = p_msg;
		}
		return false;
	}

	void skip_space() {
		while (pos < text.size()) {
			char c = text[pos];
			if (c == '\n') {
				line++;
			} else if (c != ' ' && c != '\t' && c != '\r') {
				break;
			}
			pos++;
		}
	}

	static void append_utf8(String &r_out, uint32_t p_cp) {
		if (p_cp < 0x80) {
			r_out += (char)p_cp;
		} else if (p_cp < 0x800) {
			r_out += (char)(0xC0 | (p_cp >> 6));
			r_out += (char)(0x80 | (p_cp & 0x3F));
		} else if (p_cp < 0x10000) {
			r_out += (char)(0xE0 | (p_cp >> 12));
			r_out += (char)(0x80 | ((p_cp >> 6) & 0x3F));
			r_out += (char)(0x80 | (p_cp & 0x3F));
		} else {
			r_out += (char)(0xF0 | (p_cp >> 18));
			r_out += (char)(0x80 | ((p_cp >> 12) & 0x3F));
			r_out += (char)(0x80 | ((p_cp >> 6) & 0x3F));
			r_out += (char)(0x80 | (p_cp & 0x3F));
		}
	}

	bool parse_hex4(uint32_t &r_value) {
		if (pos + 4 > text.size()) {
			return fail("Invalid unicode escape.");
		}
		r_value = 0;
		for (int i = 0; i < 4; i++) {
			char c = text[pos++];
			r_value <<= 4;
			if (c >= '0' && c <= '9') {
				r_value |= c - '0';
			} else if (c >= 'a' && c <= 'f') {
				r_value |= c - 'a' + 10;
			} else if (c >= 'A' && c <= 'F') {
				r_value |= c - 'A' + 10;
			} else {
				return fail("Invalid unicode escape.");
			}
		}
		return true;
	}

	bool parse_string(String &r_out) {
		pos++; // Opening quote.
		while (pos < text.size()) {
			char c = text[pos++];
			if (c == '"') {
				return true;
			}
			if (c == '\n') {
				return fail("Unterminated string.");
			}
			if (c != '\\') {
				r_out += c;
				continue;
			}
			if (pos >= text.size()) {
				break;
			}
			char e = text[pos++];
			switch (e) {
				case '"': r_out += '"'; break;
				case '\\': r_out += '\\'; break;
				case '/': r_out += '/'; break;
				case 'b': r_out += '\b'; break;
				case 'f': r_out += '\f'; break;
				case 'n': r_out += '\n'; break;
				case 'r': r_out += '\r'; break;
				case 't': r_out += '\t'; break;
				case 'u': {
					uint32_t cp;
					if (!parse_hex4(cp)) {
						return false;
					}
					if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= text.size() && text[pos] == '\\' &&
							text[pos + 1] == 'u') {
						pos += 2;
						uint32_t low;
						if (!parse_hex4(low)) {
							return false;
						}
						cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
					}
					append_utf8(r_out, cp);
					break;
				}
				default:
					return fail("Invalid escape sequence.");
			}
		}
		return fail("Unterminated string.");
	}

	bool parse_number(Variant &r_value) {
		size_t start = pos;
		if (text[pos] == '-') {
			pos++;
		}
		bool is_float = false;
		while (pos < text.size()) {
			char c = text[pos];
			if (c >= '0' && c <= '9') {
				pos++;
			} else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
				is_float = true;
				pos++;
			} else {
				break;
			}
		}
		String num = text.substr(start, pos - start);
		if (num == "-" || num.empty()) {
			return fail("Invalid number.");
		}
		if (!is_float && num.size() < 18) {
			r_value = str_to_int(num);
		} else {
			r_value = strtod(num.c_str(), NULL);
		}
		return true;
	}

	bool parse_value(Variant &r_value, int p_depth) {
		if (p_depth > 512) {
			return fail("Nesting too deep.");
		}
		skip_space();
		if (pos >= text.size()) {
			return fail("Unexpected end of text.");
		}
		char c = text[pos];
		if (c == '{') {
			pos++;
			Dictionary d;
			skip_space();
			if (pos < text.size() && text[pos] == '}') {
				pos++;
				r_value = d;
				return true;
			}
			for (;;) {
				skip_space();
				if (pos >= text.size() || text[pos] != '"') {
					return fail("Expected a string key.");
				}
				String key;
				if (!parse_string(key)) {
					return false;
				}
				skip_space();
				if (pos >= text.size() || text[pos] != ':') {
					return fail("Expected ':'.");
				}
				pos++;
				Variant v;
				if (!parse_value(v, p_depth + 1)) {
					return false;
				}
				d.set(key, v);
				skip_space();
				if (pos < text.size() && text[pos] == ',') {
					pos++;
					continue;
				}
				if (pos < text.size() && text[pos] == '}') {
					pos++;
					break;
				}
				return fail("Expected ',' or '}'.");
			}
			r_value = d;
			return true;
		}
		if (c == '[') {
			pos++;
			Array a;
			skip_space();
			if (pos < text.size() && text[pos] == ']') {
				pos++;
				r_value = a;
				return true;
			}
			for (;;) {
				Variant v;
				if (!parse_value(v, p_depth + 1)) {
					return false;
				}
				a.push_back(v);
				skip_space();
				if (pos < text.size() && text[pos] == ',') {
					pos++;
					continue;
				}
				if (pos < text.size() && text[pos] == ']') {
					pos++;
					break;
				}
				return fail("Expected ',' or ']'.");
			}
			r_value = a;
			return true;
		}
		if (c == '"') {
			String s;
			if (!parse_string(s)) {
				return false;
			}
			r_value = s;
			return true;
		}
		if (c == '-' || (c >= '0' && c <= '9')) {
			return parse_number(r_value);
		}
		if (text.compare(pos, 4, "true") == 0) {
			pos += 4;
			r_value = true;
			return true;
		}
		if (text.compare(pos, 5, "false") == 0) {
			pos += 5;
			r_value = false;
			return true;
		}
		if (text.compare(pos, 4, "null") == 0) {
			pos += 4;
			r_value = Variant();
			return true;
		}
		return fail(String("Unexpected character '") + c + "'.");
	}
};

} // namespace

Error JSON::parse(const String &p_text, Variant &r_value, String *r_error, int *r_error_line) {
	Parser parser(p_text);
	// Skip a UTF-8 byte order mark.
	if (p_text.size() >= 3 && (unsigned char)p_text[0] == 0xEF && (unsigned char)p_text[1] == 0xBB &&
			(unsigned char)p_text[2] == 0xBF) {
		parser.pos = 3;
	}
	bool ok = parser.parse_value(r_value, 0);
	if (ok) {
		parser.skip_space();
		if (parser.pos < p_text.size()) {
			ok = parser.fail("Unexpected text after the value.");
		}
	}
	if (!ok) {
		r_value = Variant();
		if (r_error) {
			*r_error = parser.error;
		}
		if (r_error_line) {
			*r_error_line = parser.line;
		}
		return ERR_PARSE_ERROR;
	}
	return OK;
}

Variant JSON::parse_string(const String &p_text) {
	Variant v;
	String err;
	int line = 0;
	if (parse(p_text, v, &err, &line) != OK) {
		ERR_PRINT("JSON parse error at line " + itos(line) + ": " + err);
		return Variant();
	}
	return v;
}
