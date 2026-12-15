#include "array.h"

#include "callable.h"
#include "error_macros.h"
#include "os_sync.h"
#include "string_utils.h"

#include <algorithm>

struct Array::Data {
	SafeRefCount refcount;
	std::vector<Variant> items;
	bool read_only;

	Data() :
			read_only(false) { refcount.init(1); }
};

void Array::_ref(Data *p_data) {
	if (p_data && p_data->refcount.ref()) {
		_p = p_data;
	} else {
		_p = new Data;
	}
}

void Array::_unref() {
	if (_p && _p->refcount.unref()) {
		delete _p;
	}
	_p = NULL;
}

bool Array::_check_writable() const {
	if (_p->read_only) {
		ERR_PRINT("Array is in read-only state.");
		return false;
	}
	return true;
}

Array::Array() {
	_p = new Data;
}

Array::Array(const Array &p_from) :
		_p(NULL) {
	_ref(p_from._p);
}

Array &Array::operator=(const Array &p_from) {
	if (_p != p_from._p) {
		Data *old = _p;
		_ref(p_from._p);
		if (old && old->refcount.unref()) {
			delete old;
		}
	}
	return *this;
}

Array::~Array() {
	_unref();
}

int Array::size() const {
	return (int)_p->items.size();
}

bool Array::is_empty() const {
	return _p->items.empty();
}

void Array::clear() {
	if (!_check_writable()) {
		return;
	}
	std::vector<Variant> old;
	old.swap(_p->items); // Destroy the items after the array is consistent again.
}

Variant &Array::operator[](int p_index) {
	static Variant dummy;
	if (p_index < 0 || p_index >= size()) {
		_err_print_index_error(__FUNCTION__, __FILE__, __LINE__, p_index, size(), "p_index", "size()");
		dummy = Variant();
		return dummy;
	}
	return _p->items[p_index];
}

const Variant &Array::operator[](int p_index) const {
	static const Variant nil;
	ERR_FAIL_INDEX_V(p_index, size(), nil);
	return _p->items[p_index];
}

Variant Array::get(int p_index) const {
	return (*this)[p_index];
}

void Array::set(int p_index, const Variant &p_value) {
	if (!_check_writable()) {
		return;
	}
	ERR_FAIL_INDEX(p_index, size());
	_p->items[p_index] = p_value;
}

void Array::push_back(const Variant &p_value) {
	if (!_check_writable()) {
		return;
	}
	_p->items.push_back(p_value);
}

void Array::append_array(const Array &p_array) {
	if (!_check_writable()) {
		return;
	}
	std::vector<Variant> items = p_array._p->items; // Copy: p_array may be this array.
	_p->items.insert(_p->items.end(), items.begin(), items.end());
}

void Array::push_front(const Variant &p_value) {
	insert(0, p_value);
}

Variant Array::pop_back() {
	if (!_check_writable() || _p->items.empty()) {
		return Variant();
	}
	Variant v = _p->items.back();
	_p->items.pop_back();
	return v;
}

Variant Array::pop_front() {
	if (!_check_writable() || _p->items.empty()) {
		return Variant();
	}
	Variant v = _p->items.front();
	_p->items.erase(_p->items.begin());
	return v;
}

Variant Array::pop_at(int p_index) {
	if (!_check_writable() || _p->items.empty()) {
		return Variant();
	}
	if (p_index < 0) {
		p_index += size();
	}
	ERR_FAIL_INDEX_V(p_index, size(), Variant());
	Variant v = _p->items[p_index];
	_p->items.erase(_p->items.begin() + p_index);
	return v;
}

void Array::insert(int p_index, const Variant &p_value) {
	if (!_check_writable()) {
		return;
	}
	if (p_index < 0) {
		p_index += size();
	}
	ERR_FAIL_INDEX(p_index, size() + 1);
	_p->items.insert(_p->items.begin() + p_index, p_value);
}

void Array::remove_at(int p_index) {
	if (!_check_writable()) {
		return;
	}
	if (p_index < 0) {
		p_index += size();
	}
	ERR_FAIL_INDEX(p_index, size());
	_p->items.erase(_p->items.begin() + p_index);
}

void Array::erase(const Variant &p_value) {
	if (!_check_writable()) {
		return;
	}
	int i = find(p_value);
	if (i != -1) {
		_p->items.erase(_p->items.begin() + i);
	}
}

void Array::resize(int p_size) {
	if (!_check_writable()) {
		return;
	}
	ERR_FAIL_COND(p_size < 0);
	_p->items.resize(p_size);
}

void Array::fill(const Variant &p_value) {
	if (!_check_writable()) {
		return;
	}
	for (size_t i = 0; i < _p->items.size(); i++) {
		_p->items[i] = p_value;
	}
}

void Array::assign(const Array &p_from) {
	if (!_check_writable() || p_from._p == _p) {
		return;
	}
	_p->items = p_from._p->items;
}

int Array::find(const Variant &p_value, int p_from) const {
	if (p_from < 0) {
		p_from = fz_max(0, size() + p_from);
	}
	for (int i = p_from; i < size(); i++) {
		if (_p->items[i] == p_value) {
			return i;
		}
	}
	return -1;
}

int Array::rfind(const Variant &p_value, int p_from) const {
	if (is_empty()) {
		return -1;
	}
	if (p_from < 0) {
		p_from = size() + p_from;
	}
	if (p_from >= size()) {
		p_from = size() - 1;
	}
	for (int i = p_from; i >= 0; i--) {
		if (_p->items[i] == p_value) {
			return i;
		}
	}
	return -1;
}

