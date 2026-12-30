#include "variant.h"

#include "callable.h"
#include "dictionary.h"
#include "object.h"
#include "ref_counted.h"
#include "string_utils.h"

#include <new>

FZ_STATIC_ASSERT(sizeof(Array) <= 16, array_fits);
FZ_STATIC_ASSERT(sizeof(Dictionary) <= 16, dictionary_fits);
FZ_STATIC_ASSERT(sizeof(Callable) <= 16, callable_fits);
FZ_STATIC_ASSERT(sizeof(Signal) <= 16, signal_fits);
FZ_STATIC_ASSERT(sizeof(StringName) <= 16, string_name_fits);

static const int MAX_RECURSION = 100;

// Construction and destruction

Variant &Variant::operator=(const Variant &p_other) {
	if (this != &p_other) {
		// Copy first: p_other may live inside this variant (an array item, say).
		Variant tmp(p_other);
		clear();
		_copy(tmp);
	}
	return *this;
}

void Variant::clear() {
	if (type != NIL) {
		_clear_internal();
	}
}

void Variant::_clear_internal() {
	switch (type) {
		case STRING:
			delete _data._string;
			break;
		case STRING_NAME:
			_ptr<StringName>()->~StringName();
			break;
		case OBJECT:
			if (_data._obj.obj) {
				// A reference counted object is kept alive by its variants. Others may be freed already.
				Object *obj = as_object();
				if (obj && obj->is_ref_counted()) {
					RefCounted *rc = static_cast<RefCounted *>(obj);
					if (rc->unreference()) {
						type = NIL; // In case the destructor looks at this variant.
						memdelete(rc);
					}
				}
			}
			break;
		case ARRAY:
			_ptr<Array>()->~Array();
			break;
		case DICTIONARY:
			_ptr<Dictionary>()->~Dictionary();
			break;
		case CALLABLE:
			_ptr<Callable>()->~Callable();
			break;
		case SIGNAL:
			_ptr<Signal>()->~Signal();
			break;
		default:
			break;
	}
	type = NIL;
}

void Variant::_copy(const Variant &p_other) {
	type = p_other.type;
	switch (p_other.type) {
		case NIL:
			break;
		case BOOL:
			_data._bool = p_other._data._bool;
			break;
		case INT:
			_data._int = p_other._data._int;
			break;
		case FLOAT:
			_data._float = p_other._data._float;
			break;
		case STRING:
			_data._string = new String(*p_other._data._string);
			break;
		case VECTOR2:
			new (_data._mem) Vector2(*p_other._ptr<Vector2>());
			break;
		case VECTOR2I:
			new (_data._mem) Vector2i(*p_other._ptr<Vector2i>());
			break;
		case RECT2:
			new (_data._mem) Rect2(*p_other._ptr<Rect2>());
			break;
		case RECT2I:
			new (_data._mem) Rect2i(*p_other._ptr<Rect2i>());
			break;
		case COLOR:
			new (_data._mem) Color(*p_other._ptr<Color>());
			break;
		case STRING_NAME:
			new (_data._mem) StringName(*p_other._ptr<StringName>());
			break;
		case OBJECT:
			type = NIL;
			_set_object(p_other.as_object());
			if (!_data._obj.obj && p_other._data._obj.id != 0) {
				// Keep the id of a freed object, so the copy also reads as freed.
				_data._obj.id = p_other._data._obj.id;
			}
			break;
		case ARRAY:
			new (_data._mem) Array(*p_other._ptr<Array>());
			break;
		case DICTIONARY:
			new (_data._mem) Dictionary(*p_other._ptr<Dictionary>());
			break;
		case CALLABLE:
			new (_data._mem) Callable(*p_other._ptr<Callable>());
			break;
		case SIGNAL:
			new (_data._mem) Signal(*p_other._ptr<Signal>());
			break;
		default:
			type = NIL;
			break;
	}
}

void Variant::_set_object(const Object *p_object) {
	type = OBJECT;
	_data._obj.obj = NULL;
	_data._obj.id = 0;
	Object *obj = const_cast<Object *>(p_object);
	if (!obj) {
		return;
	}
	if (obj->is_ref_counted()) {
		RefCounted *rc = static_cast<RefCounted *>(obj);
		if (!rc->init_ref()) {
			return; // Being deleted.
		}
	}
	_data._obj.obj = obj;
	_data._obj.id = obj->get_instance_id().get();
}

