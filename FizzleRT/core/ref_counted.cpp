#include "ref_counted.h"

#include "class_db.h"

RefCounted::RefCounted() {
	_is_ref_counted = true;
	refcount.init(1);
	refcount_init.init(1);
}

bool RefCounted::init_ref() {
	if (reference()) {
		// The first reference replaces the one the object was created with.
		if (refcount_init.get() > 0 && refcount_init.unref()) {
			unreference();
		}
		return true;
	}
	return false;
}

bool RefCounted::reference() {
	return refcount.ref();
}

bool RefCounted::unreference() {
	return refcount.unref();
}

void RefCounted::_bind_methods() {
	ClassDB::bind_method(D_METHOD("init_ref"), &RefCounted::init_ref);
	ClassDB::bind_method(D_METHOD("reference"), &RefCounted::reference);
	ClassDB::bind_method(D_METHOD("unreference"), &RefCounted::unreference);
	ClassDB::bind_method(D_METHOD("get_reference_count"), &RefCounted::get_reference_count);
}
