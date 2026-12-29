// class_db.h - ClassDB, the registry of classes, methods, properties, signals and constants.
#ifndef FZ_CLASS_DB_H
#define FZ_CLASS_DB_H

#include "method_bind.h"
#include "object.h"

#include <vector>

// D_METHOD("name", "arg1", ...): a method's name and its argument names.
struct MethodDefinition {
	StringName name;
	std::vector<StringName> args;

	MethodDefinition() {}
	MethodDefinition(const char *p_name) :
			name(p_name) {}
};

MethodDefinition D_METHOD(const char *p_name);
MethodDefinition D_METHOD(const char *p_name, const char *p_arg1);
MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2);
MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3);
MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3,
		const char *p_arg4);
MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3,
		const char *p_arg4, const char *p_arg5);
MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3,
		const char *p_arg4, const char *p_arg5, const char *p_arg6);
MethodDefinition D_METHOD(const char *p_name, const char *p_arg1, const char *p_arg2, const char *p_arg3,
		const char *p_arg4, const char *p_arg5, const char *p_arg6, const char *p_arg7);

#define DEFVAL(m_value) Variant(m_value)

class ClassDB {
public:
	typedef Object *(*CreationFunc)();

	struct PropertySetGet {
		StringName setter;
		StringName getter;
		MethodBind *_setptr;
		MethodBind *_getptr;
		Variant::Type type;
	};

	struct ClassInfo {
		StringName name;
		StringName inherits;
		ClassInfo *inherits_ptr;
		CreationFunc creation_func;
		bool disabled;
		OrderedHashMap<StringName, MethodBind *> method_map;
		OrderedHashMap<StringName, MethodInfo> signal_map;
		std::vector<PropertyInfo> property_list;
		OrderedHashMap<StringName, PropertySetGet> property_setget;
		OrderedHashMap<StringName, int64_t> constant_map;
		OrderedHashMap<StringName, StringName> constant_enum; // Constant -> its enum's name.
		// Set for a class registered by a native extension, which owns it.
		ObjectExtension *extension;
		bool abstract_extension;

		ClassInfo() :
				inherits_ptr(NULL), creation_func(NULL), disabled(false), extension(NULL), abstract_extension(false) {}
	};

private:
	static OrderedHashMap<StringName, ClassInfo *> &_classes();
	static ClassInfo *_get_class(const StringName &p_class);
	static StringName current_class; // The class whose _bind_methods() is running.

	static MethodBind *_bind_method(MethodBind *p_bind, const MethodDefinition &p_definition,
			const std::vector<Variant> &p_defaults);

	template <class T>
	static Object *_create() {
		return memnew(T);
	}

public:
	// Registers T (and its ancestors) so it can be created by name.
	template <class T>
	static void register_class() {
		T::initialize_class();
		ClassInfo *ci = _get_class(T::get_class_static());
		CRASH_COND(!ci);
		ci->creation_func = &_create<T>;
	}
	// Registers T, which cannot be created by name.
	template <class T>
	static void register_abstract_class() {
		T::initialize_class();
	}

	static void _add_class(const StringName &p_class, const StringName &p_inherits);

	// Classes of native extensions. An extension class's parent is an engine class (not
	// another extension class); its objects are created as the nearest instantiable engine
	// ancestor, then given the extension's instance data.
	static Error register_extension_class(const StringName &p_class, const StringName &p_parent, ObjectExtension *p_extension,
			bool p_abstract);
	// Removes the class with its methods, properties, signals and constants. Fails while other
	// classes inherit from it.
	static Error unregister_extension_class(const StringName &p_class);
	static bool is_extension_class(const StringName &p_class);
	// Adds a method made outside _bind_methods() (an extension's) to its instance class.
	static MethodBind *bind_method_custom(MethodBind *p_bind, const MethodDefinition &p_definition,
			const std::vector<Variant> &p_defaults);

	// Classes.
	static bool class_exists(const StringName &p_class);
	static StringName get_parent_class(const StringName &p_class);
	static bool is_parent_class(const StringName &p_class, const StringName &p_inherits);
	static void get_class_list(std::vector<StringName> *p_classes);
	static void get_inheriters_from_class(const StringName &p_class, std::vector<StringName> *p_classes);
	static bool can_instantiate(const StringName &p_class);
	static Object *instantiate(const StringName &p_class);
	static void set_class_enabled(const StringName &p_class, bool p_enable);
	static bool is_class_enabled(const StringName &p_class);