Variant::Variant(bool p_bool) :
		type(BOOL) { _data._bool = p_bool; }
Variant::Variant(int p_int) :
		type(INT) { _data._int = p_int; }
Variant::Variant(unsigned int p_int) :
		type(INT) { _data._int = p_int; }
Variant::Variant(int64_t p_int) :
		type(INT) { _data._int = p_int; }
Variant::Variant(uint64_t p_int) :
		type(INT) { _data._int = (int64_t)p_int; }
#if defined(_MSC_VER) || defined(__APPLE__) || defined(__3DS__)
Variant::Variant(long p_int) :
		type(INT) { _data._int = p_int; }
Variant::Variant(unsigned long p_int) :
		type(INT) { _data._int = p_int; }
#endif
Variant::Variant(float p_float) :
		type(FLOAT) { _data._float = p_float; }
Variant::Variant(double p_float) :
		type(FLOAT) { _data._float = p_float; }
Variant::Variant(const char *p_string) :
		type(STRING) { _data._string = new String(p_string ? p_string : ""); }
Variant::Variant(const String &p_string) :
		type(STRING) { _data._string = new String(p_string); }
Variant::Variant(const StringName &p_name) :
		type(STRING_NAME) { new (_data._mem) StringName(p_name); }
Variant::Variant(const Vector2 &p_v) :
		type(VECTOR2) { new (_data._mem) Vector2(p_v); }
Variant::Variant(const Vector2i &p_v) :
		type(VECTOR2I) { new (_data._mem) Vector2i(p_v); }
Variant::Variant(const Rect2 &p_r) :
		type(RECT2) { new (_data._mem) Rect2(p_r); }
Variant::Variant(const Rect2i &p_r) :
		type(RECT2I) { new (_data._mem) Rect2i(p_r); }
Variant::Variant(const Color &p_c) :
		type(COLOR) { new (_data._mem) Color(p_c); }
Variant::Variant(const Object *p_object) :
		type(NIL) { _set_object(p_object); }
Variant::Variant(const Array &p_array) :
		type(ARRAY) { new (_data._mem) Array(p_array); }
Variant::Variant(const Dictionary &p_dict) :
		type(DICTIONARY) { new (_data._mem) Dictionary(p_dict); }
Variant::Variant(const Callable &p_callable) :
		type(CALLABLE) { new (_data._mem) Callable(p_callable); }
Variant::Variant(const Signal &p_signal) :
		type(SIGNAL) { new (_data._mem) Signal(p_signal); }

// Type information

static const char *type_names[Variant::VARIANT_MAX] = {
	"Nil", "bool", "int", "float", "String", "Vector2", "Vector2i", "Rect2", "Rect2i", "Vector3", "Vector3i",
	"Transform2D", "Vector4", "Vector4i", "Plane", "Quaternion", "AABB", "Basis", "Transform3D", "Projection",
	"Color", "StringName", "NodePath", "RID", "Object", "Callable", "Signal", "Dictionary", "Array",
	"PackedByteArray", "PackedInt32Array", "PackedInt64Array", "PackedFloat32Array", "PackedFloat64Array",
	"PackedStringArray", "PackedVector2Array", "PackedVector3Array", "PackedColorArray", "PackedVector4Array"
};

String Variant::get_type_name(Type p_type) {
	if (p_type < 0 || p_type >= VARIANT_MAX) {
		return String();
	}
	return type_names[p_type];
}

bool Variant::is_type_supported(Type p_type) {
	switch (p_type) {
		case NIL:
		case BOOL:
		case INT:
		case FLOAT:
		case STRING:
		case VECTOR2:
		case VECTOR2I:
		case RECT2:
		case RECT2I:
		case COLOR:
		case STRING_NAME:
		case OBJECT:
		case CALLABLE:
		case SIGNAL:
		case DICTIONARY:
		case ARRAY:
			return true;
		default:
			return false;
	}
}

