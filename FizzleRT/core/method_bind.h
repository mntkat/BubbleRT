// method_bind.h - MethodBind, a C++ method that can be called with Variant arguments.
//
// The classes for each method shape (0-6 arguments, const or not, returning a value or not,
// static) are in method_bind.gen.h, made by tools/gen_method_bind.py: C++03 has no variadic
// templates.
#ifndef FZ_METHOD_BIND_H
#define FZ_METHOD_BIND_H

#include "object.h"
#include "type_info.h"

#include <vector>

class MethodBind {
	StringName name;
	StringName instance_class;
	std::vector<StringName> argument_names;
	std::vector<Variant> default_arguments;

protected:
	int argument_count;
	bool _const;
	bool _static;
	bool _returns;
	bool _vararg;
	std::vector<Variant::Type> argument_types; // [0] is the return type, then the arguments.
	std::vector<StringName> argument_classes; // The same, for OBJECT types.

	// Fills r_args with argument_count pointers: p_args, then default arguments.
	bool _prepare_args(const Variant **p_args, int p_argcount, const Variant **r_args, CallError &r_error) const;
	static void _argument_error(CallError &r_error, int p_index, Variant::Type p_expected) {
		r_error.error = CallError::CALL_ERROR_INVALID_ARGUMENT;
		r_error.argument = p_index;
		r_error.expected = p_expected;
	}

public:
	MethodBind();
	virtual ~MethodBind() {}

	virtual Variant call(Object *p_object, const Variant **p_args, int p_argcount, CallError &r_error) = 0;

	const StringName &get_name() const { return name; }
	void set_name(const StringName &p_name) { name = p_name; }
	const StringName &get_instance_class() const { return instance_class; }
	void set_instance_class(const StringName &p_class) { instance_class = p_class; }
	int get_argument_count() const { return argument_count; }
	bool is_const() const { return _const; }
	bool is_static() const { return _static; }
	bool has_return() const { return _returns; }
	bool is_vararg() const { return _vararg; }

	void set_argument_names(const std::vector<StringName> &p_names) { argument_names = p_names; }
	const std::vector<StringName> &get_argument_names() const { return argument_names; }
	void set_default_arguments(const std::vector<Variant> &p_defaults) { default_arguments = p_defaults; }
	const std::vector<Variant> &get_default_arguments() const { return default_arguments; }
	int get_default_argument_count() const { return (int)default_arguments.size(); }

	Variant::Type get_argument_type(int p_index) const; // -1 is the return type.
	PropertyInfo get_argument_info(int p_index) const; // -1 is the return value.
	MethodInfo get_method_info() const;
};

// A method that takes any number of arguments: Variant m(const Variant **, int, CallError &).
template <class T>
class MethodBindVarArg : public MethodBind {
public:
	typedef Variant (T::*M)(const Variant **, int, CallError &);
	M method;

	MethodBindVarArg(M p_method) :
			method(p_method) {
		_vararg = true;
		_returns = true;
		argument_count = 0;
		argument_types.push_back(Variant::NIL);
		argument_classes.push_back(StringName());
	}

	virtual Variant call(Object *p_object, const Variant **p_args, int p_argcount, CallError &r_error) {
		return (static_cast<T *>(p_object)->*method)(p_args, p_argcount, r_error);
	}
};

#include "method_bind.gen.h"

#endif
