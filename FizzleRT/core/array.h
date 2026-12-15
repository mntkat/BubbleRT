// array.h - Array, a shared list of Variants (copies share the same list, as in Godot).
#ifndef FZ_ARRAY_H
#define FZ_ARRAY_H

#include "variant.h"

class Callable;

class Array {
	struct Data;
	Data *_p;

	void _ref(Data *p_data);
	void _unref();
	bool _check_writable() const;

public:
	Array();
	Array(const Array &p_from);
	Array &operator=(const Array &p_from);
	~Array();

	int size() const;
	bool is_empty() const;
	void clear();

	// Out-of-range indices print an error and give a nil value.
	Variant &operator[](int p_index);
	const Variant &operator[](int p_index) const;
	Variant get(int p_index) const;
	void set(int p_index, const Variant &p_value);

	void push_back(const Variant &p_value);
	void append(const Variant &p_value) { push_back(p_value); }
	void append_array(const Array &p_array);
	void push_front(const Variant &p_value);
	Variant pop_back();
	Variant pop_front();
	Variant pop_at(int p_index);
	void insert(int p_index, const Variant &p_value);
	void remove_at(int p_index);
	void erase(const Variant &p_value); // Removes the first occurrence.
	void resize(int p_size);
	void fill(const Variant &p_value);
	void assign(const Array &p_from); // Copies the items of p_from into this array.

	int find(const Variant &p_value, int p_from = 0) const;
	int rfind(const Variant &p_value, int p_from = -1) const;
	int count(const Variant &p_value) const;
	bool has(const Variant &p_value) const { return find(p_value) != -1; }
	Variant front() const;
	Variant back() const;
	Variant min() const;
	Variant max() const;
	Variant pick_random() const;

	Array duplicate(bool p_deep = false) const;
	// Items from p_begin up to (not including) p_end. Negative indices count from the end.
	Array slice(int p_begin, int p_end = FZ_INT32_MAX, int p_step = 1, bool p_deep = false) const;
	Array filter(const Callable &p_callable) const;
	Array map(const Callable &p_callable) const;

	void reverse();
	void sort();
	void sort_custom(const Callable &p_less);
	void shuffle();
	int bsearch(const Variant &p_value, bool p_before = true) const;

	uint32_t hash() const;
	bool operator==(const Array &p_other) const;
	bool operator!=(const Array &p_other) const { return !(*this == p_other); }
	bool is_same(const Array &p_other) const { return _p == p_other._p; }
	void make_read_only();
	bool is_read_only() const;

	const Variant *ptr() const;
	const void *id() const { return _p; }
};

#endif
