#include "object.h"

#include "class_db.h"
#include "message_queue.h"
#include "os_sync.h"
#include "ref_counted.h"
#include "string_utils.h"

#include <vector>

// PropertyInfo / MethodInfo

Dictionary PropertyInfo::to_dict() const {
	Dictionary d;
	d.set("name", name.str());
	d.set("class_name", class_name.str());
	d.set("type", (int)type);
	d.set("hint", (int)hint);
	d.set("hint_string", hint_string);
	d.set("usage", (int64_t)usage);
	return d;
}

MethodInfo::MethodInfo(const StringName &p_name, const PropertyInfo &p_arg1) :
		name(p_name), flags(METHOD_FLAGS_DEFAULT) {
	arguments.push_back(p_arg1);
}

MethodInfo::MethodInfo(const StringName &p_name, const PropertyInfo &p_arg1, const PropertyInfo &p_arg2) :
		name(p_name), flags(METHOD_FLAGS_DEFAULT) {
	arguments.push_back(p_arg1);
	arguments.push_back(p_arg2);
}

MethodInfo::MethodInfo(const StringName &p_name, const PropertyInfo &p_arg1, const PropertyInfo &p_arg2,
		const PropertyInfo &p_arg3) :
		name(p_name), flags(METHOD_FLAGS_DEFAULT) {
	arguments.push_back(p_arg1);
	arguments.push_back(p_arg2);
	arguments.push_back(p_arg3);
}

MethodInfo::MethodInfo(const StringName &p_name, const PropertyInfo &p_arg1, const PropertyInfo &p_arg2,
		const PropertyInfo &p_arg3, const PropertyInfo &p_arg4) :
		name(p_name), flags(METHOD_FLAGS_DEFAULT) {
	arguments.push_back(p_arg1);
	arguments.push_back(p_arg2);
	arguments.push_back(p_arg3);
	arguments.push_back(p_arg4);
}

Dictionary MethodInfo::to_dict() const {
	Dictionary d;
	d.set("name", name.str());
	Array args;
	for (size_t i = 0; i < arguments.size(); i++) {
		args.push_back(arguments[i].to_dict());
	}
	d.set("args", args);
	Array defaults;
	for (size_t i = 0; i < default_arguments.size(); i++) {
		defaults.push_back(default_arguments[i]);
	}
	d.set("default_args", defaults);
	d.set("flags", (int64_t)flags);
	d.set("return", return_val.to_dict());
	return d;
}

Dictionary Object::Connection::to_dict() const {
	Dictionary d;
	d.set("signal", signal);
	d.set("callable", callable);
	d.set("flags", (int64_t)flags);
	return d;
}

// ObjectDB: slot index in the low 24 bits of an id, a sequence number above them, so an id
// is never reused.

namespace {

const int SLOT_BITS = 24;
const uint64_t SLOT_MASK = (1 << SLOT_BITS) - 1;

struct Slot {
	Object *object;
	uint64_t validator;
};

std::vector<Slot> &slots() {
	static std::vector<Slot> s;
	return s;
}

std::vector<uint32_t> &free_slots() {
	static std::vector<uint32_t> f;
	return f;
}

uint64_t next_validator = 1;
int object_count = 0;

Mutex &db_mutex() {
	static Mutex m;
	return m;
}

} // namespace

ObjectID ObjectDB::add_instance(Object *p_object) {
	MutexLock lock(db_mutex());
	uint32_t slot;
	if (!free_slots().empty()) {
		slot = free_slots().back();
		free_slots().pop_back();
	} else {
		CRASH_COND(slots().size() >= SLOT_MASK);
		slot = (uint32_t)slots().size();
		Slot s;
		s.object = NULL;
		s.validator = 0;
		slots().push_back(s);
	}
	uint64_t validator = next_validator++;
	slots()[slot].object = p_object;
	slots()[slot].validator = validator;
	object_count++;
	return ObjectID((validator << SLOT_BITS) | slot);
}

