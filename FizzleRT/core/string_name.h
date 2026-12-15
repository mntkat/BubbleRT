// string_name.h - interned strings, compared by pointer.
//
// Method, property, signal and class names are StringNames, so looking them up is a pointer
// compare. Interned names live until StringName::cleanup() at shutdown.
#ifndef FZ_STRING_NAME_H
#define FZ_STRING_NAME_H

#include "typedefs.h"

class StringName {
public:
	struct _Data {
		String name;
		uint32_t hash;
		_Data *next;
	};

private:
	const _Data *_data;

	static const _Data *_intern(const char *p_str, size_t p_len);

public:
	StringName() :
			_data(NULL) {}
	StringName(const char *p_name);
	StringName(const String &p_name);

	bool operator==(const StringName &p_other) const { return _data == p_other._data; }
	bool operator!=(const StringName &p_other) const { return _data != p_other._data; }
	// Pointer order: fast, but not alphabetical.
	bool operator<(const StringName &p_other) const { return _data < p_other._data; }
	bool operator==(const char *p_other) const;
	bool operator!=(const char *p_other) const { return !(*this == p_other); }

	const String &str() const;
	const char *c_str() const { return str().c_str(); }
	uint32_t hash() const { return _data ? _data->hash : 0; }
	bool is_empty() const { return _data == NULL; }
	const void *data_unique_pointer() const { return _data; }

	static int get_interned_count();
	static void cleanup();
};

FZ_INLINE String operator+(const String &p_a, const StringName &p_b) {
	return p_a + p_b.str();
}

#endif
