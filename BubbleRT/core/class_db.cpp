#include "class_db.h"

#include "ref_counted.h"

// D_METHOD

MethodDefinition D_METHOD(const char *p_name) {
	return MethodDefinition(p_name);
}

MethodDefinition D_METHOD(const char *p_name, const char *p_arg1) {
	MethodDefinition md(p_name);
	md.args.push_back(p_arg1);
	return md;
}

MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2) {
	MethodDefinition md = D_METHOD(p_name, p_arg1);
	md.args.push_back(p_arg2);
	return md;
}

MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3) {
	MethodDefinition md = D_METHOD(p_name, p_arg1, p_arg2);
	md.args.push_back(p_arg3);
	return md;
}

MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3,
		const char *p_arg4) {
	MethodDefinition md = D_METHOD(p_name, p_arg1, p_arg2, p_arg3);
	md.args.push_back(p_arg4);
	return md;
}

MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3,
		const char *p_arg4, const char *p_arg5) {
	MethodDefinition md = D_METHOD(p_name, p_arg1, p_arg2, p_arg3, p_arg4);
	md.args.push_back(p_arg5);
	return md;
}

MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3,
		const char *p_arg4, const char *p_arg5, const char *p_arg6) {
	MethodDefinition md = D_METHOD(p_name, p_arg1, p_arg2, p_arg3, p_arg4, p_arg5);
	md.args.push_back(p_arg6);
	return md;
}

MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3,
		const char *p_arg4, const char *p_arg5, const char *p_arg6, const char *p_arg7) {
	MethodDefinition md = D_METHOD(p_name, p_arg1, p_arg2, p_arg3, p_arg4, p_arg5, p_arg6);
	md.args.push_back(p_arg7);
	return md;
}

// Registration

StringName ClassDB::current_class;

OrderedHashMap<StringName, ClassDB::ClassInfo *> &ClassDB::_classes() {
	static OrderedHashMap<StringName, ClassInfo *> classes;
	return classes;
}

ClassDB::ClassInfo *ClassDB::_get_class(const StringName &p_class) {
	ClassInfo **ci = _classes().getptr(p_class);
	return ci ? *ci : NULL;
}

void _classdb_add_class(const StringName &p_class, const StringName &p_inherits) {
	ClassDB::_add_class(p_class, p_inherits);
	ClassDB::_set_current_class(p_class);
}

void _classdb_end_bind() {
	ClassDB::_set_current_class(StringName());
}

void ClassDB::_add_class(const StringName &p_class, const StringName &p_inherits) {
	if (_classes().has(p_class)) {
		return;
	}
	ClassInfo *ci = new ClassInfo;
	ci->name = p_class;
	ci->inherits = p_inherits;
	ci->inherits_ptr = p_inherits.is_empty() ? NULL : _get_class(p_inherits);
	CRASH_COND(!p_inherits.is_empty() && !ci->inherits_ptr);
	_classes().insert(p_class, ci);
}

bool ClassDB::class_exists(const StringName &p_class) {
	return _classes().has(p_class);
}

StringName ClassDB::get_parent_class(const StringName &p_class) {
	ClassInfo *ci = _get_class(p_class);
	return ci ? ci->inherits : StringName();
}

bool ClassDB::is_parent_class(const StringName &p_class, const StringName &p_inherits) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		if (ci->name == p_inherits) {
			return true;
		}
	}
	return false;
}

void ClassDB::get_class_list(std::vector<StringName> *p_classes) {
	_classes().get_key_list(p_classes);
}

void ClassDB::get_inheriters_from_class(const StringName &p_class, std::vector<StringName> *p_classes) {
	OrderedHashMap<StringName, ClassInfo *> &classes = _classes();
	for (int i = classes.first(); i != -1; i = classes.next(i)) {
		if (classes.key_at(i) != p_class && is_parent_class(classes.key_at(i), p_class)) {
			p_classes->push_back(classes.key_at(i));
		}
	}
}

// The engine class an extension class's objects are made as: its nearest instantiable ancestor.
static ClassDB::ClassInfo *_native_base(ClassDB::ClassInfo *p_ci) {
	for (ClassDB::ClassInfo *ci = p_ci->inherits_ptr; ci; ci = ci->inherits_ptr) {
		if (!ci->extension && ci->creation_func) {
			return ci;
		}
	}
	return NULL;
}

bool ClassDB::can_instantiate(const StringName &p_class) {
	ClassInfo *ci = _get_class(p_class);
	if (ci && ci->extension) {
		return !ci->disabled && !ci->abstract_extension && _native_base(ci);
	}
	return ci && ci->creation_func && !ci->disabled;
}

