// callable.h - Callable (a method of an object, or a custom function such as a Lua closure)
// and Signal (a signal of an object), as in Godot.
#ifndef FZ_CALLABLE_H
#define FZ_CALLABLE_H

#include "array.h"
#include "error_list.h"
#include "os_sync.h"
#include "variant.h"

class Object;

// Base for callables that are not an object's method: Lua functions, bound arguments, ...
class CallableCustom {
	friend class Callable;
	volatile long refcount; // Callables holding this one.
	FZ_DISALLOW_COPY(CallableCustom)

public:
	CallableCustom() :
			refcount(0) {}
	virtual ~CallableCustom() {}

	virtual uint32_t hash() const = 0;
	virtual String get_as_text() const = 0;
	// Equality of two custom callables; the default is identity.
	virtual bool equals(const CallableCustom *p_other) const { return this == p_other; }
	virtual StringName get_method() const { return StringName(); }
	// The object this callable belongs to, if any (used to drop dead signal connections).
	virtual ObjectID get_object() const { return ObjectID(); }
	virtual bool is_valid() const { return true; }
	virtual void call(const Variant **p_args, int p_argcount, Variant &r_return, CallError &r_error) const = 0;
	virtual int get_argument_count(bool &r_is_valid) const {
		r_is_valid = false;
		return 0;
	}
	virtual int get_bound_arguments_count() const { return 0; }
	virtual Array get_bound_arguments() const { return Array(); }
	virtual int get_unbound_arguments_count() const { return 0; }
};

class Callable {
	StringName method; // Empty for custom callables.
	union {
		uint64_t object;
		CallableCustom *custom;
	};

	void _set_custom(CallableCustom *p_custom);

public:
	Callable() :
			object(0) {}
	Callable(const Object *p_object, const StringName &p_method);
	Callable(ObjectID p_object, const StringName &p_method);
	// Takes ownership of p_custom (it is reference counted).
	explicit Callable(CallableCustom *p_custom);
	Callable(const Callable &p_other);
	Callable &operator=(const Callable &p_other);
	~Callable();

	void callp(const Variant **p_args, int p_argcount, Variant &r_return, CallError &r_error) const;
	Variant callv(const Array &p_args) const;
	Variant call() const;
	Variant call(const Variant &p_arg1) const;
	Variant call(const Variant &p_arg1, const Variant &p_arg2) const;
	Variant call(const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3) const;
	Variant call(const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3, const Variant &p_arg4) const;
	Variant call(const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3, const Variant &p_arg4,
			const Variant &p_arg5) const;
	// Queues the call for MessageQueue::flush().
	void call_deferredv(const Array &p_args) const;

	bool is_null() const { return method.is_empty() && object == 0; }
	bool is_custom() const { return method.is_empty() && custom != NULL; }
	bool is_standard() const { return !method.is_empty(); }
	// The object is alive and has the method (or the custom callable says it can be called).
	bool is_valid() const;

	Object *get_object() const;
	ObjectID get_object_id() const;
	StringName get_method() const;
	CallableCustom *get_custom() const { return is_custom() ? custom : NULL; }
	int get_argument_count() const;

	// A callable that appends p_args to the arguments it is called with.
	Callable bindv(const Array &p_args) const;
	Callable bind(const Variant &p_arg1) const;
	// A callable that drops the last p_argcount arguments it is called with.
	Callable unbind(int p_argcount) const;
	Array get_bound_arguments() const;
	int get_bound_arguments_count() const;
	int get_unbound_arguments_count() const;

	uint32_t hash() const;
	bool operator==(const Callable &p_other) const;
	bool operator!=(const Callable &p_other) const { return !(*this == p_other); }
	bool operator<(const Callable &p_other) const;
	String to_string() const;
};

class Signal {
	StringName name;
	ObjectID object;

public:
	Signal() {}
	Signal(const Object *p_object, const StringName &p_name);
	Signal(ObjectID p_object, const StringName &p_name);

	bool is_null() const { return object.is_null() && name.is_empty(); }
	Object *get_object() const;
	ObjectID get_object_id() const { return object; }
	StringName get_name() const { return name; }

	Error connect(const Callable &p_callable, uint32_t p_flags = 0);
	void disconnect(const Callable &p_callable);
	bool is_connected(const Callable &p_callable) const;
	bool has_connections() const;
	Array get_connections() const;
	Error emitp(const Variant **p_args, int p_argcount) const;
	Error emitv(const Array &p_args) const;

	uint32_t hash() const;
	bool operator==(const Signal &p_other) const { return object == p_other.object && name == p_other.name; }
	bool operator!=(const Signal &p_other) const { return !(*this == p_other); }
	String to_string() const;
};

#endif
