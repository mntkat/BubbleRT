// json_object.h - Json, the scripts' JSON class: Json.parse(text) and
// Json.stringify(value, indent, sortKeys), called with NativeObject.callStatic.
#ifndef FZ_JSON_OBJECT_H
#define FZ_JSON_OBJECT_H

#include "object.h"

class Json : public Object {
	FZCLASS(Json, Object)

protected:
	static void _bind_methods();

public:
	Json() {}
	// The value, or nil if p_text is not valid JSON.
	static Variant parse(const String &p_text);
	static String stringify(const Variant &p_value, const String &p_indent, bool p_sort_keys);
	// "" when p_text is valid JSON, else "line N: message".
	static String get_error(const String &p_text);
};

#endif