Object *ClassDB::instantiate(const StringName &p_class) {
	ClassInfo *ci = _get_class(p_class);
	ERR_FAIL_COND_V_MSG(!ci, NULL, "Class '" + p_class.str() + "' doesn't exist.");
	ERR_FAIL_COND_V_MSG(ci->disabled, NULL, "Class '" + p_class.str() + "' is disabled.");
	if (ci->extension) {
		ERR_FAIL_COND_V_MSG(ci->abstract_extension, NULL, "Class '" + p_class.str() + "' is abstract.");
		ClassInfo *base = _native_base(ci);
		ERR_FAIL_COND_V_MSG(!base, NULL, "Class '" + p_class.str() + "' has no engine class to be made as.");
		Object *obj = base->creation_func();
		void *instance = ci->extension->create_instance(obj);
		obj->_set_extension(ci->extension, instance);
		return obj;
	}
	ERR_FAIL_COND_V_MSG(!ci->creation_func, NULL, "Class '" + p_class.str() + "' can't be instantiated.");
	return ci->creation_func();
}

Error ClassDB::register_extension_class(const StringName &p_class, const StringName &p_parent, ObjectExtension *p_extension,
		bool p_abstract) {
	ERR_FAIL_COND_V_MSG(p_class.is_empty(), ERR_INVALID_PARAMETER, "An extension class needs a name.");
	ERR_FAIL_COND_V_MSG(_classes().has(p_class), ERR_ALREADY_EXISTS, "Class '" + p_class.str() + "' already exists.");
	ClassInfo *parent = _get_class(p_parent);
	ERR_FAIL_COND_V_MSG(!parent, ERR_INVALID_PARAMETER,
			"Parent class '" + p_parent.str() + "' of extension class '" + p_class.str() + "' doesn't exist.");
	ERR_FAIL_COND_V_MSG(parent->extension, ERR_INVALID_PARAMETER,
			"Extension class '" + p_class.str() + "' must extend an engine class, not the extension class '" + p_parent.str() + "'.");
	_add_class(p_class, p_parent);
	ClassInfo *ci = _get_class(p_class);
	ci->extension = p_extension;
	ci->abstract_extension = p_abstract;
	p_extension->class_name = p_class;
	return OK;
}

Error ClassDB::unregister_extension_class(const StringName &p_class) {
	ClassInfo *ci = _get_class(p_class);
	ERR_FAIL_COND_V_MSG(!ci || !ci->extension, ERR_INVALID_PARAMETER, "'" + p_class.str() + "' is not an extension class.");
	OrderedHashMap<StringName, ClassInfo *> &classes = _classes();
	for (int i = classes.first(); i != -1; i = classes.next(i)) {
		ERR_FAIL_COND_V_MSG(classes.value_at(i)->inherits_ptr == ci, ERR_BUSY,
				"Can't unregister '" + p_class.str() + "': class '" + classes.key_at(i).str() + "' inherits from it.");
	}
	for (int j = ci->method_map.first(); j != -1; j = ci->method_map.next(j)) {
		delete ci->method_map.value_at(j);
	}
	classes.erase(p_class);
	delete ci;
	return OK;
}

bool ClassDB::is_extension_class(const StringName &p_class) {
	ClassInfo *ci = _get_class(p_class);
	return ci && ci->extension;
}

MethodBind *ClassDB::bind_method_custom(MethodBind *p_bind, const MethodDefinition &p_definition,
		const std::vector<Variant> &p_defaults) {
	StringName saved = current_class;
	current_class = StringName();
	MethodBind *mb = _bind_method(p_bind, p_definition, p_defaults);
	current_class = saved;
	return mb;
}

void ClassDB::set_class_enabled(const StringName &p_class, bool p_enable) {
	ClassInfo *ci = _get_class(p_class);
	ERR_FAIL_NULL(ci);
	ci->disabled = !p_enable;
}

bool ClassDB::is_class_enabled(const StringName &p_class) {
	ClassInfo *ci = _get_class(p_class);
	return ci && !ci->disabled;
}

// Methods

