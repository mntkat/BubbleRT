// hash_map.h - a hash map that keeps insertion order (C++03; VS2008 has no unordered_map).
//
// Iterate with indices:
//     for (int i = map.first(); i != -1; i = map.next(i)) { map.key_at(i); map.value_at(i); }
// Inserting may move elements, so do not insert while iterating. Erasing is fine.
#ifndef FZ_HASH_MAP_H
#define FZ_HASH_MAP_H

#include "string_name.h"
#include "string_utils.h"

#include <vector>

template <class K>
struct HashMapHasherDefault;

template <>
struct HashMapHasherDefault<StringName> {
	static uint32_t hash(const StringName &p_key) { return p_key.hash(); }
};
template <>
struct HashMapHasherDefault<String> {
	static uint32_t hash(const String &p_key) { return hash_string(p_key); }
};
template <>
struct HashMapHasherDefault<uint64_t> {
	static uint32_t hash(uint64_t p_key) { return hash_uint64(p_key); }
};
template <>
struct HashMapHasherDefault<int> {
	static uint32_t hash(int p_key) { return hash_uint64((uint64_t)(int64_t)p_key); }
};

template <class K>
struct HashMapComparatorDefault {
	static bool compare(const K &p_a, const K &p_b) { return p_a == p_b; }
};

template <class K, class V, class Hasher = HashMapHasherDefault<K>, class Comparator = HashMapComparatorDefault<K> >
class OrderedHashMap {
	struct Element {
		K key;
		V value;
		uint32_t hash;
		int next; // Next element in the same bucket, or -1.
		bool alive;
	};

	std::vector<Element> elements;
	std::vector<int> buckets;
	int alive_count;

	int _find(const K &p_key, uint32_t p_hash) const {
		if (buckets.empty()) {
			return -1;
		}
		int i = buckets[p_hash & (buckets.size() - 1)];
		while (i != -1) {
			const Element &e = elements[i];
			if (e.hash == p_hash && Comparator::compare(e.key, p_key)) {
				return i;
			}
			i = e.next;
		}
		return -1;
	}

	void _rebuild(size_t p_bucket_count) {
		// Drops erased elements and relinks the buckets.
		if (alive_count != (int)elements.size()) {
			std::vector<Element> kept;
			kept.reserve(alive_count);
			for (size_t i = 0; i < elements.size(); i++) {
				if (elements[i].alive) {
					kept.push_back(elements[i]);
				}
			}
			elements.swap(kept);
		}
		buckets.assign(p_bucket_count, -1);
		for (size_t i = 0; i < elements.size(); i++) {
			int b = elements[i].hash & (p_bucket_count - 1);
			elements[i].next = buckets[b];
			buckets[b] = (int)i;
		}
	}

public:
	OrderedHashMap() :
			alive_count(0) {}

	int size() const { return alive_count; }
	bool is_empty() const { return alive_count == 0; }

	void clear() {
		elements.clear();
		buckets.clear();
		alive_count = 0;
	}

	bool has(const K &p_key) const { return _find(p_key, Hasher::hash(p_key)) != -1; }

	V *getptr(const K &p_key) {
		int i = _find(p_key, Hasher::hash(p_key));
		return i == -1 ? NULL : &elements[i].value;
	}
	const V *getptr(const K &p_key) const {
		int i = _find(p_key, Hasher::hash(p_key));
		return i == -1 ? NULL : &elements[i].value;
	}

	// Inserts or overwrites; returns the element's index.
	int insert(const K &p_key, const V &p_value) {
		uint32_t h = Hasher::hash(p_key);
		int i = _find(p_key, h);
		if (i != -1) {
			elements[i].value = p_value;
			return i;
		}
		if (buckets.empty() || alive_count + 1 > (int)(buckets.size() - buckets.size() / 4)) {
			size_t count = buckets.empty() ? 8 : buckets.size();
			while (alive_count + 1 > (int)(count - count / 4)) {
				count *= 2;
			}
			_rebuild(count);
		} else if (elements.size() > 16 && (int)elements.size() > alive_count * 2) {
			_rebuild(buckets.size());
		}
		Element e;
		e.key = p_key;
		e.value = p_value;
		e.hash = h;
		int b = h & (buckets.size() - 1);
		e.next = buckets[b];
		e.alive = true;
		elements.push_back(e);
		buckets[b] = (int)elements.size() - 1;
		alive_count++;
		return (int)elements.size() - 1;
	}

	// Returns the value for p_key, inserting a default one if it is missing.
	V &operator[](const K &p_key) {
		int i = _find(p_key, Hasher::hash(p_key));
		if (i == -1) {
			i = insert(p_key, V());
		}
		return elements[i].value;
	}

	bool erase(const K &p_key) {
		uint32_t h = Hasher::hash(p_key);
		if (buckets.empty()) {
			return false;
		}
		int b = h & (buckets.size() - 1);
		int prev = -1;
		int i = buckets[b];
		while (i != -1) {
			Element &e = elements[i];
			if (e.hash == h && Comparator::compare(e.key, p_key)) {
				if (prev == -1) {
					buckets[b] = e.next;
				} else {
					elements[prev].next = e.next;
				}
				e.alive = false;
				e.next = -1;
				e.key = K();
				e.value = V();
				alive_count--;
				if (alive_count == 0) {
					clear();
				}
				return true;
			}
			prev = i;
			i = e.next;
		}
		return false;
	}

	// Removes erased slots, so indices run 0..size()-1 in order.
	void compact() {
		if (alive_count != (int)elements.size()) {
			_rebuild(buckets.empty() ? 8 : buckets.size());
		}
	}

	int first() const { return next(-1); }
	int next(int p_index) const {
		for (int i = p_index + 1; i < (int)elements.size(); i++) {
			if (elements[i].alive) {
				return i;
			}
		}
		return -1;
	}
	const K &key_at(int p_index) const { return elements[p_index].key; }
	V &value_at(int p_index) { return elements[p_index].value; }
	const V &value_at(int p_index) const { return elements[p_index].value; }

	void get_key_list(std::vector<K> *r_keys) const {
		for (int i = first(); i != -1; i = next(i)) {
			r_keys->push_back(elements[i].key);
		}
	}
};

#endif