void ObjectDB::remove_instance(ObjectID p_id) {
	MutexLock lock(db_mutex());
	size_t slot = (size_t)(p_id.get() & SLOT_MASK);
	ERR_FAIL_COND(slot >= slots().size());
	ERR_FAIL_COND(slots()[slot].validator != (p_id.get() >> SLOT_BITS));
	slots()[slot].object = NULL;
	slots()[slot].validator = 0;
	free_slots().push_back((uint32_t)slot);
	object_count--;
}

Object *ObjectDB::get_instance(ObjectID p_id) {
	if (p_id.is_null()) {
		return NULL;
	}
	MutexLock lock(db_mutex());
	size_t slot = (size_t)(p_id.get() & SLOT_MASK);
	if (slot >= slots().size() || slots()[slot].validator != (p_id.get() >> SLOT_BITS)) {
		return NULL;
	}
	return slots()[slot].object;
}

int ObjectDB::get_object_count() {
	MutexLock lock(db_mutex());
	return object_count;
}

void ObjectDB::debug_objects(void (*p_func)(Object *, void *), void *p_userdata) {
	std::vector<Object *> objects;
	{
		MutexLock lock(db_mutex());
		for (size_t i = 0; i < slots().size(); i++) {
			if (slots()[i].object) {
				objects.push_back(slots()[i].object);
			}
		}
	}
	for (size_t i = 0; i < objects.size(); i++) {
		p_func(objects[i], p_userdata);
	}
}

static void report_leak(Object *p_object, void *) {
	print_error("   Leaked instance: " + p_object->get_class() + ":" + uitos(p_object->get_instance_id().get()));
}

void ObjectDB::cleanup() {
	int count = get_object_count();
	if (count > 0) {
		WARN_PRINT("ObjectDB instances leaked at exit: " + itos(count));
		debug_objects(report_leak, NULL);
	}
	MutexLock lock(db_mutex());
	std::vector<Slot>().swap(slots());
	std::vector<uint32_t>().swap(free_slots());
}

// Object

Object::Object() :
		_signals(NULL),
		_metadata(NULL),
		_script_instance(NULL),
		_extension(NULL),
		_extension_instance(NULL),
		_block_signals(false),
		_predelete_ok(false),
		_is_ref_counted(false) {
	_instance_id = ObjectDB::add_instance(this);
}

Object::~Object() {
	_clear_extension();
	if (_script_instance) {
		delete _script_instance;
		_script_instance = NULL;
	}
	delete _signals;
	_signals = NULL;
	delete _metadata;
	_metadata = NULL;
	ObjectDB::remove_instance(_instance_id);
	_instance_id = ObjectID();
}

void Object::initialize_class() {
	static bool initialized = false;
	if (initialized) {
		return;
	}
	initialized = true;
	_classdb_add_class(get_class_static(), StringName());
	_bind_methods();
	_classdb_end_bind();
}

void Object::_postinitialize() {
	_initialize_classv();
	notification(NOTIFICATION_POSTINITIALIZE);
}

bool Object::_predelete() {
	_predelete_ok = true;
	notification(NOTIFICATION_PREDELETE, true);
	return _predelete_ok;
}

void postinitialize_handler(Object *p_object) {
	p_object->_postinitialize();
}

bool predelete_handler(Object *p_object) {
	return p_object->_predelete();
}

bool Object::is_class(const String &p_class) const {
	StringName name(p_class);
	StringName c = get_class_name();
	while (!c.is_empty()) {
		if (c == name) {
			return true;
		}
		c = ClassDB::get_parent_class(c);
	}
	return false;
}

void Object::_classdb_get_property_list(const StringName &p_class, std::vector<PropertyInfo> *p_list) {
	ClassDB::get_property_list(p_class, p_list, true);
}

// Properties

