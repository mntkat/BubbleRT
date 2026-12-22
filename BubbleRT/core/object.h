// object.h - Object, the base of every engine class, with Godot's reflection model:
// classes registered in ClassDB, methods called by name, properties, signals, metadata and
// notifications. Objects are created with memnew() and destroyed with memdelete().
//
//     class Player : public Object {
//         FZCLASS(Player, Object)
//         int health;
//     protected:
//         static void _bind_methods();
//         void _notification(int p_what);
//     public:
//         void set_health(int p_health);
//         int get_health() const;
//     };
//
//     void Player::_bind_methods() {
//         ClassDB::bind_method(D_METHOD("set_health", "health"), &Player::set_health);
//         ClassDB::bind_method(D_METHOD("get_health"), &Player::get_health);
//         ADD_PROPERTY(PropertyInfo(Variant::INT, "health"), "set_health", "get_health");
//         ADD_SIGNAL(MethodInfo("died"));
//     }
#ifndef FZ_OBJECT_H
#define FZ_OBJECT_H

#include "callable.h"
#include "dictionary.h"
#include "error_list.h"
#include "error_macros.h"
#include "hash_map.h"
#include "variant.h"

#include <vector>

enum PropertyHint {
	PROPERTY_HINT_NONE,
	PROPERTY_HINT_RANGE, // "min,max,step"
	PROPERTY_HINT_ENUM, // "A,B,C"
	PROPERTY_HINT_FLAGS,
	PROPERTY_HINT_FILE,
	PROPERTY_HINT_RESOURCE_TYPE,
	PROPERTY_HINT_MULTILINE_TEXT
};

enum PropertyUsageFlags {
	PROPERTY_USAGE_NONE = 0,
	PROPERTY_USAGE_STORAGE = 2,
	PROPERTY_USAGE_EDITOR = 4,
	PROPERTY_USAGE_DEFAULT = PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_EDITOR,
	PROPERTY_USAGE_NIL_IS_VARIANT = 131072
};

struct PropertyInfo {
	Variant::Type type;
	StringName name;
	StringName class_name; // For OBJECT properties.
	PropertyHint hint;
	String hint_string;
	uint32_t usage;

	PropertyInfo() :
			type(Variant::NIL), hint(PROPERTY_HINT_NONE), usage(PROPERTY_USAGE_DEFAULT) {}
	PropertyInfo(Variant::Type p_type, const StringName &p_name, PropertyHint p_hint = PROPERTY_HINT_NONE,
			const String &p_hint_string = String(), uint32_t p_usage = PROPERTY_USAGE_DEFAULT,
			const StringName &p_class_name = StringName()) :
			type(p_type),
			name(p_name),
			class_name(p_class_name),
			hint(p_hint),
			hint_string(p_hint_string),
			usage(p_usage) {}

	Dictionary to_dict() const;
};

enum MethodFlags {
	METHOD_FLAG_NORMAL = 1,
	METHOD_FLAG_CONST = 4,
	METHOD_FLAG_VIRTUAL = 8,
	METHOD_FLAG_VARARG = 16,
	METHOD_FLAG_STATIC = 32,
	METHOD_FLAGS_DEFAULT = METHOD_FLAG_NORMAL
};

struct MethodInfo {
	StringName name;
	PropertyInfo return_val;
	uint32_t flags;
	std::vector<PropertyInfo> arguments;
	std::vector<Variant> default_arguments;

	MethodInfo() :
			flags(METHOD_FLAGS_DEFAULT) {}
	explicit MethodInfo(const StringName &p_name) :
			name(p_name), flags(METHOD_FLAGS_DEFAULT) {}
	MethodInfo(const StringName &p_name, const PropertyInfo &p_arg1);
	MethodInfo(const StringName &p_name, const PropertyInfo &p_arg1, const PropertyInfo &p_arg2);
	MethodInfo(const StringName &p_name, const PropertyInfo &p_arg1, const PropertyInfo &p_arg2,
			const PropertyInfo &p_arg3);
	MethodInfo(const StringName &p_name, const PropertyInfo &p_arg1, const PropertyInfo &p_arg2,
			const PropertyInfo &p_arg3, const PropertyInfo &p_arg4);

