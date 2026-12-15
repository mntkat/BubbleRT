#include "callable.h"

#include "class_db.h"
#include "message_queue.h"
#include "object.h"
#include "string_utils.h"

#include <vector>

namespace {

// Appends bound arguments to the call's arguments.
class CallableBind : public CallableCustom {
	Callable callable;
	Array binds;

public:
	CallableBind(const Callable &p_callable, const Array &p_binds) :
			callable(p_callable), binds(p_binds) {}

	virtual uint32_t hash() const { return hash_combine(callable.hash(), binds.hash()); }
	virtual String get_as_text() const { return callable.to_string(); }
	virtual bool equals(const CallableCustom *p_other) const {
		const CallableBind *other = dynamic_cast<const CallableBind *>(p_other);
		return other && other->callable == callable && other->binds == binds;
	}
	virtual StringName get_method() const { return callable.get_method(); }
	virtual ObjectID get_object() const { return callable.get_object_id(); }
	virtual bool is_valid() const { return callable.is_valid(); }
	virtual void call(const Variant **p_args, int p_argcount, Variant &r_return, CallError &r_error) const {
		std::vector<const Variant *> args;
		for (int i = 0; i < p_argcount; i++) {
			args.push_back(p_args[i]);
		}
		const Variant *bound = binds.ptr();
		for (int i = 0; i < binds.size(); i++) {
			args.push_back(&bound[i]);
		}
		callable.callp(args.empty() ? NULL : &args[0], (int)args.size(), r_return, r_error);
	}
	virtual int get_argument_count(bool &r_is_valid) const {
		r_is_valid = true;
		return fz_max(0, callable.get_argument_count() - binds.size());
	}
	virtual int get_bound_arguments_count() const { return binds.size(); }
	virtual Array get_bound_arguments() const { return binds; }
};

// Drops the last arguments of the call.
class CallableUnbind : public CallableCustom {
	Callable callable;
	int argcount;

public:
	CallableUnbind(const Callable &p_callable, int p_argcount) :
			callable(p_callable), argcount(p_argcount) {}

	virtual uint32_t hash() const { return hash_combine(callable.hash(), (uint32_t)argcount); }
	virtual String get_as_text() const { return callable.to_string(); }
	virtual bool equals(const CallableCustom *p_other) const {
		const CallableUnbind *other = dynamic_cast<const CallableUnbind *>(p_other);
		return other && other->callable == callable && other->argcount == argcount;
	}
	virtual StringName get_method() const { return callable.get_method(); }
	virtual ObjectID get_object() const { return callable.get_object_id(); }
	virtual bool is_valid() const { return callable.is_valid(); }
	virtual void call(const Variant **p_args, int p_argcount, Variant &r_return, CallError &r_error) const {
		if (p_argcount < argcount) {
			r_error.error = CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
			r_error.expected = argcount;
			return;
		}
		callable.callp(p_args, p_argcount - argcount, r_return, r_error);
	}
	virtual int get_argument_count(bool &r_is_valid) const {
		r_is_valid = true;
		return callable.get_argument_count() + argcount;
	}
	virtual int get_unbound_arguments_count() const { return argcount; }
};

} // namespace

// Callable

void Callable::_set_custom(CallableCustom *p_custom) {
	method = StringName();
	custom = p_custom;
	if (custom) {
		fz_atomic_increment(&custom->refcount);
	}
}

Callable::Callable(const Object *p_object, const StringName &p_method) :
		method(p_method), object(0) {
	if (p_object) {
		object = p_object->get_instance_id().get();
	}
	if (method.is_empty()) {
		object = 0;
	}
}

Callable::Callable(ObjectID p_object, const StringName &p_method) :
		method(p_method), object(p_object.get()) {
	if (method.is_empty()) {
		object = 0;
	}
}

Callable::Callable(CallableCustom *p_custom) :
		object(0) {
	_set_custom(p_custom);
}

Callable::Callable(const Callable &p_other) :
		object(0) {
	if (p_other.is_custom()) {
		_set_custom(p_other.custom);
	} else {
		method = p_other.method;
		object = p_other.object;
	}
}