void Object::set(const StringName &p_name, const Variant &p_value, bool *r_valid) {
	if (_script_instance && _script_instance->set(p_name, p_value)) {
		if (r_valid) {
			*r_valid = true;
		}
		return;
	}
	bool valid = false;
	if (ClassDB::set_property(this, p_name, p_value, &valid)) {
		if (r_valid) {
			*r_valid = valid;
		}
		return;
	}
	if (_setv(p_name, p_value)) {
		if (r_valid) {
			*r_valid = true;
		}
		return;
	}
	if (r_valid) {
		*r_valid = false;
	}
}

Variant Object::get(const StringName &p_name, bool *r_valid) const {
	Variant ret;
	if (_script_instance && _script_instance->get(p_name, ret)) {
		if (r_valid) {
			*r_valid = true;
		}
		return ret;
	}
	if (ClassDB::get_property(const_cast<Object *>(this), p_name, ret)) {
		if (r_valid) {
			*r_valid = true;
		}
		return ret;
	}
	if (_getv(p_name, ret)) {
		if (r_valid) {
			*r_valid = true;
		}
		return ret;
	}
	// As in Godot: a method's name gives a Callable, a signal's name a Signal.
	if (has_method(p_name)) {
		if (r_valid) {
			*r_valid = true;
		}
		return Callable(this, p_name);
	}
	if (has_signal(p_name)) {
		if (r_valid) {
			*r_valid = true;
		}
		return Signal(this, p_name);
	}
	if (r_valid) {
		*r_valid = false;
	}
	return Variant();
}

void Object::get_property_list(std::vector<PropertyInfo> *p_list) const {
	_get_property_listv(p_list);
	if (_script_instance) {
		_script_instance->get_property_list(p_list);
	}
}

Array Object::get_property_list() const {
	std::vector<PropertyInfo> list;
	get_property_list(&list);
	Array a;
	for (size_t i = 0; i < list.size(); i++) {
		a.push_back(list[i].to_dict());
	}
	return a;
}

// Methods

bool Object::has_method(const StringName &p_method) const {
	if (_script_instance && _script_instance->has_method(p_method)) {
		return true;
	}
	return ClassDB::has_method(get_class_name(), p_method);
}

int Object::get_method_argument_count(const StringName &p_method) const {
	MethodBind *bind = ClassDB::get_method(get_class_name(), p_method);
	return bind ? bind->get_argument_count() : 0;
}

Array Object::get_method_list() const {
	std::vector<MethodInfo> methods;
	ClassDB::get_method_list(get_class_name(), &methods);
	Array a;
	for (size_t i = 0; i < methods.size(); i++) {
		a.push_back(methods[i].to_dict());
	}
	return a;
}

Variant Object::callp(const StringName &p_method, const Variant **p_args, int p_argcount, CallError &r_error) {
	r_error.error = CallError::CALL_OK;
	if (_script_instance && _script_instance->has_method(p_method)) {
		return _script_instance->callp(p_method, p_args, p_argcount, r_error);
	}
	MethodBind *bind = ClassDB::get_method(get_class_name(), p_method);
	if (!bind) {
		r_error.error = CallError::CALL_ERROR_INVALID_METHOD;
		return Variant();
	}
	// Keep a reference counted object alive while its method runs.
	Ref<RefCounted> keep;
	if (_is_ref_counted) {
		keep = static_cast<RefCounted *>(this);
	}
	return bind->call(this, p_args, p_argcount, r_error);
}

Variant Object::callv(const StringName &p_method, const Array &p_args) {
	std::vector<const Variant *> args;
	const Variant *items = p_args.ptr();
	for (int i = 0; i < p_args.size(); i++) {
		args.push_back(&items[i]);
	}
	CallError err;
	const Variant **argptr = args.empty() ? NULL : &args[0];
	Variant ret = callp(p_method, argptr, (int)args.size(), err);
	if (err.error != CallError::CALL_OK) {
		ERR_PRINT("Error calling method from 'callv': " +
				Variant::get_call_error_text(this, p_method, argptr, (int)args.size(), err));
		return Variant();
	}
	return ret;
}