bool Variant::can_convert_strict(Type p_from, Type p_to) {
	if (p_to == NIL || p_from == p_to) {
		return true;
	}
	switch (p_to) {
		case BOOL:
			return p_from == INT || p_from == FLOAT;
		case INT:
			return p_from == BOOL || p_from == FLOAT;
		case FLOAT:
			return p_from == BOOL || p_from == INT;
		case STRING:
			return p_from == STRING_NAME;
		case STRING_NAME:
			return p_from == STRING;
		case VECTOR2:
			return p_from == VECTOR2I;
		case VECTOR2I:
			return p_from == VECTOR2;
		case RECT2:
			return p_from == RECT2I;
		case RECT2I:
			return p_from == RECT2;
		case COLOR:
			return p_from == STRING; // HTML notation.
		case OBJECT:
			return p_from == NIL;
		default:
			return false;
	}
}

// Conversions

bool Variant::booleanize() const {
	switch (type) {
		case NIL:
			return false;
		case BOOL:
			return _data._bool;
		case INT:
			return _data._int != 0;
		case FLOAT:
			return _data._float != 0.0;
		case STRING:
			return !_data._string->empty();
		case VECTOR2:
			return *_ptr<Vector2>() != Vector2();
		case VECTOR2I:
			return *_ptr<Vector2i>() != Vector2i();
		case RECT2:
			return *_ptr<Rect2>() != Rect2();
		case RECT2I:
			return *_ptr<Rect2i>() != Rect2i();
		case COLOR:
			return *_ptr<Color>() != Color();
		case STRING_NAME:
			return !_ptr<StringName>()->is_empty();
		case OBJECT:
			return as_object() != NULL;
		case CALLABLE:
			return !_ptr<Callable>()->is_null();
		case SIGNAL:
			return !_ptr<Signal>()->is_null();
		case DICTIONARY:
			return !_ptr<Dictionary>()->is_empty();
		case ARRAY:
			return !_ptr<Array>()->is_empty();
		default:
			return false;
	}
}

int64_t Variant::as_int() const {
	switch (type) {
		case BOOL:
			return _data._bool ? 1 : 0;
		case INT:
			return _data._int;
		case FLOAT:
			return Math::is_finite(_data._float) ? (int64_t)_data._float : 0;
		case STRING:
			return str_to_int(*_data._string);
		case STRING_NAME:
			return str_to_int(_ptr<StringName>()->str());
		default:
			return 0;
	}
}

double Variant::as_float() const {
	switch (type) {
		case BOOL:
			return _data._bool ? 1.0 : 0.0;
		case INT:
			return (double)_data._int;
		case FLOAT:
			return _data._float;
		case STRING:
			return str_to_float(*_data._string);
		case STRING_NAME:
			return str_to_float(_ptr<StringName>()->str());
		default:
			return 0.0;
	}
}

String Variant::as_string() const {
	if (type == STRING) {
		return *_data._string;
	}
	return stringify();
}

StringName Variant::as_string_name() const {
	if (type == STRING_NAME) {
		return *_ptr<StringName>();
	}
	if (type == STRING) {
		return StringName(*_data._string);
	}
	return StringName(stringify());
}

Vector2 Variant::as_vector2() const {
	if (type == VECTOR2) {
		return *_ptr<Vector2>();
	}
	if (type == VECTOR2I) {
		return Vector2(*_ptr<Vector2i>());
	}
	return Vector2();
}

Vector2i Variant::as_vector2i() const {
	if (type == VECTOR2I) {
		return *_ptr<Vector2i>();
	}
	if (type == VECTOR2) {
		return Vector2i(*_ptr<Vector2>());
	}
	return Vector2i();
}

Rect2 Variant::as_rect2() const {
	if (type == RECT2) {
		return *_ptr<Rect2>();
	}
	if (type == RECT2I) {
		return Rect2(*_ptr<Rect2i>());
	}
	return Rect2();
}

Rect2i Variant::as_rect2i() const {
	if (type == RECT2I) {
		return *_ptr<Rect2i>();
	}
	if (type == RECT2) {
		return Rect2i(*_ptr<Rect2>());
	}
	return Rect2i();
}

Color Variant::as_color() const {
	if (type == COLOR) {
		return *_ptr<Color>();
	}
	if (type == STRING) {
		return Color::html(*_data._string);
	}
	if (type == INT) {
		return Color::hex((uint32_t)_data._int);
	}
	return Color();
}

