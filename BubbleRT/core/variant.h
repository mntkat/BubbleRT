// variant.h - the dynamically typed value, as in Godot.
//
// The Type values match Godot 4's numbering, so Sunaba's VariantType enum works unchanged.
// Types this runtime does not have yet (Vector3, Transform2D, packed arrays, ...) keep their
// numbers but are never stored.
//
// Conversions out of a Variant are named methods (as_int(), as_string(), ...), not implicit
// operators, which in C++03 make comparisons like `v == 1` ambiguous.
#ifndef FZ_VARIANT_H
#define FZ_VARIANT_H

#include "math_types.h"
#include "object_id.h"
#include "string_name.h"

#include <vector>

class Object;
class Array;
class Dictionary;
class Callable;
class Signal;

// The result of calling a method dynamically.
struct CallError {
	enum Error {
		CALL_OK,
		CALL_ERROR_INVALID_METHOD,
		CALL_ERROR_INVALID_ARGUMENT, // `expected` is the Variant::Type wanted.
		CALL_ERROR_TOO_MANY_ARGUMENTS, // `expected` is the maximum number of arguments.
		CALL_ERROR_TOO_FEW_ARGUMENTS, // `expected` is the minimum number of arguments.
		CALL_ERROR_INSTANCE_IS_NULL,
		CALL_ERROR_METHOD_NOT_CONST
	};
	Error error;
	int argument;
	int expected;

	CallError() :
			error(CALL_OK), argument(0), expected(0) {}
};

class Variant {
public:
	enum Type {
		NIL,
		BOOL,
		INT,
		FLOAT,
		STRING,
		VECTOR2,
		VECTOR2I,
		RECT2,
		RECT2I,
		VECTOR3, // Not yet supported.
		VECTOR3I, // Not yet supported.
		TRANSFORM2D, // Not yet supported.
		VECTOR4, // Not yet supported.
		VECTOR4I, // Not yet supported.
		PLANE, // Not yet supported.
		QUATERNION, // Not yet supported.
		AABB, // Not yet supported.
		BASIS, // Not yet supported.
		TRANSFORM3D, // Not yet supported.
		PROJECTION, // Not yet supported.
		COLOR,
		STRING_NAME,
		NODE_PATH, // Not yet supported.
		RID, // Not yet supported.
		OBJECT,
		CALLABLE,
		SIGNAL,
		DICTIONARY,
		ARRAY,
		PACKED_BYTE_ARRAY, // Not yet supported (nor the packed arrays below).
		PACKED_INT32_ARRAY,
		PACKED_INT64_ARRAY,
		PACKED_FLOAT32_ARRAY,
		PACKED_FLOAT64_ARRAY,
		PACKED_STRING_ARRAY,
		PACKED_VECTOR2_ARRAY,
		PACKED_VECTOR3_ARRAY,
		PACKED_COLOR_ARRAY,
		PACKED_VECTOR4_ARRAY,
		VARIANT_MAX
	};

private:
	struct ObjData {
		Object *obj;
		uint64_t id;
	};

	Type type;
	union {
		bool _bool;
		int64_t _int;
		double _float;
		String *_string;
		ObjData _obj;
		uint64_t _mem[2]; // Placement storage for the vector, rect, color and container types.
	} _data;

	template <class T>
	T *_ptr() { return reinterpret_cast<T *>(_data._mem); }
	template <class T>
	const T *_ptr() const { return reinterpret_cast<const T *>(_data._mem); }

	void _clear_internal();
	void _copy(const Variant &p_other);
	void _set_object(const Object *p_object);
	String _stringify(int p_depth) const;

public:
	Variant() :
			type(NIL) {}
	Variant(const Variant &p_other) :
			type(NIL) { _copy(p_other); }
	~Variant() {
		if (type != NIL) {
			_clear_internal();
		}
	}
	Variant &operator=(const Variant &p_other);