static Variant object_call(Object *p_object, const StringName &p_method, const Variant **p_args, int p_argcount) {
	CallError err;
	Variant ret = p_object->callp(p_method, p_args, p_argcount, err);
	if (err.error != CallError::CALL_OK) {
		ERR_PRINT("Error calling method from 'call': " +
				Variant::get_call_error_text(p_object, p_method, p_args, p_argcount, err));
		return Variant();
	}
	return ret;
}

Variant Object::call(const StringName &p_method) {
	return object_call(this, p_method, NULL, 0);
}

Variant Object::call(const StringName &p_method, const Variant &p_arg1) {
	const Variant *args[1] = { &p_arg1 };
	return object_call(this, p_method, args, 1);
}

Variant Object::call(const StringName &p_method, const Variant &p_arg1, const Variant &p_arg2) {
	const Variant *args[2] = { &p_arg1, &p_arg2 };
	return object_call(this, p_method, args, 2);
}

Variant Object::call(const StringName &p_method, const Variant &p_arg1, const Variant &p_arg2,
		const Variant &p_arg3) {
	const Variant *args[3] = { &p_arg1, &p_arg2, &p_arg3 };
	return object_call(this, p_method, args, 3);
}

Variant Object::call(const StringName &p_method, const Variant &p_arg1, const Variant &p_arg2,
		const Variant &p_arg3, const Variant &p_arg4) {
	const Variant *args[4] = { &p_arg1, &p_arg2, &p_arg3, &p_arg4 };
	return object_call(this, p_method, args, 4);
}

Variant Object::call(const StringName &p_method, const Variant &p_arg1, const Variant &p_arg2,
		const Variant &p_arg3, const Variant &p_arg4, const Variant &p_arg5) {
	const Variant *args[5] = { &p_arg1, &p_arg2, &p_arg3, &p_arg4, &p_arg5 };
	return object_call(this, p_method, args, 5);
}

void Object::call_deferredv(const StringName &p_method, const Array &p_args) {
	MessageQueue::push_callv(Callable(this, p_method), p_args);
}

Variant Object::_call_bind(const Variant **p_args, int p_argcount, CallError &r_error) {
	if (p_argcount < 1) {
		r_error.error = CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		r_error.expected = 1;
		return Variant();
	}
	if (!VariantCaster<StringName>::validate(*p_args[0])) {
		r_error.error = CallError::CALL_ERROR_INVALID_ARGUMENT;
		r_error.argument = 0;
		r_error.expected = Variant::STRING_NAME;
		return Variant();
	}
	return callp(p_args[0]->as_string_name(), p_args + 1, p_argcount - 1, r_error);
}

Variant Object::_call_deferred_bind(const Variant **p_args, int p_argcount, CallError &r_error) {
	if (p_argcount < 1) {
		r_error.error = CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		r_error.expected = 1;
		return Variant();
	}
	r_error.error = CallError::CALL_OK;
	MessageQueue::push_callp(Callable(this, p_args[0]->as_string_name()), p_args + 1, p_argcount - 1);
	return Variant();
}

// Metadata

void Object::set_meta(const StringName &p_name, const Variant &p_value) {
	if (p_value.is_nil()) {
		remove_meta(p_name);
		return;
	}
	if (!_metadata) {
		_metadata = new OrderedHashMap<StringName, Variant>;
	}
	_metadata->insert(p_name, p_value);
}

Variant Object::get_meta(const StringName &p_name, const Variant &p_default) const {
	const Variant *v = _metadata ? _metadata->getptr(p_name) : NULL;
	return v ? *v : p_default;
}

bool Object::has_meta(const StringName &p_name) const {
	return _metadata && _metadata->has(p_name);
}

void Object::remove_meta(const StringName &p_name) {
	if (_metadata) {
		_metadata->erase(p_name);
	}
}

Array Object::get_meta_list() const {
	Array a;
	if (_metadata) {
		for (int i = _metadata->first(); i != -1; i = _metadata->next(i)) {
			a.push_back(_metadata->key_at(i).str());
		}
	}
	return a;
}