int Array::count(const Variant &p_value) const {
	int n = 0;
	for (int i = 0; i < size(); i++) {
		if (_p->items[i] == p_value) {
			n++;
		}
	}
	return n;
}

Variant Array::front() const {
	ERR_FAIL_COND_V_MSG(is_empty(), Variant(), "Can't take value from empty array.");
	return _p->items.front();
}

Variant Array::back() const {
	ERR_FAIL_COND_V_MSG(is_empty(), Variant(), "Can't take value from empty array.");
	return _p->items.back();
}

Variant Array::min() const {
	if (is_empty()) {
		return Variant();
	}
	Variant m = _p->items[0];
	for (int i = 1; i < size(); i++) {
		if (_p->items[i] < m) {
			m = _p->items[i];
		}
	}
	return m;
}

Variant Array::max() const {
	if (is_empty()) {
		return Variant();
	}
	Variant m = _p->items[0];
	for (int i = 1; i < size(); i++) {
		if (m < _p->items[i]) {
			m = _p->items[i];
		}
	}
	return m;
}

Variant Array::pick_random() const {
	if (is_empty()) {
		return Variant();
	}
	return _p->items[Math::rand() % _p->items.size()];
}

Array Array::duplicate(bool p_deep) const {
	Array copy;
	copy._p->items = _p->items;
	if (p_deep) {
		for (size_t i = 0; i < copy._p->items.size(); i++) {
			copy._p->items[i] = copy._p->items[i].duplicate(true);
		}
	}
	return copy;
}

Array Array::slice(int p_begin, int p_end, int p_step, bool p_deep) const {
	Array result;
	ERR_FAIL_COND_V_MSG(p_step == 0, result, "Slice step cannot be zero.");
	int n = size();
	if (n == 0) {
		return result;
	}
	if (p_begin < 0) {
		p_begin += n;
	}
	if (p_end < 0) {
		p_end += n;
	}
	if (p_step > 0) {
		p_begin = fz_clamp(p_begin, 0, n);
		p_end = fz_clamp(p_end, 0, n);
		for (int i = p_begin; i < p_end; i += p_step) {
			result.push_back(p_deep ? _p->items[i].duplicate(true) : _p->items[i]);
		}
	} else {
		p_begin = fz_clamp(p_begin, -1, n - 1);
		p_end = fz_clamp(p_end, -1, n - 1);
		for (int i = p_begin; i > p_end; i += p_step) {
			result.push_back(p_deep ? _p->items[i].duplicate(true) : _p->items[i]);
		}
	}
	return result;
}

Array Array::filter(const Callable &p_callable) const {
	Array result;
	for (int i = 0; i < size(); i++) {
		if (p_callable.call(_p->items[i]).booleanize()) {
			result.push_back(_p->items[i]);
		}
	}
	return result;
}

Array Array::map(const Callable &p_callable) const {
	Array result;
	for (int i = 0; i < size(); i++) {
		result.push_back(p_callable.call(_p->items[i]));
	}
	return result;
}

void Array::reverse() {
	if (!_check_writable()) {
		return;
	}
	std::reverse(_p->items.begin(), _p->items.end());
}

namespace {
struct VariantLess {
	bool operator()(const Variant &p_a, const Variant &p_b) const { return p_a < p_b; }
};
struct CallableLess {
	const Callable *callable;
	bool operator()(const Variant &p_a, const Variant &p_b) const { return callable->call(p_a, p_b).booleanize(); }
};
} // namespace

void Array::sort() {
	if (!_check_writable()) {
		return;
	}
	std::stable_sort(_p->items.begin(), _p->items.end(), VariantLess());
}

void Array::sort_custom(const Callable &p_less) {
	if (!_check_writable()) {
		return;
	}
	CallableLess less;
	less.callable = &p_less;
	std::stable_sort(_p->items.begin(), _p->items.end(), less);
}

void Array::shuffle() {
	if (!_check_writable()) {
		return;
	}
	for (int i = size() - 1; i > 0; i--) {
		int j = (int)(Math::rand() % (uint32_t)(i + 1));
		Variant tmp = _p->items[i];
		_p->items[i] = _p->items[j];
		_p->items[j] = tmp;
	}
}

int Array::bsearch(const Variant &p_value, bool p_before) const {
	if (p_before) {
		return (int)(std::lower_bound(_p->items.begin(), _p->items.end(), p_value, VariantLess()) - _p->items.begin());
	}
	return (int)(std::upper_bound(_p->items.begin(), _p->items.end(), p_value, VariantLess()) - _p->items.begin());
}

uint32_t Array::hash() const {
	uint32_t h = hash_uint64(0xa77a);
	for (int i = 0; i < size(); i++) {
		h = hash_combine(h, _p->items[i].hash());
	}
	return h;
}

bool Array::operator==(const Array &p_other) const {
	if (_p == p_other._p) {
		return true;
	}
	if (size() != p_other.size()) {
		return false;
	}
	for (int i = 0; i < size(); i++) {
		if (_p->items[i] != p_other._p->items[i]) {
			return false;
		}
	}
	return true;
}

void Array::make_read_only() {
	_p->read_only = true;
}

bool Array::is_read_only() const {
	return _p->read_only;
}

const Variant *Array::ptr() const {
	return _p->items.empty() ? NULL : &_p->items[0];
}
