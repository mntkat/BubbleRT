// string_utils.h - helpers for String (UTF-8 std::string) and hashing.
#ifndef FZ_STRING_UTILS_H
#define FZ_STRING_UTILS_H

#include "typedefs.h"

#include <vector>

String itos(int64_t p_value);
String uitos(uint64_t p_value);
// Double to text with up to 14 significant digits, always with a decimal point ("1.0").
String rtos(double p_value);
// Like rtos, with the 7 significant digits a float holds.
String rtos_float(float p_value);
// printf-style formatting.
String vformat(const char *p_format, ...);

bool str_begins_with(const String &p_str, const String &p_prefix);
bool str_ends_with(const String &p_str, const String &p_suffix);
String str_replace(const String &p_str, const String &p_what, const String &p_with);
std::vector<String> str_split(const String &p_str, const String &p_delimiter, bool p_allow_empty = true);
String str_join(const std::vector<String> &p_parts, const String &p_delimiter);
String str_to_lower(const String &p_str);
String str_strip_edges(const String &p_str);
int64_t str_to_int(const String &p_str);
double str_to_float(const String &p_str);
bool str_is_valid_int(const String &p_str);
// Escapes for a double-quoted string literal (JSON-compatible).
String str_c_escape(const String &p_str);

// Paths use '/' separators.
String path_get_base_dir(const String &p_path);
String path_get_file(const String &p_path);
String path_get_extension(const String &p_path);
String path_join(const String &p_a, const String &p_b);
String path_simplify(const String &p_path);

// Hashing (FNV-1a and friends).
uint32_t hash_bytes(const void *p_data, size_t p_len, uint32_t p_seed = 2166136261u);
FZ_INLINE uint32_t hash_string(const String &p_str) { return hash_bytes(p_str.data(), p_str.size()); }
uint32_t hash_uint64(uint64_t p_value, uint32_t p_seed = 2166136261u);
uint32_t hash_double(double p_value, uint32_t p_seed = 2166136261u);
FZ_INLINE uint32_t hash_combine(uint32_t p_hash, uint32_t p_value) {
	return (p_hash ^ p_value) * 16777619u + (p_hash >> 7);
}

#endif