// Signals

Object::SignalData *Object::_get_signal_data(const StringName &p_signal, bool p_create) {
	if (!_signals) {
		if (!p_create) {
			return NULL;
		}
		_signals = new OrderedHashMap<StringName, SignalData>;
	}
	SignalData *sd = _signals->getptr(p_signal);
	if (!sd && p_create) {
		_signals->insert(p_signal, SignalData());
		sd = _signals->getptr(p_signal);
	}
	return sd;
}

void Object::add_user_signal(const MethodInfo &p_signal) {
	ERR_FAIL_COND_MSG(p_signal.name.is_empty(), "Signal name can't be empty.");
	ERR_FAIL_COND_MSG(ClassDB::has_signal(get_class_name(), p_signal.name),
			"User signal's name conflicts with a built-in signal of '" + get_class() + "'.");
	SignalData *sd = _get_signal_data(p_signal.name, true);
	ERR_FAIL_COND_MSG(!sd->user.name.is_empty(), "Trying to add already existing signal '" + p_signal.name.str() + "'.");
	sd->user = p_signal;
}

void Object::_add_user_signal_bind(const String &p_name, const Array &p_arguments) {
	MethodInfo mi((StringName(p_name)));
	for (int i = 0; i < p_arguments.size(); i++) {
		Dictionary d = p_arguments[i].as_dictionary();
		mi.arguments.push_back(PropertyInfo((Variant::Type)d.get("type", 0).as_int(), d.get("name").as_string_name()));
	}
	add_user_signal(mi);
}

bool Object::has_user_signal(const StringName &p_signal) const {
	if (!_signals) {
		return false;
	}
	const SignalData *sd = _signals->getptr(p_signal);
	return sd && !sd->user.name.is_empty();
}

bool Object::has_signal(const StringName &p_signal) const {
	return ClassDB::has_signal(get_class_name(), p_signal) || has_user_signal(p_signal);
}

Array Object::get_signal_list() const {
	std::vector<MethodInfo> signals;
	ClassDB::get_signal_list(get_class_name(), &signals);
	Array a;
	for (size_t i = 0; i < signals.size(); i++) {
		a.push_back(signals[i].to_dict());
	}
	if (_signals) {
		for (int i = _signals->first(); i != -1; i = _signals->next(i)) {
			const SignalData &sd = _signals->value_at(i);
			if (!sd.user.name.is_empty()) {
				a.push_back(sd.user.to_dict());
			}
		}
	}
	return a;
}

Error Object::connect(const StringName &p_signal, const Callable &p_callable, uint32_t p_flags) {
	ERR_FAIL_COND_V_MSG(p_callable.is_null(), ERR_INVALID_PARAMETER,
			"Cannot connect to '" + get_class() + "." + p_signal.str() + "': the callable is null.");
	if (!has_signal(p_signal)) {
		ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER,
				"In Object of type '" + get_class() + "': Attempt to connect nonexistent signal '" + p_signal.str() +
						"' to callable '" + p_callable.to_string() + "'.");
	}
	SignalData *sd = _get_signal_data(p_signal, true);
	for (size_t i = 0; i < sd->slots.size(); i++) {
		if (sd->slots[i].callable == p_callable) {
			if (p_flags & CONNECT_REFERENCE_COUNTED) {
				sd->slots[i].reference_count++;
				return OK;
			}
			ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER,
					"Signal '" + p_signal.str() + "' is already connected to callable '" + p_callable.to_string() +
							"' in '" + get_class() + "'.");
		}
	}
	SignalData::Slot slot;
	slot.callable = p_callable;
	slot.flags = p_flags;
	slot.reference_count = 1;
	sd->slots.push_back(slot);
	return OK;
}

