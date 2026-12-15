#include "string_utils.h"

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

String itos(int64_t p_value) {
	char buf[32];
	sprintf(buf, "%" FZ_PRId64, p_value);
	return String(buf);
}

String uitos(uint64_t p_value) {
	char buf[32];
	sprintf(buf, "%" FZ_PRIu64, p_value);
	return String(buf);
}

static bool fz_is_nan(double v) {
	return v != v;
}

static bool fz_is_inf(double v) {
	return !fz_is_nan(v) && (v > DBL_MAX || v < -DBL_MAX);
}

static String real_to_text(double p_value, int p_digits) {
	if (fz_is_nan(p_value)) {
		return "nan";
	}
	if (fz_is_inf(p_value)) {
		return p_value > 0 ? "inf" : "-inf";
	}
	char buf[64];
	sprintf(buf, "%.*g", p_digits, p_value);
	String s(buf);
	if (s.find_first_of(".en") == String::npos) {
		s += ".0";
	}
	return s;
}

String rtos(double p_value) {
	return real_to_text(p_value, 14);
}

String rtos_float(float p_value) {
	return real_to_text(p_value, 7);
}

String vformat(const char *p_format, ...) {
	va_list args;
	va_start(args, p_format);
#ifdef _MSC_VER
	int len = _vscprintf(p_format, args);
#else
	va_list copy;
	va_copy(copy, args);
	int len = vsnprintf(NULL, 0, p_format, copy);
	va_end(copy);
#endif
	va_end(args);
	if (len <= 0) {
		return String();
	}
	std::vector<char> buf(len + 1);
	va_start(args, p_format);
#ifdef _MSC_VER
	_vsnprintf(&buf[0], len + 1, p_format, args);
#else
	vsnprintf(&buf[0], len + 1, p_format, args);
#endif
	va_end(args);
	buf[len] = 0;
	return String(&buf[0], len);
}

bool str_begins_with(const String &p_str, const String &p_prefix) {
	return p_str.size() >= p_prefix.size() && p_str.compare(0, p_prefix.size(), p_prefix) == 0;
}

bool str_ends_with(const String &p_str, const String &p_suffix) {
	return p_str.size() >= p_suffix.size() &&
			p_str.compare(p_str.size() - p_suffix.size(), p_suffix.size(), p_suffix) == 0;
}

String str_replace(const String &p_str, const String &p_what, const String &p_with) {
	if (p_what.empty()) {
		return p_str;
	}
	String out;
	size_t pos = 0;
	for (;;) {
		size_t found = p_str.find(p_what, pos);
		if (found == String::npos) {
			out.append(p_str, pos, String::npos);
			break;
		}
		out.append(p_str, pos, found - pos);
		out += p_with;
		pos = found + p_what.size();
	}
	return out;
}

std::vector<String> str_split(const String &p_str, const String &p_delimiter, bool p_allow_empty) {
	std::vector<String> parts;
	if (p_delimiter.empty()) {
		parts.push_back(p_str);
		return parts;
	}
	size_t pos = 0;
	for (;;) {
		size_t found = p_str.find(p_delimiter, pos);
		String part = p_str.substr(pos, found == String::npos ? String::npos : found - pos);
		if (p_allow_empty || !part.empty()) {
			parts.push_back(part);
		}
		if (found == String::npos) {
			break;
		}
		pos = found + p_delimiter.size();
	}
	return parts;
}

String str_join(const std::vector<String> &p_parts, const String &p_delimiter) {
	String out;
	for (size_t i = 0; i < p_parts.size(); i++) {
		if (i > 0) {
			out += p_delimiter;
		}
		out += p_parts[i];
	}
	return out;
}

String str_to_lower(const String &p_str) {
	String out = p_str;
	for (size_t i = 0; i < out.size(); i++) {
		out[i] = (char)tolower((unsigned char)out[i]);
	}
	return out;
}

String str_strip_edges(const String &p_str) {
	size_t begin = 0;
	size_t end = p_str.size();
	while (begin < end && (unsigned char)p_str[begin] <= 32) {
		begin++;
	}
	while (end > begin && (unsigned char)p_str[end - 1] <= 32) {
		end--;
	}
	return p_str.substr(begin, end - begin);
}

