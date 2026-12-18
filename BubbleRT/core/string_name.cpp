#include "string_name.h"

#include "os_sync.h"
#include "string_utils.h"

#include <string.h>

namespace {

const int STRING_TABLE_BITS = 12;
const int STRING_TABLE_SIZE = 1 << STRING_TABLE_BITS;
const int STRING_TABLE_MASK = STRING_TABLE_SIZE - 1;

StringName::_Data *table[STRING_TABLE_SIZE];
int interned_count = 0;

Mutex &table_mutex() {
	static Mutex mutex;
	return mutex;
}

const String &empty_string() {
	static String empty;
	return empty;
}

} // namespace

const StringName::_Data *StringName::_intern(const char *p_str, size_t p_len) {
	if (p_len == 0) {
		return NULL;
	}
	uint32_t h = hash_bytes(p_str, p_len);
	int idx = h & STRING_TABLE_MASK;
	MutexLock lock(table_mutex());
	for (_Data *d = table[idx]; d; d = d->next) {
		if (d->hash == h && d->name.size() == p_len && memcmp(d->name.data(), p_str, p_len) == 0) {
			return d;
		}
	}
	_Data *d = new _Data;
	d->name.assign(p_str, p_len);
	d->hash = h;
	d->next = table[idx];
	table[idx] = d;
	interned_count++;
	return d;
}

StringName::StringName(const char *p_name) {
	_data = p_name ? _intern(p_name, strlen(p_name)) : NULL;
}

StringName::StringName(const String &p_name) {
	_data = _intern(p_name.data(), p_name.size());
}

bool StringName::operator==(const char *p_other) const {
	if (!_data) {
		return p_other == NULL || p_other[0] == 0;
	}
	return p_other && _data->name == p_other;
}

const String &StringName::str() const {
	return _data ? _data->name : empty_string();
}

int StringName::get_interned_count() {
	MutexLock lock(table_mutex());
	return interned_count;
}

void StringName::cleanup() {
	// Every StringName still alive dangles after this: call it last, at shutdown.
	MutexLock lock(table_mutex());
	for (int i = 0; i < STRING_TABLE_SIZE; i++) {
		_Data *d = table[i];
		while (d) {
			_Data *next = d->next;
			delete d;
			d = next;
		}
		table[i] = NULL;
	}
	interned_count = 0;
}