void Object::disconnect(const StringName &p_signal, const Callable &p_callable) {
	SignalData *sd = _get_signal_data(p_signal, false);
	if (sd) {
		for (size_t i = 0; i < sd->slots.size(); i++) {
			if (sd->slots[i].callable == p_callable) {
				if ((sd->slots[i].flags & CONNECT_REFERENCE_COUNTED) && --sd->slots[i].reference_count > 0) {
					return;
				}
				sd->slots.erase(sd->slots.begin() + i);
				return;
			}
		}
	}
	ERR_FAIL_MSG("Attempt to disconnect a nonexistent connection from '" + get_class() + "'. Signal: '" +
			p_signal.str() + "', callable: '" + p_callable.to_string() + "'.");
}

bool Object::is_connected(const StringName &p_signal, const Callable &p_callable) const {
	if (!_signals) {
		return false;
	}
	const SignalData *sd = _signals->getptr(p_signal);
	if (!sd) {
		return false;
	}
	for (size_t i = 0; i < sd->slots.size(); i++) {
		if (sd->slots[i].callable == p_callable) {
			return true;
		}
	}
	return false;
}

bool Object::has_connections(const StringName &p_signal) const {
	if (!_signals) {
		return false;
	}
	const SignalData *sd = _signals->getptr(p_signal);
	return sd && !sd->slots.empty();
}

void Object::get_signal_connection_list(const StringName &p_signal, std::vector<Connection> *p_list) const {
	if (!_signals) {
		return;
	}
	const SignalData *sd = _signals->getptr(p_signal);
	if (!sd) {
		return;
	}
	for (size_t i = 0; i < sd->slots.size(); i++) {
		Connection c;
		c.signal = Signal(this, p_signal);
		c.callable = sd->slots[i].callable;
		c.flags = sd->slots[i].flags;
		p_list->push_back(c);
	}
}

Array Object::get_signal_connection_list(const StringName &p_signal) const {
	std::vector<Connection> list;
	get_signal_connection_list(p_signal, &list);
	Array a;
	for (size_t i = 0; i < list.size(); i++) {
		a.push_back(list[i].to_dict());
	}
	return a;
}

Error Object::emit_signalp(const StringName &p_signal, const Variant **p_args, int p_argcount) {
	if (_block_signals) {
		return ERR_CANT_ACQUIRE_RESOURCE;
	}
	SignalData *sd = _get_signal_data(p_signal, false);
	if (!sd) {
		// No connections; an unknown signal is an error, as in Godot.
		ERR_FAIL_COND_V_MSG(!has_signal(p_signal), ERR_UNAVAILABLE,
				"Can't emit non-existing signal '" + p_signal.str() + "' on '" + get_class() + "'.");
		return OK;
	}
	// Connections made or broken by the handlers take effect on the next emit.
	std::vector<SignalData::Slot> slots = sd->slots;
	Ref<RefCounted> keep;
	if (_is_ref_counted) {
		keep = static_cast<RefCounted *>(this);
	}
	ObjectID self = _instance_id;
	Error result = OK;
	for (size_t i = 0; i < slots.size(); i++) {
		const SignalData::Slot &slot = slots[i];
		ObjectID target = slot.callable.get_object_id();
		if (target.is_valid() && !ObjectDB::get_instance(target)) {
			// The target was freed: drop the connection.
			if (ObjectDB::get_instance(self) == this) {
				SignalData *live = _get_signal_data(p_signal, false);
				for (size_t j = 0; live && j < live->slots.size(); j++) {
					if (live->slots[j].callable == slot.callable) {
						live->slots.erase(live->slots.begin() + j);
						break;
					}
				}
			}
			continue;
		}
		if (slot.flags & CONNECT_ONE_SHOT) {
			if (is_connected(p_signal, slot.callable)) {
				disconnect(p_signal, slot.callable);
			}
		}
		if (slot.flags & CONNECT_DEFERRED) {
			MessageQueue::push_callp(slot.callable, p_args, p_argcount);
			continue;
		}
		Variant ret;
		CallError err;
		slot.callable.callp(p_args, p_argcount, ret, err);
		if (err.error != CallError::CALL_OK) {
			ERR_PRINT("Error calling from signal '" + p_signal.str() + "' to callable: '" +
					slot.callable.to_string() + "': " +
					Variant::get_call_error_text(slot.callable.get_object(), slot.callable.get_method(), p_args,
							p_argcount, err));
			result = ERR_METHOD_NOT_FOUND;
		}
	}
	return result;
}