bool str_is_valid_int(const String &p_str) {
	if (p_str.empty()) {
		return false;
	}
	size_t i = 0;
	if (p_str[0] == '-' || p_str[0] == '+') {
		i = 1;
	}
	if (i >= p_str.size()) {
		return false;
	}
	for (; i < p_str.size(); i++) {
		if (p_str[i] < '0' || p_str[i] > '9') {
			return false;
		}
	}
	return true;
}

int64_t str_to_int(const String &p_str) {
	// Reads an optional sign and the leading digits, as Godot's String.to_int does.
	String s = str_strip_edges(p_str);
	size_t i = 0;
	bool neg = false;
	if (i < s.size() && (s[i] == '-' || s[i] == '+')) {
		neg = s[i] == '-';
		i++;
	}
	int64_t value = 0;
	for (; i < s.size(); i++) {
		char c = s[i];
		if (c < '0' || c > '9') {
			break;
		}
		value = value * 10 + (c - '0');
	}
	return neg ? -value : value;
}

double str_to_float(const String &p_str) {
	return strtod(p_str.c_str(), NULL);
}

String str_c_escape(const String &p_str) {
	String out;
	out.reserve(p_str.size() + 2);
	for (size_t i = 0; i < p_str.size(); i++) {
		unsigned char c = (unsigned char)p_str[i];
		switch (c) {
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			case '\b': out += "\\b"; break;
			case '\f': out += "\\f"; break;
			default:
				if (c < 32) {
					char buf[8];
					sprintf(buf, "\\u%04x", c);
					out += buf;
				} else {
					out += (char)c;
				}
		}
	}
	return out;
}

String path_get_base_dir(const String &p_path) {
	size_t pos = p_path.find_last_of("/\\");
	if (pos == String::npos) {
		return String();
	}
	return p_path.substr(0, pos);
}

String path_get_file(const String &p_path) {
	size_t pos = p_path.find_last_of("/\\");
	return pos == String::npos ? p_path : p_path.substr(pos + 1);
}

String path_get_extension(const String &p_path) {
	String file = path_get_file(p_path);
	size_t pos = file.rfind('.');
	return pos == String::npos ? String() : file.substr(pos + 1);
}

String path_join(const String &p_a, const String &p_b) {
	if (p_a.empty()) {
		return p_b;
	}
	if (p_b.empty()) {
		return p_a;
	}
	char last = p_a[p_a.size() - 1];
	if (last == '/' || last == '\\') {
		return p_a + p_b;
	}
	return p_a + "/" + p_b;
}

String path_simplify(const String &p_path) {
	String path = str_replace(p_path, "\\", "/");
	String prefix;
	size_t scheme = path.find("://");
	if (scheme != String::npos) {
		prefix = path.substr(0, scheme + 3);
		path = path.substr(scheme + 3);
	} else if (!path.empty() && path[0] == '/') {
		prefix = "/";
	}
	std::vector<String> parts = str_split(path, "/", false);
	std::vector<String> out;
	for (size_t i = 0; i < parts.size(); i++) {
		if (parts[i] == ".") {
			continue;
		}
		if (parts[i] == ".." && !out.empty() && out.back() != "..") {
			out.pop_back();
			continue;
		}
		out.push_back(parts[i]);
	}
	return prefix + str_join(out, "/");
}

uint32_t hash_bytes(const void *p_data, size_t p_len, uint32_t p_seed) {
	const unsigned char *data = (const unsigned char *)p_data;
	uint32_t h = p_seed;
	for (size_t i = 0; i < p_len; i++) {
		h ^= data[i];
		h *= 16777619u;
	}
	return h;
}

uint32_t hash_uint64(uint64_t p_value, uint32_t p_seed) {
	// 64-bit mix (from MurmurHash3's finalizer), folded to 32 bits.
	uint64_t v = p_value;
	v ^= v >> 33;
	v *= 0xff51afd7ed558ccdULL;
	v ^= v >> 33;
	v *= 0xc4ceb9fe1a85ec53ULL;
	v ^= v >> 33;
	return hash_combine(p_seed, (uint32_t)(v ^ (v >> 32)));
}

uint32_t hash_double(double p_value, uint32_t p_seed) {
	if (p_value == 0.0) {
		p_value = 0.0; // -0.0 and 0.0 hash the same.
	}
	if (fz_is_nan(p_value)) {
		return hash_combine(p_seed, 0x7ff80000u); // All NaNs hash the same.
	}
	uint64_t bits;
	memcpy(&bits, &p_value, sizeof(bits));
	return hash_uint64(bits, p_seed);
}
