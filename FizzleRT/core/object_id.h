// object_id.h - a 64-bit handle to an Object that stays safe to use after the object is freed.
#ifndef FZ_OBJECT_ID_H
#define FZ_OBJECT_ID_H

#include "typedefs.h"

class ObjectID {
	uint64_t id;

public:
	ObjectID() :
			id(0) {}
	explicit ObjectID(uint64_t p_id) :
			id(p_id) {}

	bool is_valid() const { return id != 0; }
	bool is_null() const { return id == 0; }
	uint64_t get() const { return id; }

	bool operator==(const ObjectID &p_other) const { return id == p_other.id; }
	bool operator!=(const ObjectID &p_other) const { return id != p_other.id; }
	bool operator<(const ObjectID &p_other) const { return id < p_other.id; }
};

#endif