MethodBind *ClassDB::_bind_method(MethodBind *p_bind, const MethodDefinition &p_definition,
		const std::vector<Variant> &p_defaults) {
	StringName cls = p_bind->is_static() ? p_bind->get_instance_class() : current_class;
	if (cls.is_empty()) {
		cls = p_bind->get_instance_class();
	}
	ClassInfo *ci = _get_class(cls);
	if (!ci) {
		delete p_bind;
		ERR_FAIL_V_MSG(NULL, "Binding method '" + p_definition.name.str() + "' to unknown class '" + cls.str() + "'.");
	}
	if (ci->method_map.has(p_definition.name)) {
		delete p_bind;
		ERR_FAIL_V_MSG(NULL, "Method already bound: " + cls.str() + "::" + p_definition.name.str() + ".");
	}
	if (!p_bind->is_vararg() && (int)p_definition.args.size() > p_bind->get_argument_count()) {
		delete p_bind;
		ERR_FAIL_V_MSG(NULL, "Method " + cls.str() + "::" + p_definition.name.str() +
						"'s definition names more arguments than the method has.");
	}
	if ((int)p_defaults.size() > p_bind->get_argument_count() && !p_bind->is_vararg()) {
		delete p_bind;
		ERR_FAIL_V_MSG(NULL, "Method " + cls.str() + "::" + p_definition.name.str() + " has too many default values.");
	}
	p_bind->set_name(p_definition.name);
	p_bind->set_instance_class(cls);
	p_bind->set_argument_names(p_definition.args);
	p_bind->set_default_arguments(p_defaults);
	ci->method_map.insert(p_definition.name, p_bind);
	return p_bind;
}

MethodBind *ClassDB::get_method(const StringName &p_class, const StringName &p_method) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		MethodBind **mb = ci->method_map.getptr(p_method);
		if (mb) {
			return *mb;
		}
	}
	return NULL;
}

bool ClassDB::has_method(const StringName &p_class, const StringName &p_method, bool p_no_inheritance) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		if (ci->method_map.has(p_method)) {
			return true;
		}
		if (p_no_inheritance) {
			break;
		}
	}
	return false;
}

void ClassDB::get_method_list(const StringName &p_class, std::vector<MethodInfo> *p_methods,
		bool p_no_inheritance) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		for (int i = ci->method_map.first(); i != -1; i = ci->method_map.next(i)) {
			p_methods->push_back(ci->method_map.value_at(i)->get_method_info());
		}
		if (p_no_inheritance) {
			break;
		}
	}
}

Variant ClassDB::class_call_static(const StringName &p_class, const StringName &p_method, const Variant **p_args,
		int p_argcount, CallError &r_error) {
	MethodBind *mb = get_method(p_class, p_method);
	if (!mb || !mb->is_static()) {
		r_error.error = CallError::CALL_ERROR_INVALID_METHOD;
		return Variant();
	}
	return mb->call(NULL, p_args, p_argcount, r_error);
}

// Signals

void ClassDB::add_signal(const StringName &p_class, const MethodInfo &p_signal) {
	ClassInfo *ci = _get_class(p_class);
	ERR_FAIL_NULL(ci);
	ERR_FAIL_COND_MSG(has_signal(p_class, p_signal.name),
			"Class '" + p_class.str() + "' already has a signal named '" + p_signal.name.str() + "'.");
	ci->signal_map.insert(p_signal.name, p_signal);
}

bool ClassDB::has_signal(const StringName &p_class, const StringName &p_signal, bool p_no_inheritance) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		if (ci->signal_map.has(p_signal)) {
			return true;
		}
		if (p_no_inheritance) {
			break;
		}
	}
	return false;
}

bool ClassDB::get_signal(const StringName &p_class, const StringName &p_signal, MethodInfo *r_signal) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		MethodInfo *mi = ci->signal_map.getptr(p_signal);
		if (mi) {
			if (r_signal) {
				*r_signal = *mi;
			}
			return true;
		}
	}
	return false;
}

void ClassDB::get_signal_list(const StringName &p_class, std::vector<MethodInfo> *p_signals, bool p_no_inheritance) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		for (int i = ci->signal_map.first(); i != -1; i = ci->signal_map.next(i)) {
			p_signals->push_back(ci->signal_map.value_at(i));
		}
		if (p_no_inheritance) {
			break;
		}
	}
}

// Properties

void ClassDB::add_property(const StringName &p_class, const PropertyInfo &p_info, const StringName &p_setter,
		const StringName &p_getter) {
	ClassInfo *ci = _get_class(p_class);
	ERR_FAIL_NULL(ci);
	MethodBind *setter = NULL;
	if (!p_setter.is_empty()) {
		setter = get_method(p_class, p_setter);
		ERR_FAIL_COND_MSG(!setter, "Invalid setter '" + p_class.str() + "::" + p_setter.str() + "' for property '" +
						p_info.name.str() + "'.");
	}
	MethodBind *getter = NULL;
	if (!p_getter.is_empty()) {
		getter = get_method(p_class, p_getter);
		ERR_FAIL_COND_MSG(!getter, "Invalid getter '" + p_class.str() + "::" + p_getter.str() + "' for property '" +
						p_info.name.str() + "'.");
	}
	ERR_FAIL_COND_MSG(ci->property_setget.has(p_info.name),
			"Property '" + p_class.str() + "::" + p_info.name.str() + "' already exists.");
	ci->property_list.push_back(p_info);
	PropertySetGet psg;
	psg.setter = p_setter;
	psg.getter = p_getter;
	psg._setptr = setter;
	psg._getptr = getter;
	psg.type = p_info.type;
	ci->property_setget.insert(p_info.name, psg);
}