Object *Variant::as_object() const {
	if (type != OBJECT || !_data._obj.obj) {
		return NULL;
	}
	// The object may have been freed; the id says whether it is still the same object.
	Object *obj = ObjectDB::get_instance(ObjectID(_data._obj.id));
	return obj == _data._obj.obj ? obj : NULL;
}

ObjectID Variant::get_object_id() const {
	return type == OBJECT ? ObjectID(_data._obj.id) : ObjectID();
}

bool Variant::is_freed_object() const {
	return type == OBJECT && _data._obj.id != 0 && as_object() == NULL;
}

Array Variant::as_array() const {
	return type == ARRAY ? *_ptr<Array>() : Array();
}

Dictionary Variant::as_dictionary() const {
	return type == DICTIONARY ? *_ptr<Dictionary>() : Dictionary();
}

Callable Variant::as_callable() const {
	return type == CALLABLE ? *_ptr<Callable>() : Callable();
}

Signal Variant::as_signal() const {
	return type == SIGNAL ? *_ptr<Signal>() : Signal();
}

// Text

static String stringify_in_container(const Variant &p_v, int p_depth);

String Variant::_stringify(int p_depth) const {
	switch (type) {
		case NIL:
			return "<null>";
		case BOOL:
			return _data._bool ? "true" : "false";
		case INT:
			return itos(_data._int);
		case FLOAT:
			return rtos(_data._float);
		case STRING:
			return *_data._string;
		case VECTOR2:
			return _ptr<Vector2>()->to_string();
		case VECTOR2I:
			return _ptr<Vector2i>()->to_string();
		case RECT2:
			return _ptr<Rect2>()->to_string();
		case RECT2I:
			return _ptr<Rect2i>()->to_string();
		case COLOR:
			return _ptr<Color>()->to_string();
		case STRING_NAME:
			return _ptr<StringName>()->str();
		case OBJECT: {
			Object *obj = as_object();
			if (obj) {
				return obj->to_string();
			}
			return _data._obj.id != 0 ? "<Freed Object>" : "<Object#null>";
		}
		case CALLABLE:
			return _ptr<Callable>()->to_string();
		case SIGNAL:
			return _ptr<Signal>()->to_string();
		case DICTIONARY: {
			if (p_depth > MAX_RECURSION) {
				return "{...}";
			}
			const Dictionary &d = *_ptr<Dictionary>();
			if (d.is_empty()) {
				return "{  }";
			}
			String s = "{ ";
			Array keys = d.keys();
			for (int i = 0; i < keys.size(); i++) {
				if (i > 0) {
					s += ", ";
				}
				s += stringify_in_container(keys[i], p_depth + 1) + ": " +
						stringify_in_container(d.get(keys[i]), p_depth + 1);
			}
			return s + " }";
		}
		case ARRAY: {
			if (p_depth > MAX_RECURSION) {
				return "[...]";
			}
			const Array &a = *_ptr<Array>();
			String s = "[";
			for (int i = 0; i < a.size(); i++) {
				if (i > 0) {
					s += ", ";
				}
				s += stringify_in_container(a[i], p_depth + 1);
			}
			return s + "]";
		}
		default:
			return "<" + get_type_name(type) + ">";
	}
}

static String stringify_in_container(const Variant &p_v, int p_depth) {
	// Strings are quoted inside arrays and dictionaries, as in Godot 4.
	if (p_v.get_type() == Variant::STRING) {
		return "\"" + str_c_escape(p_v.as_string()) + "\"";
	}
	if (p_v.get_type() == Variant::STRING_NAME) {
		return "&\"" + str_c_escape(p_v.as_string()) + "\"";
	}
	return p_v.stringify();
}

// Comparison and hashing

static bool is_number(Variant::Type p_type) {
	return p_type == Variant::INT || p_type == Variant::FLOAT || p_type == Variant::BOOL;
}

static bool is_string(Variant::Type p_type) {
	return p_type == Variant::STRING || p_type == Variant::STRING_NAME;
}

