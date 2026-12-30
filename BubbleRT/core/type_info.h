// type_info.h - VariantCaster<T>: how a bound method's argument of type T is read from a
// Variant, checked, and described. Register an enum with FZ_VARIANT_ENUM_CAST(MyEnum).
#ifndef FZ_TYPE_INFO_H
#define FZ_TYPE_INFO_H

#include "callable.h"
#include "dictionary.h"
#include "object.h"
#include "ref_counted.h"
#include "variant.h"

template <class T>
struct StripRefConst {
	typedef T type;
};
template <class T>
struct StripRefConst<const T &> {
	typedef T type;
};
template <class T>
struct StripRefConst<T &> {
	typedef T type;
};
template <class T>
struct StripRefConst<const T> {
	typedef T type;
};

// The general case is left undefined: binding a method with an unsupported argument type
// fails to compile.
template <class T>
struct VariantCaster;

#define FZ_VARIANT_CASTER(m_type, m_variant_type, m_cast_expr)                                                    \
	template <>                                                                                                   \
	struct VariantCaster<m_type> {                                                                                \
		static m_type cast(const Variant &v) { return m_cast_expr; }                                              \
		static Variant::Type type() { return m_variant_type; }                                                    \
		static StringName class_name() { return StringName(); }                                                   \
		static bool validate(const Variant &v) { return Variant::can_convert_strict(v.get_type(), m_variant_type); } \
	};

FZ_VARIANT_CASTER(bool, Variant::BOOL, v.as_bool())
FZ_VARIANT_CASTER(signed char, Variant::INT, (signed char)v.as_int())
FZ_VARIANT_CASTER(unsigned char, Variant::INT, (unsigned char)v.as_int())
FZ_VARIANT_CASTER(short, Variant::INT, (short)v.as_int())
FZ_VARIANT_CASTER(unsigned short, Variant::INT, (unsigned short)v.as_int())
FZ_VARIANT_CASTER(int, Variant::INT, (int)v.as_int())
FZ_VARIANT_CASTER(unsigned int, Variant::INT, (unsigned int)v.as_int())
#if defined(_MSC_VER) || defined(__APPLE__) || defined(__3DS__)
FZ_VARIANT_CASTER(long, Variant::INT, (long)v.as_int())
FZ_VARIANT_CASTER(unsigned long, Variant::INT, (unsigned long)v.as_int())
#endif
FZ_VARIANT_CASTER(int64_t, Variant::INT, v.as_int())
FZ_VARIANT_CASTER(uint64_t, Variant::INT, (uint64_t)v.as_int())
FZ_VARIANT_CASTER(float, Variant::FLOAT, (float)v.as_float())
FZ_VARIANT_CASTER(double, Variant::FLOAT, v.as_float())
FZ_VARIANT_CASTER(String, Variant::STRING, v.as_string())
FZ_VARIANT_CASTER(StringName, Variant::STRING_NAME, v.as_string_name())
FZ_VARIANT_CASTER(Vector2, Variant::VECTOR2, v.as_vector2())
FZ_VARIANT_CASTER(Vector2i, Variant::VECTOR2I, v.as_vector2i())
FZ_VARIANT_CASTER(Rect2, Variant::RECT2, v.as_rect2())
FZ_VARIANT_CASTER(Rect2i, Variant::RECT2I, v.as_rect2i())
FZ_VARIANT_CASTER(Color, Variant::COLOR, v.as_color())
FZ_VARIANT_CASTER(Array, Variant::ARRAY, v.as_array())
FZ_VARIANT_CASTER(Dictionary, Variant::DICTIONARY, v.as_dictionary())
FZ_VARIANT_CASTER(Callable, Variant::CALLABLE, v.as_callable())
FZ_VARIANT_CASTER(Signal, Variant::SIGNAL, v.as_signal())
FZ_VARIANT_CASTER(ObjectID, Variant::INT, ObjectID((uint64_t)v.as_int()))

// Variant arguments accept anything.
template <>
struct VariantCaster<Variant> {
	static const Variant &cast(const Variant &v) { return v; }
	static Variant::Type type() { return Variant::NIL; }
	static StringName class_name() { return StringName(); }
	static bool validate(const Variant &) { return true; }
};

// Object pointers accept null or an object of the right class.
template <class T>
struct VariantCaster<T *> {
	static T *cast(const Variant &v) { return Object::cast_to<T>(v.as_object()); }
	static Variant::Type type() { return Variant::OBJECT; }
	static StringName class_name() { return T::get_class_static(); }
	static bool validate(const Variant &v) {
		if (v.get_type() == Variant::NIL) {
			return true;
		}
		if (v.get_type() != Variant::OBJECT) {
			return false;
		}
		Object *o = v.as_object();
		return o == NULL || Object::cast_to<T>(o) != NULL;
	}
};

template <class T>
struct VariantCaster<const T *> {
	static const T *cast(const Variant &v) { return VariantCaster<T *>::cast(v); }
	static Variant::Type type() { return Variant::OBJECT; }
	static StringName class_name() { return T::get_class_static(); }
	static bool validate(const Variant &v) { return VariantCaster<T *>::validate(v); }
};

template <class T>
struct VariantCaster<Ref<T> > {
	static Ref<T> cast(const Variant &v) { return Ref<T>(v); }
	static Variant::Type type() { return Variant::OBJECT; }
	static StringName class_name() { return T::get_class_static(); }
	static bool validate(const Variant &v) { return VariantCaster<T *>::validate(v); }
};

#define FZ_VARIANT_ENUM_CAST(m_enum)                                                                              \
	template <>                                                                                                   \
	struct VariantCaster<m_enum> {                                                                                \
		static m_enum cast(const Variant &v) { return (m_enum)v.as_int(); }                                       \
		static Variant::Type type() { return Variant::INT; }                                                      \
		static StringName class_name() { return StringName(); }                                                   \
		static bool validate(const Variant &v) { return Variant::can_convert_strict(v.get_type(), Variant::INT); } \
	};

FZ_VARIANT_ENUM_CAST(Error)

// Converts a bound method's return value to a Variant.
template <class T>
struct VariantReturn {
	static Variant convert(const T &p_value) { return Variant(p_value); }
};
template <>
struct VariantReturn<ObjectID> {
	static Variant convert(const ObjectID &p_value) { return Variant(p_value.get()); }
};
template <>
struct VariantReturn<Error> {
	static Variant convert(const Error &p_value) { return Variant((int)p_value); }
};

#endif
