// dictionary.h - Dictionary, a shared Variant-to-Variant map that keeps insertion order.
#ifndef FZ_DICTIONARY_H
#define FZ_DICTIONARY_H

#include "array.h"
#include "variant.h"

class Dictionary {
	struct Data;
	Data *_p;

	void _ref(Data *p_data);
	void _unref();
	bool _check_writable() const;

public:
	Dictionary();
	Dictionary(const Dictionary &p_from);
	Dictionary &operator=(const Dictionary &p_from);
	~Dictionary();

	int size() const;
	bool is_empty() const;
	void clear();

	bool has(const Variant &p_key) const;
	bool has_all(const Array &p_keys) const;
	Variant get(const Variant &p_key, const Variant &p_default = Variant()) const;
	Variant get_or_add(const Variant &p_key, const Variant &p_default = Variant());
	void set(const Variant &p_key, const Variant &p_value);
	// Inserts a nil value for a missing key.
	Variant &operator[](const Variant &p_key);
	const Variant *getptr(const Variant &p_key) const;
	bool erase(const Variant &p_key);
	Variant find_key(const Variant &p_value) const;

	Array keys() const;
	Array values() const;
	// Entries by position, in insertion order.
	Variant get_key_at_index(int p_index) const;
	Variant get_value_at_index(int p_index) const;

	Dictionary duplicate(bool p_deep = false) const;
	void merge(const Dictionary &p_other, bool p_overwrite = false);
	Dictionary merged(const Dictionary &p_other, bool p_overwrite = false) const;
	void assign(const Dictionary &p_other);
	void sort(); // Sorts the entries by key.

	uint32_t hash() const;
	bool operator==(const Dictionary &p_other) const;
	bool operator!=(const Dictionary &p_other) const { return !(*this == p_other); }
	bool recursive_equal(const Dictionary &p_other, int p_recursion_count) const;
	bool is_same(const Dictionary &p_other) const { return _p == p_other._p; }
	void make_read_only();
	bool is_read_only() const;
	const void *id() const { return _p; }
};

#endif