Callable &Callable::operator=(const Callable &p_other) {
	if (this == &p_other) {
		return *this;
	}
	CallableCustom *old = is_custom() ? custom : NULL;
	if (p_other.is_custom()) {
		_set_custom(p_other.custom);
	} else {
		method = p_other.method;
		object = p_other.object;
	}
	if (old && fz_atomic_decrement(&old->refcount) == 0) {
		delete old;
	}
	return *this;
}

Callable::~Callable() {
	if (is_custom() && fz_atomic_decrement(&custom->refcount) == 0) {
		delete custom;
	}
}

void Callable::callp(const Variant **p_args, int p_argcount, Variant &r_return, CallError &r_error) const {
	r_error.error = CallError::CALL_OK;
	if (is_null()) {
		r_error.error = CallError::CALL_ERROR_INSTANCE_IS_NULL;
		r_return = Variant();
		return;
	}
	if (is_custom()) {
		if (!custom->is_valid()) {
			r_error.error = CallError::CALL_ERROR_INSTANCE_IS_NULL;
			r_return = Variant();
			return;
		}
		custom->call(p_args, p_argcount, r_return, r_error);
		return;
	}
	Object *obj = ObjectDB::get_instance(ObjectID(object));
	if (!obj) {
		r_error.error = CallError::CALL_ERROR_INSTANCE_IS_NULL;
		r_return = Variant();
		return;
	}
	r_return = obj->callp(method, p_args, p_argcount, r_error);
}

static Variant call_and_report(const Callable &p_callable, const Variant **p_args, int p_argcount) {
	Variant ret;
	CallError err;
	p_callable.callp(p_args, p_argcount, ret, err);
	if (err.error != CallError::CALL_OK) {
		ERR_PRINT("Error calling " + p_callable.to_string() + ": " +
				Variant::get_call_error_text(p_callable.get_object(), p_callable.get_method(), p_args, p_argcount,
						err));
	}
	return ret;
}

Variant Callable::callv(const Array &p_args) const {
	std::vector<const Variant *> args;
	const Variant *items = p_args.ptr();
	for (int i = 0; i < p_args.size(); i++) {
		args.push_back(&items[i]);
	}
	return call_and_report(*this, args.empty() ? NULL : &args[0], (int)args.size());
}

Variant Callable::call() const {
	return call_and_report(*this, NULL, 0);
}

Variant Callable::call(const Variant &p_arg1) const {
	const Variant *args[1] = { &p_arg1 };
	return call_and_report(*this, args, 1);
}

Variant Callable::call(const Variant &p_arg1, const Variant &p_arg2) const {
	const Variant *args[2] = { &p_arg1, &p_arg2 };
	return call_and_report(*this, args, 2);
}

Variant Callable::call(const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3) const {
	const Variant *args[3] = { &p_arg1, &p_arg2, &p_arg3 };
	return call_and_report(*this, args, 3);
}

Variant Callable::call(const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3,
		const Variant &p_arg4) const {
	const Variant *args[4] = { &p_arg1, &p_arg2, &p_arg3, &p_arg4 };
	return call_and_report(*this, args, 4);
}

Variant Callable::call(const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3, const Variant &p_arg4,
		const Variant &p_arg5) const {
	const Variant *args[5] = { &p_arg1, &p_arg2, &p_arg3, &p_arg4, &p_arg5 };
	return call_and_report(*this, args, 5);
}

void Callable::call_deferredv(const Array &p_args) const {
	MessageQueue::push_callv(*this, p_args);
}

bool Callable::is_valid() const {
	if (is_custom()) {
		return custom->is_valid();
	}
	if (is_null()) {
		return false;
	}
	Object *obj = get_object();
	return obj && obj->has_method(method);
}

Object *Callable::get_object() const {
	if (is_custom()) {
		return ObjectDB::get_instance(custom->get_object());
	}
	return is_null() ? NULL : ObjectDB::get_instance(ObjectID(object));
}

ObjectID Callable::get_object_id() const {
	if (is_custom()) {
		return custom->get_object();
	}
	return ObjectID(is_null() ? 0 : object);
}

StringName Callable::get_method() const {
	if (is_custom()) {
		return custom->get_method();
	}
	return method;
}