	Variant(bool p_bool);
	Variant(int p_int);
	Variant(unsigned int p_int);
	Variant(int64_t p_int);
	Variant(uint64_t p_int);
#if defined(_MSC_VER) || defined(__APPLE__) || defined(__3DS__)
	// `long` is a type of its own on Windows and the 3DS (32-bit) and macOS (int64_t is `long long`), which
	// would be ambiguous here.
	Variant(long p_int);
	Variant(unsigned long p_int);
#endif
	Variant(float p_float);
	Variant(double p_float);
	Variant(const char *p_string);
	Variant(const String &p_string);
	Variant(const StringName &p_name);
	Variant(const Vector2 &p_v);
	Variant(const Vector2i &p_v);
	Variant(const Rect2 &p_r);
	Variant(const Rect2i &p_r);
	Variant(const Color &p_c);
	Variant(const Object *p_object);
	Variant(const Array &p_array);
	Variant(const Dictionary &p_dict);
	Variant(const Callable &p_callable);
	Variant(const Signal &p_signal);

	Type get_type() const { return type; }
	bool is_nil() const { return type == NIL; }
	void clear();

	static String get_type_name(Type p_type);
	// Whether a value of type p_from converts to p_to without losing its meaning, as method
	// arguments require. p_to == NIL means any type.
	static bool can_convert_strict(Type p_from, Type p_to);
	static bool is_type_supported(Type p_type);

	// Conversions. They never fail: a value that does not convert gives the type's default.
	bool booleanize() const; // The truthiness of any value.
	bool as_bool() const { return booleanize(); }
	int64_t as_int() const;
	int32_t as_int32() const { return (int32_t)as_int(); }
	double as_float() const;
	String as_string() const; // A STRING's text; other types as stringify().
	StringName as_string_name() const;
	Vector2 as_vector2() const;
	Vector2i as_vector2i() const;
	Rect2 as_rect2() const;
	Rect2i as_rect2i() const;
	Color as_color() const;
	// The object, or NULL when the variant holds no object or the object was freed.
	Object *as_object() const;
	ObjectID get_object_id() const;
	// True for an OBJECT variant whose object has been freed.
	bool is_freed_object() const;
	Array as_array() const;
	Dictionary as_dictionary() const;
	Callable as_callable() const;
	Signal as_signal() const;

	// Text form, as Godot's str().
	String stringify() const { return _stringify(0); }

	// `==` as Godot's script does: numbers compare across INT and FLOAT, strings across
	// STRING and STRING_NAME, arrays and dictionaries by contents.
	bool operator==(const Variant &p_other) const;
	bool operator!=(const Variant &p_other) const { return !(*this == p_other); }
	// An ordering for sorting: numbers, then by type.
	bool operator<(const Variant &p_other) const;

	// Dictionary key comparison: types must match (except STRING/STRING_NAME), NaN equals NaN.
	bool hash_compare(const Variant &p_other) const;
	uint32_t hash() const;

	// Copies containers too, recursively when p_deep.
	Variant duplicate(bool p_deep = false) const;

	// Call a method of the object a variant holds.
	Variant callp(const StringName &p_method, const Variant **p_args, int p_argcount, CallError &r_error);

	static String get_call_error_text(const StringName &p_method, const Variant **p_args, int p_argcount,
			const CallError &p_error);
	static String get_call_error_text(Object *p_base, const StringName &p_method, const Variant **p_args,
			int p_argcount, const CallError &p_error);
};

FZ_STATIC_ASSERT(sizeof(Vector2) <= 16, vector2_fits);
FZ_STATIC_ASSERT(sizeof(Rect2) <= 16, rect2_fits);
FZ_STATIC_ASSERT(sizeof(Rect2i) <= 16, rect2i_fits);
FZ_STATIC_ASSERT(sizeof(Color) <= 16, color_fits);

struct VariantHasher {
	static uint32_t hash(const Variant &p_v) { return p_v.hash(); }
};

struct VariantComparator {
	static bool compare(const Variant &p_a, const Variant &p_b) { return p_a.hash_compare(p_b); }
};

#endif