bool Variant::operator==(const Variant &p_other) const {
	if (type != p_other.type) {
		if (type == INT && p_other.type == FLOAT) {
			return (double)_data._int == p_other._data._float;
		}
		if (type == FLOAT && p_other.type == INT) {
			return _data._float == (double)p_other._data._int;
		}
		if (is_string(type) && is_string(p_other.type)) {
			return as_string() == p_other.as_string();
		}
		if (type == OBJECT && p_other.type == NIL) {
			return as_object() == NULL;
		}
		if (type == NIL && p_other.type == OBJECT) {
			return p_other.as_object() == NULL;
		}
		return false;
	}
	switch (type) {
		case NIL:
			return true;
		case BOOL:
			return _data._bool == p_other._data._bool;
		case INT:
			return _data._int == p_other._data._int;
		case FLOAT:
			return _data._float == p_other._data._float;
		case STRING:
			return *_data._string == *p_other._data._string;
		case VECTOR2:
			return *_ptr<Vector2>() == *p_other._ptr<Vector2>();
		case VECTOR2I:
			return *_ptr<Vector2i>() == *p_other._ptr<Vector2i>();
		case RECT2:
			return *_ptr<Rect2>() == *p_other._ptr<Rect2>();
		case RECT2I:
			return *_ptr<Rect2i>() == *p_other._ptr<Rect2i>();
		case COLOR:
			return *_ptr<Color>() == *p_other._ptr<Color>();
		case STRING_NAME:
			return *_ptr<StringName>() == *p_other._ptr<StringName>();
		case OBJECT:
			return _data._obj.id == p_other._data._obj.id;
		case CALLABLE:
			return *_ptr<Callable>() == *p_other._ptr<Callable>();
		case SIGNAL:
			return *_ptr<Signal>() == *p_other._ptr<Signal>();
		case DICTIONARY:
			return *_ptr<Dictionary>() == *p_other._ptr<Dictionary>();
		case ARRAY:
			return *_ptr<Array>() == *p_other._ptr<Array>();
		default:
			return false;
	}
}

bool Variant::operator<(const Variant &p_other) const {
	if (type != p_other.type) {
		if (is_number(type) && is_number(p_other.type)) {
			return as_float() < p_other.as_float();
		}
		if (is_string(type) && is_string(p_other.type)) {
			return as_string() < p_other.as_string();
		}
		return type < p_other.type;
	}
	switch (type) {
		case NIL:
			return false;
		case BOOL:
			return !_data._bool && p_other._data._bool;
		case INT:
			return _data._int < p_other._data._int;
		case FLOAT:
			return _data._float < p_other._data._float;
		case STRING:
			return *_data._string < *p_other._data._string;
		case STRING_NAME:
			return _ptr<StringName>()->str() < p_other._ptr<StringName>()->str();
		case VECTOR2:
			return *_ptr<Vector2>() < *p_other._ptr<Vector2>();
		case VECTOR2I:
			return *_ptr<Vector2i>() < *p_other._ptr<Vector2i>();
		case OBJECT:
			return _data._obj.id < p_other._data._obj.id;
		case CALLABLE:
			return *_ptr<Callable>() < *p_other._ptr<Callable>();
		case ARRAY: {
			const Array &a = *_ptr<Array>();
			const Array &b = *p_other._ptr<Array>();
			int n = fz_min(a.size(), b.size());
			for (int i = 0; i < n; i++) {
				if (a[i] < b[i]) {
					return true;
				}
				if (b[i] < a[i]) {
					return false;
				}
			}
			return a.size() < b.size();
		}
		default:
			return false;
	}
}

bool Variant::hash_compare(const Variant &p_other) const {
	if (type != p_other.type) {
		if (is_string(type) && is_string(p_other.type)) {
			return as_string() == p_other.as_string();
		}
		return false;
	}
	switch (type) {
		case FLOAT:
			if (Math::is_nan(_data._float) && Math::is_nan(p_other._data._float)) {
				return true;
			}
			return _data._float == p_other._data._float;
		case ARRAY: {
			const Array &a = *_ptr<Array>();
			const Array &b = *p_other._ptr<Array>();
			if (a.is_same(b)) {
				return true;
			}
			if (a.size() != b.size()) {
				return false;
			}
			for (int i = 0; i < a.size(); i++) {
				if (!a[i].hash_compare(b[i])) {
					return false;
				}
			}
			return true;
		}
		default:
			return *this == p_other;
	}
}

