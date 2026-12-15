// ref_counted.h - RefCounted objects and the Ref<T> smart pointer, as in Godot.
//
// A RefCounted object is deleted when the last Ref (or Variant) holding it goes away.
//     Ref<Texture> tex = memnew(Texture);   // tex owns the new object
#ifndef FZ_REF_COUNTED_H
#define FZ_REF_COUNTED_H

#include "object.h"
#include "os_sync.h"

class RefCounted : public Object {
	FZCLASS(RefCounted, Object)

	SafeRefCount refcount;
	SafeRefCount refcount_init;

protected:
	static void _bind_methods();

public:
	RefCounted();

	// Takes the first reference of a new object (the one memnew gave), or adds one.
	bool init_ref();
	bool reference(); // Returns false if the object is being deleted.
	bool unreference(); // Returns true when the last reference went away: delete it then.
	int get_reference_count() const { return (int)refcount.get(); }
};

template <class T>
class Ref {
	T *reference;

	void _ref(const Ref &p_from) {
		if (p_from.reference == reference) {
			return;
		}
		unref();
		if (p_from.reference && p_from.reference->reference()) {
			reference = p_from.reference;
		}
	}

	void _ref_pointer(T *p_ptr) {
		if (p_ptr == reference) {
			return;
		}
		unref();
		if (p_ptr && p_ptr->init_ref()) {
			reference = p_ptr;
		}
	}

public:
	Ref() :
			reference(NULL) {}
	Ref(T *p_ptr) :
			reference(NULL) { _ref_pointer(p_ptr); }
	Ref(const Ref &p_from) :
			reference(NULL) { _ref(p_from); }
	template <class U>
	Ref(const Ref<U> &p_from) :
			reference(NULL) {
		_ref_pointer(Object::cast_to<T>(static_cast<Object *>(p_from.ptr())));
	}
	Ref(const Variant &p_variant) :
			reference(NULL) {
		_ref_pointer(Object::cast_to<T>(p_variant.as_object()));
	}
	~Ref() { unref(); }

	Ref &operator=(const Ref &p_from) {
		_ref(p_from);
		return *this;
	}
	Ref &operator=(T *p_ptr) {
		_ref_pointer(p_ptr);
		return *this;
	}
	template <class U>
	Ref &operator=(const Ref<U> &p_from) {
		_ref_pointer(Object::cast_to<T>(static_cast<Object *>(p_from.ptr())));
		return *this;
	}

	operator Variant() const { return Variant(static_cast<const Object *>(reference)); }

	T *ptr() const { return reference; }
	T *operator->() const { return reference; }
	T &operator*() const { return *reference; }
	bool is_valid() const { return reference != NULL; }
	bool is_null() const { return reference == NULL; }

	bool operator==(const T *p_ptr) const { return reference == p_ptr; }
	bool operator!=(const T *p_ptr) const { return reference != p_ptr; }
	bool operator==(const Ref &p_r) const { return reference == p_r.reference; }
	bool operator!=(const Ref &p_r) const { return reference != p_r.reference; }
	bool operator<(const Ref &p_r) const { return reference < p_r.reference; }

	void unref() {
		if (reference && reference->unreference()) {
			memdelete(reference);
		}
		reference = NULL;
	}

	void instantiate() { _ref_pointer(memnew(T)); }
};

#endif