Error Object::emit_signal(const StringName &p_signal) {
	return emit_signalp(p_signal, NULL, 0);
}

Error Object::emit_signal(const StringName &p_signal, const Variant &p_arg1) {
	const Variant *args[1] = { &p_arg1 };
	return emit_signalp(p_signal, args, 1);
}

Error Object::emit_signal(const StringName &p_signal, const Variant &p_arg1, const Variant &p_arg2) {
	const Variant *args[2] = { &p_arg1, &p_arg2 };
	return emit_signalp(p_signal, args, 2);
}

Error Object::emit_signal(const StringName &p_signal, const Variant &p_arg1, const Variant &p_arg2,
		const Variant &p_arg3) {
	const Variant *args[3] = { &p_arg1, &p_arg2, &p_arg3 };
	return emit_signalp(p_signal, args, 3);
}

Error Object::emit_signal(const StringName &p_signal, const Variant &p_arg1, const Variant &p_arg2,
		const Variant &p_arg3, const Variant &p_arg4) {
	const Variant *args[4] = { &p_arg1, &p_arg2, &p_arg3, &p_arg4 };
	return emit_signalp(p_signal, args, 4);
}

Variant Object::_emit_signal_bind(const Variant **p_args, int p_argcount, CallError &r_error) {
	if (p_argcount < 1) {
		r_error.error = CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		r_error.expected = 1;
		return Variant();
	}
	if (!VariantCaster<StringName>::validate(*p_args[0])) {
		r_error.error = CallError::CALL_ERROR_INVALID_ARGUMENT;
		r_error.argument = 0;
		r_error.expected = Variant::STRING_NAME;
		return Variant();
	}
	r_error.error = CallError::CALL_OK;
	return (int)emit_signalp(p_args[0]->as_string_name(), p_args + 1, p_argcount - 1);
}

// Notifications

void Object::notification(int p_what, bool p_reversed) {
	// Order (reversed: the other way round): engine classes, the extension class, the script.
	if (p_reversed && _script_instance) {
		_script_instance->notification(p_what, p_reversed);
	}
	if (p_reversed && _extension) {
		_extension->notification(_extension_instance, p_what, p_reversed);
	}
	_notificationv(p_what, p_reversed);
	if (!p_reversed && _extension) {
		_extension->notification(_extension_instance, p_what, p_reversed);
	}
	if (!p_reversed && _script_instance) {
		_script_instance->notification(p_what, p_reversed);
	}
}

void Object::_set_extension(ObjectExtension *p_extension, void *p_instance) {
	_extension = p_extension;
	_extension_instance = p_instance;
}

void Object::_clear_extension() {
	if (!_extension) {
		return;
	}
	ObjectExtension *ext = _extension;
	void *instance = _extension_instance;
	_extension = NULL;
	_extension_instance = NULL;
	ext->free_instance(instance);
}

void Object::set_script_instance(ScriptInstance *p_instance) {
	if (_script_instance == p_instance) {
		return;
	}
	delete _script_instance;
	_script_instance = p_instance;
}

String Object::to_string() {
	if (_script_instance) {
		bool valid = false;
		String s = _script_instance->to_string(&valid);
		if (valid) {
			return s;
		}
	}
	if (_extension) {
		String s;
		if (_extension->to_string(_extension_instance, s)) {
			return s;
		}
	}
	return "<" + get_class() + "#" + uitos(_instance_id.get()) + ">";
}

void Object::_free_bind() {
	ERR_FAIL_COND_MSG(_is_ref_counted, "Can't free a RefCounted object.");
	if (!_free_later()) {
		memdelete(this);
	}
}

