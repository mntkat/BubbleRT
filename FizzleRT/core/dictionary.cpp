#include "dictionary.h"

#include "error_macros.h"
#include "hash_map.h"
#include "os_sync.h"

#include <algorithm>

typedef OrderedHashMap<Variant, Variant, VariantHasher, VariantComparator> VariantMap;

struct Dictionary::Data {
	SafeRefCount refcount;
	VariantMap map;
	bool read_only;

	Data() :
			read_only(false) { refcount.init(1); }
};

void Dictionary::_ref(Data *p_data) {
	if (p_data && p_data->refcount.ref()) {
		_p = p_data;
	} else {
		_p = new Data;
	}
}

void Dictionary::_unref() {
	if (_p && _p->refcount.unref()) {
		delete _p;
	}
	_p = NULL;
}

bool Dictionary::_check_writable() const {
	if (_p->read_only) {
		ERR_PRINT("Dictionary is in read-only state.");
		return false;
	}
	return true;
}

Dictionary::Dictionary() {
	_p = new Data;
}

Dictionary::Dictionary(const Dictionary &p_from) :
		_p(NULL) {
	_ref(p_from._p);
}

Dictionary &Dictionary::operator=(const Dictionary &p_from) {
	if (_p != p_from._p) {
		Data *old = _p;
		_ref(p_from._p);
		if (old && old->refcount.unref()) {
			delete old;
		}
	}
	return *this;
}

Dictionary::~Dictionary() {
	_unref();
}

int Dictionary::size() const {
	return _p->map.size();
}

bool Dictionary::is_empty() const {
	return _p->map.is_empty();
}

void Dictionary::clear() {
	if (!_check_writable()) {
		return;
	}
	VariantMap old = _p->map;
	_p->map.clear();
}

bool Dictionary::has(const Variant &p_key) const {
	return _p->map.has(p_key);
}

bool Dictionary::has_all(const Array &p_keys) const {
	for (int i = 0; i < p_keys.size(); i++) {
		if (!has(p_keys[i])) {
			return false;
		}
	}
	return true;
}

Variant Dictionary::get(const Variant &p_key, const Variant &p_default) const {
	const Variant *v = _p->map.getptr(p_key);
	return v ? *v : p_default;
}

Variant Dictionary::get_or_add(const Variant &p_key, const Variant &p_default) {
	const Variant *v = _p->map.getptr(p_key);
	if (v) {
		return *v;
	}
	set(p_key, p_default);
	return p_default;
}

void Dictionary::set(const Variant &p_key, const Variant &p_value) {
	if (!_check_writable()) {
		return;
	}
	_p->map.insert(p_key, p_value);
}

Variant &Dictionary::operator[](const Variant &p_key) {
	if (_p->read_only) {
		static Variant dummy;
		ERR_PRINT("Dictionary is in read-only state.");
		dummy = get(p_key);
		return dummy;
	}
	return _p->map[p_key];
}

const Variant *Dictionary::getptr(const Variant &p_key) const {
	return _p->map.getptr(p_key);
}

bool Dictionary::erase(const Variant &p_key) {
	if (!_check_writable()) {
		return false;
	}
	return _p->map.erase(p_key);
}

Variant Dictionary::find_key(const Variant &p_value) const {
	for (int i = _p->map.first(); i != -1; i = _p->map.next(i)) {
		if (_p->map.value_at(i) == p_value) {
			return _p->map.key_at(i);
		}
	}
	return Variant();
}

Array Dictionary::keys() const {
	Array a;
	for (int i = _p->map.first(); i != -1; i = _p->map.next(i)) {
		a.push_back(_p->map.key_at(i));
	}
	return a;
}

Array Dictionary::values() const {
	Array a;
	for (int i = _p->map.first(); i != -1; i = _p->map.next(i)) {
		a.push_back(_p->map.value_at(i));
	}
	return a;
}

Variant Dictionary::get_key_at_index(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, size(), Variant());
	_p->map.compact();
	return _p->map.key_at(p_index);
}

Variant Dictionary::get_value_at_index(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, size(), Variant());
	_p->map.compact();
	return _p->map.value_at(p_index);
}

Dictionary Dictionary::duplicate(bool p_deep) const {
	Dictionary copy;
	for (int i = _p->map.first(); i != -1; i = _p->map.next(i)) {
		const Variant &v = _p->map.value_at(i);
		copy._p->map.insert(_p->map.key_at(i), p_deep ? v.duplicate(true) : v);
	}
	return copy;
}

void Dictionary::merge(const Dictionary &p_other, bool p_overwrite) {
	if (!_check_writable()) {
		return;
	}
	Array other_keys = p_other.keys();
	for (int i = 0; i < other_keys.size(); i++) {
		if (p_overwrite || !has(other_keys[i])) {
			set(other_keys[i], p_other.get(other_keys[i]));
		}
	}
}

Dictionary Dictionary::merged(const Dictionary &p_other, bool p_overwrite) const {
	Dictionary d = duplicate();
	d.merge(p_other, p_overwrite);
	return d;
}

void Dictionary::assign(const Dictionary &p_other) {
	if (!_check_writable() || p_other._p == _p) {
		return;
	}
	_p->map = p_other._p->map;
}

namespace {
struct KeyLess {
	const VariantMap *map;
	bool operator()(int p_a, int p_b) const { return map->key_at(p_a) < map->key_at(p_b); }
};
} // namespace

void Dictionary::sort() {
	if (!_check_writable()) {
		return;
	}
	std::vector<int> order;
	for (int i = _p->map.first(); i != -1; i = _p->map.next(i)) {
		order.push_back(i);
	}
	KeyLess less;
	less.map = &_p->map;
	std::stable_sort(order.begin(), order.end(), less);
	VariantMap sorted;
	for (size_t i = 0; i < order.size(); i++) {
		sorted.insert(_p->map.key_at(order[i]), _p->map.value_at(order[i]));
	}
	_p->map = sorted;
}

uint32_t Dictionary::hash() const {
	uint32_t h = hash_uint64(0xd1c7);
	for (int i = _p->map.first(); i != -1; i = _p->map.next(i)) {
		h = hash_combine(h, _p->map.key_at(i).hash());
		h = hash_combine(h, _p->map.value_at(i).hash());
	}
	return h;
}

bool Dictionary::operator==(const Dictionary &p_other) const {
	return recursive_equal(p_other, 0);
}

bool Dictionary::recursive_equal(const Dictionary &p_other, int p_recursion_count) const {
	if (_p == p_other._p) {
		return true;
	}
	if (size() != p_other.size()) {
		return false;
	}
	ERR_FAIL_COND_V_MSG(p_recursion_count > 100, true, "Max recursion reached.");
	for (int i = _p->map.first(); i != -1; i = _p->map.next(i)) {
		const Variant *other = p_other._p->map.getptr(_p->map.key_at(i));
		if (!other || *other != _p->map.value_at(i)) {
			return false;
		}
	}
	return true;
}

void Dictionary::make_read_only() {
	_p->read_only = true;
}

bool Dictionary::is_read_only() const {
	return _p->read_only;
}
