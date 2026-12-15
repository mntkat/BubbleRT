#include "method_bind.h"

MethodBind::MethodBind() :
		argument_count(0), _const(false), _static(false), _returns(false), _vararg(false) {}

bool MethodBind::_prepare_args(const Variant **p_args, int p_argcount, const Variant **r_args,
		CallError &r_error) const {
	if (p_argcount > argument_count) {
		r_error.error = CallError::CALL_ERROR_TOO_MANY_ARGUMENTS;
		r_error.expected = argument_count;
		return false;
	}
	int defaults = (int)default_arguments.size();
	int required = argument_count - defaults;
	if (p_argcount < required) {
		r_error.error = CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		r_error.expected = required;
		return false;
	}
	for (int i = 0; i < argument_count; i++) {
		r_args[i] = i < p_argcount ? p_args[i] : &default_arguments[i - required];
	}
	r_error.error = CallError::CALL_OK;
	return true;
}

Variant::Type MethodBind::get_argument_type(int p_index) const {
	int i = p_index + 1;
	if (i < 0 || i >= (int)argument_types.size()) {
		return Variant::NIL;
	}
	return argument_types[i];
}

PropertyInfo MethodBind::get_argument_info(int p_index) const {
	int i = p_index + 1;
	PropertyInfo pi;
	if (i < 0 || i >= (int)argument_types.size()) {
		return pi;
	}
	pi.type = argument_types[i];
	pi.class_name = argument_classes[i];
	if (p_index >= 0 && p_index < (int)argument_names.size()) {
		pi.name = argument_names[p_index];
	} else if (p_index >= 0) {
		pi.name = "arg" + itos(p_index);
	}
	if (pi.type == Variant::NIL && (p_index >= 0 || _returns)) {
		pi.usage |= PROPERTY_USAGE_NIL_IS_VARIANT;
	}
	return pi;
}

MethodInfo MethodBind::get_method_info() const {
	MethodInfo mi(name);
	mi.return_val = get_argument_info(-1);
	for (int i = 0; i < argument_count; i++) {
		mi.arguments.push_back(get_argument_info(i));
	}
	mi.default_arguments = default_arguments;
	mi.flags = METHOD_FLAG_NORMAL;
	if (_const) {
		mi.flags |= METHOD_FLAG_CONST;
	}
	if (_static) {
		mi.flags |= METHOD_FLAG_STATIC;
	}
	if (_vararg) {
		mi.flags |= METHOD_FLAG_VARARG;
	}
	return mi;
}