	Dictionary to_dict() const;
};

// Lets a script language (Lua) extend an object: it is asked first for calls, properties and
// notifications. The object owns it and deletes it when the object is deleted.
class ScriptInstance {
public:
	virtual ~ScriptInstance() {}
	virtual Object *get_owner() = 0;
	virtual bool set(const StringName &p_name, const Variant &p_value) = 0;
	virtual bool get(const StringName &p_name, Variant &r_ret) const = 0;
	virtual void get_property_list(std::vector<PropertyInfo> *p_list) const {}
	virtual bool has_method(const StringName &p_method) const = 0;
	virtual Variant callp(const StringName &p_method, const Variant **p_args, int p_argcount,
			CallError &r_error) = 0;
	virtual void notification(int p_what, bool p_reversed) {}
	virtual String to_string(bool *r_valid) {
		*r_valid = false;
		return String();
	}
};

// A class registered at run time by a native extension (see extension/native_extension.h).
// Its objects are objects of its parent, an engine class, carrying the extension's own
// instance data: the object reports the extension class's name, and ClassDB finds the
// extension's methods, properties and signals under it.
class ObjectExtension {
public:
	StringName class_name;
	virtual ~ObjectExtension() {}
	// Makes the extension's data for a new object of the class.
	virtual void *create_instance(Object *p_object) = 0;
	virtual void free_instance(void *p_instance) = 0;
	virtual void notification(void *p_instance, int p_what, bool p_reversed) {}
	virtual bool to_string(void *p_instance, String &r_string) { return false; }
};

// Called by FZCLASS when a class is first used; defined in class_db.cpp.
void _classdb_add_class(const StringName &p_class, const StringName &p_inherits);
void _classdb_end_bind();

#define FZCLASS(m_class, m_inherits)                                                                              \
private:                                                                                                          \
	m_class(const m_class &);                                                                                     \
	m_class &operator=(const m_class &);                                                                          \
                                                                                                                  \
