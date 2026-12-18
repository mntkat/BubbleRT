// json.h - JSON to and from Variants. Objects become Dictionaries, arrays Arrays, numbers
// INT when they are whole and FLOAT otherwise.
#ifndef FZ_JSON_H
#define FZ_JSON_H

#include "error_list.h"
#include "variant.h"

class JSON {
public:
	// p_indent "" writes one line; otherwise each level is indented with p_indent.
	static String stringify(const Variant &p_value, const String &p_indent = String(), bool p_sort_keys = false);
	static Error parse(const String &p_text, Variant &r_value, String *r_error = NULL, int *r_error_line = NULL);
	// Returns nil (and prints the error) if p_text is not valid JSON.
	static Variant parse_string(const String &p_text);
};

#endif