	// Methods. Up to seven arguments; the last ones may have defaults (DEFVAL).
	template <class M>
	static MethodBind *bind_method(const MethodDefinition &p_def, M p_method) {
		return _bind_method(create_method_bind(p_method), p_def, std::vector<Variant>());
	}
	template <class M>
	static MethodBind *bind_method(const MethodDefinition &p_def, M p_method, const Variant &p_def1) {
		std::vector<Variant> defaults;
		defaults.push_back(p_def1);
		return _bind_method(create_method_bind(p_method), p_def, defaults);
	}
	template <class M>
	static MethodBind *bind_method(const MethodDefinition &p_def, M p_method, const Variant &p_def1,
			const Variant &p_def2) {
		std::vector<Variant> defaults;
		defaults.push_back(p_def1);
		defaults.push_back(p_def2);
		return _bind_method(create_method_bind(p_method), p_def, defaults);
	}
	template <class M>
	static MethodBind *bind_method(const MethodDefinition &p_def, M p_method, const Variant &p_def1,
			const Variant &p_def2, const Variant &p_def3) {
		std::vector<Variant> defaults;
		defaults.push_back(p_def1);
		defaults.push_back(p_def2);
		defaults.push_back(p_def3);
		return _bind_method(create_method_bind(p_method), p_def, defaults);
	}
	template <class M>
	static MethodBind *bind_method(const MethodDefinition &p_def, M p_method, const Variant &p_def1,
			const Variant &p_def2, const Variant &p_def3, const Variant &p_def4) {
		std::vector<Variant> defaults;
		defaults.push_back(p_def1);
		defaults.push_back(p_def2);
		defaults.push_back(p_def3);
		defaults.push_back(p_def4);
		return _bind_method(create_method_bind(p_method), p_def, defaults);
	}
	template <class M>
	static MethodBind *bind_static_method(const StringName &p_class, const MethodDefinition &p_def, M p_method) {
		MethodBind *bind = create_static_method_bind(p_method);
		bind->set_instance_class(p_class);
		return _bind_method(bind, p_def, std::vector<Variant>());
	}
	template <class M>
	static MethodBind *bind_static_method(const StringName &p_class, const MethodDefinition &p_def, M p_method,
			const Variant &p_def1) {
		MethodBind *bind = create_static_method_bind(p_method);
		bind->set_instance_class(p_class);
		std::vector<Variant> defaults;
		defaults.push_back(p_def1);
		return _bind_method(bind, p_def, defaults);
	}
	// p_method: Variant T::m(const Variant **p_args, int p_argcount, CallError &r_error).
	template <class T>
	static MethodBind *bind_vararg_method(const StringName &p_name,
			Variant (T::*p_method)(const Variant **, int, CallError &)) {
		MethodBind *bind = new MethodBindVarArg<T>(p_method);
		bind->set_instance_class(T::get_class_static());
		return _bind_method(bind, MethodDefinition(p_name.c_str()), std::vector<Variant>());
	}

	static MethodBind *get_method(const StringName &p_class, const StringName &p_method);
	static bool has_method(const StringName &p_class, const StringName &p_method, bool p_no_inheritance = false);
	static void get_method_list(const StringName &p_class, std::vector<MethodInfo> *p_methods,
			bool p_no_inheritance = false);
	static Variant class_call_static(const StringName &p_class, const StringName &p_method, const Variant **p_args,
			int p_argcount, CallError &r_error);

	// Signals.
	static void add_signal(const StringName &p_class, const MethodInfo &p_signal);
	static bool has_signal(const StringName &p_class, const StringName &p_signal, bool p_no_inheritance = false);
	static bool get_signal(const StringName &p_class, const StringName &p_signal, MethodInfo *r_signal);
	static void get_signal_list(const StringName &p_class, std::vector<MethodInfo> *p_signals,
			bool p_no_inheritance = false);

	// Properties, read and written through their getter and setter methods.
	static void add_property(const StringName &p_class, const PropertyInfo &p_info, const StringName &p_setter,
			const StringName &p_getter);
	static bool set_property(Object *p_object, const StringName &p_property, const Variant &p_value,
			bool *r_valid = NULL);
	static bool get_property(Object *p_object, const StringName &p_property, Variant &r_value);
	static bool has_property(const StringName &p_class, const StringName &p_property, bool p_no_inheritance = false);
	static void get_property_list(const StringName &p_class, std::vector<PropertyInfo> *p_list,
			bool p_no_inheritance = false);

	// Integer constants, optionally grouped in an enum.
	static void bind_integer_constant(const StringName &p_class, const StringName &p_enum, const StringName &p_name,
			int64_t p_value);
	static int64_t get_integer_constant(const StringName &p_class, const StringName &p_name, bool *r_valid = NULL);
	static void get_integer_constant_list(const StringName &p_class, std::vector<StringName> *p_constants,
			bool p_no_inheritance = false);

	static StringName get_current_class() { return current_class; }
	static void _set_current_class(const StringName &p_class) { current_class = p_class; }

	static void cleanup();
};

#define ADD_SIGNAL(m_signal) ClassDB::add_signal(get_class_static(), m_signal)
#define ADD_PROPERTY(m_info, m_setter, m_getter) ClassDB::add_property(get_class_static(), m_info, m_setter, m_getter)
#define BIND_CONSTANT(m_constant) \
	ClassDB::bind_integer_constant(get_class_static(), StringName(), #m_constant, m_constant)
#define BIND_ENUM_CONSTANT(m_enum, m_constant) \
	ClassDB::bind_integer_constant(get_class_static(), #m_enum, #m_constant, m_constant)

#endif