static bool object_is_instance_valid(const Variant &p_object) {
	return p_object.as_object() != NULL;
}

void Object::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_class"), &Object::get_class);
	ClassDB::bind_method(D_METHOD("is_class", "class"), &Object::is_class);
	ClassDB::bind_method(D_METHOD("set", "property", "value"), &Object::_set_bind);
	ClassDB::bind_method(D_METHOD("get", "property"), &Object::_get_bind);
	ClassDB::bind_method(D_METHOD("get_property_list"), &Object::_get_property_list_bind);
	ClassDB::bind_method(D_METHOD("get_method_list"), &Object::_get_method_list_bind);
	ClassDB::bind_method(D_METHOD("get_instance_id"), &Object::_get_instance_id_bind);
	ClassDB::bind_method(D_METHOD("has_method", "method"), &Object::has_method);
	ClassDB::bind_method(D_METHOD("get_method_argument_count", "method"), &Object::get_method_argument_count);
	ClassDB::bind_method(D_METHOD("callv", "method", "arg_array"), &Object::callv);
	ClassDB::bind_vararg_method("call", &Object::_call_bind);
	ClassDB::bind_vararg_method("call_deferred", &Object::_call_deferred_bind);
	ClassDB::bind_method(D_METHOD("set_meta", "name", "value"), &Object::set_meta);
	ClassDB::bind_method(D_METHOD("get_meta", "name", "default"), &Object::get_meta, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_meta", "name"), &Object::has_meta);
	ClassDB::bind_method(D_METHOD("remove_meta", "name"), &Object::remove_meta);
	ClassDB::bind_method(D_METHOD("get_meta_list"), &Object::get_meta_list);
	ClassDB::bind_method(D_METHOD("add_user_signal", "signal", "arguments"), &Object::_add_user_signal_bind,
			DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("has_signal", "signal"), &Object::has_signal);
	ClassDB::bind_method(D_METHOD("has_user_signal", "signal"), &Object::has_user_signal);
	ClassDB::bind_method(D_METHOD("get_signal_list"), &Object::get_signal_list);
	ClassDB::bind_vararg_method("emit_signal", &Object::_emit_signal_bind);
	ClassDB::bind_method(D_METHOD("connect", "signal", "callable", "flags"), &Object::_connect_bind, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("disconnect", "signal", "callable"), &Object::disconnect);
	ClassDB::bind_method(D_METHOD("is_connected", "signal", "callable"), &Object::is_connected);
	ClassDB::bind_method(D_METHOD("has_connections", "signal"), &Object::has_connections);
	ClassDB::bind_method(D_METHOD("get_signal_connection_list", "signal"),
			(Array(Object::*)(const StringName &) const) & Object::get_signal_connection_list);
	ClassDB::bind_method(D_METHOD("set_block_signals", "enable"), &Object::set_block_signals);
	ClassDB::bind_method(D_METHOD("is_blocking_signals"), &Object::is_blocking_signals);
	ClassDB::bind_method(D_METHOD("notification", "what", "reversed"), &Object::notification, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("to_string"), &Object::to_string);
	ClassDB::bind_method(D_METHOD("free"), &Object::_free_bind);
	ClassDB::bind_static_method("Object", D_METHOD("is_instance_valid", "instance"), &object_is_instance_valid);

	BIND_CONSTANT(NOTIFICATION_POSTINITIALIZE);
	BIND_CONSTANT(NOTIFICATION_PREDELETE);
	BIND_ENUM_CONSTANT(ConnectFlags, CONNECT_DEFERRED);
	BIND_ENUM_CONSTANT(ConnectFlags, CONNECT_PERSIST);
	BIND_ENUM_CONSTANT(ConnectFlags, CONNECT_ONE_SHOT);
	BIND_ENUM_CONSTANT(ConnectFlags, CONNECT_REFERENCE_COUNTED);
}