public:                                                                                                           \
	typedef m_class self_type;                                                                                    \
	typedef m_inherits super_type;                                                                                \
	static const StringName &get_class_static() {                                                                 \
		static StringName name(#m_class);                                                                         \
		return name;                                                                                              \
	}                                                                                                             \
	static const StringName &get_parent_class_static() { return m_inherits::get_class_static(); }                 \
	static void *get_class_ptr_static() {                                                                         \
		static int ptr;                                                                                           \
		return &ptr;                                                                                              \
	}                                                                                                             \
	virtual const StringName &_get_class_namev() const { return m_class::get_class_static(); }                    \
	virtual bool is_class_ptr(void *p_ptr) const {                                                                \
		return p_ptr == m_class::get_class_ptr_static() ? true : m_inherits::is_class_ptr(p_ptr);                 \
	}                                                                                                             \
	static void initialize_class() {                                                                              \
		static bool initialized = false;                                                                          \
		if (initialized) {                                                                                        \
			return;                                                                                               \
		}                                                                                                         \
		initialized = true;                                                                                       \
		m_inherits::initialize_class();                                                                           \
		_classdb_add_class(m_class::get_class_static(), m_inherits::get_class_static());                         \
		if (m_class::_get_bind_methods() != m_inherits::_get_bind_methods()) {                                    \
			m_class::_bind_methods();                                                                             \
		}                                                                                                         \
		_classdb_end_bind();                                                                                      \
	}                                                                                                             \
                                                                                                                  \
protected:                                                                                                        \
	virtual void _initialize_classv() { m_class::initialize_class(); }                                            \
	static Object::BindMethodsFunc _get_bind_methods() { return &m_class::_bind_methods; }                         \
	static Object::NotificationFunc _get_notification() {                                                         \
		return (Object::NotificationFunc) & m_class::_notification;                                               \
	}                                                                                                             \
	virtual void _notificationv(int p_what, bool p_reversed) {                                                    \
		if (!p_reversed) {                                                                                        \
			m_inherits::_notificationv(p_what, p_reversed);                                                       \
		}                                                                                                         \
		if (m_class::_get_notification() != m_inherits::_get_notification()) {                                    \
			m_class::_notification(p_what);                                                                       \
		}                                                                                                         \
		if (p_reversed) {                                                                                         \
			m_inherits::_notificationv(p_what, p_reversed);                                                       \
		}                                                                                                         \
	}                                                                                                             \
	static Object::SetFunc _get_set() {                                                                           \
		return (Object::SetFunc) & m_class::_set;                                                                 \
	}                                                                                                             \
	virtual bool _setv(const StringName &p_name, const Variant &p_value) {                                        \
		if (m_inherits::_setv(p_name, p_value)) {                                                                 \
			return true;                                                                                          \
		}                                                                                                         \
		if (m_class::_get_set() != m_inherits::_get_set()) {                                                      \
			return m_class::_set(p_name, p_value);                                                                \
		}                                                                                                         \
		return false;                                                                                             \
	}                                                                                                             \
	static Object::GetFunc _get_get() {                                                                           \
		return (Object::GetFunc) & m_class::_get;                                                                 \
	}                                                                                                             \
	virtual bool _getv(const StringName &p_name, Variant &r_ret) const {                                          \
		if (m_class::_get_get() != m_inherits::_get_get()) {                                                      \
			if (m_class::_get(p_name, r_ret)) {                                                                   \
				return true;                                                                                      \
			}                                                                                                     \
		}                                                                                                         \
		return m_inherits::_getv(p_name, r_ret);                                                                  \
	}                                                                                                             \
	static Object::PropertyListFunc _get_get_property_list() {                                                    \
		return (Object::PropertyListFunc) & m_class::_get_property_list;                                          \
	}                                                                                                             \
	virtual void _get_property_listv(std::vector<PropertyInfo> *p_list) const {                                   \
		m_inherits::_get_property_listv(p_list);                                                                  \
		_classdb_get_property_list(m_class::get_class_static(), p_list);                                          \
		if (m_class::_get_get_property_list() != m_inherits::_get_get_property_list()) {                          \
			m_class::_get_property_list(p_list);                                                                  \
		}                                                                                                         \
	}                                                                                                             \
                                                                                                                  \
private:

class Object {
public:
	enum {
		NOTIFICATION_POSTINITIALIZE = 0,
		NOTIFICATION_PREDELETE = 1
	};

	enum ConnectFlags {
		CONNECT_DEFERRED = 1,
		CONNECT_PERSIST = 2,
		CONNECT_ONE_SHOT = 4,
		CONNECT_REFERENCE_COUNTED = 8
	};

	struct Connection {
		Signal signal;
		Callable callable;
		uint32_t flags;
		Dictionary to_dict() const;
	};

private:
	struct SignalData {
		struct Slot {
			Callable callable;
			uint32_t flags;
			int reference_count;
		};
		MethodInfo user; // Set for signals added with add_user_signal().
		std::vector<Slot> slots;
	};

	ObjectID _instance_id;
	OrderedHashMap<StringName, SignalData> *_signals;
	OrderedHashMap<StringName, Variant> *_metadata;
	ScriptInstance *_script_instance;
	ObjectExtension *_extension;
	void *_extension_instance;
	bool _block_signals;
	bool _predelete_ok;

	friend class RefCounted;
	friend bool predelete_handler(Object *);
	friend void postinitialize_handler(Object *);

	bool _is_ref_counted;

	Object(const Object &);
	Object &operator=(const Object &);

	void _postinitialize();
	bool _predelete();
	SignalData *_get_signal_data(const StringName &p_signal, bool p_create);

protected:
	static void _bind_methods();
	void _notification(int p_what) {}
	bool _set(const StringName &p_name, const Variant &p_value) { return false; }
	bool _get(const StringName &p_name, Variant &r_ret) const { return false; }
	void _get_property_list(std::vector<PropertyInfo> *p_list) const {}

	virtual void _initialize_classv() { initialize_class(); }
	typedef void (*BindMethodsFunc)();
	typedef void (Object::*NotificationFunc)(int);
	typedef bool (Object::*SetFunc)(const StringName &, const Variant &);
	typedef bool (Object::*GetFunc)(const StringName &, Variant &) const;
	typedef void (Object::*PropertyListFunc)(std::vector<PropertyInfo> *) const;

	static BindMethodsFunc _get_bind_methods() { return &Object::_bind_methods; }
	static NotificationFunc _get_notification() { return &Object::_notification; }
	virtual void _notificationv(int p_what, bool p_reversed) {}
	static SetFunc _get_set() { return &Object::_set; }
	virtual bool _setv(const StringName &p_name, const Variant &p_value) { return false; }
	static GetFunc _get_get() { return &Object::_get; }
	virtual bool _getv(const StringName &p_name, Variant &r_ret) const { return false; }
	static PropertyListFunc _get_get_property_list() { return &Object::_get_property_list; }
	virtual void _get_property_listv(std::vector<PropertyInfo> *p_list) const {
		_classdb_get_property_list(get_class_static(), p_list);
	}
	static void _classdb_get_property_list(const StringName &p_class, std::vector<PropertyInfo> *p_list);

	// Bound as a vararg method: emit_signal(name, ...).
	Variant _emit_signal_bind(const Variant **p_args, int p_argcount, CallError &r_error);
	Variant _call_bind(const Variant **p_args, int p_argcount, CallError &r_error);
	Variant _call_deferred_bind(const Variant **p_args, int p_argcount, CallError &r_error);
	Array _get_property_list_bind() const { return get_property_list(); }
	Array _get_method_list_bind() const { return get_method_list(); }
	Error _connect_bind(const StringName &p_signal, const Callable &p_callable, int p_flags) {
		return connect(p_signal, p_callable, (uint32_t)p_flags);
	}
	void _add_user_signal_bind(const String &p_name, const Array &p_arguments);
	void _set_bind(const StringName &p_name, const Variant &p_value) { set(p_name, p_value); }
	Variant _get_bind(const StringName &p_name) const { return get(p_name); }
	uint64_t _get_instance_id_bind() const { return _instance_id.get(); }
	void _free_bind();

public:
	Object();
	virtual ~Object();

	// Class information.
	static const StringName &get_class_static() {
		static StringName name("Object");
		return name;
	}
	static const StringName &get_parent_class_static() {
		static StringName none;
		return none;
	}
	static void *get_class_ptr_static() {
		static int ptr;
		return &ptr;
	}
	static void initialize_class();
	virtual const StringName &_get_class_namev() const { return get_class_static(); }
	// The class's name: an extension class's, for an object made by a native extension.
	const StringName &get_class_name() const { return _extension ? _extension->class_name : _get_class_namev(); }
	// The engine class the object is made of, even for an extension class's object.
	const StringName &get_native_class_name() const { return _get_class_namev(); }
	virtual bool is_class_ptr(void *p_ptr) const { return p_ptr == get_class_ptr_static(); }
	String get_class() const { return get_class_name().str(); }
	bool is_class(const String &p_class) const;

	// Like dynamic_cast, without RTTI.
	template <class T>
	static T *cast_to(Object *p_object) {
		return p_object && p_object->is_class_ptr(T::get_class_ptr_static()) ? static_cast<T *>(p_object) : NULL;
	}
	template <class T>
	static const T *cast_to(const Object *p_object) {
		return p_object && p_object->is_class_ptr(T::get_class_ptr_static()) ? static_cast<const T *>(p_object) : NULL;
	}

	ObjectID get_instance_id() const { return _instance_id; }
	bool is_ref_counted() const { return _is_ref_counted; }

	// Properties. A name that is not a property but is a method or signal gets a Callable or
	// Signal, as in Godot.
	void set(const StringName &p_name, const Variant &p_value, bool *r_valid = NULL);
	Variant get(const StringName &p_name, bool *r_valid = NULL) const;
	void get_property_list(std::vector<PropertyInfo> *p_list) const;
	Array get_property_list() const; // Of dictionaries, as Godot's get_property_list().

	// Methods.
	bool has_method(const StringName &p_method) const;
	int get_method_argument_count(const StringName &p_method) const;
	Array get_method_list() const;
	Variant callp(const StringName &p_method, const Variant **p_args, int p_argcount, CallError &r_error);
	Variant callv(const StringName &p_method, const Array &p_args);
	Variant call(const StringName &p_method);
	Variant call(const StringName &p_method, const Variant &p_arg1);
	Variant call(const StringName &p_method, const Variant &p_arg1, const Variant &p_arg2);
	Variant call(const StringName &p_method, const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3);
	Variant call(const StringName &p_method, const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3,
			const Variant &p_arg4);
	Variant call(const StringName &p_method, const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3,
			const Variant &p_arg4, const Variant &p_arg5);
	// Queues the call for MessageQueue::flush().
	void call_deferredv(const StringName &p_method, const Array &p_args);

	// Metadata.
	void set_meta(const StringName &p_name, const Variant &p_value);
	Variant get_meta(const StringName &p_name, const Variant &p_default = Variant()) const;
	bool has_meta(const StringName &p_name) const;
	void remove_meta(const StringName &p_name);
	Array get_meta_list() const;

	// Signals.
	void add_user_signal(const MethodInfo &p_signal);
	bool has_signal(const StringName &p_signal) const;
	bool has_user_signal(const StringName &p_signal) const;
	Array get_signal_list() const;
	Error connect(const StringName &p_signal, const Callable &p_callable, uint32_t p_flags = 0);
	void disconnect(const StringName &p_signal, const Callable &p_callable);
	bool is_connected(const StringName &p_signal, const Callable &p_callable) const;
	bool has_connections(const StringName &p_signal) const;
	Array get_signal_connection_list(const StringName &p_signal) const;
	void get_signal_connection_list(const StringName &p_signal, std::vector<Connection> *p_list) const;
	Error emit_signalp(const StringName &p_signal, const Variant **p_args, int p_argcount);
	Error emit_signal(const StringName &p_signal);
	Error emit_signal(const StringName &p_signal, const Variant &p_arg1);
	Error emit_signal(const StringName &p_signal, const Variant &p_arg1, const Variant &p_arg2);
	Error emit_signal(const StringName &p_signal, const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3);
	Error emit_signal(const StringName &p_signal, const Variant &p_arg1, const Variant &p_arg2, const Variant &p_arg3,
			const Variant &p_arg4);
	void set_block_signals(bool p_block) { _block_signals = p_block; }
	bool is_blocking_signals() const { return _block_signals; }

	// Notifications go to every class in the hierarchy: base class first, or last when reversed.
	void notification(int p_what, bool p_reversed = false);

	// Set by ClassDB::instantiate() for an extension class's object.
	ObjectExtension *get_extension() const { return _extension; }
	void *get_extension_instance() const { return _extension_instance; }
	void _set_extension(ObjectExtension *p_extension, void *p_instance);
	// Frees the extension's data, and the object becomes a plain object of its engine class.
	void _clear_extension();

	void set_script_instance(ScriptInstance *p_instance);
	ScriptInstance *get_script_instance() const { return _script_instance; }

	// For free(): true if the object is in use and has arranged to be freed later instead.
	virtual bool _free_later() { return false; }
	virtual String to_string();
};

// Notifies NOTIFICATION_POSTINITIALIZE once the object is fully constructed.
void postinitialize_handler(Object *p_object);
inline void postinitialize_handler(void *) {}
// Notifies NOTIFICATION_PREDELETE; returns false if the object must not be deleted.
bool predelete_handler(Object *p_object);
inline bool predelete_handler(void *) { return true; }

template <class T>
T *_post_initialize(T *p_object) {
	postinitialize_handler(p_object);
	return p_object;
}

#define memnew(m_class) _post_initialize(new m_class)

template <class T>
void memdelete(T *p_object) {
	if (p_object && predelete_handler(p_object)) {
		delete p_object;
	}
}

class ObjectDB {
	friend class Object;
	static ObjectID add_instance(Object *p_object);
	static void remove_instance(ObjectID p_id);

public:
	static Object *get_instance(ObjectID p_id);
	template <class T>
	static T *get_instance(ObjectID p_id) {
		return Object::cast_to<T>(get_instance(p_id));
	}
	static int get_object_count();
	// Calls p_func for every live object.
	static void debug_objects(void (*p_func)(Object *, void *), void *p_userdata);
	// Reports objects that are still alive (leaks). Call at shutdown.
	static void cleanup();
};

#endif
