#include "json_object.h"

#include "class_db.h"
#include "json.h"
#include "string_utils.h"

void Json::_bind_methods() {
	ClassDB::bind_static_method("Json", D_METHOD("parse", "text"), &Json::parse);
	ClassDB::bind_static_method("Json", D_METHOD("stringify", "value", "indent", "sortKeys"), &Json::stringify);
	ClassDB::bind_static_method("Json", D_METHOD("getError", "text"), &Json::get_error);
}

Variant Json::parse(const String &p_text) {
	Variant v;
	if (JSON::parse(p_text, v) != OK) {
		return Variant();
	}
	return v;
}

String Json::stringify(const Variant &p_value, const String &p_indent, bool p_sort_keys) {
	return JSON::stringify(p_value, p_indent, p_sort_keys);
}

String Json::get_error(const String &p_text) {
	Variant v;
	String msg;
	int line = 0;
	if (JSON::parse(p_text, v, &msg, &line) == OK) {
		return String();
	}
	return "line " + itos(line) + ": " + msg;
}