uint32_t Variant::hash() const {
	switch (type) {
		case NIL:
			return 0;
		case BOOL:
			return _data._bool ? 1 : 0;
		case INT:
			return hash_uint64((uint64_t)_data._int);
		case FLOAT:
			return hash_double(_data._float);
		case STRING:
			return hash_string(*_data._string);
		case STRING_NAME:
			return hash_string(_ptr<StringName>()->str()); // Same as the equal STRING.
		case VECTOR2: {
			const Vector2 &v = *_ptr<Vector2>();
			return hash_double(v.y, hash_double(v.x));
		}
		case VECTOR2I: {
			const Vector2i &v = *_ptr<Vector2i>();
			return hash_uint64((uint64_t)(uint32_t)v.y, hash_uint64((uint64_t)(uint32_t)v.x));
		}
		case RECT2: {
			const Rect2 &r = *_ptr<Rect2>();
			uint32_t h = hash_double(r.position.x);
			h = hash_double(r.position.y, h);
			h = hash_double(r.size.x, h);
			return hash_double(r.size.y, h);
		}
		case RECT2I: {
			const Rect2i &r = *_ptr<Rect2i>();
			return hash_bytes(&r, sizeof(r));
		}
		case COLOR: {
			const Color &c = *_ptr<Color>();
			uint32_t h = hash_double(c.r);
			h = hash_double(c.g, h);
			h = hash_double(c.b, h);
			return hash_double(c.a, h);
		}
		case OBJECT:
			return hash_uint64(_data._obj.id);
		case CALLABLE:
			return _ptr<Callable>()->hash();
		case SIGNAL:
			return _ptr<Signal>()->hash();
		case DICTIONARY:
			return _ptr<Dictionary>()->hash();
		case ARRAY:
			return _ptr<Array>()->hash();
		default:
			return 0;
	}
}

Variant Variant::duplicate(bool p_deep) const {
	if (type == ARRAY) {
		return _ptr<Array>()->duplicate(p_deep);
	}
	if (type == DICTIONARY) {
		return _ptr<Dictionary>()->duplicate(p_deep);
	}
	return *this;
}

// Calls

Variant Variant::callp(const StringName &p_method, const Variant **p_args, int p_argcount, CallError &r_error) {
	if (type == OBJECT) {
		Object *obj = as_object();
		if (!obj) {
			r_error.error = CallError::CALL_ERROR_INSTANCE_IS_NULL;
			return Variant();
		}
		return obj->callp(p_method, p_args, p_argcount, r_error);
	}
	if (type == CALLABLE && p_method == "call") {
		Variant ret;
		_ptr<Callable>()->callp(p_args, p_argcount, ret, r_error);
		return ret;
	}
	r_error.error = CallError::CALL_ERROR_INVALID_METHOD;
	return Variant();
}

String Variant::get_call_error_text(const StringName &p_method, const Variant **p_args, int p_argcount,
		const CallError &p_error) {
	return get_call_error_text(NULL, p_method, p_args, p_argcount, p_error);
}

String Variant::get_call_error_text(Object *p_base, const StringName &p_method, const Variant **p_args,
		int p_argcount, const CallError &p_error) {
	String err;
	switch (p_error.error) {
		case CallError::CALL_OK:
			return String();
		case CallError::CALL_ERROR_INVALID_METHOD:
			err = "Method not found";
			break;
		case CallError::CALL_ERROR_INVALID_ARGUMENT: {
			String got = "unknown";
			if (p_error.argument >= 0 && p_error.argument < p_argcount && p_args) {
				got = get_type_name(p_args[p_error.argument]->get_type());
			}
			err = "Cannot convert argument " + itos(p_error.argument + 1) + " from " + got + " to " +
					get_type_name((Type)p_error.expected);
			break;
		}
		case CallError::CALL_ERROR_TOO_MANY_ARGUMENTS:
			err = "Method expected " + itos(p_error.expected) + " argument(s), but called with " + itos(p_argcount);
			break;
		case CallError::CALL_ERROR_TOO_FEW_ARGUMENTS:
			err = "Method expected " + itos(p_error.expected) + " argument(s), but called with " + itos(p_argcount);
			break;
		case CallError::CALL_ERROR_INSTANCE_IS_NULL:
			err = "Instance is null";
			break;
		case CallError::CALL_ERROR_METHOD_NOT_CONST:
			err = "Method not const in const instance";
			break;
	}
	String where = p_base ? p_base->get_class() + "." + p_method.str() : p_method.str();
	return "'" + where + "': " + err + ".";
}