bool ClassDB::set_property(Object *p_object, const StringName &p_property, const Variant &p_value, bool *r_valid) {
	for (ClassInfo *ci = _get_class(p_object->get_class_name()); ci; ci = ci->inherits_ptr) {
		const PropertySetGet *psg = ci->property_setget.getptr(p_property);
		if (!psg) {
			continue;
		}
		if (!psg->_setptr) {
			if (r_valid) {
				*r_valid = false; // Read-only.
			}
			return true;
		}
		const Variant *args[1] = { &p_value };
		CallError err;
		psg->_setptr->call(p_object, args, 1, err);
		if (err.error != CallError::CALL_OK) {
			ERR_PRINT("Error setting property '" + p_property.str() + "': " +
					Variant::get_call_error_text(p_object, psg->setter, args, 1, err));
		}
		if (r_valid) {
			*r_valid = err.error == CallError::CALL_OK;
		}
		return true;
	}
	return false;
}

bool ClassDB::get_property(Object *p_object, const StringName &p_property, Variant &r_value) {
	for (ClassInfo *ci = _get_class(p_object->get_class_name()); ci; ci = ci->inherits_ptr) {
		const PropertySetGet *psg = ci->property_setget.getptr(p_property);
		if (!psg) {
			continue;
		}
		if (!psg->_getptr) {
			return false; // Write-only.
		}
		CallError err;
		r_value = psg->_getptr->call(p_object, NULL, 0, err);
		return err.error == CallError::CALL_OK;
	}
	// An integer constant reads as a property too.
	bool valid = false;
	int64_t c = get_integer_constant(p_object->get_class_name(), p_property, &valid);
	if (valid) {
		r_value = c;
		return true;
	}
	return false;
}

bool ClassDB::has_property(const StringName &p_class, const StringName &p_property, bool p_no_inheritance) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		if (ci->property_setget.has(p_property)) {
			return true;
		}
		if (p_no_inheritance) {
			break;
		}
	}
	return false;
}

void ClassDB::get_property_list(const StringName &p_class, std::vector<PropertyInfo> *p_list, bool p_no_inheritance) {
	// Base classes first, as Godot lists them.
	std::vector<ClassInfo *> chain;
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		chain.push_back(ci);
		if (p_no_inheritance) {
			break;
		}
	}
	for (size_t i = chain.size(); i > 0; i--) {
		const std::vector<PropertyInfo> &props = chain[i - 1]->property_list;
		p_list->insert(p_list->end(), props.begin(), props.end());
	}
}

// Constants

void ClassDB::bind_integer_constant(const StringName &p_class, const StringName &p_enum, const StringName &p_name,
		int64_t p_value) {
	ClassInfo *ci = _get_class(p_class);
	ERR_FAIL_NULL(ci);
	ERR_FAIL_COND_MSG(ci->constant_map.has(p_name), "Constant already bound: " + p_name.str() + ".");
	ci->constant_map.insert(p_name, p_value);
	if (!p_enum.is_empty()) {
		ci->constant_enum.insert(p_name, p_enum);
	}
}

int64_t ClassDB::get_integer_constant(const StringName &p_class, const StringName &p_name, bool *r_valid) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		const int64_t *v = ci->constant_map.getptr(p_name);
		if (v) {
			if (r_valid) {
				*r_valid = true;
			}
			return *v;
		}
	}
	if (r_valid) {
		*r_valid = false;
	}
	return 0;
}

void ClassDB::get_integer_constant_list(const StringName &p_class, std::vector<StringName> *p_constants,
		bool p_no_inheritance) {
	for (ClassInfo *ci = _get_class(p_class); ci; ci = ci->inherits_ptr) {
		ci->constant_map.get_key_list(p_constants);
		if (p_no_inheritance) {
			break;
		}
	}
}

void ClassDB::cleanup() {
	OrderedHashMap<StringName, ClassInfo *> &classes = _classes();
	for (int i = classes.first(); i != -1; i = classes.next(i)) {
		ClassInfo *ci = classes.value_at(i);
		for (int j = ci->method_map.first(); j != -1; j = ci->method_map.next(j)) {
			delete ci->method_map.value_at(j);
		}
		delete ci;
	}
	classes.clear();
	current_class = StringName();
}