int Callable::get_argument_count() const {
	if (is_custom()) {
		bool valid;
		return custom->get_argument_count(valid);
	}
	Object *obj = get_object();
	return obj ? obj->get_method_argument_count(method) : 0;
}

Callable Callable::bindv(const Array &p_args) const {
	if (p_args.is_empty()) {
		return *this;
	}
	return Callable(new CallableBind(*this, p_args.duplicate()));
}

Callable Callable::bind(const Variant &p_arg1) const {
	Array args;
	args.push_back(p_arg1);
	return bindv(args);
}

Callable Callable::unbind(int p_argcount) const {
	ERR_FAIL_COND_V(p_argcount <= 0, Callable(*this));
	return Callable(new CallableUnbind(*this, p_argcount));
}

Array Callable::get_bound_arguments() const {
	return is_custom() ? custom->get_bound_arguments() : Array();
}

int Callable::get_bound_arguments_count() const {
	return is_custom() ? custom->get_bound_arguments_count() : 0;
}

int Callable::get_unbound_arguments_count() const {
	return is_custom() ? custom->get_unbound_arguments_count() : 0;
}

uint32_t Callable::hash() const {
	if (is_custom()) {
		return custom->hash();
	}
	return hash_uint64(object, method.hash());
}

bool Callable::operator==(const Callable &p_other) const {
	bool custom_a = is_custom();
	bool custom_b = p_other.is_custom();
	if (custom_a != custom_b) {
		return false;
	}
	if (custom_a) {
		return custom == p_other.custom || custom->equals(p_other.custom);
	}
	return object == p_other.object && method == p_other.method;
}

bool Callable::operator<(const Callable &p_other) const {
	bool custom_a = is_custom();
	bool custom_b = p_other.is_custom();
	if (custom_a != custom_b) {
		return custom_a < custom_b;
	}
	if (custom_a) {
		return hash() < p_other.hash();
	}
	if (object != p_other.object) {
		return object < p_other.object;
	}
	return method.str() < p_other.method.str();
}

String Callable::to_string() const {
	if (is_custom()) {
		return custom->get_as_text();
	}
	if (is_null()) {
		return "null::null";
	}
	Object *obj = get_object();
	String base = obj ? obj->get_class() : String("null");
	return base + "::" + method.str();
}

// Signal

Signal::Signal(const Object *p_object, const StringName &p_name) :
		name(p_name) {
	if (p_object) {
		object = p_object->get_instance_id();
	}
}

Signal::Signal(ObjectID p_object, const StringName &p_name) :
		name(p_name), object(p_object) {}

Object *Signal::get_object() const {
	return ObjectDB::get_instance(object);
}

Error Signal::connect(const Callable &p_callable, uint32_t p_flags) {
	Object *obj = get_object();
	ERR_FAIL_NULL_V(obj, ERR_INVALID_PARAMETER);
	return obj->connect(name, p_callable, p_flags);
}

void Signal::disconnect(const Callable &p_callable) {
	Object *obj = get_object();
	ERR_FAIL_NULL(obj);
	obj->disconnect(name, p_callable);
}

bool Signal::is_connected(const Callable &p_callable) const {
	Object *obj = get_object();
	return obj && obj->is_connected(name, p_callable);
}

bool Signal::has_connections() const {
	Object *obj = get_object();
	return obj && obj->has_connections(name);
}

Array Signal::get_connections() const {
	Object *obj = get_object();
	return obj ? obj->get_signal_connection_list(name) : Array();
}

Error Signal::emitp(const Variant **p_args, int p_argcount) const {
	Object *obj = get_object();
	ERR_FAIL_NULL_V(obj, ERR_INVALID_PARAMETER);
	return obj->emit_signalp(name, p_args, p_argcount);
}

Error Signal::emitv(const Array &p_args) const {
	std::vector<const Variant *> args;
	const Variant *items = p_args.ptr();
	for (int i = 0; i < p_args.size(); i++) {
		args.push_back(&items[i]);
	}
	return emitp(args.empty() ? NULL : &args[0], (int)args.size());
}

uint32_t Signal::hash() const {
	return hash_uint64(object.get(), name.hash());
}

String Signal::to_string() const {
	Object *obj = get_object();
	String base = obj ? obj->get_class() : String("null");
	return base + "::[signal]" + name.str();
}
